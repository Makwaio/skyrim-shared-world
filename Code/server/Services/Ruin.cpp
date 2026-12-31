#include <Services/Ruin.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace
{
constexpr double kFrameAt = .35; // of its health, the walls stand again and the roof gets its beams
constexpr double kFallsBack = .2;
} // namespace

Ruin::Ruin(uint32_t aSeed) noexcept
    : m_kept(Building::All().size())
    , m_barracks(Building::All().size())
    , m_random(aSeed * 0x9E3779B97F4A7C15ull + 0x1234567ull)
{
}

double Ruin::Random() noexcept
{
    m_random ^= m_random << 13;
    m_random ^= m_random >> 7;
    m_random ^= m_random << 17;
    return static_cast<double>(m_random >> 11) / 9007199254740992.;
}

void Ruin::SetKept(size_t aBuilding, bool aIsKept) noexcept
{
    if (aBuilding < m_kept.size())
        m_kept[aBuilding] = aIsKept;
}

bool Ruin::IsKept(size_t aBuilding) const noexcept
{
    return aBuilding < m_kept.size() && m_kept[aBuilding];
}

void Ruin::SetBarracks(size_t aBuilding) noexcept
{
    if (aBuilding < m_barracks.size())
        m_barracks[aBuilding] = true;
}

double Ruin::GetHold(size_t aBuilding) const noexcept
{
    const auto& building = Building::All()[aBuilding];
    const double cHold = building.Is == Building::kWall ? m_rules.Wall : building.Is == Building::kMill ? m_rules.Mill : building.Is == Building::kProp ? m_rules.Prop : m_rules.House;
    return (m_barracks[aBuilding] ? cHold * m_rules.Barracks : cHold) * building.Tough;
}

const Ruin::State& Ruin::Of(size_t aBuilding) const noexcept
{
    static const State s_whole;
    const auto it = m_states.find(aBuilding);
    return it == m_states.end() ? s_whole : it->second;
}

void Ruin::Change(size_t aBuilding) noexcept
{
    if (std::find(m_changed.begin(), m_changed.end(), aBuilding) == m_changed.end())
        m_changed.push_back(aBuilding);
}

// aPart of its health is gone
void Ruin::Hurt(size_t aBuilding, State& aState, double aPart, uint8_t aSide) noexcept
{
    if (aSide != 255)
        aState.By = aSide;
    if (aState.Is == Building::kRuin)
    {
        aState.Health = std::max(0., aState.Health - aPart);
        return;
    }
    // Homes and places a quest needs stay up
    aState.Health = std::max(aState.Health - aPart, m_kept[aBuilding] ? std::min(aState.Health, m_rules.Keeps) : 0.);
    if (aState.Health <= 0. || (aState.Is == Building::kFrame && aState.Health < kFallsBack))
    {
        aState.Is = Building::kRuin;
        aState.Health = 0.;
        m_events.push_back({aBuilding, What::kFell, aState.By});
        Change(aBuilding);
    }
    else if (aState.Is == Building::kWhole && aState.Health < m_rules.Burnt)
    {
        aState.Is = Building::kHole;
        m_events.push_back({aBuilding, What::kDamaged, aState.By});
        Change(aBuilding);
    }
}

void Ruin::Hit(size_t aBuilding, double aDamage, bool aIsFire, uint8_t aSide) noexcept
{
    if (!m_rules.IsOn || aBuilding >= m_kept.size() || !(aDamage > 0.))
        return;
    auto [it, cNew] = m_states.try_emplace(aBuilding);
    auto& state = it->second;
    if (cNew)
        state.Fuel = Building::All()[aBuilding].Burns;
    state.Since = 0.;
    if (aIsFire && state.Fire <= 0. && state.Is != Building::kRuin && (state.Heat += aDamage) >= m_rules.Catches)
        Kindle(aBuilding, .1, aSide);
    // Flames alone don't bring stones down, they burn what burns
    Hurt(aBuilding, state, aDamage * (aIsFire ? .25 : 1.) / GetHold(aBuilding), aSide);
}

