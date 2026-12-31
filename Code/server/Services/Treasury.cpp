#include "Treasury.h"
#include "WarMix.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace
{
constexpr double kSaves = 8.; // hours in which a ruler lays the share aside
constexpr double kMost = 1e7; // gold, for a file that somebody has changed

std::string Text(double aValue) noexcept
{
    return std::to_string(std::llround(aValue * 100.) / 100) + "." + std::to_string(100 + std::llabs(std::llround(aValue * 100.) % 100)).substr(1);
}

double Number(const std::string& acText, double aMost = kMost) noexcept
{
    const double cValue = std::strtod(acText.c_str(), nullptr);
    return std::isfinite(cValue) ? std::clamp(cValue, 0., aMost) : 0.;
}
} // namespace

void Treasury::Start(size_t aSides, std::vector<uint32_t> aPeople) noexcept
{
    m_purses.assign(aSides, {});
    for (Purse& purse : m_purses)
        purse.Chest = m_rules.Start;
    m_tills.assign(aPeople.size(), {});
    for (size_t i = 0; i < aPeople.size(); ++i)
        m_tills[i].People = aPeople[i];
}

double Treasury::PriceOf(uint8_t aSide, const BattleSide::Mix& acMix) const noexcept
{
    return m_rules.Fighter / 24. * WarMix::Price(aSide, WarMix::IsEmpty(acMix) ? WarMix::Usual(aSide) : acMix, GearOf(aSide));
}

double Treasury::PriceOf(uint8_t aSide) const noexcept
{
    return PriceOf(aSide, {});
}

double Treasury::TaxOf(size_t aCity, bool aIsTaken) const noexcept
{
    const Till& till = m_tills[aCity];
    const double cShare = !aIsTaken ? 1. : till.Since < m_rules.NewFor ? m_rules.New : m_rules.Taken;
    return (till.People - std::min(till.People, till.Away)) * (1. - till.Refuse) * m_rules.PerHead * cShare / 24.;
}

std::vector<uint8_t> Treasury::Pass(double aHours) noexcept
{
    std::vector<uint8_t> done;
    for (Till& till : m_tills)
        till.Since += aHours;
    for (uint8_t side = 0; side < m_purses.size(); ++side)
    {
        Purse& purse = m_purses[side];
        if (purse.Work <= 0.)
            continue;
        purse.Work -= aHours;
        if (purse.Work > 0.)
            continue;
        purse.Work = 0.;
        purse.Gear = static_cast<uint8_t>(std::min<size_t>(purse.Gear + 1, m_rules.Steps.size() - 1));
        done.push_back(side);
    }
    return done;
}

void Treasury::Earn(uint8_t aSide, double aHours, double aHere, double aAll, double aLeast, bool aIsAsleep) noexcept
{
    Purse& purse = m_purses[aSide];
    if (aIsAsleep)
    {
        purse.Chest = std::max(purse.Chest, std::min(purse.Chest + aHere * aHours, m_rules.Asleep));
        return;
    }
    purse.Chest += (aHere + std::max(0., aLeast - aAll)) * aHours;
    purse.Chest = std::max(purse.Chest, aLeast * aHours); // however much of it was robbed on the way
}

void Treasury::Save(uint8_t aSide, double aHours) noexcept
{
    Purse& purse = m_purses[aSide];
    if (purse.Work > 0. || purse.Gear + 1u >= m_rules.Steps.size())
        return;
    const double cPart = m_rules.Keeps > 0. ? std::max(0., purse.Chest - m_rules.Keeps) : purse.Chest * (1. - std::exp(-purse.Thrift * aHours / kSaves));
    purse.Forge += cPart;
    purse.Chest -= cPart;
    const Step& next = m_rules.Steps[purse.Gear + 1];
    if (purse.Forge < next.Costs)
        return;
    purse.Forge -= next.Costs;
    purse.Work = std::max(next.Hours, 0.01);
}

double Treasury::Train(uint8_t aSide, double aHours, double aMost) noexcept
{
    Purse& purse = m_purses[aSide];
    const double cPrice = std::max(PriceOf(aSide), 0.01), cNew = std::max(0., std::min({m_rules.Fastest * aHours, purse.Chest / cPrice, aMost}));
    purse.Chest -= cNew * cPrice;
    return cNew;
}

bool Treasury::Buy(uint8_t aSide, double aTimes) noexcept
{
    Purse& purse = m_purses[aSide];
    const double cPrice = m_rules.IsOn ? PriceOf(aSide) * aTimes : 0.;
    if (purse.Chest < cPrice)
        return false;
    purse.Chest -= cPrice;
    return true;
}

double Treasury::RateOf(uint8_t aSide, double aTaxes) const noexcept
{
    return std::min(m_rules.Fastest, std::max(aTaxes, m_rules.Least) / std::max(PriceOf(aSide), 0.01));
}

double Treasury::Loot(size_t aCity, uint8_t aFrom, uint8_t aTo, bool aIsSeat) noexcept
{
    Till& till = m_tills[aCity];
    double found = till.People * m_rules.PerHead / 24. * std::min(m_rules.LootDays * 24., till.Since);
    if (aIsSeat)
    {
        const double cHalf = m_purses[aFrom].Chest * m_rules.SeatShare;
        m_purses[aFrom].Chest -= cHalf;
        found += cHalf;
    }
    till.Gold = 0.;
    till.Since = 0.;
    m_purses[aTo].Chest += found;
    return found;
}

void Treasury::Forget(uint8_t aSide) noexcept
{
    Purse& purse = m_purses[aSide];
    purse.Gear = 0;
    purse.Work = purse.Forge = 0.;
}

std::string Treasury::Write(const std::vector<std::string>& acSides, const std::vector<std::string>& acCities) const noexcept
{
    std::string text = "# purse: the gold of a side, what is laid aside for better gear, which part of it that is, the step of the gear (0 to 3) and in how many hours the next one is done\n"
                       "# till: how many people of a city can pay, which part of them doesn't, the gold that waits for a wagon, and in hours when it was last taken\n";
    for (size_t i = 0; i < m_purses.size(); ++i)
        text += "purse " + acSides[i] + " " + Text(m_purses[i].Chest) + " " + Text(m_purses[i].Forge) + " " + Text(m_purses[i].Thrift) + " " + std::to_string(m_purses[i].Gear) + " " + Text(m_purses[i].Work) + "\n";
    for (size_t i = 0; i < m_tills.size(); ++i)
        text += "till " + acCities[i] + " " + std::to_string(m_tills[i].People) + " " + Text(m_tills[i].Refuse) + " " + Text(m_tills[i].Gold) + " " + Text(std::min(m_tills[i].Since, 1000.)) + "\n";
    return text;
}

bool Treasury::Read(const std::vector<std::string>& acWords, size_t aSide, size_t aCity) noexcept
{
    if (acWords[0] == "purse" && acWords.size() >= 7 && aSide < m_purses.size())
    {
        m_purses[aSide] = {Number(acWords[2]), Number(acWords[3]), Number(acWords[4], 1.), static_cast<uint8_t>(Number(acWords[5], static_cast<double>(m_rules.Steps.size() - 1))), Number(acWords[6], 1000.)};
        return true;
    }
    if (acWords[0] == "till" && acWords.size() >= 6 && aCity < m_tills.size())
    {
        m_tills[aCity] = {static_cast<uint32_t>(Number(acWords[2], 100000.)), 0, Number(acWords[3], 1.), Number(acWords[4]), Number(acWords[5], 1000.)};
        return true;
    }
    return false;
}
