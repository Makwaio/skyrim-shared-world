#include "War.h"
#include "CaptiveGround.h"
#include "Census.h"

#include <algorithm>
#include <cmath>
#include <sstream>

// The gates of War's places, the bell, and the siege camps outside the cities where rams are made (29/12 22:12, 30/12 00:33 to
// 00:40). How a gate breaks and mends is in Gates.h, here is only what the war has to do with it
namespace
{
constexpr std::array<uint32_t, 2> kEngineGold{300, 500};
constexpr std::array<double, 2> kEngineTime{300., 600.}; // seconds until one is done
constexpr std::array<uint32_t, 2> kEnginesReady{2, 1};   // that wait at a camp at most
constexpr std::array<const char*, 2> kEngineName{"battering ram", "trebuchet"};
constexpr double kRich = 1.6;        // times the price a leader has in his chest before he has one made
constexpr double kThinks = 60.;      // seconds between two looks of the leaders at their camps
constexpr double kRamSpeed = 85.;    // on the last bit of the way, where nobody watches
constexpr double kFarCamp = 250000.; // from no further than that a ram joins them
constexpr double kNobody = 1e9;
constexpr uint32_t kLargeArmy = 120;
constexpr uint32_t kForTrebuchet = 80; // men in an army that takes one along
constexpr double kSetsUp = 30., kBetweenStones = 20.; // seconds: until the first stone, and from one to the next
constexpr double kTrebuchetHolds = 1200.;             // damage
} // namespace

uint32_t War::EngineGold(Engine aEngine) noexcept
{
    return kEngineGold[static_cast<size_t>(aEngine) % kEngineGold.size()];
}

std::optional<War::Gate> War::GateOf(size_t aPlace) const noexcept
{
    if (!m_gates.Has(aPlace))
        return std::nullopt;
    Gate all{};
    all.Is = m_gates.IsShut(aPlace) ? Gate::State::kShut : Gate::State::kOpen;
    float broken = 1.f;
    bool isAnyWhole = false;
    for (const GatePiece& acPiece : GatesAt(aPlace))
    {
        ++all.Count;
        if (acPiece.Is == Gate::State::kBroken)
        {
            all.Is = Gate::State::kBroken;
            broken = std::min(broken, acPiece.Health);
            continue;
        }
        isAnyWhole = true;
        all.Health = std::min(all.Health, acPiece.Health);
    }
    if (!isAnyWhole)
        all.Health = broken;
    all.Rings = m_gates.At(aPlace).Rings > 0.;
    for (const Gates::Ram& ram : m_gates.GetRams())
        all.Rams += ram.Is != Gates::Ram::Doing::kWreck && CityGate::All()[ram.Gate].Place == aPlace;
    for (const Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege)
            continue;
        all.Rams += army.Engines[0];
        all.Trebuchets += army.Engines[1];
    }
    return all;
}

std::vector<War::GatePiece> War::GatesAt(size_t aPlace) const noexcept
{
    std::vector<GatePiece> pieces;
    for (const CityGate& acGate : CityGate::Of(aPlace))
    {
        const Gates::Gate& gate = m_gates.Of(acGate.GetIndex());
        if (gate.IsThere)
            pieces.push_back({acGate.Number, static_cast<Gate::State>(gate.Is), static_cast<float>(gate.Health), acGate.At});
    }
    return pieces;
}

bool War::MendGate(size_t aPlace, size_t aNumber, double aPart) noexcept
{
    const auto cGates = CityGate::Of(aPlace);
    if (aNumber >= cGates.size() || !m_gates.Of(cGates[aNumber].GetIndex()).IsThere)
        return false;
    m_gates.Mend(cGates[aNumber].GetIndex(), aPart);
    return m_gates.Of(cGates[aNumber].GetIndex()).Health < 1.;
}

bool War::SetGates(size_t aPlace, bool aIsShut, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    if (!m_gates.Has(aPlace))
        aWhyNot = "there are no gates";
    else if (!(aIsShut ? m_gates.Shut(aPlace, Gates::Whose::kLeader) : m_gates.Open(aPlace)))
        aWhyNot = "the gates are broken";
    else
        m_news.push_back("the gates of " + std::string(NameOf(aPlace)) + " are " + (aIsShut ? "shut" : "opened") + " by order of " + (acPlayer.empty() ? "its leader" : acPlayer));
    return aWhyNot.empty();
}

bool War::RingRetreat(size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cHolder = HolderOf(aPlace);
    if (!cHolder)
        aWhyNot = "nobody holds that place";
    else if (m_gates.At(aPlace).Rings > 0.)
        aWhyNot = "the bell rings already";
    if (!aWhyNot.empty())
        return false;
    m_gates.Ring(aPlace);
    m_news.push_back("the bell of " + std::string(NameOf(aPlace)) + " rings by order of " + (acPlayer.empty() ? "its leader" : acPlayer));
    return true;
}

