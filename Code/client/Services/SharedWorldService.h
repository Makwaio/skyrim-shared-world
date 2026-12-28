#pragma once
#include <tuple>
#include <Events/EventDispatcher.h>
#include <Games/Events.h>

#include <array>
#include <atomic>
#include <deque>
#include <optional>

#include <Services/SharedCharacter.h>
#include <Messages/RequestQuestRewards.h>

#include <set>

struct World;
struct TransportService;
struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct NotifyAccountStatus;
struct NotifyWorldChunk;
struct NotifyWorldSaveRequest;
struct NotifyCharacterData;
struct NotifyQuestRewards;
struct EquipmentChangeEvent;

/**
 * Shared world, client side: downloads the server's world save and loads it after logging in,
 * and saves and uploads the world when this player holds it and the server asks.
 * The local copies (STR_World, STR_WorldUpload) are throwaway files, replaced every time.
 */
struct SharedWorldService final : BSTEventSink<TESLoadGameEvent>, BSTEventSink<TESContainerChangedEvent>, BSTEventSink<TESQuestStageEvent>
{
    SharedWorldService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~SharedWorldService() noexcept = default;

    TP_NOCOPYMOVE(SharedWorldService);

    [[nodiscard]] bool IsLoggedIn() const noexcept { return m_loggedIn; }
    [[nodiscard]] bool IsWorldHolder() const noexcept { return m_worldHolder; }
    // Online in the server's world, as their own character
    [[nodiscard]] bool IsPlaying() const noexcept { return m_loggedIn && !m_offline && !m_expectingWorldLoad && m_characterState == CharacterState::Ready; }

