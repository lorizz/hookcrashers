// Windows, or any 64-bit system with a stub <windows.h> that has SRWLOCK:
// clang++ -std=c++17 -I<stub> tests/SmallBlocksTests.cpp -o t && ./t
#include "../src/Core/SmallBlocks.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>
#include <unordered_set>
#include <vector>

using namespace HookCrashers::Core::GamePoolExpansion::Detail;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); std::exit(1); } } while (false)

struct TestPages {
    static inline int regions = 0;
    static inline bool noMemory = false;
    static void* Reserve(std::size_t size) {
        if (noMemory) return nullptr;
        ++regions;
        // 64 KiB aligned, as VirtualAlloc.
        auto* raw = static_cast<std::uint8_t*>(std::malloc(size + 0x20000));
        auto* aligned = reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(raw) + 0x1FFFF) & ~std::uintptr_t{0xFFFF});
        reinterpret_cast<void**>(aligned)[-1] = raw;
        return aligned;
    }
    static bool Commit(void*, std::size_t) { return true; }
    static void Release(void* memory) { --regions; std::free(static_cast<void**>(memory)[-1]); }
};

// Port of the native free list (0xDFE70, 0xDFF70): 32-byte header, first fit.
struct Native {
    struct Block { std::uint32_t size, free; Block *previous, *next, *nextFree; };
    std::uint8_t* memory; Block* head;
    explicit Native(std::uint32_t capacity) : memory(static_cast<std::uint8_t*>(std::calloc(1, capacity))), head(reinterpret_cast<Block*>(memory)) { *head = {capacity - 64, 1}; }
    ~Native() { std::free(memory); }
    static constexpr std::uint32_t kHeader = 64; // Pointers are twice as large here.
    void* Allocate(int size) {
        const std::uint32_t need = ((size ? size : 1) + 31) & ~31u;
        for (Block *before = nullptr, *b = head; b; before = b, b = b->nextFree) {
            if (need > b->size) continue;
            Block* after = b->nextFree;
            if (b->size >= need + 2 * kHeader) {
                after = reinterpret_cast<Block*>(reinterpret_cast<std::uint8_t*>(b) + kHeader + need);
                *after = {b->size - need - kHeader, 1, b, b->next, b->nextFree};
                if (b->next) b->next->previous = after;
                b->next = after; b->size = need;
            }
            b->free = 0;
            (before ? before->nextFree : head) = after;
            return reinterpret_cast<std::uint8_t*>(b) + kHeader;
        }
        return nullptr;
    }
    void Free(void* p) {
        auto* b = reinterpret_cast<Block*>(static_cast<std::uint8_t*>(p) - kHeader);
        b->free = 1;
        Block *previous = b->previous, *next = b->next;
        if (previous && previous->free) {
            previous->size += kHeader + b->size; previous->next = next;
            if (next) next->previous = previous;
            b = previous;
        } else {
            Block* before = nullptr;
            for (Block* f = head; f && f < b; f = f->nextFree) before = f;
            b->nextFree = before ? before->nextFree : head;
            (before ? before->nextFree : head) = b;
        }
        if (next && next->free) {
            b->size += kHeader + next->size; b->next = next->next; b->nextFree = next->nextFree;
            if (next->next) next->next->previous = b;
        }
    }
};

using Blocks = SmallBlocks<TestPages>;

