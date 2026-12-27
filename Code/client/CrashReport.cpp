#include <TiltedOnlinePCH.h>
#include <BranchInfo.h>

#include "CrashReport.h"

#include <Windows.h>
#include <DbgHelp.h>

#include <deque>
#include <fstream>

#pragma comment(lib, "dbghelp.lib")

namespace fs = std::filesystem;

namespace
{
constexpr size_t kStackBytes = 0x2000;
constexpr size_t kLogLines = 40;
constexpr size_t kMaxReport = 46 * 1024; // fits one message (64 KB buffer)

// A file mapped for reading. The dumps are around a gigabyte, only the pages that are looked at get loaded.
struct MappedFile
{
    explicit MappedFile(const fs::path& acPath) noexcept
    {
        m_file = CreateFileW(acPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        LARGE_INTEGER size{};
        if (m_file == INVALID_HANDLE_VALUE || !GetFileSizeEx(m_file, &size) || size.QuadPart < 4096)
            return;
        m_mapping = CreateFileMappingW(m_file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!m_mapping)
            return;
        pData = static_cast<uint8_t*>(MapViewOfFile(m_mapping, FILE_MAP_READ, 0, 0, 0));
        Size = static_cast<uint64_t>(size.QuadPart);
    }
    ~MappedFile()
    {
        if (pData)
            UnmapViewOfFile(pData);
        if (m_mapping)
            CloseHandle(m_mapping);
        if (m_file != INVALID_HANDLE_VALUE)
            CloseHandle(m_file);
    }
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    uint8_t* pData{};
    uint64_t Size{};

  private:
    HANDLE m_file{INVALID_HANDLE_VALUE};
    HANDLE m_mapping{};
};

struct Dump
{
    MappedFile& File;
    MINIDUMP_MEMORY_LIST* pMemory{};
    MINIDUMP_MODULE_LIST* pModules{};

    // Checked against the file's size: a dump can be cut off when the game died while writing it
    template <class T> T* At(uint64_t aRva, uint64_t aSize = sizeof(T)) const noexcept { return aRva && aRva + aSize <= File.Size ? reinterpret_cast<T*>(File.pData + aRva) : nullptr; }

    bool Read(uint64_t aAddress, void* apOut, size_t aSize) const noexcept
    {
        for (uint32_t i = 0; pMemory && i < pMemory->NumberOfMemoryRanges; ++i)
        {
            const auto& range = pMemory->MemoryRanges[i];
            if (aAddress < range.StartOfMemoryRange || aAddress + aSize > range.StartOfMemoryRange + range.Memory.DataSize)
                continue;
            const auto* pBytes = At<uint8_t>(range.Memory.Rva + (aAddress - range.StartOfMemoryRange), aSize);
            if (!pBytes)
                return false;
            std::memcpy(apOut, pBytes, aSize);
            return true;
        }
        return false;
    }

