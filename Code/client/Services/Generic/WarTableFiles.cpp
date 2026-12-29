#include <TiltedOnlinePCH.h>

#include <TiltedCore/Filesystem.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

// The War Table's screen travels inside the program, so that whoever gets the program update has it too. It is written beside
// the other screen of the mod (UI/) before that one is loaded, and index.html is told to load it.
namespace
{
struct WarTableFile
{
    const char* cpName;
    const unsigned char* pData;
    size_t Size;
};

#include "WarTableFiles.inl"

std::string Read(const std::filesystem::path& acFile)
{
    std::ifstream file(acFile, std::ios::binary);
    return file ? std::string(std::istreambuf_iterator<char>(file), {}) : std::string{};
}

bool Write(const std::filesystem::path& acFile, const char* apData, size_t aSize)
{
    std::ofstream file(acFile, std::ios::binary | std::ios::trunc);
    file.write(apData, static_cast<std::streamsize>(aSize));
    return static_cast<bool>(file);
}
} // namespace

void InstallWarTable() noexcept
{
    try
    {
        const auto cUi = std::filesystem::path(TiltedPhoques::GetPath()) / "UI";
        const auto cFolder = cUi / "wartable";
        std::error_code ec;
        std::filesystem::create_directories(cFolder, ec);
        for (const WarTableFile& file : kWarTableFiles)
        {
            const std::string cThere = Read(cFolder / file.cpName);
            const auto* cpData = reinterpret_cast<const char*>(file.pData);
            if (cThere.size() != file.Size || !std::equal(cThere.begin(), cThere.end(), cpData))
                if (!Write(cFolder / file.cpName, cpData, file.Size))
                    spdlog::warn("War Table: {} can't be written", file.cpName);
        }
        std::string page = Read(cUi / "index.html");
        const size_t cEnd = page.rfind("</body>");
        if (cEnd != std::string::npos && page.find("wartable/wartable.js") == std::string::npos)
        {
            page.insert(cEnd, "<link rel=\"stylesheet\" href=\"wartable/wartable.css\"><script src=\"wartable/data.js\"></script><script src=\"wartable/wartable.js\"></script>");
            if (!Write(cUi / "index.html", page.data(), page.size()))
                spdlog::warn("War Table: the screen's page can't be written");
        }
    }
    catch (const std::exception& e)
    {
        spdlog::warn("War Table: its screen couldn't be put in place: {}", e.what());
    }
}
