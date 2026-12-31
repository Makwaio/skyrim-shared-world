#pragma once

using TiltedPhoques::Buffer;

struct ServerSettings
{
    bool operator==(const ServerSettings& acRhs) const noexcept;
    bool operator!=(const ServerSettings& acRhs) const noexcept;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    uint32_t Difficulty{};
    bool GreetingsEnabled{};
    bool PvpEnabled{};
    bool SyncPlayerHomes{};
    bool DeathSystemEnabled{};
    bool SyncPlayerCalendar{};
    bool AutoPartyJoin{};
    bool ConsoleCommandsAllowed{true};
    uint32_t GoldDropMultiplier{1};
    bool DodgeEnabled{};
    bool QuickCastEnabled{}; // for this player
    bool NpcDodgeEnabled{};
    bool NpcJumpAttackEnabled{};
    bool NpcArmsByDistanceEnabled{};
    bool DoubleJumpEnabled{};
    bool TerritoryMapEnabled{};
    uint32_t DamageDealtPercent{}; // by players, 0 for what the difficulty says
    uint32_t DamageTakenPercent{};
    uint32_t MovingCharacters{}; // around a player, 0 for what the game does by itself
    bool GoreEnabled{};
    uint32_t SpecialEnergyPerMinute{}; // for the special attacks, of 100. 0: there are none
    uint32_t EnemyNoticeTimes{};       // enemies notice players from this many times further away. 0 and 1: as the game has it
    uint32_t EnemyHealPercent{};       // of their most health that comes back in a second to whoever is no player and not fighting
};
