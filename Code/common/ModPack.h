#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Mods by others that everybody on a server needs. The server sends them as one signed pack (mapwork/modpack.py), the game
// unpacks it next to itself and starts again, and before Skyrim starts the files go in its Data folder.
//
// The pack: magic, Ed25519 signature of the head, head (number, size of the list, list), then the files, zlib data each.
// The list, a line each with tabs in it: file <path in Data> <size> <size in the pack> <sha256>, plugin <name>, event <animation event>.
namespace ModPack
{
namespace fs = std::filesystem;

constexpr char kMagic[] = "STMODP01";
constexpr size_t kMagicSize = 8;
constexpr size_t kSignatureSize = 64;
constexpr size_t kHeadOffset = kMagicSize + kSignatureSize;
constexpr size_t kListOffset = kHeadOffset + 2 * sizeof(uint32_t);
constexpr size_t kMaxListSize = 8 * 1024 * 1024;
constexpr uint64_t kMaxSize = 6ull * 1024 * 1024 * 1024;
constexpr size_t kChunkSize = 48 * 1024;

struct File
{
    std::string Path; // in Data, with /
    uint64_t Size{};
    uint64_t PackedSize{};
    std::string Hash;
};

struct List
{
    uint32_t Number{};
    std::vector<File> Files;
    std::vector<std::string> Plugins; // in the order they load
    std::vector<std::string> Events;  // the animations its scripts play, for the other players
};

// What a pack may bring: things the game reads, nothing that runs by itself, nothing of the game's own
bool IsAllowed(const std::string& acPath) noexcept;
bool Parse(const std::string& acText, List& aList) noexcept;
std::string Write(const List& acList);

uint32_t NumberIn(const fs::path& acPack) noexcept; // 0 when it isn't one

// A file at its place with what is in it: both sides use it to tell which files don't have to be sent
std::string KeyOf(const File& acFile);
// What of the installed pack is really there
std::vector<File> Present(const List& acList) noexcept;
// The pieces of a pack somebody with these files needs, in order. Empty when it can't be read.
std::vector<uint32_t> NeededPieces(const fs::path& acPack, const std::vector<std::string>& acHave) noexcept;

fs::path Folder();     // where the parts and the list of what's installed are
fs::path PartFile();   // the download so far
fs::path StageFolder(); // unpacked, not in Data yet
// New mods lie ready that OnStart puts into place
bool HasStaged() noexcept;

// What is installed now, number 0 for nothing
List Installed();
// Something of it is gone, or was never there
bool IsMissingFiles(const List& acList) noexcept;

// Before Skyrim starts: put in place what was unpacked, take away what isn't in it any more, switch its plugins on
void OnStart() noexcept;
} // namespace ModPack