// ---- Siege camps -----------------------------------------------------------------------------------------------------------

namespace
{
constexpr size_t kNewCity = 80; // Birchwater: a city without a camp of its own outside
constexpr std::array<size_t, 18> kWorkshopTowns{117, 57, 58, 59, 60, 61, 62, 63, 64, 69, 70, 71, 72, 76, 78, 79, 81, 82}; // the large towns
} // namespace

bool War::MakesEngine(size_t aPlace, Engine aEngine) const noexcept
{
    if (const CityGate::Camp* pOwn = CityGate::CampOf(aPlace); (pOwn && !pOwn->IsShop) || aPlace == kNewCity)
        return true;
    if (aEngine != Engine::kRam || aPlace >= BattleRoad::kPlaces)
        return false;
    if (std::find(kWorkshopTowns.begin(), kWorkshopTowns.end(), aPlace) != kWorkshopTowns.end())
        return true;
    const auto cHolder = HolderOf(aPlace);
    return cHolder && BattleSide::All()[*cHolder].Camp == aPlace;
}

std::vector<size_t> War::WorkshopsOf(uint8_t aSide) const noexcept
{
    std::vector<size_t> places;
    const size_t cHome = BattleSide::All()[aSide].Camp;
    if (HolderOf(cHome) == aSide && MakesEngine(cHome, Engine::kRam))
        places.push_back(cHome);
    for (const size_t cPlace : kWorkshopTowns)
    {
        if (cPlace != cHome && HolderOf(cPlace) == aSide)
            places.push_back(cPlace);
    }
    return places;
}

std::optional<War::SiegeCamp> War::SiegeCampAt(size_t aPlace) const noexcept
{
    const CityGate::Camp* pCamp = CityGate::CampOf(aPlace);
    const auto it = m_siegeCamps.find(aPlace);
    // Elsewhere only while there's a workshop or something still waits
    const bool cHasSome = it != m_siegeCamps.end() && (it->second.Ready[0] || it->second.Ready[1] || it->second.Builds);
    if (!cHasSome && !MakesEngine(aPlace, Engine::kRam))
        return std::nullopt;
    SiegeCamp camp = it == m_siegeCamps.end() ? SiegeCamp{} : it->second;
    if (pCamp)
        camp.At = pCamp->At;
    return camp;
}

bool War::BuildEngine(size_t aPlace, Engine aEngine, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cEngine = static_cast<size_t>(aEngine);
    const auto cHolder = HolderOf(aPlace);
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (!m_gates.GetRules().HasRams)
        return cNo("battering rams aren't built yet");
    if (!MakesEngine(aPlace, Engine::kRam))
        return cNo("only a city, a large town or your home base has a siege workshop");
    if (cEngine < kEngines && !MakesEngine(aPlace, aEngine))
        return cNo("trebuchets are only built in cities");
    if (cEngine >= kEngines)
        return cNo("nobody knows how to build that yet");
    if (!cHolder)
        return cNo("nobody holds that city");
    if (IsStormed(aPlace))
        return cNo("the enemy stands in the camp");
    SiegeCamp& camp = m_siegeCamps[aPlace];
    if (camp.Builds)
        return cNo("they're still at work on a " + std::string(kEngineName[static_cast<size_t>(*camp.Builds)]));
    if (camp.Ready[cEngine] >= kEnginesReady[cEngine])
        return cNo("there's no room for another " + std::string(kEngineName[cEngine]));
    if (m_treasury.IsOn())
    {
        double& chest = m_treasury.Of(*cHolder).Chest;
        if (acPlayer.empty() ? chest < EngineGold(aEngine) : !CanPay(*cHolder, EngineGold(aEngine)))
            return cNo("that takes " + std::to_string(EngineGold(aEngine)) + " gold, there are " + std::to_string(static_cast<int64_t>(std::max(chest, 0.))) + (acPlayer.empty() ? "" : ". The barracks save up for it now"));
        chest -= EngineGold(aEngine);
    }
    camp.Builds = aEngine;
    camp.Seconds = kEngineTime[cEngine];
    m_news.push_back(std::string("the siege camp of ") + NameOf(aPlace) + " builds a " + kEngineName[cEngine] + (acPlayer.empty() ? "" : " for " + acPlayer));
    return true;
}

