#pragma once

#include <atomic>
#include <cstdint>

// The game's lists of belongings have no lock. When two threads change those of one person at the same time, one of them can leave an
// empty node behind, and the game's removal never got past that (a guard's arrows, 27/12 19:51). Nobody waits here and nothing is
// changed: it only notices, so that the log can name both.
namespace AtOnce
{
struct Slot
{
    std::atomic<uint32_t> Thread{0}; // 0: free
    std::atomic<const char*> What{nullptr};
    std::atomic<const void*> Who{nullptr};
};

struct Other
{
    uint32_t Thread;
    const char* What; // none: nobody else
};

inline Slot s_slots[32];

class Scope
{
public:
    Scope(const void* apWho, const char* acpWhat, const uint32_t aThread) noexcept
    {
        for (Slot& slot : s_slots)
        {
            uint32_t free = 0;
            if (slot.Thread.load(std::memory_order_relaxed) == 0 && slot.Thread.compare_exchange_strong(free, aThread))
            {
                m_pSlot = &slot;
                break;
            }
        }
        if (!m_pSlot) // so many at once: not worth a word
            return;
        m_pSlot->What = acpWhat;
        m_pSlot->Who = apWho; // first in, then look: one of two sees the other for sure
        for (const Slot& slot : s_slots)
        {
            if (&slot == m_pSlot || slot.Who != apWho)
                continue;
            const uint32_t cThread = slot.Thread;
            const char* cpWhat = slot.What;
            if (cThread != 0 && cThread != aThread && slot.Who == apWho)
                m_other = {cThread, cpWhat};
        }
    }
    ~Scope() noexcept
    {
        if (!m_pSlot)
            return;
        m_pSlot->Who = nullptr;
        m_pSlot->Thread = 0;
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

    const Other& GetOther() const noexcept { return m_other; }

private:
    Slot* m_pSlot{nullptr};
    Other m_other{0, nullptr};
};
} // namespace AtOnce
