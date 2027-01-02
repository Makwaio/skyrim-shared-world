#include <TiltedOnlinePCH.h>

#include <Services/SharedWorldService.h>
#include <Services/WorldMarksService.h>
#include <Services/QuestService.h>
#include <Services/SceneLocks.h>
#include <TimeManager.h>
#include <Games/TES.h>
#include <Services/TransportService.h>
#include <Services/UpdateService.h>
#include <Services/OverlayService.h>

#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/EquipmentChangeEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyAccountStatus.h>
#include <Messages/NotifyCharacterData.h>
#include <Messages/NotifyWorldChunk.h>
#include <Messages/NotifyWorldSaveRequest.h>
#include <Messages/RequestWorldChunk.h>
#include <Messages/RequestCharacterSave.h>
#include <Messages/SendChatMessageRequest.h>
#include <Messages/RequestQuestRewards.h>
#include <Messages/NotifyQuestRewards.h>

#include <Camera/PlayerCamera.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <Forms/TESQuest.h>
#include <PlayerCharacter.h>

#include <World.h>
#include <Utils.h>
#include <CrashReport.h>
#include <HangWatch.h>
#include <Games/MemoryGuard.h>
#include <Combat/CombatLists.h>

#include <ShlObj.h>
#include <map>
#include <atomic>
#include <thread>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace fs = std::filesystem;

// SkyrimVM64.cpp: runs on the main thread outside the Papyrus VM update, where saving and loading are safe
void QueueMainLoopTask(std::function<void()> aTask) noexcept;
// TestCommands.cpp
void UpdateTestCommands() noexcept;
// TESObjectREFR.cpp: our own code is putting something into the player's bag right now
bool IsGivingItem() noexcept;

namespace
{
// This game has the server's world now. With how old it is, so everybody counts the same days.
std::string EnterWorldCommand() noexcept
{
    const TimeData* pTime = TimeData::Get();
    return fmt::format("!questsync {} {} {} {}", pTime->GameDaysPassed->f, static_cast<uint32_t>(pTime->GameDay->f), static_cast<uint32_t>(pTime->GameMonth->f), static_cast<uint32_t>(pTime->GameYear->f));
}

constexpr uint8_t kKindSave = 0;
constexpr uint8_t kKindCoSave = 1;
constexpr uint8_t kKindCrash = 2; // what happened the last time this game crashed
constexpr size_t kChunkSize = 48 * 1024; // the client serialises messages into a 64 KB buffer
constexpr int kMaxInFlight = 192 * 1024;
constexpr auto kUploadTimeout = 180s;
constexpr auto kWarnFirst = 20s;
constexpr auto kWarnAgain = 45s;
constexpr auto kSaveRetryInterval = 4s;
constexpr auto kSaveAnywayAfter = 12s; // a quest's scene keeps the game from saving, for as long as it takes
std::atomic<bool> s_worldSaveRefused{false}; // the game wouldn't save for the last upload
constexpr auto kSaveSettleTime = 2s;
constexpr auto kMainMenuSettles = 3s;
constexpr auto kCharacterSaveInterval = 30s;
constexpr auto kCharacterSettles = 2s; // after a change in the bag it's sent once nothing more changes for this long,
constexpr auto kCharacterSoonest = 5s; // or this long after the last time while things keep changing (shooting arrows)
constexpr auto kAfterWorldLoad = 2s;       // let the loaded world settle before changing the character
constexpr auto kAfterAppearance = 1500ms;  // the body is rebuilt in between
constexpr auto kRaceMenuGrace = 10s;       // how long to wait for the race menu to show up
constexpr auto kRejoinFirst = 3s;          // a lost connection: the first try to get back in
constexpr auto kRejoinPause = 8s;          // between tries
constexpr auto kRejoinAttempt = 25s;       // one try, when nothing is heard of it
constexpr auto kRejoinFor = 180s;          // then it's up to the player
// The line broke while the world was still on its way: the next try to join from the start
std::optional<std::chrono::steady_clock::time_point> s_joinAgainAt;
std::chrono::steady_clock::time_point s_joinAgainUntil{};

// Quest rewards: an item or spell counts when a quest stage was set shortly before it (the stage's script hands it out
// on the Papyrus VM) or right after it (a script that pays and then sets the stage)
constexpr auto kRewardBefore = 3s;
constexpr auto kRewardAfter = 8s;
constexpr auto kSpellPollInterval = 500ms;
constexpr auto kShoutPollInterval = 5s;
constexpr auto kQuestItemPollInterval = 2s;
// Game menus where items appear from nowhere for other reasons
// (Console cheats only work where the server allows them, Gameplay:bAllowConsoleCommands)
constexpr const char* kNoRewardMenus[] = {"Crafting Menu", "BarterMenu", "GiftMenu", "ContainerMenu"};
bool s_givingRewards = false; // main thread, while this game hands out rewards from the server

// Throwaway local copies: the server's world, and what this game saves when it uploads the world
constexpr const char* kWorldSaveName = "STR_World";
constexpr const char* kUploadSaveName = "STR_WorldUpload";

// BGSSaveLoadManager, Skyrim SE 1.7.104 Address Library IDs. Signatures from CommonLibSSE-NG
// (Offset::BGSSaveLoadManager), checked against the 1.7.104 disassembly: Save_Impl(this, deviceId, outputStats,
// fileName) and Load_Impl(this, fileName, deviceId, outputStats, checkForMods), the latter reading its 5th argument
// from the stack. Names are given without the .ess extension, like the console's save/load.
void* GetSaveLoadManager() noexcept
{
    POINTER_SKYRIMSE(void*, s_manager, 403340);
    return *s_manager.Get();
}

// While logged in, the server keeps the world and the character, so the game's own saves (quicksaves, autosaves,
// the save menu) are turned off like in TES3MP; only the shared world's uploads go through.
std::atomic<bool> s_blockLocalSaves{false};
bool s_allowSave = false; // main thread, around the shared world's own saves
// Someone loaded a save of their own while logged in: from that moment until they're logged out, nothing in this game is
// the server's world or their character there, so nothing of it may be sent
std::atomic<bool> s_foreignSave{false};
std::chrono::steady_clock::time_point s_lastBlockedNotice{};

bool SaveGameNamed(const char* acName) noexcept
{
    void* pManager = GetSaveLoadManager();
    if (!pManager)
        return false;

    using TSave = bool(void*, int32_t, uint32_t, const char*);
    POINTER_SKYRIMSE(TSave, s_save, 35727);
    s_allowSave = true;
    const bool cResult = s_save.Get()(pManager, 2, 0, acName);
    s_allowSave = false;
    return cResult;
}

bool LoadGameNamed(const char* acName) noexcept
{
    void* pManager = GetSaveLoadManager();
    if (!pManager)
        return false;

    // The last argument ends up in the load request's flag at +0x10 (1.7.104: Load_Impl sets it to arg || !global via
    // 14159B440). False still showed the "Creations are loaded, achievements are disabled" prompt, which would stop
    // the world from loading by itself.
    using TLoad = bool(void*, const char*, int32_t, uint32_t, bool);
    POINTER_SKYRIMSE(TLoad, s_load, 35728);
    return s_load.Get()(pManager, acName, -1, 0, true);
}

fs::path GetSavesDir() noexcept
{
    fs::path documents;
    PWSTR pPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &pPath)))
        documents = pPath;
    CoTaskMemFree(pPath);
    return documents / L"My Games" / L"Skyrim Special Edition" / L"Saves";
}

bool ReadWholeFile(const fs::path& acPath, std::string& aOut) noexcept
{
    std::ifstream file(acPath, std::ios::binary);
    if (!file)
        return false;
    aOut.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

bool WriteWholeFile(const fs::path& acPath, const std::string& acData) noexcept
{
    std::ofstream file(acPath, std::ios::binary | std::ios::trunc);
    if (!file)
        return false;
    file.write(acData.data(), static_cast<std::streamsize>(acData.size()));
    return static_cast<bool>(file);
}

// The code to get back in with, kept on disk: after a crash the game would connect again without logging in, and the
// player would go on in a save of their own (24/12, twice)
fs::path GetTicketPath() noexcept
{
    return GetSavesDir() / "STR_Ticket.txt";
}

// The game always uses the enchantment an item comes with, never one a player put on it. Cultist Robes come with one, so
// home-made ones did nothing (24/12): without it they can be enchanted like any other robes.
struct EnchantableForm
{
    void* pVtable;
    EnchantmentItem* pEnchantment;
};

void FreeCultistRobes() noexcept
{
    constexpr uint32_t cRobesId = 0x37B8A;
    const Mod* pMod = ModManager::Get()->GetByName("Dragonborn.esm");
    if (!pMod || !pMod->IsLoaded())
        return;
    TESForm* pRobes = TESForm::GetById(pMod->GetFormId(cRobesId));
    if (auto* pEnchantable = reinterpret_cast<EnchantableForm*>(Cast<TESEnchantableForm>(pRobes)); pEnchantable && pEnchantable->pEnchantment)
    {
        spdlog::info("Shared world: Cultist Robes {:X} can be enchanted", pRobes->formID);
        pEnchantable->pEnchantment = nullptr;
    }
}

std::string GetEnv(const char* acName) noexcept
{
    char* pValue = nullptr;
    size_t length = 0;
    if (_dupenv_s(&pValue, &length, acName) != 0 || !pValue)
        return {};
    std::string value(pValue);
    free(pValue);
    return value;
}
} // namespace