// The camp they come from, or the closest one of the same side. Several, when one has too few
std::vector<size_t> War::CampsFor(uint8_t aSide, size_t aFrom) const noexcept
{
    std::vector<std::pair<double, size_t>> camps;
    for (const CityGate::Camp& acCamp : CityGate::Camps())
    {
        const size_t place = acCamp.Place;
        const BattleRoad* pRoad = place == aFrom ? nullptr : BattleRoad::Of(place, aFrom);
        const auto cHolder = HolderOf(place);
        // An ally sells one, but their own come first
        const bool cIsOwn = cHolder == aSide, cIsAlly = !cIsOwn && cHolder && GetRelation(aSide, *cHolder) == Relation::kAlly && (!m_treasury.IsOn() || m_treasury.Of(aSide).Chest >= EngineGold(Engine::kRam));
        if ((cIsOwn || cIsAlly) && m_siegeCamps.count(place) && !IsStormed(place) && (place == aFrom || (pRoad && pRoad->GetLength() < kFarCamp)))
            camps.emplace_back((pRoad ? pRoad->GetLength() : 0.) + (cIsOwn ? 0. : kFarCamp), place);
    }
    // What waits at a town or a home base: their own only
    for (const auto& [place, camp] : m_siegeCamps)
    {
        if (CityGate::CampOf(place) || HolderOf(place) != aSide || IsStormed(place) || (!camp.Ready[0] && !camp.Ready[1]))
            continue;
        const BattleRoad* pRoad = place == aFrom ? nullptr : BattleRoad::Of(place, aFrom);
        if (place == aFrom || (pRoad && pRoad->GetLength() < kFarCamp))
            camps.emplace_back(pRoad ? pRoad->GetLength() : 0., place);
    }
    std::sort(camps.begin(), camps.end());
    std::vector<size_t> places;
    for (const auto& [_, place] : camps)
        places.push_back(place);
    return places;
}

bool War::LacksRam(uint8_t aSide, size_t aFrom, size_t aTo) const noexcept
{
    if (!m_gates.GetRules().HasRams || !m_gates.Has(aTo) || !CityGate::NeedsRam(aTo))
        return false;
    const auto cCamps = CampsFor(aSide, aFrom);
    return std::none_of(cCamps.begin(), cCamps.end(), [&](size_t aCamp) { return m_siegeCamps.at(aCamp).Ready[0] > 0; });
}

bool War::LacksRam(uint8_t aSide, size_t aTo) const noexcept
{
    if (!m_gates.GetRules().HasRams || !m_gates.Has(aTo) || !CityGate::NeedsRam(aTo))
        return false;
    const auto cHomes = HomesOf(aSide, aTo);
    return std::all_of(cHomes.begin(), cHomes.end(), [&](const auto& acHome) { return LacksRam(aSide, acHome.first, aTo); });
}

bool War::AwaitsRam(uint8_t aSide) const noexcept
{
    return std::any_of(m_siegeCamps.begin(), m_siegeCamps.end(), [&](const auto& acCamp) { return acCamp.second.Builds == Engine::kRam && HolderOf(acCamp.first) == aSide; });
}

bool War::OrderRam(uint8_t aSide) noexcept
{
    if (m_played.count(aSide))
        return false;
    for (const CityGate::Camp& acCamp : CityGate::Camps())
    {
        std::string whyNot;
        if (HolderOf(acCamp.Place) == aSide && !IsThreatened(acCamp.Place) && BuildEngine(acCamp.Place, Engine::kRam, "", whyNot))
            return true;
    }
    for (const size_t cPlace : WorkshopsOf(aSide))
    {
        std::string whyNot;
        if (!IsThreatened(cPlace) && BuildEngine(cPlace, Engine::kRam, "", whyNot))
            return true;
    }
    return false;
}

bool War::MayTake(uint8_t aSide, size_t aFrom, size_t aTo, const std::array<uint8_t, 2>& acEngines, std::string& aWhyNot) const noexcept
{
    for (size_t engine = 0; engine < acEngines.size(); ++engine)
    {
        if (!acEngines[engine])
            continue;
        const auto cGates = CityGate::Of(aTo);
        if (engine == 0 && (!m_gates.Has(aTo) || std::none_of(cGates.begin(), cGates.end(), [](const CityGate& acGate) { return acGate.Way.size() > 1; })))
            aWhyNot = "no ram can get to a gate there";
        uint32_t ready = 0;
        for (const size_t cPlace : CampsFor(aSide, aFrom))
            ready += m_siegeCamps.at(cPlace).Ready[engine];
        if (aWhyNot.empty() && engine == 1 && !CityGate::StoneSpotOf(aTo))
            aWhyNot = "there's nothing for a trebuchet to do there";
        if (aWhyNot.empty() && ready < acEngines[engine])
            aWhyNot = ready ? "only " + std::to_string(ready) + " " + kEngineName[engine] + " waits in a siege camp" : std::string("no ") + kEngineName[engine] + " waits in a siege camp close enough";
        if (!aWhyNot.empty())
            return false;
    }
    return true;
}