    std::string Name(uint64_t aAddress) const noexcept
    {
        for (uint32_t i = 0; pModules && i < pModules->NumberOfModules; ++i)
        {
            const auto& module = pModules->Modules[i];
            if (aAddress < module.BaseOfImage || aAddress >= module.BaseOfImage + module.SizeOfImage)
                continue;
            const auto* pLength = At<uint32_t>(module.ModuleNameRva);
            const auto* pName = pLength && *pLength < 2048 ? At<wchar_t>(module.ModuleNameRva + sizeof(uint32_t), *pLength) : nullptr;
            if (!pName)
                return {};
            // Without the folders: they can hold somebody's name
            const std::wstring_view cPath(pName, *pLength / sizeof(wchar_t));
            const auto cSlash = cPath.find_last_of(L'\\');
            std::string name;
            for (const wchar_t c : cPath.substr(cSlash == std::wstring_view::npos ? 0 : cSlash + 1))
                name.push_back(c < 128 ? static_cast<char>(c) : '?');
            return fmt::format("{}+{:X}", name, aAddress - module.BaseOfImage);
        }
        return {};
    }
};

// The last lines the mod wrote before the crash. Chat and commands stay out, passwords are typed there.
std::string LogBefore(const char* acpMark) noexcept
{
    std::string found;
    for (const char* cName : {"tp_client.1.log", "tp_client.log"})
    {
        std::ifstream file(TiltedPhoques::GetPath() / "logs" / cName);
        std::deque<std::string> last;
        for (std::string line; std::getline(file, line);)
        {
            if (line.find(acpMark) != std::string::npos)
            {
                found.clear();
                for (const auto& entry : last)
                    found += entry + "\n";
            }
            if (line.find("chat") != std::string::npos || line.find("Chat") != std::string::npos || line.find('!') != std::string::npos)
                continue;
            last.push_back(line.substr(0, 220));
            if (last.size() > kLogLines)
                last.pop_front();
        }
    }
    return found;
}
} // namespace

namespace CrashReport
{
std::string LogBeforeHang() noexcept
{
    return LogBefore("HangWatch: the game stands still");
}

fs::path FindDump() noexcept
{
    // Where CrashHandler.cpp puts it
    char path[MAX_PATH]{};
    GetModuleFileNameA(nullptr, path, sizeof(path));
    std::error_code ec;
    fs::path newest;
    fs::file_time_type newestTime{};
    for (const auto& entry : fs::directory_iterator(fs::path(path).parent_path(), ec))
    {
        const auto cName = entry.path().filename().string();
        if (cName.rfind("crash_UTC_", 0) != 0 || entry.path().extension() != ".dmp")
            continue;
        const auto cTime = entry.last_write_time(ec);
        if (newest.empty() || cTime > newestTime)
        {
            newest = entry.path();
            newestTime = cTime;
        }
    }
    return newest;
}

std::string Summarize(const fs::path& acDump) noexcept
{
    MappedFile file(acDump);
    if (!file.pData)
        return {};

    const auto* pHeader = reinterpret_cast<const MINIDUMP_HEADER*>(file.pData);
    Dump dump{file};
    if (pHeader->Signature != MINIDUMP_SIGNATURE)
        return {};
    const auto* pStreams = dump.At<MINIDUMP_DIRECTORY>(pHeader->StreamDirectoryRva, pHeader->NumberOfStreams * sizeof(MINIDUMP_DIRECTORY));
    if (!pStreams)
        return {};
    MINIDUMP_EXCEPTION_STREAM* pException = nullptr;
    for (uint32_t i = 0; i < pHeader->NumberOfStreams; ++i)
    {
        const auto& location = pStreams[i].Location;
        if (pStreams[i].StreamType == ExceptionStream)
            pException = dump.At<MINIDUMP_EXCEPTION_STREAM>(location.Rva);
        else if (pStreams[i].StreamType == MemoryListStream)
            dump.pMemory = dump.At<MINIDUMP_MEMORY_LIST>(location.Rva, location.DataSize);
        else if (pStreams[i].StreamType == ModuleListStream)
            dump.pModules = dump.At<MINIDUMP_MODULE_LIST>(location.Rva, location.DataSize);
    }
    if (!pException)
        return {};

    const auto& record = pException->ExceptionRecord;
    std::string text = fmt::format("{}\nversion now {}\ncode {:X} at {:X} {}\n", acDump.filename().string(), BUILD_COMMIT, record.ExceptionCode, record.ExceptionAddress, dump.Name(record.ExceptionAddress));
    for (uint32_t i = 0; i < record.NumberParameters && i < EXCEPTION_MAXIMUM_PARAMETERS; ++i)
        text += fmt::format("param {:X}\n", record.ExceptionInformation[i]);

    const auto* pContext = dump.At<CONTEXT>(pException->ThreadContext.Rva);
    if (!pContext)
        return text;
    const std::pair<const char*, uint64_t> cRegisters[] = {{"rax", pContext->Rax}, {"rcx", pContext->Rcx}, {"rdx", pContext->Rdx}, {"rbx", pContext->Rbx}, {"rsp", pContext->Rsp}, {"rbp", pContext->Rbp},
                                                           {"rsi", pContext->Rsi}, {"rdi", pContext->Rdi}, {"r8", pContext->R8},   {"r9", pContext->R9},   {"r10", pContext->R10}, {"r11", pContext->R11},
                                                           {"r12", pContext->R12}, {"r13", pContext->R13}, {"r14", pContext->R14}, {"r15", pContext->R15}, {"rip", pContext->Rip}};
    for (const auto& [name, value] : cRegisters)
        text += fmt::format("{} {:X} {}\n", name, value, dump.Name(value));

    const std::string cLog = LogBefore("crash occurred");
    const size_t cRoom = kMaxReport - std::min(kMaxReport / 2, cLog.size());
    text += "stack\n";
    for (size_t offset = 0; offset < kStackBytes && text.size() < cRoom; offset += 8)
    {
        uint64_t value = 0;
        if (!dump.Read(pContext->Rsp + offset, &value, sizeof(value)))
            break;
        if (value < 0x10000)
            continue;
        std::string what = dump.Name(value);
        // Something the game made: its class and, for a form or a reference, its id
        uint8_t object[0x20];
        if (what.empty() && !(value & 7) && dump.Read(value, object, sizeof(object)))
        {
            uint64_t table;
            uint32_t form;
            std::memcpy(&table, object, sizeof(table));
            std::memcpy(&form, object + 0x14, sizeof(form));
            if (const auto cClass = dump.Name(table); !cClass.empty())
                what = fmt::format("object {} form {:X} type {}", cClass, form, object[0x1A]);
        }
        if (!what.empty())
            text += fmt::format("+{:X} {}\n", offset, what);
    }
    text += "log\n" + cLog;
    if (text.size() > kMaxReport)
        text.resize(kMaxReport);
    return text;
}
} // namespace CrashReport