bool SaveForTest(const char* acpName) noexcept
{
    return SaveGameNamed(acpName);
}

TP_THIS_FUNCTION(TSaveImpl, bool, void, int32_t, uint32_t, const char*);
static TSaveImpl* RealSaveImpl = nullptr;

// BGSSaveLoadManager::Save_Impl (1.7.104 ID 35727): every save the game writes goes through it
bool TP_MAKE_THISCALL(HookSaveImpl, void, int32_t aDeviceId, uint32_t aOutputStats, const char* acpName)
{
    if (s_blockLocalSaves && !s_allowSave)
    {
        spdlog::info("Shared world: blocked a local save ({})", acpName ? acpName : "");
        const auto cNow = std::chrono::steady_clock::now();
        if (cNow - s_lastBlockedNotice > 10s)
        {
            s_lastBlockedNotice = cNow;
            World::Get().GetRunner().Queue([]() { World::Get().GetOverlayService().SendSystemMessage("Saving is off while you're logged in: the server keeps the world and your character."); });
        }
        return false;
    }
    return TiltedPhoques::ThisCall(RealSaveImpl, apThis, aDeviceId, aOutputStats, acpName);
}

// Every save the game loads goes through this one (1.7.104 ID 442580). A save from before a mod was added or moved makes
// the game ask whose load order to use, and the save's own would switch the server's mods off. What's switched on now
// counts, as if the player had picked "Current".
TP_THIS_FUNCTION(TLoadSave, bool, void, const char**, uint32_t, bool, bool, int32_t);
static TLoadSave* RealLoadSave = nullptr;

bool TP_MAKE_THISCALL(HookLoadSave, void, const char** appName, uint32_t aOutputStats, bool, bool, int32_t aDeviceId)
{
    return TiltedPhoques::ThisCall(RealLoadSave, apThis, appName, aOutputStats, true, true, aDeviceId);
}

// The favorites menu stays open while the game goes on: an item in it can be used up, given away or changed before a
// number key gives it a hotkey, and the game doesn't check for that (crash, 24/12)
using THasHotkey = bool(void*);
using TGetHotkey = uint8_t(void*);
using TSetHotkey = void(void*, uint8_t);
static THasHotkey* RealHasHotkey = nullptr;
static TGetHotkey* RealGetHotkey = nullptr;
static TSetHotkey* RealSetHotkey = nullptr;

bool HookHasHotkey(void* apExtraData)
{
    return apExtraData && RealHasHotkey(apExtraData);
}

uint8_t HookGetHotkey(void* apExtraData)
{
    return apExtraData ? RealGetHotkey(apExtraData) : 0xFF;
}

void HookSetHotkey(void* apExtraData, uint8_t aHotkey)
{
    if (apExtraData)
        RealSetHotkey(apExtraData, aHotkey);
    else if (aHotkey != 0xFF)
        spdlog::warn("Shared world: the item for hotkey {} changed while the favorites were open", aHotkey + 1);
}

static TiltedPhoques::Initializer s_sharedWorldHooks(
    []()
    {
        POINTER_SKYRIMSE(TSaveImpl, s_saveImpl, 35727);
        RealSaveImpl = s_saveImpl.Get();
        TP_HOOK(&RealSaveImpl, HookSaveImpl);

        POINTER_SKYRIMSE(TLoadSave, s_loadSave, 442580);
        RealLoadSave = s_loadSave.Get();
        TP_HOOK(&RealLoadSave, HookLoadSave);

        POINTER_SKYRIMSE(THasHotkey, s_hasHotkey, 11665);
        POINTER_SKYRIMSE(TGetHotkey, s_getHotkey, 11666);
        POINTER_SKYRIMSE(TSetHotkey, s_setHotkey, 11664);
        RealHasHotkey = s_hasHotkey.Get();
        RealGetHotkey = s_getHotkey.Get();
        RealSetHotkey = s_setHotkey.Get();
        TP_HOOK(&RealHasHotkey, HookHasHotkey);
        TP_HOOK(&RealGetHotkey, HookGetHotkey);
        TP_HOOK(&RealSetHotkey, HookSetHotkey);
    });

SharedWorldService::SharedWorldService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&SharedWorldService::OnUpdate>(this);
    m_connectedConnection = aDispatcher.sink<ConnectedEvent>().connect<&SharedWorldService::OnConnected>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&SharedWorldService::OnDisconnected>(this);
    m_accountConnection = aDispatcher.sink<NotifyAccountStatus>().connect<&SharedWorldService::OnAccountStatus>(this);
    m_chunkConnection = aDispatcher.sink<NotifyWorldChunk>().connect<&SharedWorldService::OnWorldChunk>(this);
    m_saveRequestConnection = aDispatcher.sink<NotifyWorldSaveRequest>().connect<&SharedWorldService::OnWorldSaveRequest>(this);
    m_characterConnection = aDispatcher.sink<NotifyCharacterData>().connect<&SharedWorldService::OnCharacterData>(this);
    m_rewardsConnection = aDispatcher.sink<NotifyQuestRewards>().connect<&SharedWorldService::OnQuestRewards>(this);
    m_equipmentConnection = aDispatcher.sink<EquipmentChangeEvent>().connect<&SharedWorldService::OnEquipmentChange>(this);

    EventDispatcherManager::Get()->loadGameEvent.RegisterSink(this);
    EventDispatcherManager::Get()->containerChangedEvent.RegisterSink(this);
    EventDispatcherManager::Get()->questStageEvent.RegisterSink(this);
}

void SharedWorldService::OnConnected(const ConnectedEvent&) noexcept
{
    m_triedAutoLogin = false;
    m_triedTicket = false;
    FreeCultistRobes();
}

void SharedWorldService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    OwnNature::Reset();
    const auto cNow = std::chrono::steady_clock::now();
    // The connection got lost while playing: this game still has the world and the character, so it goes back by itself
    if (!m_offline && acEvent.Lost && m_loggedIn && m_characterState == CharacterState::Ready && !m_resumeToken.empty() && !m_worldFilesReady && !m_expectingWorldLoad && !s_foreignSave)
    {
        spdlog::info("Shared world: lost the connection, trying to get back in");
        m_world.GetOverlayService().SendSystemMessage("Lost the connection to the server. Trying to get back in...");
        m_offline = true;
        m_awaitingResume = true;
        m_resumeSent = false;
        m_rejoinAt = cNow + kRejoinFirst;
        m_rejoinUntil = cNow + kRejoinFor;
    }
    if (m_offline)
    {
        // Our own logout to load the world: the character and the way back in are kept
        m_loggedIn = false;
        m_worldHolder = false;
        m_download.reset();
        m_pendingUpload.reset();
        m_outgoing.clear();
        // A try that didn't get through: another one in a moment
        if (m_awaitingResume && acEvent.Lost)
            m_rejoinAt = std::max(cNow + (m_rejoinAt ? kRejoinPause : kRejoinFirst), m_rejoinAt.value_or(cNow));
        return;
    }

    // Still joining: from the start again, by itself. The code logs in (TryTicket).
    if (acEvent.Lost && m_loggedIn && !s_foreignSave && !m_expectingWorldLoad)
    {
        spdlog::info("Shared world: lost the connection while joining, trying again");
        m_world.GetOverlayService().SendSystemMessage("Lost the connection to the server while joining. Trying again...");
        s_joinAgainAt = cNow + kRejoinFirst;
        s_joinAgainUntil = cNow + kRejoinFor;
    }
    else if (acEvent.Lost && s_joinAgainAt)
        s_joinAgainAt = cNow + kRejoinPause; // a try that didn't get through
    else
        s_joinAgainAt.reset();

    // The code to log in with stays, also when the player left on purpose: whoever presses Disconnect and Connect wants to be
    // back in the shared world. Only !logout ends it.
    m_warnAt.reset();
    m_worldFilesReady = false;
    m_awaitingResume = false;
    m_rejoinAt.reset();
    m_resumeToken.clear();
    m_loggedIn = false;
    s_blockLocalSaves = false;
    m_worldHolder = false;
    m_download.reset();
    m_pendingUpload.reset();
    m_outgoing.clear();
    ResetCharacter();
}

void SharedWorldService::ResetCharacter() noexcept
{
    m_characterState = CharacterState::None;
    m_characterBlob.clear();
    m_characterParts.clear();
    m_characterPartsReceived = 0;
    m_characterStep = 0;
    m_characterData.reset();
}

