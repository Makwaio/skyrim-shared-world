#include "Captives.h"

#include <Structs/BattleGround.h>
#include <Structs/BattleRoad.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>

namespace
{
constexpr uint32_t kInLargeCity = 20, kElsewhere = 8, kLargeCity = 70; // room for captives, and the people a large one has
constexpr double kNightEnds = 5.;   // o'clock
constexpr size_t kRemembered = 400; // people who were taken once
const char* const kKinds[] = {"person", "trade", "soldier", "elite"};
const char* const kStates[] = {"held", "follows", "walks", "led"};

std::string Text(double aValue) noexcept
{
    return std::to_string(std::llround(aValue * 10.) / 10) + "." + std::to_string(std::llabs(std::llround(aValue * 10.) % 10));
}
} // namespace

Captives::Captive* Captives::Find(const std::string& acKey) noexcept
{
    const auto it = std::find_if(m_all.begin(), m_all.end(), [&](const Captive& acCaptive) { return acCaptive.Key == acKey; });
    return it == m_all.end() ? nullptr : &*it;
}

uint32_t Captives::RoomOf(size_t aPlace) noexcept
{
    return aPlace < BattleGround::All().size() && BattleGround::All()[aPlace].Folk >= kLargeCity ? kInLargeCity : kElsewhere;
}

uint32_t Captives::CountAt(size_t aPlace) const noexcept
{
    return static_cast<uint32_t>(std::count_if(m_all.begin(), m_all.end(), [&](const Captive& acCaptive) { return acCaptive.City == aPlace && (acCaptive.How == State::kHeld || acCaptive.How == State::kLed); }));
}

uint32_t Captives::CountOf(uint8_t aHolder) const noexcept
{
    return static_cast<uint32_t>(std::count_if(m_all.begin(), m_all.end(), [&](const Captive& acCaptive) { return acCaptive.Holder == aHolder && acCaptive.How == State::kHeld; }));
}

uint32_t Captives::CountAway(size_t aCity) const noexcept
{
    return static_cast<uint32_t>(std::count_if(m_all.begin(), m_all.end(), [&](const Captive& acCaptive) { return acCaptive.Home == aCity && acCaptive.Is <= Kind::kTrade; }));
}

double Captives::EarnAt(size_t aPlace) const noexcept
{
    const auto cCount = std::count_if(m_all.begin(), m_all.end(), [&](const Captive& acCaptive) { return acCaptive.City == aPlace && acCaptive.How == State::kHeld && acCaptive.Since >= m_rules.EarnsAfter; });
    return m_rules.PerHead / 24. * static_cast<double>(cCount);
}

bool Captives::Holds(uint8_t aSide, Kind aKind) noexcept
{
    const uint8_t cHolds = BattleSide::All()[aSide].Holds;
    if (aKind == Kind::kPerson)
        return cHolds & BattleSide::kPeople;
    if (aKind == Kind::kTrade)
        return cHolds & (BattleSide::kPeople | BattleSide::kTrades);
    return cHolds & BattleSide::kFighters;
}

bool Captives::MayBeTaken(const Captive& acWho) const noexcept
{
    if (std::any_of(m_all.begin(), m_all.end(), [&](const Captive& acCaptive) { return acCaptive.Key == acWho.Key; }))
        return false;
    if (acWho.Is >= Kind::kSoldier)
        return true;
    if (const auto it = m_takenAt.find(acWho.Key); it != m_takenAt.end() && m_hours - it->second < m_rules.AgainAfter)
        return false;
    return acWho.Home >= BattleGround::All().size() || CountAway(acWho.Home) + 1. <= BattleGround::All()[acWho.Home].Folk * m_rules.MostAway;
}

bool Captives::Take(Captive aWho, bool aIsRuler) noexcept
{
    if (!m_rules.IsOn || !(Holds(aWho.Holder, aWho.Is) || (aIsRuler && BattleSide::All()[aWho.Holder].Holds)) || CountAt(aWho.City) >= RoomOf(aWho.City) || !MayBeTaken(aWho))
        return false;
    aWho.Since = 0.;
    aWho.How = State::kHeld;
    if (aWho.Is <= Kind::kTrade)
    {
        m_takenAt[aWho.Key] = m_hours;
        if (m_takenAt.size() > kRemembered)
            m_takenAt.erase(std::min_element(m_takenAt.begin(), m_takenAt.end(), [](const auto& acA, const auto& acB) { return acA.second < acB.second; }));
    }
    m_all.push_back(std::move(aWho));
    return true;
}

void Captives::Pass(double aHours, double aClock, const std::vector<double>& acGuards, std::mt19937& aRandom) noexcept
{
    m_hours += aHours;
    const bool cIsNight = aClock < kNightEnds && m_hours - m_night > 12.;
    if (cIsNight)
        m_night = m_hours;
    std::uniform_real_distribution<double> luck(0., 1.);
    std::vector<std::pair<std::string, Reason>> gone;
    for (Captive& captive : m_all)
    {
        captive.Since += aHours;
        if (captive.How == State::kWalks)
        {
            captive.Left -= aHours;
            if (captive.Left <= 0.)
                gone.emplace_back(captive.Key, Reason::kIsHome);
        }
        else if (captive.How == State::kHeld && captive.Is <= Kind::kTrade && captive.Since > m_rules.HomeAfter)
            gone.emplace_back(captive.Key, Reason::kIsHome);
        else if (captive.How == State::kHeld && cIsNight)
        {
            const double cWatching = captive.City < acGuards.size() ? acGuards[captive.City] : 1e9, cNeeded = CountAt(captive.City) / m_rules.PerGuard;
            if (luck(aRandom) < m_rules.Flees * (cWatching < 2. * cNeeded ? 2. : 1.))
                gone.emplace_back(captive.Key, Reason::kFled);
        }
    }
    for (const auto& [key, why] : gone)
        Forget(key, why);
}

