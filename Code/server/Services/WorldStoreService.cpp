#include <Services/BattleService.h>
#include <Services/PrisonService.h>
#include <Services/DragonbornService.h>
#include <Services/WorldStoreService.h>

#include <GameServer.h>
#include <World.h>

#include <Events/PlayerJoinEvent.h>
#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyAccountStatus.h>
#include <Messages/NotifyCharacterData.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyWorldChunk.h>
#include <Messages/NotifyWorldSaveRequest.h>
#include <Messages/RequestCharacterSave.h>
#include <Messages/RequestWorldChunk.h>
#include <Messages/RequestQuestUpdate.h>
#include <Messages/NotifyQuestUpdate.h>
#include <Messages/RequestQuestState.h>
#include <Messages/NotifyQuestState.h>
#include <Messages/RequestQuestRewards.h>
#include <Messages/NotifyQuestRewards.h>
#include <Messages/RequestMapUpdate.h>
#include <Messages/NotifyMapUpdate.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/ActivateRequest.h>

#include <Setting.h>
#include <set>
#include <Components.h>

#include <cryptopp/filters.h>
#include <cryptopp/hex.h>
#include <cryptopp/sha.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <deque>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>
#include <cstdio>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace fs = std::filesystem;

namespace
{
Console::Setting bSharedWorld{"SharedWorld:bEnabled", "One world kept by the server: players log in with !register/!login and never keep their own saves", true};
Console::Setting uWorldSaveSeconds{"SharedWorld:uSaveIntervalSeconds", "How often, in seconds, the world holder saves and uploads the world", 300u};

Console::StringSetting sQuickCast{"Gameplay:sQuickCast", "Players whose favorites hotkeys (1 to 8) cast their spell at once instead of putting it into a hand: login names with commas between them, or all. Empty: nobody", ""};

Console::StringSetting sNoConsole{"Gameplay:sNoConsole", "Players who can't type console commands and have no god mode, whatever bAllowConsoleCommands says: login names with commas between them, or all. Empty: nobody", ""};

constexpr uint8_t kKindSave = 0;
constexpr uint8_t kKindCoSave = 1;
constexpr uint8_t kKindCrash = 2; // not a save: what happened when that player's game crashed
constexpr size_t kCrashReports = 50;
// Clients serialise messages into a 64 KB buffer; one chunk per player each server tick
constexpr size_t kChunkSize = 48 * 1024;
constexpr auto kAfterDownload = std::chrono::seconds(20); // time to load the world and put the character on it
constexpr int kMaxInFlight = 192 * 1024;
// How long a player logging in waits for the holder's fresh upload before getting the last stored world
constexpr auto kFreshWorldTimeout = 90s;
constexpr auto kUploadTimeout = 180s;     // without anything arriving
constexpr auto kCharacterBackupInterval = std::chrono::minutes(10);
constexpr size_t kCharacterBackups = 36;
constexpr size_t kWorldBackups = 10;      // the latest ones, and one for every hour of the last two days
constexpr int64_t kWorldBackupHours = 48;

std::string ToHex(const std::string& acBytes)
{
    std::string out;
    CryptoPP::StringSource source(acBytes, true, new CryptoPP::HexEncoder(new CryptoPP::StringSink(out)));
    return out;
}

constexpr auto kStayLoggedIn = std::chrono::hours(24 * 60); // since they last played

std::string HashToken(const std::string& acToken)
{
    CryptoPP::SHA256 hash;
    std::string digest;
    CryptoPP::StringSource source(acToken, true, new CryptoPP::HashFilter(hash, new CryptoPP::HexEncoder(new CryptoPP::StringSink(digest))));
    return digest;
}

std::string HashPassword(const std::string& acSaltHex, const std::string& acPassword)
{
    // Salted SHA-256, repeated so a stolen players/ folder doesn't give away passwords cheaply
    std::string digest = acSaltHex + ":" + acPassword;
    for (int i = 0; i < 20000; ++i)
    {
        std::string next;
        CryptoPP::SHA256 hash;
        CryptoPP::StringSource source(digest, true, new CryptoPP::HashFilter(hash, new CryptoPP::StringSink(next)));
        digest = std::move(next);
    }
    return ToHex(digest);
}

std::string NewSalt()
{
    std::random_device rd;
    std::string bytes(16, '\0');
    for (auto& c : bytes)
        c = static_cast<char>(rd() & 0xFF);
    return ToHex(bytes);
}

bool ReadFile(const fs::path& acPath, std::string& aOut)
{
    std::ifstream file(acPath, std::ios::binary);
    if (!file)
        return false;
    aOut.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

bool WriteFileAtomic(const fs::path& acPath, const std::string& acData)
{
    std::error_code ec;
    fs::create_directories(acPath.parent_path(), ec);
    const fs::path tmp = acPath.string() + ".tmp";
    bool written = false;
#ifdef _WIN32
    // On the disk before it takes the old file's place: a PC that shuts off a moment later would otherwise be left with
    // an empty file, and an empty character is a lost one
    if (HANDLE hFile = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); hFile != INVALID_HANDLE_VALUE)
    {
        DWORD count = 0;
        written = WriteFile(hFile, acData.data(), static_cast<DWORD>(acData.size()), &count, nullptr) && count == acData.size() && FlushFileBuffers(hFile);
        CloseHandle(hFile);
    }
    // Someone reading the old file (a backup program, a virus scanner) can be in the way for a moment
    bool moved = false;
    for (int i = 0; written && !moved && i < 16; ++i)
    {
        moved = MoveFileExW(tmp.c_str(), acPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        if (!moved)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    written = moved;
#else
    {
        std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
        file.write(acData.data(), static_cast<std::streamsize>(acData.size()));
        written = static_cast<bool>(file);
    }
    if (written)
        fs::rename(tmp, acPath, ec);
    written = written && !ec;
#endif
    if (!written)
        spdlog::error("Shared world: couldn't write {}", acPath.string());
    return written;
}

bool IsCharacter(const std::string& acBlob) noexcept
{
    // Characters start with "STRC" and a version
    return acBlob.size() > 64 && acBlob.compare(0, 4, "STRC") == 0;
}

// A backup folder's files, oldest first (they're named by the second they were made in)
Vector<fs::path> ListBackups(const fs::path& acDir, const char* acpExtension) noexcept
{
    Vector<fs::path> files;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(acDir, ec))
    {
        if (entry.path().extension() == acpExtension && !entry.path().stem().empty() && std::isdigit(static_cast<unsigned char>(entry.path().stem().string()[0])))
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

int64_t UnixSeconds() noexcept
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string LowerCase(std::string aText) noexcept
{
    std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return aText;
}
} // namespace

WorldStoreService::WorldStoreService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WorldStoreService::OnUpdate>(this);
    m_joinConnection = aDispatcher.sink<PlayerJoinEvent>().connect<&WorldStoreService::OnPlayerJoin>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&WorldStoreService::OnPlayerLeave>(this);
    m_chunkConnection = aDispatcher.sink<PacketEvent<RequestWorldChunk>>().connect<&WorldStoreService::OnWorldChunk>(this);
    m_characterConnection = aDispatcher.sink<PacketEvent<RequestCharacterSave>>().connect<&WorldStoreService::OnCharacterSave>(this);
    m_questConnection = aDispatcher.sink<PacketEvent<RequestQuestUpdate>>().connect<&WorldStoreService::OnQuestUpdate>(this);
    m_questStateConnection = aDispatcher.sink<PacketEvent<RequestQuestState>>().connect<&WorldStoreService::OnQuestState>(this);
    m_rewardConnection = aDispatcher.sink<PacketEvent<RequestQuestRewards>>().connect<&WorldStoreService::OnQuestRewards>(this);
    m_mapConnection = aDispatcher.sink<PacketEvent<RequestMapUpdate>>().connect<&WorldStoreService::OnMapUpdate>(this);
    m_deathConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&WorldStoreService::OnDeath>(this);
    m_itemConnection = aDispatcher.sink<PacketEvent<RequestInventoryChanges>>().connect<&WorldStoreService::OnItemMoved>(this);
    m_lockConnection = aDispatcher.sink<PacketEvent<LockChangeRequest>>().connect<&WorldStoreService::OnLockChanged>(this);
    m_activateConnection = aDispatcher.sink<PacketEvent<ActivateRequest>>().connect<&WorldStoreService::OnActivated>(this);

    std::error_code ec;
    fs::create_directories(WorldDir(), ec);
    fs::create_directories(PlayersDir(), ec);
#ifdef _WIN32
    // Two servers can share a port without either noticing: players would end up on one or the other, and both would
    // write to this folder. Windows lets go of the file when the server ends, however it ends.
    static DWORD s_lockError = 0;
    static HANDLE s_lock = [&]() {
        HANDLE hFile = CreateFileW((WorldDir() / "server.lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        s_lockError = hFile == INVALID_HANDLE_VALUE ? GetLastError() : 0;
        return hFile;
    }();
    if (IsEnabled() && (s_lockError == ERROR_SHARING_VIOLATION || s_lockError == ERROR_ACCESS_DENIED))
    {
        spdlog::critical("The server is already running with this world. This second one closes in 10 seconds.");
        spdlog::default_logger()->flush();
        std::this_thread::sleep_for(std::chrono::seconds(10));
        std::_Exit(3);
    }
#endif
    LoadQuestRecord();
    LoadRewards();
    LoadMap();
    LoadResumeTickets();
    spdlog::info("Shared world {}: world folder {}", bSharedWorld ? "on" : "off", WorldDir().string());
}

bool WorldStoreService::IsEnabled() const noexcept
{
    return bSharedWorld;
}

bool WorldStoreService::IsLoggedIn(const Player* apPlayer) const noexcept
{
    if (!apPlayer)
        return false;
    auto it = m_accounts.find(apPlayer->GetConnectionId());
    return it != m_accounts.end() && it->second.LoggedIn;
}

std::string WorldStoreService::AccountOf(const Player* apPlayer) const noexcept
{
    return IsLoggedIn(apPlayer) ? AccountKey(m_accounts.find(apPlayer->GetConnectionId())->second.Name) : std::string{};
}

bool WorldStoreService::IsQuickCaster(const Player* apPlayer) const noexcept
{
    return IsOnList(apPlayer, sQuickCast.c_str());
}

bool WorldStoreService::IsNoConsole(const Player* apPlayer) const noexcept
{
    return IsOnList(apPlayer, sNoConsole.c_str());
}

bool WorldStoreService::IsOnList(const Player* apPlayer, const char* acpNames) const noexcept
{
    const std::string cPlayer = IsLoggedIn(apPlayer) ? AccountKey(m_accounts.find(apPlayer->GetConnectionId())->second.Name) : "";
    std::istringstream names(acpNames);
    for (std::string name; std::getline(names, name, ',');)
    {
        const std::string cName = AccountKey(String(name.c_str()));
        if (cName == "all" || (!cName.empty() && cName == cPlayer))
            return true;
    }
    return false;
}
bool WorldStoreService::IsInWorld(const Player* apPlayer) const noexcept
{
    if (!apPlayer)
        return false;
    const auto it = m_accounts.find(apPlayer->GetConnectionId());
    return it != m_accounts.end() && it->second.LoggedIn && it->second.InWorld;
}

fs::path WorldStoreService::WorldDir() const noexcept
{
    return fs::current_path() / "world";
}

fs::path WorldStoreService::PlayersDir() const noexcept
{
    return fs::current_path() / "world" / "players";
}

bool WorldStoreService::HasWorld() const noexcept
{
    std::error_code ec;
    return fs::exists(WorldDir() / "world.ess", ec);
}

std::string WorldStoreService::AccountKey(const String& acName) noexcept
{
    std::string key;
    for (char c : acName)
    {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')
            key += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return key;
}

Player* WorldStoreService::GetHolder() const noexcept
{
    if (!m_holder)
        return nullptr;
    return PlayerManager::Get()->GetByConnectionId(*m_holder);
}

void WorldStoreService::Reply(Player* apPlayer, const String& acText) const noexcept
{
    NotifyChatMessageBroadcast message{};
    message.MessageType = kSystemMessage;
    message.PlayerName = "World";
    message.ChatMessage = acText;
    apPlayer->Send(message);
}

void WorldStoreService::SendStatus(Player* apPlayer) noexcept
{
    NotifyAccountStatus status{};
    status.LoggedIn = IsLoggedIn(apPlayer);
    status.IsWorldHolder = m_holder && *m_holder == apPlayer->GetConnectionId();
    if (auto it = m_accounts.find(apPlayer->GetConnectionId()); it != m_accounts.end())
    {
        status.AccountName = it->second.Name;
        if (status.LoggedIn)
        {
            const std::string cToken = IssueResumeToken(it->second.Name, it->second.UsedTicket);
            status.ResumeToken = String(cToken.c_str());
        }
    }
    apPlayer->Send(status);
    GameServer::Get()->SendSettings(apPlayer); // some go by the login name
}

std::string WorldStoreService::IssueResumeToken(const String& acAccountName, const std::string& acKeep) noexcept
{
    const auto cNow = std::chrono::system_clock::now();
    // One live code per account and the one they just came back with, and none that ran out
    for (auto it = m_resumeTickets.begin(); it != m_resumeTickets.end();)
    {
        if (cNow > it->second.Expires || (it->first != acKeep && AccountKey(it->second.AccountName) == AccountKey(acAccountName)))
            it = m_resumeTickets.erase(it);
        else
            ++it;
    }

    std::random_device random; // the system's own, a code is as good as a password
    char token[33];
    std::snprintf(token, sizeof(token), "%08x%08x%08x%08x", random(), random(), random(), random());

    ResumeTicket ticket{};
    ticket.AccountName = acAccountName;
    ticket.Expires = cNow + kStayLoggedIn;
    m_resumeTickets[HashToken(token)] = ticket;
    SaveResumeTickets();
    return token;
}

void WorldStoreService::LoadResumeTickets() noexcept
{
    std::string text;
    if (!ReadFile(WorldDir() / "logins.txt", text))
        return;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::string hash, name;
        int64_t expires = 0;
        if (line.empty() || line[0] == '#' || !(fields >> hash >> expires >> name))
            continue;
        ResumeTicket ticket{};
        ticket.AccountName = String(name.c_str());
        ticket.Expires = std::chrono::system_clock::time_point(std::chrono::seconds(expires));
        m_resumeTickets[hash] = ticket;
    }
    spdlog::info("Shared world: {} players stay logged in on their own PC", m_resumeTickets.size());
}

void WorldStoreService::SaveResumeTickets() const noexcept
{
    std::string text = "# Shared world: who stays logged in on their own PC: hash of their code, until when, name. Delete it and everyone types their password once\n";
    for (const auto& [hash, ticket] : m_resumeTickets)
        text += hash + " " + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(ticket.Expires.time_since_epoch()).count()) + " " + ticket.AccountName.c_str() + "\n";
    WriteFileAtomic(WorldDir() / "logins.txt", text);
}

void WorldStoreService::Resume(Player* apPlayer, const std::string& acToken) noexcept
{
    const auto it = m_resumeTickets.find(HashToken(acToken));
    if (it == m_resumeTickets.end() || std::chrono::system_clock::now() > it->second.Expires)
    {
        Reply(apPlayer, "That login ran out. Log in again: !login name password");
        SendStatus(apPlayer);
        return;
    }
    const String cName = it->second.AccountName;

    const ConnectionId_t cId = apPlayer->GetConnectionId();
    DropOtherLogin(cId, AccountKey(cName));

    Account& account = m_accounts[cId];
    account.Name = cName;
    account.LoggedIn = true;
    account.UsedTicket = HashToken(acToken);
    account.WaitingForWorld = false;
    account.InWorld = false;
    // Their character came along: a resync before its first save here would else throw away what they do until it arrives
    account.CharacterInPlay = true;
    spdlog::info("Shared world: {} is back, with the world loaded", cName.c_str());

    // They loaded the latest world just now: if nobody holds it, they do. So does whoever plays on the server's own PC:
    // from there a save arrives in a second or two, from someone else it can take most of a minute of their upload.
    Player* pHolder = GetHolder();
    if (!pHolder)
        m_holder = cId;
    else if (pHolder != apPlayer && IsLocal(apPlayer) && !IsLocal(pHolder))
    {
        spdlog::info("Shared world: {} plays on the server's PC and holds the world from now on, instead of {}", cName.c_str(), pHolder->GetUsername().c_str());
        m_holder = cId;
        m_upload.reset();
        SendStatus(pHolder);
    }
    SendStatus(apPlayer);
}

bool WorldStoreService::IsLocal(const Player* apPlayer) noexcept
{
    const String& cAddress = apPlayer->GetEndPoint();
    return cAddress.find("127.0.0.1") != String::npos || cAddress == "::1";
}

// The same account again, with the right password or code: what's still open is what a crash or a lost connection left
void WorldStoreService::DropOtherLogin(ConnectionId_t aId, const std::string& acKey) noexcept
{
    std::optional<ConnectionId_t> other;
    for (auto it = m_accounts.begin(); it != m_accounts.end(); ++it)
    {
        if (it->first != aId && it->second.LoggedIn && AccountKey(it->second.Name) == acKey)
            other = it->first;
    }
    if (!other)
        return;
    spdlog::info("Shared world: {} logged in again, closing the old connection", acKey);
    GameServer::Get()->Kick(*other);
}

void WorldStoreService::OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept
{
    if (!IsEnabled())
        return;

    Player* pPlayer = acEvent.pPlayer;
    m_accounts[pPlayer->GetConnectionId()] = Account{};

    SendStatus(pPlayer);
}

void WorldStoreService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const ConnectionId_t cId = acEvent.pPlayer->GetConnectionId();
    if (const auto it = m_accounts.find(cId); it != m_accounts.end() && it->second.LoggedIn)
    {
        for (auto ticketIt = m_resumeTickets.begin(); ticketIt != m_resumeTickets.end(); ++ticketIt)
        {
            if (AccountKey(ticketIt->second.AccountName) == AccountKey(it->second.Name))
                ticketIt.value().Expires = std::chrono::system_clock::now() + kStayLoggedIn;
        }
        SaveResumeTickets();
    }
    m_accounts.erase(cId);
    m_outgoing.erase(cId);
    ForgetQuestStates(cId);

    if (m_holder && *m_holder == cId)
    {
        spdlog::info("Shared world: holder {} left", acEvent.pPlayer->GetUsername().c_str());
        m_holder.reset();
        m_upload.reset();
        ChooseHolder();
    }
}

bool WorldStoreService::HandleChatCommand(Player* apPlayer, const String& acMessage) noexcept
{
    if (!IsEnabled() || acMessage.empty() || acMessage[0] != '!')
        return false;

    const std::string text(acMessage.c_str(), acMessage.size());
    auto cSpace = text.find(' ');
    const std::string command = LowerCase(text.substr(0, cSpace)); // "!Login": never passed on to everyone's chat
    std::string rest = cSpace == std::string::npos ? std::string{} : text.substr(cSpace + 1);
    cSpace = rest.find(' ');
    const std::string accountName = rest.substr(0, cSpace);
    const std::string argument = cSpace == std::string::npos ? std::string{} : rest.substr(cSpace + 1);

    auto accountIt = m_accounts.find(apPlayer->GetConnectionId());
    if (accountIt == m_accounts.end())
        return false;
    Account& account = accountIt.value();

    if (command == "!ransom") // for a player who is locked up
    {
        if (account.LoggedIn)
            m_world.ctx().at<PrisonService>().Ransom(apPlayer, rest);
        return true;
    }

    if (command == "!missing" || command == "!buyback") // the public notices
    {
        if (account.LoggedIn)
            m_world.ctx().at<BattleService>().Notices(apPlayer, std::string(AccountKey(account.Name).c_str()), rest, command == "!buyback");
        else
            Reply(apPlayer, "Log in first.");
        return true;
    }

    // The War Table speaks this way, what it says is for nobody's chat
    if (command == "!war")
    {
        if (account.LoggedIn)
            m_world.ctx().at<BattleService>().Table(apPlayer, std::string(AccountKey(account.Name).c_str()), rest);
        else
            Reply(apPlayer, "Log in first, then open the War Table again.");
        return true;
    }

    if (command == "!register" || command == "!login")
    {
        if (account.LoggedIn)
        {
            Reply(apPlayer, "You are in already, your game logged you in. Nothing to do, just play.");
            return true;
        }
        const std::string key = AccountKey(String(accountName.c_str()));
        if (key.empty() || key.size() > 32 || argument.empty())
        {
            Reply(apPlayer, command == "!register" ? "Use: !register name password" : "Use: !login name password");
            return true;
        }
        const fs::path accountFile = PlayersDir() / (key + ".account");

        std::error_code ec;
        const bool cExists = fs::exists(accountFile, ec);

        if (command == "!register")
        {
            if (cExists)
            {
                Reply(apPlayer, "That name already has an account. Use !login name password");
                return true;
            }
            if (argument.size() < 4)
            {
                Reply(apPlayer, "Pick a password of at least 4 characters: !register name password");
                return true;
            }
            const std::string salt = NewSalt();
            if (!WriteFileAtomic(accountFile, salt + "\n" + HashPassword(salt, argument) + "\n"))
            {
                Reply(apPlayer, "The server couldn't save your account, ask the host to check its folder.");
                return true;
            }
            spdlog::info("Shared world: {} registered", key);
        }
        else
        {
            std::string contents;
            if (!cExists || !ReadFile(accountFile, contents))
            {
                Reply(apPlayer, "No account with this name yet. Use !register name password");
                return true;
            }
            const auto cLineEnd = contents.find('\n');
            const std::string salt = contents.substr(0, cLineEnd);
            std::string hash = cLineEnd == std::string::npos ? std::string{} : contents.substr(cLineEnd + 1);
            hash.erase(std::remove(hash.begin(), hash.end(), '\n'), hash.end());
            if (HashPassword(salt, argument) != hash)
            {
                spdlog::warn("Shared world: wrong password for {}", key);
                Reply(apPlayer, "Wrong password.");
                return true;
            }
            DropOtherLogin(apPlayer->GetConnectionId(), key);
        }

        Account& own = m_accounts[apPlayer->GetConnectionId()]; // closing the other one may have moved it
        own.Name = String(key.c_str());
        own.LoggedIn = true;
        CompleteLogin(apPlayer);
        return true;
    }

    if (command == "!world")
    {
        const Player* pHolder = GetHolder();
        std::string info = HasWorld() ? "The server has a world." : "The server has no world yet.";
        info += pHolder ? " World holder: " + std::string(pHolder->GetUsername().c_str()) + "." : " Nobody holds the world right now.";
        info += account.LoggedIn ? " You are logged in." : " You are not logged in.";
        Reply(apPlayer, String(info.c_str()));
        return true;
    }

    if (command == "!questsync")
    {
        // Sent by the game itself once the world and the character are in place
        if (account.LoggedIn && !account.WaitingForWorld && m_outgoing.count(apPlayer->GetConnectionId()) == 0)
        {
            account.InWorld = true;
            account.InWorldSince = std::chrono::steady_clock::now();
            // Their game only asks for this once it has the next code
            if (!account.UsedTicket.empty())
            {
                m_resumeTickets.erase(account.UsedTicket);
                account.UsedTicket.clear();
                SaveResumeTickets();
            }
            std::istringstream time(rest); // how old the world is in their game, and its date
            double days = 0.0;
            uint32_t day = 0, month = 0, year = 0;
            if (time >> days >> day >> month >> year)
                m_world.GetCalendarService().OnWorldTime(days, day, month, year);
            ForgetQuestStates(apPlayer->GetConnectionId());
            // In the world now: into the one party everybody in it shares, led by the world holder
            m_world.GetPartyService().JoinSharedParty(apPlayer, m_holder && *m_holder == apPlayer->GetConnectionId());
            SendQuestRecord(apPlayer);
            SendMissingRewards(apPlayer);
            SendGifts(apPlayer);
            SendMap(apPlayer);
            m_world.GetWorldMemoryService().OnPlayerInWorld(apPlayer);
        }
        return true;
    }

    if (command == "!resume")
    {
        // Sent by the game itself when it comes back after loading the world
        if (!account.LoggedIn)
            Resume(apPlayer, accountName);
        return true;
    }

    if (command == "!rejoin")
    {
        // Sent by the game itself when it was started again after a crash: like !login, it needs the world and the character
        if (account.LoggedIn)
            return true;
        const auto it = m_resumeTickets.find(HashToken(accountName));
        if (it == m_resumeTickets.end() || std::chrono::system_clock::now() > it->second.Expires)
        {
            Reply(apPlayer, "Log in to get back in: !login name password");
            return true;
        }
        const String cName = it->second.AccountName;
        const std::string cUsed = it->first;
        DropOtherLogin(apPlayer->GetConnectionId(), AccountKey(cName));
        Account& own = m_accounts[apPlayer->GetConnectionId()];
        own.Name = cName;
        own.LoggedIn = true;
        own.UsedTicket = cUsed;
        CompleteLogin(apPlayer);
        return true;
    }

    if (command == "!logout")
    {
        // To play as somebody else: without a code their game doesn't log them in by itself any more
        if (!account.LoggedIn)
        {
            Reply(apPlayer, "You are not logged in.");
            return true;
        }
        for (auto it = m_resumeTickets.begin(); it != m_resumeTickets.end();)
        {
            if (AccountKey(it->second.AccountName) == AccountKey(account.Name))
                it = m_resumeTickets.erase(it);
            else
                ++it;
        }
        SaveResumeTickets();
        Reply(apPlayer, "This game no longer logs in by itself. Press Disconnect and Connect, then: !login name password");
        return true;
    }

    if (command == "!resync")
    {
        if (!account.LoggedIn)
        {
            Reply(apPlayer, "Log in first.");
            return true;
        }
        Resync(apPlayer);
        return true;
    }

    if (command == "!saveworld")
    {
        if (!account.LoggedIn)
        {
            Reply(apPlayer, "Log in first.");
            return true;
        }
        RequestWorldUpload();
        Reply(apPlayer, "Asked the world holder to save the world.");
        return true;
    }

    // A typo in one of these can have a password behind it, so it doesn't go to everyone's chat either
    Reply(apPlayer, "There's no such command. There are: !register name password, !login name password, !world, !resync, !saveworld, !gold 100 name");
    return true;
}

void WorldStoreService::CompleteLogin(Player* apPlayer) noexcept
{
    Account& account = m_accounts[apPlayer->GetConnectionId()];
    spdlog::info("Shared world: {} logged in", account.Name.c_str());

    if (!HasWorld() && !m_holder)
    {
        // The first player of a new server: their game becomes the world
        m_holder = apPlayer->GetConnectionId();
        Reply(apPlayer, "Logged in. There's no world yet, so your game becomes the server's world. Uploading it now.");
        SendStatus(apPlayer);
        SendCharacter(apPlayer, true);
        RequestWorldUpload();
        return;
    }

    if (!m_holder)
    {
        // The world is stored but nobody holds it: this player loads it and holds it from now on
        m_holder = apPlayer->GetConnectionId();
        Reply(apPlayer, "Logged in. Loading the server's world, you hold it this session.");
        SendStatus(apPlayer);
        QueueWorldDownload(apPlayer);
        return;
    }

    // Someone is playing in the world right now: get a fresh copy from them first
    account.WaitingForWorld = true;
    account.WaitingSince = std::chrono::steady_clock::now();
    Reply(apPlayer, "Logged in. Getting the latest world from the server...");
    SendStatus(apPlayer);
    RequestWorldUpload();
}

void WorldStoreService::ChooseHolder(std::optional<ConnectionId_t> aNot) noexcept
{
    for (auto it = m_accounts.begin(); it != m_accounts.end(); ++it)
    {
        const ConnectionId_t id = it->first;
        if (aNot && (id == *aNot || !it->second.InWorld))
            continue;
        if (it->second.LoggedIn && !it->second.WaitingForWorld && m_outgoing.count(id) == 0)
        {
            m_holder = id;
            m_failedUploads = 0;
            if (Player* pPlayer = PlayerManager::Get()->GetByConnectionId(id))
            {
                spdlog::info("Shared world: {} now holds the world", pPlayer->GetUsername().c_str());
                m_world.GetPartyService().SetPartyLeader(pPlayer);
                Reply(pPlayer, "You now hold the world. Your game saves it to the server every few minutes.");
                SendStatus(pPlayer);
            }
            return;
        }
    }
}

void WorldStoreService::RequestWorldUpload() noexcept
{
    Player* pHolder = GetHolder();
    if (!pHolder)
        return;
    // A holder still downloading or loading the world would save the game they had before it: ask once they've
    // loaded it
    const auto cNow = std::chrono::steady_clock::now();
    if (m_outgoing.count(pHolder->GetConnectionId()) != 0)
        return;
    const auto cHolderAccount = m_accounts.find(pHolder->GetConnectionId());
    if (cHolderAccount != m_accounts.end() && cNow - cHolderAccount->second.DownloadDoneAt < kAfterDownload)
        return;

    if (m_upload)
        return; // one already on its way (OnUpdate gives up on it when nothing arrives any more)

    // Somebody just back in the world: a save now can catch them between two places, and such a world freezes who loads it
    if (cHolderAccount != m_accounts.end() && cHolderAccount->second.InWorld && cNow - cHolderAccount->second.InWorldSince < std::chrono::seconds(15))
        return;

    Upload upload{};
    upload.TransferId = m_nextTransferId++;
    m_upload = std::move(upload);
    m_uploadRequestedAt = cNow;
    m_uploadHeardAt = cNow;

    NotifyWorldSaveRequest request{};
    request.TransferId = m_upload->TransferId;
    pHolder->Send(request);
    spdlog::info("Shared world: asked {} to save the world (transfer {})", pHolder->GetUsername().c_str(), request.TransferId);
}

// Reports go in world/crashes, the oldest ones make room
void WorldStoreService::StoreCrashReport(const std::string& acName, const std::string& acText) noexcept
{
    const fs::path cDir = WorldDir() / "crashes";
    std::error_code ec;
    fs::create_directories(cDir, ec);
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(cDir, ec))
        files.push_back(entry.path());
    std::sort(files.begin(), files.end(), [](const fs::path& acA, const fs::path& acB) {
        std::error_code ignored;
        return fs::last_write_time(acA, ignored) < fs::last_write_time(acB, ignored);
    });
    for (size_t i = 0; i + kCrashReports <= files.size(); ++i)
        fs::remove(files[i], ec);

    const auto cSeconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const fs::path cPath = cDir / fmt::format("{}-{}.txt", acName, cSeconds);
    if (WriteFileAtomic(cPath, acText))
    {
        const char* cpWhat = acText.starts_with("memory guard") ? "caught a memory mistake" : acText.starts_with("the game stood still") ? "stood still for a while" : "crashed last time";
        spdlog::warn("Shared world: {}'s game {}, details in {}", acName, cpWhat, cPath.string());
    }
}

void WorldStoreService::OnWorldChunk(const PacketEvent<RequestWorldChunk>& acMessage) noexcept
{
    const auto& chunk = acMessage.Packet;
    if (chunk.Kind == kKindCrash)
    {
        const auto it = m_accounts.find(acMessage.pPlayer->GetConnectionId());
        if (it != m_accounts.end() && it->second.LoggedIn)
            StoreCrashReport(AccountKey(it->second.Name), std::string(chunk.Data.c_str(), chunk.Data.size()));
        return;
    }
    if (!m_holder || *m_holder != acMessage.pPlayer->GetConnectionId() || !m_upload || chunk.TransferId != m_upload->TransferId)
        return;
    if (chunk.Kind > kKindCoSave || chunk.Count == 0 || chunk.Index >= chunk.Count || chunk.Count > 4096)
        return;

    Upload& upload = *m_upload;
    auto& parts = upload.Parts[chunk.Kind];
    if (parts.empty())
    {
        parts.resize(chunk.Count);
        upload.Expected[chunk.Kind] = chunk.Count;
    }
    if (upload.Expected[chunk.Kind] != chunk.Count || !parts[chunk.Index].empty())
        return;

    m_uploadHeardAt = std::chrono::steady_clock::now();
    parts[chunk.Index].assign(chunk.Data.c_str(), chunk.Data.size());
    if (parts[chunk.Index].empty())
        parts[chunk.Index].push_back('\0'); // marks an empty co-save chunk as received; stripped below
    upload.Received[chunk.Kind]++;

    if (upload.Received[kKindSave] == upload.Expected[kKindSave] && upload.Expected[kKindSave] > 0 &&
        upload.Received[kKindCoSave] == upload.Expected[kKindCoSave] && upload.Expected[kKindCoSave] > 0)
    {
        FinishUpload();
    }
}

void WorldStoreService::FinishUpload() noexcept
{
    std::array<std::string, 2> files;
    for (int kind = 0; kind < 2; ++kind)
    {
        for (auto& part : m_upload->Parts[kind])
            files[kind] += part;
    }
    // A single empty chunk stands for "no co-save"
    if (files[kKindCoSave].size() == 1 && files[kKindCoSave][0] == '\0')
        files[kKindCoSave].clear();

    const uint32_t cTransferId = m_upload->TransferId;
    m_upload.reset();

    // .ess files start with TESV_SAVEGAME
    if (files[kKindSave].size() < 13 || files[kKindSave].compare(0, 13, "TESV_SAVEGAME") != 0)
    {
        spdlog::error("Shared world: upload {} isn't a Skyrim save, ignored", cTransferId);
        return;
    }

    std::error_code ec;
    if (HasWorld())
    {
        // Keep the last few worlds in case one goes bad
        const int64_t cStamp = UnixSeconds();
        const fs::path backupDir = WorldDir() / "backups";
        fs::create_directories(backupDir, ec);
        fs::copy_file(WorldDir() / "world.ess", backupDir / (std::to_string(cStamp) + ".ess"), fs::copy_options::overwrite_existing, ec);
        if (fs::exists(WorldDir() / "world.skse", ec))
            fs::copy_file(WorldDir() / "world.skse", backupDir / (std::to_string(cStamp) + ".skse"), fs::copy_options::overwrite_existing, ec);

        const Vector<fs::path> cBackups = ListBackups(backupDir, ".ess");
        int64_t lastHour = 0;
        for (size_t i = 0; i + kWorldBackups < cBackups.size(); ++i)
        {
            const int64_t cMade = std::strtoll(cBackups[i].stem().string().c_str(), nullptr, 10);
            if (cMade / 3600 != lastHour && cStamp - cMade < kWorldBackupHours * 3600)
            {
                lastHour = cMade / 3600;
                continue; // the first one of its hour
            }
            fs::remove(cBackups[i], ec);
            fs::path coSave = cBackups[i];
            fs::remove(coSave.replace_extension(".skse"), ec);
        }
    }

    if (!WriteFileAtomic(WorldDir() / "world.ess", files[kKindSave]))
    {
        spdlog::error("Shared world: couldn't write world.ess");
        return;
    }
    if (files[kKindCoSave].empty())
        fs::remove(WorldDir() / "world.skse", ec);
    else
        WriteFileAtomic(WorldDir() / "world.skse", files[kKindCoSave]);

    m_lastUpload = std::chrono::steady_clock::now();
    m_failedUploads = 0;
    spdlog::info("Shared world: stored world from transfer {} ({} KB)", cTransferId, files[kKindSave].size() / 1024);

    // Hand the fresh world to everyone who logged in while it was on its way
    Vector<ConnectionId_t> ready;
    for (auto it = m_accounts.begin(); it != m_accounts.end(); ++it)
    {
        if (!it->second.WaitingForWorld)
            continue;
        it.value().WaitingForWorld = false;
        ready.push_back(it->first);
    }
    for (ConnectionId_t id : ready)
    {
        if (Player* pPlayer = PlayerManager::Get()->GetByConnectionId(id))
            QueueWorldDownload(pPlayer);
    }
}

void WorldStoreService::QueueWorldDownload(Player* apPlayer) noexcept
{
    if (auto accountIt = m_accounts.find(apPlayer->GetConnectionId()); accountIt != m_accounts.end())
        accountIt.value().InWorld = false;

    std::array<std::string, 2> files;
    if (!ReadFile(WorldDir() / "world.ess", files[kKindSave]))
    {
        Reply(apPlayer, "The server has no world to send yet.");
        return;
    }
    ReadFile(WorldDir() / "world.skse", files[kKindCoSave]);

    const uint32_t cTransferId = m_nextTransferId++;
    auto& queue = m_outgoing[apPlayer->GetConnectionId()];
    queue.clear();
    for (uint8_t kind = 0; kind < 2; ++kind)
    {
        Outgoing out{};
        out.TransferId = cTransferId;
        out.Kind = kind;
        out.Data = std::move(files[kind]);
        out.Count = std::max<uint32_t>(1, static_cast<uint32_t>((out.Data.size() + kChunkSize - 1) / kChunkSize));
        queue.push_back(std::move(out));
    }
    spdlog::info("Shared world: sending the world to {} (transfer {})", apPlayer->GetUsername().c_str(), cTransferId);
}

void WorldStoreService::SendCharacter(Player* apPlayer, bool aKeepCurrentIfNone) noexcept
{
    const auto it = m_accounts.find(apPlayer->GetConnectionId());
    if (it == m_accounts.end())
        return;

    std::string blob;
    const std::string cKey = AccountKey(it->second.Name);
    if (!ReadFile(PlayersDir() / (cKey + ".character"), blob) || !IsCharacter(blob))
    {
        // Gone or damaged: the latest backup that's any good. Only an account that never had one makes a new character.
        blob.clear();
        const Vector<fs::path> cBackups = ListBackups(PlayersDir() / "backups" / cKey, ".character");
        for (size_t i = cBackups.size(); i > 0 && blob.empty(); --i)
        {
            if (!ReadFile(cBackups[i - 1], blob) || !IsCharacter(blob))
                blob.clear();
            else
            {
                spdlog::error("Shared world: {}'s character file is missing or damaged, using the backup {}", cKey, cBackups[i - 1].filename().string());
                Reply(apPlayer, "Your character's file on the server was damaged, so you got the last backup of it.");
            }
        }
    }
    if (blob.empty())
    {
        NotifyCharacterData message{};
        message.CharacterMode = aKeepCurrentIfNone ? NotifyCharacterData::kKeepCurrent : NotifyCharacterData::kCreateNew;
        apPlayer->Send(message);
        spdlog::info("Shared world: {} has no character yet ({})", it->second.Name.c_str(), aKeepCurrentIfNone ? "keeps the one they play" : "makes a new one");
        return;
    }

    // Messages carry strings of up to 64 KB, so the character goes in pieces (a few KB to a few dozen usually)
    const uint32_t cCount = static_cast<uint32_t>((blob.size() + kChunkSize - 1) / kChunkSize);
    for (uint32_t i = 0; i < cCount; ++i)
    {
        NotifyCharacterData message{};
        message.CharacterMode = NotifyCharacterData::kStored;
        message.Index = i;
        message.Count = cCount;
        const size_t cOffset = static_cast<size_t>(i) * kChunkSize;
        message.Data = String(blob.data() + cOffset, std::min(kChunkSize, blob.size() - cOffset));
        apPlayer->Send(message);
    }
    spdlog::info("Shared world: sent {}'s character ({} KB)", it->second.Name.c_str(), blob.size() / 1024);
}

void WorldStoreService::OnCharacterSave(const PacketEvent<RequestCharacterSave>& acMessage) noexcept
{
    const auto it = m_accounts.find(acMessage.pPlayer->GetConnectionId());
    if (it == m_accounts.end() || !it->second.LoggedIn)
        return;
    // Until the first world and character are in, a game has nothing worth keeping. A player reloading the world (!resync)
    // goes on playing until it arrives, and gets this very character back afterwards.
    if (!it->second.CharacterInPlay && (it->second.WaitingForWorld || m_outgoing.count(acMessage.pPlayer->GetConnectionId()) != 0))
        return;

    const auto& packet = acMessage.Packet;
    if (packet.Count == 0 || packet.Count > 256 || packet.Index >= packet.Count)
        return;

    Account& account = it.value();
    if (account.CharacterSaveId != packet.SaveId || account.CharacterParts.size() != packet.Count)
    {
        account.CharacterSaveId = packet.SaveId;
        account.CharacterParts.clear();
        account.CharacterParts.resize(packet.Count);
        account.CharacterReceived = 0;
    }
    if (account.CharacterParts[packet.Index].empty())
        account.CharacterReceived++;
    account.CharacterParts[packet.Index].assign(packet.Data.c_str(), packet.Data.size());

    if (account.CharacterReceived < packet.Count)
        return;

    std::string blob;
    for (const auto& part : account.CharacterParts)
        blob += part;
    account.CharacterParts.clear();
    account.CharacterReceived = 0;

    if (!IsCharacter(blob))
    {
        spdlog::warn("Shared world: refused a malformed character from {}", account.Name.c_str());
        return;
    }
    account.CharacterInPlay = true;
    KeepCharacter(account);
    WriteFileAtomic(PlayersDir() / (AccountKey(account.Name) + ".character"), blob);
    spdlog::debug("Shared world: stored {}'s character ({} bytes)", account.Name.c_str(), blob.size());
}

// A copy of the character as it was, at login and every ten minutes after: world/players/backups/<name>
void WorldStoreService::KeepCharacter(Account& aAccount) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (aAccount.CharacterKeptAt != std::chrono::steady_clock::time_point{} && cNow - aAccount.CharacterKeptAt < kCharacterBackupInterval)
        return;
    aAccount.CharacterKeptAt = cNow;