void SharedWorldService::OnAccountStatus(const NotifyAccountStatus& acMessage) noexcept
{
    const bool cWasHolder = m_worldHolder;
    m_loggedIn = acMessage.LoggedIn;
    m_worldHolder = acMessage.IsWorldHolder;
    s_blockLocalSaves = m_loggedIn;
    spdlog::info("Shared world: logged in {}, world holder {}, account {}", m_loggedIn, m_worldHolder, acMessage.AccountName.c_str());

    // Rewards handed out this session belong to the account they were for
    const std::string cAccount(acMessage.AccountName.c_str(), acMessage.AccountName.size());
    if (!cAccount.empty() && cAccount != m_rewardsAccount)
    {
        m_rewardsAccount = cAccount;
        m_givenRewardIds.clear();
        m_incomingRewards.clear();
        m_rewardAcks.clear();
    }

    if (m_worldHolder && !cWasHolder)
        spdlog::info("Shared world: this game now holds the world");

    if (!acMessage.ResumeToken.empty())
    {
        m_resumeToken.assign(acMessage.ResumeToken.c_str(), acMessage.ResumeToken.size());
        WriteWholeFile(GetTicketPath(), m_transport.GetLastEndpoint() + "\n" + m_resumeToken);
    }
    m_warnAt.reset();
    if (!m_loggedIn)
        m_warnAt = std::chrono::steady_clock::now() + kWarnFirst;
    else
        s_joinAgainAt.reset();
    if (m_loggedIn)
        SendCrashReport();

    if (m_awaitingResume)
    {
        if (!m_loggedIn)
        {
            if (m_resumeSent)
            {
                // The code was refused (it ran out, or the server was restarted): the player logs in again by hand
                m_awaitingResume = false;
                m_offline = false;
                m_rejoinAt.reset();
                m_world.GetOverlayService().SendSystemMessage("Log in again to carry on: !login name password");
                TryAutoLogin();
                return;
            }
            // Back on the server after loading the world: log in with the code instead of the password
            m_resumeSent = true;
            SendServerCommand(("!resume " + m_resumeToken).c_str());
            return;
        }
        m_awaitingResume = false;
        m_offline = false;
        m_rejoinAt.reset();
        spdlog::info("Shared world: back online with the world and the character");
        m_world.GetOverlayService().SendSystemMessage("Back online in the server's world.");
        m_characterLastSent = std::chrono::steady_clock::now() - kCharacterSaveInterval + 3s;
        m_characterQuietUntil = std::chrono::steady_clock::now() + 3s;
        SendServerCommand(EnterWorldCommand().c_str());
        return;
    }

    if (!m_loggedIn)
    {
        TryAutoLogin();
        TryTicket();
    }
}

// A crash on somebody else's PC can't be looked into without this. Once per crash, right after logging in.
void SharedWorldService::SendCrashReport() noexcept
{
    if (m_crashReported)
        return;
    m_crashReported = true;
    std::thread([this]() {
        const fs::path cDump = CrashReport::FindDump();
        if (cDump.empty())
            return;
        const fs::path cMark = GetSavesDir() / "STR_CrashSent.txt";
        const std::string cName = cDump.filename().string();
        std::string sent;
        if (ReadWholeFile(cMark, sent) && sent == cName)
            return;
        std::string report = CrashReport::Summarize(cDump);
        if (report.empty())
            return;
        m_world.GetRunner().Queue([this, cMark, cName, report = std::move(report)]() {
            if (!m_loggedIn || !m_transport.IsOnline())
                return;
            RequestWorldChunk request{};
            request.Kind = kKindCrash;
            request.Count = 1;
            request.Data = String(report.data(), report.size());
            m_transport.Send(request);
            WriteWholeFile(cMark, cName);
            spdlog::info("Shared world: told the server about the last crash ({}, {} bytes)", cName, report.size());
        });
    }).detach();
}

// Troubles that didn't end the game: it stood still for a while, or memory was used after it was given back
void SharedWorldService::SendTroubles() noexcept
{
    CombatLists::Update();
    static std::chrono::steady_clock::time_point s_next{};
    static int s_sent = 0;
    static std::string s_memory;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 30s;
    if (const std::string cFound = MemoryGuard::TakeFindings(); !cFound.empty())
    {
        spdlog::warn("Memory guard:\n{}", cFound);
        s_memory += cFound;
    }
    if (!m_loggedIn || !m_transport.IsOnline() || s_sent >= 6)
        return;
    std::string text = HangWatch::TakeReport();
    if (!text.empty())
        text += "log\n" + CrashReport::LogBeforeHang();
    else if (!s_memory.empty())
        text = "memory guard\n" + std::exchange(s_memory, {});
    if (text.empty())
        return;
    ++s_sent;
    text.resize(std::min<size_t>(text.size(), 46 * 1024));
    RequestWorldChunk request{};
    request.Kind = kKindCrash;
    request.Count = 1;
    request.Data = String(text.data(), text.size());
    m_transport.Send(request);
}

// Connected without being logged in: after a crash, or after loading a save of their own
void SharedWorldService::TryTicket() noexcept
{
    if (m_triedTicket || m_triedAutoLogin)
        return;
    m_triedTicket = true;
    std::string text;
    if (!ReadWholeFile(GetTicketPath(), text))
        return;
    // The file stays until logging in brings a new code: this try may break off with the connection
    const auto cEnd = text.find('\n');
    if (cEnd == std::string::npos || text.substr(0, cEnd) != m_transport.GetLastEndpoint())
        return;
    spdlog::info("Shared world: logging back in after a crash or a restart");
    m_world.GetOverlayService().SendSystemMessage("Logging you back in...");
    SendServerCommand(("!rejoin " + text.substr(cEnd + 1)).c_str());
}

// Nothing is kept for someone who isn't logged in, and the game looks almost the same
void SharedWorldService::WarnNotLoggedIn() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (!m_warnAt || cNow < *m_warnAt || m_loggedIn || m_offline || !m_transport.IsOnline())
        return;
    m_warnAt = cNow + kWarnAgain;
    Utils::ShowHudMessage("You are NOT in the shared world, nothing is saved. In the chat: !login name password");
    m_world.GetOverlayService().SendSystemMessage("You are NOT in the shared world yet and nothing you do is saved. Type: !login name password");
}

// The start save of 25/12 is older than the open cities and still has four doors of Solitude in the closed one, which stands empty behind it.
// The mod pack brings the same save with everything in its place, as .txt because a pack may not hold an .ess. Only that one file is replaced, nobody's own save.
void RenewStartSave(const fs::path& acSave) noexcept
{
    constexpr uintmax_t kOldSize = 2642072;
    std::error_code ec;
    const fs::path cNew = fs::path("Data") / "TogetherStart.txt";
    const uintmax_t cSize = fs::file_size(acSave, ec);
    if (ec || cSize != kOldSize || !fs::exists(cNew, ec) || fs::file_size(cNew, ec) == kOldSize)
        return;
    fs::path half = acSave;
    half += ".new";
    fs::copy_file(cNew, half, fs::copy_options::overwrite_existing, ec);
    if (!ec)
        fs::rename(half, acSave, ec);
    spdlog::info("Shared world: the start save is {}", ec ? "still the old one, " + ec.message() : std::string("renewed for the open cities"));
}

// Started from the desktop icon: STR_AUTOLOAD=<save> loads that save at the main menu, so nobody has to press Continue.
// World::Update doesn't run there yet.
void UpdateAutoLoad() noexcept
{
    static bool s_done = false;
    static std::optional<std::chrono::steady_clock::time_point> s_since;
    if (s_done)
        return;
    static const std::string cSave = GetEnv("STR_AUTOLOAD");
    std::error_code ec;
    if (cSave.empty() || !fs::exists(GetSavesDir() / (cSave + ".ess"), ec))
    {
        s_done = true;
        return;
    }
    static const bool s_isRenewed = cSave == "STR_Start" ? (RenewStartSave(GetSavesDir() / (cSave + ".ess")), true) : false;
    (void)s_isRenewed;
    const auto cNow = std::chrono::steady_clock::now();
    if (!SharedCharacter::IsMenuOpen("Main Menu"))
    {
        s_done = s_since.has_value(); // the player was faster
        return;
    }
    if (!s_since)
        s_since = cNow;
    if (cNow - *s_since < kMainMenuSettles)
        return;

    s_done = true;
    spdlog::info("Shared world: loading {} from the main menu", cSave);
    if (!LoadGameNamed(cSave.c_str()))
        spdlog::warn("Shared world: the game refused to load {}", cSave);
}

// Testing aid: STR_AUTOLOGIN="name password" logs in (registering first if needed) without typing in chat
void SharedWorldService::TryAutoLogin() noexcept
{
    if (m_triedAutoLogin || m_awaitingResume)
        return;
    const std::string cAutoLogin = GetEnv("STR_AUTOLOGIN");
    if (cAutoLogin.empty())
        return;
    m_triedAutoLogin = true;

    for (const char* command : {"!register ", "!login "})
        SendServerCommand((std::string(command) + cAutoLogin).c_str());
}

// Server commands go through chat; the server keeps them out of everyone's chat
void SharedWorldService::SendServerCommand(const char* acpCommand) noexcept
{
    SendChatMessageRequest request{};
    request.MessageType = kGlobalChat;
    request.ChatMessage = acpCommand;
    m_transport.Send(request);
}

void SharedWorldService::OnWorldChunk(const NotifyWorldChunk& acMessage) noexcept
{
    if (acMessage.Kind > kKindCoSave || acMessage.Count == 0 || acMessage.Index >= acMessage.Count)
        return;

    if (!m_download || m_download->TransferId != acMessage.TransferId)
    {
        // A reload while playing (!resync): keep the character as it is right now, it goes back on after the load
        if (m_characterState == CharacterState::Ready && SharedCharacter::CanCapture())
            SendCharacter();
        m_download = Download{};
        m_download->TransferId = acMessage.TransferId;
        m_world.GetOverlayService().SendSystemMessage("Downloading the world from the server...");
    }

    Download& download = *m_download;
    auto& parts = download.Parts[acMessage.Kind];
    if (parts.empty())
    {
        parts.resize(acMessage.Count);
        download.Expected[acMessage.Kind] = acMessage.Count;
    }
    if (download.Expected[acMessage.Kind] != acMessage.Count)
        return;

    parts[acMessage.Index].assign(acMessage.Data.c_str(), acMessage.Data.size());
    download.Received[acMessage.Kind]++;

    if (download.Received[kKindSave] == download.Expected[kKindSave] && download.Expected[kKindSave] > 0 &&
        download.Received[kKindCoSave] == download.Expected[kKindCoSave] && download.Expected[kKindCoSave] > 0)
    {
        FinishDownload();
    }
}

