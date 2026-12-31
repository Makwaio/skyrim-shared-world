#include "CartCall.h"

#include <Structs/BattleRoad.h>
#include <Structs/PrisonerCart.h>

#include <algorithm>
#include <cmath>
#include <vector>

std::optional<CartCall::Spot> CartCall::Find(float aX, float aY, std::span<const size_t> aOwn, float aMostOff) noexcept
{
    // The four of them that are closest as the crow flies, any more would only take time
    std::vector<std::pair<float, size_t>> closest;
    for (const size_t cPlace : aOwn)
    {
        const BattleRoad* pRoad = nullptr;
        for (size_t to = 0; to < BattleRoad::kPlaces && !pRoad; ++to)
            pRoad = to == cPlace ? nullptr : BattleRoad::Of(cPlace, to);
        if (!pRoad)
            continue;
        const auto cStart = pRoad->At(0.);
        closest.emplace_back(std::hypot(cStart.X - aX, cStart.Y - aY), cPlace);
    }
    std::sort(closest.begin(), closest.end());
    if (closest.size() > 4)
        closest.resize(4);

    std::optional<Spot> best;
    double bestCost = 0.;
    for (const auto& [away, place] : closest)
    {
        for (size_t to = 0; to < BattleRoad::kPlaces; ++to)
        {
            const BattleRoad* pRoad = to == place ? nullptr : BattleRoad::Of(place, to);
            if (!pRoad || pRoad->GetLength() < 1000.)
                continue;
            float off = 0.f;
            // Not right at either end: there the cart and its horse have no room
            const double cWay = std::clamp(pRoad->Find(aX, aY, 0., pRoad->GetLength(), &off), 400., pRoad->GetLength() - 400.);
            const auto cAt = pRoad->At(cWay);
            off = std::hypot(cAt.X - aX, cAt.Y - aY);
            if (off > aMostOff)
                continue;
            const double cCost = 20. * off + cWay; // rather a longer way for the cart than for people on foot
            if (best && cCost >= bestCost)
                continue;
            bestCost = cCost;
            best = Spot{place, to, cWay, off, cAt.X, cAt.Y, cAt.Z};
        }
    }
    return best;
}

CartCall::CartCall(const Spot& acSpot, const Rules& acRules) noexcept
    : Where(acSpot)
    , m_rules(acRules)
{
    const BattleRoad* pRoad = BattleRoad::Of(acSpot.From, acSpot.To);
    m_length = pRoad ? pRoad->GetLength() : 0.;
    Way = std::max(0., acSpot.Way - acRules.Comes * acRules.ComesWithin);
    Speed = static_cast<float>(acRules.Comes);
}

void CartCall::Set(Stage aStage) noexcept
{
    Now = aStage;
    In = 0.;
}

void CartCall::Go() noexcept
{
    if (Now > Stage::kWaits)
        return;
    // The road back is the same one from its other end
    Way = m_length - Way;
    Speed = PrisonerCart::kWalks;
    Set(Stage::kGoesHome);
}

void CartCall::Tick(double aSeconds, bool aIsReady, bool aIsStopped) noexcept
{
    if (aIsStopped)
    {
        Speed = 0.f;
        return;
    }
    In += aSeconds;
    switch (Now)
    {
    case Stage::kComes:
        Way = std::min(Way + m_rules.Comes * aSeconds, Where.Way);
        if (Way >= Where.Way)
        {
            Speed = 0.f;
            m_ready = 0.;
            Set(Stage::kWaits);
        }
        break;
    case Stage::kWaits:
        m_ready = aIsReady ? m_ready + aSeconds : 0.;
        if (In >= m_rules.Waits || m_ready >= m_rules.FullWaits)
            Go();
        break;
    case Stage::kGoesHome:
        Way = std::min(Way + PrisonerCart::kWalks * aSeconds, m_length);
        if (Way >= m_length || In >= m_rules.HomeWithin)
        {
            Speed = 0.f;
            Way = m_length;
            Set(Stage::kIsHome);
        }
        break;
    case Stage::kIsHome: break;
    }
}
