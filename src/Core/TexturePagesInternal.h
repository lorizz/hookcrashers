#pragma once

// Platform-independent part of TexturePages: see TexturePages.h.
#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace HookCrashers::Core::TexturePages::Detail {

// One rectangle of a page's packing tree. An image goes in a leaf, which is then
// split in two children for the space left over.
struct Node {
    std::uint32_t x, y, width, height;
    void* image;
    float u0, v0;
    float otherCorners[6];
    Node* first;
    Node* second;
};

// The leaf the game would choose (same order: first child, then second).
inline Node* FindLeaf(Node* root, std::uint32_t width, std::uint32_t height, std::vector<Node*>& stack) {
    stack.clear();
    if (root) stack.push_back(root);
    while (!stack.empty()) {
        Node* node = stack.back();
        stack.pop_back();
        if (!node->first && !node->second) {
            if (width <= node->width && height <= node->height) return node;
            continue;
        }
        if (node->second) stack.push_back(node->second);
        if (node->first) stack.push_back(node->first);
    }
    return nullptr;
}

// Sizes that found no room in a page. Leaves only ever shrink, so anything as
// large as one of these does not fit either and the tree need not be searched.
class FullSizes {
public:
    bool Covers(std::uint32_t width, std::uint32_t height) const {
        for (std::size_t i = 0; i < m_Count; ++i) {
            if (width >= m_Sizes[i].first && height >= m_Sizes[i].second) return true;
        }
        return false;
    }
    void Add(std::uint32_t width, std::uint32_t height) {
        std::size_t kept = 0;
        for (std::size_t i = 0; i < m_Count; ++i) {
            if (m_Sizes[i].first >= width && m_Sizes[i].second >= height) continue;
            m_Sizes[kept++] = m_Sizes[i];
        }
        m_Count = kept;
        if (m_Count < m_Sizes.size()) {
            m_Sizes[m_Count++] = {width, height};
        } else {
            m_Sizes[m_Next] = {width, height}; // Forgetting one only costs a search.
            m_Next = (m_Next + 1) % m_Sizes.size();
        }
    }

private:
    std::array<std::pair<std::uint32_t, std::uint32_t>, 16> m_Sizes {};
    std::size_t m_Count = 0;
    std::size_t m_Next = 0;
};

// The images placed in each page, to give them its texture. An image belongs to a
// movie and is freed with it, while the page may live on with other movies (its
// tree then still points to the freed images, so it cannot be used for this).
template <class Page, class Image>
class ImageList {
public:
    void Add(Page* page, const void* movie, Image* image, Node* node) { m_Images[page].push_back({movie, image, node}); }
    void RemovePage(Page* page) { m_Images.erase(page); }
    void RemoveMovie(const void* movie) {
        for (auto& [page, images] : m_Images) {
            std::size_t kept = 0;
            for (const auto& entry : images) if (entry.movie != movie) images[kept++] = entry;
            images.resize(kept);
        }
    }
    template <class F> void ForEach(Page* page, F&& f) {
        const auto it = m_Images.find(page);
        if (it == m_Images.end()) return;
        for (const auto& entry : it->second) f(entry.image, entry.node);
    }

private:
    struct Entry { const void* movie; Image* image; Node* node; };
    std::unordered_map<Page*, std::vector<Entry>> m_Images;
};

// Pixels of the pages, kept in memory that is not part of the process address
// space. A few pages at a time are mapped; a pinned page stays where it is.
// Backend: Handle Create(bytes), void* Map(Handle, bytes), void Unmap(void*), void Close(Handle).
// Not thread safe: the caller locks.
template <class Backend>
class PageStore {
public:
    using Handle = typename Backend::Handle;
    struct Page {
        Handle handle {};
        std::uint32_t bytes = 0;
        void* view = nullptr;
        std::uint32_t pins = 0;
        std::uint64_t lastUse = 0;
    };

    explicit PageStore(std::size_t maxViews, Backend backend = {}) : m_MaxViews(maxViews), m_Backend(backend) {}

    // Starts mapped and pinned once. Null when there is no memory for it.
    Page* Add(void* key, std::uint32_t bytes) {
        Remove(key);
        const Handle handle = m_Backend.Create(bytes);
        if (!handle) return nullptr;
        Page& page = m_Pages[key];
        page.handle = handle;
        page.bytes = bytes;
        m_Bytes += bytes;
        if (!Pin(key)) {
            Remove(key);
            return nullptr;
        }
        return &page;
    }
    Page* Find(void* key) {
        const auto it = m_Pages.find(key);
        return it == m_Pages.end() ? nullptr : &it->second;
    }
    // The address is valid until the matching Unpin.
    void* Pin(void* key) {
        Page* page = Find(key);
        if (!page) return nullptr;
        page->lastUse = ++m_Clock;
        if (!page->view) {
            while (m_Views >= m_MaxViews && EvictOldest()) {}
            page->view = m_Backend.Map(page->handle, page->bytes);
            while (!page->view && EvictOldest()) page->view = m_Backend.Map(page->handle, page->bytes);
            if (!page->view) return nullptr;
            ++m_Views;
            ++m_Changes;
        }
        ++page->pins;
        return page->view;
    }
    void Unpin(void* key) {
        Page* page = Find(key);
        if (page && page->pins) --page->pins;
    }
    // Unmaps the page if nobody uses it. The pixels stay.
    void Release(void* key) {
        Page* page = Find(key);
        if (page && page->pins == 0) UnmapPage(*page);
    }
    void Remove(void* key) {
        const auto it = m_Pages.find(key);
        if (it == m_Pages.end()) return;
        UnmapPage(it->second);
        m_Backend.Close(it->second.handle);
        m_Bytes -= it->second.bytes;
        m_Pages.erase(it);
    }
    template <class F> void ForEach(F&& f) { for (auto& [key, page] : m_Pages) f(key, page); }
    std::size_t Count() const { return m_Pages.size(); }
    std::size_t Views() const { return m_Views; }
    std::uint64_t Bytes() const { return m_Bytes; }
    std::uint64_t Changes() const { return m_Changes; } // Pages mapped or unmapped so far.

private:
    void UnmapPage(Page& page) {
        if (!page.view) return;
        m_Backend.Unmap(page.view);
        page.view = nullptr;
        --m_Views;
        ++m_Changes;
    }
    bool EvictOldest() {
        Page* oldest = nullptr;
        for (auto& [key, page] : m_Pages) {
            if (page.view && page.pins == 0 && (!oldest || page.lastUse < oldest->lastUse)) oldest = &page;
        }
        if (!oldest) return false;
        UnmapPage(*oldest);
        return true;
    }

    std::size_t m_MaxViews;
    Backend m_Backend;
    std::unordered_map<void*, Page> m_Pages;
    std::size_t m_Views = 0;
    std::uint64_t m_Bytes = 0;
    std::uint64_t m_Clock = 0;
    std::uint64_t m_Changes = 0;
};

} // namespace HookCrashers::Core::TexturePages::Detail
