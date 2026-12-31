#include "Struggle.h"

#include <algorithm>
#include <cmath>

std::vector<uint32_t> Struggle::Step(const Rules& acRules, std::span<const Force> acForces, std::span<Flagpole> aFlags, std::mt19937& aRandom) noexcept
{
    std::vector<uint32_t> fell(acForces.size());
    std::vector<double> might;
    uint32_t all = 0;
    const auto cLost = static_cast<size_t>(std::count_if(aFlags.begin(), aFlags.end(), [&](const Flagpole& acFlag) { return std::none_of(acForces.begin(), acForces.end(), [&](const Force& acForce) { return acForce.IsHome && acForce.Side == acFlag.Side; }); }));
    for (const Force& force : acForces)
    {
        const auto [luck, _] = Luck.try_emplace(force.Side, 0.);
        if (luck->second <= 0.)
            luck->second = std::clamp(std::normal_distribution<double>(1., std::max(acRules.Luck, 0.001))(aRandom), 0.7, 1.3);
        // Those at home know every corner, but only what's behind the walls helps them
        const double cReach = !aFlags.empty() && !force.IsHome ? acRules.Wide : acRules.Stands;
        const double cWalls = aFlags.empty() || !force.IsHome ? 1. : cLost + 1 < aFlags.size() ? acRules.Walls[std::min<size_t>(cLost, 2)] : acRules.Walls[3];
        might.push_back(std::min<double>(force.Men, cReach) * force.Strength * cWalls * luck->second);
        all += force.Men;
    }
    std::vector<double> comes(acForces.size());
    for (size_t i = 0; i < acForces.size(); ++i)
    {
        const double cBlows = acRules.Fells * kStep / 60. * might[i] * std::uniform_real_distribution<double>(0.8, 1.2)(aRandom);
        const uint32_t cOthers = all - acForces[i].Men;
        for (size_t j = 0; j < acForces.size() && cOthers; ++j)
            comes[j] += j == i ? 0. : cBlows * acForces[j].Men / cOthers;
    }
    for (size_t i = 0; i < acForces.size(); ++i)
    {
        double& owes = Owes[acForces[i].Side];
        owes += comes[i];
        fell[i] = static_cast<uint32_t>(std::min<double>(std::floor(owes), acForces[i].Men));
        owes -= std::floor(owes);
    }
    if (aFlags.empty())
        return fell;
    // Those who aren't needed to hold the others back stand at the flag
    size_t best = 0;
    for (size_t i = 1; i < might.size(); ++i)
        best = might[i] > might[best] ? i : best;
    double next = 0.;
    for (size_t i = 0; i < might.size(); ++i)
        next += i == best ? 0. : might[i];
    if (might.empty() || might[best] <= 0. || might[best] <= acRules.Push * next)
        return fell;
    if (const auto cFlag = NextFlag(acForces[best].Side, aFlags))
    {
        const auto cMore = static_cast<uint32_t>(std::clamp((might[best] / std::max(next, 1.) - 1.) * 20., 1., static_cast<double>(std::min(acRules.Hands, acForces[best].Men))));
        const Flagpole::Crowd cCrowd{acForces[best].Side, cMore};
        Flagpole::Rules rules = acRules.Flags;
        if (acForces[best].Men < rules.Least && !acForces[best].IsHome)
            return fell;
        rules.Least = 1; // cMore is by how many they are more
        aFlags[*cFlag].Stand(rules, {&cCrowd, 1}, kStep);
    }
    return fell;
}

bool Struggle::IsBroken(const Rules& acRules, uint32_t aLeft, uint32_t aCame) noexcept
{
    return aLeft < std::max<double>(std::min(acRules.Fewest, aCame), acRules.Breaks * aCame);
}

std::optional<size_t> Struggle::NextFlag(uint8_t aSide, std::span<const Flagpole> acFlags) noexcept
{
    std::optional<size_t> next;
    for (size_t i = 0; i < acFlags.size(); ++i)
    {
        const Flagpole& flag = acFlags[i];
        if (flag.Side == aSide && (flag.Raises == Flagpole::kNobody || flag.Raises == aSide))
            continue;
        // Where somebody is about to raise theirs, or where they've begun themselves
        if (i + 1 < acFlags.size() && flag.Raises != Flagpole::kNobody && (flag.Side == aSide || flag.Raises == aSide))
            return i;
        if (!next)
            next = i;
    }
    return next;
}

std::optional<uint8_t> Struggle::OwnerOf(std::span<const Flagpole> acFlags) noexcept
{
    if (acFlags.empty() || std::any_of(acFlags.begin(), acFlags.end(), [&](const Flagpole& acFlag) { return acFlag.Side != acFlags.front().Side; }))
        return std::nullopt;
    return acFlags.front().Side;
}