int Ruin::Trample(size_t aPlace, float aX, float aY, float aZ, uint8_t aSide) noexcept
{
    int count = 0;
    for (const auto& building : Building::Of(aPlace))
    {
        // A ram is 260 wide: what it touches with any side of it
        if (building.Is != Building::kProp || building.DistanceTo(aX, aY) > 150.f || std::abs(static_cast<float>(building.At.Z) - aZ) > 300.f || Of(building.GetIndex()).Is == Building::kRuin)
            continue;
        Hit(building.GetIndex(), 1e6, false, aSide);
        ++count;
    }
    return count;
}

size_t Ruin::HitAt(size_t aPlace, float aX, float aY, float aZ, double aDamage, bool aIsFire, uint8_t aSide) noexcept
{
    const auto cAll = Building::All();
    size_t best = cAll.size();
    float closest = 90.f; // a blow lands in front of it
    for (const auto& building : Building::Of(aPlace))
    {
        if (!building.Holds(aX, aY, aZ, closest))
            continue;
        const float cAway = building.DistanceTo(aX, aY);
        if (best == cAll.size() || cAway < closest)
        {
            best = building.GetIndex();
            closest = std::max(cAway, 1.f);
        }
    }
    if (best < cAll.size())
        Hit(best, aDamage, aIsFire, aSide);
    return best;
}

void Ruin::Kindle(size_t aBuilding, double aFire, uint8_t aSide) noexcept
{
    if (!m_rules.IsOn || aBuilding >= m_kept.size())
        return;
    auto [it, cNew] = m_states.try_emplace(aBuilding);
    auto& state = it->second;
    if (cNew)
        state.Fuel = Building::All()[aBuilding].Burns;
    if (state.Fuel <= .02 || state.Is == Building::kRuin)
        return;
    const bool cBurned = state.Fire > 0.;
    state.Fire = std::max(state.Fire, std::clamp(aFire, .05, 1.));
    state.Heat = 0.;
    state.Since = 0.;
    if (aSide != 255)
        state.By = aSide;
    if (!cBurned)
        m_events.push_back({aBuilding, What::kBurns, state.By});
    Change(aBuilding);
}

void Ruin::Douse(size_t aBuilding, double aDamage) noexcept
{
    const auto it = m_states.find(aBuilding);
    if (it == m_states.end())
        return;
    auto& state = it->second;
    state.Heat = 0.;
    if (state.Fire <= 0.)
        return;
    const uint8_t cBefore = state.GetFire();
    // A strong spell takes a tenth of it
    if ((state.Fire -= aDamage / 500.) <= 0.)
    {
        state.Fire = 0.;
        state.Smoke = m_rules.Smokes;
        m_events.push_back({aBuilding, What::kOut, state.By});
    }
    if (state.GetFire() != cBefore)
        Change(aBuilding);
}

void Ruin::Set(size_t aBuilding, Look aLook) noexcept
{
    if (aBuilding >= m_kept.size())
        return;
    m_states.erase(aBuilding);
    Change(aBuilding);
    if (aLook == Building::kWhole)
        return;
    State state;
    state.Is = aLook;
    state.Health = aLook == Building::kRuin ? 0. : aLook == Building::kHole ? .5 : kFrameAt;
    state.Fuel = .2;
    state.Since = 0.;
    state.Smoke = aLook == Building::kFrame ? 0. : m_rules.Smokes;
    m_states[aBuilding] = state;
    m_events.push_back({aBuilding, aLook == Building::kRuin ? What::kFell : aLook == Building::kHole ? What::kDamaged : What::kRises, 255});
}

