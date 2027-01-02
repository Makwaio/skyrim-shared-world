#pragma once

#include <Events/PacketEvent.h>
#include <Services/NpcJourney.h>

#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

struct World;
struct UpdateEvent;
struct RequestNpcTalk;
struct RequestVoice;
struct RequestJoint;
struct RequestDeathStateChange;
struct Player;

/**
 * @brief Players talk to NPCs in their own words. A helper program on this PC (npchelper.py) thinks of the answers and
 * keeps what every NPC remembers in world/npcs, the server decides who hears them.
 */
struct NpcTalkService
{
    NpcTalkService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~NpcTalkService() noexcept = default;

    TP_NOCOPYMOVE(NpcTalkService);

    // Where the helper listens, 0 when NPCs do not talk
    [[nodiscard]] static uint16_t HelperPort() noexcept;
    // Somebody moves away for good (they walk off and are gone for everyone), or comes back to where they lived.
    // Survives a restart, and saying the same thing again changes nothing.
    void Settle(const std::string& acKey, const std::string& acName, bool aIsAway) noexcept;
    // Somebody is at another one's house: away from home, and seen there. Cell or world as plugin|id, both empty while nobody can see
    // them. Again and again with another spot, they walk there. False when they can't go: a player's quest needs them, or they follow one
    bool Visit(const std::string& acKey, const std::string& acName, const std::string& acCell, const std::string& acWorld, const glm::vec3& acPosition, float aTurn, bool aIsHeld = false) noexcept; // a captive: a quest doesn't keep them, and nobody else moves them
    void EndVisit(const std::string& acKey, bool aIsStaying = false, bool aIsFreed = false) noexcept; // or they go on from where they are, with a player
    [[nodiscard]] static bool CanVisit() noexcept;
    // "play" and a movement, or "quiet": they stop in the middle of a sentence. aTo: whom they turn to
    void Gesture(entt::entity aNpc, const std::string& acAction, uint32_t aTo) noexcept;

  protected:
    void OnTalk(const PacketEvent<RequestNpcTalk>& acMessage) noexcept;
    void OnVoice(const PacketEvent<RequestVoice>& acMessage) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnJoint(const PacketEvent<RequestJoint>& acMessage) noexcept;
    void OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept;

  private:
    struct Talk
    {
        uint32_t ServerId{};
        ConnectionId_t Player{};
        String Name;
        std::string Key; // plugin and number
        bool IsChild{};
        bool IsGuard{};
        bool IsEvent{};
        bool IsFirst{};
        uint32_t OtherId{}; // two NPCs talking to each other
        bool IsAttacking{}; // the player who talks to them
        uint32_t Round{};   // of m_rounds, when it was asked
        bool IsNote{};      // only for their memory: nobody waits for an answer, and none is heard
    };
    struct Heard
    {
        Talk From;
        std::string Text;
        bool IsEnd{};
        bool HasFailed{};
    };
    struct Spoken
    {
        ConnectionId_t Player{};
        uint32_t Id{};
        std::string Text;
        bool HasFailed{};
    };
    // Shared with the threads that wait for the helper, they may still be there when the server goes
    struct Inbox
    {
        std::mutex Lock;
        std::deque<Heard> Lines;
        std::deque<Spoken> Texts;
    };
    // Speech that is still coming in
    struct Voice
    {
        uint32_t Id{};
        uint32_t Next{};
        std::vector<int16_t> Samples; // everything so far
        std::string Names;
        bool IsBusy{}; // being written out
    };

    static void Ask(std::shared_ptr<Inbox> apInbox, Talk aTalk, uint16_t aPort, std::string aBody) noexcept;

    static void Hear(std::shared_ptr<Inbox> apInbox, Spoken aSpoken, uint16_t aPort, std::vector<int16_t> aSamples, std::string aQuery) noexcept;

    [[nodiscard]] std::string StandingWith(entt::entity aNpc, const Player* apSpeaker) const noexcept;

    // "name:near|name:far" for a guard who hears about a crime, and for plans
    [[nodiscard]] std::string OtherPlayers(entt::entity aNpc, const Player* apSpeaker) const noexcept;

    // Long ways somebody sent one of them on: they go on while no game has them (NpcJourney.h)
    struct LongWay
    {
        NpcJourney Journey;
        GameId FormId{}, World{};
    };
    // Every order that goes out for one of them: a long way starts with it, and any other one that moves them ends it
    void NoteJourney(entt::entity aNpc, const std::string& acAction) noexcept;
    void UpdateJourneys() noexcept;
    std::map<uint64_t, LongWay> m_journeys; // by form
    std::chrono::steady_clock::time_point m_journeysAt{};

    World& m_world;
    std::shared_ptr<Inbox> m_inbox{std::make_shared<Inbox>()};
    std::map<ConnectionId_t, uint32_t> m_waiting; // questions of each player without an answer yet
    std::map<uint32_t, std::string> m_there; // by server id: what this one saw and heard, for the next talk
    std::map<uint32_t, uint32_t> m_rounds; // how often a fight broke off what an NPC was saying: answers from before aren't heard any more
    [[nodiscard]] uint32_t RoundOf(uint32_t aServerId) const noexcept;
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_foughtAt;
    std::map<uint32_t, std::string> m_answers;    // what each NPC said so far, for the chat

    std::map<ConnectionId_t, Voice> m_voices;

