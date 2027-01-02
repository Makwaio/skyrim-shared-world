#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

/**
 * @brief Who stands where inside a locked gate (1/1 22:21): "in formation with the weakest units first in line going to the
 * strongest in the back, with ranged enemies for each faction taking the rear formation".
 */
namespace GateRows
{
struct Man
{
    uint32_t Id{};
    int Strength{}; // their level
    bool Shoots{};  // bow, crossbow, staff or spell
};

// acSpots: the places there are, the front one first. Each who fits gets one. When there are too many, the weakest of each kind have none
inline std::map<uint32_t, int> Place(std::vector<Man> aMen, const std::vector<int>& acSpots) noexcept
{
    std::sort(aMen.begin(), aMen.end(), [](const Man& acA, const Man& acB) { return std::tie(acA.Shoots, acA.Strength, acA.Id) < std::tie(acB.Shoots, acB.Strength, acB.Id); });
    const size_t cShoot = static_cast<size_t>(std::count_if(aMen.begin(), aMen.end(), [](const Man& acOne) { return acOne.Shoots; }));
    const size_t cMelee = aMen.size() - cShoot;
    const size_t cBack = std::min(cShoot, acSpots.size()), cFront = std::min(cMelee, acSpots.size() - cBack);
    std::map<uint32_t, int> places;
    for (size_t i = 0; i < cFront; ++i)
        places[aMen[cMelee - cFront + i].Id] = acSpots[i];
    for (size_t i = 0; i < cBack; ++i)
        places[aMen[aMen.size() - cBack + i].Id] = acSpots[acSpots.size() - cBack + i];
    return places;
}
} // namespace GateRows
