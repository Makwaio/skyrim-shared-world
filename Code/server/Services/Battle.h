#pragma once

#include <Structs/BattleGround.h>

#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

/**
 * @brief The rules of one battle for a city, nothing else: no world, no players' games, no clock of its own.
 *
 * It's told once a second who stands where, and says whom to bring in and where. There are never more fighters than the games
 * can move, nor than they can show smoothly; as they fall others take their place until everybody has fought. BattleService
 * does the rest.
 */
struct Battle
{
    enum class State : uint8_t
    {
        kIdle,
        kCalled, // they're on their way, people start to run
        kFight,
        kWon,
        kLost,
        kLeft, // no player was there any more
    };
    enum class Side : uint8_t
    {
        kAttacker,
        kDefender,
    };
    enum class Kind : uint8_t // of fighter
    {
        kSword,
        kArcher,
        kMage,
        kCaptain,
    };
    enum class Fate : uint8_t // of those who live there
    {
        kHome,
        kRunning,
        kSaved,
        kDead,
        kAway, // not part of it: dead before, or out with a player
    };

    struct Rules
    {
        uint32_t Attackers{250}, AttackersAtOnce{100};
        uint32_t Defenders{30}, DefendersAtOnce{16};
        uint32_t PerGroup{5};
        double Pause{1.};    // between two groups: 25 every 5 seconds
        uint32_t Movable{118}; // the game leaves everybody after the 128th standing in the air
        double Call{30.};      // seconds until the first ones come
        double Patience{180.}; // for players to come back
        double Travel{1500.};  // for them to get to the city they attack
        double Longest{3600.};
        bool AreWeAttacking{}; // the players are with the attackers, and nobody hunts the people
        bool IsFromAllAround{}; // the attackers. Otherwise they all come from one side
        uint32_t SmallGroups{}; // this many come in groups of three, they need more room
        uint32_t Storm{8};      // attackers it takes to hold the top of the city
        double Hold{120.};      // and for how long, until it's theirs
        [[nodiscard]] Side GetEnemy() const noexcept { return AreWeAttacking ? Side::kDefender : Side::kAttacker; }
    };

    struct Spot
    {
        float X{}, Y{}, Z{};
    };
    struct Player
    {
        uint32_t Id{};
        Spot At;
        bool IsOutdoors{};
        bool IsInCity{}; // in the city's own world, while it's closed
    };
    struct Fighter
    {
        uint32_t Id{};
        Side Which{};
        Spot At;
        bool IsDead{};
        uint32_t OwnerId{};
    };
    struct Dweller // as many as the ground has, in the same order
    {
        bool IsHere{}; // somebody's game has them
        bool IsDead{};
        bool IsOutdoors{};
        bool IsInside{}; // where people are safe
        Spot At;
    };
    struct View
    {
        std::vector<Player> Players;
        std::vector<Fighter> Fighters;
        std::vector<Dweller> People;
        uint32_t Others{}; // alive around the city, besides these
        bool IsCityOpen{};
    };

    struct Order
    {
        uint32_t PlayerId{}; // whose game brings them in
        Side Which{};
        Spot At;
        bool IsInCity{};                   // in the city's own world
        std::vector<Kind> Fighters;
    };

    void Start(const BattleGround& acGround, const Rules& acRules, uint32_t aSeed, double aNow, const View& acView) noexcept;
    [[nodiscard]] std::vector<Order> Tick(double aNow, const View& acView) noexcept;
    void Stop() noexcept { m_state = State::kIdle; }

    [[nodiscard]] State GetState() const noexcept { return m_state; }
    [[nodiscard]] bool IsOn() const noexcept { return m_state == State::kCalled || m_state == State::kFight; }
    [[nodiscard]] bool IsOver() const noexcept { return m_state >= State::kWon; }
    [[nodiscard]] const BattleGround* GetGround() const noexcept { return m_pGround; }
    [[nodiscard]] const Rules& GetRules() const noexcept { return m_rules; }
    [[nodiscard]] double GetSince() const noexcept { return m_since; }
    // Neither dead nor on their feet: they're still to come
    [[nodiscard]] uint32_t GetWaiting(Side aSide) const noexcept;
    // What a player's game manages, in frames per second. The slowest one decides how many fight at the same time
    void OnFrames(uint32_t aPlayerId, uint32_t aFrames, double aNow) noexcept;
    [[nodiscard]] float GetShare() const noexcept { return m_share; }
    // How far the attackers are with taking the city, 1 is all of it
    [[nodiscard]] double GetHold() const noexcept { return m_hold; }
    [[nodiscard]] const Spot& GetFrom() const noexcept { return m_from; }
    // No battle, but somebody holds the city: the next ones to stand guard. Not on the same Battle that is fought
    [[nodiscard]] std::optional<Order> Garrison(const BattleGround& acGround, uint32_t aMost, double aNow, const View& acView) noexcept;
    // To be killed
    [[nodiscard]] uint32_t GetLeft(Side aSide) const noexcept;
    [[nodiscard]] uint32_t GetStanding(Side aSide) const noexcept { return m_sides[static_cast<size_t>(aSide)].Standing; }
    [[nodiscard]] const std::vector<Fate>& GetPeople() const noexcept { return m_fates; }
    [[nodiscard]] uint32_t Count(Fate aFate) const noexcept;

    // A body the game removed was seen dead before, or it counts as not killed and somebody else comes
    void OnDeath(uint32_t aFighterId, Side aSide) noexcept;
    [[nodiscard]] static bool IsNear(const BattleGround& acGround, const Spot& acAt) noexcept;

  private:
    struct Coming
    {
        double Until{};
        uint32_t Count{};
    };
    struct Army
    {
        uint32_t Total{}, Killed{}, Standing{}, Ordered{};
        std::vector<Coming> Waiting; // brought in by a game that hasn't said so yet
        std::vector<uint32_t> Dead;  // ids that were counted
        double Next{};
        std::vector<std::pair<float, float>> Used; // where the last ones came from
        bool IsFull{};                             // more would come if there was room
    };
    struct Frames
    {
        uint32_t Best{}, Last{};
        double At{};
    };

    void Enter(State aState, double aNow) noexcept;
    void WatchPeople(double aNow, const View& acView) noexcept;
    void CountFighters(double aNow, const View& acView) noexcept;
    void ChooseSide() noexcept;
    void FitToFrames(double aNow) noexcept;
    void WatchTop(double aNow, const View& acView) noexcept;
    [[nodiscard]] uint32_t Shared(uint32_t aMost) const noexcept;
    std::optional<Order> Reinforce(Side aSide, double aNow, const View& acView) noexcept;
    [[nodiscard]] std::optional<Order> FindPlace(Side aSide, const View& acView) noexcept;
    [[nodiscard]] Kind PickKind(Side aSide, uint32_t aNumber) noexcept;

    State m_state{State::kIdle};
    const BattleGround* m_pGround{};
    Rules m_rules{};
    double m_since{};
    double m_lastPlayer{}, m_lastDeath{};
    uint32_t m_deaths{}; // of enemies, when it was looked last
    bool m_isAwaited{};  // nobody got to the city yet
    std::map<uint32_t, Frames> m_frames; // by player
    float m_share{1.f};                  // of what may fight at once
    double m_nextFit{};
    double m_hold{}, m_watched{};
    Spot m_from; // the side the attackers come from
    Army m_sides[2];
    std::vector<Fate> m_fates;
    std::vector<double> m_leaves; // when they run out of their house
    std::mt19937 m_random;
};