void SharedWorldService::FinishDownload() noexcept
{
    std::array<std::string, 2> files;
    for (int kind = 0; kind < 2; ++kind)
    {
        for (const auto& part : m_download->Parts[kind])
            files[kind] += part;
    }
    m_download.reset();

    const fs::path savesDir = GetSavesDir();
    std::error_code ec;
    fs::create_directories(savesDir, ec);

    const fs::path savePath = savesDir / (std::string(kWorldSaveName) + ".ess");
    const fs::path coSavePath = savesDir / (std::string(kWorldSaveName) + ".skse");
    if (!WriteWholeFile(savePath, files[kKindSave]))
    {
        spdlog::error("Shared world: couldn't write {}", savePath.string());
        m_world.GetOverlayService().SendSystemMessage("Couldn't write the world to your Saves folder.");
        return;
    }
    if (files[kKindCoSave].empty())
        fs::remove(coSavePath, ec);
    else
        WriteWholeFile(coSavePath, files[kKindCoSave]);

    spdlog::info("Shared world: world downloaded ({} KB)", files[kKindSave].size() / 1024);
    m_world.GetOverlayService().SendSystemMessage("World downloaded.");

    // The character comes right after the world; loading waits for it
    m_worldFilesReady = true;
    m_worldFilesReadyAt = std::chrono::steady_clock::now();
    if (m_characterState == CharacterState::Apply || m_characterState == CharacterState::Create)
        GoOfflineAndLoad();
}

void SharedWorldService::GoOfflineAndLoad() noexcept
{
    if (!m_worldFilesReady)
        return;
    m_worldFilesReady = false;
    m_offline = m_transport.IsOnline() && !m_resumeToken.empty();
    m_expectingWorldLoad = true;
    if (m_offline)
    {
        spdlog::info("Shared world: logging out to load the world, back in a moment");
        m_world.GetOverlayService().SendSystemMessage("Loading the server's world. You'll be back online in a moment.");
    }

    // Next tick, outside the message handling that got us here
    m_world.GetRunner().Queue(
        [this]()
        {
            if (m_offline)
                m_transport.Close();

            QueueMainLoopTask(
                [this]()
                {
                    if (!LoadGameNamed(kWorldSaveName))
                    {
                        spdlog::error("Shared world: the game refused to load {}", kWorldSaveName);
                        m_world.GetRunner().Queue(
                            [this]()
                            {
                                m_expectingWorldLoad = false;
                                m_world.GetOverlayService().SendSystemMessage("The game refused to load the world.");
                                GoBackOnline();
                            });
                    }
                });
        });
}

// Between a lost connection (or a try that failed) and being back in
void SharedWorldService::UpdateRejoin() noexcept
{
    if (!m_rejoinAt || !m_offline || !m_awaitingResume || m_transport.IsOnline())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < *m_rejoinAt)
        return;
    // fix26_resume: the server is sending a newer version, connecting again would only break that off
    if (m_world.ctx().at<UpdateService>().IsBusy())
    {
        m_rejoinAt = cNow + kRejoinAttempt;
        m_rejoinUntil = std::max(m_rejoinUntil, cNow + 60s);
        return;
    }
    if (cNow > m_rejoinUntil)
    {
        spdlog::warn("Shared world: couldn't get back in");
        m_rejoinAt.reset();
        m_awaitingResume = false;
        m_offline = false;
        s_blockLocalSaves = false;
        ResetCharacter();
        m_world.GetOverlayService().SendSystemMessage("Couldn't get back in. Your character is safe on the server: connect again and log in.");
        return;
    }
    GoBackOnline();
}

void SharedWorldService::GoBackOnline() noexcept
{
    if (!m_offline)
        return;
    const auto cNow = std::chrono::steady_clock::now();
    if (!m_rejoinAt)
        m_rejoinUntil = cNow + kRejoinFor;
    m_rejoinAt = cNow + kRejoinAttempt;
    m_awaitingResume = true;
    m_resumeSent = false;
    spdlog::info("Shared world: reconnecting");
    if (!m_transport.Reconnect())
    {
        m_offline = false;
        m_awaitingResume = false;
        m_rejoinAt.reset();
        m_world.GetOverlayService().SendSystemMessage("Couldn't reconnect by itself. Connect again and log in.");
    }
}

// The character is on the world: back online if we logged out for it, then the quest record
void SharedWorldService::CharacterSettled() noexcept
{
    if (m_offline)
        GoBackOnline();
    else
        SendServerCommand(EnterWorldCommand().c_str());
}

void SharedWorldService::OnCharacterData(const NotifyCharacterData& acMessage) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();

    if (acMessage.CharacterMode == NotifyCharacterData::kKeepCurrent)
    {
        // The world is this game's own: the character being played is this account's from now on
        spdlog::info("Shared world: no stored character, keeping the one being played");
        m_characterState = CharacterState::Ready;
        m_characterLastSent = {};
        SendServerCommand(EnterWorldCommand().c_str());
        return;
    }

    if (acMessage.CharacterMode == NotifyCharacterData::kCreateNew)
    {
        spdlog::info("Shared world: no stored character, making a new one");
        m_characterState = CharacterState::Create;
        m_characterStep = 0;
        m_characterNextStep = cNow + kAfterWorldLoad;
        if (m_worldFilesReady)
            GoOfflineAndLoad();
        return;
    }

    if (acMessage.Count == 0 || acMessage.Count > 256 || acMessage.Index >= acMessage.Count)
        return;
    if (m_characterParts.size() != acMessage.Count)
    {
        m_characterParts.clear();
        m_characterParts.resize(acMessage.Count);
        m_characterPartsReceived = 0;
    }
    if (m_characterParts[acMessage.Index].empty())
        m_characterPartsReceived++;
    m_characterParts[acMessage.Index].assign(acMessage.Data.c_str(), acMessage.Data.size());
    if (m_characterPartsReceived < acMessage.Count)
        return;

    m_characterBlob.clear();
    for (const auto& part : m_characterParts)
        m_characterBlob += part;
    m_characterParts.clear();
    m_characterPartsReceived = 0;

    spdlog::info("Shared world: character received ({} bytes)", m_characterBlob.size());
    m_characterState = CharacterState::Apply;
    m_characterStep = 0;
    m_characterNextStep = cNow + kAfterWorldLoad;
    if (m_worldFilesReady)
        GoOfflineAndLoad();
}

// The step in m_characterStep while the main thread is at work on the character
static constexpr int kOnMainThread = 100;
// A new character has its new face, the rest and the race menu come next
static constexpr int kNewFaceMade = 101;

