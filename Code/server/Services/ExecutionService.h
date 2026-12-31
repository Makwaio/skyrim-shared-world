#pragma once

#include <Events/PacketEvent.h>
#include <Messages/NotifyExecution.h>
#include <Structs/ExecutionGround.h>
#include <Structs/GameId.h>

#include <chrono>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

struct World;
struct Player;
struct UpdateEvent;
struct RequestExecution;
struct BondEndedEvent;

/**
 * @brief Heads fall on the block of a city, and people come to watch.
 *
 * Whoever commands for a side says which of its captives die, in which city and when. It's announced, the captives come out and
 * stand in a line, one after the other is told what for, goes to the block and loses their head. Until the axe falls anybody
 * can be spared by whoever commands there; people who are close to them beg, protest or step in the way, and whoever attacks
 * the one with the axe holds it up. A player can also bring whoever they lead on a rope and do it themselves.
 *
 * The server says who stands where and how far it is, every game plays the same scene (the one Skyrim begins with) and the game
 * that has somebody walks them there. Never children, and nobody a quest needs.
 */
struct ExecutionService
{
    static constexpr uint8_t kAnySide = 0xFF;

    ExecutionService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~ExecutionService() noexcept = default;

    TP_NOCOPYMOVE(ExecutionService);

    // ---- For the War Table and the leaders. So many captives aSide holds in aCity, soldiers of aOf (or kAnySide), the next time
    // it's aHour o'clock there; below 0: as soon as people had time to come. aBy: the player's account, empty for a leader.
    // Null when it's set, or else what's in the way
    const char* Plan(uint8_t aSide, size_t aCity, uint8_t aOf, uint32_t aCount, int aHour, const std::string& acBy) noexcept;
    // One of them by their number, or everybody of one execution by its number. False: they aren't aSide's, or it's too late
    bool Spare(uint32_t aId, uint8_t aSide, const std::string& acBy) noexcept;
    struct Listed
    {
        uint32_t Id{};    // of the execution
        uint8_t Side{};   // who holds them
        size_t City{};
        uint8_t Of{};     // whose they are, kAnySide: of different ones
        uint32_t Count{}; // who are still to die
        int Hour{};       // of the clock, when it begins
        uint32_t Left{};  // seconds until then
        uint32_t Crowd{}; // people who watch
        uint8_t Is{};     // 0 it's set, 1 they're being brought, 2 it's going on
        struct One
        {
            uint32_t Id{};
            uint8_t Of{};
            std::string Why;
        };
        std::vector<One> Who;
    };
    [[nodiscard]] std::vector<Listed> List() const noexcept;

    // ---- For the helper of the talking NPCs
    using Facts = std::multimap<std::string, std::string>;
    void Report(Facts& aFacts) noexcept;
    bool Hear(const std::vector<std::string>& acLine) noexcept; // "pardon", "stirs"

    // Those who are led by a player go to the block now. aBy null: a guard has the axe. Null when it begins, or else what's in the way
    const char* Order(const std::vector<entt::entity>& acWho, entt::entity aBy, size_t aCity) noexcept;
    void CallOff(size_t aCity, const char* acpWhy) noexcept;
    // On the block, in the line, or with the axe
    [[nodiscard]] bool IsPartOfOne(entt::entity aWho) const noexcept;
    // The server window's /execution
    void Command(const std::string& acLine) noexcept;

  private:
    using Clock = std::chrono::steady_clock;
    using Phase = NotifyExecution::Phase;

    struct One // of those who are to die
    {
        uint32_t Id{};
        std::string Key; // as a captive of the war, empty for anybody else
        entt::entity Who{entt::null};
        uint8_t Side{kAnySide};
        uint8_t Crime{};
        bool IsFree{}, IsDead{}, IsLent{}, IsTied{};
    };
    struct Set // for later
    {
        uint32_t Id{};
        uint8_t Side{}, Of{};
        size_t City{};
        double At{}; // days of the world
        int Hour{};
        std::string By;
        std::vector<One> Who;
        uint8_t Told{};
    };
    struct Stir
    {
        entt::entity Who{entt::null};
        uint8_t Does{};
        Clock::time_point Since{}, NextWord{};
    };
    struct Show
    {
        uint32_t Id{};
        size_t City{};
        uint8_t Side{kAnySide}; // whose captives they are
        std::string By;         // who may spare them, besides whoever commands for that side
        Phase Is{NotifyExecution::kGather};
        Clock::time_point Began{}, Since{}, Starts{}, NextGuests{}, NextShout{}, HeldUntil{};
        std::vector<One> Line;
        size_t Now{}; // of the line
        uint8_t Said{}, Fights{}, Done{};
        uint8_t Comrades{};             // times they were sent for
        bool HasStirred{};              // somebody did, or the dice said nobody does
        Clock::time_point RescueAt{};   // when comrades of theirs come running, or never
        entt::entity Headsman{entt::null}, Warden{entt::null};
        bool IsByPlayer{}, IsCalledOff{};
        std::vector<entt::entity> Guests; // one for each place, or null
        std::vector<Stir> Stirs;
        std::set<entt::entity> NotThem;