    const std::string cKey = AccountKey(aAccount.Name);
    std::string blob;
    if (!ReadFile(PlayersDir() / (cKey + ".character"), blob) || !IsCharacter(blob))
        return;
    const fs::path cDir = PlayersDir() / "backups" / cKey;
    WriteFileAtomic(cDir / (std::to_string(UnixSeconds()) + ".character"), blob);
    const Vector<fs::path> cBackups = ListBackups(cDir, ".character");
    std::error_code ec;
    for (size_t i = 0; i + kCharacterBackups < cBackups.size(); ++i)
        fs::remove(cBackups[i], ec);
}

void WorldStoreService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!IsEnabled())
        return;

    const auto cNow = std::chrono::steady_clock::now();

    for (auto it = m_accounts.begin(); it != m_accounts.end(); ++it)
    {
        Account& account = it.value();
        if (account.ToldHow || account.LoggedIn || cNow - account.JoinedAt < std::chrono::seconds(60))
            continue;
        account.ToldHow = true;
        if (Player* pPlayer = PlayerManager::Get()->GetByConnectionId(it->first))
            Reply(pPlayer, "This server keeps one shared world. First time: !register name password   After that: !login name password");
    }
    if (m_questsDirty && cNow - m_questsSavedAt > std::chrono::seconds(5))
        SaveQuestRecord();
    if (m_rewardsDirty && cNow - m_rewardsSavedAt > std::chrono::seconds(5))
        SaveRewards();
    if (m_mapDirty && cNow - m_mapSavedAt > std::chrono::seconds(5))
        SaveMap();
    if (cNow - m_spotsSentAt > std::chrono::seconds(2))
    {
        m_spotsSentAt = cNow;
        SendPlayerSpots();
    }
    if (cNow - m_whereLoggedAt > std::chrono::seconds(60))
    {
        m_whereLoggedAt = cNow;
        for (Player* pPlayer : m_world.GetPlayerManager())
            LogWorldEvent(pPlayer, "where", GameId{}, "");
    }
    if (!m_eventLines.empty() && cNow - m_eventsWrittenAt > std::chrono::seconds(3))
        WriteWorldEvents();

    // New rewards go to everyone in the world once their own games had a moment to get them from the quest itself
    if (m_rewardSendAt && cNow >= *m_rewardSendAt)
    {
        m_rewardSendAt.reset();
        Vector<Player*> players;
        for (auto it = m_accounts.begin(); it != m_accounts.end(); ++it)
        {
            if (it->second.LoggedIn && it->second.InWorld)
            {
                if (Player* pPlayer = PlayerManager::Get()->GetByConnectionId(it->first))
                    players.push_back(pPlayer);
            }
        }
        for (Player* pPlayer : players)
            SendMissingRewards(pPlayer);
    }

    if (m_questSaveAt && cNow >= *m_questSaveAt)
    {
        m_questSaveAt.reset();
        if (!m_upload && cNow - m_lastUpload > std::chrono::seconds(60))
        {
            spdlog::info("Shared world: saving the world after quest progress");
            RequestWorldUpload();
        }
    }

    // Stream queued world downloads. The connection drops reliable messages once its send buffer (512 KB by default)
    // is full, so a player only gets the next chunk while little is still queued or unacknowledged for them.
    Vector<ConnectionId_t> finished;
    Vector<Player*> charactersToSend;
    for (auto queueIt = m_outgoing.begin(); queueIt != m_outgoing.end(); ++queueIt)
    {
        const ConnectionId_t id = queueIt->first;
        auto& queue = queueIt.value();
        Player* pPlayer = PlayerManager::Get()->GetByConnectionId(id);
        if (!pPlayer || queue.empty())
        {
            finished.push_back(id);
            continue;
        }

        const auto cStatus = GameServer::Get()->GetConnectionStatus(id);
        if (cStatus.m_cbPendingReliable + cStatus.m_cbSentUnackedReliable > kMaxInFlight)
            continue;

        Outgoing& out = queue.front();
        NotifyWorldChunk chunk{};
        chunk.TransferId = out.TransferId;
        chunk.Kind = out.Kind;
        chunk.Index = out.NextIndex;
        chunk.Count = out.Count;
        const size_t cOffset = static_cast<size_t>(out.NextIndex) * kChunkSize;
        if (cOffset < out.Data.size())
        {
            const size_t cLength = std::min(kChunkSize, out.Data.size() - cOffset);
            chunk.Data = String(out.Data.data() + cOffset, cLength);
        }
        pPlayer->Send(chunk);

        if (++out.NextIndex >= out.Count)
        {
            queue.pop_front();
            if (queue.empty())
            {
                finished.push_back(id);
                if (const auto accountIt = m_accounts.find(id); accountIt != m_accounts.end())
                    accountIt.value().DownloadDoneAt = std::chrono::steady_clock::now();
                // The world is on its way, the character goes right after it
                charactersToSend.push_back(pPlayer);
            }
        }
    }
    for (ConnectionId_t id : finished)
        m_outgoing.erase(id);
    for (Player* pPlayer : charactersToSend)
        SendCharacter(pPlayer, false);

    // Players waiting for a fresh world get the stored one if the holder takes too long
    const bool cHasWorld = HasWorld();
    Vector<ConnectionId_t> timedOut;
    bool waiting = false;
    for (auto it = m_accounts.begin(); it != m_accounts.end(); ++it)
    {
        // Nobody to wait for any more: the holder left
        if (!it->second.WaitingForWorld || (GetHolder() && (!cHasWorld || cNow - it->second.WaitingSince < kFreshWorldTimeout)))
        {
            waiting |= it->second.WaitingForWorld;
            continue;
        }
        it.value().WaitingForWorld = false;
        timedOut.push_back(it->first);
    }
    for (ConnectionId_t id : timedOut)
    {
        if (Player* pPlayer = PlayerManager::Get()->GetByConnectionId(id))
        {
            if (!cHasWorld)
            {
                // A new server, and the first player left before their world was in
                if (m_holder)
                {
                    m_accounts[id].WaitingForWorld = true;
                    continue;
                }
                m_holder = id;
                Reply(pPlayer, "There's no world yet, so your game becomes the server's world. Uploading it now.");
                SendStatus(pPlayer);
                SendCharacter(pPlayer, true);
                RequestWorldUpload();
                continue;
            }
            Reply(pPlayer, "Loading the last stored world.");
            QueueWorldDownload(pPlayer);
        }
    }
    // The holder may have been busy loading when they logged in, or an upload got lost
    if (waiting && !m_upload && cNow - m_uploadRequestedAt > std::chrono::seconds(5))
        RequestWorldUpload();

    if (m_upload && cNow - m_uploadHeardAt > kUploadTimeout)
    {
        spdlog::warn("Shared world: upload {} timed out", m_upload->TransferId);
        m_upload.reset();
        // Some quests don't let the game save for as long as they last. Someone else's can.
        if (m_holder && ++m_failedUploads >= 2)
        {
            m_failedUploads = 0;
            const auto cBefore = m_holder;
            ChooseHolder(cBefore);
            if (m_holder != cBefore)
                RequestWorldUpload();
        }
    }

    // Regular saves from the world holder
    const auto cInterval = std::chrono::seconds(std::max<uint32_t>(60, uWorldSaveSeconds.value_as<uint32_t>()));
    if (m_holder && !m_upload && cNow - m_lastUpload > cInterval && cNow - m_uploadRequestedAt > cInterval)
        RequestWorldUpload();
}