void War::TakeAlong(Army& aArmy, const std::array<uint8_t, 2>& acEngines) noexcept
{
    for (size_t engine = 0; engine < acEngines.size(); ++engine)
    {
        uint32_t wants = acEngines[engine];
        for (const size_t cPlace : CampsFor(aArmy.Side, aArmy.From))
        {
            uint32_t& ready = m_siegeCamps[cPlace].Ready[engine];
            const uint32_t cTakes = std::min(ready, wants);
            ready -= cTakes;
            wants -= cTakes;
            aArmy.Engines[engine] = static_cast<uint8_t>(aArmy.Engines[engine] + cTakes);
            if (const auto cHolder = HolderOf(cPlace); cTakes && cHolder && cHolder != aArmy.Side && m_treasury.IsOn())
            {
                const double cPays = std::min(std::max(m_treasury.Of(aArmy.Side).Chest, 0.), static_cast<double>(cTakes) * EngineGold(static_cast<Engine>(engine)));
                m_treasury.Of(aArmy.Side).Chest -= cPays;
                m_treasury.Of(*cHolder).Chest += cPays;
            }
            if (cTakes)
                m_news.push_back(std::string("a ") + kEngineName[engine] + " from " + NameOf(cPlace) + " goes with the army number " + std::to_string(aArmy.Id) + " to " + NameOf(aArmy.To));
        }
    }
    m_equipped.insert(aArmy.Id);
}

void War::BringBack(size_t aPlace, size_t aEngine, uint32_t aCount) noexcept
{
    if (!aCount || (!m_siegeCamps.count(aPlace) && !MakesEngine(aPlace, Engine::kRam)))
        return;
    uint32_t& ready = m_siegeCamps[aPlace].Ready[aEngine];
    ready = std::max(ready, std::min(kEnginesReady[aEngine], ready + aCount));
}

// Players are there: from now on everybody sees it roll
void War::BringRams(size_t aPlace) noexcept
{
    if (!m_gates.IsShut(aPlace))
        return;
    for (Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege)
            continue;
        const CityGate* pBefore = GateBefore(army);
        while (army.Engines[0] && m_gates.Bring(aPlace, army.Side, pBefore ? pBefore->Number : -1))
            --army.Engines[0];
    }
}

// What a leader without a player does: has a ram made when he can afford it, and lets an army take it along
void War::RunCamps(double aSeconds) noexcept
{
    if (!m_gates.GetRules().HasRams)
        return;
    for (auto& [place, camp] : m_siegeCamps)
    {
        if (!camp.Builds || (camp.Seconds -= aSeconds) > 0.)
            continue;
        const auto cEngine = static_cast<size_t>(*camp.Builds);
        ++camp.Ready[cEngine];
        camp.Builds.reset();
        camp.Seconds = 0.;
        m_news.push_back(std::string("a ") + kEngineName[cEngine] + " is ready in the siege camp of " + NameOf(place));
    }
    std::set<uint32_t> known;
    for (Army& army : m_armies)
    {
        known.insert(army.Id);
        // Home again with it, or it's theirs who beat them
        if (army.Is > State::kSiege && army.Engines != std::array<uint8_t, 2>{})
        {
            for (size_t engine = 0; engine < army.Engines.size(); ++engine)
                BringBack(army.To, engine, army.Engines[engine]);
            army.Engines = {};
        }
        if (army.Is != State::kMarch || army.Why != Purpose::kAttack || m_played.count(army.Side) || !m_equipped.insert(army.Id).second)
            continue;
        // Two for a large army, the second one goes on when the first is burnt
        std::string whyNot;
        for (uint8_t rams = army.Walk.GetAlive() >= kLargeArmy ? 2 : 1; rams; --rams)
        {
            whyNot.clear();
            if (!MayTake(army.Side, army.From, army.To, {rams, 0}, whyNot))
                continue;
            TakeAlong(army, {rams, 0});
            break;
        }
        whyNot.clear();
        if (army.Walk.GetAlive() >= kForTrebuchet && MayTake(army.Side, army.From, army.To, {0, 1}, whyNot))
            TakeAlong(army, {0, 1});
    }
    std::erase_if(m_equipped, [&](uint32_t aId) { return !known.count(aId); });
    if ((m_campsIn -= aSeconds) > 0.)
        return;
    m_campsIn = kThinks;
    std::set<uint8_t> hasOne;
    for (const auto& [place, camp] : m_siegeCamps)
    {
        if (const auto cHolder = HolderOf(place); cHolder && (camp.Builds || camp.Ready[0]))
            hasOne.insert(*cHolder);
    }
    for (const CityGate::Camp& acCamp : CityGate::Camps())
    {
        const size_t place = acCamp.Place;
        const auto cHolder = HolderOf(place);
        if (!cHolder || m_played.count(*cHolder) || hasOne.count(*cHolder) || IsThreatened(place) || BattleSide::All()[*cHolder].Decides || !m_camps[*cHolder].IsAwake || (m_treasury.IsOn() && m_treasury.Of(*cHolder).Chest < kRich * EngineGold(Engine::kRam)))
            continue;
        std::string whyNot;
        if (BuildEngine(place, Engine::kRam, "", whyNot))
            hasOne.insert(*cHolder);
    }
    // A side without a city has its ram built at home or in a large town
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (m_played.count(side) || hasOne.count(side) || CountCities(side) || BattleSide::All()[side].Decides || !m_camps[side].IsAwake ||
            (m_treasury.IsOn() && m_treasury.Of(side).Chest < kRich * EngineGold(Engine::kRam)))
            continue;
        for (const size_t cPlace : WorkshopsOf(side))
        {
            std::string whyNot;
            if (IsThreatened(cPlace) || !BuildEngine(cPlace, Engine::kRam, "", whyNot))
                continue;
            hasOne.insert(side);
            break;
        }
    }
    // A trebuchet too, for whoever has a ram and gold to spare
    std::set<uint8_t> hasStones;
    for (const auto& [place, camp] : m_siegeCamps)
    {
        if (const auto cHolder = HolderOf(place); cHolder && (camp.Builds == Engine::kTrebuchet || camp.Ready[1]))
            hasStones.insert(*cHolder);
    }
    for (const CityGate::Camp& acCamp : CityGate::Camps())
    {
        const size_t place = acCamp.Place;
        const auto cHolder = HolderOf(place);
        if (!cHolder || m_played.count(*cHolder) || !hasOne.count(*cHolder) || hasStones.count(*cHolder) || IsThreatened(place) || BattleSide::All()[*cHolder].Decides || !m_camps[*cHolder].IsAwake || (m_treasury.IsOn() && m_treasury.Of(*cHolder).Chest < 1.2 * EngineGold(Engine::kTrebuchet)))
            continue;
        std::string whyNot;
        if (BuildEngine(place, Engine::kTrebuchet, "", whyNot))
            hasStones.insert(*cHolder);
    }
}