void Ruin::Storm(size_t aPlace, double aHow, uint8_t aSide) noexcept
{
    if (!m_rules.IsOn)
        return;
    for (const auto& building : Building::Of(aPlace))
    {
        const double cLuck = Random();
        if (cLuck > aHow)
            continue;
        const size_t cIndex = building.GetIndex();
        // The first ones worst: a few ruins, more with a burnt roof
        const double cHow = cLuck < aHow * .35 ? 1.1 : .5 + .25 * Random();
        Hit(cIndex, .001, false, aSide);
        auto& state = m_states[cIndex];
        Hurt(cIndex, state, cHow, aSide);
        state.Fuel = std::min(state.Fuel, .2);
        state.Smoke = m_rules.Smokes;
    }
}

void Ruin::Work(size_t aBuilding, double aSeconds, double aHands, bool aHasGold) noexcept
{
    const auto it = m_states.find(aBuilding);
    if (it == m_states.end() || aHands <= 0.)
        return;
    auto& state = it->second;
    if (state.Fire > 0.)
    {
        const uint8_t cBefore = state.GetFire();
        state.Fire -= m_rules.Bucket * aHands * aSeconds;
        if (state.Fire <= 0.)
        {
            state.Fire = 0.;
            state.Smoke = m_rules.Smokes;
            m_events.push_back({aBuilding, What::kOut, state.By});
        }
        if (state.GetFire() != cBefore)
            Change(aBuilding);
        return;
    }
    const auto& building = Building::All()[aBuilding];
    if (state.Since < m_rules.Quiet)
        return;
    if (!state.IsWorkedOn())
        Change(aBuilding);
    state.Worked = 0.;
    const double cNeeds = (building.Is == Building::kWall ? m_rules.WallWork : building.Is == Building::kProp ? m_rules.Work * .08 : m_rules.Work) * (m_barracks[aBuilding] ? .7 : 1.) * // they hurry with those
                          std::clamp(static_cast<double>(building.Tough), .1, 2.);
    const double cDone = std::min(aSeconds * aHands * (aHasGold ? 1. : m_rules.NoGold) / cNeeds, 1. - state.Health);
    state.Health += cDone;
    if (aHasGold)
        m_bills[building.Place] += cDone * GetHold(aBuilding) / m_rules.HealthPerGold;
    if (state.Is == Building::kRuin && state.Health >= kFrameAt)
    {
        state.Is = Building::kFrame;
        m_events.push_back({aBuilding, What::kRises, state.By});
        Change(aBuilding);
    }
    if (state.Health >= 1. - 1e-6)
    {
        if (state.Is != Building::kWhole)
            m_events.push_back({aBuilding, What::kWhole, state.By});
        m_states.erase(it);
        Change(aBuilding);
    }
}

std::vector<size_t> Ruin::NextAt(size_t aPlace) const noexcept
{
    std::vector<std::pair<double, size_t>> all;
    const auto cAll = Building::Of(aPlace);
    if (cAll.empty())
        return {};
    const size_t cFrom = cAll.front().GetIndex();
    for (auto it = m_states.lower_bound(cFrom); it != m_states.end() && it->first < cFrom + cAll.size(); ++it)
    {
        const auto& [building, state] = *it;
        double rank = state.Fire > 0. ? state.Fire - 10. : m_barracks[building] ? -5. : Building::All()[building].Is == Building::kWall && state.Is == Building::kRuin ? -4. : 0.;
        // A fence can wait
        if (state.Fire <= 0. && Building::All()[building].Tough < .2f)
            rank += 1.;
        // What was begun gets finished, then what needs least
        if (state.Fire <= 0.)
            rank += (state.IsWorkedOn() ? -1. : 0.) - state.Health;
        all.emplace_back(rank, building);
    }
    std::sort(all.begin(), all.end());
    std::vector<size_t> out;
    for (const auto& entry : all)
        out.push_back(entry.second);
    return out;
}