// ---- Quest record ----------------------------------------------------------------------------------------------

namespace
{
// Server mod ids come from the first player's load order each run, so the record keeps plugin names
bool ModIdToName(World& aWorld, uint32_t aModId, std::string& aName) noexcept
{
    const auto& mods = aWorld.ctx().at<ModsComponent>();
    for (const auto* pList : {&mods.GetStandardMods(), &mods.GetLiteMods()})
    {
        for (auto it = pList->begin(); it != pList->end(); ++it)
        {
            if (it->second.id == aModId)
            {
                aName.assign(it->first.c_str(), it->first.size());
                return true;
            }
        }
    }
    return false;
}

bool ModNameToId(World& aWorld, const std::string& acName, uint32_t& aModId) noexcept
{
    const auto& mods = aWorld.ctx().at<ModsComponent>();
    for (const auto* pList : {&mods.GetStandardMods(), &mods.GetLiteMods()})
    {
        for (auto it = pList->begin(); it != pList->end(); ++it)
        {
            if (_stricmp(it->first.c_str(), acName.c_str()) == 0)
            {
                aModId = it->second.id;
                return true;
            }
        }
    }
    return false;
}
} // namespace

namespace WorldFiles
{
bool Read(const fs::path& acPath, std::string& aOut) noexcept
{
    return ReadFile(acPath, aOut);
}

bool Write(const fs::path& acPath, const std::string& acData) noexcept
{
    return WriteFileAtomic(acPath, acData);
}

bool ModIdToName(World& aWorld, uint32_t aModId, std::string& aName) noexcept
{
    return ::ModIdToName(aWorld, aModId, aName);
}

bool ModNameToId(World& aWorld, const std::string& acName, uint32_t& aModId) noexcept
{
    return ::ModNameToId(aWorld, acName, aModId);
}
} // namespace WorldFiles

