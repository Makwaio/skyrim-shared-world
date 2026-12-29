#pragma once

#include <array>

#include "Battle.h"

#include <Structs/BattleRoad.h>
#include <Structs/BattleSide.h>

#include <cstdint>
#include <optional>
#include <random>
#include <utility>
#include <vector>

/**
 * @brief An army on its way along a road, nothing else: no world, no players' games, no clock of its own. Like Battle, it's told
 * once a second who stands where.
 *
 * It walks in groups, one behind the other, whether anybody sees it or not. A group is only a number until its place on the road
 * is loaded in a player's game: then that game gives it bodies, and from there on the group is where they are. When everybody has
 * gone it's a number again and walks on. Whoever is killed on the way is missing at the end of the road.
 *
 * On a road that goes around in a circle they wait: everybody is a group of his own there, comes out of a door when somebody is close to
 * it, and walks around until they leave.
 */
struct March
{
    struct Rules
    {
        uint32_t PerGroup{5};
        double Spacing{170.}; // from one group to the next
        double Pace{110.};    // units a second, where nobody sees them
        uint32_t AtOnce{50};  // with a body, around one player
        uint32_t Movable{118};
        double Pause{1.};      // between two groups that get their bodies
        double Doorstep{3500.}; // so close to the end of the road they're there
        uint32_t Riders{};      // whole groups at the head of the army come on horses
        bool HasMages{};
        float Better{0.5f};    // of them in the better armor of their side
        bool HasCaptains{};    // one for each battalion, and some of the best
        bool HasLord{};        // one, beside the first captain
        std::array<uint8_t, 6> Mix{}; // of shield, sword, greatsword, bow, mage and elite that their leader wants, all 0: as it comes
    };
    struct Body
    {
        uint32_t Id{}, Group{};
        Battle::Spot At;
        bool IsDead{};
        uint32_t OwnerId{};
        uint8_t Kind{}; // BattleSide::Kind
    };
    struct Player : Battle::Player
    {
        uint32_t Others{}; // around them besides the army, dead or alive
    };
    struct View
    {
        std::vector<Player> Players;
        std::vector<Body> Bodies;
    };
    struct Order
    {
        uint32_t PlayerId{}; // whose game brings them in
        uint32_t Group{};
        Battle::Spot At;
        std::vector<uint8_t> Soldiers; // BattleSide::Kind
        bool AreRiding{}; // then it's one order for each of them
    };
    struct Step
    {
        std::vector<Order> Orders;
        std::vector<uint32_t> Gone; // bodies nobody needs any more, they're a number again
    };

    void Start(const BattleRoad& acRoad, const Rules& acRules, uint32_t aSoldiers, double aWay, uint32_t aSeed) noexcept;
    // They wait around such a circle. acDoors are where the next ones come out
    void Gather(const BattleRoad& acRound, const Rules& acRules, std::vector<Battle::Spot> aDoors, uint32_t aSeed) noexcept;
    // So many of them are there now. New ones come out of the doors, and whoever is too many is gone when nobody looks
    void SetWaiting(uint32_t aCount) noexcept;
    // Where the first of them are
    [[nodiscard]] std::optional<Battle::Spot> Head() const noexcept;
    // Everybody walks on along that road from the place closest to where they are
    void Turn(const BattleRoad& acRoad) noexcept;
    // Not more than so many go on
    void Keep(uint32_t aCount) noexcept;
    // Those with a body take that road now, together with an army that has them as a number. When nobody looks they're gone
    void SetOut(const BattleRoad& acRoad) noexcept;
    // Who was killed since somebody asked last
    [[nodiscard]] uint32_t TakeFallen() noexcept { return std::exchange(m_fallen, 0); }
    [[nodiscard]] bool IsRound() const noexcept { return m_pRoad && m_pRoad->GetLap() > 0.; }
    [[nodiscard]] bool AreLeaving() const noexcept { return m_areLeaving; }
    void Stop() noexcept { m_groups.clear(); }
    // They run from now on, so much faster than an army walks
    void Hurry(float aBy) noexcept { m_rules.Pace *= aBy; }
    [[nodiscard]] Step Tick(double aNow, const View& acView) noexcept;
    void OnDeath(uint32_t aId, uint32_t aGroup, uint8_t aKind) noexcept;
    [[nodiscard]] uint32_t CountCaptains() const noexcept;
    // Commanders who were killed since the last time somebody asked
    [[nodiscard]] uint32_t TakeFallenCaptains() noexcept { return std::exchange(m_fallenCaptains, 0u); }
    uint32_t m_fallenCaptains{};
    [[nodiscard]] bool HasLord() const noexcept;
    // One of them, wherever that was
    void LoseCaptain() noexcept;
    void LoseLord() noexcept;
    // They keep under cover: nobody walks on, and whoever has a body is gone as soon as nobody is close
    void Hide(bool aAreHiding) noexcept { m_areHiding = aAreHiding; }
    [[nodiscard]] bool AreHiding() const noexcept { return m_areHiding && !CountBodies(); }
    // One of that group goes somewhere else. Whether there was anybody
    bool Leave(uint32_t aGroup) noexcept;
    // One of those who are only a number, if there's any
    void LoseOne() noexcept;
    // For a small one that lost some where nobody saw it: that many are left in the first group
    void SetAlive(uint32_t aCount) noexcept;

