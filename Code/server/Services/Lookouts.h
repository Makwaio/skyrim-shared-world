#pragma once

#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>
#include <Structs/LookoutPlaces.h>

#include <cstdint>
#include <vector>

// Who keeps watch out in the land (31/12/2026): the few men at the fires beside the roads to a place, as long as somebody holds it, and the
// outposts a side has built at one of the places picked for them: from there one sees two provinces far all around, see
// LookoutPlace. For the map, the War Table and what a side knows of the others.
struct Lookout
{
    static constexpr float kRoadSees = 7000.f; // like all soldiers

    uint8_t Side{}; // who sees from here
    double X{}, Y{};
    float Far{}; // of those at the roads
    const LookoutPlace* pPlace{}; // of an outpost
    uint8_t Holder{}; // whose outpost it is: somebody else can be up there for a moment

    [[nodiscard]] bool IsBuilt() const noexcept { return pPlace != nullptr; }
};

template <class W>
[[nodiscard]] std::vector<Lookout> LookoutsOf(const W& acWar)
{
    std::vector<Lookout> all;
    for (const BattleMuster::Outpost& post : BattleMuster::Outposts())
    {
        if (const auto cHolder = acWar.HolderOf(post.Hold); cHolder && acWar.MenAt(post.Hold))
            all.push_back({*cHolder, static_cast<double>(post.At.X), static_cast<double>(post.At.Y), Lookout::kRoadSees});
    }
    if constexpr (requires { acWar.GetOutposts(); })
    {
        for (const auto& post : acWar.GetOutposts())
        {
            uint8_t eyes = post.IsUp ? static_cast<uint8_t>(post.Side) : uint8_t{0xFF};
            if constexpr (requires { post.Eyes; })
                eyes = post.Eyes;
            if (const LookoutPlace* const pPlace = eyes != 0xFF ? LookoutPlace::Get(static_cast<uint32_t>(post.Place)) : nullptr)
                all.push_back({eyes, static_cast<double>(pPlace->X), static_cast<double>(pPlace->Y), 0.f, pPlace, static_cast<uint8_t>(post.Side)});
        }
    }
    return all;
}

// Every outpost that stands, also with nobody in it. Those see nothing
struct Watchtower
{
    uint8_t Holder{};
    bool IsManned{};
    const LookoutPlace* pPlace{};
};

template <class W>
[[nodiscard]] std::vector<Watchtower> WatchtowersOf(const W& acWar)
{
    std::vector<Watchtower> all;
    if constexpr (requires { acWar.GetOutposts(); })
    {
        for (const auto& post : acWar.GetOutposts())
        {
            bool isManned = post.IsUp, stands = true;
            if constexpr (requires { post.Eyes; })
                isManned = post.Eyes != 0xFF;
            if constexpr (requires { post.IsBuilt(); })
                stands = post.IsBuilt();
            if (const LookoutPlace* const pPlace = stands ? LookoutPlace::Get(static_cast<uint32_t>(post.Place)) : nullptr)
                all.push_back({static_cast<uint8_t>(post.Side), isManned, pPlace});
        }
    }
    return all;
}