WorldStoreService::QuestRecord* WorldStoreService::FindQuestRecord(const GameId& acId, std::string& aModName) noexcept
{
    if (!ModIdToName(m_world, acId.ModId, aModName))
        return nullptr;
    auto it = std::find_if(m_quests.begin(), m_quests.end(), [&](const QuestRecord& acRecord) { return acRecord.BaseId == acId.BaseId && _stricmp(acRecord.Mod.c_str(), aModName.c_str()) == 0; });
    return it != m_quests.end() ? &*it : nullptr;
}

void WorldStoreService::ForgetQuestStates(ConnectionId_t aId) noexcept
{
    for (auto& [_, states] : m_questStates)
    {
        states.States.erase(aId);
        states.Sent.erase(aId);
        states.RolesSent.erase(aId);
        states.JournalSent.erase(aId);
        if (states.RolesFrom == aId)
            states.RolesFrom.reset();
    }
}

Vector<QuestState::Role> WorldStoreService::AgreeOnRoles(const Player* apPlayer, const RequestQuestUpdate& acUpdate) noexcept
{
    if (acUpdate.Status != RequestQuestUpdate::Started || acUpdate.Roles.empty() || acUpdate.ClientQuestType == 0 || !IsEnabled() || !IsInWorld(apPlayer))
        return {};

    const ConnectionId_t cId = apPlayer->GetConnectionId();
    std::string modName;
    const QuestRecord* pRecord = FindQuestRecord(acUpdate.Id, modName);
    if (modName.empty())
        return {};
    QuestStates& quest = m_questStates[{acUpdate.Id.ModId, acUpdate.Id.BaseId}];
    // Two games often start a quest at the same moment, then the second one follows. A game that had it running before
    // starts it again: the stop got lost, and it's about somebody else now.
    const auto stateIt = quest.States.find(cId);
    if (!pRecord || !pRecord->Running || quest.RolesFrom == cId || (stateIt != quest.States.end() && stateIt->second.Running))
    {
        std::map<uint16_t, GameId> roles;
        for (const QuestState::Role& role : acUpdate.Roles)
            roles.emplace(role.Index, role.Target);
        if (quest.Roles != roles)
        {
            quest.Roles = std::move(roles);
            quest.RolesSent.clear();
        }
        quest.RolesFrom = cId;
        return acUpdate.Roles;
    }
    uint32_t others = 0;
    for (const QuestState::Role& role : acUpdate.Roles)
        others += !(quest.Roles.try_emplace(role.Index, role.Target).first->second == role.Target);
    if (others)
        spdlog::info("Shared world: {} started quest {}:{:06X} with {} other people or places, the first one counts", apPlayer->GetUsername().c_str(), modName, acUpdate.Id.BaseId, others);
    Vector<QuestState::Role> agreed;
    for (const auto& [index, target] : quest.Roles)
        agreed.push_back({index, target});
    return agreed;
}

