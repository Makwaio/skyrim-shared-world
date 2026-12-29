#include "Settlements.h"

#include <Structs/BattleMuster.h>

#include <algorithm>
#include <array>
#include <map>

namespace
{
constexpr uint32_t kCityWorth = 100, kVillageWorth = 25, kCampWorth = 30;

std::vector<Settlement> Make() noexcept
{
    std::vector<Settlement> places;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleMuster* pPost = BattleMuster::At(place);
        if (!pPost)
            continue;
        Settlement& one = places.emplace_back();
        one.Place = place;
        one.cpName = pPost->cpName;
        one.Middle = pPost->Middle;
        one.Flags = pPost->Poles;
        one.Posts = pPost->Ring;
        one.Folk = pPost->Folk;
        one.Is = pPost->Is == BattleMuster::Kind::kVillage ? Settlement::Kind::kVillage : Settlement::Kind::kCamp;
        one.Strategic = one.Is == Settlement::Kind::kVillage ? kVillageWorth : kCampWorth;
        if (place < BattleGround::All().size())
        {
            const BattleGround& ground = BattleGround::All()[place];
            one.Is = Settlement::Kind::kCity;
            one.Strategic = kCityWorth;
            one.Posts = ground.Posts;
            one.pShelter = &ground.Shelter;
            one.Folk = ground.Folk;
        }
    }
    return places;
}
} // namespace

std::span<const Settlement> Settlement::All() noexcept
{
    static const std::vector<Settlement> s_places = Make();
    return s_places;
}

const Settlement* Settlement::At(size_t aPlace) noexcept
{
    const auto places = All();
    const auto it = std::find_if(places.begin(), places.end(), [&](const Settlement& acOne) { return acOne.Place == aPlace; });
    return it == places.end() ? nullptr : &*it;
}

const std::vector<Settlement::Node>& Settlement::Along(const BattleRoad& acRoad) noexcept
{
    static std::map<const BattleRoad*, std::vector<Node>> s_along; // always from the same thread, as the roads are
    const auto [it, isNew] = s_along.try_emplace(&acRoad);
    if (!isNew)
        return it->second;

    for (const Settlement& one : All())
    {
        float off = 0.f;
        const double cWay = acRoad.Find(static_cast<float>(one.Middle.X), static_cast<float>(one.Middle.Y), 0., acRoad.GetLength(), &off);
        if (off <= kByTheRoad)
            it->second.push_back({one.Place, cWay});
    }
    std::stable_sort(it->second.begin(), it->second.end(), [](const Node& acOne, const Node& acOther) { return acOne.Way < acOther.Way; });
    return it->second;
}

std::vector<size_t> Settlement::Route(size_t aFrom, size_t aTo) noexcept
{
    const BattleRoad* pRoad = aFrom == aTo || aFrom >= BattleRoad::kPlaces || aTo >= BattleRoad::kPlaces ? nullptr : BattleRoad::Of(aFrom, aTo);
    if (!pRoad)
        return {};
    std::vector<size_t> route{aFrom};
    for (const Node& node : Along(*pRoad))
    {
        if (node.Place != aFrom && node.Place != aTo)
            route.push_back(node.Place);
    }
    route.push_back(aTo);
    return route;
}

const std::vector<size_t>& Settlement::NeighborsOf(size_t aPlace) noexcept
{
    static const auto s_neighbors = [] {
        std::array<std::vector<size_t>, BattleRoad::kPlaces> all;
        const auto cLink = [&](size_t aOne, size_t aOther) {
            if (std::find(all[aOne].begin(), all[aOne].end(), aOther) == all[aOne].end())
                all[aOne].push_back(aOther);
        };
        for (const Settlement& from : All())
        {
            for (const Settlement& to : All())
            {
                const auto route = Route(from.Place, to.Place);
                for (size_t i = 1; i < route.size(); ++i)
                {
                    cLink(route[i - 1], route[i]);
                    cLink(route[i], route[i - 1]);
                }
            }
        }
        return all;
    }();
    return s_neighbors[std::min<size_t>(aPlace, BattleRoad::kPlaces - 1)];
}