// An army that besieges a place has its trebuchet set up outside, and it throws whether anybody watches or not
void War::RunTrebuchets(double aSeconds) noexcept
{
    std::set<uint32_t> up;
    for (const Army& army : m_armies)
    {
        if (!army.Engines[1] || army.Is != State::kSiege || !CityGate::StoneSpotOf(army.To))
            continue;
        up.insert(army.Id);
        const auto [it, cIsNew] = m_trebuchets.try_emplace(army.Id, Trebuchet{army.Id, army.To, army.Side, 1., 0, kSetsUp});
        Trebuchet& one = it->second;
        if (cIsNew)
            m_news.push_back(std::string(BattleSide::All()[army.Side].cpName) + " set up a trebuchet outside " + NameOf(army.To));
        if ((one.Next -= aSeconds) > 0.)
            continue;
        one.Next = kBetweenStones;
        ++one.Stones;
        m_stones.push_back({army.Id, army.To, army.Side});
    }
    std::erase_if(m_trebuchets, [&](const auto& acOne) { return !up.count(acOne.first); });
}

void War::StrikeTrebuchet(uint32_t aArmy, double aDamage) noexcept
{
    const auto it = m_trebuchets.find(aArmy);
    if (it == m_trebuchets.end() || !(aDamage > 0.) || (it->second.Health -= aDamage / kTrebuchetHolds) > 0.)
        return;
    m_news.push_back(std::string("a trebuchet of the ") + BattleSide::All()[it->second.Side].cpName + " is destroyed outside " + NameOf(it->second.Place));
    if (Army* pArmy = Find(aArmy); pArmy && pArmy->Engines[1])
        --pArmy->Engines[1];
    m_trebuchets.erase(it);
}

bool War::TellFolk(uint8_t aSide, size_t aPlace, uint8_t aWhere, std::string& aWhy) noexcept
{
    const auto cPlace = static_cast<uint8_t>(aPlace);
    const auto it = m_folkOrders.find(cPlace);
    const bool cIsAway = it != m_folkOrders.end() && it->second.Where < kFolkBack;
    if (aPlace >= BattleRoad::kPlaces || !TownAt(aPlace))
        aWhy = "nobody lives there";
    else if (HolderOf(aPlace) != aSide)
        aWhy = "that place isn't yours";
    else if (aWhere < kFolkBack && (aWhere >= BattleRoad::kPlaces || !TownAt(aWhere) || HolderOf(aWhere) != aSide))
        aWhy = "they only go to another place of yours where people live";
    else if (aWhere == aPlace)
        aWhy = "they live there";
    else if (aWhere < kFolkBack)
    {
        std::set<uint8_t> goes{aWhere};
        for (const auto& [place, order] : m_folkOrders)
        {
            if (order.Where < kFolkBack && place != cPlace)
                goes.insert(order.Where);
        }
        if (goes.size() > 3)
            aWhy = "villagers are on their way to three places already, send some of them back first";
    }
    if (!aWhy.empty())
        return false;
    std::erase_if(m_folkMen, [&](const auto& acMan) { return Census::Souls()[acMan.first].Place == cPlace; });
    if (const auto cBell = m_bells.find(aPlace); cBell != m_bells.end() && aWhere == kFolkBack)
        cBell->second.FolkOut = true; // back to work, bell or not
    if (aWhere == kFolkBack && !cIsAway)
        m_folkOrders.erase(cPlace);
    else
        m_folkOrders[cPlace] = {aWhere, aSide, m_hours, false};
    return true;
}

