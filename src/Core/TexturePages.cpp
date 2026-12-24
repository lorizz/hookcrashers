#include "TexturePages.h"
#include "TexturePagesInternal.h"
#include "GamePoolExpansion.h"
#include "Logger.h"
#include "Memory.h"
#include <windows.h>
#include <d3d9.h>
#include <detours.h>
#include <cstring>
#include <utility>

namespace HookCrashers::Core::TexturePages {
namespace {
using namespace Detail;

constexpr std::uintptr_t kInitPageRva = 0x307C0;
constexpr std::uintptr_t kPlaceInPageRva = 0x30980;
constexpr std::uintptr_t kUploadPageRva = 0x30C70;
constexpr std::uintptr_t kDestroyAtlasRva = 0x30F90;
constexpr std::uintptr_t kPlaceRva = 0x310F0;
constexpr std::uintptr_t kResetDeviceRva = 0xF7AB0;
constexpr std::uintptr_t kDrawShapeRva = 0x127A20;
constexpr std::uintptr_t kLoadBitmapRva = 0x122C70;
constexpr std::uintptr_t kQueueShapeRva = 0x127360;
constexpr std::uintptr_t kDestroyMovieRva = 0x121300;
constexpr std::uintptr_t kRendererRva = 0x3610F0; // Pointer; the Direct3D device is at +0xB0.
constexpr std::uintptr_t kPaddingRva = 0x259C40;
constexpr std::uint32_t kFormatArgb = 1;
constexpr std::size_t kMaxViews = 8; // One per thread that fills pages (loader and six shape threads), and a spare.
// In Page::pixels while the page is not mapped: not null, or the game would
// take the page for one that is already in video memory.
void* const kNotMapped = reinterpret_cast<void*>(1);

struct Page {
    Node* root;
    std::uint32_t unknown04[4];
    std::uint32_t width, height; // +0x14
    std::uint32_t format;        // +0x1C
    std::uint32_t unknown20[2];
    void* pixels;                // +0x28; null once the texture is made.
    std::uint32_t unknown2C[2];
    IDirect3DTexture9* texture;  // +0x34
    std::uint32_t unknown38[11];
    std::uint32_t stride, rows;  // +0x64
    std::uint32_t unknown6C[2];
    std::uint8_t flags;          // +0x74; bit 0: has a texture.
};
struct Image {
    std::uint32_t unknown[4];
    std::uint32_t width, height; // +0x10
    std::uint32_t unknown18[2];
    Node* node;                  // +0x20
    std::uint32_t unknown24[3];
    IDirect3DTexture9* texture;  // +0x30
};
struct ListNode { ListNode* next; ListNode* previous; Page* page; };
struct Atlas { std::uint32_t unknown[25]; ListNode* pages; };
struct ShapeJob {
    std::uint8_t unknown[0x240];
    std::uint32_t* target;
    void* scratch;
    Page* page;
    Node* node;
};
static_assert(sizeof(void*) == 4, "Game structures require x86");
static_assert(offsetof(Node, u0) == 0x14 && offsetof(Node, first) == 0x34 && offsetof(Node, second) == 0x38);
static_assert(offsetof(Page, width) == 0x14 && offsetof(Page, format) == 0x1C && offsetof(Page, pixels) == 0x28 &&
              offsetof(Page, texture) == 0x34 && offsetof(Page, stride) == 0x64 && offsetof(Page, flags) == 0x74);
static_assert(offsetof(Image, width) == 0x10 && offsetof(Image, node) == 0x20 && offsetof(Image, texture) == 0x30 && offsetof(Atlas, pages) == 0x64);
static_assert(offsetof(ShapeJob, target) == 0x240 && offsetof(ShapeJob, page) == 0x248 && offsetof(ShapeJob, node) == 0x24C);

struct SectionBackend {
    using Handle = HANDLE;
    HANDLE Create(std::uint32_t bytes) { return CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bytes, nullptr); }
    void* Map(HANDLE handle, std::uint32_t bytes) { return MapViewOfFile(handle, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, bytes); }
    void Unmap(void* view) { UnmapViewOfFile(view); }
    void Close(HANDLE handle) { CloseHandle(handle); }
};

using InitPageFn = Page*(__thiscall*)(Page*, std::uint32_t, std::uint32_t);
using PlaceInPageFn = Node*(__thiscall*)(Page*, Node*, Image*);
using UploadPageFn = void(__fastcall*)(Page*);
using DestroyAtlasFn = void(__fastcall*)(Atlas*);
using PlaceFn = Node*(__thiscall*)(Atlas*, Image*, Page**);
using ResetDeviceFn = int(__fastcall*)(void*);
using DrawShapeFn = void(__fastcall*)(ShapeJob*);
// The two callers of Place; the movie comes first.
using LoadBitmapFn = int(__cdecl*)(void*, void*);
using QueueShapeFn = bool(__stdcall*)(void*, void*, void*, void*, int);
using DestroyMovieFn = void(__fastcall*)(void*);

InitPageFn g_InitPage = nullptr;
PlaceInPageFn g_PlaceInPage = nullptr;
UploadPageFn g_UploadPage = nullptr;
DestroyAtlasFn g_DestroyAtlas = nullptr;
PlaceFn g_Place = nullptr;
ResetDeviceFn g_ResetDevice = nullptr;
DrawShapeFn g_DrawShape = nullptr;
LoadBitmapFn g_LoadBitmap = nullptr;
QueueShapeFn g_QueueShape = nullptr;
DestroyMovieFn g_DestroyMovie = nullptr;
bool g_Installed = false;

SRWLOCK g_Lock = SRWLOCK_INIT; // Never held while the game's own code runs.
PageStore<SectionBackend> g_Store(kMaxViews);
std::unordered_map<Page*, FullSizes> g_FullSizes;
ImageList<Page, Image> g_Images;
std::unordered_map<DWORD, Page*> g_Filling; // The page each thread placed an image in last: it is still copying it.
std::vector<Node*> g_Stack;
bool g_Resetting = false;
std::uint64_t g_ReportedBytes = 0;

// Page being created: read back by TakePageMemory on the same thread.
thread_local void* t_PageMemory = nullptr;
thread_local std::uint32_t t_PageBytes = 0;
thread_local void* t_Movie = nullptr; // Being loaded on this thread.

class Lock {
public:
    Lock() { AcquireSRWLockExclusive(&g_Lock); }
    ~Lock() { ReleaseSRWLockExclusive(&g_Lock); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
};

unsigned FreeAddressMiB() {
    MEMORYSTATUSEX status {};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? static_cast<unsigned>(status.ullAvailVirtual >> 20) : 0;
}
IDirect3DDevice9* Device() {
    const auto* renderer = *reinterpret_cast<std::uint8_t**>(Memory::Va(kRendererRva));
    return renderer ? *reinterpret_cast<IDirect3DDevice9* const*>(renderer + 0xB0) : nullptr;
}
bool IsLost(HRESULT hr) { return hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET; }

std::uint32_t RoundUpToPowerOfTwo(std::uint32_t value) {
    std::uint32_t result = 1;
    while (result < value) result <<= 1;
    return result;
}

void* PinPage(Page* page) {
    void* view = g_Store.Pin(page);
    if (view && page->pixels) page->pixels = view;
    return view;
}
// Page::pixels must not keep an address that is no longer mapped.
void RefreshAddresses() {
    static std::uint64_t seen = 0;
    if (seen == g_Store.Changes()) return; // Runs for every image placed.
    seen = g_Store.Changes();
    g_Store.ForEach([](void* key, auto& stored) {
        auto* page = static_cast<Page*>(key);
        if (page->pixels) page->pixels = stored.view ? stored.view : kNotMapped;
    });
}
void StopFilling(DWORD thread) {
    const auto it = g_Filling.find(thread);
    if (it == g_Filling.end()) return;
    g_Store.Unpin(it->second);
    g_Filling.erase(it);
}

HRESULT CopyPixels(IDirect3DTexture9* target, const Page* page, const void* pixels) {
    D3DLOCKED_RECT locked {};
    HRESULT hr = target->LockRect(0, &locked, nullptr, 0);
    if (FAILED(hr)) return hr;
    const auto* from = static_cast<const std::uint8_t*>(pixels);
    auto* to = static_cast<std::uint8_t*>(locked.pBits);
    const std::size_t rowBytes = std::size_t{page->width} * 4;
    if (static_cast<std::size_t>(locked.Pitch) == rowBytes) {
        std::memcpy(to, from, rowBytes * page->height);
    } else {
        for (std::uint32_t row = 0; row < page->height; ++row) std::memcpy(to + row * locked.Pitch, from + row * rowBytes, rowBytes);
    }
    return target->UnlockRect(0);
}

// A texture in video memory, filled through a temporary one. When video memory
// has no room for it Direct3D manages it, as in the unmodified game.
HRESULT CreateFilled(IDirect3DDevice9* device, const Page* page, const void* pixels, IDirect3DTexture9** result) {
    *result = nullptr;
    IDirect3DTexture9* video = nullptr;
    HRESULT hr = device->CreateTexture(page->width, page->height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &video, nullptr);
    if (SUCCEEDED(hr)) {
        IDirect3DTexture9* source = nullptr;
        hr = device->CreateTexture(page->width, page->height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &source, nullptr);
        if (SUCCEEDED(hr)) hr = CopyPixels(source, page, pixels);
        if (SUCCEEDED(hr)) hr = device->UpdateTexture(source, video);
        if (source) source->Release();
        if (SUCCEEDED(hr)) {
            *result = video;
            return hr;
        }
        video->Release();
    }
    if (IsLost(hr)) return hr;
    IDirect3DTexture9* managed = nullptr;
    hr = device->CreateTexture(page->width, page->height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &managed, nullptr);
    if (SUCCEEDED(hr)) hr = CopyPixels(managed, page, pixels);
    if (FAILED(hr)) {
        if (managed) managed->Release();
        return hr;
    }
    *result = managed;
    return hr;
}

void SetTexture(Page* page, IDirect3DTexture9* texture) {
    page->texture = texture;
    g_Images.ForEach(page, [texture](Image* image, Node* node) {
        if (image->node == node) image->texture = texture; // Else it was placed again since.
    });
}

// Lock held, page stored. On success (or on a lost device: the reset fills it)
// the page counts as made.
HRESULT MakeTexture(Page* page) {
    void* pixels = g_Store.Pin(page);
    if (!pixels) return E_OUTOFMEMORY;
    IDirect3DTexture9* texture = nullptr;
    const HRESULT hr = g_Resetting ? D3DERR_DEVICELOST : CreateFilled(Device(), page, pixels, &texture);
    g_Store.Unpin(page);
    if (SUCCEEDED(hr) || IsLost(hr)) {
        SetTexture(page, texture);
        page->flags |= 1;
        page->pixels = nullptr;
        g_Store.Release(page);
    }
    return hr;
}

Page* __fastcall HookInitPage(Page* page, void*, std::uint32_t width, std::uint32_t height) {
    const auto bytes = std::uint64_t{RoundUpToPowerOfTwo(width)} * RoundUpToPowerOfTwo(height) * 4;
    {
        Lock lock;
        g_FullSizes.erase(page);
        g_Images.RemovePage(page);
        g_Store.Remove(page);
        if (bytes <= 0x10000000 && g_Store.Add(page, static_cast<std::uint32_t>(bytes))) {
            t_PageMemory = g_Store.Find(page)->view;
            t_PageBytes = static_cast<std::uint32_t>(bytes);
        }
        RefreshAddresses();
    }
    Page* result = g_InitPage(page, width, height);
    Lock lock;
    if (auto* stored = g_Store.Find(page)) {
        const bool used = page->pixels == stored->view && page->format == kFormatArgb;
        g_Store.Unpin(page);
        if (!used) {
            // Never expected: the page took memory from the pool, as in the unmodified game.
            g_Store.Remove(page);
        } else if (g_Store.Bytes() >= g_ReportedBytes + 0x10000000) {
            g_ReportedBytes = g_Store.Bytes();
            Logger::Info("Texture pages outside the game's memory: %u, %u MiB; freeAddressMiB=%u",
                         static_cast<unsigned>(g_Store.Count()), static_cast<unsigned>(g_Store.Bytes() >> 20), FreeAddressMiB());
        }
    } else {
        Logger::Warn("Texture page of %u KiB stays in the game's memory; freeAddressMiB=%u",
                     static_cast<unsigned>(bytes >> 10), FreeAddressMiB());
    }
    t_PageMemory = nullptr;
    t_PageBytes = 0;
    return result;
}

// The game searches the tree of every page for every image.
Node* __fastcall HookPlaceInPage(Page* page, void*, Node* node, Image* image) {
    if (!page->pixels) return nullptr;
    if (node != page->root) return g_PlaceInPage(page, node, image);
    const auto padding = *reinterpret_cast<std::uint32_t*>(Memory::Va(kPaddingRva));
    const auto width = image->width + padding, height = image->height + padding;
    Node* leaf = nullptr;
    {
        Lock lock;
        auto& full = g_FullSizes[page];
        if (full.Covers(width, height)) return nullptr;
        leaf = FindLeaf(node, width, height, g_Stack);
        if (!leaf) {
            full.Add(width, height);
            return nullptr;
        }
    }
    return g_PlaceInPage(page, leaf, image); // Splits the leaf and fills in the image.
}

Node* __fastcall HookPlace(Atlas* atlas, void*, Image* image, Page** result) {
    const DWORD thread = GetCurrentThreadId();
    {
        Lock lock;
        StopFilling(thread); // The previous image has been copied.
    }
    Node* node = g_Place(atlas, image, result);
    Page* page = result ? *result : nullptr;
    if (!node || !page) return node;
    Lock lock;
    if (!g_Store.Find(page)) return node;
    const bool mapped = PinPage(page) != nullptr;
    RefreshAddresses();
    if (mapped) {
        g_Filling[thread] = page;
        g_Images.Add(page, t_Movie, image, node);
        return node;
    }
    Logger::Error("Texture page could not be mapped: an image will be missing; freeAddressMiB=%u", FreeAddressMiB());
    node->image = nullptr;
    return nullptr;
}

int __cdecl HookLoadBitmap(void* movie, void* tag) {
    void* const previous = std::exchange(t_Movie, movie);
    const int result = g_LoadBitmap(movie, tag);
    t_Movie = previous;
    return result;
}
bool __stdcall HookQueueShape(void* movie, void* data, void* image, void* bounds, int quality) {
    void* const previous = std::exchange(t_Movie, movie);
    const bool result = g_QueueShape(movie, data, image, bounds, quality);
    t_Movie = previous;
    return result;
}
void __fastcall HookDestroyMovie(void* movie) {
    {
        Lock lock;
        g_Images.RemoveMovie(movie); // Its images are about to be freed.
    }
    g_DestroyMovie(movie);
    GamePoolExpansion::LogUsage(static_cast<std::uint32_t>(g_Store.Bytes() >> 20));
}

// Shapes are drawn later, on other threads, at an address saved when the image
// was placed. The page may be mapped elsewhere by now.
void __fastcall HookDrawShape(ShapeJob* job) {
    Page* page = job->page;
    {
        Lock lock;
        if (g_Store.Find(page)) {
            void* view = PinPage(page);
            RefreshAddresses();
            if (!view) {
                Logger::Error("Texture page could not be mapped: a shape will be missing; freeAddressMiB=%u", FreeAddressMiB());
                return;
            }
            // Texture coordinates are position / size and sizes are powers of two: exact.
            const auto x = static_cast<std::uint32_t>(job->node->u0 * page->stride + 0.5f);
            const auto y = static_cast<std::uint32_t>(job->node->v0 * page->rows + 0.5f);
            job->target = static_cast<std::uint32_t*>(view) + std::size_t{y} * page->stride + x;
        } else {
            page = nullptr;
        }
    }
    g_DrawShape(job);
    if (!page) return;
    Lock lock;
    g_Store.Unpin(page);
}

void __fastcall HookUploadPage(Page* page) {
    HRESULT hr = S_OK;
    {
        Lock lock;
        if (page->pixels && g_Store.Find(page) && Device()) {
            for (auto it = g_Filling.begin(); it != g_Filling.end();) {
                if (it->second != page) { ++it; continue; }
                g_Store.Unpin(page);
                it = g_Filling.erase(it);
            }
            hr = MakeTexture(page);
            RefreshAddresses();
            if (SUCCEEDED(hr) || IsLost(hr)) return;
        } else if (!page->pixels || !g_Store.Find(page)) {
            // Already made, or a page of the unmodified game.
        } else {
            return; // No device yet: the game asks again.
        }
    }
    if (SUCCEEDED(hr)) {
        g_UploadPage(page);
        return;
    }
    static LONG failures = 0;
    if (InterlockedIncrement(&failures) <= 10) {
        Logger::Error("Direct3D could not create a texture page: %ux%u hr=0x%08lX freeAddressMiB=%u pagesMiB=%u",
                      page->width, page->height, static_cast<unsigned long>(hr), FreeAddressMiB(),
                      static_cast<unsigned>(g_Store.Bytes() >> 20));
    }
}

void __fastcall HookDestroyAtlas(Atlas* atlas) {
    {
        Lock lock;
        for (ListNode* item = atlas->pages->next; item != atlas->pages; item = item->next) {
            if (!item->page) continue;
            for (auto it = g_Filling.begin(); it != g_Filling.end();) it = it->second == item->page ? g_Filling.erase(it) : std::next(it);
            g_FullSizes.erase(item->page);
            g_Images.RemovePage(item->page);
            if (!g_Store.Find(item->page)) continue;
            g_Store.Remove(item->page);
            item->page->pixels = nullptr; // Not from the game's allocator. The texture is released by the game.
        }
        if (g_Store.Count() == 0) g_ReportedBytes = 0;
    }
    g_DestroyAtlas(atlas);
}

// Textures in video memory must go before a reset and be filled again after it.
int __fastcall HookResetDevice(void* renderer) {
    {
        Lock lock;
        g_Resetting = true;
        if (auto* device = Device()) {
            device->SetTexture(0, nullptr);
            device->SetTexture(1, nullptr);
        }
        g_Store.ForEach([](void* key, auto&) {
            auto* page = static_cast<Page*>(key);
            if (!page->texture) return;
            page->texture->Release();
            SetTexture(page, nullptr);
        });
    }
    const int result = g_ResetDevice(renderer);
    Lock lock;
    g_Resetting = false;
    unsigned restored = 0, failed = 0;
    std::vector<Page*> pages;
    g_Store.ForEach([&](void* key, auto&) {
        auto* page = static_cast<Page*>(key);
        if (!page->pixels && !page->texture) pages.push_back(page);
    });
    for (Page* page : pages) {
        const HRESULT hr = Device() ? MakeTexture(page) : E_FAIL;
        if (IsLost(hr)) { failed = static_cast<unsigned>(pages.size()) - restored; break; } // The next reset tries again.
        SUCCEEDED(hr) ? ++restored : ++failed;
    }
    RefreshAddresses();
    if (!pages.empty()) {
        Logger::Info("Direct3D reset: %u texture pages restored, %u not; freeAddressMiB=%u", restored, failed, FreeAddressMiB());
    }
    return result;
}

bool Matches(std::uintptr_t rva, std::initializer_list<std::uint8_t> bytes) {
    return std::memcmp(reinterpret_cast<void*>(Memory::Va(rva)), bytes.begin(), bytes.size()) == 0;
}
// Bytes with addresses are left out: Windows may relocate the executable.
bool VerifiedNativeCode() {
    return Matches(kInitPageRva, {0x55,0x8B,0xEC,0x6A,0xFF,0x68}) &&
           Matches(kInitPageRva + 0x25, {0x8B,0xF9,0x80,0x67,0x74,0xFC,0xB8,0x01,0,0,0,0x8B,0x4D,0x08}) &&
           Matches(kPlaceInPageRva, {0x55,0x8B,0xEC,0x6A,0xFF,0x68}) &&
           Matches(kPlaceInPageRva + 0x28, {0x89,0x4D,0xE8,0x83,0x79,0x28,0x00,0x0F,0x84}) &&
           Matches(kUploadPageRva, {0x55,0x8B,0xEC,0x83,0xE4,0xF8,0x83,0xEC,0x08,0x56,0x8B,0xF1,0x57,0x83,0x7E,0x28,0x00}) &&
           Matches(kDestroyAtlasRva, {0x55,0x8B,0xEC,0x6A,0xFF,0x68}) &&
           Matches(kPlaceRva, {0x55,0x8B,0xEC,0x6A,0xFF,0x68}) &&
           Matches(kPlaceRva + 0x26, {0x89,0x4D,0xF0,0x8B,0x5D,0x08,0x8B,0x79,0x64,0x8B,0x55,0x0C}) &&
           Matches(kResetDeviceRva, {0x56,0x8B,0xF1,0xC7,0x05}) &&
           Matches(kDrawShapeRva, {0x55,0x8B,0xEC,0x6A,0xFF,0x68}) &&
           Matches(kDrawShapeRva + 0x28, {0x8B,0xF1,0x8B,0x86,0x3C,0x02,0,0}) &&
           Matches(kLoadBitmapRva, {0x55,0x8B,0xEC,0x83,0xEC,0x44,0xA1}) &&
           Matches(kLoadBitmapRva + 0x10, {0x8B,0x55,0x0C,0x53,0x8B,0x5D,0x08,0x89,0x5D,0xE4}) &&
           Matches(kQueueShapeRva, {0x55,0x8B,0xEC,0x6A,0xFF,0x68}) &&
           Matches(kQueueShapeRva + 0x2D, {0x8B,0x45,0x08,0x8B,0x75,0x14,0x89,0x45,0x8C,0x8B,0x45,0x10}) &&
           Matches(kDestroyMovieRva, {0x55,0x8B,0xEC,0x6A,0xFF,0x68}) &&
           Matches(kDestroyMovieRva + 0x28, {0x8B,0xF9,0x89,0x7D,0xEC,0xC7,0x45,0xFC,0x05,0,0,0,0x8B,0x4F,0x58});
}

template <class F>
bool ForEachHook(F&& f) {
    return f(reinterpret_cast<PVOID*>(&g_InitPage), reinterpret_cast<PVOID>(HookInitPage)) &&
           f(reinterpret_cast<PVOID*>(&g_PlaceInPage), reinterpret_cast<PVOID>(HookPlaceInPage)) &&
           f(reinterpret_cast<PVOID*>(&g_UploadPage), reinterpret_cast<PVOID>(HookUploadPage)) &&
           f(reinterpret_cast<PVOID*>(&g_DestroyAtlas), reinterpret_cast<PVOID>(HookDestroyAtlas)) &&
           f(reinterpret_cast<PVOID*>(&g_Place), reinterpret_cast<PVOID>(HookPlace)) &&
           f(reinterpret_cast<PVOID*>(&g_ResetDevice), reinterpret_cast<PVOID>(HookResetDevice)) &&
           f(reinterpret_cast<PVOID*>(&g_DrawShape), reinterpret_cast<PVOID>(HookDrawShape)) &&
           f(reinterpret_cast<PVOID*>(&g_LoadBitmap), reinterpret_cast<PVOID>(HookLoadBitmap)) &&
           f(reinterpret_cast<PVOID*>(&g_QueueShape), reinterpret_cast<PVOID>(HookQueueShape)) &&
           f(reinterpret_cast<PVOID*>(&g_DestroyMovie), reinterpret_cast<PVOID>(HookDestroyMovie));
}
} // namespace

void* TakePageMemory(int size) {
    if (!t_PageMemory || size < 0 || static_cast<std::uint32_t>(size) != t_PageBytes) return nullptr;
    return std::exchange(t_PageMemory, nullptr);
}

bool Install() {
    if (g_Installed) return true;
    if (!GamePoolExpansion::IsInstalled()) {
        Logger::Warn("Texture pages stay in the game's memory: they need the game pool expansion (game_pool_mib)");
        return false;
    }
    if (!VerifiedNativeCode()) {
        Logger::Warn("Texture pages stay in the game's memory: that code was changed by another mod");
        return false;
    }
    g_InitPage = reinterpret_cast<InitPageFn>(Memory::Va(kInitPageRva));
    g_PlaceInPage = reinterpret_cast<PlaceInPageFn>(Memory::Va(kPlaceInPageRva));
    g_UploadPage = reinterpret_cast<UploadPageFn>(Memory::Va(kUploadPageRva));
    g_DestroyAtlas = reinterpret_cast<DestroyAtlasFn>(Memory::Va(kDestroyAtlasRva));
    g_Place = reinterpret_cast<PlaceFn>(Memory::Va(kPlaceRva));
    g_ResetDevice = reinterpret_cast<ResetDeviceFn>(Memory::Va(kResetDeviceRva));
    g_DrawShape = reinterpret_cast<DrawShapeFn>(Memory::Va(kDrawShapeRva));
    g_LoadBitmap = reinterpret_cast<LoadBitmapFn>(Memory::Va(kLoadBitmapRva));
    g_QueueShape = reinterpret_cast<QueueShapeFn>(Memory::Va(kQueueShapeRva));
    g_DestroyMovie = reinterpret_cast<DestroyMovieFn>(Memory::Va(kDestroyMovieRva));
    if (DetourTransactionBegin() != NO_ERROR) return false;
    std::vector<HANDLE> threads;
    bool ok = ForEachHook([](PVOID* original, PVOID hook) { return DetourAttach(original, hook) == NO_ERROR; });
    if (ok) ok = GamePoolExpansion::EnlistThreads(threads);
    const LONG result = ok ? DetourTransactionCommit() : DetourTransactionAbort();
    for (HANDLE thread : threads) CloseHandle(thread);
    g_Installed = ok && result == NO_ERROR;
    if (g_Installed) Logger::Info("Texture pages: pixels outside the game's 4 GiB, textures in video memory");
    else Logger::Error("Texture page hooks could not be installed, detours=%ld", result);
    return g_Installed;
}

void Shutdown() {
    if (!g_Installed) return;
    // Process exit: Windows reclaims the pages.
    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    ForEachHook([](PVOID* original, PVOID hook) { DetourDetach(original, hook); return true; });
    if (DetourTransactionCommit() == NO_ERROR) g_Installed = false;
}
} // namespace HookCrashers::Core::TexturePages