// A quest has been quiet in this player's game for a while: does it stand where it does for everybody else? Stages and
// stops can cross on their way, and scripts that ran in one game only leave the other's journal behind.
void WorldStoreService::OnQuestState(const PacketEvent<RequestQuestState>& acMessage) noexcept
{
    if (!IsEnabled())
        return;
    const ConnectionId_t cId = acMessage.pPlayer->GetConnectionId();
    const auto accountIt = m_accounts.find(cId);
    if (accountIt == m_accounts.end() || !accountIt->second.LoggedIn || !accountIt->second.InWorld)
        return;
    const QuestState& cState = acMessage.Packet.State;
    if (cState.QuestType == 0)
        return;

    std::string modName;
    QuestRecord* pRecord = FindQuestRecord(cState.Id, modName);
    if (modName.empty())
        return;

    QuestStates& quest = m_questStates[{cState.Id.ModId, cState.Id.BaseId}];
    if (cState.Running)
    {
        const auto previousIt = quest.States.find(cId);
        for (const QuestState::Role& role : cState.Roles)
        {
            const auto [it, first] = quest.Roles.try_emplace(role.Index, role.Target);
            if (first || it->second == role.Target || previousIt == quest.States.end())
                continue;
            const auto& cBefore = previousIt->second.Roles;
            if (std::any_of(cBefore.begin(), cBefore.end(), [&](const QuestState::Role& acBefore) { return acBefore.Index == role.Index && !(acBefore.Target == role.Target); }))
                it->second = role.Target;
        }
    }
    quest.States[cId] = cState;

    // Where everybody is together. The record says if it's running: a game that still has a stopped one is behind.
    QuestState all{};
    all.Id = cState.Id;
    all.QuestType = cState.QuestType;
    all.Running = !pRecord || pRecord->Running;
    if (pRecord)
        all.Stages.assign(pRecord->Stages.begin(), pRecord->Stages.end());
    const auto cHasStage = [](const QuestState& acState, uint16_t aStage) { return std::find(acState.Stages.begin(), acState.Stages.end(), aStage) != acState.Stages.end(); };
    for (const auto& [_, state] : quest.States)
    {
        if (!all.Running || !state.Running)
            continue;
        for (const uint16_t cStage : state.Stages)
        {
            if (cHasStage(all, cStage))
                continue;
            all.Stages.push_back(cStage);
            if (pRecord)
            {
                pRecord->Stages.push_back(cStage);
                m_questsDirty = true;
            }
        }
        for (const QuestState::Objective& objective : state.Objectives)
        {
            auto it = std::find_if(all.Objectives.begin(), all.Objectives.end(), [&](const QuestState::Objective& acOther) { return acOther.Index == objective.Index; });
            if (it == all.Objectives.end())
                all.Objectives.push_back(objective);
            else if (objective.GetRank() > it->GetRank())
                it->State = objective.State;
        }
    }

    for (const auto& [index, target] : quest.Roles)
        all.Roles.push_back({index, target});

    // Two journals that end with another line: the stage that came last here is the one to read. Also once it's over.
    const auto cNewest = [&](const QuestState& acState)
    {
        const auto it = std::find_if(all.Stages.rbegin(), all.Stages.rend(), [&](uint16_t aStage) { return std::find(acState.Journal.begin(), acState.Journal.end(), aStage) != acState.Journal.end(); });
        return it != all.Stages.rend() ? *it : acState.Journal.back();
    };
    if (!cState.Journal.empty() &&
        std::any_of(quest.States.begin(), quest.States.end(), [&](const auto& acEntry) { return !acEntry.second.Journal.empty() && acEntry.second.Journal.back() != cState.Journal.back(); }))
    {
        for (auto& [id, state] : quest.States)
        {
            if (state.Journal.empty() || state.Journal.back() == cNewest(state) || quest.JournalSent[id] >= 3)
                continue;
            Player* pPlayer = PlayerManager::Get()->GetByConnectionId(id);
            if (!pPlayer)
                continue;
            ++quest.JournalSent[id];
            NotifyQuestState notify{};
            notify.State.Id = all.Id;
            notify.State.QuestType = all.QuestType;
            notify.State.Stages = all.Stages;
            notify.JournalOnly = true;
            pPlayer->Send(notify);
            spdlog::info("Shared world: {}'s journal ends with stage {} in quest {}:{:06X}, it's {}", pPlayer->GetUsername().c_str(), state.Journal.back(), modName, cState.Id.BaseId, cNewest(state));
            // Taken as done until that game says how it stands itself
            const uint16_t cLast = cNewest(state);
            std::erase(state.Journal, cLast);
            state.Journal.push_back(cLast);
        }
    }

    // Small quests can start, reach their end and stop in one go. Then the stop is lost between the start and the stage, and
    // starting it again for whoever has it behind them goes round in circles (26/12, every 10 seconds).
    const auto cIsDone = [&](const QuestState& acState)
    {
        if (acState.Running || !pRecord || !pRecord->Running)
            return false;
        const auto cReached = [](const auto& acStages) { std::set<uint16_t> stages(acStages.begin(), acStages.end()); stages.erase(0); return stages; };
        const auto cStages = cReached(all.Stages);
        return !cStages.empty() && cReached(acState.Stages) == cStages;
    };
    if (cIsDone(cState) && std::none_of(quest.States.begin(), quest.States.end(), [](const auto& acEntry) { return acEntry.second.Running; }))
    {
        spdlog::info("Shared world: quest {}:{:06X} is over in every game, keeping it so", modName, cState.Id.BaseId);
        pRecord->Running = false;
        m_questsDirty = true;
        return;
    }

    for (const auto& [id, state] : quest.States)
    {
        if (cIsDone(state))
            continue;
        // Stopped here, and since then someone started it again: their start didn't come through
        const bool cStopped = !state.Running && pRecord && pRecord->Running;
        if (!cStopped && (!state.Running || (all.Running && state.Completed)))
            continue; // finished here, or it never started here
        const bool cOtherRoles = all.Running && std::any_of(state.Roles.begin(), state.Roles.end(), [&](const QuestState::Role& acRole) { return !(quest.Roles[acRole.Index] == acRole.Target); });
        const bool cBehind = !all.Running || cStopped || std::any_of(all.Stages.begin(), all.Stages.end(), [&](uint16_t aStage) { return aStage && !cHasStage(state, aStage); }) ||
                             std::any_of(all.Objectives.begin(), all.Objectives.end(),
                                         [&state = state](const QuestState::Objective& acObjective)
                                         {
                                             auto it = std::find_if(state.Objectives.begin(), state.Objectives.end(), [&](const QuestState::Objective& acOther) { return acOther.Index == acObjective.Index; });
                                             return acObjective.GetRank() > (it == state.Objectives.end() ? 0 : it->GetRank());
                                         });
        // Some games can't get there, don't keep trying
        const bool cSendState = cBehind && quest.Sent[id] < 3;
        const bool cSendRoles = cOtherRoles && quest.RolesSent[id] < 3;
        Player* pPlayer = cSendState || cSendRoles ? PlayerManager::Get()->GetByConnectionId(id) : nullptr;
        if (!pPlayer)
            continue;
        if (cSendState)
            ++quest.Sent[id];
        if (cSendRoles)
            ++quest.RolesSent[id];
        NotifyQuestState notify{};
        notify.State = all;
        pPlayer->Send(notify);
        spdlog::info("Shared world: {} is behind in quest {}:{:06X}, sent {} stages and {} objectives{}{}", pPlayer->GetUsername().c_str(), modName, cState.Id.BaseId, all.Stages.size(), all.Objectives.size(), all.Running ? "" : ", it's over", cSendRoles ? ", other people or places" : "");
    }
}

bool WorldStoreService::IsCatchingUp(const Player* apPlayer, const RequestQuestUpdate& acUpdate) noexcept
{
    if (!IsEnabled() || !IsInWorld(apPlayer) || acUpdate.Status == RequestQuestUpdate::Stopped)
        return false;
    if (std::chrono::steady_clock::now() - m_accounts[apPlayer->GetConnectionId()].InWorldSince > std::chrono::seconds(90))
        return false;
    std::string modName;
    const QuestRecord* pRecord = FindQuestRecord(acUpdate.Id, modName);
    return pRecord && !pRecord->Running;
}

