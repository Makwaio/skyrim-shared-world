#pragma once

#include <Structs/BattleGround.h>

#include <cstddef>
#include <cstdint>
#include <span>

/**
 * @brief Every house and every piece of a wall that can burn, fall and be built again, and what of it is seen when.
 *
 * TogetherRuins.esp holds the burnt, broken and half built ones, all of them switched off. A game shows what the server says. The number
 * of a building in All() is what the messages use, so server and clients need the same table (ruin/tools/write.py makes both).
 */
struct Building
{
    using Point = BattleGround::Point;

    static constexpr const char* kPlugin = "TogetherRuins.esp";

    enum Kind : uint8_t
    {
        kHouse,
        kWall,
        kMill,
        kProp, // a bench, a cart, rocks: what stands in a ram's way. One blow of something heavy and it lies
    };
    enum Look : uint8_t // one bit each, so a piece can be there in several of them
    {
        kWhole = 1,
        kHole = 2,  // burnt, the roof is open. A wall: battered
        kRuin = 4,  // a wall: people get through
        kFrame = 8, // being built again
    };
    enum Need : uint8_t // what else has to be so for a piece
    {
        kAlways,
        kSmallFire,
        kBigFire,
        kSmoke,
        kScaffold,
    };
    struct Gone // things of the game that aren't there then
    {
        uint8_t File{}; // of kFiles
        uint32_t FormId{};
        uint8_t Looks{};
    };
    struct Hand // where somebody can stand and work, and which way they look, in degrees
    {
        Point At;
        uint16_t Turn{};
    };
    static constexpr const char* kFiles[] = {"Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm", "SR Exterior Cities.esp", "The Great Village of Kynesgrove.esp", "The Great Town of Karthwasten.esp", "The Great Town of Ivarstead.esp", "The Great Town of Shor's Stone.esp", "The Great Village of Old Hroldan.esp", "TogetherCityFolk.esp", "Cannabis.esp", "TogetherRanges.esp", "ccBGSSSE001-Fish.esm", "The Great Cities - Minor Cities and Towns.esp", "TogetherTownWalls.esp", "TogetherDragonbornHome.esp", "TogetherVillageWalls.esp", "TogetherSettlements.esp", "TogetherWallsKynesgrove.esp", "TogetherWallsKarthwasten.esp", "TogetherWallsIvarstead.esp", "TogetherWallsShorsStone.esp", "TogetherTown.esp", "ccBGSSSE025-AdvDSGS.esm", "TogetherWallsNorthkeep.esp", "Tes Pagran Village.esp", "TogetherWallsPagranVillage.esp", "TES Arena Amol.esp", "TogetherWallsAmol.esp", "TES Blackmoor.esp", "TogetherWallsBlackmoor.esp", "TES DunstadGrove.esp", "TogetherQuests.esp", "TogetherWallsDunstadgrove.esp", "Tes Arena Nimalten.esp", "TogetherWallsNimalten.esp", "Tes Arena NorthKeep.esp", "Tes Granite Hall.esp", "TogetherWallsGraniteHall.esp", "Tes Vernim Wood.esp", "TogetherWallsVernimWood.esp", "AuroraVillage.esp", "TogetherWallsAurora.esp", "AnotherOakwood.esp", "TogetherWallsOakwood.esp", "Reich Corigate.esp", "TogetherWallsReichCorigate.esp", "Dunpar Wall.esp", "TogetherWallsDunparWall.esp", "Laintar Dale.esp", "TogetherWallsLaintarDale.esp", "WindstadVillage.esp", "TogetherWallsWindstad.esp", "Lillemyr.esp", "TogetherWallsLillemyr.esp", "TogetherCamps.esp", "Stonecrest.esp", "Labyrinthian - City of Bromjunaar.esp", "ThanedomValdnhold.esp", "aaaGraniteHill.esp"};

    uint8_t Place{}; // on the map of BattleRoad
    uint16_t Number{}; // of the place, never changes
    Kind Is{};
    const char* cpName{};
    Point At;
    float Turn{}; // degrees
    Point Low, High; // the box around it, in its own space
    float Scale{1.f};
    float Burns{1.f}; // how much of it can burn
    float Reach{};
    std::span<const uint8_t> Pieces; // Look bits | Need << 4. The first one is First in our file, the others follow
    std::span<const Gone> Goners;
    std::span<const Hand> Hands;
    uint32_t First{};
    bool HasDoor{};
    float Tough{1.f};           // times the health of its kind: a city wall more, a fence little
    std::span<const Gone> Folk; // who lives in it (the person, not a thing): File and FormId
    bool Through{};             // a wall the walk map runs under: once it's down somebody can walk through

    [[nodiscard]] static std::span<const Building> All() noexcept;
    [[nodiscard]] static std::span<const Building> Of(size_t aPlace) noexcept;
    [[nodiscard]] static const Building* Find(size_t aPlace, uint32_t aNumber) noexcept;
    [[nodiscard]] size_t GetIndex() const noexcept { return static_cast<size_t>(this - All().data()); }

    // How far a point is from its outline seen from above, 0 inside
    [[nodiscard]] float DistanceTo(float aX, float aY) const noexcept;
    [[nodiscard]] bool Holds(float aX, float aY, float aZ, float aSlack) const noexcept;
    [[nodiscard]] Point GetMiddle() const noexcept;
    // The closest point outside of it, aAway from the outline
    [[nodiscard]] Point GetWayOut(float aX, float aY, float aAway) const noexcept;
    // Whether a piece is seen
    [[nodiscard]] static constexpr bool IsSeen(uint8_t aPiece, uint8_t aLook, uint8_t aFire, bool aSmokes, bool aIsWorkedOn) noexcept
    {
        if (!(aPiece & 15 & aLook))
            return false;
        switch (aPiece >> 4)
        {
        case kAlways: return true;
        case kSmallFire: return aFire >= 1;
        case kBigFire: return aFire >= 2;
        case kSmoke: return aSmokes || aFire >= 1;
        case kScaffold: return aIsWorkedOn;
        default: return false;
        }
    }
};