    // Someone who is out for a player. Kept in npcs/away.txt, the world that is saved meanwhile has them hidden.
    struct Trip
    {
        std::string Key;
        std::string Name;
        std::string Player;
        float Back{};         // day of the calendar, below 0: gone for good
        float Repeat{};       // seconds with players in the world that everyone still hears they're back
        bool IsBack{};
        bool HasTold{};
        std::chrono::steady_clock::time_point Leaves{};
        bool IsVisit{};
        bool IsHeld{};           // a captive, not saved: the war says so again after a start
        bool HasMoved{};         // since the players were told
        std::string Cell, World; // where they can be seen
        glm::vec3 Position{};
        float Turn{};
    };
    void Leave(const Talk& acTalk, uint32_t aHours) noexcept;
    void UpdateTrips() noexcept;
    void LoadTrips() noexcept;
    void SaveTrips() const noexcept;
    [[nodiscard]] bool AddTo(struct NotifyNpcsAway& aMessage, const Trip& acTrip) const noexcept;

    std::vector<Trip> m_trips;
    std::set<ConnectionId_t> m_knowTrips; // players who have been told
    std::chrono::steady_clock::time_point m_nextTrips{};
    bool m_hasTrips{}; // read from the disk
    uint32_t m_parts{};
    uint32_t m_moreParts{};
    uint32_t m_talkDistance{};

    // NPCs talking to each other: one sentence after the other, at the same moment for everyone
    struct Chat
    {
        std::deque<std::string> Lines;
        std::chrono::steady_clock::time_point Next{};
        std::chrono::milliseconds Lasts{}; // the voice that was sent for the coming sentence
        uint32_t OtherId{};
        uint32_t PlayerServerId{}; // who heard it
        bool IsOther{}; // who has the word
        bool HasEnded{}; // nothing more is coming
    };
    void UpdateChats() noexcept;
    [[nodiscard]] bool IsAlive(uint32_t aServerId) const noexcept;
    void SendVoice(uint32_t aServerId, const std::string& acData) const noexcept;

    std::map<uint32_t, Chat> m_chats; // by the one who starts

    // What they do when the player they talked with walks off
    struct Bye
    {
        ConnectionId_t Player{};
        std::string What;
        std::chrono::steady_clock::time_point Since{};
        bool WasClose{};
    };
    void UpdateIrons() noexcept;
    std::map<uint32_t, std::pair<ConnectionId_t, std::chrono::steady_clock::time_point>> m_irons; // IsAskedAgain and nothing said: guards, whom they arrest, since when
    std::chrono::steady_clock::time_point m_nextIrons{};
    // Hands bound by a patrol for a weapon that was out. In the end the officer lets them go or takes them along, and whatever happens they are free after a while
    struct Steel
    {
        ConnectionId_t Player{};
        std::chrono::steady_clock::time_point Since{};
        uint8_t Side{};
        bool IsBound{};
    };
    std::map<uint32_t, Steel> m_steel; // by whoever speaks with them
    void UpdateSteel() noexcept;
    void EndSteel(uint32_t aGuard, bool aIsJail) noexcept;
    void UpdateByes() noexcept;
    std::map<uint32_t, Bye> m_byes;
    std::chrono::steady_clock::time_point m_nextByes{};
    std::chrono::steady_clock::time_point m_nextDaily{}, m_nextChat{};
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_startedAt; // who spoke to a player first, and when

    std::map<ConnectionId_t, std::chrono::steady_clock::time_point> m_nextJoint, m_nextWatch, m_nextOdd;

    // People who died, by whom, and those who will because someone paid for it
    struct Strike
    {
        std::string Target; // plugin:number
        std::string Killer;
        float Due{}; // day of the calendar
    };
    [[nodiscard]] std::string PersonOf(entt::entity aEntity) const noexcept;
    [[nodiscard]] std::string SeenOf(uint32_t aId) const noexcept;
    void AddDeath(const std::string& acPerson, const std::string& acKind, const std::string& acKiller, entt::entity aBody = entt::null, entt::entity aKiller = entt::null) noexcept;
    // npcs/seen.txt: the same, with where it was and everybody who was close enough to see it
    void AddSeen(const std::string& acPerson, const std::string& acKind, const std::string& acKiller, entt::entity aBody, entt::entity aKiller) const noexcept;
    // npcs/chests.txt: what a player took out of a chest or put into it (less than none: taken), and who could see it
    struct Rummage
    {
        std::string Player;
        std::map<std::string, int32_t> Things;
        std::set<std::string> Seen;
        std::chrono::steady_clock::time_point Last{};
    };
    void OnChest(const PacketEvent<struct RequestInventoryChanges>& acMessage) noexcept;
    void OnActions(const PacketEvent<struct RequestActionEvents>& acMessage) noexcept;
    void UpdateRummages() noexcept;
    std::map<std::pair<std::string, ConnectionId_t>, Rummage> m_rummages;
    std::set<uint32_t> m_sneaking; // players' characters
    void LoadStrikes() noexcept;
    void SaveStrikes() const noexcept;
    void UpdateStrikes() noexcept;
    std::vector<Strike> m_strikes;
    std::map<std::string, float> m_deaths;
    bool m_hasStrikes{}, m_hasDeaths{};
    std::chrono::steady_clock::time_point m_nextStrikes{};

    entt::scoped_connection m_chestConnection;
    entt::scoped_connection m_actionConnection;
    entt::scoped_connection m_deathConnection;
    entt::scoped_connection m_talkConnection;
    entt::scoped_connection m_jointConnection;
    entt::scoped_connection m_voiceConnection;
    entt::scoped_connection m_updateConnection;
};