void WorldStoreService::OnQuestUpdate(const PacketEvent<RequestQuestUpdate>& acMessage) noexcept
{
    if (!IsEnabled() || IsCatchingUp(acMessage.pPlayer, acMessage.Packet))
        return;
    const auto accountIt = m_accounts.find(acMessage.pPlayer->GetConnectionId());
    // Only from a game that has the server's world: before that it's still playing its own
    if (accountIt == m_accounts.end() || !accountIt->second.LoggedIn || !accountIt->second.InWorld)
        return;

    const auto& update = acMessage.Packet;
    // Everything in the journal is kept, misc quests too. Hidden quests run on their own in every game.
    if (update.ClientQuestType == 0)
        return;

    std::string modName;
    QuestRecord* it = FindQuestRecord(update.Id, modName);
    if (modName.empty())
        return;

    // A quest that can be done again plays its first stages before it says that it started. They were added to the stages of the last
    // time, so everybody was behind by its ending and got it: a job for the Companions was done again every 14 seconds, with 300 gold
    // each time (17:25, 27/12). It starts over with its first stage, from a game that had stopped it. Right after a stop another game
    // can still be on its way through the last time.
    struct Stops
    {
        std::chrono::steady_clock::time_point At{};
        std::set<ConnectionId_t> By;
    };
    static std::map<std::pair<uint32_t, uint32_t>, Stops> s_stops;
    const auto cNow = std::chrono::steady_clock::now();
    const ConnectionId_t cFrom = acMessage.pPlayer->GetConnectionId();
    Stops& stops = s_stops[{update.Id.ModId, update.Id.BaseId}];
    const bool cStartsOver = update.Status == RequestQuestUpdate::StageUpdate && it && !it->Running && it->Stages.size() > 1 && update.Stage == *std::min_element(it->Stages.begin(), it->Stages.end()) &&
                             (stops.By.count(cFrom) || cNow - stops.At > std::chrono::seconds(10));
    if (cStartsOver)
    {
        spdlog::info("Shared world: quest {}:{:06X} starts over with stage {}, {} stages from the last time are gone", modName, update.Id.BaseId, update.Stage, it->Stages.size());
        ForgetQuestItems(it->Mod, it->BaseId);
        it->Stages.clear();
    }
    if (update.Status == RequestQuestUpdate::Stopped)
    {
        stops.At = cNow;
        stops.By.insert(cFrom);
    }
    else if (cStartsOver || update.Status == RequestQuestUpdate::Started)
        stops.By.clear();

    // Compared from the start again when it starts over or stops
    if (update.Status == RequestQuestUpdate::Stopped || (update.Status == RequestQuestUpdate::Started && !(it && it->Running)) || cStartsOver)
        m_questStates.erase({update.Id.ModId, update.Id.BaseId});
    else if (auto statesIt = m_questStates.find({update.Id.ModId, update.Id.BaseId}); statesIt != m_questStates.end() && update.Status == RequestQuestUpdate::StageUpdate && it &&
             std::find(it->Stages.begin(), it->Stages.end(), update.Stage) == it->Stages.end())
    {
        statesIt->second.Sent.clear(); // only when it got further
        statesIt->second.JournalSent.clear();
    }
    static_cast<void>(AgreeOnRoles(acMessage.pPlayer, update));

    if (!it)
    {
        QuestRecord record{};
        record.Mod = modName;
        record.BaseId = update.Id.BaseId;
        m_quests.push_back(std::move(record));
        it = &m_quests.back();
    }
    it->QuestType = update.ClientQuestType;

    switch (update.Status)
    {
    case RequestQuestUpdate::Started:
        // A game that starts it because the others already run it says so too
        if (!it->Running || it->Stages.empty())
        {
            ForgetQuestItems(it->Mod, it->BaseId);
            it->Stages.clear();
        }
        it->Running = true;
        if (std::find(it->Stages.begin(), it->Stages.end(), update.Stage) == it->Stages.end())
            it->Stages.push_back(update.Stage);
        break;
    case RequestQuestUpdate::StageUpdate:
        it->Running = true;
        if (std::find(it->Stages.begin(), it->Stages.end(), update.Stage) == it->Stages.end())
            it->Stages.push_back(update.Stage);
        break;
    case RequestQuestUpdate::Stopped:
        it->Running = false;
        break;
    default: return;
    }
    m_questsDirty = true;

    // Quest progress is worth keeping: have the world saved shortly (once for a burst of stages)
    if (!m_questSaveAt)
        m_questSaveAt = std::chrono::steady_clock::now() + std::chrono::seconds(30);
}

bool WorldStoreService::ReachStage(const std::string& acPlugin, uint32_t aId, uint8_t aType, uint16_t aStage) noexcept
{
    uint32_t modId = 0;
    if (!IsEnabled() || aType == 0 || acPlugin.empty())
        return false;
    // Plugins get their numbers from whoever joins first. Until then there's nobody to tell either, and the record goes by name
    const bool cIsKnown = ModNameToId(m_world, acPlugin, modId);
    const GameId cId(modId, aId);
    std::string modName = acPlugin;
    QuestRecord* it = nullptr;
    if (cIsKnown)
        it = FindQuestRecord(cId, modName);
    else if (const auto cFound = std::find_if(m_quests.begin(), m_quests.end(), [&](const QuestRecord& acRecord) { return acRecord.BaseId == aId && _stricmp(acRecord.Mod.c_str(), acPlugin.c_str()) == 0; }); cFound != m_quests.end())
        it = &*cFound;
    if (modName.empty() || (it && !it->Running && !it->Stages.empty()))
        return false;
    if (!it)
    {
        QuestRecord record{};
        record.Mod = modName;
        record.BaseId = aId;
        m_quests.push_back(std::move(record));
        it = &m_quests.back();
        it->QuestType = aType;
    }
    it->Running = true;
    if (std::find(it->Stages.begin(), it->Stages.end(), aStage) != it->Stages.end())
        return true;
    it->Stages.push_back(aStage);
    m_questsDirty = true;
    if (!cIsKnown)
    {
        spdlog::info("Shared world: quest {}:{:06X} got to stage {} with nobody here", modName, aId, aStage);
        return true;
    }

    NotifyQuestUpdate notify{};
    notify.Id = cId;
    notify.ClientQuestType = it->QuestType;
    notify.Status = NotifyQuestUpdate::StageUpdate;
    notify.Stage = aStage;
    if (const auto statesIt = m_questStates.find({cId.ModId, cId.BaseId}); statesIt != m_questStates.end())
    {
        statesIt->second.Sent.clear();
        statesIt->second.JournalSent.clear();
        for (const auto& [index, target] : statesIt->second.Roles)
            notify.Roles.push_back({index, target});
    }
    uint32_t sent = 0;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (!IsInWorld(pPlayer))
            continue;
        pPlayer->Send(notify);
        ++sent;
    }
    if (sent && !m_questSaveAt)
        m_questSaveAt = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    spdlog::info("Shared world: quest {}:{:06X} got to stage {} without a player, told {} of them", modName, aId, aStage, sent);
    return true;
}

void WorldStoreService::SendQuestRecord(Player* apPlayer) noexcept
{
    uint32_t sent = 0;
    for (const auto& record : m_quests)
    {
        uint32_t modId = 0;
        if (!ModNameToId(m_world, record.Mod, modId))
            continue;

        NotifyQuestUpdate notify{};
        notify.Id = GameId(modId, record.BaseId);
        notify.ClientQuestType = record.QuestType;
        if (!record.Running)
        {
            // With its stages: if it's still running there, it has to get its ending first
            NotifyQuestState state{};
            state.State.Id = notify.Id;
            state.State.QuestType = record.QuestType;
            state.State.Stages.assign(record.Stages.begin(), record.Stages.end());
            apPlayer->Send(state);
            ++sent;
            continue;
        }
        // It may have started after the world they have was saved: then it starts there now, and about the same people
        if (const auto statesIt = m_questStates.find({notify.Id.ModId, notify.Id.BaseId}); statesIt != m_questStates.end())
        {
            for (const auto& [index, target] : statesIt->second.Roles)
                notify.Roles.push_back({index, target});
        }
        // The game skips stages it already reached, so only the missing ones run
        for (uint16_t stage : record.Stages)
        {
            notify.Status = NotifyQuestUpdate::StageUpdate;
            notify.Stage = stage;
            apPlayer->Send(notify);
            notify.Roles.clear();
            ++sent;
        }
    }
    spdlog::info("Shared world: sent {} the quest record ({} quests, {} updates)", apPlayer->GetUsername().c_str(), m_quests.size(), sent);
}

bool WorldStoreService::Reload(Player* apPlayer) noexcept
{
    if (!IsInWorld(apPlayer) || GetHolder() == apPlayer || !HasWorld())
        return false;
    Resync(apPlayer);
    return true;
}

void WorldStoreService::Resync(Player* apPlayer) noexcept
{
    const ConnectionId_t cId = apPlayer->GetConnectionId();
    if (m_holder && *m_holder == cId)
    {
        // Their game is the world: only the quest record can add anything
        Reply(apPlayer, "You hold the world, so it's already the latest. Replaying the server's quest record.");
        SendQuestRecord(apPlayer);
        return;
    }

    // They play on until the download starts: what happens until then still goes both ways
    Account& account = m_accounts[cId];
    if (!m_holder)
    {
        Reply(apPlayer, "Reloading the server's world...");
        m_holder = cId;
        SendStatus(apPlayer);
        QueueWorldDownload(apPlayer);
        return;
    }
    account.WaitingForWorld = true;
    account.WaitingSince = std::chrono::steady_clock::now();
    Reply(apPlayer, "Resyncing: getting the latest world from the server...");
    RequestWorldUpload();
}

void WorldStoreService::LoadQuestRecord() noexcept
{
    std::string text;
    if (!ReadFile(WorldDir() / "quests.txt", text))
        return;

    // One quest per line: plugin, quest id (hex), type, running (0/1), stages (comma separated)
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::istringstream fields(line);
        std::string mod, baseId, type, running, stages;
        if (!std::getline(fields, mod, '\t') || !std::getline(fields, baseId, '\t') || !std::getline(fields, type, '\t') || !std::getline(fields, running, '\t'))
            continue;
        std::getline(fields, stages);

        QuestRecord record{};
        record.Mod = mod;
        record.BaseId = static_cast<uint32_t>(std::strtoul(baseId.c_str(), nullptr, 16));
        record.QuestType = static_cast<uint8_t>(std::strtoul(type.c_str(), nullptr, 10));
        record.Running = running == "1";
        std::istringstream stageList(stages);
        std::string stage;
        while (std::getline(stageList, stage, ','))
        {
            if (!stage.empty())
                record.Stages.push_back(static_cast<uint16_t>(std::strtoul(stage.c_str(), nullptr, 10)));
        }
        m_quests.push_back(std::move(record));
    }
    spdlog::info("Shared world: quest record has {} quests", m_quests.size());
}

void WorldStoreService::SaveQuestRecord() noexcept
{
    std::string text = "# Shared world quest record: plugin, quest id, type, running, stages reached in order\n";
    for (const auto& record : m_quests)
    {
        char baseId[16];
        std::snprintf(baseId, sizeof(baseId), "%06X", record.BaseId);
        text += record.Mod + "\t" + baseId + "\t" + std::to_string(record.QuestType) + "\t" + (record.Running ? "1" : "0") + "\t";
        for (size_t i = 0; i < record.Stages.size(); ++i)
        {
            if (i)
                text += ",";
            text += std::to_string(record.Stages[i]);
        }
        text += "\n";
    }
    WriteFileAtomic(WorldDir() / "quests.txt", text);
    m_questsDirty = false;
    m_questsSavedAt = std::chrono::steady_clock::now();
}

// ---- Quest rewards ---------------------------------------------------------------------------------------------

namespace
{
std::string CleanField(std::string aText) noexcept
{
    for (char& c : aText)
    {
        if (c == '\t' || c == '\n' || c == '\r')
            c = ' ';
    }
    return aText;
}
} // namespace

namespace
{
template <class T> bool IsSameQuestForm(const T& acLeft, const T& acRight) noexcept
{
    return acLeft.FormBaseId == acRight.FormBaseId && acLeft.QuestBaseId == acRight.QuestBaseId && _stricmp(acLeft.FormMod.c_str(), acRight.FormMod.c_str()) == 0 &&
           _stricmp(acLeft.QuestMod.c_str(), acRight.QuestMod.c_str()) == 0;
}
} // namespace

// Someone holds a quest item: everybody else gets a copy, once for each of the quest's items. Finished quests count too,
// so an account made later ends up with what the others found.
bool WorldStoreService::RecordQuestItem(Account& aAccount, RewardRecord& aRecord) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    RewardRecord* pSame = nullptr;
    for (auto& existing : m_rewards)
    {
        if (existing.Kind == QuestReward::kQuestItem && existing.Stage == aRecord.Stage && IsSameQuestForm(existing, aRecord))
        {
            pSame = &existing;
            break;
        }
    }
    for (auto& existing : m_rewards)
    {
        if (pSame)
            break;
        if (!IsSameQuestForm(existing, aRecord))
            continue;
        // Written down as an ordinary reward moments ago, by someone whose game handed it out: it's this one
        if (existing.Kind == QuestReward::kItem && existing.CreatedAt != std::chrono::steady_clock::time_point{} && cNow - existing.CreatedAt <= std::chrono::minutes(3))
        {
            existing.Kind = QuestReward::kQuestItem;
            existing.Stage = aRecord.Stage;
            existing.Count = 1;
            m_rewardsDirty = true;
            pSame = &existing;
            break;
        }
    }
    if (pSame)
    {
        aAccount.RewardsInFlight.erase(pSame->Id);
        return aAccount.RewardsReceived.insert(pSame->Id).second;
    }

    aRecord.Id = m_nextRewardId++;
    aRecord.Count = 1;
    aRecord.CreatedAt = cNow;
    aAccount.RewardsReceived.insert(aRecord.Id);
    spdlog::info("Shared world: quest item {} from {}: {}:{:06X} ({}, item {} of the quest)", aRecord.Id, aRecord.From, aRecord.FormMod, aRecord.FormBaseId, aRecord.QuestName, aRecord.Stage);
    m_rewards.push_back(std::move(aRecord));
    m_rewardsDirty = true;
    if (!m_rewardSendAt)
        m_rewardSendAt = cNow + std::chrono::seconds(10);
    return true;
}

