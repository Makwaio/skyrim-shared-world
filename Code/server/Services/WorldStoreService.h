#pragma once

#include <Events/PacketEvent.h>
#include <Structs/GameId.h>
#include <Structs/QuestState.h>
#include <Structs/Vector3_NetQuantize.h>

#include <array>
#include <deque>
#include <map>
#include <optional>
#include <set>

struct World;
struct Player;
struct UpdateEvent;
struct PlayerJoinEvent;
struct PlayerLeaveEvent;
struct RequestWorldChunk;
struct RequestCharacterSave;
struct RequestQuestUpdate;
struct RequestQuestState;
struct RequestQuestRewards;
struct RequestMapUpdate;
struct RequestDeathStateChange;
struct RequestInventoryChanges;
struct LockChangeRequest;
struct ActivateRequest;

// Files next to the world, and plugin names for the ids in them (server mod ids are different every run)
namespace WorldFiles
{
bool Read(const std::filesystem::path& acPath, std::string& aOut) noexcept;
bool Write(const std::filesystem::path& acPath, const std::string& acData) noexcept; // all of it or nothing
bool ModIdToName(World& aWorld, uint32_t aModId, std::string& aName) noexcept;
bool ModNameToId(World& aWorld, const std::string& acName, uint32_t& aModId) noexcept;
} // namespace WorldFiles

/**
 * @brief Shared world (TES3MP style): the server owns the one world and every character.
 *
 * Players log in with /register and /login in chat. The world is a save file kept in world/ next to
 * the server. One logged-in player, the world holder, saves and uploads it when asked. Everyone else
 * downloads it when they log in and loads it with their own character, kept in players/.
 */
struct WorldStoreService
{
    WorldStoreService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~WorldStoreService() noexcept = default;

    TP_NOCOPYMOVE(WorldStoreService);

    // Handles /register, /login and /world in chat. True when the message was a command and must not be broadcast.
    bool HandleChatCommand(Player* apPlayer, const String& acMessage) noexcept;

    [[nodiscard]] bool IsEnabled() const noexcept;
    [[nodiscard]] bool IsLoggedIn(const Player* apPlayer) const noexcept;
    // The name they log in with, the way it's kept. Empty: they aren't logged in
    [[nodiscard]] std::string AccountOf(const Player* apPlayer) const noexcept;
    // Their favorites hotkeys cast spells at once (Gameplay:sQuickCast)
    [[nodiscard]] bool IsQuickCaster(const Player* apPlayer) const noexcept;
    [[nodiscard]] bool IsNoConsole(const Player* apPlayer) const noexcept;
    bool IsOnList(const Player* apPlayer, const char* acpNames) const noexcept; // login names with commas between them, or all
    // Their game has the server's world and their own character
    [[nodiscard]] bool IsInWorld(const Player* apPlayer) const noexcept;
    // A game that just got the world catches up with quests that are over: what it reports of them isn't news
    [[nodiscard]] bool IsCatchingUp(const Player* apPlayer, const RequestQuestUpdate& acUpdate) noexcept;
    // Who and what a quest that just started is about, for the other games. The first one to start it decides.
    [[nodiscard]] Vector<QuestState::Role> AgreeOnRoles(const Player* apPlayer, const RequestQuestUpdate& acUpdate) noexcept;
    [[nodiscard]] std::filesystem::path WorldDir() const noexcept;
    // A game that is wrong in too many places gets the world anew, like with !resync. False for the one whose game is the world
    bool Reload(Player* apPlayer) noexcept;

    // Something for one player, the way /give does it
    // aKind as QuestReward::Kind: an item, a spell to learn, a spell to forget, a thing to take away
    void GiveOne(Player* apPlayer, const GameId& acForm, const std::string& acName, int32_t aCount = 1, uint8_t aKind = 0) noexcept;
    // Someone fills a role in a quest that is in the journal now, with something left to do
    [[nodiscard]] bool IsInQuest(const GameId& acId) const noexcept;
    // The same, for the quests of one player's game
    [[nodiscard]] bool Needs(ConnectionId_t aOf, const GameId& acId) const noexcept;
    // Somebody who isn't a player got a quest this far (the Dragonborn). It counts for everybody, like a stage of a player.
    // False when that quest is over already or can't be in a journal.
    bool ReachStage(const std::string& acPlugin, uint32_t aId, uint8_t aType, uint16_t aStage) noexcept;

    // The server window's /give: "<player or all> <item name or id> [how many]"
    void Give(const std::string& acLine) noexcept;

