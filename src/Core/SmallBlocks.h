#pragma once

// Fast path for the small allocations of the game's main pool. The native
// allocator walks its whole list of free blocks for every request, from the
// lowest address, and a full pool is walked to the end before the overflow
// arenas are tried. Up to 512 bytes, blocks now come from 64 KiB chunks of
// equal-sized blocks: allocate and free take constant time.
//
// The game relies on some native details, kept here: blocks are 32-byte
// aligned, the contents of a freed block stay until it is reused (the free list
// is outside the blocks, and chunks stay for later blocks of the same size), and
// freeing a free block does nothing.
#include <windows.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace HookCrashers::Core::GamePoolExpansion::Detail {

struct SmallBlockPages {
    static void* Reserve(std::size_t size) { return VirtualAlloc(nullptr, size, MEM_RESERVE, PAGE_READWRITE); }
    static bool Commit(void* memory, std::size_t size) { return VirtualAlloc(memory, size, MEM_COMMIT, PAGE_READWRITE) != nullptr; }
    static void Release(void* memory) { VirtualFree(memory, 0, MEM_RELEASE); }
};

template <class Pages = SmallBlockPages>
class SmallBlocks {
public:
    static constexpr std::uint32_t kStep = 32;
    static constexpr std::uint32_t kLargest = 512;
    static constexpr std::uint32_t kChunkBytes = 0x10000;
    static constexpr std::uint32_t kRegionChunks = 64; // Reserved together (4 MiB), so chunks do not scatter in the address space.

    // Null when the size is not small or there is no memory: use the native pool.
    void* Allocate(int size) {
        if (size < 0 || static_cast<std::uint32_t>(size) > kLargest) return nullptr;
        const std::uint32_t kind = size == 0 ? 0 : (static_cast<std::uint32_t>(size) - 1) / kStep;
        Lock lock(m_Lock);
        Chunk* chunk = m_Open[kind];
        if (!chunk && !(chunk = NewChunk(kind))) return nullptr;
        const std::uint32_t index = chunk->freeCount ? chunk->Free()[--chunk->freeCount] : chunk->carved++;
        chunk->used[index >> 5] |= 1u << (index & 31);
        if (++chunk->live == chunk->capacity) Unlink(chunk);
        return chunk->base + index * chunk->blockBytes;
    }
    // False when the address is not one of ours.
    bool Free(void* allocation) {
        const auto address = reinterpret_cast<std::uintptr_t>(allocation);
        if (!m_Chunks[Slot(address)]) return false; // Every free of the game passes here.
        Lock lock(m_Lock);
        Chunk* chunk = m_Chunks[Slot(address)];
        const auto offset = address - reinterpret_cast<std::uintptr_t>(chunk ? chunk->base : nullptr);
        if (!chunk || offset >= kChunkBytes) return false;
        const auto index = static_cast<std::uint32_t>(offset / chunk->blockBytes);
        const std::uint32_t bit = 1u << (index & 31);
        if (offset % chunk->blockBytes || index >= chunk->capacity || !(chunk->used[index >> 5] & bit)) return true;
        chunk->used[index >> 5] &= ~bit;
        chunk->Free()[chunk->freeCount++] = static_cast<std::uint16_t>(index);
        if (chunk->live-- == chunk->capacity) Link(chunk);
        return true;
    }
    void Reset() {
        Lock lock(m_Lock);
        for (auto& chunk : m_Chunks) {
            std::free(const_cast<Chunk*>(chunk));
            chunk = nullptr;
        }
        m_Open = {};
        for (Region* region = m_Regions; region;) {
            Region* next = region->next;
            Pages::Release(region->base);
            std::free(region);
            region = next;
        }
        m_Regions = nullptr;
        m_ChunkCount = 0;
    }
    std::uint32_t Bytes() const { return m_ChunkCount * kChunkBytes; }

private:
    struct Region {
        Region* next;
        std::uint8_t* base;
        std::uint32_t used; // Chunks taken so far.
    };
    struct Chunk {
        std::uint8_t* base;
        Chunk* previous;
        Chunk* next;
        std::uint32_t kind, blockBytes, capacity;
        std::uint32_t live, carved, freeCount;
        std::uint32_t used[kChunkBytes / kStep / 32];
        std::uint16_t* Free() { return reinterpret_cast<std::uint16_t*>(this + 1); } // `capacity` entries.
    };
    class Lock {
    public:
        explicit Lock(SRWLOCK& lock) : m_Lock(lock) { AcquireSRWLockExclusive(&m_Lock); }
        ~Lock() { ReleaseSRWLockExclusive(&m_Lock); }
    private:
        SRWLOCK& m_Lock;
    };
    static std::size_t Slot(std::uintptr_t address) { return (address >> 16) & 0xFFFF; }

    void Link(Chunk* chunk) {
        chunk->previous = nullptr;
        chunk->next = m_Open[chunk->kind];
        if (chunk->next) chunk->next->previous = chunk;
        m_Open[chunk->kind] = chunk;
    }
    void Unlink(Chunk* chunk) {
        if (chunk->previous) chunk->previous->next = chunk->next;
        else m_Open[chunk->kind] = chunk->next;
        if (chunk->next) chunk->next->previous = chunk->previous;
        chunk->previous = chunk->next = nullptr;
    }
    Chunk* NewChunk(std::uint32_t kind) {
        Region* region = m_Regions;
        if (!region || region->used == kRegionChunks) {
            void* memory = Pages::Reserve(std::size_t{kChunkBytes} * kRegionChunks);
            if (!memory) return nullptr;
            region = static_cast<Region*>(std::malloc(sizeof(Region)));
            if (!region) {
                Pages::Release(memory);
                return nullptr;
            }
            *region = {m_Regions, static_cast<std::uint8_t*>(memory), 0};
            m_Regions = region;
        }
        std::uint8_t* base = region->base + std::size_t{region->used} * kChunkBytes;
        const std::uint32_t blockBytes = (kind + 1) * kStep;
        const std::uint32_t capacity = kChunkBytes / blockBytes;
        auto* chunk = static_cast<Chunk*>(std::malloc(sizeof(Chunk) + capacity * sizeof(std::uint16_t)));
        if (!chunk || !Pages::Commit(base, kChunkBytes)) {
            std::free(chunk);
            return nullptr;
        }
        std::memset(chunk, 0, sizeof(Chunk));
        chunk->base = base;
        chunk->kind = kind;
        chunk->blockBytes = blockBytes;
        chunk->capacity = capacity;
        ++region->used;
        m_Chunks[Slot(reinterpret_cast<std::uintptr_t>(base))] = chunk;
        ++m_ChunkCount;
        Link(chunk);
        return chunk;
    }
    SRWLOCK m_Lock = SRWLOCK_INIT;
    std::array<Chunk* volatile, 0x10000> m_Chunks {}; // By address / 64 KiB: the whole 4 GiB.
    std::array<Chunk*, kLargest / kStep> m_Open {};   // Chunks with room, by block size.
    Region* m_Regions = nullptr;
    std::uint32_t m_ChunkCount = 0;
};

} // namespace HookCrashers::Core::GamePoolExpansion::Detail