    // An item from another player isn't something a quest handed out
    void NoteGiven(uint32_t aFormId) noexcept { m_recentlyGiven.emplace_back(aFormId, std::chrono::steady_clock::now()); }

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void TryTicket() noexcept;
    void WarnNotLoggedIn() noexcept;
    void OnConnected(const ConnectedEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnAccountStatus(const NotifyAccountStatus& acMessage) noexcept;
    void OnWorldChunk(const NotifyWorldChunk& acMessage) noexcept;
    void OnWorldSaveRequest(const NotifyWorldSaveRequest& acMessage) noexcept;
    void OnCharacterData(const NotifyCharacterData& acMessage) noexcept;
    void OnQuestRewards(const NotifyQuestRewards& acMessage) noexcept;
    void OnEquipmentChange(const EquipmentChangeEvent& acEvent) noexcept;

    BSTEventResult OnEvent(const TESLoadGameEvent*, const EventDispatcher<TESLoadGameEvent>*) override;
    BSTEventResult OnEvent(const TESContainerChangedEvent*, const EventDispatcher<TESContainerChangedEvent>*) override;
    BSTEventResult OnEvent(const TESQuestStageEvent*, const EventDispatcher<TESQuestStageEvent>*) override;

  private:
    struct Download
    {
        uint32_t TransferId{};
        std::array<Vector<std::string>, 2> Parts;
        std::array<uint32_t, 2> Received{};
        std::array<uint32_t, 2> Expected{};
    };

    struct PendingUpload
    {
        uint32_t TransferId{};
        std::filesystem::file_time_type RequestedAt{};
        std::chrono::steady_clock::time_point Started{};
        uintmax_t LastSize{};
        std::chrono::steady_clock::time_point LastSizeChange{};
        std::chrono::steady_clock::time_point LastTry{};
    };

    struct OutgoingChunk
    {
        uint32_t TransferId{};
        uint8_t Kind{};
        uint32_t Index{};
        uint32_t Count{};
        std::string Data;
    };

    void FinishDownload() noexcept;
    void PollUpload() noexcept;
    static void QueueWorldSave(uint32_t aTransferId, bool aFirstTry) noexcept;
    void QueueUploadFiles() noexcept;
    void TryAutoLogin() noexcept;
    void SendCrashReport() noexcept;
    void SendTroubles() noexcept;
    void UpdateCharacter() noexcept;
    void SendCharacter() noexcept;
    void FinishCharacterApply() noexcept;
    void ResetCharacter() noexcept;
    void SendServerCommand(const char* acpCommand) noexcept;
    void GoOfflineAndLoad() noexcept;
    void CharacterSettled() noexcept;
    void GoBackOnline() noexcept;
    void UpdateRejoin() noexcept;
    void UpdateRewards() noexcept;
    void OnItemGained(uint32_t aItemId, int32_t aCount, std::chrono::steady_clock::time_point aAt) noexcept;
    void FindQuestItems(Vector<QuestReward>& aFound) noexcept;
    void OnQuestStage(uint32_t aQuestId, uint16_t aStage, std::chrono::steady_clock::time_point aAt) noexcept;
    [[nodiscard]] bool WasJustGiven(uint32_t aFormId, std::chrono::steady_clock::time_point aAt) const noexcept;

    // This player's own character: waits for the server's copy, then gets put on the loaded world (or made new)
    enum class CharacterState
    {
        None,
        Apply,  // put the stored character on the world
        Create, // a new account: make a character
        Ready,  // playing as their own character, sent to the server regularly
    };

    World& m_world;
    TransportService& m_transport;

    bool m_loggedIn{false};
    bool m_worldHolder{false};
    bool m_expectingWorldLoad{false};
    bool m_triedAutoConnect{false};
    bool m_triedAutoLogin{false};
    bool m_triedTicket{false};
    bool m_crashReported{false};
    std::optional<std::chrono::steady_clock::time_point> m_warnAt; // connected, but not logged in
    std::optional<Download> m_download;
    std::optional<PendingUpload> m_pendingUpload;
    std::deque<OutgoingChunk> m_outgoing;
    CharacterState m_characterState{CharacterState::None};
    std::string m_characterBlob; // the stored character, and later the last one sent
    Vector<std::string> m_characterParts;
    uint32_t m_characterPartsReceived{};
    int m_characterStep{};
    std::optional<SharedCharacter::Data> m_characterData;
    std::chrono::steady_clock::time_point m_characterNextStep{};
    std::chrono::steady_clock::time_point m_characterLastSent{};
    std::atomic<bool> m_characterChanged{false}; // something went into or out of the bag, or was put on or taken off
    std::chrono::steady_clock::time_point m_characterChangedAt{};
    bool m_characterUnsent{false};
    std::chrono::steady_clock::time_point m_characterQuietUntil{}; // still being put together, don't send it early
    std::chrono::steady_clock::time_point m_raceMenuAskedAt{};
    bool m_raceMenuSeen{false};
    bool m_looksChanged{false};      // the world's character looked different: reload once applied
    bool m_reloadingForLooks{false};
    std::filesystem::file_time_type m_looksSaveRequestedAt{};
    uintmax_t m_looksSaveSize{};
    std::chrono::steady_clock::time_point m_looksSaveSizeChanged{};
    std::chrono::steady_clock::time_point m_looksSaveStarted{};
    uint32_t m_characterSaveId{};

    // Skyrim Together expects saves to be loaded before connecting: after the download the game logs out, loads the
    // world, puts the character on it, and comes back with a one-time code from the server (!resume)
    std::string m_resumeToken;
    bool m_worldFilesReady{false};
    std::chrono::steady_clock::time_point m_worldFilesReadyAt{};
    bool m_offline{false};
    bool m_awaitingResume{false};
    bool m_resumeSent{false};
    std::optional<std::chrono::steady_clock::time_point> m_rejoinAt; // the next try to get back in
    std::chrono::steady_clock::time_point m_rejoinUntil{};

    // Quest rewards: what this game gets from quest progress goes to the server, which gives every account the ones it
    // doesn't have yet (also those earned while it was offline)
    struct RewardCandidate
    {
        uint8_t Kind{};
        uint32_t FormId{};
        int32_t Count{};
        std::chrono::steady_clock::time_point At{};
    };
    struct StageHit
    {
        uint32_t QuestId{};
        uint16_t Stage{};
        std::chrono::steady_clock::time_point At{};
    };
    std::deque<RewardCandidate> m_rewardCandidates;
    std::deque<StageHit> m_recentStages;
    std::deque<std::pair<uint32_t, std::chrono::steady_clock::time_point>> m_recentlyGiven;
    std::optional<Vector<uint32_t>> m_knownSpells;
    std::optional<Vector<uint32_t>> m_knownShouts;
    // Quest items this player holds that the server knows about: quest, alias, form
    std::set<std::tuple<uint32_t, uint32_t, uint32_t>> m_knownQuestItems;
    std::chrono::steady_clock::time_point m_lastSpellPoll{};
    std::chrono::steady_clock::time_point m_lastShoutPoll{};
    std::chrono::steady_clock::time_point m_lastQuestItemPoll{};
    std::deque<QuestReward> m_incomingRewards;
    std::set<uint32_t> m_givenRewardIds; // this session, in case an acknowledgement got lost
    Vector<uint32_t> m_rewardAcks;
    std::string m_rewardsAccount;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_accountConnection;
    entt::scoped_connection m_chunkConnection;
    entt::scoped_connection m_saveRequestConnection;
    entt::scoped_connection m_characterConnection;
    entt::scoped_connection m_rewardsConnection;
    entt::scoped_connection m_equipmentConnection;
};

// Loads the save the desktop icon asks for, once the main menu is there. Every frame, on the main thread.
void UpdateAutoLoad() noexcept;