size_t War::TellMen(uint8_t aSide, const std::vector<uint32_t>& acNumbers, const std::optional<FolkMan>& acOrder, std::string& aWhy) noexcept
{
    constexpr size_t kMostAtOnce = 60, kMostInAll = 240;
    size_t told = 0;
    for (const uint32_t cNumber : acNumbers)
    {
        if (cNumber >= Census::Souls().size() || HolderOf(Census::Souls()[cNumber].Place) != aSide)
        {
            aWhy = "only people who live in a place of yours listen to you";
            continue;
        }
        if (!acOrder)
        {
            m_folkMen.erase(cNumber);
            ++told;
            continue;
        }
        if (told >= kMostAtOnce || (!m_folkMen.count(cNumber) && m_folkMen.size() >= kMostInAll))
        {
            aWhy = "that's too many at once";
            break;
        }
        m_folkMen[cNumber] = *acOrder;
        m_folkMen[cNumber].Side = aSide;
        ++told;
    }
    return told;
}

void War::KeepFolk(double aSeconds) noexcept
{
    constexpr double kGoesFor = 600.; // their game ends it a minute after they are there
    for (auto it = m_folkMen.begin(); it != m_folkMen.end();)
    {
        it->second.Seconds += aSeconds;
        it = HolderOf(Census::Souls()[it->first].Place) != it->second.Side || (it->second.Does == 0 && it->second.Seconds > kGoesFor) ? m_folkMen.erase(it) : std::next(it);
    }
    constexpr double kWayHome = 48.;
    for (auto it = m_folkOrders.begin(); it != m_folkOrders.end();)
    {
        const size_t cPlace = it->first;
        FolkOrder& order = it->second;
        const bool cIsFought = (cPlace < m_cities.size() && m_cities[cPlace].Fight) || std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) {
            return acArmy.To == cPlace && acArmy.Why == Purpose::kAttack && acArmy.Side != order.Side && acArmy.Is == State::kSiege; });
        order.HasFought = order.HasFought || cIsFought;
        const bool cIsLost = HolderOf(cPlace) != order.Side, cIsAway = order.Where < kFolkBack;
        const bool cIsOver = order.Where == kFolkBack ? m_hours - order.Hours > kWayHome : cIsLost || (order.Where == kFolkIn && order.HasFought && !cIsFought) || (cIsAway && HolderOf(order.Where) != order.Side);
        if (!cIsOver)
            ++it;
        else if (cIsAway)
        {
            order.Where = kFolkBack;
            order.Hours = m_hours;
            ++it;
        }
        else
            it = m_folkOrders.erase(it);
    }
}

