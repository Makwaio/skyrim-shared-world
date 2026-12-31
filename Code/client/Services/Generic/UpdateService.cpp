#include <TiltedOnlinePCH.h>
#include <Services/ModKeys.h>

#include <Services/UpdateService.h>
#include <Services/ImguiService.h>
#include <Services/TransportService.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyModPackChunk.h>
#include <Messages/NotifyUpdateChunk.h>
#include <Messages/RequestModPack.h>
#include <Utils.h>
#include <World.h>

#include <BuildInfo.h>
#include <ModPack.h>
#include <UpdatePackage.h>

#include <TiltedCore/Filesystem.hpp>

#include <cryptopp/filters.h>
#include <cryptopp/hex.h>
#include <cryptopp/sha.h>
#include <cryptopp/xed25519.h>
#include <cryptopp/zlib.h>

#include <imgui.h>

#include <filesystem>
#include <fstream>
#include <thread>
#include <unordered_set>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

namespace fs = std::filesystem;

namespace
{
// The other half is private: nobody else can make an update this game takes
constexpr uint8_t kPublicKey[32] = {0x63, 0x89, 0xf4, 0x78, 0x7c, 0x50, 0xdb, 0xd8, 0xb5, 0x78, 0x47, 0xd7, 0x45, 0xa8, 0x08, 0x91,
                                    0x38, 0x15, 0x3e, 0xb5, 0x59, 0xcf, 0x93, 0x58, 0x32, 0x2e, 0x05, 0xc5, 0x89, 0x55, 0x22, 0x4d};
constexpr wchar_t kOldSuffix[] = L".tp-old";
constexpr wchar_t kNewSuffix[] = L".tp-new";

void Show(const std::string& acText) noexcept
{
    spdlog::info("Update: {}", acText);
    QueueMainLoopTask([cText = String(acText.c_str())]() { Utils::ShowHudMessage(cText); });
}

struct NewFile
{
    fs::path Path;
    std::string Data;
};

// Only files in the mod's own folder
bool IsSafePath(const std::string& acPath) noexcept
{
    if (acPath.empty() || acPath.size() > 200 || acPath.front() == '/' || acPath.find("..") != std::string::npos)
        return false;
    return std::all_of(acPath.begin(), acPath.end(), [](const char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_' || c == ' ' || c == '/'; });
}

std::vector<NewFile> Unpack(const std::string& acPackage)
{
    using namespace UpdatePackage;
    const uint32_t cNumber = NumberIn(acPackage);
    if (cNumber <= NumberOf(BUILD_COMMIT))
        throw std::runtime_error("it isn't newer than this one");

    const auto* pData = reinterpret_cast<const CryptoPP::byte*>(acPackage.data());
    const CryptoPP::ed25519::Verifier cVerifier(kPublicKey);
    if (!cVerifier.VerifyMessage(pData + kBodyOffset, acPackage.size() - kBodyOffset, pData + kMagicSize, kSignatureSize))
        throw std::runtime_error("it isn't signed by the maker of this mod");

    const uint32_t cSize = ReadUInt(acPackage, kBodyOffset + sizeof(uint32_t));
    if (cSize > kMaxSize)
        throw std::runtime_error("it's too big");
    std::string raw(cSize, '\0');
    CryptoPP::ZlibDecompressor decompressor;
    decompressor.Put(pData + kHeaderSize, acPackage.size() - kHeaderSize);
    decompressor.MessageEnd();
    if (decompressor.MaxRetrievable() != cSize)
        throw std::runtime_error("it's damaged");
    decompressor.Get(reinterpret_cast<CryptoPP::byte*>(raw.data()), raw.size());

    const fs::path cRoot = TiltedPhoques::GetPath();
    std::vector<NewFile> files;
    for (size_t at = 0; at < raw.size();)
    {
        uint16_t pathSize = 0;
        if (at + sizeof(pathSize) > raw.size())
            throw std::runtime_error("it's damaged");
        std::memcpy(&pathSize, raw.data() + at, sizeof(pathSize));
        at += sizeof(pathSize);
        if (at + pathSize + sizeof(uint32_t) > raw.size())
            throw std::runtime_error("it's damaged");
        const std::string cPath = raw.substr(at, pathSize);
        at += pathSize;
        const uint32_t cFileSize = ReadUInt(raw, at);
        at += sizeof(uint32_t);
        if (cFileSize > raw.size() - at || !IsSafePath(cPath))
            throw std::runtime_error("it's damaged");
        files.push_back({cRoot / fs::path(cPath), raw.substr(at, cFileSize)});
        at += cFileSize;
    }
    if (files.empty())
        throw std::runtime_error("it's empty");
    return files;
}

fs::path With(const fs::path& acPath, const std::wstring& acSuffix)
{
    return fs::path(acPath.wstring() + acSuffix);
}

// Windows doesn't let a running program be overwritten, but it can be renamed. All of the files or none.
void Install(const std::vector<NewFile>& acFiles)
{
    std::error_code ec;
    std::vector<std::pair<fs::path, fs::path>> moved; // where it was, where it is now
    std::vector<fs::path> placed;
    const auto cGiveUp = [&](const char* apWhy)
    {
        std::error_code ignored;
        for (const auto& path : placed)
            fs::remove(path, ignored);
        for (const auto& [from, to] : moved)
            fs::rename(to, from, ignored);
        for (const auto& file : acFiles)
            fs::remove(With(file.Path, kNewSuffix), ignored);
        throw std::runtime_error(apWhy);
    };

    for (const auto& file : acFiles)
    {
        fs::create_directories(file.Path.parent_path(), ec);
        std::ofstream out(With(file.Path, kNewSuffix), std::ios::binary | std::ios::trunc);
        out.write(file.Data.data(), static_cast<std::streamsize>(file.Data.size()));
        out.close();
        if (!out)
            cGiveUp("the files can't be written");
    }
    for (const auto& file : acFiles)
    {
        if (fs::exists(file.Path, ec))
        {
            fs::path old = With(file.Path, kOldSuffix);
            fs::remove(old, ec);
            if (fs::exists(old, ec)) // still running
                old = With(file.Path, L"." + std::to_wstring(GetTickCount64()) + kOldSuffix);
            fs::rename(file.Path, old, ec);
            if (ec)
                cGiveUp("the old files can't be replaced");
            moved.push_back({file.Path, old});
        }
        fs::rename(With(file.Path, kNewSuffix), file.Path, ec);
        if (ec)
            cGiveUp("the new files can't be put in place");
        placed.push_back(file.Path);
    }
}

void RemoveOldFiles() noexcept
{
    std::error_code ec;
    for (fs::directory_iterator it(TiltedPhoques::GetPath(), ec), end; !ec && it != end; it.increment(ec))
    {
        const auto cExtension = it->path().extension();
        std::error_code ignored;
        if (cExtension == kOldSuffix || cExtension == kNewSuffix)
            fs::remove(it->path(), ignored);
    }
}

// Everything in it is signed: the head itself, the files by their hash in it. Never all of it in memory.
void UnpackMods(const uint32_t aNumber)
{
    using namespace ModPack;
    std::error_code ec;
    fs::remove_all(StageFolder(), ec);
    std::ifstream part(PartFile(), std::ios::binary);
    std::string head(kListOffset, '\0');
    if (!part.read(head.data(), static_cast<std::streamsize>(head.size())) || std::memcmp(head.data(), kMagic, kMagicSize) != 0)
        throw std::runtime_error("they're damaged");
    const uint32_t cListSize = UpdatePackage::ReadUInt(head, kHeadOffset + sizeof(uint32_t));
    if (cListSize > kMaxListSize)
        throw std::runtime_error("they're damaged");
    head.resize(kListOffset + cListSize);
    if (!part.read(head.data() + kListOffset, cListSize))
        throw std::runtime_error("they're damaged");
    const auto* pHead = reinterpret_cast<const CryptoPP::byte*>(head.data());
    const CryptoPP::ed25519::Verifier cVerifier(kPublicKey);
    if (!cVerifier.VerifyMessage(pHead + kHeadOffset, head.size() - kHeadOffset, pHead + kMagicSize, kSignatureSize))
        throw std::runtime_error("they aren't signed by the maker of this mod");

    const std::string cText = head.substr(kListOffset);
    ModPack::List list;
    if (!Parse(cText, list) || list.Number != aNumber || UpdatePackage::ReadUInt(head, kHeadOffset) != aNumber)
        throw std::runtime_error("the list in it is wrong");
    uint64_t size = 0;
    for (const auto& file : list.Files)
        size += file.Size;
    fs::create_directories(StageFolder(), ec);
    const auto cSpace = fs::space(Folder(), ec);
    if (size > kMaxSize || (!ec && cSpace.available < size + 200ull * 1024 * 1024))
        throw std::runtime_error("there isn't enough space on the disk");

    std::unordered_set<std::string> present; // those weren't sent
    for (const auto& file : Present(Installed()))
        present.insert(KeyOf(file));
    uint64_t at = head.size();
    std::string buffer(1024 * 1024, '\0');
    for (const auto& file : list.Files)
    {
        part.clear();
        part.seekg(static_cast<std::streamoff>(at));
        at += file.PackedSize;
        if (present.count(KeyOf(file)))
            continue;
        const fs::path cPath = StageFolder() / file.Path;
        fs::create_directories(cPath.parent_path(), ec);
        std::ofstream out(cPath, std::ios::binary | std::ios::trunc);
        CryptoPP::ZlibDecompressor decompressor;
        CryptoPP::SHA256 hash;
        uint64_t written = 0;
        const auto cDrain = [&]()
        {
            while (const size_t cGot = decompressor.Get(reinterpret_cast<CryptoPP::byte*>(buffer.data()), buffer.size()))
            {
                written += cGot;
                if (written > file.Size)
                    throw std::runtime_error("they're damaged");
                hash.Update(reinterpret_cast<const CryptoPP::byte*>(buffer.data()), cGot);
                out.write(buffer.data(), static_cast<std::streamsize>(cGot));
            }
        };
        std::string packed(256 * 1024, '\0');
        for (uint64_t left = file.PackedSize; left;)
        {
            const auto cPiece = static_cast<size_t>(std::min<uint64_t>(left, packed.size()));
            if (!part.read(packed.data(), static_cast<std::streamsize>(cPiece)))
                throw std::runtime_error("they're damaged");
            decompressor.Put(reinterpret_cast<const CryptoPP::byte*>(packed.data()), cPiece);
            cDrain();
            left -= cPiece;
        }
        decompressor.MessageEnd();
        cDrain();
        out.close();
        if (!out)
            throw std::runtime_error("the files can't be written");
        std::string digest(CryptoPP::SHA256::DIGESTSIZE, '\0');
        hash.Final(reinterpret_cast<CryptoPP::byte*>(digest.data()));
        std::string hex;
        CryptoPP::StringSource(digest, true, new CryptoPP::HexEncoder(new CryptoPP::StringSink(hex), false));
        if (written != file.Size || hex != file.Hash)
            throw std::runtime_error("they're damaged");
    }
    // Last: without it the folder counts for nothing
    std::ofstream out(StageFolder() / "mods.txt", std::ios::binary | std::ios::trunc);
    out.write(cText.data(), static_cast<std::streamsize>(cText.size()));
    out.close();
    if (!out)
        throw std::runtime_error("the files can't be written");
}
} // namespace

UpdateService::UpdateService(entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_transport(aTransport)
{
    m_drawConnection = aImgui.OnDraw.connect<&UpdateService::OnDraw>(this);
    m_chunkConnection = aDispatcher.sink<NotifyUpdateChunk>().connect<&UpdateService::OnChunk>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&UpdateService::OnUpdate>(this);
    m_modPackConnection = aDispatcher.sink<NotifyModPackChunk>().connect<&UpdateService::OnModPackChunk>(this);
    RemoveOldFiles();
}

void UpdateService::SendModPackState() noexcept
{
    m_part.close();
    m_packNumber = 0;

    RequestModPack request{};
    // Got it just before this start: when it didn't work, trying again and again won't help
    char done[16]{};
    const DWORD cLength = GetEnvironmentVariableA("STR_PACK_DONE", done, sizeof(done));
    if (cLength && cLength < sizeof(done))
        request.Number = static_cast<uint32_t>(std::strtoul(done, nullptr, 10));
    const ModPack::List cInstalled = ModPack::Installed();
    const bool cIsMissing = ModPack::IsMissingFiles(cInstalled);
    if (request.Number && (cInstalled.Number != request.Number || cIsMissing))
        Show("The mods of this server couldn't be put in place. Close the game and start it again to try once more.");
    else if (!request.Number && !cIsMissing)
        request.Number = cInstalled.Number;

    std::error_code ec;
    request.PartNumber = ModPack::NumberIn(ModPack::PartFile());
    if (request.PartNumber)
        request.PartSize = fs::file_size(ModPack::PartFile(), ec);
    if (ec)
        request.PartNumber = 0, request.PartSize = 0;
    for (const auto& file : ModPack::Present(cInstalled))
        request.Have.push_back(ModPack::KeyOf(file).c_str());
    m_transport.Send(request);
}

bool UpdateService::IsBusy() const noexcept
{
    const State cState = m_state;
    if (cState == State::Installing || cState == State::Installed || cState == State::Restarting)
        Show("The update is ready. Press F7 to start again now, or close the game when you like.");
    else if (m_lastPiece != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() - m_lastPiece < 20s && m_transport.IsConnected())
        Show(m_left ? fmt::format("Still downloading the mods, {} MB to go. No need to connect again.", (uint64_t{m_left} * ModPack::kChunkSize >> 20) + 1) : std::string("Still downloading the update. No need to connect again."));
    else
        return false;
    return true;
}

void UpdateService::OnModPackChunk(const NotifyModPackChunk& acMessage) noexcept
{
    const State cState = m_state;
    if (cState != State::Idle && cState != State::Failed)
        return;
    const uint64_t cOffset = static_cast<uint64_t>(acMessage.Index) * ModPack::kChunkSize;
    std::error_code ec;
    if (!m_part.is_open() || acMessage.Number != m_packNumber)
    {
        m_state = State::Idle;
        m_part.close();
        m_part.clear();
        fs::create_directories(ModPack::Folder(), ec);
        // Pieces that are left out stay holes in the file, so it can be written anywhere in it
        if (!acMessage.Index)
            std::ofstream(ModPack::PartFile(), std::ios::binary | std::ios::trunc);
        m_part.open(ModPack::PartFile(), std::ios::binary | std::ios::in | std::ios::out);
        m_packNumber = acMessage.Number;
        m_nextIndex = acMessage.Index;
        m_lastShown = 0;
        m_total = acMessage.Left + 1;
        m_barStart = GetTickCount64();
        Show(fmt::format("This server uses other mods. Getting them ({} MB)...", (uint64_t{m_total} * ModPack::kChunkSize >> 20) + 1));
    }
    if (acMessage.Index < m_nextIndex || acMessage.Index >= acMessage.Count || cOffset > ModPack::kMaxSize)
    {
        spdlog::warn("Mods: piece {} of {} doesn't fit, expected {}", acMessage.Index, acMessage.Count, m_nextIndex);
        return;
    }
    m_part.seekp(static_cast<std::streamoff>(cOffset));
    m_part.write(acMessage.Data.data(), static_cast<std::streamsize>(acMessage.Data.size()));
    if (!m_part || ec)
    {
        Show("The mods of this server can't be saved. Is the disk full?");
        m_part.close();
        m_state = State::Failed;
        m_close = true;
        return;
    }
    m_nextIndex = acMessage.Index + 1;
    m_left = acMessage.Left;
    m_lastPiece = std::chrono::steady_clock::now();
    m_barTotal = uint64_t{m_total} * ModPack::kChunkSize;
    m_barDone = uint64_t{m_total - std::min(m_total, acMessage.Left)} * ModPack::kChunkSize;
    m_barLast = GetTickCount64();
    if (acMessage.Left)
    {
        if (const auto cPercent = static_cast<uint32_t>(uint64_t{m_total - std::min(m_total, acMessage.Left)} * 100 / m_total); cPercent >= m_lastShown + 5)
        {
            m_lastShown = cPercent / 5 * 5;
            Show(fmt::format("Mods: {}%, {} MB to go", m_lastShown, (uint64_t{m_left} * ModPack::kChunkSize >> 20) + 1));
        }
        return;
    }

    m_part.close();
    m_state = State::Installing;
    m_isModPack = true;
    m_close = true;
    std::thread(
        [this, cNumber = acMessage.Number]()
        {
            std::error_code ignored;
            try
            {
                UnpackMods(cNumber);
                m_state = State::Installed;
            }
            catch (const std::exception& acError)
            {
                fs::remove_all(ModPack::StageFolder(), ignored);
                Show(fmt::format("The mods of this server can't be used: {}. Join again to try once more.", acError.what()));
                m_state = State::Failed;
            }
            fs::remove(ModPack::PartFile(), ignored);
        })
        .detach();
}

void UpdateService::OnChunk(const NotifyUpdateChunk& acMessage) noexcept
{
    const State cState = m_state;
    if (cState != State::Idle && cState != State::Failed)
        return;
    if (acMessage.Index == 0)
    {
        m_package.clear();
        m_nextIndex = m_lastShown = 0;
        m_state = State::Idle;
        m_barStart = GetTickCount64();
        Show("This server has a newer version of Skyrim Together. Getting it...");
    }
    if (acMessage.Number <= UpdatePackage::NumberOf(BUILD_COMMIT) || acMessage.Index != m_nextIndex || acMessage.Index >= acMessage.Count ||
        m_package.size() + acMessage.Data.size() > UpdatePackage::kMaxSize)
    {
        spdlog::warn("Update: piece {} of {} for number {} doesn't fit, expected {}", acMessage.Index, acMessage.Count, acMessage.Number, m_nextIndex);
        return;
    }
    m_package.append(acMessage.Data.data(), acMessage.Data.size());
    ++m_nextIndex;
    m_left = 0;
    m_lastPiece = std::chrono::steady_clock::now();
    m_barDone = m_package.size();
    m_barTotal = uint64_t{m_package.size()} * acMessage.Count / m_nextIndex;
    m_barLast = GetTickCount64();
    if (m_nextIndex < acMessage.Count)
    {
        if (const uint32_t cPercent = m_nextIndex * 100 / acMessage.Count; cPercent >= m_lastShown + 25)
        {
            m_lastShown = cPercent / 25 * 25;
            Show(fmt::format("Update: {}%", m_lastShown));
        }
        return;
    }

    m_state = State::Installing;
    m_isModPack = false;
    m_close = true;
    std::thread(
        [this, package = std::move(m_package)]()
        {
            try
            {
                Install(Unpack(package));
                m_state = State::Installed;
            }
            catch (const std::exception& acError)
            {
                Show(fmt::format("Update not installed: {}. Ask the host for the zip.", acError.what()));
                m_state = State::Failed;
            }
        })
        .detach();
    m_package = {};
}

static bool IsRestartKeyDown() noexcept
{
    if (!ModKeys::Code(ModKeys::kUpdate) || !(GetAsyncKeyState(ModKeys::Code(ModKeys::kUpdate)) & 0x8000))
        return false;
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

void UpdateService::OnUpdate(const UpdateEvent&) noexcept
{
    if (m_close)
    {
        m_close = false;
        m_transport.Close();
    }
    const auto cNow = std::chrono::steady_clock::now();
    // Never by itself (29/12): the update waits until the player closes the game and starts it again
    if (m_state == State::Installed)
    {
        m_state = State::Restarting;
        Show("The update is ready. Press F7 to start again now, or close the game when you like.");
    }
    // Only when the player asks for it. After a failed start not again for a day (Restart)
    else if (m_state == State::Restarting && cNow >= m_restartAt && IsRestartKeyDown())
        Restart();
}

// The server restarts soon (GetTickCount64, 0 for no)
static std::atomic<uint64_t> s_restartWarning{};

void WarnRestart(uint32_t aSeconds) noexcept
{
    s_restartWarning = GetTickCount64() + aSeconds * 1000ull;
}

// Since when the player waits for their character (GetTickCount64, 0 for not at all)
static std::atomic<uint64_t> s_characterWait{};

void ShowCharacterWait(bool aIsWaiting) noexcept
{
    if (!aIsWaiting)
        s_characterWait = 0;
    else if (!s_characterWait)
        s_characterWait = GetTickCount64();
}

static void DrawCharacterWait() noexcept
{
    const auto& io = ImGui::GetIO();
    ImFont* pFont = io.Fonts->Fonts.Size > 1 ? io.Fonts->Fonts[1] : ImGui::GetFont();
    const char* pText = "Loading your character, please wait";
    const float cSize = std::max(20.f, io.DisplaySize.y / 24.f);
    const ImVec2 cExtent = pFont->CalcTextSizeA(cSize, FLT_MAX, 0.f, pText);
    const ImVec2 cAt((io.DisplaySize.x - cExtent.x) / 2.f, io.DisplaySize.y * 0.2f);
    auto* pDrawList = ImGui::GetForegroundDrawList();
    pDrawList->AddRectFilled(ImVec2(cAt.x - 18.f, cAt.y - 10.f), ImVec2(cAt.x + cExtent.x + 18.f, cAt.y + cExtent.y + 10.f), IM_COL32(0, 0, 0, 170), 6.f);
    pDrawList->AddText(pFont, cSize, cAt, IM_COL32(240, 240, 240, 255), pText);
}

static void DrawRestart(const std::string& acBelow) noexcept
{
    const auto& io = ImGui::GetIO();
    ImFont* pFont = io.Fonts->Fonts.Size > 1 ? io.Fonts->Fonts[1] : ImGui::GetFont();
    auto* pDrawList = ImGui::GetForegroundDrawList();
    const auto cLine = [&](const std::string& acText, float aSize, float aTop)
    {
        const ImVec2 cSize = pFont->CalcTextSizeA(aSize, FLT_MAX, 0.f, acText.c_str());
        const ImVec2 cAt((io.DisplaySize.x - cSize.x) / 2.f, aTop);
        for (const auto& [x, y] : std::initializer_list<ImVec2>{{-2.f, 0.f}, {2.f, 0.f}, {0.f, -2.f}, {0.f, 2.f}, {2.f, 2.f}, {-2.f, -2.f}})
            pDrawList->AddText(pFont, aSize, ImVec2(cAt.x + x, cAt.y + y), IM_COL32(0, 0, 0, 230), acText.c_str());
        pDrawList->AddText(pFont, aSize, cAt, IM_COL32(255, 30, 30, 255), acText.c_str());
        return aTop + cSize.y;
    };
    const float cBig = std::max(28.f, io.DisplaySize.y / 13.f);
    cLine(acBelow, cBig * 0.45f, cLine("GAME WILL RESTART", cBig, io.DisplaySize.y * 0.18f) + 6.f);
}

// How far the download is, also with the F2 window closed
void UpdateService::OnDraw() noexcept
{
    if (const uint64_t cAt = s_restartWarning, cTime = GetTickCount64(); cAt && cTime < cAt + 20'000)
        DrawRestart(cTime < cAt ? fmt::format("in {} seconds, for an update", (cAt - cTime + 999) / 1000) : std::string("now, for an update"));
    // Not for good, should something never finish
    else if (const uint64_t cSince = s_characterWait; cSince && cTime < cSince + 180'000)
        DrawCharacterWait();

    const uint64_t cNow = GetTickCount64();
    const uint64_t cTotal = m_barTotal;
    const uint64_t cDone = std::min<uint64_t>(m_barDone, cTotal);
    const State cState = m_state;
    const bool cIsInstalling = cState == State::Installing || cState == State::Installed || cState == State::Restarting;
    if (!cTotal || cState == State::Failed || (!cIsInstalling && cNow - m_barLast > 20'000))
        return;

    std::string text;
    if (cIsInstalling)
        text = cState == State::Installing ? "Putting the update in place..." : "Update ready. Press F7 to start again now, or close the game when you like.";
    else
    {
        constexpr double cMegabyte = 1024. * 1024.;
        const double cSeconds = std::max(1., static_cast<double>(cNow - m_barStart) / 1000.);
        const double cSpeed = static_cast<double>(cDone) / cSeconds;
        text = fmt::format("Downloading from the server: {:.0f} of {:.0f} MB", cDone / cMegabyte, std::ceil(cTotal / cMegabyte));
        if (cSeconds > 5. && cSpeed > 1.)
        {
            const auto cLeft = static_cast<uint64_t>((cTotal - cDone) / cSpeed);
            text += cLeft >= 60 ? fmt::format(", about {} min left", (cLeft + 59) / 60) : std::string(", less than a minute left");
        }
    }

    const auto& io = ImGui::GetIO();
    ImFont* pFont = io.Fonts->Fonts.Size > 1 ? io.Fonts->Fonts[1] : ImGui::GetFont();
    const float cFontSize = std::max(16.f, io.DisplaySize.y / 45.f);
    const ImVec2 cSize = pFont->CalcTextSizeA(cFontSize, FLT_MAX, 0.f, text.c_str());
    const float cWidth = std::max(cSize.x, io.DisplaySize.x * 0.35f);
    const ImVec2 cAt((io.DisplaySize.x - cWidth) / 2.f, io.DisplaySize.y * 0.05f);
    const float cBarTop = cAt.y + cSize.y + 8.f;
    const float cBarEnd = cBarTop + cFontSize * 0.6f;
    const float cPart = cIsInstalling ? 1.f : static_cast<float>(static_cast<double>(cDone) / static_cast<double>(cTotal));
    auto* pDrawList = ImGui::GetForegroundDrawList();
    pDrawList->AddRectFilled(ImVec2(cAt.x - 14.f, cAt.y - 10.f), ImVec2(cAt.x + cWidth + 14.f, cBarEnd + 12.f), IM_COL32(0, 0, 0, 170), 6.f);
    pDrawList->AddText(pFont, cFontSize, ImVec2((io.DisplaySize.x - cSize.x) / 2.f, cAt.y), IM_COL32(235, 235, 235, 255), text.c_str());
    pDrawList->AddRectFilled(ImVec2(cAt.x, cBarTop), ImVec2(cAt.x + cWidth, cBarEnd), IM_COL32(70, 70, 70, 255), 3.f);
    pDrawList->AddRectFilled(ImVec2(cAt.x, cBarTop), ImVec2(cAt.x + cWidth * cPart, cBarEnd), IM_COL32(120, 180, 230, 255), 3.f);
}

// The new one waits until this one is gone (Launcher.cpp), then goes back to the same server
void UpdateService::Restart() noexcept
{
    m_restartAt = std::chrono::steady_clock::now() + 24h;
    SetEnvironmentVariableA("STR_WAIT_FOR", std::to_string(GetCurrentProcessId()).c_str());
    // A new version may do better with the same pack
    SetEnvironmentVariableA("STR_PACK_DONE", m_isModPack ? std::to_string(m_packNumber).c_str() : nullptr);
    SetEnvironmentVariableA("STR_AUTOCONNECT", m_transport.GetLastEndpoint().c_str());
    SetEnvironmentVariableA("STR_PASSWORD", m_transport.GetLastServerPassword().c_str());

    const fs::path cRoot = TiltedPhoques::GetPath();
    const std::wstring cExe = (cRoot / "SkyrimTogether.exe").wstring();
    std::wstring line = L"\"" + cExe + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(cExe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, cRoot.c_str(), &startup, &process))
    {
        spdlog::error("Update: couldn't start the new version, error {}", GetLastError());
        Show("Update installed. Close the game and start it again.");
        return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    spdlog::info("Update: starting again");
    spdlog::default_logger()->flush();
    TerminateProcess(GetCurrentProcess(), 0);
}