  protected:
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnWorldChunk(const PacketEvent<RequestWorldChunk>& acMessage) noexcept;
    void OnCharacterSave(const PacketEvent<RequestCharacterSave>& acMessage) noexcept;
    void OnQuestUpdate(const PacketEvent<RequestQuestUpdate>& acMessage) noexcept;
    void OnQuestRewards(const PacketEvent<RequestQuestRewards>& acMessage) noexcept;
    void OnMapUpdate(const PacketEvent<RequestMapUpdate>& acMessage) noexcept;
    void OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept;
    void OnItemMoved(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept;
    void OnLockChanged(const PacketEvent<LockChangeRequest>& acMessage) noexcept;
    void OnActivated(const PacketEvent<ActivateRequest>& acMessage) noexcept;

  private:
    struct Account
    {
        String Name;
        bool LoggedIn{false};
        std::chrono::steady_clock::time_point JoinedAt{std::chrono::steady_clock::now()};
        bool ToldHow{false}; // how to log in through the chat, only for somebody the login window didn't help
        bool WaitingForWorld{false}; // logged in, waits for the holder's fresh upload before downloading
        std::chrono::steady_clock::time_point WaitingSince{};
        std::chrono::steady_clock::time_point DownloadDoneAt{}; // last world sent to them, they load it after
        bool InWorld{false}; // their game has the server's world and their own character (they asked for the quest record)
        std::chrono::steady_clock::time_point InWorldSince{};
        // The character being received from this player, in pieces
        uint32_t CharacterSaveId{};
        Vector<std::string> CharacterParts;
        uint32_t CharacterReceived{};
        std::chrono::steady_clock::time_point CharacterKeptAt{}; // the last backup
        bool CharacterInPlay{}; // this connection sent it at least once
        std::string UsedTicket; // the code they came back with, by its hash: good until their game has the next one
        // Quest rewards this account has (kept in players/<name>.rewards) and ones sent but not confirmed yet
        bool RewardsLoaded{false};
        std::set<uint32_t> RewardsReceived;
        std::set<uint32_t> RewardsInFlight;
        // Where they are on the map (the last outdoor spot while they're inside)
        bool OnMap{false};
        GameId MapWorld{};
        Vector3_NetQuantize MapPosition{};
    };

    struct Outgoing
    {
        uint32_t TransferId{};
        uint8_t Kind{};
        std::string Data;
        uint32_t NextIndex{};
        uint32_t Count{};
    };

    struct Upload
    {
        uint32_t TransferId{};
        // Kind 0 is the .ess save, kind 1 the .skse co-save (one empty chunk when there is none)
        std::array<Vector<std::string>, 2> Parts;
        std::array<uint32_t, 2> Received{};
        std::array<uint32_t, 2> Expected{};
    };

    void Reply(Player* apPlayer, const String& acText) const noexcept;
    void SendStatus(Player* apPlayer) noexcept;
    void CompleteLogin(Player* apPlayer) noexcept;
    void DropOtherLogin(ConnectionId_t aId, const std::string& acKey) noexcept;
    void KeepCharacter(Account& aAccount) noexcept;
    [[nodiscard]] static bool IsLocal(const Player* apPlayer) noexcept;
    void QueueWorldDownload(Player* apPlayer) noexcept;
    void SendCharacter(Player* apPlayer, bool aKeepCurrentIfNone) noexcept;
    void RequestWorldUpload() noexcept;
    void ChooseHolder(std::optional<ConnectionId_t> aNot = std::nullopt) noexcept;
    void FinishUpload() noexcept;
    void StoreCrashReport(const std::string& acName, const std::string& acText) noexcept;
    void LoadQuestRecord() noexcept;
    void SaveQuestRecord() noexcept;
    void SendQuestRecord(Player* apPlayer) noexcept;
    void LoadRewards() noexcept;
    void SaveRewards() noexcept;
    void LoadAccountRewards(Account& aAccount) noexcept;
    void SaveAccountRewards(const Account& acAccount) noexcept;
    void SendMissingRewards(Player* apPlayer) noexcept;
    void SendGifts(Player* apPlayer) noexcept;
    bool FinishGift(Account& aAccount, uint32_t aId) noexcept;
    void LoadMap() noexcept;
    void SaveMap() noexcept;
    void SendMap(Player* apPlayer) noexcept;
    void SendPlayerSpots() noexcept;
    void LogWorldEvent(const Player* apPlayer, const char* acpKind, const GameId& acForm, const std::string& acDetail) noexcept;
    void WriteWorldEvents() noexcept;
    [[nodiscard]] std::string FormText(const GameId& acId) const noexcept;
    void Resync(Player* apPlayer) noexcept;
    void Resume(Player* apPlayer, const std::string& acToken) noexcept;
    [[nodiscard]] std::string IssueResumeToken(const String& acAccountName, const std::string& acKeep) noexcept;

    [[nodiscard]] Player* GetHolder() const noexcept;
    [[nodiscard]] bool HasWorld() const noexcept;
    [[nodiscard]] static std::string AccountKey(const String& acName) noexcept;
    [[nodiscard]] std::filesystem::path PlayersDir() const noexcept;

    World& m_world;

    // Quest progress from every logged-in player, kept with the world (TES3MP's shared journal): replayed to a player
    // once their game has the world, so stages the world save missed still happen there
    struct QuestRecord
    {
        std::string Mod; // plugin file name
        uint32_t BaseId{};
        uint8_t QuestType{};
        bool Running{true};
        Vector<uint16_t> Stages; // in the order reached since the quest last started
    };
    Vector<QuestRecord> m_quests;

    // How far each quest is in every game, reported once it has been quiet there for a while. Whoever is behind gets
    // what's missing: a stage that got lost on the way or between a stop and a start, an objective in the journal.
    struct QuestStates
    {
        std::map<ConnectionId_t, QuestState> States;
        std::map<ConnectionId_t, uint32_t> Sent;
        // Who fills its roles, from the first game to report one. A script that changes it later changes it for everybody.
        std::map<uint16_t, GameId> Roles;
        std::optional<ConnectionId_t> RolesFrom; // who started it
        std::map<ConnectionId_t, uint32_t> RolesSent;
        std::map<ConnectionId_t, uint32_t> JournalSent;
    };
    std::map<std::pair<uint32_t, uint32_t>, QuestStates> m_questStates; // by quest id, until it starts over or stops
    QuestRecord* FindQuestRecord(const GameId& acId, std::string& aModName) noexcept;
    void OnQuestState(const PacketEvent<RequestQuestState>& acMessage) noexcept;
    void ForgetQuestStates(ConnectionId_t aId) noexcept;

    // Every quest reward anyone got (items and gold, spells and powers, shouts), kept in world/rewards.txt. Each account
    // gets the ones it doesn't have when it's in the world, also those earned while it was offline.
    struct RewardRecord
    {
        uint32_t Id{};
        uint8_t Kind{}; // QuestReward::Kind
        std::string QuestMod;
        uint32_t QuestBaseId{};
        uint16_t Stage{}; // a quest item: which of the quest's items (its alias id)
        std::string FormMod;
        uint32_t FormBaseId{};
        int32_t Count{1};
        std::string From;
        std::string QuestName;
        std::chrono::steady_clock::time_point CreatedAt{}; // this run only
    };
    Vector<RewardRecord> m_rewards;
    bool RecordQuestItem(Account& aAccount, RewardRecord& aRecord) noexcept;
    void ForgetQuestItems(const std::string& acMod, uint32_t aBaseId) noexcept;
    uint32_t m_nextRewardId{1};

    // Items from /give on their way: kept until the player's game says it has given them (this run only)
    struct Gift
    {
        uint32_t Id{};
        std::string Owner; // account key
        GameId Form{};
        int32_t Count{1};
        std::string Name;
        uint8_t Kind{};
    };
    Vector<Gift> m_gifts;
    uint32_t m_nextGiftId{};
    bool m_rewardsDirty{false};
    std::chrono::steady_clock::time_point m_rewardsSavedAt{};
    std::optional<std::chrono::steady_clock::time_point> m_rewardSendAt;

    // Every location anyone has on their map, kept in world/map.txt: everybody gets them, fast travel included
    struct MapRecord
    {
        std::string Mod;
        uint32_t BaseId{};
        bool CanTravel{};
        std::string From;
    };
    Vector<MapRecord> m_map;
    bool m_mapDirty{false};
    std::chrono::steady_clock::time_point m_mapSavedAt{};
    std::chrono::steady_clock::time_point m_spotsSentAt{};

    // What changes in the world, by whom, and whether the world holder was close enough for their save to have it. Only
    // written down (world/events-<date>.txt), to work out what the server has to keep by itself.
    std::string m_eventLines;
    std::chrono::steady_clock::time_point m_eventsWrittenAt{};
    std::chrono::steady_clock::time_point m_whereLoggedAt{};

    // A client logs out to load the world (Skyrim Together loads saves offline) and comes back with one of these. It also
    // keeps a player logged in on their own PC: the next start needs no password. By hash, kept in world/logins.txt.
    struct ResumeTicket
    {
        String AccountName;
        std::chrono::system_clock::time_point Expires{};
    };
    void LoadResumeTickets() noexcept;
    void SaveResumeTickets() const noexcept;
    Map<std::string, ResumeTicket> m_resumeTickets;
    bool m_questsDirty{false};
    std::optional<std::chrono::steady_clock::time_point> m_questSaveAt; // world save soon after quest progress
    std::chrono::steady_clock::time_point m_questsSavedAt{};

    Map<ConnectionId_t, Account> m_accounts;
    Map<ConnectionId_t, std::deque<Outgoing>> m_outgoing;
    std::optional<ConnectionId_t> m_holder;
    uint32_t m_failedUploads{}; // in a row, from this holder
    std::optional<Upload> m_upload;
    std::chrono::steady_clock::time_point m_uploadRequestedAt{};
    std::chrono::steady_clock::time_point m_uploadHeardAt{}; // the last time something of it arrived
    std::chrono::steady_clock::time_point m_lastUpload{};
    uint32_t m_nextTransferId{1};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_joinConnection;
    entt::scoped_connection m_leaveConnection;
    entt::scoped_connection m_chunkConnection;
    entt::scoped_connection m_characterConnection;
    entt::scoped_connection m_questConnection;
    entt::scoped_connection m_questStateConnection;
    entt::scoped_connection m_rewardConnection;
    entt::scoped_connection m_mapConnection;
    entt::scoped_connection m_deathConnection;
    entt::scoped_connection m_itemConnection;
    entt::scoped_connection m_lockConnection;
    entt::scoped_connection m_activateConnection;
};
