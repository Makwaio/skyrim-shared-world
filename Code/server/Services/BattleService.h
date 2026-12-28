#pragma once

#include <Events/PacketEvent.h>
#include <Services/Battle.h>
#include <Structs/GameId.h>

#include <chrono>
#include <map>
#include <set>
#include <optional>
#include <string>

struct World;
struct Player;
struct UpdateEvent;
struct RequestBattle;
struct RequestDeathStateChange;

/**
 * @brief Battles for a city that players start with the Jarl, again and again. Battle has the rules, this tells it who stands
 * where, has the games of the players bring in whom it asks for, and hands out the reward.
 */
struct BattleService
{
    BattleService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~BattleService() noexcept = default;

    TP_NOCOPYMOVE(BattleService);

    // Of one of the fighters the game that had them let go: a body, or the battle is over. Nobody else needs them
    [[nodiscard]] bool IsDone(entt::entity aEntity) const noexcept;

    // Of somebody who was just killed: the battle for their city took them, whoever did it. Its people and guards count
    // wherever they ran to, others only in the city, and only when they have a name of their own
    [[nodiscard]] bool IsVictim(entt::entity aEntity, bool aHasName) const noexcept;

    // The server window's /battle: "defend [imperials or argonians]", "attack", "free [stormcloaks, legion or whiterun]",
    // "hold [imperials, argonians or nobody]", "stop", or nothing to see how it stands
    void Command(const std::string& acLine) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnRequest(const PacketEvent<RequestBattle>& acMessage) noexcept;
    void OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept;

  private:
    // Empty when it began, or why it didn't
    std::string Start(uint8_t aWish, uint8_t aCity, uint8_t aKind, const GameId& acCityWorld) noexcept;
    [[nodiscard]] Battle::View Look(uint8_t aCity, const GameId& acCityWorld) const noexcept;
    void BringIn(const Battle::Order& acOrder, const uint32_t* acpBases, const GameId& acCityWorld) noexcept;
    [[nodiscard]] GameId WorldOf(uint8_t aCity, const GameId& acCityWorld) const noexcept;
    // Whoever wins a raid keeps the city until the players take it back
    void SetHolder(std::optional<uint8_t> aHolder) noexcept;
    void KeepGarrison() noexcept;
    void Load() noexcept;
    void Save() const noexcept;
    void Tell() noexcept;
    void Finish() noexcept;
    void Say(const std::string& acText, const Player* apPlayer = nullptr) const noexcept;
    [[nodiscard]] double Now() const noexcept;
    [[nodiscard]] GameId IdOf(const char* acpPlugin, uint32_t aId) const noexcept;

    World& m_world;
    Battle m_battle;
    uint8_t m_city{}, m_kind{}, m_ally{};
    GameId m_cityWorld{};
    uint32_t m_riders{}; // who came on a horse so far
    Battle m_garrison;   // only knows where they stand
    std::optional<uint8_t> m_holder; // NotifyBattle::Enemies, of the first city
    GameId m_heldWorld{};
    bool m_isHeldOpen{}, m_isLoaded{};
    double m_ended{-1000.};
    std::set<uint32_t> m_before; // who was left over from another battle when this one began
    uint32_t m_quiet{}; // seconds since somebody was told last
    std::map<uint32_t, uint32_t> m_present; // seconds every player was part of it
    std::map<uint32_t, uint32_t> m_gold;
    double m_started{};
    uint32_t m_farewells{}; // how often the end is still told
    std::chrono::steady_clock::time_point m_began{std::chrono::steady_clock::now()}, m_next{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_deathConnection;
};