void SharedWorldService::UpdateCharacter() noexcept
{
    // The character never arrived after the world: load anyway
    if (m_worldFilesReady && std::chrono::steady_clock::now() - m_worldFilesReadyAt > 15s)
        GoOfflineAndLoad();

    if ((!m_loggedIn && !m_offline) || m_characterState == CharacterState::None || m_expectingWorldLoad)
        return;

    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_characterNextStep || SharedCharacter::IsLoadingScreenUp())
        return;

    auto& overlay = m_world.GetOverlayService();

    if (m_characterState == CharacterState::Apply)
    {
        if (m_characterStep == 0)
        {
            m_characterData.emplace();
            if (!SharedCharacter::Parse(m_world, m_characterBlob, *m_characterData))
            {
                // Never a new one instead: that would be saved over it
                spdlog::error("Shared world: the stored character can't be read, logging out");
                overlay.SendSystemMessage("Your stored character can't be read by this version of the game. It's still on the server. Tell the host: there are backups in world\\players\\backups.");
                m_offline = false;
                m_awaitingResume = false;
                ResetCharacter();
                m_transport.Close();
                s_blockLocalSaves = false;
                return;
            }
            m_characterStep = 1;
            m_looksChanged = false;
            if (SharedCharacter::ApplyRace(m_world, *m_characterData))
            {
                m_looksChanged = true;
                m_characterNextStep = cNow + kAfterAppearance;
                return;
            }
        }
        if (m_characterStep == 1)
        {
            spdlog::info("Shared world: applying the character, looks");
            if (SharedCharacter::ApplyAppearance(m_world, *m_characterData))
                m_looksChanged = true;
            m_characterStep = 2;
            m_characterNextStep = cNow + kAfterAppearance;
        }
        else if (m_characterStep == 2)
        {
            spdlog::info("Shared world: applying the character, progress and items");
            // On the main thread: this runs next to the game's own update of the player, which was looking at the weapon
            // in their hand while it was being taken out of the bag (0x17E8A8 and 0x17E927 below 0x6D9D50, 25/12)
            m_characterStep = kOnMainThread;
            QueueMainLoopTask(
                [this, data = *m_characterData]()
                {
                    if (m_characterState != CharacterState::Apply || m_characterStep != kOnMainThread)
                        return;
                    SceneLocks::OnWorldLoaded();
                    SharedCharacter::ApplyState(m_world, data);
                    m_characterNextStep = std::chrono::steady_clock::now() + 500ms;
                    m_characterStep = 3;
                });
        }
        else if (m_characterStep == kOnMainThread)
        {
            return;
        }
        else if (m_characterStep == 3)
        {
            spdlog::info("Shared world: applying the character, place");
            SharedCharacter::ApplyPosition(m_world, *m_characterData);
            m_characterStep = 4;
            m_characterNextStep = cNow + 1s;
        }
        else if (m_characterStep == 4)
        {
            m_characterData.reset();
            if (!m_looksChanged)
            {
                FinishCharacterApply();
                return;
            }
            // The game builds the player's head only when a save loads: save this game as the local copy of the world
            // and load it again
            spdlog::info("Shared world: reloading so the head matches the character");
            overlay.SendSystemMessage("Putting your character's looks on...");
            const fs::path cSavePath = GetSavesDir() / (std::string(kWorldSaveName) + ".ess");
            std::error_code ec;
            fs::remove(cSavePath, ec);
            m_looksSaveRequestedAt = fs::file_time_type::clock::now();
            m_looksSaveStarted = cNow;
            m_looksSaveSize = 0;
            m_looksSaveSizeChanged = cNow;
            QueueMainLoopTask(
                []()
                {
                    if (!SaveGameNamed(kWorldSaveName))
                        spdlog::warn("Shared world: the game refused the looks save");
                });
            m_characterStep = 5;
            m_characterNextStep = cNow + 500ms;
        }
        else if (m_characterStep == 5)
        {
            const fs::path cSavePath = GetSavesDir() / (std::string(kWorldSaveName) + ".ess");
            std::error_code ec;
            const uintmax_t cSize = fs::exists(cSavePath, ec) ? fs::file_size(cSavePath, ec) : 0;
            if (cNow - m_looksSaveStarted > 30s)
            {
                spdlog::warn("Shared world: the looks save never finished, keeping the head as it is");
                FinishCharacterApply();
                return;
            }
            if (ec || cSize == 0)
                return;
            if (cSize != m_looksSaveSize)
            {
                m_looksSaveSize = cSize;
                m_looksSaveSizeChanged = cNow;
                return;
            }
            if (cNow - m_looksSaveSizeChanged < kSaveSettleTime)
                return;

            m_expectingWorldLoad = true;
            m_reloadingForLooks = true;
            m_characterStep = 6;
            QueueMainLoopTask(
                [this]()
                {
                    if (!LoadGameNamed(kWorldSaveName))
                    {
                        spdlog::error("Shared world: the game refused to reload for the looks");
                        m_world.GetRunner().Queue(
                            [this]()
                            {
                                m_expectingWorldLoad = false;
                                m_reloadingForLooks = false;
                            });
                    }
                });
        }
        else
        {
            // Back from the reload (or it was refused)
            FinishCharacterApply();
        }
        return;
    }

    if (m_characterState == CharacterState::Create)
    {
        if (m_characterStep == 0)
        {
            m_characterStep = kOnMainThread;
            QueueMainLoopTask(
                [this]()
                {
                    if (m_characterState != CharacterState::Create || m_characterStep != kOnMainThread)
                        return;
                    SharedCharacter::StartWithNewFace();
                    m_characterNextStep = std::chrono::steady_clock::now() + kAfterAppearance;
                    m_characterStep = kNewFaceMade;
                });
        }
        else if (m_characterStep == kNewFaceMade)
        {
            m_characterStep = kOnMainThread;
            QueueMainLoopTask(
                [this]()
                {
                    if (m_characterState != CharacterState::Create || m_characterStep != kOnMainThread)
                        return;
                    SharedCharacter::ResetForNewCharacter(m_world);
                    // Testing aid: STR_SKIPRACEMENU=1 keeps the reset character as it is
                    if (GetEnv("STR_SKIPRACEMENU").empty())
                    {
                        SharedCharacter::OpenRaceMenu();
                        m_world.GetOverlayService().SendSystemMessage("New character: pick your race, looks and name.");
                    }
                    m_raceMenuSeen = false;
                    m_raceMenuAskedAt = std::chrono::steady_clock::now();
                    m_characterNextStep = m_raceMenuAskedAt + 500ms;
                    m_characterStep = 1;
                });
        }
        else if (m_characterStep == kOnMainThread)
        {
            return;
        }
        else
        {
            if (SharedCharacter::IsRaceMenuOpen())
            {
                m_raceMenuSeen = true;
                return;
            }
            if (!m_raceMenuSeen && cNow - m_raceMenuAskedAt < kRaceMenuGrace)
                return;

            SharedCharacter::FinishNewCharacter(m_world);
            QueueMainLoopTask([]() { SharedCharacter::PutOnStartHelm(); });
            m_characterState = CharacterState::Ready;
            m_characterLastSent = {};
            overlay.SendSystemMessage("Character made. The server keeps it from now on.");
            CharacterSettled();
        }
        return;
    }

    // Ready: the server keeps a fresh copy. Soon after something went into or out of the bag: chests and other players keep
    // their side at once, and a game that ends suddenly would lose what it got in the meantime, or have what it gave away twice.
    if (m_characterChanged.exchange(false))
    {
        m_characterChangedAt = cNow;
        m_characterUnsent = true;
    }
    const auto cSinceSent = cNow - m_characterLastSent;
    const bool cSoon = m_characterUnsent && cNow >= m_characterQuietUntil && cSinceSent >= kCharacterSoonest &&
                       (cNow - m_characterChangedAt >= kCharacterSettles || cSinceSent >= kCharacterSoonest + kCharacterSettles);
    if (m_loggedIn && m_transport.IsOnline() && (cSoon || cSinceSent >= kCharacterSaveInterval) && SharedCharacter::CanCapture())
        SendCharacter();
}

static void RefreshViewSoon() noexcept;

void SharedWorldService::FinishCharacterApply() noexcept
{
    RefreshViewSoon();
    m_characterData.reset();
    m_characterState = CharacterState::Ready;
    // First save once the move has settled
    m_characterLastSent = std::chrono::steady_clock::now() - kCharacterSaveInterval + 10s;
    m_characterQuietUntil = std::chrono::steady_clock::now() + 10s;
    m_world.GetOverlayService().SendSystemMessage("Your character is loaded.");
    // Now quest steps the world save missed can run here
    CharacterSettled();
}

void SharedWorldService::SendCharacter() noexcept
{
    if (s_foreignSave)
        return;
    m_characterLastSent = std::chrono::steady_clock::now();
    m_characterUnsent = false;

    std::string blob = SharedCharacter::Capture(m_world);
    // It's written down more often now: say so when that takes long enough to feel
    static std::chrono::steady_clock::duration s_longest = 5ms;
    if (const auto cTook = std::chrono::steady_clock::now() - m_characterLastSent; cTook > s_longest)
    {
        s_longest = cTook;
        spdlog::info("Shared world: writing the character down took {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(cTook).count());
    }
    if (blob.empty())
        return;

    const uint32_t cSaveId = ++m_characterSaveId;
    const uint32_t cCount = static_cast<uint32_t>((blob.size() + kChunkSize - 1) / kChunkSize);
    for (uint32_t i = 0; i < cCount; ++i)
    {
        RequestCharacterSave request{};
        request.SaveId = cSaveId;
        request.Index = i;
        request.Count = cCount;
        const size_t cOffset = static_cast<size_t>(i) * kChunkSize;
        request.Data = String(blob.data() + cOffset, std::min(kChunkSize, blob.size() - cOffset));
        m_transport.Send(request);
    }
    spdlog::debug("Shared world: character sent ({} bytes)", blob.size());
    m_characterBlob = std::move(blob);
}

BSTEventResult SharedWorldService::OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*)
{
    m_world.ctx().at<WorldMarksService>().ForgetTurns();

    // A save of the player's own while logged in: quickload, the load menu, or Continue after quitting to the main menu
    if (!m_expectingWorldLoad && (m_loggedIn || m_offline))
        s_foreignSave = true;

    m_world.GetRunner().Queue(
        [this]()
        {
            if (s_foreignSave)
            {
                spdlog::warn("Shared world: a save of the player's own was loaded while logged in, logging out");
                m_offline = false;
                m_awaitingResume = false;
                m_rejoinAt.reset();
                ResetCharacter();
                m_transport.Close(); // clears the rest (OnDisconnected)
                m_loggedIn = false;
                s_blockLocalSaves = false;
                s_foreignSave = false;
                m_world.GetOverlayService().SendSystemMessage("You loaded a save of your own, so you're logged out. Your character is safe on the server. Reconnecting: log in with !login name password");
                if (!m_transport.Reconnect())
                    m_world.GetOverlayService().SendSystemMessage("Couldn't reconnect by itself. Connect again and log in.");
                return;
            }
            if (m_expectingWorldLoad)
            {
                m_expectingWorldLoad = false;
                spdlog::info("Shared world: the server's world is loaded");
                if (!m_reloadingForLooks)
                    m_world.GetOverlayService().SendSystemMessage("You're in the server's world.");

                if (m_reloadingForLooks)
                {
                    // Our own reload: the character is already on it
                    m_reloadingForLooks = false;
                    spdlog::info("Shared world: reloaded with the character's looks");
                }
                // A reload while playing: the world came with someone else's character again, put this one back
                else if (m_characterState == CharacterState::Ready && !m_characterBlob.empty())
                {
                    m_characterState = CharacterState::Apply;
                    m_characterStep = 0;
                }
                // Logged out to load and there's no character to put on: straight back
                else if (m_offline && m_characterState != CharacterState::Apply && m_characterState != CharacterState::Create)
                    GoBackOnline();
                m_characterNextStep = std::chrono::steady_clock::now() + kAfterWorldLoad;
            }

            // Testing aid: STR_AUTOCONNECT="127.0.0.1:10578" connects after the first load
            if (!m_triedAutoConnect && !m_transport.IsOnline())
            {
                m_triedAutoConnect = true;
                const std::string cAddress = GetEnv("STR_AUTOCONNECT");
                if (!cAddress.empty())
                {
                    spdlog::info("Shared world: auto-connecting to {}", cAddress);
                    if (const std::string cPassword = GetEnv("STR_PASSWORD"); !cPassword.empty())
                        m_transport.SetServerPassword(cPassword);
                    m_transport.Connect(cAddress);
                }
            }
        });

    return BSTEventResult::kOk;
}

