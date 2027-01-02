// Prison carriages (1/1/2027: "The prison carriage is made in a city, sent from the War Table or a commander's request, and drives
// itself there"). Made when it is first asked for, kept in that city until it's sent. ShackleService drives it
#include <Services/CaptiveGround.h>
#include <Services/War.h>

#include <Structs/BattleGround.h>
#include <Structs/BattleRoad.h>
#include <Structs/BattleSide.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr uint32_t kWagonGold = 200;
constexpr double kWagonTime = 120.; // seconds until it's done
constexpr uint32_t kWagonsMost = 2; // that a city has or makes at once
} // namespace

bool War::MakeCarriage(size_t aCity, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    const auto cHolder = aCity < m_cities.size() ? HolderOf(aCity) : std::nullopt;
    if (!cHolder)
        return cNo("prison carriages are made in cities");
    if (IsStormed(aCity))
        return cNo("the enemy stands in the city");
    Wagons& wagons = m_wagons[aCity];
    if (wagons.Side != *cHolder)
        wagons = Wagons{*cHolder}; // whoever had the city before has lost them
    if (wagons.IsMaking)
        return cNo("they're still at work on one");
    if (wagons.Ready >= kWagonsMost)
        return cNo("there's no room for another carriage");
    if (m_treasury.IsOn())
    {
        double& chest = m_treasury.Of(*cHolder).Chest;
        if (chest < kWagonGold)
            return cNo("that takes " + std::to_string(kWagonGold) + " gold");
        chest -= kWagonGold;
    }
    wagons.IsMaking = true;
    wagons.Seconds = kWagonTime;
    m_news.push_back(std::string(NameOf(aCity)) + " makes a prison carriage" + (acPlayer.empty() ? "" : " for " + acPlayer));
    return true;
}

bool War::OrderCarriage(CarriageCall aCall, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto& grounds = BattleGround::All();
    // One that stands ready, the closest first. Else the closest city makes one
    size_t ready = BattleRoad::kPlaces, make = BattleRoad::kPlaces;
    double readyFar = 1e18, makeFar = 1e18;
    for (size_t city = 0; city < BattleRoad::kPlaces; ++city)
    {
        const bool cMakes = city < m_cities.size() && city < grounds.size();
        const BattleMuster* pNew = city >= BattleRoad::kNewCities ? BattleMuster::At(city) : nullptr;
        if ((!cMakes && !pNew) || HolderOf(city) != aCall.Side || (cMakes && IsStormed(city)))
            continue;
        const BattleGround::Point& middle = cMakes ? grounds[city].Middle : pNew->Middle;
        const double cFar = std::hypot(middle.X - aCall.X, middle.Y - aCall.Y);
        const auto it = m_wagons.find(city);
        const bool cHas = it != m_wagons.end() && it->second.Side == aCall.Side;
        if (cHas && it->second.Ready && cFar < readyFar)
            ready = city, readyFar = cFar;
        if (cMakes && cFar < makeFar && (!cHas || it->second.Waiting.size() < kWagonsMost))
            make = city, makeFar = cFar;
    }
    if (ready < BattleRoad::kPlaces)
    {
        --m_wagons[ready].Ready;
        aCall.City = ready;
        m_carriageCalls.push_back(aCall);
        m_news.push_back(std::string("a prison carriage leaves ") + NameOf(ready));
        // The commander who asked waits for it: the ride there, and the time to put them in
        AwaitCarriage(aCall.Army, readyFar / 300. + 240.);
        return true;
    }
    if (make >= BattleRoad::kPlaces)
    {
        aWhyNot = "none of our cities can make a prison carriage now";
        return false;
    }
    const auto it = m_wagons.find(make);
    const bool cIsAtWork = it != m_wagons.end() && it->second.Side == aCall.Side && it->second.IsMaking;
    if (!cIsAtWork && !MakeCarriage(make, acPlayer, aWhyNot))
        return false;
    aCall.City = make;
    m_wagons[make].Waiting.push_back(aCall);
    // The commander who asked waits for it from now on
    AwaitCarriage(aCall.Army, kWagonTime + makeFar / 300. + 240.);
    return true;
}

