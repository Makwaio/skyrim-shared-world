#include <BranchInfo.h>
#include "CrashHandler.h"
#include "HangWatch.h"
#include "SoundGuard.h"
#include <DbgHelp.h>
#include <Windows.h>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <strsafe.h>

using time_point = std::chrono::system_clock::time_point;

std::string SerializeTimePoint(const time_point& time, const std::string& format)
{
    std::time_t tt = std::chrono::system_clock::to_time_t(time);
    std::tm tm = *std::gmtime(&tt); // GMT (UTC)
    // std::tm tm = *std::localtime(&tt); //Locale time-zone, usually UTC by default.
    std::stringstream ss;
    ss << std::put_time(&tm, format.c_str());
    return ss.str();
}

namespace
{
// Another thread can take the NiLight away from a light while Skyrim is drawing with it (seen 27/12 and 28/12, people with torches
// around a door). Reading from nothing then ends the game. It gets a light that shines black instead, for that one frame.
bool GiveDarkLight(PEXCEPTION_POINTERS apInfo) noexcept
{
    const auto& record = *apInfo->ExceptionRecord;
    if (record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record.NumberParameters < 2 || record.ExceptionInformation[0] != 0)
        return false;

    // Position, colours, radius and strength of a NiLight, and nothing else
    const uint64_t cField = record.ExceptionInformation[1];
    if (cField != 0xA0 && cField != 0xA4 && cField != 0xA8 && (cField < 0x10C || cField > 0x158))
        return false;

    // Only where Skyrim draws
    static const uint64_t s_game = reinterpret_cast<uint64_t>(GetModuleHandleA(nullptr));
    const uint64_t cAt = apInfo->ContextRecord->Rip;
    if (cAt < s_game + 0x1400000 || cAt >= s_game + 0x15B0000)
        return false;

    // [register + field], and that register is empty
    const auto* pCode = reinterpret_cast<const uint8_t*>(cAt);
    if (*pCode == 0xF3 || *pCode == 0xF2 || *pCode == 0x66)
        ++pCode;
    uint8_t rex = 0;
    if ((*pCode & 0xF0) == 0x40)
        rex = *pCode++;
    if (*pCode == 0x0F)
        ++pCode;
    ++pCode;
    const uint8_t cMode = *pCode;
    if ((cMode & 0xC0) != 0x80 || (cMode & 7) == 4 || *reinterpret_cast<const uint32_t*>(pCode + 1) != cField)
        return false;

    static float s_dark[0x400 / sizeof(float)]{};
    s_dark[0x128 / sizeof(float)] = 1.f; // radius, gets divided by
    DWORD64* pRegisters = &apInfo->ContextRecord->Rax; // rax, rcx, rdx, rbx, rsp, rbp, rsi, rdi, r8 to r15
    DWORD64& base = pRegisters[(cMode & 7) | ((rex & 1) << 3)];
    if (base != 0)
        return false;
    base = reinterpret_cast<DWORD64>(s_dark);

    static std::atomic<uint32_t> s_count{0};
    if (++s_count <= 5)
        spdlog::warn("A light vanished while it was drawn with, at {:X}: a dark one takes its place", cAt - s_game);
    return true;
}

// group65: in a big battle Skyrim walks through the targets and members of a fighting group while another thread moves the list to a bigger
// place (seen 31/12 with 290 soldiers). The entry it can't read any more counts as nobody, the loop asks for the list anew each time.
bool SkipMovedGroupList(PEXCEPTION_POINTERS apInfo) noexcept
{
    const auto& record = *apInfo->ExceptionRecord;
    if (record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record.NumberParameters < 2 || record.ExceptionInformation[0] != 0)
        return false;

    static const uint64_t s_game = reinterpret_cast<uint64_t>(GetModuleHandleA(nullptr));
    const uint64_t cAt = apInfo->ContextRecord->Rip;
    if (cAt != s_game + 0x8525E4 && cAt != s_game + 0x852664)
        return false;

    // mov ecx, [rsi + rax]: the handle of whoever stands there, 0 is nobody
    const auto* pCode = reinterpret_cast<const uint8_t*>(cAt);
    if (pCode[0] != 0x8B || pCode[1] != 0x0C || pCode[2] != 0x06)
        return false;
    apInfo->ContextRecord->Rcx = 0;
    apInfo->ContextRecord->Rip += 3;

    static std::atomic<uint32_t> s_count{0};
    if (++s_count <= 5)
        spdlog::warn("The list of a fighting group moved while it was read, at {:X}: one entry is skipped", cAt - s_game);
    return true;
}
} // namespace