void SharedWorldService::OnWorldSaveRequest(const NotifyWorldSaveRequest& acMessage) noexcept
{
    if (!m_worldHolder)
        return;
    // Still getting or loading the server's world: saving now would upload the wrong one. The server asks again.
    if (m_download || m_expectingWorldLoad || s_foreignSave)
    {
        spdlog::info("Shared world: save request {} ignored, the world is still loading", acMessage.TransferId);
        return;
    }

    const uint32_t cTransferId = acMessage.TransferId;

    const fs::path savesDir = GetSavesDir();
    std::error_code ec;
    fs::remove(savesDir / (std::string(kUploadSaveName) + ".ess"), ec);
    fs::remove(savesDir / (std::string(kUploadSaveName) + ".skse"), ec);

    PendingUpload pending{};
    pending.TransferId = cTransferId;
    pending.RequestedAt = fs::file_time_type::clock::now();
    pending.Started = std::chrono::steady_clock::now();
    pending.LastSizeChange = pending.Started;
    m_pendingUpload = pending;
    m_outgoing.clear();

    m_pendingUpload->LastTry = pending.Started;
    QueueWorldSave(cTransferId, true);
}

void SharedWorldService::QueueWorldSave(uint32_t aTransferId, bool aFirstTry) noexcept
{
    s_worldSaveRefused = false;
    QueueMainLoopTask(
        [aTransferId, aFirstTry]()
        {
            // Refused when saving isn't allowed right now (combat, a menu, the map...): tried again until it is
            // And not in another shape: whoever loads the world next would be hunted for it
            if (!SharedCharacter::IsInBeastForm() && SaveGameNamed(kUploadSaveName))
            {
                spdlog::info("Shared world: saving the world for upload {}", aTransferId);
                return;
            }
            s_worldSaveRefused = true;
            if (aFirstTry)
                spdlog::warn("Shared world: the game refused to save for upload {}, trying again every few seconds", aTransferId);
        });
}

void SharedWorldService::PollUpload() noexcept
{
    PendingUpload& pending = *m_pendingUpload;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - pending.Started > kUploadTimeout)
    {
        spdlog::warn("Shared world: the save for upload {} never finished", pending.TransferId);
        m_pendingUpload.reset();
        return;
    }

    if (s_worldSaveRefused)
    {
        if (cNow - pending.LastTry >= kSaveRetryInterval)
        {
            pending.LastTry = cNow;
            if (cNow - pending.Started > kSaveAnywayAfter && !SharedCharacter::IsMenuOpen("RaceSex Menu"))
                SceneLocks::AllowSaving();
            QueueWorldSave(pending.TransferId, false);
        }
        return;
    }

    const fs::path savePath = GetSavesDir() / (std::string(kUploadSaveName) + ".ess");
    std::error_code ec;
    if (!fs::exists(savePath, ec))
        return;

    const uintmax_t cSize = fs::file_size(savePath, ec);
    if (ec || cSize == 0)
        return;
    if (cSize != pending.LastSize)
    {
        pending.LastSize = cSize;
        pending.LastSizeChange = cNow;
        return;
    }
    // The game writes the save on its own thread: wait until the file stops changing
    if (cNow - pending.LastSizeChange < kSaveSettleTime)
        return;

    QueueUploadFiles();
}

void SharedWorldService::QueueUploadFiles() noexcept
{
    const uint32_t cTransferId = m_pendingUpload->TransferId;
    const auto cRequestedAt = m_pendingUpload->RequestedAt;
    m_pendingUpload.reset();

    const fs::path savesDir = GetSavesDir();
    std::array<std::string, 2> files;
    if (!ReadWholeFile(savesDir / (std::string(kUploadSaveName) + ".ess"), files[kKindSave]))
        return;

    // The SKSE co-save only counts if this save wrote it
    std::error_code ec;
    const fs::path coSavePath = savesDir / (std::string(kUploadSaveName) + ".skse");
    if (fs::exists(coSavePath, ec) && fs::last_write_time(coSavePath, ec) >= cRequestedAt)
        ReadWholeFile(coSavePath, files[kKindCoSave]);

    for (uint8_t kind = 0; kind < 2; ++kind)
    {
        const std::string& data = files[kind];
        const uint32_t cCount = std::max<uint32_t>(1, static_cast<uint32_t>((data.size() + kChunkSize - 1) / kChunkSize));
        for (uint32_t i = 0; i < cCount; ++i)
        {
            OutgoingChunk chunk{};
            chunk.TransferId = cTransferId;
            chunk.Kind = kind;
            chunk.Index = i;
            chunk.Count = cCount;
            const size_t cOffset = static_cast<size_t>(i) * kChunkSize;
            if (cOffset < data.size())
                chunk.Data = data.substr(cOffset, kChunkSize);
            m_outgoing.push_back(std::move(chunk));
        }
    }

    spdlog::info("Shared world: uploading the world ({} KB) as transfer {}", files[kKindSave].size() / 1024, cTransferId);
}

// Arriving somewhere else (a world loading, fast travel with a party) while the Tab menu is swinging in or out leaves the
// camera in between for good: the view stands still while the player walks off, and not even loading a save helps.
// No swing takes six seconds.
static void UnstickCamera() noexcept
{
    static std::optional<std::chrono::steady_clock::time_point> s_since;
    const auto* pCamera = PlayerCamera::Get();
    const UI* pUI = UI::Get();
    bool between = pCamera && pUI && pCamera->currentState && (pCamera->currentState->id == TESCameraState::kPCTransition || pCamera->currentState->id == TESCameraState::kTween || (pCamera->currentState->id == TESCameraState::kBleedout && !PlayerCharacter::Get()->actorState.IsBleedingOut() && !PlayerCharacter::Get()->IsDead()));
    for (uint32_t i = 0; between && i < pUI->menuStack.length; ++i)
    {
        if (pUI->menuStack[i] && pUI->menuStack[i]->PausesGame())
            between = false;
    }
    // Lying on the ground or getting up has that view too. Taken into first person then, they never finish getting up (10:51, 27/12).
    if (between && PlayerCharacter::Get()->actorState.IsKnockedDown())
        between = false;
    if (between && (pUI->GetMenuOpen(BSFixedString("TweenMenu")) || pUI->GetMenuOpen(BSFixedString("Loading Menu"))))
        between = false;
    if (!between)
    {
        s_since.reset();
        return;
    }
    const auto cNow = std::chrono::steady_clock::now();
    if (!s_since)
        s_since = cNow;
    if (cNow - *s_since < 6s)
        return;
    s_since.reset();
    spdlog::warn("Shared world: the camera was stuck between two views, back to first person");
    QueueMainLoopTask([]() { PlayerCamera::Get()->ForceFirstPerson(); });
}

// Putting on the race, looks and gear of a character while the game is in first person can leave the body for third
// person visible in front of the camera (axe and arms in view, 26/12). Going out and back in sorts out which one is drawn.
static std::optional<std::chrono::steady_clock::time_point> s_viewCheck;
static bool s_isViewOut = false;

static void RefreshViewSoon() noexcept
{
    s_isViewOut = false;
    s_viewCheck = std::chrono::steady_clock::now() + 1500ms;
}

static void RefreshView() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (!s_viewCheck || cNow < *s_viewCheck)
        return;
    const auto* pCamera = PlayerCamera::Get();
    const UI* pUI = UI::Get();
    auto* pPlayer = PlayerCharacter::Get();
    if (!pCamera || !pCamera->currentState || !pUI || !pPlayer || !pPlayer->GetNiNode() || pUI->GetMenuOpen(BSFixedString("Loading Menu")))
        return;
    for (uint32_t i = 0; i < pUI->menuStack.length; ++i)
    {
        if (pUI->menuStack[i] && pUI->menuStack[i]->PausesGame())
            return;
    }
    if (!s_isViewOut)
    {
        s_viewCheck.reset();
        const auto cId = pCamera->currentState->id;
        spdlog::info("Shared world: the character is on, view {}", static_cast<int>(cId));
        if (cId != TESCameraState::kFirstPerson && (cId != TESCameraState::kBleedout || pPlayer->actorState.IsBleedingOut()))
            return;
        s_isViewOut = true;
        s_viewCheck = cNow + 700ms;
        QueueMainLoopTask([]() { PlayerCamera::Get()->ForceThirdPerson(); });
        return;
    }
    s_isViewOut = false;
    s_viewCheck.reset();
    spdlog::info("Shared world: view refreshed after the character was put on");
    QueueMainLoopTask([]() { PlayerCamera::Get()->ForceFirstPerson(); });
}

void ShowCharacterWait(bool aIsWaiting) noexcept; // UpdateService.cpp

