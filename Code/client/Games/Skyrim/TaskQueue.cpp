#include <TiltedOnlinePCH.h>

#include <atomic>

// Tasks that wait for textures ask to be told when they are there and are put in a queue then. When the answer comes in between, the task is
// done already, but the game queues it all the same and forgets that: its state goes from 5 (done) to 1 (queued) and to 4 (being done), where it
// stays, and whoever waits for it stands still for ever, and the game with them. It happens when many people are loaded at the same time

namespace
{
// Seen from every task: BSTask, with the parts of the game's IOTask that hears about others
struct Task
{
    void** pTable;
    volatile LONG References;
    volatile LONG State; // 0 new, 1 queued, 2 on its way in or out of the queue, 3 taken, 4 being done, 5 done, 6 done and used
};
static_assert(offsetof(Task, State) == 0xC);

constexpr size_t kStart = 9, kIsReady = 10; // in the table of those that wait for others

using TQueue = bool(void* apManager, Task* apTask);
TQueue* RealQueue = nullptr;
void* s_pStart = nullptr;
void* s_pIsReady = nullptr;
std::atomic<uint32_t> s_saved{0};

bool HookQueue(void* apManager, Task* apTask)
{
    if (!apTask || !apTask->pTable || (apTask->pTable[kStart] != s_pStart && apTask->pTable[kIsReady] != s_pIsReady))
        return RealQueue(apManager, apTask);
    for (uint32_t tries = 0;; ++tries)
    {
        const LONG cWas = InterlockedCompareExchange(&apTask->State, 2, 0);
        if (cWas == 0)
        {
            if (RealQueue(apManager, apTask))
                return true;
            InterlockedCompareExchange(&apTask->State, 0, 2); // the caller tries again with another number
            return false;
        }
        if (cWas == 1 || cWas == 2 || cWas == 6)
            return RealQueue(apManager, apTask);
        // Somebody looks whether all of them are there: that takes a moment, and it's 0 again or 4 and 5 after it
        if (cWas == 3 && tries < 20000)
        {
            YieldProcessor();
            continue;
        }
        const uint32_t cCount = ++s_saved;
        if ((cCount & (cCount - 1)) == 0)
            spdlog::info("Loading: a task was done before it was queued, state {}, {} so far", cWas, cCount);
        return true;
    }
}

TiltedPhoques::Initializer s_taskQueueHooks(
    []()
    {
        POINTER_SKYRIMSE(TQueue, s_queue, 75633);
        const VersionDbPtr<uint8_t> cStart(75763), cIsReady(75765);
        s_pStart = cStart.Get();
        s_pIsReady = cIsReady.Get();
        RealQueue = s_queue.Get();
        if (s_pStart && s_pIsReady && RealQueue)
            TP_HOOK(&RealQueue, HookQueue);
        else
            spdlog::error("Loading: this game version has no such queue");
    });
} // namespace
