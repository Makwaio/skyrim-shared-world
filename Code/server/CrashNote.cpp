// Writes where the server died into crash-server.txt (and a small dump) in its folder.
// The server ended with a memory fault several times and Windows kept no report of it.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

#pragma comment(lib, "dbghelp.lib")

namespace
{
volatile LONG s_written = 0;

void Note(EXCEPTION_POINTERS* apPointers, const char* acpWhy)
{
    if (InterlockedIncrement(&s_written) > 3)
        return;
    FILE* pFile = nullptr;
    if (fopen_s(&pFile, "crash-server.txt", "a") || !pFile)
        return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    CONTEXT context{};
    if (apPointers)
        context = *apPointers->ContextRecord;
    else
        RtlCaptureContext(&context);
    const EXCEPTION_RECORD* pRecord = apPointers ? apPointers->ExceptionRecord : nullptr;
    fprintf(pFile, "\n== %04d-%02d-%02d %02d:%02d:%02d %s code %08lX at %p data %p thread %lu\n", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, acpWhy, pRecord ? pRecord->ExceptionCode : 0ul,
            pRecord ? pRecord->ExceptionAddress : nullptr, pRecord && pRecord->NumberParameters > 1 ? reinterpret_cast<void*>(pRecord->ExceptionInformation[1]) : nullptr, GetCurrentThreadId());
    fflush(pFile);

    const HANDLE cProcess = GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
    static bool s_hasSymbols = false;
    if (!s_hasSymbols)
        s_hasSymbols = SymInitialize(cProcess, nullptr, TRUE);

    STACKFRAME64 frame{};
    frame.AddrPC.Offset = context.Rip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = context.Rbp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = context.Rsp;
    frame.AddrStack.Mode = AddrModeFlat;
    for (int i = 0; i < 40; ++i)
    {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, cProcess, GetCurrentThread(), &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) || !frame.AddrPC.Offset)
            break;
        const DWORD64 cAt = frame.AddrPC.Offset;
        const DWORD64 cBase = SymGetModuleBase64(cProcess, cAt);
        char module[MAX_PATH] = "?";
        if (cBase)
            GetModuleFileNameA(reinterpret_cast<HMODULE>(cBase), module, MAX_PATH);
        const char* cpModule = strrchr(module, '\\');
        cpModule = cpModule ? cpModule + 1 : module;

        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 600] = {};
        SYMBOL_INFO* pSymbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
        pSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        pSymbol->MaxNameLen = 599;
        DWORD64 into = 0;
        const bool cHasName = SymFromAddr(cProcess, cAt, &into, pSymbol);
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD column = 0;
        const bool cHasLine = SymGetLineFromAddr64(cProcess, cAt, &column, &line);
        fprintf(pFile, "  %s+%llX %s %s:%lu\n", cpModule, static_cast<unsigned long long>(cAt - cBase), cHasName ? pSymbol->Name : "?", cHasLine ? line.FileName : "", cHasLine ? line.LineNumber : 0ul);
        fflush(pFile);
    }
    fclose(pFile);

    if (s_written == 1 && apPointers)
    {
        const HANDLE cDump = CreateFileA("crash-server.dmp", GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (cDump != INVALID_HANDLE_VALUE)
        {
            MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), apPointers, FALSE};
            MiniDumpWriteDump(cProcess, GetCurrentProcessId(), cDump, static_cast<MINIDUMP_TYPE>(MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithDataSegs), &info, nullptr, nullptr);
            CloseHandle(cDump);
        }
    }
}

LONG CALLBACK OnFault(EXCEPTION_POINTERS* apPointers)
{
    const DWORD cCode = apPointers->ExceptionRecord->ExceptionCode;
    if (cCode == EXCEPTION_ACCESS_VIOLATION || cCode == EXCEPTION_ILLEGAL_INSTRUCTION || cCode == EXCEPTION_INT_DIVIDE_BY_ZERO || cCode == 0xC0000374ul)
        Note(apPointers, "fault");
    return EXCEPTION_CONTINUE_SEARCH;
}

void OnTerminate()
{
    Note(nullptr, "terminate");
    std::abort();
}
} // namespace

// Called on the server's main thread, more than once is fine
void InstallCrashNote()
{
    static bool s_isIn = false;
    if (s_isIn)
        return;
    s_isIn = true;
    AddVectoredExceptionHandler(1, OnFault);
    std::set_terminate(OnTerminate);
}
