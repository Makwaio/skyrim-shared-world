#include "ModPack.h"

#include <TiltedCore/Filesystem.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <unordered_set>

#if _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace ModPack
{
namespace
{
std::string Lower(std::string aText)
{
    std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return aText;
}

std::vector<std::string> Split(const std::string& acText, char aAt)
{
    std::vector<std::string> parts;
    size_t from = 0;
    for (size_t to; (to = acText.find(aAt, from)) != std::string::npos; from = to + 1)
        parts.push_back(acText.substr(from, to - from));
    parts.push_back(acText.substr(from));
    return parts;
}

bool ReadAll(const fs::path& acPath, std::string& aText)
{
    std::ifstream file(acPath, std::ios::binary);
    if (!file)
        return false;
    aText.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

// Never half a file
bool WriteAll(const fs::path& acPath, const std::string& acText)
{
    const fs::path cNew = fs::path(acPath.wstring() + L".tp-new");
    std::error_code ec;
    fs::create_directories(acPath.parent_path(), ec);
    {
        std::ofstream file(cNew, std::ios::binary | std::ios::trunc);
        file.write(acText.data(), static_cast<std::streamsize>(acText.size()));
        file.close();
        if (!file)
            return false;
    }
    fs::rename(cNew, acPath, ec);
    return !ec;
}

fs::path Data()
{
    return fs::path(TiltedPhoques::GetPath()).parent_path();
}

// A player's own copy of something that's in the pack too waits here until the pack is gone
fs::path OwnCopy(const fs::path& acPath)
{
    return fs::path(acPath.wstring() + L".before-together");
}

fs::path PluginsFile()
{
#if _WIN32
    wchar_t folder[MAX_PATH]{};
    const DWORD cLength = GetEnvironmentVariableW(L"LOCALAPPDATA", folder, MAX_PATH);
    if (cLength && cLength < MAX_PATH)
        return fs::path(folder) / L"Skyrim Special Edition" / L"Plugins.txt";
#endif
    return {};
}

bool Contains(const std::vector<std::string>& acNames, const std::string& acLowerName)
{
    return std::any_of(acNames.begin(), acNames.end(), [&](const std::string& acName) { return Lower(acName) == acLowerName; });
}

// The player's own mods keep their places, ours come after them in the pack's order, the same for everybody
bool SwitchOn(const std::vector<std::string>& acOld, const std::vector<std::string>& acNew)
{
    if (acOld.empty() && acNew.empty())
        return true;
    const fs::path cPath = PluginsFile();
    if (cPath.empty())
        return false;
    std::string text;
    const bool cExists = ReadAll(cPath, text);
    std::string result;
    size_t from = 0;
    while (from < text.size())
    {
        size_t to = text.find('\n', from);
        std::string line = text.substr(from, to == std::string::npos ? std::string::npos : to - from);
        from = to == std::string::npos ? text.size() : to + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        const std::string cName = Lower(!line.empty() && line.front() == '*' ? line.substr(1) : line);
        if (!Contains(acOld, cName) && !Contains(acNew, cName))
            result += line + "\r\n";
    }
    for (const auto& name : acNew)
        result += "*" + name + "\r\n";
    if (cExists && result == text)
        return true;
    std::error_code ec;
    if (cExists && !fs::exists(OwnCopy(cPath), ec))
        fs::copy_file(cPath, OwnCopy(cPath), ec);
    return WriteAll(cPath, result);
}

// Our own two, before those of the packs. Without them the world of a shared server can't be loaded, and the installer that
// switches them on is what some antivirus programs block (26/12).
void SwitchOnOwn()
{
    const fs::path cPath = PluginsFile();
    std::error_code ec;
    std::string text;
    if (cPath.empty())
        return;
    const bool cExists = ReadAll(cPath, text);
    if (!cExists && fs::exists(cPath, ec))
        return; // there, but not readable now
    std::string missing;
    for (const std::string name : {"SkyrimTogether.esp", "SkyrimTogetherQuestPatches.esp"})
    {
        if (!fs::exists(Data() / name, ec))
            continue;
        bool isOn = false;
        size_t from = 0;
        while (from < text.size())
        {
            const size_t cEnd = std::min(text.find('\n', from), text.size());
            std::string line = Lower(text.substr(from, cEnd - from));
            while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
                line.pop_back();
            const bool cIsOn = line == "*" + Lower(name);
            if (cIsOn || line == Lower(name))
            {
                isOn = isOn || cIsOn;
                if (!cIsOn)
                {
                    text.erase(from, cEnd - from + (cEnd < text.size() ? 1 : 0));
                    continue;
                }
            }
            from = cEnd + 1;
        }
        if (!isOn)
            missing += "*" + name + "\r\n";
    }
    if (missing.empty())
        return;
    // After the remarks at the top
    size_t at = 0;
    while (at < text.size() && text[at] == '#')
        at = std::min(text.find('\n', at), text.size() - 1) + 1;
    if (at && text[at - 1] != '\n')
        missing = "\r\n" + missing;
    text.insert(at, missing);
    fs::create_directories(cPath.parent_path(), ec);
    WriteAll(cPath, text);
}

bool IsPresent(const std::vector<File>& acPresent, const File& acFile)
{
    const std::string cKey = KeyOf(acFile);
    return std::any_of(acPresent.begin(), acPresent.end(), [&](const File& acOther) { return KeyOf(acOther) == cKey; });
}

// All of it has to be there before anything is touched
bool IsComplete(const List& acOld, const List& acNew)
{
    std::error_code ec;
    const auto cPresent = Present(acOld);
    return std::all_of(acNew.Files.begin(), acNew.Files.end(),
        [&](const File& acFile) { return IsPresent(cPresent, acFile) || (fs::file_size(StageFolder() / acFile.Path, ec) == acFile.Size && !ec); });
}

bool Place(const List& acOld, const List& acNew, std::vector<File>& aFailed)
{
    std::error_code ec;
    const fs::path cData = Data();
    const auto cIsIn = [](const List& acList, const std::string& acPath)
    {
        const std::string cPath = Lower(acPath);
        return std::any_of(acList.Files.begin(), acList.Files.end(), [&](const File& acFile) { return Lower(acFile.Path) == cPath; });
    };
    for (const auto& file : acOld.Files)
    {
        if (cIsIn(acNew, file.Path) || !IsAllowed(file.Path))
            continue;
        const fs::path cPath = cData / file.Path;
        fs::remove(cPath, ec);
        if (fs::exists(OwnCopy(cPath), ec))
            fs::rename(OwnCopy(cPath), cPath, ec);
    }
    const auto cPresent = Present(acOld);
    for (const auto& file : acNew.Files)
    {
        if (IsPresent(cPresent, file))
            continue;
        const fs::path cPath = cData / file.Path;
        fs::create_directories(cPath.parent_path(), ec);
        if (fs::exists(cPath, ec) && !cIsIn(acOld, file.Path) && !fs::exists(OwnCopy(cPath), ec))
            fs::rename(cPath, OwnCopy(cPath), ec);
        ec.clear();
        fs::rename(StageFolder() / file.Path, cPath, ec); // the same disk
        // Go on with the rest: one file in use must not hold back all that come after it
        if (ec)
            aFailed.push_back(file);
    }
    return aFailed.empty();
}
} // namespace

bool IsAllowed(const std::string& acPath) noexcept
{
    if (acPath.empty() || acPath.size() > 200 || acPath.front() == '/' || acPath.find("..") != std::string::npos || acPath.find("//") != std::string::npos)
        return false;
    if (!std::all_of(acPath.begin(), acPath.end(), [](const char c) { return std::isalnum(static_cast<unsigned char>(c)) || std::strchr(".-_ /'()[]&+,!", c) && c; }))
        return false;
    const std::string cPath = Lower(acPath);
    const size_t cDot = cPath.rfind('.');
    if (cDot == std::string::npos)
        return false;
    static constexpr const char* kTypes[] = {"esp", "esm", "esl", "bsa", "pex", "psc", "nif", "dds", "hkx", "tri", "wav", "xwm", "fuz", "lip", "tgv", "swf", "txt", "ini", "json", "xml", "seq", "btr", "bto", "strings", "dlstrings", "ilstrings"};
    if (std::none_of(std::begin(kTypes), std::end(kTypes), [&](const char* apType) { return cPath.compare(cDot + 1, std::string::npos, apType) == 0; }))
        return false;
    static constexpr const char* kNever[] = {"skyrim.", "skyrim -", "update.", "dawnguard.", "hearthfires.", "dragonborn.", "_resourcepack", "marketplacetextures", "cc", "skyrimtogether"};
    return cPath.find('/') != std::string::npos ? cPath.rfind("skyrimtogether", 0) != 0
                                                : std::none_of(std::begin(kNever), std::end(kNever), [&](const char* apStart) { return cPath.rfind(apStart, 0) == 0; });
}

bool Parse(const std::string& acText, List& aList) noexcept
{
    for (std::string line : Split(acText, '\n'))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto cFields = Split(line, '\t');
        if (cFields.size() == 2 && cFields[0] == "number")
            aList.Number = static_cast<uint32_t>(std::strtoul(cFields[1].c_str(), nullptr, 10));
        else if (cFields.size() == 5 && cFields[0] == "file")
        {
            if (!IsAllowed(cFields[1]))
                return false;
            aList.Files.push_back({cFields[1], std::strtoull(cFields[2].c_str(), nullptr, 10), std::strtoull(cFields[3].c_str(), nullptr, 10), cFields[4]});
        }
        else if (cFields.size() == 2 && cFields[0] == "plugin")
        {
            if (!IsAllowed(cFields[1]) || cFields[1].find('/') != std::string::npos)
                return false;
            aList.Plugins.push_back(cFields[1]);
        }
        else if (cFields.size() == 2 && cFields[0] == "event")
            aList.Events.push_back(cFields[1]);
    }
    return aList.Number != 0;
}

std::string Write(const List& acList)
{
    std::string text = "number\t" + std::to_string(acList.Number) + "\n";
    for (const auto& file : acList.Files)
        text += "file\t" + file.Path + "\t" + std::to_string(file.Size) + "\t" + std::to_string(file.PackedSize) + "\t" + file.Hash + "\n";
    for (const auto& name : acList.Plugins)
        text += "plugin\t" + name + "\n";
    return text;
}

uint32_t NumberIn(const fs::path& acPack) noexcept
{
    char head[kListOffset]{};
    std::ifstream file(acPack, std::ios::binary);
    if (!file.read(head, sizeof(head)) || std::memcmp(head, kMagic, kMagicSize) != 0)
        return 0;
    uint32_t number = 0;
    std::memcpy(&number, head + kHeadOffset, sizeof(number));
    return number;
}

// Short, a game sends the server one for every file it has
std::string KeyOf(const File& acFile)
{
    uint64_t sum = 14695981039346656037ull;
    for (const char c : Lower(acFile.Path) + '\n' + acFile.Hash)
        sum = (sum ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    std::string key(16, '0');
    for (size_t i = 0; i < key.size(); ++i)
        key[i] = "0123456789abcdef"[sum >> (60 - 4 * i) & 0xF];
    return key;
}

std::vector<File> Present(const List& acList) noexcept
{
    std::error_code ec;
    std::vector<File> files;
    for (const auto& file : acList.Files)
    {
        if (fs::file_size(Data() / file.Path, ec) == file.Size && !ec)
            files.push_back(file);
    }
    return files;
}

std::vector<uint32_t> NeededPieces(const fs::path& acPack, const std::vector<std::string>& acHave) noexcept
{
    std::ifstream pack(acPack, std::ios::binary);
    std::string text(kListOffset, '\0');
    uint32_t size = 0;
    if (!pack.read(text.data(), static_cast<std::streamsize>(text.size())))
        return {};
    std::memcpy(&size, text.data() + kHeadOffset + sizeof(uint32_t), sizeof(size));
    if (size > kMaxListSize)
        return {};
    text.assign(size, '\0');
    List list;
    if (!pack.read(text.data(), size) || !Parse(text, list))
        return {};

    const std::unordered_set<std::string> cHave(acHave.begin(), acHave.end());
    std::vector<uint32_t> pieces;
    const auto cAdd = [&](const uint64_t aFrom, const uint64_t aTo)
    {
        for (uint64_t i = aFrom / kChunkSize; i * kChunkSize < aTo; ++i)
        {
            if (pieces.empty() || pieces.back() < i)
                pieces.push_back(static_cast<uint32_t>(i));
        }
    };
    uint64_t at = kListOffset + size;
    cAdd(0, at);
    for (const auto& file : list.Files)
    {
        if (!cHave.count(KeyOf(file)))
            cAdd(at, at + file.PackedSize);
        at += file.PackedSize;
    }
    return pieces;
}

fs::path Folder()
{
    return fs::path(TiltedPhoques::GetPath()) / "install";
}

fs::path PartFile()
{
    return Folder() / "mods.part";
}

fs::path StageFolder()
{
    return Folder() / "mods-new";
}

bool HasStaged() noexcept
{
    std::error_code ec;
    return fs::exists(StageFolder() / "mods.txt", ec);
}

List Installed()
{
    List list;
    std::string text;
    if (!ReadAll(Folder() / "mods.txt", text) || !Parse(text, list))
        return {};
    return list;
}

bool IsMissingFiles(const List& acList) noexcept
{
    std::error_code ec;
    return std::any_of(acList.Files.begin(), acList.Files.end(), [&](const File& acFile) { return fs::file_size(Data() / acFile.Path, ec) != acFile.Size || ec; });
}

void OnStart() noexcept
{
    try
    {
        std::error_code ec;
        const List cOld = Installed();
        std::string text;
        List next;
        if (ReadAll(StageFolder() / "mods.txt", text) && Parse(text, next) && IsComplete(cOld, next))
        {
            std::vector<File> failed;
            const bool cPlaced = Place(cOld, next, failed);
            // One that didn't go in is listed with a size it doesn't have, so the next connect fetches it again
            for (const auto& file : failed)
            {
                const std::string cStart = "file\t" + file.Path + "\t";
                const size_t cAt = text.find(cStart);
                if (cAt == std::string::npos)
                    continue;
                const size_t cSize = cAt + cStart.size();
                const size_t cEnd = text.find('\t', cSize);
                if (cEnd != std::string::npos)
                    text.replace(cSize, cEnd - cSize, std::to_string(file.Size + 1));
            }
            // Also when it went wrong halfway: these are the files to take away again later
            WriteAll(Folder() / "mods.txt", text);
            SwitchOn(cOld.Plugins, cPlaced ? next.Plugins : std::vector<std::string>{});
        }
        // The game or a mod manager may have switched them off
        else if (cOld.Number && !IsMissingFiles(cOld))
            SwitchOn(cOld.Plugins, cOld.Plugins);
        fs::remove_all(StageFolder(), ec);
        SwitchOnOwn();
    }
    catch (const std::exception&)
    {
    }
}
} // namespace ModPack
