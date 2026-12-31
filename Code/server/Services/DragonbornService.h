#pragma once

#include <Events/PacketEvent.h>
#include <Events/JailedEvent.h>
#include <Messages/NotifyDragonborn.h>
#include <Messages/NotifyHome.h>
#include <Services/NpcWires.h>

#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct World;
struct UpdateEvent;
struct RequestDeathStateChange;
struct PlayerRespawnRequest;
struct RequestEquipmentChanges;
struct SpellCastRequest;
struct RequestSoul;
struct RequestActionEvents;
struct LockChangeRequest;
struct RequestInventoryChanges;
struct NotifyMapUpdate;
struct Player;

/**
 * @brief The Dragonborn lives in the world by himself. The helper (npcdragonborn.py) knows where he is and what he does,
 * also when nobody is near. This asks it every two seconds, brings him in for whoever comes close, and hands out his letters.
 */
struct DragonbornService
{
    DragonbornService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~DragonbornService() noexcept = default;

    TP_NOCOPYMOVE(DragonbornService);

    // His body in TogetherDragonborn.esp, for services that treat other NPCs differently
    [[nodiscard]] static bool IsHim(const std::string& acPlugin, uint32_t aBaseId) noexcept;
    [[nodiscard]] static bool IsHisDoor(const std::string& acPlugin, uint32_t aBaseId) noexcept; // the one to his library and the lid of his chest, they never stay open

    // What a player types for the others or says with the talk key. He hears it wherever he is. Never commands, those hold passwords
    void Hear(const Player* apPlayer, const std::string& acText) noexcept;