void TestBehaviour() {
    static Blocks blocks;
    CHECK(!blocks.Allocate(-1) && !blocks.Allocate(513));
    int local = 0;
    CHECK(!blocks.Free(nullptr) && !blocks.Free(&local));
    auto* zero = static_cast<std::uint8_t*>(blocks.Allocate(0));
    CHECK(zero);
    zero[31] = 7;
    CHECK(blocks.Free(zero) && zero[31] == 7); // Contents stay.
    CHECK(blocks.Free(zero));                  // Twice: nothing happens.
    void* a = blocks.Allocate(32); void* b = blocks.Allocate(32);
    CHECK(a != b);
    CHECK(blocks.Free(static_cast<std::uint8_t*>(a) + 8)); // Not a block: ignored.
    struct Entry { std::uint8_t* p; int size; std::uint8_t tag; };
    std::vector<Entry> live;
    std::unordered_set<void*> addresses;
    std::mt19937 random(3);
    for (int i = 0; i < 400000; ++i) {
        const bool grow = (i / 50000) % 2 == 0;
        if (live.empty() || random() % 10 < (grow ? 7u : 3u)) {
            Entry e {nullptr, static_cast<int>(random() % 513), static_cast<std::uint8_t>(random())};
            e.p = static_cast<std::uint8_t*>(blocks.Allocate(e.size));
            CHECK(e.p && reinterpret_cast<std::uintptr_t>(e.p) % 32 == 0 && addresses.insert(e.p).second);
            std::memset(e.p, e.tag, e.size);
            live.push_back(e);
        } else {
            const auto at = random() % live.size();
            const Entry e = live[at];
            for (int k = 0; k < e.size; ++k) CHECK(e.p[k] == e.tag); // Nobody else wrote here.
            CHECK(blocks.Free(e.p));
            addresses.erase(e.p);
            live[at] = live.back(); live.pop_back();
        }
    }
    blocks.Reset();
    CHECK(blocks.Bytes() == 0 && TestPages::regions == 0);
    TestPages::noMemory = true;
    CHECK(!blocks.Allocate(8));
    TestPages::noMemory = false;
    CHECK(blocks.Allocate(8));
    blocks.Reset();
}

void TestThreads() {
    static Blocks blocks;
    std::vector<std::thread> threads;
    for (int t = 0; t < 6; ++t) threads.emplace_back([t] {
        std::mt19937 random(t);
        std::vector<int*> mine;
        for (int i = 0; i < 100000; ++i) {
            if (mine.size() < 200 || random() % 2) { auto* p = static_cast<int*>(blocks.Allocate(4 + random() % 500)); CHECK(p); *p = t; mine.push_back(p); }
            else { const auto at = random() % mine.size(); CHECK(*mine[at] == t && blocks.Free(mine[at])); mine[at] = mine.back(); mine.pop_back(); }
        }
        for (int* p : mine) CHECK(blocks.Free(p));
    });
    for (auto& t : threads) t.join();
    blocks.Reset();
}

// Same requests to both. The mix of sizes is a guess, not measured in the game.
template <class Allocate, class Free>
double Run(int operations, Allocate allocate, Free free) {
    std::mt19937 random(5);
    std::vector<void*> live;
    for (int i = 0; i < 60000; ++i) live.push_back(allocate(random() % 20 ? 8 + random() % 300 : 600 + random() % 8000));
    for (int i = 0; i < 20000; ++i) { const auto at = random() % live.size(); free(live[at]); live[at] = live.back(); live.pop_back(); }
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < operations; ++i) {
        const auto at = random() % live.size();
        free(live[at]);
        CHECK(live[at] = allocate(random() % 20 ? 8 + random() % 300 : 600 + random() % 8000));
    }
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / operations;
}

int main() {
    TestBehaviour();
    TestThreads();
    constexpr int kOperations = 100000;
    Native plain(256u << 20), behind(256u << 20);
    static Blocks blocks;
    const double before = Run(kOperations, [&](int s) { return plain.Allocate(s); }, [&](void* p) { plain.Free(p); });
    const double after = Run(kOperations, [&](int s) { void* p = blocks.Allocate(s); return p ? p : behind.Allocate(s); },
                             [&](void* p) { if (!blocks.Free(p)) behind.Free(p); });
    std::printf("free + allocate, synthetic mix: native %.0f ns, with small blocks %.0f ns\n", before, after);
    blocks.Reset();
    std::puts("PASS");
}
