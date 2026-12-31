#pragma once

#include <Events/PacketEvent.h>
#include <Messages/NotifyActorsKilled.h>
#include <Structs/GameId.h>
#include <Structs/Inventory.h>
#include <Structs/ActorValues.h>
#include <Structs/LockData.h>
#include <Structs/WorldMark.h>
#include <Structs/WorldDrop.h>
#include <Structs/AreaChange.h>

#include <map>
#include <optional>
#include <set>

struct World;
struct Player;
struct UpdateEvent;
struct CharacterSpawnedEvent;
struct RequestDeathStateChange;
struct RequestInventorySnapshot;
struct RequestInventoryChanges;
struct RequestTradeItem;
struct ActivateRequest;
struct LockChangeRequest;
struct RequestWorldMarks;
struct RequestWorldDrops;
struct RequestWorldAreas;

/**
 * @brief Shared world: what the server remembers about places, so it doesn't matter whose game an area is loaded in.
 *
 * Who was killed (world/kills.txt) and what is in the chests people opened (world/chests.txt) stay that way for everyone
 * until the game would bring them back: 10 in-game days, 30 indoors, never for those the game never brings back.
 * So do things taken and plants picked, and the doors players unlocked or left open (world/things.txt). What players
 * and dying enemies dropped lies there for everyone, once (world/drops.txt). Loose things that were moved, what scripts
 * made appear or disappear indoors and which locations are cleared: world/areas.txt.
 *
 * It also adds enemies: company for ordinary ones, more of it with more players, and groups roaming the wilds. And it
 * hands items one player gives another over.
 */
struct WorldMemoryService
{
    WorldMemoryService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~WorldMemoryService() noexcept = default;

    TP_NOCOPYMOVE(WorldMemoryService);
    friend struct PrisonService; // it keeps what a prisoner carried, written the same way

    // Someone picked up a thing like this that was lying around, a moment ago
    [[nodiscard]] bool WasJustPickedUp(const GameId& acForm) const noexcept;

    void Revive(const std::string& acLine) noexcept;
    // Alive again since, whatever the world save or another game still says
    bool IsBroughtBack(const GameId& acId) const noexcept;
    // A body the game put there. No game can bring it back, so it isn't to come back here either
    void LiesFromStart(entt::entity aEntity) noexcept;
    // Once more to a game that still has them dead. False when they weren't brought back
    bool TellRevived(Player* apPlayer, entt::entity aEntity) noexcept;
    // The same without a word. Plugin in lower case. False when they weren't dead
    // aIsHere: they stand up where they lie, called by the Dragonborn, instead of waking up at home
    bool BringBack(const std::string& acPlugin, uint32_t aId, bool aIsHere = false) noexcept;
    uint32_t RaiseAll(const std::string& acCity) noexcept;
    [[nodiscard]] bool IsStoryDeath(const std::string& acPlugin, uint32_t aId) const noexcept;
    // Somebody whom no game has loaded loses all they carry of this item (plugin|id). Plugin in lower case. False when there is nothing to take
    bool TakeFromFar(const std::string& acPlugin, uint32_t aId, const std::string& acItem) noexcept;
    // Something somebody dropped is picked up without a player: gone in every game. False when it isn't that, or isn't there any more
    bool TakeDrop(uint32_t aId, const std::string& acItem) noexcept;
    // What somebody left lying in a room of this plugin: the thing and how many, "" when it isn't there any more
    std::string TakeLeft(uint32_t aId, const std::string& acPlugin, int32_t& aCount) noexcept;
    // A loose thing goes back to where it belongs, in every game
    bool PutRight(const std::string& acPlugin, uint32_t aId, const glm::vec3& acPosition, const glm::vec3& acRotation) noexcept;
    // A thing somebody took stands in its place again, in every game
    void PutBack(const std::string& acPlugin, const std::vector<uint32_t>& acIds) noexcept;
    // What players took out of a place of this plugin in the last minutes
    struct Taken
    {
        std::string Player, Plugin;
        uint32_t Id{};
        std::chrono::steady_clock::time_point At{};
    };
    [[nodiscard]] const std::vector<Taken>& GetTaken() const noexcept { return m_taken; }
    std::vector<Taken> m_taken;
    // The same out of a chest, whether a game has it loaded or not. Plugin in lower case
    bool TakeFromChest(const std::string& acPlugin, uint32_t aId, const std::string& acItem) noexcept;
    // Killed by someone who was hired for it, while no player is near. Plugin in lower case, and number. False when it can't be.
    // aIsLair: one of those who live in a lair and have no name, they come back with the rest of the place
    // aIsForQuest: also when a running quest is about them, because it's that quest that is being done
    // aIsVictim: of a battle for their city
    bool KillFar(const std::string& acPlugin, uint32_t aId, bool aIsLair = false, bool aIsForQuest = false, bool aIsVictim = false) noexcept;
    [[nodiscard]] bool IsKilled(const std::string& acPlugin, uint32_t aId) const noexcept;
    [[nodiscard]] bool DiedForStory(const std::string& acPlugin, uint32_t aId) const noexcept; // and doesn't come back
    // Where somebody was when the last player went away, only under the sky: the world as plugin|id. Plugin in lower case
    [[nodiscard]] std::optional<std::pair<std::string, glm::vec3>> WhereLeft(const std::string& acPlugin, uint32_t aId) const noexcept;
    // Somebody carried this body somewhere else, it lies there in every game from now on. Plugin in lower case. acCell and acWorld:
    // plugin|id, indoors only the cell, outdoors only the world. False when there's no such body, or it has to stay where it is
    bool LayBody(const std::string& acPlugin, uint32_t aId, const std::string& acCell, const std::string& acWorld, const glm::vec3& acPosition) noexcept;
    // Somebody stands at a body in town and takes it to where the dead of that town lie. False when it stays
    bool CarryAway(entt::entity aBody, entt::entity aBearer) noexcept;
    // The server window's /lay <id> <plugin> <cell or -> <world or -> <x> <y> <z>
    void Lay(const std::string& acLine) noexcept;
    void Mend(const std::string& acLine) noexcept;

