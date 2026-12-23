// Platform independent: clang++ -std=c++17 -O1 -g -fsanitize=address,undefined tests/TexturePagesTests.cpp -o t && ./t
#include "../src/Core/TexturePagesInternal.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>

using namespace HookCrashers::Core::TexturePages::Detail;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (false)

// The game's own search (0x430980), without the page checks around it.
Node* NativeFind(Node* node, std::uint32_t w, std::uint32_t h) {
    if (node->first || node->second) {
        if (node->first) if (Node* found = NativeFind(node->first, w, h)) return found;
        return node->second ? NativeFind(node->second, w, h) : nullptr;
    }
    return w <= node->width && h <= node->height ? node : nullptr;
}
void Split(Node* n, std::uint32_t w, std::uint32_t h, std::deque<Node>& nodes) {
    const auto right = n->width - w, below = n->height - h;
    nodes.push_back({}); n->first = &nodes.back();
    nodes.push_back({}); n->second = &nodes.back();
    if (right <= below) {
        *n->first = {n->x + w, n->y, right, h};
        *n->second = {n->x, n->y + h, n->width, below};
    } else {
        *n->first = {n->x, n->y + h, w, below};
        *n->second = {n->x + w, n->y, right, n->height};
    }
    n->width = w; n->height = h;
}

void TestPacking() {
    for (unsigned seed = 1; seed <= 6; ++seed) {
        std::mt19937 random(seed);
        struct Page { Node root {0, 0, 2048, 2048}; FullSizes full; };
        std::deque<Page> pages;
        std::deque<Node> nodes;
        std::vector<Node*> stack;
        double native = 0, fast = 0;
        using Clock = std::chrono::steady_clock;
        for (int i = 0; i < 6000; ++i) {
            const int kind = random() % 10;
            const std::uint32_t w = 2 + 1 + random() % (kind < 7 ? 90 : kind < 9 ? 300 : 900);
            const std::uint32_t h = 2 + 1 + random() % (kind < 7 ? 90 : kind < 9 ? 300 : 900);
            auto t0 = Clock::now();
            Node* expected = nullptr; std::size_t expectedPage = 0;
            for (; expectedPage < pages.size(); ++expectedPage) if ((expected = NativeFind(&pages[expectedPage].root, w, h))) break;
            auto t1 = Clock::now();
            Node* found = nullptr; std::size_t foundPage = 0;
            for (; foundPage < pages.size(); ++foundPage) {
                auto& page = pages[foundPage];
                if (page.full.Covers(w, h)) continue;
                if ((found = FindLeaf(&page.root, w, h, stack))) break;
                page.full.Add(w, h);
            }
            auto t2 = Clock::now();
            native += std::chrono::duration<double, std::milli>(t1 - t0).count();
            fast += std::chrono::duration<double, std::milli>(t2 - t1).count();
            CHECK(found == expected && foundPage == expectedPage); // Same place for every image.
            if (!found) { pages.emplace_back(); found = &pages.back().root; }
            Split(found, w, h, nodes);
        }
        std::printf("packing seed %u: 6000 images, %zu pages, same places; native search %.0f ms, new %.0f ms\n",
                    seed, pages.size(), native, fast);
    }
}

// Every Map returns a different address and Unmap frees it, so the address
// sanitizer catches any use of an old one.
struct FakeBackend {
    using Handle = std::vector<std::uint8_t>*;
    struct State { int handles = 0, views = 0, limit = 1000; bool noMemory = false; std::unordered_map<void*, Handle> mapped; };
    State* state = nullptr;
    Handle Create(std::uint32_t bytes) { if (state->noMemory) return nullptr; ++state->handles; return new std::vector<std::uint8_t>(bytes); }
    void* Map(Handle h, std::uint32_t bytes) {
        if (state->views >= state->limit) return nullptr;
        ++state->views;
        void* view = std::malloc(bytes);
        std::memcpy(view, h->data(), bytes);
        state->mapped[view] = h;
        return view;
    }
    void Unmap(void* view) {
        Handle h = state->mapped.at(view);
        std::memcpy(h->data(), view, h->size());
        state->mapped.erase(view);
        std::free(view);
        --state->views;
    }
    void Close(Handle h) { delete h; --state->handles; }
};

void TestStore(int addressLimit) {
    FakeBackend::State state;
    state.limit = addressLimit;
    PageStore<FakeBackend> store(4, FakeBackend{&state});
    constexpr std::uint32_t kBytes = 4096;
    std::array<int, 64> keys {};
    std::unordered_map<void*, std::vector<std::uint8_t>> expected;
    std::vector<std::pair<void*, void*>> pinned; // Key and address.
    std::mt19937 random(9);
    for (int i = 0; i < 40000; ++i) {
        void* key = &keys[random() % keys.size()];
        const auto action = random() % 100;
        const auto pins = std::count_if(pinned.begin(), pinned.end(), [&](auto& p) { return p.first == key; });
        if (action < 5 && !pins) {
            if (store.Add(key, kBytes)) { store.Unpin(key); expected[key].assign(kBytes, 0); }
            else expected.erase(key);
        } else if (action < 7 && !pins) {
            store.Remove(key); expected.erase(key);
        } else if (action < 60 && pinned.size() < 3) {
            if (void* view = store.Pin(key)) {
                CHECK(expected.count(key) && std::memcmp(view, expected[key].data(), kBytes) == 0);
                pinned.push_back({key, view});
            } else CHECK(!expected.count(key));
        } else if (!pinned.empty()) {
            const auto at = random() % pinned.size();
            auto [pinnedKey, view] = pinned[at];
            CHECK(store.Find(pinnedKey)->view == view); // A pinned page does not move.
            const auto offset = random() % kBytes;
            static_cast<std::uint8_t*>(view)[offset] = expected[pinnedKey][offset] = static_cast<std::uint8_t>(random());
            store.Unpin(pinnedKey);
            pinned.erase(pinned.begin() + at);
            if (random() % 2) store.Release(pinnedKey);
        }
        CHECK(store.Views() == static_cast<std::size_t>(state.views) && state.views <= 4);
        CHECK(store.Count() == expected.size() && store.Bytes() == expected.size() * std::uint64_t{kBytes});
    }
    state.noMemory = true;
    CHECK(!store.Add(&state, kBytes) && !store.Find(&state));
    for (auto& key : keys) store.Remove(&key);
    CHECK(state.handles == 0 && state.views == 0 && store.Bytes() == 0);
}

void TestImages() {
    struct Page {};
    struct Image { int texture = 0; };
    ImageList<Page, Image> images;
    Page a, b;
    Node nodes[4] {};
    int movie1, movie2;
    auto* freed = new Image; // Movie 1 goes away while page a stays.
    Image kept, other;
    images.Add(&a, &movie1, freed, &nodes[0]);
    images.Add(&a, &movie2, &kept, &nodes[1]);
    images.Add(&b, &movie1, new Image, &nodes[2]);
    images.Add(&b, &movie2, &other, &nodes[3]);
    images.ForEach(&b, [&](Image* image, Node* node) { if (node == &nodes[2]) delete image; });
    images.RemoveMovie(&movie1);
    delete freed;
    for (Page* page : {&a, &b}) images.ForEach(page, [](Image* image, Node*) { ++image->texture; });
    CHECK(kept.texture == 1 && other.texture == 1);
    images.RemovePage(&a);
    images.ForEach(&a, [](Image*, Node*) { CHECK(false); });
}

int main() {
    TestImages();
    TestPacking();
    TestStore(1000);
    TestStore(3); // Fewer views than allowed fit in the address space.
    std::puts("PASS");
}