// The quest starts over (a radiant one): its items get found again
void WorldStoreService::ForgetQuestItems(const std::string& acMod, uint32_t aBaseId) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const auto cEnd = std::remove_if(m_rewards.begin(), m_rewards.end(), [&](const RewardRecord& acRecord) {
        // Not one found just now: picking it up may be what started the quest
        const bool cFresh = acRecord.CreatedAt != std::chrono::steady_clock::time_point{} && cNow - acRecord.CreatedAt <= std::chrono::minutes(3);
        return acRecord.Kind == QuestReward::kQuestItem && !cFresh && acRecord.QuestBaseId == aBaseId && _stricmp(acRecord.QuestMod.c_str(), acMod.c_str()) == 0;
    });
    if (cEnd == m_rewards.end())
        return;
    m_rewards.erase(cEnd, m_rewards.end());
    m_rewardsDirty = true;
}

void WorldStoreService::OnQuestRewards(const PacketEvent<RequestQuestRewards>& acMessage) noexcept
{
    if (!IsEnabled())
        return;
    const auto accountIt = m_accounts.find(acMessage.pPlayer->GetConnectionId());
    if (accountIt == m_accounts.end() || !accountIt->second.LoggedIn)
        return;
    Account& account = accountIt.value();
    LoadAccountRewards(account);

    const auto cNow = std::chrono::steady_clock::now();
    bool accountChanged = false;

    // Rewards from the server that their game has now given them
    for (uint32_t id : acMessage.Packet.Received)
    {
        if (FinishGift(account, id))
            continue;
        account.RewardsInFlight.erase(id);
        accountChanged |= account.RewardsReceived.insert(id).second;
    }

    // Rewards their game just got from quest progress. Only from a game that has the server's world.
    if (account.InWorld)
    {
        // What someone else got too comes first, so that what's left over can be told apart as a different roll
        auto all = acMessage.Packet.Found;
        std::stable_partition(all.begin(), all.end(), [&](const QuestReward& acFound) {
            return std::any_of(m_rewards.begin(), m_rewards.end(), [&](const RewardRecord& acRecord) {
                std::string mod;
                return acRecord.FormBaseId == acFound.Form.BaseId && acRecord.QuestBaseId == acFound.Quest.BaseId && acRecord.Stage == acFound.Stage && ModIdToName(m_world, acFound.Form.ModId, mod) &&
                       _stricmp(mod.c_str(), acRecord.FormMod.c_str()) == 0;
            });
        });
        for (const auto& found : all)
        {
            RewardRecord record{};
            record.Kind = found.RewardKind;
            if (record.Kind > QuestReward::kQuestItem || !ModIdToName(m_world, found.Form.ModId, record.FormMod))
                continue;
            record.FormBaseId = found.Form.BaseId;
            // Handed over by laying it on the ground (24/12: gauntlets and a shield, the one who dropped them got them back)
            if (record.Kind == QuestReward::kItem && m_world.GetWorldMemoryService().WasJustPickedUp(found.Form))
                continue;
            if (record.Kind != QuestReward::kShout)
            {
                if (!ModIdToName(m_world, found.Quest.ModId, record.QuestMod))
                    continue;
                record.QuestBaseId = found.Quest.BaseId;
                record.Stage = found.Stage;
            }
            record.Count = std::max<int32_t>(1, found.Count);
            record.QuestName = CleanField(std::string(found.QuestName.c_str(), found.QuestName.size()));
            record.From = CleanField(std::string(account.Name.c_str(), account.Name.size()));

            // Already written down? A spell or shout only once. An item when the same quest stage just paid someone
            // else: the stage ran in this game too (party members get it that way), so this is their copy, not a new
            // reward. The same player getting it again is a new one (a radiant quest done twice).
            if (record.Kind == QuestReward::kQuestItem)
            {
                accountChanged |= RecordQuestItem(account, record);
                continue;
            }

            RewardRecord* pSame = nullptr;
            for (auto& existing : m_rewards)
            {
                // Their game's copy of a quest item someone just found, handed out by the quest or Skyrim Together itself
                if (record.Kind == QuestReward::kItem && existing.Kind == QuestReward::kQuestItem && IsSameQuestForm(existing, record) &&
                    existing.CreatedAt != std::chrono::steady_clock::time_point{} && cNow - existing.CreatedAt <= std::chrono::minutes(3))
                {
                    pSame = &existing;
                    break;
                }
                if (existing.Kind != record.Kind || existing.FormBaseId != record.FormBaseId || _stricmp(existing.FormMod.c_str(), record.FormMod.c_str()) != 0)
                    continue;
                if (record.Kind == QuestReward::kItem)
                {
                    if (existing.QuestBaseId != record.QuestBaseId || existing.Stage != record.Stage || _stricmp(existing.QuestMod.c_str(), record.QuestMod.c_str()) != 0)
                        continue;
                    if (existing.From == record.From || existing.CreatedAt == std::chrono::steady_clock::time_point{} || cNow - existing.CreatedAt > std::chrono::minutes(3))
                        continue;
                }
                pSame = &existing;
                break;
            }
            // "Something good" from a list: each game rolled its own thing for the same reward (24/12: Balgruuf's armor).
            // Everybody keeps what they rolled, nobody gets the other one on top.
            for (auto& existing : m_rewards)
            {
                if (pSame || record.Kind != QuestReward::kItem)
                    break;
                if (existing.Kind == QuestReward::kItem && existing.From != record.From && existing.QuestBaseId == record.QuestBaseId && existing.Stage == record.Stage &&
                    _stricmp(existing.QuestMod.c_str(), record.QuestMod.c_str()) == 0 && existing.CreatedAt != std::chrono::steady_clock::time_point{} &&
                    cNow - existing.CreatedAt <= std::chrono::seconds(9) && !account.RewardsReceived.count(existing.Id) && !account.RewardsInFlight.count(existing.Id))
                {
                    pSame = &existing;
                    spdlog::info("Shared world: {} rolled {}:{:06X} for reward {}", record.From, record.FormMod, record.FormBaseId, existing.Id);
                }
            }
            if (pSame)
            {
                account.RewardsInFlight.erase(pSame->Id);
                accountChanged |= account.RewardsReceived.insert(pSame->Id).second;
                continue;
            }

            record.Id = m_nextRewardId++;
            record.CreatedAt = cNow;
            account.RewardsReceived.insert(record.Id);
            accountChanged = true;
            spdlog::info("Shared world: quest reward {} from {}: kind {} {}:{:06X} x{} ({} stage {})", record.Id, record.From, record.Kind, record.FormMod, record.FormBaseId, record.Count,
                         record.QuestName, record.Stage);
            m_rewards.push_back(std::move(record));
            m_rewardsDirty = true;
            if (!m_rewardSendAt)
                m_rewardSendAt = cNow + std::chrono::seconds(10);
        }
    }

    if (accountChanged)
        SaveAccountRewards(account);
}

void WorldStoreService::SendMissingRewards(Player* apPlayer) noexcept
{
    const auto accountIt = m_accounts.find(apPlayer->GetConnectionId());
    if (accountIt == m_accounts.end() || !accountIt->second.LoggedIn || !accountIt->second.InWorld)
        return;
    Account& account = accountIt.value();
    LoadAccountRewards(account);

    NotifyQuestRewards notify{};
    uint32_t sent = 0;
    for (const auto& record : m_rewards)
    {
        if (account.RewardsReceived.count(record.Id) || account.RewardsInFlight.count(record.Id))
            continue;
        // Up to update 23 things somebody had dropped were written down as rewards, always for a quest that was only beginning
        // (27 of 55 in the live world). They stay on record, so no number is used twice, but nobody new gets them.
        if (record.Kind == QuestReward::kItem && record.Stage == 0 && record.QuestBaseId)
            continue;
        // The old start kit: iron sword, armor and shield, bow and arrows. The game dresses new characters itself now
        // (ResetForNewCharacter), so only the healing potions still come from here. The name ends with a line break in the file.
        if (record.From == "server" && record.QuestName.starts_with("Starting gear") && record.FormBaseId != 0x3EADD)
            continue;

        QuestReward reward{};
        uint32_t modId = 0;
        if (!ModNameToId(m_world, record.FormMod, modId))
            continue; // a plugin nobody here has loaded
        reward.Form = GameId(modId, record.FormBaseId);
        if (!record.QuestMod.empty() && ModNameToId(m_world, record.QuestMod, modId))
            reward.Quest = GameId(modId, record.QuestBaseId);
        reward.Id = record.Id;
        reward.RewardKind = record.Kind;
        reward.Stage = record.Stage;
        reward.Count = record.Count;
        reward.QuestName = String(record.QuestName.c_str());
        if (record.Kind == QuestReward::kQuestItem)
        {
            // How many of this item they should hold by now, so a copy they already have counts
            reward.Stage = static_cast<uint16_t>(std::count_if(m_rewards.begin(), m_rewards.end(), [&](const RewardRecord& acOther) {
                return acOther.Kind == QuestReward::kQuestItem && acOther.Id <= record.Id && IsSameQuestForm(acOther, record);
            }));
        }
        notify.Rewards.push_back(std::move(reward));
        account.RewardsInFlight.insert(record.Id);
        ++sent;

        if (notify.Rewards.size() >= 40)
        {
            apPlayer->Send(notify);
            notify.Rewards.clear();
        }
    }
    if (!notify.Rewards.empty())
        apPlayer->Send(notify);
    if (sent)
        spdlog::info("Shared world: sent {} {} quest rewards they didn't have", account.Name.c_str(), sent);
}

void WorldStoreService::LoadAccountRewards(Account& aAccount) noexcept
{
    if (aAccount.RewardsLoaded || aAccount.Name.empty())
        return;
    aAccount.RewardsLoaded = true;
    std::string text;
    if (!ReadFile(PlayersDir() / (AccountKey(aAccount.Name) + ".rewards"), text))
        return;
    std::istringstream ids(text);
    std::string id;
    while (std::getline(ids, id))
    {
        if (!id.empty() && id[0] != '#')
            aAccount.RewardsReceived.insert(static_cast<uint32_t>(std::strtoul(id.c_str(), nullptr, 10)));
    }
}

void WorldStoreService::SaveAccountRewards(const Account& acAccount) noexcept
{
    if (acAccount.Name.empty())
        return;
    std::string text = "# Shared world quest rewards this account has (ids from world/rewards.txt)\n";
    for (uint32_t id : acAccount.RewardsReceived)
        text += std::to_string(id) + "\n";
    WriteFileAtomic(PlayersDir() / (AccountKey(acAccount.Name) + ".rewards"), text);
}

void WorldStoreService::LoadRewards() noexcept
{
    std::string text;
    if (!ReadFile(WorldDir() / "rewards.txt", text))
        return;

    // One reward per line: id, kind, quest plugin, quest id (hex), stage, form plugin, form id (hex), count, from, quest name
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::vector<std::string> fields;
        std::istringstream parts(line);
        std::string field;
        while (std::getline(parts, field, '\t'))
            fields.push_back(field);
        if (fields.size() < 9)
            continue;

        RewardRecord record{};
        record.Id = static_cast<uint32_t>(std::strtoul(fields[0].c_str(), nullptr, 10));
        record.Kind = static_cast<uint8_t>(std::strtoul(fields[1].c_str(), nullptr, 10));
        record.QuestMod = fields[2];
        record.QuestBaseId = static_cast<uint32_t>(std::strtoul(fields[3].c_str(), nullptr, 16));
        record.Stage = static_cast<uint16_t>(std::strtoul(fields[4].c_str(), nullptr, 10));
        record.FormMod = fields[5];
        record.FormBaseId = static_cast<uint32_t>(std::strtoul(fields[6].c_str(), nullptr, 16));
        record.Count = static_cast<int32_t>(std::strtol(fields[7].c_str(), nullptr, 10));
        record.From = fields[8];
        if (fields.size() > 9)
            record.QuestName = fields[9];
        if (record.Id == 0 || record.FormMod.empty())
            continue;
        m_nextRewardId = std::max(m_nextRewardId, record.Id + 1);
        m_rewards.push_back(std::move(record));
    }
    spdlog::info("Shared world: {} quest rewards on record", m_rewards.size());
}