    [[nodiscard]] bool IsOn() const noexcept { return GetAlive() != 0; }
    [[nodiscard]] uint32_t GetAlive() const noexcept;
    [[nodiscard]] uint32_t CountBodies() const noexcept;
    // Those on a horse who are only a number
    [[nodiscard]] uint32_t CountUnseenRiders() const noexcept;
    // How far the first of them are
    [[nodiscard]] double GetWay() const noexcept;
    [[nodiscard]] const BattleRoad& GetRoad() const noexcept { return *m_pRoad; }
    [[nodiscard]] uint32_t GetSeed() const noexcept { return m_seed; }
    [[nodiscard]] bool IsThere() const noexcept { return IsOn() && GetWay() >= m_pRoad->GetLength() - m_rules.Doorstep; }
    // Any of them
    [[nodiscard]] bool IsNear(const Battle::Spot& acAt, float aReach) const noexcept;

    // Nobody is there to see what happens at the city: how it ends, and how both sides stand after a part of it
    struct Outcome
    {
        bool HasFallen{};
        uint32_t AttackersLeft{}, DefendersLeft{};
    };
    [[nodiscard]] static Outcome Decide(uint32_t aAttackers, uint32_t aDefenders, uint32_t aSeed, double aWalls = 3.5) noexcept;

  private:
    struct Group
    {
        double Way{};
        uint32_t Alive{}, Bodies{};
        double Until{};             // a game was asked to bring them in
        double AskFrom{}, AskAt{};  // nobody came: not again before they're that far, or it's that late
        double MovedAt{}, MovedTo{};
        double UnseenAt{};          // when a player's game last had their place, while they have bodies
        double Rests{};             // before they get bodies again
        std::vector<uint32_t> Dead; // ids that were counted
        bool HasCaptain{}, HasLord{};
        std::optional<size_t> Door; // he comes out there next
    };
    struct Seen // how a place is for the players
    {
        float Nearest{};            // to any of them outdoors
        std::vector<const Player*> Hosts; // who has it loaded, at a height where people can walk
        bool IsLoaded{};
    };

    [[nodiscard]] Seen Look(const Battle::Spot& acAt, const View& acView) const noexcept;
    [[nodiscard]] Battle::Spot SpotOf(const Group& acGroup) const noexcept;
    [[nodiscard]] uint8_t KindOf(size_t aGroup, uint32_t aSoldier) const noexcept;
    [[nodiscard]] bool IsRiding(size_t aGroup) const noexcept { return aGroup * m_rules.PerGroup < m_rules.Riders; }
    // In the battalion, without those on horses at the head. The first one is the captain, then the best come. The number of a rider is none
    [[nodiscard]] std::optional<uint32_t> PlaceOf(size_t aGroup, uint32_t aSoldier) const noexcept;
    [[nodiscard]] bool LeadsPlatoon(size_t aGroup) const noexcept;
    // How much of the road a group takes, up to the next one
    [[nodiscard]] double RoomOf(size_t aGroup) const noexcept;
    // What a player has to be away at least for a group to get its bodies
    [[nodiscard]] float OutOfSight(size_t aGroup) const noexcept;
    // The one of them who is closest to a player, how close that is
    [[nodiscard]] float Nearest(size_t aGroup, const View& acView) const noexcept;
    void Count(double aNow, const View& acView) noexcept;
    void Walk(double aNow, double aTime, const View& acView, Step& aStep) noexcept;
    void GiveBodies(double aNow, const View& acView, Step& aStep) noexcept;
    bool MakeRoom(const Player& acPlayer, float aBeyond, double aNow, const View& acView, Step& aStep) noexcept;
    void TakeDoubles(const View& acView, Step& aStep) noexcept;
    void TakeBack(size_t aGroup, double aNow, const View& acView, Step& aStep) noexcept;
    void Wait(double aNow, const View& acView, Step& aStep) noexcept;
    void Leave(double aNow, const View& acView, Step& aStep) noexcept;

    const BattleRoad* m_pRoad{};
    Rules m_rules{};
    std::vector<Group> m_groups; // the first one leads
    double m_last{-1.}, m_next{};
    // Whoever has just come near gets those who wait there at once: until when, and who was near the last time
    double m_rushUntil{-1.};
    std::vector<uint32_t> m_near;
    uint32_t m_seed{};
    bool m_areHiding{}, m_areLeaving{};
    std::vector<Battle::Spot> m_doors;
    uint32_t m_waiting{}, m_fallen{}, m_nextDoor{};
};