    // Everybody sees on the map where he is
    void MarkOnMap(NotifyMapUpdate& aMap) const noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept;
    void OnRespawn(const PacketEvent<PlayerRespawnRequest>& acMessage) noexcept;
    void OnSpellCast(const PacketEvent<SpellCastRequest>& acMessage) noexcept;
    void OnEquip(const PacketEvent<RequestEquipmentChanges>& acMessage) noexcept;
    void OnSoul(const PacketEvent<RequestSoul>& acMessage) noexcept;
    void Stepped(const Player* apMover, uint32_t aAgainst, const std::string& acTold) noexcept;
    void Drill(const std::string& acWith, uint8_t aLasts, uint8_t aHow) const noexcept;
    void OnActions(const PacketEvent<RequestActionEvents>& acMessage) noexcept;
    void OnItemMoved(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept;

  private:
    struct Place
    {
        GameId World{};
        GameId Cell{};
        glm::vec3 Position{};
    };
    // Shared with the thread that waits for the helper, it may still be there when the server goes
    struct Inbox
    {
        std::mutex Lock;
        std::deque<std::string> Answers;
        bool IsBusy{};
        bool HasFailed{};
    };
    struct Letter
    {
        uint32_t Id{};
        std::string To;
        std::string Title;
        std::string Text;
    };

    // One he wrote himself. It lies on the shelf in his hall, and he gives copies away
    struct Book
    {
        uint32_t Place{};
        std::string Edition; // another one when something in it has changed, the helper's own number
        std::string Title;
        std::string Text;
    };

    void See(const char* acpWhat, const Player* apPlayer, const std::string& acMore) noexcept;
    static void Ask(std::shared_ptr<Inbox> apInbox, uint16_t aPort, std::string aBody) noexcept;
    void Send(uint16_t aPort) noexcept;
    void Read(const std::string& acAnswer) noexcept;
    void Tell() noexcept;
    void SayAloud(const std::string& acKey, const std::string& acWords) const noexcept;
    // Hand in hand: acWho goes along with acWhom. "-" is he, "@name" a player, anybody else goes by their key. Both empty: he lets go
    void HoldHands(const std::string& acWho, const std::string& acWhom) noexcept;
    [[nodiscard]] std::optional<entt::entity> BodyOf(const std::string& acKey) const noexcept;
    std::map<uint32_t, std::string> m_ledOff; // NPCs a guard walks to jail for the helper: server id, key
    void OnJailed(const JailedEvent& acEvent) noexcept;
    void Deliver(const Letter& acLetter) noexcept;
    void SendLetter(const Player* apPlayer, const Letter& acLetter, bool aIsNew) const noexcept;
    void Shelve(const Book& acBook) noexcept;
    void SendBook(const Player* apPlayer, const Book& acBook) const noexcept;
    void Furnish(const std::string& acEdition, const std::string& acShown, const std::string& acHidden) noexcept;
    void HandOver(uint32_t aLetter, const std::string& acTo, uint32_t aPlace) noexcept;
    void HandKey(const std::string& acTo) const noexcept;
    void HandGift(const std::string& acTo, const std::string& acWhat, const std::string& acName, int32_t aCount = 1, uint8_t aKind = 0) const noexcept;
    void HandSpells(const std::string& acFrom, const std::string& acList) const noexcept;
    void OnLock(const PacketEvent<LockChangeRequest>& acMessage) noexcept;
    void LockAgain() noexcept;
    void FillChest() noexcept;
    void TakeBack(uint32_t aServerId, const std::string& acItem, const std::string& acWhom) noexcept;
    // Armor he made, for one of his friends. Nothing happens while no game has them, the helper asks again
    void Arm(const std::string& acWhom, const std::string& acItem) noexcept;
    void Fell(uint32_t aServerId) const noexcept;
    [[nodiscard]] std::string ArmyOf(entt::entity aEntity) const noexcept;
    void LoadLetters() noexcept;
    void SaveLetters() const noexcept;

    [[nodiscard]] std::optional<entt::entity> FindBody() const noexcept;
    [[nodiscard]] std::string TextOf(const GameId& acId) const noexcept;
    [[nodiscard]] GameId IdOf(const std::string& acText) const noexcept;
    [[nodiscard]] std::string WhoIs(entt::entity aEntity) const noexcept;
    void Bless(const std::string& acName, uint8_t aWhat, const GameId& acWeather) const noexcept;
    [[nodiscard]] Player* FindPlayer(const std::string& acName) const noexcept;

    World& m_world;
    std::shared_ptr<Inbox> m_inbox{std::make_shared<Inbox>()};
    bool m_isHandInHand{}; // because the helper said so
    std::chrono::steady_clock::time_point m_next{};

    NotifyDragonborn m_state{}; // the last word of the helper
    Place m_at{};
    std::string m_mode;
    std::string m_with;
    std::string m_meet; // plugin|id of whoever he wants to talk to now
    std::map<ConnectionId_t, uint64_t> m_told; // what each game believes he does, how he looks and what he works at
    std::optional<glm::vec3> m_mark;           // on the map of Skyrim
    std::map<ConnectionId_t, uint8_t> m_natures; // of the players, the bits of NotifyBlessing
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_slain; // by players, server ids: whether somebody takes something from them
    uint32_t m_leaving{};                     // how often in a row the games were told that he's gone from where his body is
    std::string m_killer;
    std::set<std::string> m_dead;   // players who lie dead now
    std::vector<std::string> m_fell; // died since the last question
    std::vector<uint32_t> m_got;    // letters that were handed over
    std::vector<std::pair<std::string, std::string>> m_news; // what he saw and heard since the last question
    size_t m_askedFell{}, m_askedGot{}, m_askedNews{}; // how many of them were in the last question

    std::vector<Letter> m_letters;
    std::map<uint32_t, Book> m_books; // by their place on the shelf, out of the helper: nothing of it is kept here
    std::set<ConnectionId_t> m_hasMail; // who was sent the texts
    void PutDown(const std::string& acEdition, const std::string& acThings) noexcept;
    NotifyHome m_home{};                // what he has made for his house, out of the helper too
    std::string m_homeEdition;          // the helper's own number for it
    void TearWires() noexcept;
    NpcWires m_wires;
    std::string m_thingsEdition;        // and for the things outside
    bool m_hasLetters{};
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_lockAt; // when the door of his library and his chest fall into their lock again

    // Something a player put into his chest (or took out, less than none), until the helper has counted it
    struct Moved
    {
        uint32_t Number{};
        std::string Player;
        std::string Item;
        int32_t Count{};
    };
    std::optional<std::map<std::string, int32_t>> m_chest; // what has to lie in it, as soon as the helper has said it
    std::vector<Moved> m_moved;
    uint32_t m_lastMoved{};
    std::string m_run{std::to_string(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count())}; // the numbers begin again with every start of the server

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_deathConnection;
    entt::scoped_connection m_respawnConnection;
    entt::scoped_connection m_spellConnection;
    entt::scoped_connection m_equipConnection;
    entt::scoped_connection m_soulConnection;
    entt::scoped_connection m_actionConnection;
    std::map<std::string, int> m_swings; // blows begun in the last half minute, by name
    std::chrono::steady_clock::time_point m_nextCount{};
    entt::scoped_connection m_itemConnection;
    entt::scoped_connection m_lockConnection;
    entt::scoped_connection m_jailedConnection;
};