void WorldStoreService::SaveRewards() noexcept
{
    std::string text = "# Shared world quest rewards: id, kind (0 item, 1 spell, 2 shout, 3 quest item), quest plugin, quest id, stage (a quest item: its alias), form plugin, form id, count, from, quest name\n";
    for (const auto& record : m_rewards)
    {
        char questId[16];
        char formId[16];
        std::snprintf(questId, sizeof(questId), "%06X", record.QuestBaseId);
        std::snprintf(formId, sizeof(formId), "%06X", record.FormBaseId);
        text += std::to_string(record.Id) + "\t" + std::to_string(record.Kind) + "\t" + record.QuestMod + "\t" + questId + "\t" + std::to_string(record.Stage) + "\t" + record.FormMod + "\t" +
                formId + "\t" + std::to_string(record.Count) + "\t" + record.From + "\t" + record.QuestName + "\n";
    }
    WriteFileAtomic(WorldDir() / "rewards.txt", text);
    m_rewardsDirty = false;
    m_rewardsSavedAt = std::chrono::steady_clock::now();
}

// ---- Map -------------------------------------------------------------------------------------------------------
// TES3MP shares map exploration. Here every location someone gets on their map goes to everyone, and stays with the
// world for players who log in later. Everyone also sees where the others are.

void WorldStoreService::OnMapUpdate(const PacketEvent<RequestMapUpdate>& acMessage) noexcept
{
    if (!IsEnabled())
        return;
    const auto accountIt = m_accounts.find(acMessage.pPlayer->GetConnectionId());
    // Only from a game that has the server's world: before that it's still playing its own
    if (accountIt == m_accounts.end() || !accountIt->second.LoggedIn || !accountIt->second.InWorld)
        return;
    Account& account = accountIt.value();

    const auto& packet = acMessage.Packet;
    if (packet.HasPosition)
    {
        account.OnMap = true;
        account.MapWorld = packet.MapWorld;
        account.MapPosition = packet.Position;
    }

    const std::string cFrom = CleanField(std::string(account.Name.c_str(), account.Name.size()));
    NotifyMapUpdate notify{};
    for (const auto& location : packet.Found)
    {
        std::string modName;
        if (!ModIdToName(m_world, location.Marker.ModId, modName))
            continue;
        auto it = std::find_if(m_map.begin(), m_map.end(), [&](const MapRecord& acRecord) { return acRecord.BaseId == location.Marker.BaseId && _stricmp(acRecord.Mod.c_str(), modName.c_str()) == 0; });
        if (it == m_map.end())
        {
            MapRecord record{};
            record.Mod = modName;
            record.BaseId = location.Marker.BaseId;
            record.CanTravel = location.CanTravel;
            record.From = cFrom;
            m_map.push_back(std::move(record));
        }
        else if (location.CanTravel && !it->CanTravel)
        {
            it->CanTravel = true;
            it->From = cFrom;
        }
        else
            continue;
        notify.Locations.push_back(location);
    }
    if (notify.Locations.empty())
        return;

    m_mapDirty = true;
    spdlog::info("Shared world: {} new map locations from {}, {} on the server's map", notify.Locations.size(), cFrom, m_map.size());
    for (auto it = m_accounts.begin(); it != m_accounts.end(); ++it)
    {
        if (it->first == acMessage.pPlayer->GetConnectionId() || !it->second.LoggedIn || !it->second.InWorld)
            continue;
        if (Player* pPlayer = PlayerManager::Get()->GetByConnectionId(it->first))
            pPlayer->Send(notify);
    }
}

void WorldStoreService::SendMap(Player* apPlayer) noexcept
{
    NotifyMapUpdate notify{};
    for (const auto& record : m_map)
    {
        uint32_t modId = 0;
        if (!ModNameToId(m_world, record.Mod, modId))
            continue;
        MapLocation location{};
        location.Marker = GameId(modId, record.BaseId);
        location.CanTravel = record.CanTravel;
        notify.Locations.push_back(location);
    }
    if (!notify.Locations.empty())
        apPlayer->Send(notify);
}

void WorldStoreService::SendPlayerSpots() noexcept
{
    for (auto it = m_accounts.begin(); it != m_accounts.end(); ++it)
    {
        if (!it->second.LoggedIn || !it->second.InWorld)
            continue;
        Player* pPlayer = PlayerManager::Get()->GetByConnectionId(it->first);
        if (!pPlayer)
            continue;

        NotifyMapUpdate notify{};
        notify.HasPlayers = true;
        for (auto otherIt = m_accounts.begin(); otherIt != m_accounts.end(); ++otherIt)
        {
            const Account& other = otherIt->second;
            if (otherIt->first == it->first || !other.LoggedIn || !other.InWorld || !other.OnMap)
                continue;
            const Player* pOther = PlayerManager::Get()->GetByConnectionId(otherIt->first);
            if (!pOther)
                continue;
            NotifyMapUpdate::PlayerSpot spot{};
            spot.Name = pOther->GetUsername();
            spot.MapWorld = other.MapWorld;
            spot.Position = other.MapPosition;
            notify.Players.push_back(std::move(spot));
        }
        m_world.ctx().at<DragonbornService>().MarkOnMap(notify);
        pPlayer->Send(notify);
    }
}

void WorldStoreService::LoadMap() noexcept
{
    std::string text;
    if (!ReadFile(WorldDir() / "map.txt", text))
        return;

    // One location per line: plugin, map marker id (hex), fast travel (0/1), from
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        std::istringstream fields(line);
        std::string mod, baseId, travel, from;
        if (!std::getline(fields, mod, '\t') || !std::getline(fields, baseId, '\t') || !std::getline(fields, travel, '\t'))
            continue;
        std::getline(fields, from);
        MapRecord record{};
        record.Mod = mod;
        record.BaseId = static_cast<uint32_t>(std::strtoul(baseId.c_str(), nullptr, 16));
        record.CanTravel = travel == "1";
        record.From = from;
        m_map.push_back(std::move(record));
    }
    spdlog::info("Shared world: {} locations on the map", m_map.size());
}

void WorldStoreService::SaveMap() noexcept
{
    std::string text = "# Shared world map: plugin, map marker id, fast travel, from\n";
    for (const auto& record : m_map)
    {
        char baseId[16];
        std::snprintf(baseId, sizeof(baseId), "%06X", record.BaseId);
        text += record.Mod + "\t" + baseId + "\t" + (record.CanTravel ? "1" : "0") + "\t" + record.From + "\n";
    }
    WriteFileAtomic(WorldDir() / "map.txt", text);
    m_mapDirty = false;
    m_mapSavedAt = std::chrono::steady_clock::now();
}

// ---- World events ----------------------------------------------------------------------------------------------
// The world is one player's save. What someone else changes away from that player may never get into it, so every kill,
// looted item, lock and activation is written down with whether the holder was in range.

bool WorldStoreService::IsInQuest(const GameId& acId) const noexcept
{
    return std::any_of(
        m_questStates.begin(), m_questStates.end(),
        [&](const auto& acQuest)
        {
            const QuestStates& quest = acQuest.second;
            return std::any_of(quest.Roles.begin(), quest.Roles.end(), [&](const auto& acRole) { return acRole.second == acId; }) &&
                   std::any_of(
                       quest.States.begin(), quest.States.end(),
                       [](const auto& acState)
                       { return acState.second.Running && !acState.second.Completed && std::any_of(acState.second.Objectives.begin(), acState.second.Objectives.end(), [](const auto& acObjective) { return acObjective.State == 1; }); });
        });
}

bool WorldStoreService::Needs(ConnectionId_t aOf, const GameId& acId) const noexcept
{
    return std::any_of(m_questStates.begin(), m_questStates.end(), [&](const auto& acQuest) {
        const QuestStates& quest = acQuest.second;
        const auto cState = quest.States.find(aOf);
        return cState != quest.States.end() && cState->second.Running && !cState->second.Completed &&
               std::any_of(cState->second.Objectives.begin(), cState->second.Objectives.end(), [](const auto& acObjective) { return acObjective.State == 1; }) &&
               std::any_of(quest.Roles.begin(), quest.Roles.end(), [&](const auto& acRole) { return acRole.second == acId; });
    });
}

std::string WorldStoreService::FormText(const GameId& acId) const noexcept
{
    if (!acId)
        return "-";
    std::string modName;
    char baseId[16];
    std::snprintf(baseId, sizeof(baseId), "%06X", acId.BaseId);
    if (!ModIdToName(m_world, acId.ModId, modName))
        modName = "temporary";
    return modName + ":" + baseId;
}

void WorldStoreService::LogWorldEvent(const Player* apPlayer, const char* acpKind, const GameId& acForm, const std::string& acDetail) noexcept
{
    if (!IsEnabled() || !apPlayer)
        return;
    const auto accountIt = m_accounts.find(apPlayer->GetConnectionId());
    if (accountIt == m_accounts.end() || !accountIt->second.LoggedIn || !accountIt->second.InWorld)
        return;

    const auto& cell = apPlayer->GetCellComponent();
    const Player* pHolder = GetHolder();
    const char* cpHolder = "none";
    if (pHolder == apPlayer)
        cpHolder = "self";
    else if (pHolder)
        cpHolder = pHolder->GetCellComponent().IsInRange(cell, false) ? "near" : "away";

    const std::tm cTime = spdlog::details::os::localtime();
    char time[16];
    std::snprintf(time, sizeof(time), "%02d:%02d:%02d", cTime.tm_hour, cTime.tm_min, cTime.tm_sec);
    m_eventLines += std::string(time) + "\t" + acpKind + "\t" + CleanField(std::string(accountIt->second.Name.c_str(), accountIt->second.Name.size())) + "\t" + cpHolder + "\t" + FormText(acForm) + "\t" +
                    FormText(cell.Cell) + "\t" + FormText(cell.WorldSpaceId) + "\t" + acDetail + "\n";
}

void WorldStoreService::WriteWorldEvents() noexcept
{
    m_eventsWrittenAt = std::chrono::steady_clock::now();
    const std::tm cTime = spdlog::details::os::localtime();
    char name[40];
    std::snprintf(name, sizeof(name), "events-%04d-%02d-%02d.txt", cTime.tm_year + 1900, cTime.tm_mon + 1, cTime.tm_mday);
    std::error_code ec;
    const fs::path cPath = WorldDir() / name;
    const bool cNew = !fs::exists(cPath, ec);
    std::ofstream file(cPath, std::ios::binary | std::ios::app);
    if (file)
    {
        if (cNew)
            file << "# time, what, account, world holder (self/near/away/none), form, cell, worldspace, detail\n";
        file << m_eventLines;
    }
    m_eventLines.clear();
}

void WorldStoreService::OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept
{
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.Id);
    if (!m_world.valid(cEntity))
        return;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(cEntity);
    if (!pCharacter)
        return;
    const auto* pForm = m_world.try_get<FormIdComponent>(cEntity);
    const char* cpKind = pCharacter->IsPlayer() ? "player-death" : "kill";
    LogWorldEvent(acMessage.pPlayer, acMessage.Packet.IsDead ? cpKind : "revive", pForm ? pForm->Id : GameId{}, "base=" + FormText(pCharacter->BaseId.Id));
}

void WorldStoreService::OnItemMoved(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept
{
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.ServerId);
    if (!m_world.valid(cEntity))
        return;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(cEntity);
    if (pCharacter && !pCharacter->IsDead())
        return; // players and living NPCs using their own things
    const auto* pForm = m_world.try_get<FormIdComponent>(cEntity);
    const auto& item = acMessage.Packet.Item;
    LogWorldEvent(acMessage.pPlayer, pCharacter ? "corpse-item" : "container-item", pForm ? pForm->Id : GameId{}, "item=" + FormText(item.BaseId) + " count=" + std::to_string(item.Count));
}

void WorldStoreService::OnLockChanged(const PacketEvent<LockChangeRequest>& acMessage) noexcept
{
    LogWorldEvent(acMessage.pPlayer, "lock", acMessage.Packet.Id, std::string("locked=") + (acMessage.Packet.IsLocked ? "1" : "0") + " level=" + std::to_string(acMessage.Packet.LockLevel));
}

void WorldStoreService::OnActivated(const PacketEvent<ActivateRequest>& acMessage) noexcept
{
    LogWorldEvent(acMessage.pPlayer, "activate", acMessage.Packet.Id, "open-state=" + std::to_string(acMessage.Packet.PreActivationOpenState));
}
