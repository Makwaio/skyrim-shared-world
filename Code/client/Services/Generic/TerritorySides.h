#pragma once

#include <array>
#include <cstdint>

/**
 * @brief The colors and the sign of every side, in the order of the server's table of sides (Structs/BattleSide.h). The signs are letters of the
 * font of the displays, 0xE010 and up in this order (Tools/territory/signs.py).
 */
struct TerritorySide
{
    const char* cpKey;
    const char* cpName; // unless the side has given itself another one, see TerritoryService::NameOf
    uint32_t Fill, Edge, Sign; // 0xRRGGBB. The cloth of the banner, its hem and the borders on the land, and the sign on it
    bool IsAlwaysListed; // the others only when they own something
};

constexpr std::array<TerritorySide, 16> kTerritorySides{{
    {"imperials", "Imperials", 0xAE211C, 0xE9B95A, 0xE9B95A, true},
    {"argonians", "Argonians", 0x128A62, 0x9BE8BE, 0x9BE8BE, true},
    {"stormcloaks", "Stormcloaks", 0x2A5DB0, 0xB4CDEB, 0xB4CDEB, true},
    {"whiterun", "Whiterun", 0xE4BC2C, 0xFFF4C2, 0x5B3E08, true},
    {"forsworn", "Forsworn", 0x63381A, 0xE0CB9E, 0xE0CB9E, true},
    {"thalmor", "Thalmor", 0x141217, 0xE8BC3E, 0xE8BC3E, true},
    {"darkelves", "Dark Elves", 0xCC4A9C, 0xFFCDE8, 0xFFE4F2, true},
    {"redguards", "Redguards", 0xEB7418, 0xFFE3B6, 0xFFE3B6, true},
    {"orcs", "Orcs", 0x6F8420, 0xDCE696, 0xDCE696, true},
    {"vampires", "Vampires", 0x560A2A, 0xFF3F52, 0xFF3F52, true},
    {"dawnguard", "Dawnguard", 0xDDAE88, 0xFFF4E2, 0x5E3518, true},
    {"vigil", "Vigil of Stendarr", 0x33B4BC, 0xD9FBFB, 0xD9FBFB, true},
    {"dragonborn", "Dragonborn's Covenant", 0x7A28C8, 0xF2C54A, 0xFFE08A, true},
    {"companions", "Companions", 0x8E9BAA, 0xEDF1F5, 0x20272F, false},
    {"college", "College of Winterhold", 0x9CCDF5, 0xFFFFFF, 0x23486B, false},
    {"bandits", "Bandits", 0xEDE8DA, 0xB98A4E, 0x3A2A1A, false},
}};
constexpr TerritorySide kNobodysLand{"", "Nobody", 0x77756F, 0xC2BFB6, 0xC2BFB6, false};

constexpr const TerritorySide& GetTerritorySide(uint8_t aSide) noexcept
{
    return aSide < kTerritorySides.size() ? kTerritorySides[aSide] : kNobodysLand;
}

// The nine cities in the order of BattleGround::All, and the land around them
struct TerritoryCity
{
    const char* cpName;
    const char* cpHold;
    float X, Y, Z;
};
constexpr std::array<TerritoryCity, 9> kTerritoryCities{{
    {"Whiterun", "Whiterun Territory", 19855.f, -7423.f, -3583.f},
    {"Windhelm", "Eastmarch", 135026.f, 35597.f, -12469.f},
    {"Solitude", "Haafingar", -64943.f, 104648.f, -8426.f},
    {"Markarth", "The Reach", -174024.f, 5255.f, -3322.f},
    {"Riften", "The Rift", 173415.f, -96600.f, 11104.f},
    {"Falkreath", "Falkreath Territory", -30296.f, -86284.f, -3107.f},
    {"Morthal", "Hjaalmarch", -38640.f, 66734.f, -13244.f},
    {"Dawnstar", "The Pale", 30808.f, 106138.f, -13921.f},
    {"Winterhold", "Winterhold", 109208.f, 102864.f, -9013.f},
}};
