#include "Shackles.h"

#include <cmath>
#include <utility>

namespace
{
constexpr float kBehind = 1.75f; // radians away from where they look: a little more than right beside them
constexpr float kHeight = 90.f;
} // namespace

Shackles::Bond* Shackles::Get(uint32_t aWho) noexcept
{
    const auto it = std::find_if(m_all.begin(), m_all.end(), [&](const Bond& acBond) { return acBond.Who == aWho; });
    return it == m_all.end() ? nullptr : &*it;
}

const Shackles::Bond* Shackles::Find(uint32_t aWho) const noexcept
{
    return const_cast<Shackles*>(this)->Get(aWho);
}

void Shackles::Set(Bond& aBond, How aHow) noexcept
{
    if (aHow != How::kGetsIn && aHow != How::kRides)
    {
        aBond.Cart = 0;
        aBond.Seat = PrisonerCart::kNoSeat;
    }
    aBond.Now = aHow;
    aBond.NowSince = 0.;
    m_hasChanged = true;
}

void Shackles::Drop(size_t aIndex, uint32_t aBy) noexcept
{
    m_ended.push_back({m_all[aIndex].Who, aBy});
    m_all.erase(m_all.begin() + static_cast<std::ptrdiff_t>(aIndex));
    m_hasChanged = true;
}

bool Shackles::Bind(uint32_t aWho, uint32_t aBy, uint8_t aSide, bool aIsPlayer) noexcept
{
    // Nobody ties anything with their own hands bound
    if (!aWho || aWho == aBy || Get(aWho) || (aBy && Get(aBy)))
        return false;
    m_all.push_back({aWho, aBy, aSide, How::kStays, 0, PrisonerCart::kNoSeat, aIsPlayer});
    m_hasChanged = true;
    if (!aIsPlayer)
        return true;
    for (Bond& bond : m_all) // whoever they led stands there now
    {
        if (bond.By != aWho)
            continue;
        bond.By = 0;
        if (bond.Now == How::kFollows)
            Set(bond, How::kStays);
    }
    return true;
}

bool Shackles::Untie(uint32_t aWho, uint32_t aBy) noexcept
{
    const Bond* pBond = Get(aWho);
    if (!pBond || aBy == aWho || (aBy && Get(aBy)))
        return false;
    Drop(static_cast<size_t>(pBond - m_all.data()), aBy);
    return true;
}

bool Shackles::Tell(uint32_t aWho, uint32_t aBy, How aHow) noexcept
{
    Bond* pBond = Get(aWho);
    if (!pBond || pBond->By != aBy || pBond->IsLent || aHow >= How::kGetsIn || (aHow == How::kFollows && (!aBy || (pBond->Now != How::kFollows && CountBehind(aBy) >= kMostBehind))))
        return false;
    if (pBond->Now != aHow)
        Set(*pBond, aHow);
    return true;
}

std::optional<uint8_t> Shackles::GetIn(uint32_t aWho, uint32_t aBy, uint32_t aCart, const std::array<bool, PrisonerCart::kSeats>& acTaken) noexcept
{
    Bond* pBond = Get(aWho);
    if (!pBond || pBond->By != aBy || pBond->IsLent || !aCart)
        return std::nullopt;
    if (pBond->Cart == aCart)
        return pBond->Seat;
    auto taken = acTaken;
    for (const Bond& bond : m_all)
    {
        if (bond.Cart == aCart && bond.Seat < PrisonerCart::kSeats)
            taken[bond.Seat] = true;
    }
    for (uint8_t seat = 0; seat < PrisonerCart::kPrisoners; ++seat)
    {
        if (taken[seat])
            continue;
        pBond->Cart = aCart;
        pBond->Seat = seat;
        Set(*pBond, How::kGetsIn);
        return seat;
    }
    return std::nullopt;
}

bool Shackles::IsIn(uint32_t aWho) noexcept
{
    Bond* pBond = Get(aWho);
    if (!pBond || pBond->Now != How::kGetsIn)
        return false;
    Set(*pBond, How::kRides);
    return true;
}

void Shackles::Empty(uint32_t aCart) noexcept
{
    for (Bond& bond : m_all)
    {
        if (aCart && bond.Cart == aCart)
            Set(bond, How::kStays);
    }
}

bool Shackles::Lend(uint32_t aWho, bool aIsLent) noexcept
{
    Bond* pBond = Get(aWho);
    if (!pBond || pBond->IsLent == aIsLent)
        return false;
    pBond->IsLent = aIsLent;
    Set(*pBond, How::kStays);
    return true;
}

bool Shackles::Pass(uint32_t aWho, uint32_t aBy, uint8_t aSide) noexcept
{
    Bond* pBond = Get(aWho);
    if (!pBond || aBy == aWho || (aBy && Get(aBy)))
        return false;
    pBond->By = aBy;
    pBond->Side = aSide;
    if (pBond->Now == How::kFollows)
        Set(*pBond, How::kStays);
    m_hasChanged = true;
    return true;
}

void Shackles::Gone(uint32_t aWho) noexcept
{
    if (const Bond* pBond = Get(aWho))
        Drop(static_cast<size_t>(pBond - m_all.data()), 0);
    for (Bond& bond : m_all)
    {
        if (bond.By != aWho || !aWho)
            continue;
        bond.By = 0;
        if (bond.IsPlayer && bond.Side != kNoSide) // whoever arrested them is dead: the rope gives after a while
        {
            bond.Side = kNoSide;
            bond.Since = 0.;
        }
        m_hasChanged = true;
        if (bond.Now == How::kFollows)
            Set(bond, How::kStays);
    }
}

void Shackles::Tick(double aSeconds) noexcept
{
    for (size_t i = m_all.size(); i-- > 0;)
    {
        Bond& bond = m_all[i];
        bond.Since += aSeconds;
        bond.NowSince += aSeconds;
        if (bond.IsPlayer && bond.Since >= (bond.Side == kNoSide ? m_rules.PlayerFreeAfter : m_rules.PlayerKeptFor))
            Drop(i, 0);
        else if (bond.Now == How::kGetsIn && bond.NowSince >= m_rules.GetsInWithin)
            Set(bond, How::kRides);
    }
}

size_t Shackles::CountBehind(uint32_t aBy) const noexcept
{
    return static_cast<size_t>(std::count_if(m_all.begin(), m_all.end(), [&](const Bond& acBond) { return acBond.By == aBy && acBond.Now == How::kFollows; }));
}

bool Shackles::IsBehind(float aX, float aY, float aZ, float aHisX, float aHisY, float aHisZ, float aHisTurn, float aReach) noexcept
{
    const float cX = aX - aHisX, cY = aY - aHisY;
    if (std::hypot(cX, cY) > aReach || std::abs(aZ - aHisZ) > kHeight)
        return false;
    return std::abs(std::remainder(std::atan2(cX, cY) - aHisTurn, 6.2831853f)) > kBehind;
}
