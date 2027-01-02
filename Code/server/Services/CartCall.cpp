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

std::optional<CartCall::Spot> CartCall::FindFrom(size_t aCity, float aX, float aY, float aMostOff) noexcept
{
    std::optional<Spot> best;
    double bestCost = 0.;
    for (size_t to = 0; aCity < BattleRoad::kPlaces && to < BattleRoad::kPlaces; ++to)
    {
        const BattleRoad* pRoad = to == aCity ? nullptr : BattleRoad::Of(aCity, to);
        if (!pRoad || pRoad->GetLength() < 1000.)
            continue;
        float off = 0.f;
        const double cWay = std::clamp(pRoad->Find(aX, aY, 0., pRoad->GetLength(), &off), 400., pRoad->GetLength() - 400.);
        const auto cAt = pRoad->At(cWay);
        off = std::hypot(cAt.X - aX, cAt.Y - aY);
        const double cCost = 20. * off + cWay;
        if (off > aMostOff || (best && cCost >= bestCost))
            continue;
        bestCost = cCost;
        best = Spot{aCity, to, cWay, off, cAt.X, cAt.Y, cAt.Z};
    }
    return best;
}

std::optional<CartCall::Onto> CartCall::Towards(float aX, float aY, size_t aCity) noexcept
{
    std::optional<Onto> best;
    double bestCost = 1e18;
    for (size_t place = 0; aCity < BattleRoad::kPlaces && place < BattleRoad::kPlaces; ++place)
    {
        const BattleRoad* pRoad = place == aCity ? nullptr : BattleRoad::Of(place, aCity);
        if (!pRoad)
            continue;
        float off = 0.f;
        const double cWay = pRoad->Find(aX, aY, 0., pRoad->GetLength(), &off);
        const auto cAt = pRoad->At(cWay);
        off = std::hypot(cAt.X - aX, cAt.Y - aY);
        const double cCost = 50. * off + (pRoad->GetLength() - cWay);
        if (cCost < bestCost)
            bestCost = cCost, best = Onto{place, cWay, off};
    }
    return best;
}

bool CartCall::Head(float aX, float aY, size_t aCity, float aSpeed, double aWithin) noexcept
{
    const size_t cFrom = GetFrom(), cTo = GetTo();
    const BattleRoad* pNow = BattleRoad::Of(cFrom, cTo);
    const auto cOnto = Towards(aX, aY, aCity);
    if (!pNow || !cOnto)
        return false;
    if (cTo == aCity)
        Turn(cFrom, cTo, Way, aSpeed, aWithin);
    else if (cFrom == aCity)
        Turn(cTo, cFrom, pNow->GetLength() - Way, aSpeed, aWithin);
    else if (cOnto->Off <= kJoins || (Now == Stage::kIsHome))
        Turn(cOnto->From, aCity, cOnto->Way, aSpeed, aWithin);
    else if (Way < pNow->GetLength() - Way) // back to where the road begins
        Turn(cTo, cFrom, pNow->GetLength() - Way, aSpeed, aWithin);
    else
        Turn(cFrom, cTo, Way, aSpeed, aWithin);
    return true;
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

void CartCall::Turn(size_t aFrom, size_t aTo, double aWay, float aSpeed, double aWithin) noexcept
{
    const BattleRoad* pRoad = BattleRoad::Of(aFrom, aTo);
    if (!pRoad)
        return;
    // As on the way home: the road is the one from Where.To to Where.From
    Where.To = aFrom;
    Where.From = aTo;
    m_length = pRoad->GetLength();
    Way = std::clamp(aWay, 0., m_length);
    Speed = aSpeed;
    m_rules.HomeWithin = aWithin;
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
        Way = std::min(Way + Speed * aSeconds, m_length);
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