bool War::SendCarriageTo(uint8_t aSide, size_t aFrom, uint32_t aTrip, size_t aTo, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    // The cities of the holds and the four new cities have a jail. Into an enemy's nobody drives
    const auto cHolder = CaptiveGround::Has(aTo) ? HolderOf(aTo) : std::nullopt;
    if (!cHolder || (*cHolder != aSide && GetRelation(aSide, *cHolder) != Relation::kAlly))
    {
        aWhyNot = "only to a city of ours or of a friend";
        return false;
    }
    CarriageCall call{aSide};
    call.To = aTo;
    call.Trip = aTrip;
    if (!aTrip)
    {
        const auto it = m_wagons.find(aFrom);
        if (aFrom == aTo || it == m_wagons.end() || it->second.Side != aSide || !it->second.Ready)
        {
            aWhyNot = aFrom == aTo ? "it stands there already" : "no carriage waits there";
            return false;
        }
        if (!BattleRoad::Of(aFrom, aTo))
        {
            aWhyNot = "no road goes there from that city";
            return false;
        }
        --it->second.Ready;
        call.City = aFrom;
    }
    m_carriageCalls.push_back(call);
    m_news.push_back(std::string("a prison carriage is sent to ") + NameOf(aTo));
    return true;
}

void War::CarriageHome(uint8_t aSide, size_t aCity) noexcept
{
    // It waits where it was driven to: a city, or a new city with its hall (which makes none of its own)
    if (!CaptiveGround::Has(aCity) || HolderOf(aCity) != aSide)
        return;
    Wagons& wagons = m_wagons[aCity];
    if (wagons.Side != aSide)
        wagons = Wagons{aSide};
    wagons.Ready = std::min(wagons.Ready + 1, kWagonsMost);
}

void War::CarriageStays(const CarriageCall& acCall) noexcept
{
    const std::string cTo = acCall.To < BattleRoad::kPlaces ? std::string(NameOf(acCall.To)) : std::string("that spot");
    if (acCall.Trip) // it was on the road already, and is gone or broken
    {
        m_news.push_back("that prison carriage can't be sent to " + cTo + " any more");
        return;
    }
    CarriageHome(acCall.Side, acCall.City);
    AwaitCarriage(acCall.Army, 0.);
    m_news.push_back("no prison carriage can get to " + cTo + (acCall.City < m_cities.size() ? ", it stays in " + std::string(NameOf(acCall.City)) : std::string()));
}

void War::AwaitCarriage(uint32_t aArmy, double aSeconds) noexcept
{
    if (Army* pArmy = aArmy ? Find(aArmy) : nullptr)
    {
        pArmy->Awaits = std::clamp(aSeconds, 0., 900.);
        if (aSeconds > 0.)
            pArmy->Says = "We wait here for the prison carriage.";
    }
}

void War::RunCarriages(double aSeconds) noexcept
{
    for (auto& [city, wagons] : m_wagons)
    {
        if (HolderOf(city) != wagons.Side)
        {
            wagons.Ready = 0;
            wagons.IsMaking = false;
            wagons.Waiting.clear();
            continue;
        }
        if (!wagons.IsMaking || (wagons.Seconds -= aSeconds) > 0.)
            continue;
        wagons.IsMaking = false;
        wagons.Seconds = 0.;
        if (wagons.Waiting.empty())
        {
            ++wagons.Ready;
            m_news.push_back(std::string("a prison carriage is ready in ") + NameOf(city));
            continue;
        }
        m_carriageCalls.push_back(wagons.Waiting.front());
        wagons.Waiting.erase(wagons.Waiting.begin());
        m_news.push_back(std::string("a prison carriage leaves ") + NameOf(city));
        std::string why;
        if (!wagons.Waiting.empty() && !MakeCarriage(city, "", why))
            wagons.Waiting.clear();
    }
}
