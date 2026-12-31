#pragma once

#include <Structs/BattleSide.h>
#include <Structs/WarBalance.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

/**
 * @brief What a group of soldiers of several kinds costs and is worth, from the table of the fight simulator (WarBalance.h). No armies
 * and no world here, only the numbers.
 *
 * Twice as many are four times as strong, because twice as many hit and every blow falls on twice as many. So Strength goes with men
 * squared, as Struggle does it step by step, and beside a plain number of men it's Worth that counts, the root of it.
 */
namespace WarMix
{
using Mix = BattleSide::Mix;
inline constexpr size_t kKinds = std::tuple_size_v<Mix>, kHorse = 1, kBow = 3;
static_assert(kKinds == WarBalance::kKinds);
using Men = std::array<double, kKinds>; // how many there are of each

[[nodiscard]] inline bool IsEmpty(const Mix& acMix) noexcept
{
    return std::all_of(acMix.begin(), acMix.end(), [](uint8_t aOne) { return !aOne; });
}

// Who comes out as long as nobody says anything
[[nodiscard]] inline Mix Usual(size_t aSide) noexcept
{
    const int cMages = aSide < WarBalance::kSides ? WarBalance::kMostMages[aSide] : 0;
    return cMages >= 100 ? Mix{30, 0, 12, 18, 30, 10} : cMages > 0 ? Mix{40, 0, 16, 24, 10, 10} : Mix{45, 0, 18, 27, 0, 10};
}
// Whom somebody gets for nothing
inline constexpr Mix kPoor{75, 0, 0, 25};

[[nodiscard]] inline Men Of(const Mix& acMix, double aMen) noexcept
{
    double all = 0.;
    for (const uint8_t cOne : acMix)
        all += cOne;
    Men men{};
    for (size_t i = 0; i < kKinds && all > 0.; ++i)
        men[i] = aMen * acMix[i] / all;
    return men;
}
[[nodiscard]] inline double Count(const Men& acMen) noexcept
{
    double all = 0.;
    for (const double cOne : acMen)
        all += cOne;
    return all;
}
inline void Add(Men& aTo, const Men& acMore) noexcept
{
    for (size_t i = 0; i < kKinds; ++i)
        aTo[i] += acMore[i];
}
// Who has lived through a battle: that part of the ordinary ones are among the best now. Mages and those only one side has stay what
// they are, and no more than three of ten are the best that way
[[nodiscard]] inline Men Raise(Men aMen, double aPart) noexcept
{
    constexpr size_t kBest = 5, kOrdinary = 4;
    double ordinary = 0.;
    for (size_t i = 0; i < kOrdinary; ++i)
        ordinary += i == kHorse ? 0. : aMen[i];
    const double cUp = std::clamp(0.3 * Count(aMen) - aMen[kBest], 0., ordinary * std::clamp(aPart, 0., 1.));
    for (size_t i = 0; i < kOrdinary && ordinary > 0.; ++i)
        aMen[i] -= i == kHorse ? 0. : cUp * aMen[i] / ordinary;
    aMen[kBest] += cUp;
    return aMen;
}
// In parts of a hundred. Whoever there is at all keeps one
[[nodiscard]] inline Mix Parts(const Men& acMen) noexcept
{
    const double cAll = Count(acMen);
    Mix mix{};
    if (cAll <= 0.)
        return mix;
    int left = 100;
    for (size_t i = 0; i < kKinds; ++i)
    {
        mix[i] = acMen[i] <= 0. ? uint8_t{0} : static_cast<uint8_t>(std::clamp(std::floor(acMen[i] * 100. / cAll), acMen[i] * 200. >= cAll ? 1. : 0., 100.));
        left -= mix[i];
    }
    // What the rounding took goes to the largest of them
    const auto cMost = static_cast<size_t>(std::max_element(mix.begin(), mix.end()) - mix.begin());
    mix[cMost] = static_cast<uint8_t>(std::clamp(mix[cMost] + left, 1, 100));
    return mix;
}

// Since update 56 whoever has a sword has a shield too: what is still written down the old way
[[nodiscard]] inline Mix Merged(Mix aMix) noexcept
{
    WarBalance::Merge(aMix);
    return aMix;
}

// Only whom that side can train, and of every kind no more than there may be in a hundred. All 0 when nobody is left
[[nodiscard]] inline Mix Fit(size_t aSide, const Mix& acMix) noexcept
{
    if (aSide >= WarBalance::kSides)
        return acMix;
    Men men = Of(Merged(acMix), 100.);
    for (size_t i = 0; i < kKinds; ++i)
        men[i] = WarBalance::CanTrain(static_cast<int>(aSide), static_cast<int>(i)) ? men[i] : 0.;
    for (int turn = 0; turn < 12; ++turn)
    {
        bool isFine = true;
        for (size_t i = 0; i < kKinds; ++i)
        {
            const double cMost = WarBalance::kMost[aSide][i], cAll = Count(men);
            if (cMost >= 100. || men[i] * 100. <= cMost * cAll + 0.01)
                continue;
            men[i] = (cAll - men[i]) * cMost / (100. - cMost);
            isFine = false;
        }
        if (isFine)
            break;
    }
    return Parts(men);
}

// Gold for one of them, where a usual man of all the sides costs kUsualGold
[[nodiscard]] inline double Price(size_t aSide, const Mix& acMix, uint8_t aGear) noexcept
{
    double all = 0., gold = 0.;
    for (size_t i = 0; i < kKinds; ++i)
    {
        const int cEach = WarBalance::Gold(static_cast<int>(aSide), static_cast<int>(i), aGear);
        all += cEach ? acMix[i] : 0.;
        gold += cEach * acMix[i];
    }
    return all > 0. ? gold / all : WarBalance::kUsualGold;
}

// Of one of them against those others, who are none when nobody knows who they are
[[nodiscard]] inline double Strength(size_t aSide, uint8_t aGear, const Men& acMen, const Men& acFoes, bool aAttacks) noexcept
{
    if (aSide >= WarBalance::kSides || Count(acMen) <= 0.)
        return 1.;
    float men[kKinds], foes[kKinds];
    for (size_t i = 0; i < kKinds; ++i)
    {
        men[i] = static_cast<float>(acMen[i]);
        foes[i] = static_cast<float>(acFoes[i]);
    }
    const double cStrength = WarBalance::Against(static_cast<int>(aSide), aGear, men, foes, aAttacks);
    return cStrength > 0. ? cStrength : 0.1; // nobody but healers
}
[[nodiscard]] inline double Worth(size_t aSide, uint8_t aGear, const Men& acMen, const Men& acFoes, bool aAttacks) noexcept
{
    return std::sqrt(Strength(aSide, aGear, acMen, acFoes, aAttacks));
}

// Whom to train against them. aThrift 2: as strong as it gets for the gold, 0: whatever they cost, because there's no room for more.
// Step by step from the usual lot, five of a hundred at a time, as long as it gets better. Nobody relies on one kind alone: whoever
// sees them coming would train the one that beats it
[[nodiscard]] inline Mix Best(size_t aSide, uint8_t aGear, size_t aFoe, uint8_t aFoesGear, const Mix& acFoes, bool aAttacks, double aThrift) noexcept
{
    constexpr double kStep = 5., kMostOfOne = 50.;
    if (aSide >= WarBalance::kSides || aFoe >= WarBalance::kSides)
        return Usual(aSide);
    // What was seen, and a part of what they usually have: until it comes to the fight it can be others
    const Men cSeen = Of(IsEmpty(acFoes) ? Usual(aFoe) : acFoes, 75.);
    Men foes = Of(Usual(aFoe), 25.);
    Add(foes, cSeen);
    const auto cValue = [&](const Men& acMen) {
        return std::log(Strength(aSide, aGear, acMen, foes, aAttacks)) - std::log(Strength(aFoe, aFoesGear, foes, acMen, !aAttacks)) - aThrift * std::log(Price(aSide, Parts(acMen), aGear));
    };
    Men best{};
    for (size_t i = 0; i < kKinds; ++i) // in steps, the usual one isn't
        best[i] = std::round(Usual(aSide)[i] / kStep) * kStep;
    best[0] += 100. - Count(best);
    double value = cValue(best);
    for (int turn = 0; turn < 40; ++turn)
    {
        Men next = best;
        double most = value + 1e-4;
        for (size_t from = 0; from < kKinds; ++from)
        {
            for (size_t to = 0; best[from] >= kStep && to < kKinds; ++to)
            {
                if (from == to || !WarBalance::CanTrain(static_cast<int>(aSide), static_cast<int>(to)) || best[to] + kStep > std::min<double>(kMostOfOne, WarBalance::kMost[aSide][to]))
                    continue;
                Men men = best;
                men[from] -= kStep;
                men[to] += kStep;
                if (const double cIs = cValue(men); cIs > most)
                    most = cIs, next = men;
            }
        }
        if (next == best)
            break;
        best = next;
        value = most;
    }
    return Fit(aSide, Parts(best));
}
} // namespace WarMix
