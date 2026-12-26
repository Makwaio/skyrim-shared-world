#include <TiltedOnlinePCH.h>
#include "TiltedOnlineApp.h"
#include <Misc/GameVM.h>
#include <Services/SharedWorldService.h>

#include <atomic>
#include <functional>
#include <vector>

extern std::unique_ptr<TiltedOnlineApp> g_appInstance;

struct Main;

TP_THIS_FUNCTION(TVMUpdate, int, GameVM, float);
TP_THIS_FUNCTION(TMainLoop, short, Main);
TP_THIS_FUNCTION(TVMDestructor, uintptr_t, void);

static TVMUpdate* VMUpdate = nullptr;
static TMainLoop* MainLoop = nullptr;
static TVMDestructor* VMDestructor = nullptr;

// The script engine is updated by a worker thread while the main thread moves the player, loads the map and so on. The mod's
// own update used to run right there, and changed things the main thread was working with: crashes while loading an area
// (0x2BB140) and at login (0x17E8A8 below 0x6D9D50), 25/12. Now it only says that an update is due, and the main thread
// does it at the start of its next frame.
static std::atomic<bool> s_updateDue{false};

int TP_MAKE_THISCALL(HookVMUpdate, GameVM, float a2)
{
    if (apThis->inactive == 0)
        s_updateDue = true;

    return TiltedPhoques::ThisCall(VMUpdate, apThis, a2);
}

// Work for the start of the next frame, on the main thread and outside World::Update. Saving or loading a game from inside
// the script engine's update deadlocks (the save waits on what the update holds).
static std::mutex s_mainLoopTaskLock;
static std::vector<std::function<void()>> s_mainLoopTasks;

void QueueMainLoopTask(std::function<void()> aTask) noexcept
{
    std::scoped_lock lock(s_mainLoopTaskLock);
    s_mainLoopTasks.push_back(std::move(aTask));
}

short TP_MAKE_THISCALL(HookMainLoop, Main)
{
    TP_EMPTY_HOOK_PLACEHOLDER

    std::vector<std::function<void()>> tasks;
    {
        std::scoped_lock lock(s_mainLoopTaskLock);
        tasks.swap(s_mainLoopTasks);
    }
    for (auto& task : tasks)
        task();

    UpdateAutoLoad();

    if (s_updateDue.exchange(false))
        g_appInstance->Update();

    return TiltedPhoques::ThisCall(MainLoop, apThis);
}

uintptr_t TP_MAKE_THISCALL(HookVMDestructor, void)
{
    TP_EMPTY_HOOK_PLACEHOLDER

    return TiltedPhoques::ThisCall(VMDestructor, apThis);
}

static TiltedPhoques::Initializer s_mainHooks(
    []()
    {
        POINTER_SKYRIMSE(TMainLoop, cMainLoop, 36564);
        POINTER_SKYRIMSE(TVMUpdate, cVMUpdate, 53926);
        POINTER_SKYRIMSE(TVMDestructor, cVMDestructor, 40412);

        VMUpdate = cVMUpdate.Get();
        MainLoop = cMainLoop.Get();
        VMDestructor = cVMDestructor.Get();

        TP_HOOK(&VMUpdate, HookVMUpdate);
        TP_HOOK(&MainLoop, HookMainLoop);
        TP_HOOK(&VMDestructor, HookVMDestructor);
    });