bool Captives::Follow(const std::string& acKey, const std::string& acPlayer) noexcept
{
    Captive* pCaptive = Find(acKey);
    if (!pCaptive || pCaptive->How == State::kWalks || pCaptive->How == State::kLed)
        return false;
    pCaptive->How = State::kFollows;
    pCaptive->Player = acPlayer;
    return true;
}

bool Captives::Return(const std::string& acKey) noexcept
{
    Captive* pCaptive = Find(acKey);
    if (!pCaptive || pCaptive->How != State::kFollows)
        return false;
    pCaptive->How = State::kHeld;
    pCaptive->Player.clear();
    return true;
}

bool Captives::Lead(const std::string& acKey, size_t aCity) noexcept
{
    Captive* pCaptive = Find(acKey);
    if (!pCaptive || pCaptive->How != State::kHeld || pCaptive->City == aCity || CountAt(aCity) >= RoomOf(aCity))
        return false;
    pCaptive->City = aCity;
    pCaptive->How = State::kLed;
    return true;
}

bool Captives::Arrive(const std::string& acKey) noexcept
{
    Captive* pCaptive = Find(acKey);
    if (!pCaptive || pCaptive->How != State::kLed)
        return false;
    pCaptive->How = State::kHeld;
    pCaptive->Since = 0.; // the first day earns nothing there either
    return true;
}

bool Captives::Free(const std::string& acKey, double aHours) noexcept
{
    Captive* pCaptive = Find(acKey);
    if (!pCaptive || pCaptive->How == State::kWalks)
        return false;
    pCaptive->How = State::kWalks;
    pCaptive->Player.clear();
    pCaptive->Left = std::max(aHours, 0.01);
    return true;
}

bool Captives::Hand(const std::string& acKey, uint8_t aHolder, size_t aCity) noexcept
{
    Captive* pCaptive = Find(acKey);
    if (!pCaptive || pCaptive->How == State::kWalks || pCaptive->How == State::kLed || !Holds(aHolder, pCaptive->Is) || CountAt(aCity) - (pCaptive->City == aCity && pCaptive->How == State::kHeld) >= RoomOf(aCity))
        return false;
    pCaptive->Holder = aHolder;
    pCaptive->City = aCity;
    pCaptive->How = State::kHeld;
    pCaptive->Player.clear();
    pCaptive->Since = 0.; // the first day earns nothing there either
    return true;
}

bool Captives::Forget(const std::string& acKey, Reason aWhy) noexcept
{
    const auto it = std::find_if(m_all.begin(), m_all.end(), [&](const Captive& acCaptive) { return acCaptive.Key == acKey; });
    if (it == m_all.end())
        return false;
    m_released.push_back({std::move(*it), aWhy});
    m_all.erase(it);
    return true;
}

void Captives::Add(Captive aWho, const std::string& acKind, const std::string& acState) noexcept
{
    const auto cKind = std::find(std::begin(kKinds), std::end(kKinds), acKind), cState = std::find(std::begin(kStates), std::end(kStates), acState);
    if (cKind == std::end(kKinds) || cState == std::end(kStates) || Find(aWho.Key))
        return;
    aWho.Is = static_cast<Kind>(cKind - std::begin(kKinds));
    aWho.How = static_cast<State>(cState - std::begin(kStates));
    m_all.push_back(std::move(aWho));
}

void Captives::Remember(const std::string& acKey, std::optional<double> aHour) noexcept
{
    if (aHour)
        m_takenAt[acKey] = *aHour;
    else
        m_last = std::max(m_last, static_cast<uint32_t>(std::strtoul(acKey.c_str(), nullptr, 10)));
}

std::string Captives::Write(const std::vector<std::string>& acSides, const std::vector<std::string>& acPlaces) const noexcept
{
    std::string text = "# captive: who, what they are, whose they are, who holds them, where, where they're from, for how many hours, how it is, hours until they're home, and which player they follow\n"
                       "# taken: how many without a name there were, and people who were taken once, with the hour\n";
    const auto cPlace = [&](size_t aPlace) { return aPlace < acPlaces.size() ? acPlaces[aPlace] : std::string("-"); };
    for (const Captive& captive : m_all)
        text += "captive " + captive.Key + " " + kKinds[static_cast<size_t>(captive.Is)] + " " + acSides[captive.Side] + " " + acSides[captive.Holder] + " " + cPlace(captive.City) + " " + cPlace(captive.Home) + " " + Text(captive.Since) + " " + kStates[static_cast<size_t>(captive.How)] + " " + Text(std::max(captive.Left, 0.)) +
                (captive.Player.empty() ? "" : " " + captive.Player) + "\n";
    text += "taken " + std::to_string(m_last) + "\n";
    for (const auto& [key, hour] : m_takenAt)
    {
        if (m_hours - hour < m_rules.AgainAfter)
            text += "taken " + key + " " + Text(hour) + "\n";
    }
    return text;
}