void Ruin::Tick(double aSeconds, const std::function<Here(size_t aPlace)>& acHere) noexcept
{
    if (!m_rules.IsOn || m_states.empty())
        return;
    const auto cAll = Building::All();
    std::map<size_t, Here> places;
    for (const auto& entry : m_states)
        if (const size_t cPlace = cAll[entry.first].Place; !places.contains(cPlace))
            places.emplace(cPlace, acHere(cPlace));

    std::vector<std::pair<size_t, uint8_t>> kindled;
    for (auto it = m_states.begin(); it != m_states.end();)
    {
        const size_t cIndex = it->first;
        auto& state = it->second;
        const auto& building = cAll[cIndex];
        const double cRain = places[building.Place].Rain;
        state.Since += aSeconds;
        const bool cWorked = state.IsWorkedOn();
        state.Worked += aSeconds;
        if (cWorked && !state.IsWorkedOn())
            Change(cIndex);
        state.Heat = std::max(0., state.Heat - aSeconds * m_rules.Catches / 30.);

        if (state.Fire > 0.)
        {
            const uint8_t cBefore = state.GetFire();
            state.Since = 0.;
            if (state.Is == Building::kRuin || state.Fuel <= 0.)
                state.Fire -= aSeconds / 150.;
            else
                state.Fire = std::min(1., state.Fire + aSeconds / m_rules.Grows * (1. - 1.6 * cRain));
            const double cBurnt = std::min(state.Fuel, state.Fire * aSeconds / m_rules.Eats);
            if (state.Fire > 0. && state.Is != Building::kRuin)
            {
                state.Fuel -= cBurnt;
                Hurt(cIndex, state, cBurnt * 1.02, 255);
            }
            if (state.Fire <= 0.)
            {
                state.Fire = 0.;
                state.Smoke = m_rules.Smokes;
                m_events.push_back({cIndex, What::kOut, state.By});
            }
            if (state.GetFire() != cBefore)
                Change(cIndex);
            // Sparks
            if (state.Fire > .5)
                for (const auto& other : Building::Of(building.Place))
                {
                    const size_t cOther = other.GetIndex();
                    if (cOther == cIndex || Of(cOther).Fire > 0. || Of(cOther).Is == Building::kRuin)
                        continue;
                    const auto cAt = other.GetMiddle(), cMine = building.GetMiddle();
                    const double cGap = std::max(0.f, std::min(building.DistanceTo(static_cast<float>(cAt.X), static_cast<float>(cAt.Y)) - other.Reach * .6f, other.DistanceTo(static_cast<float>(cMine.X), static_cast<float>(cMine.Y)) - building.Reach * .6f));
                    if (cGap < m_rules.Jumps && Random() < m_rules.Jumping * aSeconds * state.Fire * other.Burns * (1. - cGap / m_rules.Jumps) * (1. - cRain))
                        kindled.emplace_back(cOther, state.By);
                }
        }
        else if (state.Smoke > 0. && (state.Smoke -= aSeconds) <= 0.)
        {
            state.Smoke = 0.;
            Change(cIndex);
        }
        // A scratch heals by itself
        if (state.Is == Building::kWhole && state.Fire <= 0. && state.Since > m_rules.Quiet)
            state.Health = std::min(1., state.Health + aSeconds / 900.);
        if (state.Is == Building::kWhole && state.Fire <= 0. && state.Health >= 1. && state.Smoke <= 0. && state.Heat <= 0.)
        {
            Change(cIndex);
            it = m_states.erase(it);
        }
        else
            ++it;
    }
    for (const auto& [building, side] : kindled)
        Kindle(building, .1, side);

    for (const auto& [place, here] : places)
    {
        double hands = std::max(here.Hands, here.IsFight ? 0. : m_rules.Alone);
        uint32_t sites = 0;
        // Where much is down and many help, they work at more of it at once
        const uint32_t cSites = std::max(m_rules.Sites, std::min(static_cast<uint32_t>(hands / 3.), 8u));
        for (const size_t cBuilding : NextAt(place))
        {
            const auto& state = Of(cBuilding);
            const bool cBurns = state.Fire > 0.;
            // In a fight nobody fetches water or a hammer
            if (here.IsFight || sites >= cSites || hands <= 0. || (!cBurns && state.Is == Building::kWhole))
                continue;
            if (!cBurns && state.Since < m_rules.Quiet)
                continue;
            const double cHere = std::min(hands, static_cast<double>(std::max<size_t>(cAll[cBuilding].Hands.size(), 2)));
            Work(cBuilding, aSeconds, cHere, here.HasGold);
            hands -= cHere;
            ++sites;
        }
    }
}