void War::WatchGates(double aSeconds) noexcept
{
    KeepFolk(aSeconds);
    std::map<size_t, double> comes;
    for (const Army& army : m_armies)
    {
        if (army.Why != Purpose::kAttack || army.Is > State::kSiege || army.For == HolderOf(army.To) || !m_gates.Has(army.To))
            continue;
        double& in = comes.try_emplace(army.To, kNobody).first->second;
        in = std::min(in, army.Is == State::kSiege ? 0. : TimeOf(army));
    }
    size_t last = BattleRoad::kPlaces;
    for (const CityGate& acGate : CityGate::All())
    {
        const size_t cPlace = acGate.Place;
        if (std::exchange(last, cPlace) == cPlace || !m_gates.Has(cPlace))
            continue;
        const auto cComes = comes.find(cPlace);
        const bool cIsFight = IsStormed(cPlace) || m_battled.count(cPlace);
        m_gates.Watch(cPlace, cComes == comes.end() ? kNobody : cComes->second, cIsFight);
        // A ram goes on to the barracks, while they fight for the place and it's still the holder's
        const auto cHouse = cIsFight ? BarracksAt(cPlace) : std::nullopt;
        const auto cFlags = FlagsAt(cPlace);
        const auto cOwns = HolderOf(cPlace);
        const bool cIsLost = cFlags.size() > 1 && std::none_of(cFlags.begin(), cFlags.end() - 1, [&](const auto& acFlag) { return acFlag.Side == cOwns; });
        m_gates.SetHouse(cPlace, cHouse && !cHouse->IsRuined && !cIsLost);
        // Nobody is there to see how they break it: all go for the gate a ram gets to, or the first one
        const CityGate* pGate = &acGate;
        for (const CityGate& acOther : CityGate::Of(cPlace))
        {
            if (acOther.Way.size() > 1 && pGate->Way.size() < 2)
                pGate = &acOther;
        }
        if (!IsStormed(cPlace) || m_battled.count(cPlace) || !m_gates.IsShut(cPlace))
            continue;
        const City* pTown = TownAt(cPlace);
        const double cSince = pTown && pTown->Fight ? pTown->Fight->Since : 0.;
        // Every army goes for the gate it stands at, its rams for the closest one they get to. One way in is enough for all of them
        std::map<const CityGate*, std::pair<double, uint32_t>> at; // men and rams
        double all = 0.;
        for (const Army& army : m_armies)
        {
            if (army.To != cPlace || army.Is != State::kSiege || army.Why != Purpose::kAttack)
                continue;
            const CityGate* pBefore = GateBefore(army);
            pBefore = pBefore ? pBefore : pGate;
            const double cMen = std::max(1., static_cast<double>(army.Walk.IsOn() ? army.Walk.GetAlive() : 1u));
            at[pBefore].first += cMen;
            all += cMen;
            if (!army.Engines[0])
                continue;
            const CityGate* pRammed = pGate;
            for (const CityGate& acOther : CityGate::Of(cPlace))
            {
                const auto cOff = [&](const CityGate& acGate) { return std::hypot(acGate.At.X - pBefore->At.X, acGate.At.Y - pBefore->At.Y); };
                if (acOther.Way.size() > 1 && m_gates.Of(acOther.GetIndex()).IsThere && (pRammed->Way.size() < 2 || cOff(acOther) < cOff(*pRammed)))
                    pRammed = &acOther;
            }
            at[pRammed].second += army.Engines[0];
        }
        const double cMen = CountAttackers(cPlace);
        if (at.empty())
            at[pGate].first = all = 1.;
        for (const auto& [pAt, those] : at)
        {
            if (m_gates.Of(pAt->GetIndex()).Is != Gates::State::kShut)
                continue;
            if (those.first > 0.)
                m_gates.Hack(pAt->GetIndex(), static_cast<uint32_t>(std::lround(cMen * those.first / std::max(all, 1.))), aSeconds);
            if (those.second && cSince * kRamSpeed > pAt->Length())
                m_gates.Take(pAt->GetIndex(), std::min(those.second, 2u) * m_gates.GetRules().Blow / m_gates.GetRules().Every * aSeconds);
        }
    }
    m_gates.Tick(aSeconds);
    for (const Gates::HouseBlow& blow : m_gates.TakeHouseBlows())
    {
        HitBarracks(blow.Place, static_cast<float>(blow.Damage), blow.Side);
        m_rammed.push_back(blow);
    }
    for (const Gates::News& news : m_gates.TakeNews())
    {
        const std::string cPlace = NameOf(news.Place);
        const bool cIsFirst = news.Gate < CityGate::All().size() && !CityGate::All()[news.Gate].Number;
        switch (news.Is)
        {
        case Gates::What::kShut:
            if (news.IsByGuards && cIsFirst)
                m_news.push_back("the guards of " + cPlace + " shut the gate");
            break;
        case Gates::What::kOpened:
            if (cIsFirst)
                m_news.push_back("the gate of " + cPlace + " is open again");
            break;
        case Gates::What::kBroken: m_news.push_back(CityGate::All()[news.Gate].IsWall ? "the wall of " + cPlace + " is broken through" : "the gate of " + cPlace + " is broken"); break;
        case Gates::What::kRebuilt: m_news.push_back((CityGate::All()[news.Gate].IsWall ? "the wall of " : "the gate of ") + cPlace + " stands again"); break;
        case Gates::What::kRamLost: m_news.push_back(std::string("a ram of ") + BattleSide::All()[news.Side].cpName + " is destroyed at " + cPlace); break;
        case Gates::What::kRamLeft: BringBack(news.Place, 0, 1); break;
        case Gates::What::kRang:
            if (const auto cHolder = HolderOf(news.Place))
            {
                m_rungBells.push_back({news.Place, *cHolder});
                ComeBack(news.Place);
                if (const auto it = m_bells.find(news.Place); it != m_bells.end())
                    it->second.FolkOut = false;
            }
            break;
        }
    }
    RunCamps(aSeconds);
    RunTrebuchets(aSeconds);
    RunCarriages(aSeconds);
}

// ---- What is kept -----------------------------------------------------------------------------------------------------------