LONG WINAPI VectoredExceptionHandler(PEXCEPTION_POINTERS pExceptionInfo)
{
    if (GiveDarkLight(pExceptionInfo))
        return EXCEPTION_CONTINUE_EXECUTION;

    if (SkipMovedGroupList(pExceptionInfo))
        return EXCEPTION_CONTINUE_EXECUTION;

    if (SkipStaleSoundOrder(pExceptionInfo))
    {
        static std::atomic<uint32_t> s_count{0};
        if (++s_count <= 5)
            spdlog::warn("The sound library has stopped by itself, an order that was left in its list is skipped. There may be no sound until the game is started again");
        return EXCEPTION_CONTINUE_EXECUTION;
    }

    static int alreadyCrashed = 0;
    auto retval = EXCEPTION_CONTINUE_SEARCH;

    // Serialize 
    static std::mutex singleThreaded;
    const std::lock_guard lock{singleThreaded};

    // Check for severe, not continuable and not software-originated exception
    const DWORD cCode = pExceptionInfo->ExceptionRecord->ExceptionCode;
    constexpr DWORD cHeapCorruption = 0xC0000374;
    if ((cCode == EXCEPTION_ACCESS_VIOLATION || cCode == EXCEPTION_ILLEGAL_INSTRUCTION || cCode == EXCEPTION_PRIV_INSTRUCTION ||
         cCode == EXCEPTION_INT_DIVIDE_BY_ZERO || cCode == cHeapCorruption) &&
        alreadyCrashed++ == 0)
    {
        // The dump takes a while, and what the game holds on to until then blocks the rest of the PC
        HangWatch::LetGoOfInput();
        spdlog::critical (__FUNCTION__ ": crash occurred!"); 
        
        spdlog::error(__FUNCTION__ ": exception code is {:x}, at address {}, flags {:x} ",
                      pExceptionInfo->ExceptionRecord->ExceptionCode,
                      pExceptionInfo->ExceptionRecord->ExceptionAddress,
                      pExceptionInfo->ExceptionRecord->ExceptionFlags);

#if (IS_MASTER)
        volatile static bool bMiniDump = false;
#else
        volatile static bool bMiniDump = true;
#endif
        if (bMiniDump)
        {
            HANDLE hDumpFile = NULL;
            try
            {
                MINIDUMP_EXCEPTION_INFORMATION M;
                char dumpPath[MAX_PATH];

                M.ThreadId = GetCurrentThreadId();
                M.ExceptionPointers = pExceptionInfo;
                M.ClientPointers = 0;

                std::ostringstream oss;
                oss << "crash_" << SerializeTimePoint(std::chrono::system_clock::now(), "UTC_%Y-%m-%d_%H-%M-%S")
                    << ".dmp";

                GetModuleFileNameA(NULL, dumpPath, sizeof(dumpPath));
                std::filesystem::path modulePath(dumpPath);
                auto subPath = modulePath.parent_path();

                CrashHandler::RemovePreviousDump(subPath);

                subPath /= oss.str();

                hDumpFile = CreateFileA(subPath.string().c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                                        FILE_ATTRIBUTE_NORMAL, NULL);

                // baseline settings from https://stackoverflow.com/a/63123214/5273909
                auto dumpSettings = MiniDumpWithDataSegs | MiniDumpWithProcessThreadData | MiniDumpWithHandleData |
                                    MiniDumpWithThreadInfo |
                                    /*
                                    //MiniDumpWithPrivateReadWriteMemory | // this one gens bad dump
                                    MiniDumpWithUnloadedModules |
                                    MiniDumpWithFullMemoryInfo |
                                    MiniDumpWithTokenInformation |
                                    MiniDumpWithPrivateWriteCopyMemory |
                                    */
                                    0;

                MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hDumpFile, (MINIDUMP_TYPE)dumpSettings,
                                  (pExceptionInfo) ? &M : NULL, NULL, NULL);
            }
            catch (...) // Mini-dump is best effort only.
            {
            }

            if (!hDumpFile)
                spdlog::critical(__FUNCTION__ ": coredump may have failed.");
            else
            {
                CloseHandle(hDumpFile);
                spdlog::critical(__FUNCTION__ ": coredump created -> flush logs.");
            }
        }

        // Something in STR breaks top-level unhandled exception filters.
        // The Win API for them is pretty clunky (non-atomic, not chainable), 
        // but they can do some important things. If someone actually set one
        // they probably meant it; make sure it actually runs.
        // This will make more CrashLogger mods work with STR.

        // Get the current unhandled exception filter. If it has changed
        // from when STR started up, invoke it here.
        LPTOP_LEVEL_EXCEPTION_FILTER pCurrentUnhandledExceptionFilter = SetUnhandledExceptionFilter(CrashHandler::GetOriginalUnhandledExceptionFilter());
        SetUnhandledExceptionFilter(pCurrentUnhandledExceptionFilter);
        if (pCurrentUnhandledExceptionFilter != CrashHandler::GetOriginalUnhandledExceptionFilter())
        {
            spdlog::critical(__FUNCTION__ ": UnhandledExceptionFilter() workaround triggered.");

            singleThreaded.unlock();        // Might reenter, but is safe at this point.
            if ((*pCurrentUnhandledExceptionFilter)(pExceptionInfo) == EXCEPTION_CONTINUE_EXECUTION)
                retval = EXCEPTION_CONTINUE_EXECUTION;
            singleThreaded.lock();
        }

        // Not spdlog::shutdown(): the game sometimes gets over it, and the next line logged would then crash it for good
        spdlog::default_logger()->flush();
        HangWatch::LetGoOfInput();
    }
    return retval;
}

LPTOP_LEVEL_EXCEPTION_FILTER CrashHandler::m_pUnhandled;
CrashHandler::CrashHandler()
{
    // Record the original (or as close as we can get) top-level unhandled exception handler.
    // We grab this so we can see if it is changed, presumably by a mod or even graphics drivers.
    // Something in STR breaks unhandled exception handling, so we'll fake it if necessary.
    // This is the only way to get the current setting, but the race is small.
    m_pUnhandled = SetUnhandledExceptionFilter(NULL);
    SetUnhandledExceptionFilter(m_pUnhandled);

    m_handler = AddVectoredExceptionHandler(1, &VectoredExceptionHandler);
}

CrashHandler::~CrashHandler()
{
}

void CrashHandler::RemovePreviousDump(std::filesystem::path path)
{
    for (auto& entry : std::filesystem::directory_iterator(path))
    {
        if (entry.path().string().find("crash") != std::string::npos)
        {
            DeleteFileA(entry.path().string().c_str());
        }
    }
}
