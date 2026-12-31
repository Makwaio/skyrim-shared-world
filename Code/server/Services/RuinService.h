#pragma once

#include <Events/PacketEvent.h>
#include <Services/Ruin.h>
#include <Structs/GameId.h>

#include <chrono>
#include <map>
#include <set>
#include <string>
#include <vector>

struct World;
struct Player;
struct UpdateEvent;
struct PlayerEnterWorldEvent;
struct PlayerLeaveEvent;
struct RequestRuinHit;

/**
 * @brief Houses and walls that burn, fall and are built again, for everybody the same. Ruin has the rules, this one brings the players, the
 * war and the people of the place into it.
 */
struct RuinService
{
    RuinService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~RuinService() noexcept = default;

    TP_NOCOPYMOVE(RuinService);

    // Something heavy hits there: a ram, a stone. The name of what it hit, null when there's nothing
    const char* HitAt(size_t aPlace, float aX, float aY, float aZ, double aDamage, bool aIsFire, uint8_t aSide = 255) noexcept;
    // A ram rolls there: benches, carts and rocks in its way break
    int Trample(size_t aPlace, float aX, float aY, float aZ, uint8_t aSide = 255) noexcept { return m_ruin.Trample(aPlace, aX, aY, aZ, aSide); }
    [[nodiscard]] std::vector<Ruin::Gap> GapsOf(size_t aPlace) const noexcept { return m_ruin.GapsOf(aPlace); }
    // How many of the doors soldiers come out of there can be used, 0 to 1. 1 where no house is known
    [[nodiscard]] double GetBarracksShare(size_t aPlace) const noexcept;
    [[nodiscard]] const Ruin& Get() const noexcept { return m_ruin; }
    struct Site // where somebody can stand and work now
    {
        size_t Building{}, Hand{};
        Building::Point At;
        uint16_t Turn{}; // degrees
        bool Burns{};
    };
    [[nodiscard]] std::vector<Site> SitesAt(size_t aPlace) const noexcept;
    [[nodiscard]] uint32_t DamageAt(size_t aPlace) const noexcept; // houses and walls that aren't whole

    // Soldiers who storm a place (BattleSmash.inl)
    [[nodiscard]] bool IsSmashable(size_t aBuilding) const noexcept;
    void Smash(size_t aBuilding, double aDamage, uint8_t aSide) noexcept { m_ruin.Hit(aBuilding, aDamage, false, aSide); }
    [[nodiscard]] bool IsSmashing(size_t aPlace) const noexcept; // /ruin smash, for tests
    // A storm nobody sees: aDamage spread over some of its houses and walls
    void Batter(size_t aPlace, double aDamage, uint8_t aSide) noexcept;

    // The server window's /ruin
    void Command(const std::string& acLine) noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    struct Worker // somebody of the place who works at a house where players can see it
    {
        size_t Building{};
        size_t Hand{};
        std::string Name;
        Clock::time_point Next{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnEnter(const PlayerEnterWorldEvent& acEvent) noexcept;
    void OnLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnHit(const PacketEvent<RequestRuinHit>& acMessage) noexcept;

    [[nodiscard]] Ruin::Here LookAt(size_t aPlace) noexcept;
    [[nodiscard]] bool IsAnyoneNear(float aX, float aY, float aReach) const noexcept;
    void WatchOwners() noexcept;
    void ThrowTorches() noexcept;
    void PutToWork() noexcept;
    void Flee() noexcept;
    void DriveOut() noexcept; // whoever lives in a house that is about to come down
    void Pay() noexcept;
    void Tell() noexcept;
    void Load() noexcept;
    void Save() noexcept;
    [[nodiscard]] std::string KeyOf(const GameId& acId) const noexcept;

    World& m_world;
    Ruin m_ruin;
    std::vector<size_t> m_places; // that have buildings
    std::map<size_t, std::vector<size_t>> m_barracks;
    std::map<size_t, uint8_t> m_owners;
    std::map<std::string, Worker> m_workers;
    std::map<std::string, size_t> m_fled; // who got to safety, and from which place
    std::map<std::string, size_t> m_driven; // who got out of their own house, and which
    std::set<size_t> m_smashing;
    std::vector<std::string> m_sendHome; // whoever worked or fled when the server went down
    std::map<uint32_t, bool> m_knows;    // players who have been told everything
    std::map<uint32_t, double> m_spent;  // damage each of them did in the last seconds
    std::map<size_t, std::pair<double, Clock::time_point>> m_rain;
    Clock::time_point m_next{}, m_nextTorch{}, m_nextWork{}, m_nextFlee{}, m_saveAt{Clock::time_point::max()};
    bool m_isLoaded{};
    double m_faster{1.}; // only for tests

    entt::scoped_connection m_updateConnection, m_enterConnection, m_leaveConnection, m_hitConnection;
};