        [[nodiscard]] One* Next() noexcept { return Now < Line.size() ? &Line[Now] : nullptr; }
        [[nodiscard]] const One* Next() const noexcept { return Now < Line.size() ? &Line[Now] : nullptr; }
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnRequest(const PacketEvent<RequestExecution>& acMessage) noexcept;
    void OnBondEnded(const BondEndedEvent& acEvent) noexcept;

    void Step(Show& aShow, Clock::time_point aNow) noexcept;
    void Gather(Show& aShow, Clock::time_point aNow) noexcept;
    void ReadOut(Show& aShow, Clock::time_point aNow) noexcept;
    void Go(Show& aShow, Phase aPhase, Clock::time_point aNow) noexcept;
    void GoOn(Show& aShow, Clock::time_point aNow) noexcept; // the next one, or home
    void Blow(Show& aShow) noexcept;
    void Bring(Show& aShow) noexcept; // those who have no body yet, or whose hands are free
    void Invite(Show& aShow) noexcept;
    void Shout(Show& aShow, Clock::time_point aNow) noexcept;
    void AddStir(Show& aShow, entt::entity aWho, uint8_t aHow) noexcept;
    void WhoKnowsThem(Show& aShow) noexcept;                       // one of the people, when the helper has nobody
    void Rescue(Show& aShow, Clock::time_point aNow) noexcept;     // soldiers of their side, with drawn swords
    void SendComradesHome() noexcept;
    void Free(Show& aShow, One& aOne, const char* acpWhy) noexcept;
    const char* Begin(Show aShow) noexcept;
    void WatchPlans() noexcept;
    void LookAround(Clock::time_point aNow) noexcept; // whether somebody is led to a block, and whether a city wants to see blood
    void Tell() noexcept;
    void Say(Player& aPlayer, const std::string& acText) const noexcept;
    void SayAll(const std::string& acText) const noexcept;
    void Speak(entt::entity aWho, const std::string& acText) const noexcept; // so that everybody around reads it
    [[nodiscard]] std::string WhyOf(const One& acOne, uint8_t aSide, size_t aCity) const noexcept;
    [[nodiscard]] double Days() const noexcept;
    [[nodiscard]] double Left(const Set& acSet) const noexcept; // seconds

    [[nodiscard]] bool MaySpare(const Show& acShow, const std::string& acAccount) const noexcept;
    [[nodiscard]] entt::entity FindGuard(const Show& acShow, bool aIsWarden) const noexcept;
    [[nodiscard]] std::vector<entt::entity> LedBy(entt::entity aPlayer, size_t aCity) const noexcept;
    [[nodiscard]] bool IsAlive(entt::entity aWho) const noexcept;
    [[nodiscard]] bool IsSeen(size_t aCity) const noexcept; // a player is close enough
    // From the block, only outside
    [[nodiscard]] float AwayFrom(entt::entity aWho, size_t aCity) const noexcept;
    [[nodiscard]] float AwayFrom(entt::entity aWho, const ExecutionGround::Place& acPlace) const noexcept;
    [[nodiscard]] GameId IdOf(uint32_t aId) const noexcept; // of Skyrim.esm

    World& m_world;
    std::vector<Show> m_shows;
    std::vector<Set> m_sets;
    uint32_t m_lastId{};
    uint16_t m_blocks{};
    std::map<uint32_t, Clock::time_point> m_comrades; // who came to a rescue that is over, and since when
    bool m_isChanged{};
    std::map<size_t, Clock::time_point> m_next; // when a city does one of its own accord again
    std::map<uint32_t, std::pair<Clock::time_point, bool>> m_answers; // to the helper's numbered lines
    std::mt19937 m_random{std::random_device{}()};
    Clock::time_point m_nextStep{}, m_nextLook{}, m_nextTell{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_bondConnection;
};
