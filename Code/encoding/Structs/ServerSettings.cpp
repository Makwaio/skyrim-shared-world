#include "ServerSettings.h"
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

bool ServerSettings::operator==(const ServerSettings& acRhs) const noexcept
{
    return Difficulty == acRhs.Difficulty && GreetingsEnabled == acRhs.GreetingsEnabled && PvpEnabled == acRhs.PvpEnabled && SyncPlayerHomes == acRhs.SyncPlayerHomes && DeathSystemEnabled == acRhs.DeathSystemEnabled && AutoPartyJoin == acRhs.AutoPartyJoin && ConsoleCommandsAllowed == acRhs.ConsoleCommandsAllowed &&
           GoldDropMultiplier == acRhs.GoldDropMultiplier && DodgeEnabled == acRhs.DodgeEnabled && QuickCastEnabled == acRhs.QuickCastEnabled && NpcDodgeEnabled == acRhs.NpcDodgeEnabled && NpcJumpAttackEnabled == acRhs.NpcJumpAttackEnabled && NpcArmsByDistanceEnabled == acRhs.NpcArmsByDistanceEnabled && DoubleJumpEnabled == acRhs.DoubleJumpEnabled && TerritoryMapEnabled == acRhs.TerritoryMapEnabled &&
           DamageDealtPercent == acRhs.DamageDealtPercent && DamageTakenPercent == acRhs.DamageTakenPercent && MovingCharacters == acRhs.MovingCharacters && SpecialEnergyPerMinute == acRhs.SpecialEnergyPerMinute && GoreEnabled == acRhs.GoreEnabled && EnemyNoticeTimes == acRhs.EnemyNoticeTimes && EnemyHealPercent == acRhs.EnemyHealPercent;
}

bool ServerSettings::operator!=(const ServerSettings& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void ServerSettings::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Difficulty);
    Serialization::WriteBool(aWriter, GreetingsEnabled);
    Serialization::WriteBool(aWriter, PvpEnabled);
    Serialization::WriteBool(aWriter, SyncPlayerHomes);
    Serialization::WriteBool(aWriter, DeathSystemEnabled);
    Serialization::WriteBool(aWriter, SyncPlayerCalendar);
    Serialization::WriteBool(aWriter, AutoPartyJoin);
    Serialization::WriteBool(aWriter, ConsoleCommandsAllowed);
    Serialization::WriteVarInt(aWriter, GoldDropMultiplier);
    Serialization::WriteBool(aWriter, DodgeEnabled);
    Serialization::WriteBool(aWriter, QuickCastEnabled);
    Serialization::WriteBool(aWriter, NpcDodgeEnabled);
    Serialization::WriteBool(aWriter, NpcJumpAttackEnabled);
    Serialization::WriteBool(aWriter, NpcArmsByDistanceEnabled);
    Serialization::WriteBool(aWriter, DoubleJumpEnabled);
    Serialization::WriteBool(aWriter, TerritoryMapEnabled);
    Serialization::WriteVarInt(aWriter, DamageDealtPercent);
    Serialization::WriteVarInt(aWriter, DamageTakenPercent);
    Serialization::WriteVarInt(aWriter, MovingCharacters);
    Serialization::WriteVarInt(aWriter, SpecialEnergyPerMinute);
    Serialization::WriteBool(aWriter, GoreEnabled);
    Serialization::WriteVarInt(aWriter, EnemyNoticeTimes);
    Serialization::WriteVarInt(aWriter, EnemyHealPercent);
}

void ServerSettings::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Difficulty = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    GreetingsEnabled = Serialization::ReadBool(aReader);
    PvpEnabled = Serialization::ReadBool(aReader);
    SyncPlayerHomes = Serialization::ReadBool(aReader);
    DeathSystemEnabled = Serialization::ReadBool(aReader);
    SyncPlayerCalendar = Serialization::ReadBool(aReader);
    AutoPartyJoin = Serialization::ReadBool(aReader);
    ConsoleCommandsAllowed = Serialization::ReadBool(aReader);
    GoldDropMultiplier = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    DodgeEnabled = Serialization::ReadBool(aReader);
    QuickCastEnabled = Serialization::ReadBool(aReader);
    NpcDodgeEnabled = Serialization::ReadBool(aReader);
    NpcJumpAttackEnabled = Serialization::ReadBool(aReader);
    NpcArmsByDistanceEnabled = Serialization::ReadBool(aReader);
    DoubleJumpEnabled = Serialization::ReadBool(aReader);
    TerritoryMapEnabled = Serialization::ReadBool(aReader);
    DamageDealtPercent = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    DamageTakenPercent = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    MovingCharacters = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    SpecialEnergyPerMinute = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    GoreEnabled = Serialization::ReadBool(aReader);
    EnemyNoticeTimes = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    EnemyHealPercent = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