std::string War::WriteGates() const noexcept
{
    std::ostringstream text;
    text << "# gate: place, which one of it, 0 open 1 shut 2 broken, shut by 1 guards 2 leader, how much of it is left, seconds since then\n"
            "# ram: number, side, place, gate, how much of it is left, how far it is. camp: place, rams and trebuchets ready, what is being built (-1 nothing), seconds. army: number, rams and trebuchets with it\n"
         << m_gates.Write();
    for (const auto& [place, camp] : m_siegeCamps)
        text << "camp " << place << ' ' << camp.Ready[0] << ' ' << camp.Ready[1] << ' ' << (camp.Builds ? static_cast<int>(*camp.Builds) : -1) << ' ' << camp.Seconds << '\n';
    for (const auto& [city, wagons] : m_wagons)
        text << "wagon " << city << ' ' << +wagons.Side << ' ' << wagons.Ready << ' ' << wagons.IsMaking << ' ' << wagons.Seconds << '\n';
    for (const auto& [place, order] : m_folkOrders)
        text << "folk " << +place << ' ' << +order.Where << ' ' << +order.Side << ' ' << order.Hours << ' ' << order.HasFought << '\n';
    for (const auto& [number, man] : m_folkMen)
        text << "man " << +man.Does << ' ' << +man.Side << ' ' << man.X << ' ' << man.Y << ' ' << man.Z << ' ' << man.After << ' ' << man.Seconds << ' ' << Census::Souls()[number].Id << ' ' << Census::Souls()[number].cpPlugin << '|' << man.Door << '\n';
    for (const Army& army : m_armies)
    {
        if (m_equipped.count(army.Id))
            text << "army " << army.Id << ' ' << +army.Engines[0] << ' ' << +army.Engines[1] << '\n';
    }
    return text.str();
}

// After Read, the armies have to be there
void War::ReadGates(const std::string& acText) noexcept
{
    m_gates.Read(acText);
    m_folkOrders.clear();
    m_folkMen.clear();
    m_wagons.clear();
    std::istringstream text(acText);
    std::string line;
    while (std::getline(text, line))
    {
        std::istringstream words(line);
        std::string what;
        words >> what;
        if (what == "camp")
        {
            size_t place = 0;
            std::array<uint32_t, 2> ready{};
            int builds = -1;
            double seconds = 0.;
            if (!(words >> place >> ready[0] >> ready[1] >> builds >> seconds) || place >= BattleRoad::kPlaces || !std::isfinite(seconds))
                continue;
            SiegeCamp& camp = m_siegeCamps[place];
            for (size_t i = 0; i < ready.size(); ++i)
                camp.Ready[i] = std::min(ready[i], kEnginesReady[i]);
            if (builds >= 0 && builds < static_cast<int>(kEngines))
            {
                camp.Builds = static_cast<Engine>(builds);
                camp.Seconds = std::clamp(seconds, 0., kEngineTime[static_cast<size_t>(builds)]);
            }
        }
        else if (what == "wagon") // city, side, ready, being made, seconds
        {
            size_t city = 0;
            uint32_t side = 0, ready = 0;
            bool isMaking = false;
            double seconds = 0.;
            if (words >> city >> side >> ready >> isMaking >> seconds && (city < m_cities.size() || CaptiveGround::Has(city)) && side < BattleSide::All().size() && std::isfinite(seconds))
                m_wagons[city] = {static_cast<uint8_t>(side), std::min(ready, 2u), std::clamp(seconds, 0., 120.), isMaking, {}};
        }
        else if (what == "folk") // place, where, whose order, when, whether there was a fight
        {
            uint32_t place = 0, where = 0, side = 0;
            double hours = 0.;
            bool hasFought = false;
            if (words >> place >> where >> side >> hours >> hasFought && place < BattleRoad::kPlaces && (where < BattleRoad::kPlaces || where == kFolkIn || where == kFolkBack) && std::isfinite(hours))
                m_folkOrders[static_cast<uint8_t>(place)] = {static_cast<uint8_t>(where), static_cast<uint8_t>(side), hours, hasFought};
        }
        else if (what == "man") // a single villager, by placed person and plugin
        {
            uint32_t does = 0, side = 0, id = 0;
            FolkMan man{};
            std::string rest;
            if (!(words >> does >> side >> man.X >> man.Y >> man.Z >> man.After >> man.Seconds >> id) || !std::getline(words >> std::ws, rest) || does > 3)
                continue;
            const size_t cAt = rest.find('|');
            const auto& cSouls = Census::Souls();
            const auto it = std::find_if(cSouls.begin(), cSouls.end(), [&](const Census::Soul& acSoul) { return acSoul.Id == id && rest.compare(0, cAt, acSoul.cpPlugin) == 0; });
            if (cAt == std::string::npos || it == cSouls.end() || !std::isfinite(man.X + man.Y + man.Z + man.Seconds) || (does == 3 && man.After >= 0x10000)) // a player has another number the next time
                continue;
            man.Does = static_cast<uint8_t>(does), man.Side = static_cast<uint8_t>(side), man.Door = rest.substr(cAt + 1);
            m_folkMen[static_cast<uint32_t>(it - cSouls.begin())] = man;
        }
        else if (what == "army")
        {
            uint32_t id = 0, rams = 0, trebuchets = 0;
            Army* pArmy = words >> id >> rams >> trebuchets ? Find(id) : nullptr;
            if (!pArmy)
                continue;
            pArmy->Engines = {static_cast<uint8_t>(std::min(rams, 4u)), static_cast<uint8_t>(std::min(trebuchets, 4u))};
            m_equipped.insert(id);
        }
    }
}