std::vector<Ruin::Event> Ruin::TakeEvents() noexcept
{
    return std::exchange(m_events, {});
}

std::vector<size_t> Ruin::TakeChanged() noexcept
{
    return std::exchange(m_changed, {});
}

double Ruin::TakeBill(size_t aPlace) noexcept
{
    const auto it = m_bills.find(aPlace);
    if (it == m_bills.end())
        return 0.;
    // Whole coins, the rest is for the next time
    const double cBill = std::floor(it->second);
    it->second -= cBill;
    return cBill;
}

std::vector<Ruin::Gap> Ruin::GapsOf(size_t aPlace) const noexcept
{
    std::vector<Gap> out;
    for (const auto& building : Building::Of(aPlace))
        if (building.Is == Building::kWall && Of(building.GetIndex()).Is == Building::kRuin)
            out.push_back({building.GetIndex(), building.GetMiddle(), building.Turn, static_cast<float>(building.High.X - building.Low.X) * building.Scale * .7f});
    return out;
}

bool Ruin::IsUsable(size_t aBuilding) const noexcept
{
    if (aBuilding >= m_kept.size())
        return true;
    const auto& state = Of(aBuilding);
    return state.Is != Building::kRuin && state.Is != Building::kFrame && state.GetFire() < 2;
}

size_t Ruin::DoorAt(size_t aPlace, float aX, float aY) noexcept
{
    size_t best = Building::All().size();
    float closest = 250.f;
    for (const auto& building : Building::Of(aPlace))
        if (const float cAway = building.DistanceTo(aX, aY); building.Is != Building::kWall && cAway < closest)
        {
            closest = cAway;
            best = building.GetIndex();
        }
    return best;
}

std::string Ruin::Write() const
{
    std::string out;
    char line[160];
    for (const auto& [index, state] : m_states)
    {
        const auto& building = Building::All()[index];
        std::snprintf(line, sizeof(line), "%u %u %u %.4f %.3f %.3f %.0f %.0f %u\n", static_cast<unsigned>(building.Place), static_cast<unsigned>(building.Number), static_cast<unsigned>(state.Is), state.Health, state.Fire, state.Fuel, state.Smoke, std::min(state.Since, 1e6), static_cast<unsigned>(state.By));
        out += line;
    }
    return out;
}

void Ruin::Read(std::string_view aText) noexcept
{
    m_states.clear();
    while (!aText.empty())
    {
        const size_t cEnd = aText.find('\n');
        const std::string cLine(aText.substr(0, cEnd));
        aText.remove_prefix(cEnd == std::string_view::npos ? aText.size() : cEnd + 1);
        unsigned place{}, number{}, look{}, by{255};
        State state;
        if (std::sscanf(cLine.c_str(), "%u %u %u %lf %lf %lf %lf %lf %u", &place, &number, &look, &state.Health, &state.Fire, &state.Fuel, &state.Smoke, &state.Since, &by) < 8)
            continue;
        const auto* pBuilding = Building::Find(place, number);
        if (!pBuilding || (look != Building::kWhole && look != Building::kHole && look != Building::kRuin && look != Building::kFrame) || !std::isfinite(state.Health) || !std::isfinite(state.Fire) || !std::isfinite(state.Fuel) || !std::isfinite(state.Smoke) || !std::isfinite(state.Since))
            continue;
        state.Is = static_cast<Look>(look);
        state.Health = std::clamp(state.Health, 0., 1.);
        state.Fire = std::clamp(state.Fire, 0., 1.);
        state.Fuel = std::clamp(state.Fuel, 0., 1.);
        state.By = static_cast<uint8_t>(by);
        m_states[pBuilding->GetIndex()] = state;
    }
    m_changed.clear();
    for (const auto& entry : m_states)
        m_changed.push_back(entry.first);
}