    // Their game has the server's world from here on: what was assigned to them while it loaded gets its due
    void OnPlayerInWorld(Player* apPlayer) noexcept;

    // Chests: a player is first at one again. True when the server knows better what's in it.
    // Meridia's Beacon: every game's own quest puts one in the next big chest it sees, over and over
    bool IsOwnBeacon(const GameId& acItem) const noexcept;
    void DropOwnBeacons(Inventory& aContent) const noexcept;
    // Its time is up. A game that has been there may still have it looted, so the next one fills it again first
    bool NeedsRefill(const Player* apPlayer, const GameId& acId, bool aDone) noexcept;
    bool RecallObject(const Player* apPlayer, const GameId& acId, LockData& aLock, Inventory& aContent) noexcept;
    // Everyone left it, the entity is about to go
    void KeepObject(entt::entity aEntity) noexcept;
    // The same for what's left on a body
    void KeepBody(entt::entity aEntity) noexcept;
    // A game cleared the body away. True when it's gone for everybody
    bool ClearAway(entt::entity aBody) noexcept;
    // Where the last player left an NPC, how hurt, and for random enemies who it was and what it carried
    void KeepNpc(entt::entity aEntity) noexcept;
    // Someone else's game loads it now. True when that game has to make it like the server has it.
    bool RecallNpc(const Player* apPlayer, entt::entity aEntity) noexcept;
    // Somebody who was out on a visit: where they were seen last says nothing about where they are now. Plugin in lower case
    void WentHome(const std::string& acPlugin, uint32_t aId) noexcept;
    // The player this one follows, if they're here
    [[nodiscard]] Player* GetFollowed(const GameId& acId) const noexcept;
    // Everybody who goes along with a player right now: skyrim.esm:01a689, and whom they follow
    [[nodiscard]] std::vector<std::pair<std::string, Player*>> AllFollowed() const noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnCharacterSpawned(const CharacterSpawnedEvent& acEvent) noexcept;
    void OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept;
    void OnSnapshot(const PacketEvent<RequestInventorySnapshot>& acMessage) noexcept;
    void OnItemMoved(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept;
    void OnLockChanged(const PacketEvent<LockChangeRequest>& acMessage) noexcept;
    void OnActivated(const PacketEvent<ActivateRequest>& acMessage) noexcept;
    void OnTradeItem(const PacketEvent<RequestTradeItem>& acMessage) noexcept;
    void OnMarks(const PacketEvent<RequestWorldMarks>& acMessage) noexcept;
    void OnDrops(const PacketEvent<RequestWorldDrops>& acMessage) noexcept;
    void OnAreas(const PacketEvent<RequestWorldAreas>& acMessage) noexcept;

  private:
    using Key = std::pair<std::string, uint32_t>; // plugin in lower case, form id in it

    struct KillRecord
    {
        double Age{};
        bool Interior{};
        bool HasBody{}; // what was on it when the last player left is known
        bool Found{};   // lay there dead from the start, so there's nobody to bring back
        bool Story{};   // died in a quest they were part of, and stay dead
        bool Victim{};  // of a battle for their city, those are back sooner
        Inventory Body{};
        std::string Lines; // as in ObjectRecord
        std::string Cell, World; // where the body lies, plugin and id. Both empty: not known
        glm::vec3 Position{};
        bool Carried{}; // there since somebody brought it there
        bool Buried{};  // and in the ground by now
        double CarriedAt{};
        std::string By; // who did, plugin and id
        bool Beast{};   // no person, those are back sooner
        double Turn{};  // a villager: the in-game day of this world when it's their turn to come back. 0: nobody of a village, or not given yet
        [[nodiscard]] bool HasPlace() const noexcept { return Buried || !Cell.empty() || !World.empty(); }
    };
    [[nodiscard]] bool IsBack(const Key& acKey, const KillRecord& acRecord) const noexcept;
    [[nodiscard]] bool IsGuard(const Key& acKey) const noexcept;
    // Every dead villager without a turn gets one, whoever died first goes first
    void GiveTurns() noexcept;
    [[nodiscard]] bool IsWatched(const KillRecord& acRecord) const noexcept;
    std::set<Key> m_stored; // containers a player has put something in
    struct RollRecord
    {
        double Age{};
        bool Interior{};
        bool Keep{};
        std::string Base; // plugin and id
    };
    struct ObjectRecord
    {
        double Age{};
        bool Interior{};
        LockData Lock{};
        Inventory Content{};
        std::string Lines; // the content as it is in the file, until someone needs it (plugins get their ids as players join)
    };
    struct MarkRecord
    {
        double Age{};
        uint8_t Kind{};
        bool Interior{};
        bool Keep{};
        uint8_t Turns{};
    };
    struct DropRecord
    {
        double Age{};
        WorldDrop Drop{};
        bool Taken{}; // kept for a while, for games that load a world save from before that
        std::string Lines; // as it is in the file, until its plugins are known
    };
    struct AreaRecord
    {
        double Age{};
        AreaChange Change{}; // without its id, that's known once a player with the plugin has been here
        uint64_t By{};       // connection, and when: two games can disagree about where a thing rolled to
        std::chrono::steady_clock::time_point At{};
    };
    struct NpcRecord
    {
        double Age{};
        uint64_t By{}; // connection of the last one to run it: their game still has it like that
        bool Interior{};
        std::string Cell, World, Pick; // plugin and id
        glm::vec3 Position{};
        ActorValues Values{};
        Inventory Content{};
        std::string Lines; // as in ObjectRecord
        [[nodiscard]] bool HasItems() const noexcept { return !Lines.empty() || !Content.Entries.empty(); }
    };
    struct RoamRecord
    {
        uint32_t Period{};
        uint32_t Killed{};
    };

    [[nodiscard]] std::optional<Key> KeyOf(const GameId& acId) const noexcept;
    [[nodiscard]] GameId IdOf(uint32_t aTableId) const noexcept;
    [[nodiscard]] bool IsOver(const Key& acKey, double aAge, bool aInterior, bool aObject) const noexcept;
    [[nodiscard]] bool WasKilled(const GameId& acId, bool& aStrip) noexcept;
    void Remind(Player* apPlayer, entt::entity aEntity) noexcept;
    void TellWhoIsBack() noexcept;
    void ExpireKills() noexcept;
    void KeepPlaces() noexcept;
    void TellWhereTheyLie() noexcept;
    void AddPlace(NotifyActorsKilled::Entry& aEntry, const KillRecord& acRecord) const noexcept;
    void SendPlace(const Key& acKey, const KillRecord& acRecord) noexcept;
    bool CarryAway(const Key& acKey, const glm::vec3& acFrom, const std::string& acBy) noexcept;
    void Bury(const Key& acKey, KillRecord& aRecord) noexcept;
    // Nobody sees it: people carry their neighbours away, and after some days the dead are buried
    void TidyTowns() noexcept;
    [[nodiscard]] bool IsPlayerNear(const glm::vec3& acPosition, float aReach) const noexcept;
    void SendCompany(Player* apPlayer, entt::entity aEntity) noexcept;
    void UpdateRoamers() noexcept;
    void KeepChanged() noexcept;
    [[nodiscard]] uint32_t CountPlayers() const noexcept;
    [[nodiscard]] uint32_t RoamPeriod(uint32_t aSpot) const noexcept;

    [[nodiscard]] std::string WriteItems(const Inventory& acContent) const noexcept;
    [[nodiscard]] Inventory ReadItems(const std::string& acLines, bool aWorn = false) const noexcept;
    void Load() noexcept;
    void SaveKills() noexcept;
    void SaveNpcs() noexcept;
    void SaveObjects() noexcept;
    void SaveMarks() noexcept;
    [[nodiscard]] std::string FormText(const GameId& acId) const noexcept;
    [[nodiscard]] GameId FormFromText(const std::string& acText) const noexcept;
    [[nodiscard]] bool Resolve(DropRecord& aRecord) const noexcept;
    void SaveDrops() noexcept;
    void SendDrops(const Vector<WorldDrop>& acDrops, const Player* apOnly, const Player* apExcept) const noexcept;
    void ExpireMarks() noexcept;
    void ExpireAreas() noexcept;
    void SaveAreas() noexcept;
    void SendAreas(const Vector<AreaChange>& acChanges, const Player* apOnly, const Player* apExcept) const noexcept;
    void SendMarks(const Vector<WorldMark>& acMarks, const Player* apOnly, const Player* apExcept) const noexcept;

    World& m_world;

    // In-game days this world has been played on the server. The calendar itself can jump: it goes to the furthest date
    // any player joins with.
    double m_age{};
    double m_ageSaved{};
    float m_lastDay{-1.f};

    std::map<Key, KillRecord> m_kills;
    std::map<Key, NpcRecord> m_npcs;
    std::map<Key, std::pair<std::chrono::steady_clock::time_point, ConnectionId_t>> m_lastRecall; // when, and in whose game
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_recalled; // server ids: their owner is still busy making them like the record
    std::map<uint32_t, std::map<std::pair<uint32_t, uint32_t>, int32_t>> m_firstItems; // server id: what someone carried when a game brought them
    std::chrono::steady_clock::time_point m_npcsSavedAt{};
    bool m_npcsDirty{false};
    std::map<Key, ObjectRecord> m_objects;
    std::map<Key, MarkRecord> m_marks;
    struct ScriptRecord
    {
        double Age{};
        bool Interior{};
        bool Keep{};
        std::string State;
        float Count{};
    };
    std::map<Key, ScriptRecord> m_scripts; // traps that went off, coffins that are open
    std::map<Key, float> m_values; // global variables that changed: the same for everybody
    std::map<Key, RollRecord> m_rolls; // loose things the game picks from a list: the first one to see it decides
    std::set<uint32_t> m_changedBodies; // server ids
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_reminded; // bodies still to be made like the record
    void CheckFollowers() noexcept;
    std::chrono::steady_clock::time_point m_followersCheckedAt{};
    std::map<Key, uint64_t> m_hired; // followers, and the connection of the player they follow
    std::set<uint32_t> m_changedObjects; // server ids
    std::map<uint32_t, DropRecord> m_drops;
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_justTaken; // so two players reaching for it at once don't both get it
    std::map<std::pair<Key, AreaChange::SlotType>, AreaRecord> m_areas;
    bool m_areasDirty{false};
    bool m_dropsDirty{false};
    bool m_killsDirty{false};
    bool m_objectsDirty{false};
    bool m_marksDirty{false};

    std::map<std::tuple<uint8_t, int32_t, int32_t>, Vector<uint32_t>> m_spotsByCell; // world, cell
    std::chrono::steady_clock::time_point m_tidyAt{};
    std::set<uint32_t> m_diedHere; // server ids of those who fell while the server is up: their bodies still roll and slide
    std::map<uint32_t, std::set<Key>> m_toldPlace; // By player: which carried bodies close to them their game knows about
    std::map<uint32_t, std::set<Key>> m_toldBack; // By player: whom of the revived their game knows about
    std::set<Key> m_revived; // brought back with /revive: a world save from before still has them dead
    std::set<Key> m_here;    // of those, whoever the Dragonborn called: they stand up where they lie. Forgotten when the server ends, then they wake up at home
    std::map<uint32_t, RoamRecord> m_roamers;
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_roamSentAt; // connection
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_roamersAsked;

    std::chrono::steady_clock::time_point m_roamAt{};
    std::chrono::steady_clock::time_point m_keepAt{};
    std::chrono::steady_clock::time_point m_expireAt{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_spawnConnection;
    entt::scoped_connection m_deathConnection;
    entt::scoped_connection m_itemConnection;
    entt::scoped_connection m_snapshotConnection;
    entt::scoped_connection m_lockConnection;
    entt::scoped_connection m_activateConnection;
    entt::scoped_connection m_tradeConnection;
    entt::scoped_connection m_marksConnection;
    entt::scoped_connection m_dropsConnection;
    entt::scoped_connection m_areasConnection;
};
