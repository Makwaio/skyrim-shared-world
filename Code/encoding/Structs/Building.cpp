#include <Structs/Building.h>

#include <algorithm>
#include <cmath>

namespace
{
#include "Buildings.inl"

struct Flat
{
    float X{}, Y{};
};

// Skyrim turns clockwise
Flat Into(const Building& acBuilding, float aX, float aY) noexcept
{
    const float cTurn = acBuilding.Turn * 3.14159265f / 180.f, cCos = std::cos(cTurn), cSin = std::sin(cTurn), cX = aX - static_cast<float>(acBuilding.At.X), cY = aY - static_cast<float>(acBuilding.At.Y);
    return {(cCos * cX - cSin * cY) / acBuilding.Scale, (cSin * cX + cCos * cY) / acBuilding.Scale};
}

Flat Outof(const Building& acBuilding, float aX, float aY) noexcept
{
    const float cTurn = acBuilding.Turn * 3.14159265f / 180.f, cCos = std::cos(cTurn), cSin = std::sin(cTurn);
    return {static_cast<float>(acBuilding.At.X) + (cCos * aX + cSin * aY) * acBuilding.Scale, static_cast<float>(acBuilding.At.Y) + (cCos * aY - cSin * aX) * acBuilding.Scale};
}
} // namespace

std::span<const Building> Building::All() noexcept
{
    return kBuildings;
}

std::span<const Building> Building::Of(size_t aPlace) noexcept
{
    // The table is in the order of the places
    const auto cFrom = std::lower_bound(std::begin(kBuildings), std::end(kBuildings), aPlace, [](const Building& acBuilding, size_t aWanted) { return acBuilding.Place < aWanted; });
    const auto cTo = std::upper_bound(cFrom, std::end(kBuildings), aPlace, [](size_t aWanted, const Building& acBuilding) { return aWanted < acBuilding.Place; });
    return {cFrom, cTo};
}

const Building* Building::Find(size_t aPlace, uint32_t aNumber) noexcept
{
    for (const auto& building : Of(aPlace))
        if (building.Number == aNumber)
            return &building;
    return nullptr;
}

float Building::DistanceTo(float aX, float aY) const noexcept
{
    const auto cAt = Into(*this, aX, aY);
    const float cX = std::max({static_cast<float>(Low.X) - cAt.X, cAt.X - static_cast<float>(High.X), 0.f}), cY = std::max({static_cast<float>(Low.Y) - cAt.Y, cAt.Y - static_cast<float>(High.Y), 0.f});
    return std::hypot(cX, cY) * Scale;
}

bool Building::Holds(float aX, float aY, float aZ, float aSlack) const noexcept
{
    const float cZ = (aZ - static_cast<float>(At.Z)) / Scale;
    return cZ > static_cast<float>(Low.Z) - aSlack && cZ < static_cast<float>(High.Z) + aSlack && DistanceTo(aX, aY) <= aSlack;
}

Building::Point Building::GetMiddle() const noexcept
{
    const auto cAt = Outof(*this, static_cast<float>(Low.X + High.X) / 2.f, static_cast<float>(Low.Y + High.Y) / 2.f);
    return {static_cast<int32_t>(cAt.X), static_cast<int32_t>(cAt.Y), At.Z};
}

Building::Point Building::GetWayOut(float aX, float aY, float aAway) const noexcept
{
    auto at = Into(*this, aX, aY);
    const float cAway = aAway / Scale, cLeft = at.X - static_cast<float>(Low.X), cRight = static_cast<float>(High.X) - at.X, cBack = at.Y - static_cast<float>(Low.Y), cFront = static_cast<float>(High.Y) - at.Y;
    const float cLeast = std::min({cLeft, cRight, cBack, cFront});
    if (cLeast == cLeft)
        at.X = static_cast<float>(Low.X) - cAway;
    else if (cLeast == cRight)
        at.X = static_cast<float>(High.X) + cAway;
    else if (cLeast == cBack)
        at.Y = static_cast<float>(Low.Y) - cAway;
    else
        at.Y = static_cast<float>(High.Y) + cAway;
    const auto cAt = Outof(*this, at.X, at.Y);
    return {static_cast<int32_t>(cAt.X), static_cast<int32_t>(cAt.Y), At.Z};
}