void SharedWorldService::OnUpdate(const UpdateEvent&) noexcept
{
    // Somebody making a new character is in the race menu, there's nothing to wait for
    ShowCharacterWait((m_loggedIn || m_offline) && m_characterState != CharacterState::Create && !IsPlaying());
    if (m_pendingUpload)
        PollUpload();

    QueueMainLoopTask(
        []()
        {
            if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
                pPlayer->DropStaleHands();
        });
    UpdateRejoin();
    if (const auto cNow = std::chrono::steady_clock::now(); s_joinAgainAt && !m_offline && !m_transport.IsOnline() && cNow >= *s_joinAgainAt)
    {
        if (cNow > s_joinAgainUntil)
        {
            s_joinAgainAt.reset();
            spdlog::warn("Shared world: couldn't join again");
            m_world.GetOverlayService().SendSystemMessage("Couldn't get through. Connect again, you'll be logged in by itself.");
        }
        else
        {
            s_joinAgainAt = cNow + kRejoinAttempt;
            // The server sends a newer version: connecting again would only break that off
            if (!m_world.ctx().at<UpdateService>().IsBusy())
            {
                spdlog::info("Shared world: joining again");
                if (!m_transport.Reconnect())
                    s_joinAgainAt.reset();
            }
        }
    }
    WarnNotLoggedIn();
    UpdateCharacter();
    OwnNature::OnUpdate();
    UpdateRewards();
    SharedCharacter::UpdateUnlearning();
    UpdateTestCommands();
    UnstickCamera();
    RefreshView();
    SendTroubles();

    // The connection drops reliable messages once its send buffer (512 KB by default) is full, so only send while
    // little is still queued or waiting for an acknowledgement
    while (!m_outgoing.empty() && m_transport.IsOnline())
    {
        const auto cStatus = m_transport.GetConnectionStatus();
        if (cStatus.m_cbPendingReliable + cStatus.m_cbSentUnackedReliable > kMaxInFlight)
            break;

        OutgoingChunk& chunk = m_outgoing.front();
        RequestWorldChunk request{};
        request.TransferId = chunk.TransferId;
        request.Kind = chunk.Kind;
        request.Index = chunk.Index;
        request.Count = chunk.Count;
        request.Data = String(chunk.Data.data(), chunk.Data.size());
        m_transport.Send(request);
        m_outgoing.pop_front();

        if (m_outgoing.empty())
            spdlog::info("Shared world: world upload sent");
    }
}

// ---- Quest rewards ---------------------------------------------------------------------------------------------
// TES3MP gives quest rewards to whoever finished the quest. Here everybody gets them: this game reports what its player
// gets from quest progress (items and gold, spells and powers, shouts), and the server hands each account whatever it
// doesn't have yet. Party members who are online usually get the reward themselves, because the quest stage runs in
// their game too; the server counts that as theirs.

void SharedWorldService::OnEquipmentChange(const EquipmentChangeEvent& acEvent) noexcept
{
    if (acEvent.ActorId == 0x14)
        m_characterChanged = true;
}

BSTEventResult SharedWorldService::OnEvent(const TESContainerChangedEvent* apEvent, const EventDispatcher<TESContainerChangedEvent>*)
{
    if (apEvent && (apEvent->newContainerID == 0x14 || apEvent->oldContainerID == 0x14))
        m_characterChanged = true;
    // Only items that appear from nowhere: a world pickup has a reference, looting and buying come from a container.
    // Nothing we put there ourselves: what somebody else dropped goes to the ground through the player's bag, and with a
    // quest beginning in the same seconds everybody was given it as a reward (seen 27/12 21:13)
    if (!apEvent || s_givingRewards || IsGivingItem() || apEvent->oldContainerID != 0 || apEvent->referenceHandle != 0 || apEvent->itemCount <= 0 || apEvent->newContainerID != 0x14)
        return BSTEventResult::kOk;

    const uint32_t cItemId = apEvent->baseObjectID;
    const int32_t cCount = apEvent->itemCount;
    const auto cAt = std::chrono::steady_clock::now();
    m_world.GetRunner().Queue([this, cItemId, cCount, cAt]() { OnItemGained(cItemId, cCount, cAt); });
    return BSTEventResult::kOk;
}

BSTEventResult SharedWorldService::OnEvent(const TESQuestStageEvent* apEvent, const EventDispatcher<TESQuestStageEvent>*)
{
    if (!apEvent)
        return BSTEventResult::kOk;

    const uint32_t cQuestId = apEvent->formId;
    const uint16_t cStage = apEvent->stageId;
    const auto cAt = std::chrono::steady_clock::now();
    m_world.GetRunner().Queue([this, cQuestId, cStage, cAt]() { OnQuestStage(cQuestId, cStage, cAt); });
    return BSTEventResult::kOk;
}

void SharedWorldService::OnQuestStage(uint32_t aQuestId, uint16_t aStage, std::chrono::steady_clock::time_point aAt) noexcept
{
    // Quests in the journal (main, factions, Daedric, side and misc). Hidden ones tick all the time.
    TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(aQuestId));
    if (!pQuest || QuestService::IsNonSyncableQuest(pQuest) || QuestService::GetSharedType(pQuest) == TESQuest::Type::None)
        return;
    m_recentStages.push_back({aQuestId, aStage, aAt});
}

void SharedWorldService::OnItemGained(uint32_t aItemId, int32_t aCount, std::chrono::steady_clock::time_point aAt) noexcept
{
    if (m_characterState != CharacterState::Ready || !m_loggedIn || m_offline || !m_transport.IsOnline())
        return;
    for (const char* cpMenu : kNoRewardMenus)
    {
        if (SharedCharacter::IsMenuOpen(cpMenu))
            return;
    }
    if (WasJustGiven(aItemId, aAt))
        return;
    // An arrow that hit the player comes from nowhere too
    const TESForm* pItem = TESForm::GetById(aItemId);
    if (aCount == 1 && pItem && pItem->formType == FormType::Ammo)
        return;
    m_rewardCandidates.push_back({QuestReward::kItem, aItemId, aCount, aAt});
}

bool SharedWorldService::WasJustGiven(uint32_t aFormId, std::chrono::steady_clock::time_point aAt) const noexcept
{
    for (const auto& [formId, at] : m_recentlyGiven)
    {
        if (formId == aFormId && aAt >= at - 1s && aAt <= at + 5s)
            return true;
    }
    return false;
}

void SharedWorldService::OnQuestRewards(const NotifyQuestRewards& acMessage) noexcept
{
    for (const auto& reward : acMessage.Rewards)
    {
        if (m_givenRewardIds.count(reward.Id))
        {
            // Given already, the acknowledgement must have been lost
            m_rewardAcks.push_back(reward.Id);
            continue;
        }
        const bool cQueued = std::any_of(m_incomingRewards.begin(), m_incomingRewards.end(), [&](const QuestReward& acQueued) { return acQueued.Id == reward.Id; });
        if (!cQueued)
            m_incomingRewards.push_back(reward);
    }
    spdlog::info("Shared world: {} quest rewards from the server", acMessage.Rewards.size());
}

namespace
{
// Everybody gets a copy of a quest item someone found. Whoever already holds enough of them (their own game gave them
// one, or they were next to the finder) gets nothing. Finished quests count too, for accounts made later.
void GiveQuestItem(const QuestReward& acReward, uint32_t aFormId, std::map<uint32_t, int32_t>& aHeld, uint32_t& aGiven, std::vector<std::string>& aQuests) noexcept
{
    if (!aFormId)
    {
        spdlog::warn("Shared world: quest item {} ({:X}:{:X}) doesn't exist here", acReward.Id, acReward.Form.ModId, acReward.Form.BaseId);
        return;
    }
    auto it = aHeld.find(aFormId);
    if (it == aHeld.end())
        it = aHeld.emplace(aFormId, SharedCharacter::CountItem(aFormId)).first;
    const int32_t cMissing = std::min<int32_t>(std::max(1, acReward.Count), static_cast<int32_t>(acReward.Stage) - it->second);
    if (cMissing <= 0)
    {
        spdlog::info("Shared world: already holding quest item {} ({:X} x{}, {})", acReward.Id, aFormId, it->second, acReward.QuestName.c_str());
        return;
    }
    if (!SharedCharacter::GiveReward(QuestReward::kQuestItem, aFormId, cMissing))
    {
        spdlog::warn("Shared world: couldn't give quest item {} ({:X})", acReward.Id, aFormId);
        return;
    }
    it->second += cMissing;
    aGiven += cMissing;
    const std::string cQuest(acReward.QuestName.c_str());
    if (!cQuest.empty() && std::find(aQuests.begin(), aQuests.end(), cQuest) == aQuests.end())
        aQuests.push_back(cQuest);
    spdlog::info("Shared world: gave quest item {} ({:X} x{}, {})", acReward.Id, aFormId, cMissing, acReward.QuestName.c_str());
}
} // namespace

void SharedWorldService::FindQuestItems(Vector<QuestReward>& aFound) noexcept
{
    Vector<SharedCharacter::QuestItem> items;
    SharedCharacter::ListQuestItems(items);

    std::set<std::tuple<uint32_t, uint32_t, uint32_t>> held;
    for (const auto& item : items)
    {
        const auto cKey = std::make_tuple(item.QuestId, item.AliasId, item.FormId);
        if (!held.insert(cKey).second || m_knownQuestItems.count(cKey))
            continue;

        QuestReward reward{};
        reward.RewardKind = QuestReward::kQuestItem;
        reward.Stage = static_cast<uint16_t>(item.AliasId);
        const TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(item.QuestId));
        if (!pQuest)
            continue;
        if (!m_world.GetModSystem().GetServerModId(item.FormId, reward.Form) || !m_world.GetModSystem().GetServerModId(item.QuestId, reward.Quest))
            continue;
        if (const char* cpName = pQuest->fullName.value.AsAscii())
            reward.QuestName = cpName;
        aFound.push_back(std::move(reward));
    }
    m_knownQuestItems = std::move(held);
}

