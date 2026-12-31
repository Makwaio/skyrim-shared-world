#include <TiltedOnlinePCH.h>
#include <BranchInfo.h>

#include "HangWatch.h"

#include <Windows.h>
#include <Psapi.h>
#include <TlHelp32.h>

#include <atomic>
#include <fstream>
#include <thread>

namespace
{
constexpr uint64_t kStandsStill = 30'000; // ms. A long loading screen still draws frames.
constexpr size_t kMainStack = 0x4000;
constexpr size_t kOtherStack = 0x800;
constexpr size_t kMaxText = 40 * 1024; // one message, with the log lines still to come

std::atomic<uint64_t> s_lastTick{0};
std::atomic<uint32_t> s_mainThread{0};
std::atomic<bool> s_started{false};

std::filesystem::path ReportPath()
{
    return TiltedPhoques::GetPath() / "logs" / "hang.txt";
}

struct Module
{
    uint64_t Base;
    uint64_t Size;
    std::string Name;
};

std::vector<Module> GetModules() noexcept
{
    std::vector<Module> modules;
    HMODULE handles[512];
    DWORD needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), handles, sizeof(handles), &needed))
        return modules;
    for (size_t i = 0; i < std::min<size_t>(needed / sizeof(HMODULE), std::size(handles)); ++i)
    {
        MODULEINFO info{};
        char name[MAX_PATH]{}; // without the folder, that can hold somebody's name
        if (GetModuleInformation(GetCurrentProcess(), handles[i], &info, sizeof(info)) && GetModuleBaseNameA(GetCurrentProcess(), handles[i], name, sizeof(name)))
            modules.push_back({reinterpret_cast<uint64_t>(info.lpBaseOfDll), info.SizeOfImage, name});
    }
    return modules;
}

bool IsCode(uint64_t aAddress) noexcept
{
    MEMORY_BASIC_INFORMATION info{};
    return VirtualQuery(reinterpret_cast<const void*>(aAddress), &info, sizeof(info)) && info.State == MEM_COMMIT &&
           (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

std::string NameOf(const std::vector<Module>& acModules, uint64_t aAddress) noexcept
{
    for (const Module& module : acModules)
    {
        if (aAddress >= module.Base && aAddress < module.Base + module.Size)
            return IsCode(aAddress) ? fmt::format("{}+{:X}", module.Name, aAddress - module.Base) : std::string{};
    }
    return {};
}

// How much of the stack can be read from there
size_t ReadableFrom(uint64_t aAddress, size_t aWanted) noexcept
{
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(reinterpret_cast<const void*>(aAddress), &info, sizeof(info)) || info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return 0;
    const uint64_t cEnd = reinterpret_cast<uint64_t>(info.BaseAddress) + info.RegionSize;
    return std::min<size_t>(aWanted, cEnd - aAddress);
}

std::string DescribeThread(const std::vector<Module>& acModules, uint32_t aThreadId, size_t aWanted) noexcept
{
    static uint64_t s_stack[kMainStack / 8];
    const HANDLE cThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, aThreadId);
    if (!cThread)
        return {};
    CONTEXT context{};
    context.ContextFlags = CONTEXT_FULL;
    size_t read = 0;
    // Nothing in between may take a lock or ask for memory: that thread could be holding it
    if (SuspendThread(cThread) != static_cast<DWORD>(-1))
    {
        if (GetThreadContext(cThread, &context))
        {
            read = ReadableFrom(context.Rsp, aWanted);
            std::memcpy(s_stack, reinterpret_cast<const void*>(context.Rsp), read);
        }
        ResumeThread(cThread);
    }
    CloseHandle(cThread);
    if (!read)
        return {};

    std::string text = fmt::format("thread {}: {}", aThreadId, NameOf(acModules, context.Rip));
    for (size_t i = 0; i < read / 8; ++i)
    {
        if (const std::string cName = s_stack[i] > 0x10000 ? NameOf(acModules, s_stack[i]) : std::string{}; !cName.empty())
            text += " " + cName;
    }
    return text + "\n";
}

void WriteReport(uint64_t aStoodFor) noexcept
{
    const auto cModules = GetModules();
    const uint32_t cMain = s_mainThread;
    std::string text = fmt::format("the game stood still for {} seconds\nversion now {}\nmain ", aStoodFor / 1000, BUILD_COMMIT);
    text += DescribeThread(cModules, cMain, kMainStack);

    std::vector<uint32_t> threads;
    if (const HANDLE cSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); cSnapshot != INVALID_HANDLE_VALUE)
    {
        THREADENTRY32 entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Thread32First(cSnapshot, &entry); more; more = Thread32Next(cSnapshot, &entry))
        {
            if (entry.th32OwnerProcessID == GetCurrentProcessId() && entry.th32ThreadID != GetCurrentThreadId() && entry.th32ThreadID != cMain)
                threads.push_back(entry.th32ThreadID);
        }
        CloseHandle(cSnapshot);
    }
    for (const uint32_t cThread : threads)
    {
        if (text.size() > kMaxText)
            break;
        text += DescribeThread(cModules, cThread, kOtherStack);
    }
    if (text.size() > kMaxText)
        text.resize(kMaxText);
    std::ofstream(ReportPath(), std::ios::binary | std::ios::trunc) << text;
}

// A game that loses the focus while it starts stands still at the main menu until it gets it back, and doesn't get to our
// code that prevents that. The game reads its settings after we started, so this goes on until the first frame.
void KeepGoingInBackground() noexcept
{
    POINTER_SKYRIMSE(uint32_t, bAlwaysActive, 380768);
    *bAlwaysActive = 1;
}

void Watch() noexcept
{
    bool told = false;
    while (true)
    {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        const uint64_t cLast = s_lastTick;
        if (!cLast)
            KeepGoingInBackground();
        const uint64_t cNow = GetTickCount64();
        if (!cLast || cNow - cLast < kStandsStill)
        {
            told = false;
            continue;
        }
        if (told || IsDebuggerPresent())
            continue;
        told = true;
        WriteReport(cNow - cLast);
        HangWatch::LetGoOfInput();
        spdlog::critical("HangWatch: the game stands still"); // last: whoever holds it up may be writing in the log
    }
}
} // namespace

namespace HangWatch
{
void Start() noexcept
{
    if (!s_started.exchange(true))
        std::thread(Watch).detach();
}

void Tick() noexcept
{
    s_mainThread = GetCurrentThreadId();
    s_lastTick = GetTickCount64();
}

std::string TakeReport() noexcept
{
    std::error_code ec;
    const auto cPath = ReportPath();
    if (!std::filesystem::exists(cPath, ec))
        return {};
    std::string text;
    {
        std::ifstream file(cPath, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(file), {});
    }
    std::filesystem::rename(cPath, cPath.parent_path() / "hang_last.txt", ec); // the last one stays, for whoever looks into it
    if (ec)
        std::filesystem::remove(cPath, ec);
    return text;
}

void LetGoOfInput() noexcept
{
    ClipCursor(nullptr);
    const std::pair<int, DWORD> cButtons[] = {{VK_LBUTTON, MOUSEEVENTF_LEFTUP}, {VK_RBUTTON, MOUSEEVENTF_RIGHTUP}, {VK_MBUTTON, MOUSEEVENTF_MIDDLEUP}};
    for (const auto& [key, up] : cButtons)
    {
        if (!(GetAsyncKeyState(key) & 0x8000))
            continue;
        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = up;
        SendInput(1, &input, sizeof(input));
    }
}
} // namespace HangWatch
