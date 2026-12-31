#pragma once

#include <cstddef>
#include <cstdint>

// What the soldiers of every side are called, from whoever comes out of the barracks up to their leader. One table for the server, the
// game and the War Table, made by ranks54.py; ranks_plugin.py writes the same names into TogetherBattles.esp
namespace WarRanks
{
enum Rank : uint8_t
{
    kRecruit,
    kSoldier, // in the better armor of their side
    kElite,
    kCommander, // of a platoon
    kGeneral,   // whoever leads kMany and more
    kSecond,    // in command of the whole side after its ruler: the highest anybody can rise to
    kLeader,    // the ruler himself, whom nobody trains or appoints
    kRanks
};
inline constexpr uint32_t kMany = 100;
inline constexpr const char* kNames[][kRanks] = { // in the order of BattleSide::All
    {"Imperial Auxiliary", "Legion Soldier", "Legion Veteran", "Centurion", "Tribune", "Legate", "General"}, // imperials
    {"Argonian Hatchling", "Argonian Soldier", "Shellback", "Tide Captain", "Tide Warden", "War-Speaker", "Elder"}, // argonians
    {"Unblooded Stormcloak", "Stormcloak Soldier", "Bear Warrior", "Bear Captain", "Stormblade", "Warmaster", "Jarl"}, // stormcloaks
    {"Whiterun Watchman", "Whiterun Soldier", "Thane's Guard", "Housecarl", "Thane", "Marshal", "Jarl"}, // whiterun
    {"Forsworn Forager", "Forsworn Soldier", "Reaver", "Forsworn Warlord", "Reachlord", "Red Talon", "King in Rags"}, // forsworn
    {"Thalmor Initiate", "Thalmor Soldier", "Thalmor Guard", "Thalmor Captain", "High Justiciar", "Second Emissary", "First Emissary"}, // thalmor
    {"Redoran Hireling", "Redoran Soldier", "Redoran Veteran", "Redoran Captain", "House Father", "Second Councilor", "Archmaster"}, // darkelves
    {"Alik'r Recruit", "Alik'r Soldier", "Sword-Singer", "Sword Master", "Ansei", "Vizier", "Warlord"}, // redguards
    {"Unproven Orc", "Orc Soldier", "Berserker", "Warchief", "High Warchief", "Chief's Champion", "Chief"}, // orcs
    {"Vampire Fledgling", "Vampire Soldier", "Night Stalker", "Blood Captain", "Master Vampire", "Night Regent", "Vampire Lord"}, // vampires
    {"Dawnguard Recruit", "Dawnguard Soldier", "Slayer", "Dawnguard Captain", "Dawnguard Knight", "Vindicator", "Commander"}, // dawnguard
    {"Vigilant Novice", "Vigilant Soldier", "Senior Vigilant", "Keeper", "High Keeper", "Prior", "First Keeper"}, // vigil
    {"Covenant Novice", "Covenant Soldier", "Covenant Guard", "Covenant Captain", "Lampwarden", "Lampwarden", "Dragonborn"}, // dragonborn
};
inline constexpr size_t kSides = sizeof(kNames) / sizeof(kNames[0]);
static_assert(kSides == 13);

[[nodiscard]] constexpr const char* Of(size_t aSide, Rank aRank) noexcept { return aSide < kSides && aRank < kRanks ? kNames[aSide][aRank] : "commander"; }
// Of somebody who leads so many
[[nodiscard]] constexpr Rank Leads(uint32_t aMen) noexcept { return aMen >= kMany ? kGeneral : kCommander; }
} // namespace WarRanks