void SharedWorldService::UpdateRewards() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    while (!m_recentStages.empty() && cNow - m_recentStages.front().At > 30s)
        m_recentStages.pop_front();
    while (!m_recentlyGiven.empty() && cNow - m_recentlyGiven.front().second > 10s)
        m_recentlyGiven.pop_front();

    const bool cPlaying = m_characterState == CharacterState::Ready && m_loggedIn && !m_offline && m_transport.IsOnline();
    if (!cPlaying)
    {
        // Loading or putting the character on: nothing the game hands out now is a reward
        m_rewardCandidates.clear();
        m_knownSpells.reset();
        m_knownShouts.reset();
        m_knownQuestItems.clear(); // the next time they're in the world, everything they hold is reported again
        return;
    }

    ModSystem& modSystem = m_world.GetModSystem();
    const bool cFree = SharedCharacter::CanCapture();
    Vector<QuestReward> found;

    // Rewards from the server, given while the player is in their own body and not loading
    if (cFree && !m_incomingRewards.empty())
    {
        uint32_t given = 0;
        std::vector<std::string> quests;
        uint32_t questItemsGiven = 0, spellsTaken = 0, thingsTaken = 0;
        std::vector<std::string> questItemQuests;
        std::map<uint32_t, int32_t> held; // quest items, so a batch counts what it just added itself
        s_givingRewards = true;
        while (!m_incomingRewards.empty())
        {
            const QuestReward reward = m_incomingRewards.front();
            m_incomingRewards.pop_front();
            const uint32_t cFormId = modSystem.GetGameId(reward.Form);
            if (reward.RewardKind == QuestReward::kQuestItem)
            {
                GiveQuestItem(reward, cFormId, held, questItemsGiven, questItemQuests);
                if (cFormId)
                    m_recentlyGiven.emplace_back(cFormId, cNow);
            }
            else if (reward.RewardKind == QuestReward::kImbue)
            {
                const std::string cWords = cFormId ? SharedCharacter::Imbue(cFormId, reward.QuestName.c_str()) : std::string();
                if (!cWords.empty())
                    m_world.GetOverlayService().SendSystemMessage(cWords.c_str());
                else
                    spdlog::warn("Shared world: couldn't enchant {:X} ({})", cFormId, reward.QuestName.c_str());
            }
            else if (cFormId && (reward.RewardKind == QuestReward::kUnlearn || reward.RewardKind == QuestReward::kTakeBack))
            {
                SharedCharacter::GiveReward(reward.RewardKind, cFormId, reward.Count);
                const std::string_view cWhy(reward.QuestName.c_str()); // "gift: <count> <name>"
                if (cWhy.ends_with(" Payment") || cWhy.ends_with(" Broken lockpick")) // paid or used up: the server says so itself
                    spdlog::info("Shared world: {:X} x{} taken, {}", cFormId, reward.Count, cWhy);
                else
                {
                    ++(reward.RewardKind == QuestReward::kUnlearn ? spellsTaken : thingsTaken);
                    spdlog::info("Shared world: the Dragonborn takes {:X} back", cFormId);
                }
            }
            else if (cFormId && SharedCharacter::GiveReward(reward.RewardKind, cFormId, reward.Count))
            {
                ++given;
                const std::string cQuest = reward.QuestName.empty() ? std::string("a word wall") : std::string(reward.QuestName.c_str());
                if (std::find(quests.begin(), quests.end(), cQuest) == quests.end())
                    quests.push_back(cQuest);
                m_recentlyGiven.emplace_back(cFormId, cNow);
                if (reward.RewardKind == QuestReward::kSpell && m_knownSpells)
                    m_knownSpells->push_back(cFormId);
                if (reward.RewardKind == QuestReward::kShout && m_knownShouts)
                    m_knownShouts->push_back(cFormId);
                spdlog::info("Shared world: gave quest reward {} ({:X} x{}, {})", reward.Id, cFormId, reward.Count, reward.QuestName.c_str());
            }
            else
                spdlog::warn("Shared world: couldn't give quest reward {} ({:X}:{:X})", reward.Id, reward.Form.ModId, reward.Form.BaseId);
            m_givenRewardIds.insert(reward.Id);
            m_rewardAcks.push_back(reward.Id);
        }
        s_givingRewards = false;
        if (spellsTaken || thingsTaken)
        {
            SharedCharacter::ShowTaken();
            const std::string cSpells = spellsTaken ? fmt::format("{} {} you learned from his books", spellsTaken, spellsTaken == 1 ? "spell" : "spells") : std::string();
            const std::string cThings = thingsTaken ? fmt::format("{} {} of his", thingsTaken, thingsTaken == 1 ? "thing" : "things") : std::string();
            m_world.GetOverlayService().SendSystemMessage(fmt::format("The Dragonborn took back {}{}{}.", cSpells, spellsTaken && thingsTaken ? " and " : "", cThings));
        }
        if (given)
        {
            std::string from;
            for (size_t i = 0; i < quests.size() && i < 4; ++i)
                from += (i ? ", " : "") + quests[i];
            if (quests.size() > 4)
                from += ", ...";
            m_world.GetOverlayService().SendSystemMessage(fmt::format("Shared quest rewards: {} ({})", given, from));
        }
        if (questItemsGiven)
        {
            std::string from;
            for (size_t i = 0; i < questItemQuests.size() && i < 4; ++i)
                from += (i ? ", " : "") + questItemQuests[i];
            m_world.GetOverlayService().SendSystemMessage(fmt::format("Shared quest items: {}{}", questItemsGiven, from.empty() ? std::string() : " (" + from + ")"));
        }
    }

    // Quest items the player got hold of, wherever they came from: a body, a chest, the ground or a script
    if (cFree && cNow - m_lastQuestItemPoll >= kQuestItemPollInterval)
    {
        m_lastQuestItemPoll = cNow;
        FindQuestItems(found);
    }

    // Spells and powers the game just gave the player
    if (cNow - m_lastSpellPoll >= kSpellPollInterval)
    {
        m_lastSpellPoll = cNow;
        Vector<uint32_t> spells;
        SharedCharacter::ListGivenSpells(spells);
        if (m_knownSpells)
        {
            for (uint32_t id : spells)
            {
                if (std::find(m_knownSpells->begin(), m_knownSpells->end(), id) == m_knownSpells->end() && !WasJustGiven(id, cNow))
                    m_rewardCandidates.push_back({QuestReward::kSpell, id, 1, cNow});
            }
        }
        m_knownSpells = std::move(spells);
    }

    // Shouts come from word walls and the Greybeards: always shared
    if (cFree && cNow - m_lastShoutPoll >= kShoutPollInterval)
    {
        m_lastShoutPoll = cNow;
        Vector<uint32_t> shouts;
        SharedCharacter::ListShouts(shouts);
        if (m_knownShouts)
        {
            for (uint32_t id : shouts)
            {
                if (std::find(m_knownShouts->begin(), m_knownShouts->end(), id) != m_knownShouts->end() || WasJustGiven(id, cNow))
                    continue;
                QuestReward reward{};
                reward.RewardKind = QuestReward::kShout;
                if (modSystem.GetServerModId(id, reward.Form))
                    found.push_back(std::move(reward));
            }
        }
        m_knownShouts = std::move(shouts);
    }

    // Items and spells: rewards when a quest stage was set around the same time
    for (auto it = m_rewardCandidates.begin(); it != m_rewardCandidates.end();)
    {
        if (cNow - it->At < kRewardBefore)
        {
            ++it; // a stage can still come
            continue;
        }

        const StageHit* pHit = nullptr;
        for (const auto& hit : m_recentStages)
        {
            if (it->At + kRewardBefore >= hit.At && it->At <= hit.At + kRewardAfter)
                pHit = &hit;
        }
        if (pHit && !(it->Kind == QuestReward::kItem && SharedCharacter::IsQuestItem(m_world, it->FormId)))
        {
            QuestReward reward{};
            reward.RewardKind = it->Kind;
            reward.Stage = pHit->Stage;
            reward.Count = it->Count;
            if (modSystem.GetServerModId(it->FormId, reward.Form) && modSystem.GetServerModId(pHit->QuestId, reward.Quest))
            {
                // Courier letters and the like have no name
                const TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(pHit->QuestId));
                if (const char* cpName = pQuest ? pQuest->fullName.value.AsAscii() : nullptr)
                    reward.QuestName = cpName;
                auto same = std::find_if(found.begin(), found.end(), [&](const QuestReward& acOther) {
                    return acOther.RewardKind == reward.RewardKind && acOther.Form == reward.Form && acOther.Quest == reward.Quest && acOther.Stage == reward.Stage;
                });
                if (same != found.end())
                    same->Count += reward.Count;
                else
                    found.push_back(std::move(reward));
            }
        }
        it = m_rewardCandidates.erase(it);
    }

    if (found.empty() && m_rewardAcks.empty())
        return;

    RequestQuestRewards request{};
    for (const auto& reward : found)
        spdlog::info("Shared world: quest reward found, kind {} form {:X}:{:X} x{} ({} stage {})", reward.RewardKind, reward.Form.ModId, reward.Form.BaseId, reward.Count, reward.QuestName.c_str(), reward.Stage);
    request.Found = std::move(found);
    request.Received = std::move(m_rewardAcks);
    m_rewardAcks.clear();
    m_transport.Send(request);
}
