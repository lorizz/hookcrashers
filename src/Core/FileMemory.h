#pragma once

// Every open data file (COK6 movies above all) lives in a fixed 16 MiB pool. A
// file that does not fit never loads and the game waits for it forever. Those
// files now get their own pages, given back as soon as the game frees them.
#include "GamePoolExpansionInternal.h"
#include <vector>

namespace HookCrashers::Core::GamePoolExpansion::Detail {

class FileMemory {
public:
    explicit FileMemory(ReserveFn reserve = ReservePages, ReleaseFn release = ReleasePages)
        : m_Reserve(reserve), m_Release(release) {}

    // `peak` is set when the total is the highest so far (for the log).
    void* Allocate(int size, bool& peak) {
        peak = false;
        if (size <= 0) return nullptr;
        void* memory = m_Reserve(static_cast<std::size_t>(size));
        if (!memory) return nullptr;
        AcquireSRWLockExclusive(&m_Lock);
        m_Blocks.push_back({memory, static_cast<std::uint32_t>(size)});
        m_Bytes += static_cast<std::uint32_t>(size);
        if (m_Bytes > m_Peak) {
            m_Peak = m_Bytes;
            peak = true;
        }
        ReleaseSRWLockExclusive(&m_Lock);
        return memory;
    }
    bool Free(void* allocation) {
        // Runs for every free in the game; a block of ours keeps m_Bytes above 0.
        if (!allocation || m_Bytes == 0) return false;
        bool found = false;
        AcquireSRWLockExclusive(&m_Lock);
        for (auto& block : m_Blocks) {
            if (block.memory != allocation) continue;
            m_Bytes -= block.size;
            block = m_Blocks.back();
            m_Blocks.pop_back();
            found = true;
            break;
        }
        ReleaseSRWLockExclusive(&m_Lock);
        if (found) m_Release(allocation);
        return found;
    }
    // Whether Allocate would succeed now.
    bool Fits(std::uint32_t size) {
        if (size == 0 || size > 0x7FFFFFFFu) return false;
        void* memory = m_Reserve(size);
        if (memory) m_Release(memory);
        return memory != nullptr;
    }
    std::uint32_t Bytes() const { return m_Bytes; }

private:
    struct Block { void* memory; std::uint32_t size; };
    ReserveFn m_Reserve;
    ReleaseFn m_Release;
    SRWLOCK m_Lock = SRWLOCK_INIT;
    std::vector<Block> m_Blocks;
    std::uint32_t m_Bytes = 0;
    std::uint32_t m_Peak = 0;
};

} // namespace HookCrashers::Core::GamePoolExpansion::Detail
