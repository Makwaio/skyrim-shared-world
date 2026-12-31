#include "War.h"

#include <algorithm>
#include <cmath>

// Men sent out to take slaves (30/12 18:50 Bangkok: "There should be a way to send troops to capture slaves"). They are a
// squad like any other: a courier brings the order, they walk to the walls of the place, fight what guards it and walk home.
// Whom they take walks home as a column of captives between guards, so they can be freed on the way.
namespace
{
constexpr uint32_t kRaidersEach = 2; // of those who go, for one they bring back
constexpr uint32_t kLeastFolk = 4;   // of a small place that can be gone at a time

uint32_t Whole(double aValue) noexcept
{
    return aValue > 0. ? static_cast<uint32_t>(aValue + 0.5) : 0u;
}
} // namespace

// How many people of that place can be taken now. Only who is really there: everybody has a name (31/12 08:45)
uint32_t War::FolkToTake(size_t aPlace) const noexcept
{
    const City* pTown = TownAt(aPlace);
    const auto it = m_outside.find(aPlace);
    if (!pTown || it == m_outside.end())
        return 0;
    const auto named = static_cast<uint32_t>(std::count_if(it->second.begin(), it->second.end(), [&](const Captives::Captive& acOne) { return m_captives.MayBeTaken(acOne); }));
    // Never more of a place's people away than the rule says
    const uint32_t cAway = m_captives.CountAway(aPlace);
    const uint32_t cMost = std::max(kLeastFolk, Whole(PeopleOf(aPlace) * m_captives.GetRules().MostAway));
    return std::min(named, cMost > cAway ? cMost - cAway : 0u);
}

War::SlaveOdds War::SlavePreview(uint8_t aSide, size_t aPlace, uint32_t aMen) const noexcept
{
    SlaveOdds odds{};
    odds.From = BattleRoad::kPlaces;
    odds.Men = std::clamp(aMen, kLeastRaiders, kMostRaiders);
    const auto cNo = [&](std::string aWhy) {
        odds.WhyNot = std::move(aWhy);
        return odds;
    };
    if (!m_rules.Prison.IsOn)
        return cNo("nobody takes captives on this server");
    if (aSide >= BattleSide::All().size() || aPlace >= BattleRoad::kPlaces)
        return cNo("nobody knows that place");
    if (!Captives::Holds(aSide, Captives::Kind::kPerson))
        return cNo("your side keeps no slaves");
    if (ToldMind(aSide).People == Mind::Folk::kSpare)
        return cNo("you have told your men to leave the people alone");
    const City* pTown = TownAt(aPlace);
    const auto cOwner = HolderOf(aPlace);
    if (!pTown || !cOwner)
        return cNo("there are no people to take there");
    if (GetRelation(aSide, *cOwner) != Relation::kEnemy || HasTruce(aSide, *cOwner))
        return cNo(*cOwner == aSide ? "that place is yours" : "you aren't at war with them");

    // From the nearest of your places that has so many to spare
    double way = 1e12;
    bool hasRoad = false;
    for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
    {
        const auto cMine = HolderOf(from);
        const BattleRoad* pRoad = cMine && *cMine == aSide && from != aPlace ? BattleRoad::Of(from, aPlace) : nullptr;
        if (!pRoad || !BattleRoad::Of(aPlace, from))
            continue;
        hasRoad = true;
        const MenHere cHere = MenAt(aSide, static_cast<uint8_t>(from));
        uint32_t free = 0;
        for (const uint16_t cMen : cHere.Free)
            free += cMen;
        if (free >= odds.Men && pRoad->GetLength() < way)
            way = pRoad->GetLength(), odds.From = from;
    }
    if (odds.From >= BattleRoad::kPlaces)
        return cNo(hasRoad ? "none of your places has " + std::to_string(odds.Men) + " men to spare" : std::string("no road leads there from a place of yours"));

    odds.Slaves = std::min(odds.Men / kRaidersEach, FolkToTake(aPlace));
    if (!odds.Slaves)
        return cNo("nobody is left there to take");
    odds.Guards = Whole(std::floor(pTown->Guards));
    const double cMine = static_cast<double>(odds.Men) * odds.Men, cTheirs = odds.Guards * 0.5 * (odds.Guards * 0.5);
    odds.Chance = Whole(100. * cMine / (cMine + cTheirs));
    odds.GoldADay = odds.Slaves * m_captives.GetRules().PerHead * m_captives.GetRules().SlaveEarns;
    // A day of the game is so many real minutes
    odds.GoldAMinute = odds.GoldADay / (1440. / std::max(m_timeScale, 1.));
    return odds;
}

double War::SlaveGoldADay(uint8_t aSide) const noexcept
{
    const Captives::Rules& rules = m_captives.GetRules();
    const auto cCount = std::count_if(m_captives.All().begin(), m_captives.All().end(), [&](const Captives::Captive& acOne) { return acOne.Holder == aSide && acOne.As == Captives::Fate::kSlave && acOne.How == Captives::State::kHeld; });
    return cCount * rules.PerHead * rules.SlaveEarns;
}

bool War::SendRaid(uint8_t aSide, size_t aPlace, uint32_t aMen, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const SlaveOdds cOdds = SlavePreview(aSide, aPlace, aMen);
    aWhyNot = cOdds.WhyNot;
    if (!aWhyNot.empty())
        return false;
    for (const auto& [_, squad] : m_squads)
    {
        if (squad.Side == aSide && squad.Squad::Order.Does == Duty::kRaid && squad.Squad::Order.Place == aPlace)
        {
            aWhyNot = "your men are already on their way there";
            return false;
        }
    }
    SquadOrder order{};
    order.Does = Duty::kRaid;
    order.Place = static_cast<uint8_t>(aPlace);
    order.Past = static_cast<uint8_t>(BattleRoad::kPlaces);
    const auto cFrom = static_cast<uint8_t>(cOdds.From);
    const Kinds cFree = MenAt(aSide, cFrom).Free;
    return SendSquad(aSide, cFrom, PickMen(aSide, cFrom, cFree, cOdds.Men), order, acPlayer, aWhyNot) != 0;
}

// Those who have got to the walls: the fight, and whom they bring home
void War::WatchRaids() noexcept
{
    for (auto& [id, squad] : m_squads)
    {
        if (squad.Squad::Order.Does != Duty::kRaid || !squad.IsThere)
            continue;
        const auto cRoute = m_routes.find(squad.Route);
        if (cRoute == m_routes.end() || cRoute->second.Is == Route::State::kHome)
            continue;
        cRoute->second.Is = Route::State::kHome; // whatever comes of it, they go home now
        squad.IsThere = false;

        const size_t cPlace = squad.Squad::Order.Place;
        City* pTown = TownAt(cPlace);
        const auto cOwner = HolderOf(cPlace);
        const std::string cThere = NameOf(cPlace);
        // Peace since they left, or the place is somebody else's now
        if (!pTown || !cOwner || GetRelation(squad.Side, *cOwner) != Relation::kEnemy || HasTruce(squad.Side, *cOwner))
        {
            m_tidings.push_back({squad.Side, "Slaves", "Your men at " + cThere + " leave the people alone, you aren't at war with whoever has it now. They come home."});
            continue;
        }
        const uint32_t cMen = squad.Count;
        if (!cMen)
            continue;
        const double cGuards = std::floor(pTown->Guards);
        const double cMine = static_cast<double>(cMen) * cMen, cTheirs = cGuards * 0.5 * (cGuards * 0.5);
        const double cChance = cMine / (cMine + cTheirs);
        const bool cIsWon = std::uniform_real_distribution<double>(0., 1.)(m_random) < cChance;
        const uint32_t cLost = std::min(cMen - 1, Whole(cIsWon ? cGuards * (1. - cChance) * 0.3 : cMen / 3.));
        const uint32_t cFell = Whole(std::min(cGuards, cMen * (cIsWon ? 0.25 : 0.15)));
        pTown->Guards = std::max(0., pTown->Guards - cFell);
        if (cLost)
            Spend(squad.Side, cLost, squad.Home);
        if (!cIsWon)
        {
            m_tidings.push_back({squad.Side, "Slaves", "The guards of " + cThere + " fought your men off. " + std::to_string(cLost) + " fell, the others come home with nobody."});
            m_tidings.push_back({*cOwner, "Captives", "The guards of " + cThere + " fought off " + CalledOf(squad.Side).People + " who came for your people."});
            continue;
        }

        const size_t cWanted = std::min(cMen / kRaidersEach, FolkToTake(cPlace));
        std::vector<Captives::Captive> people;
        if (const auto it = m_outside.find(cPlace); it != m_outside.end())
        {
            people = it->second;
            std::shuffle(people.begin(), people.end(), m_random);
        }
        std::map<size_t, std::vector<std::string>> columns;
        size_t taken = 0;
        std::string names;
        for (Captives::Captive& one : people)
        {
            if (taken >= cWanted)
                break;
            one.Side = *cOwner;
            one.Holder = squad.Side;
            one.Home = cPlace;
            one.As = Captives::Fate::kSlave;
            one.By = squad.By;
            const std::string cKey = one.Key;
            const size_t cWhere = LockUp(std::move(one), squad.Home);
            if (cWhere >= BattleRoad::kPlaces)
                continue;
            ++taken;
            names += (names.empty() ? "" : ", ") + CalledByKey(cKey);
            if (cWhere != cPlace && BattleRoad::Of(cPlace, cWhere))
            {
                if (Captives::Captive* pTaken = m_captives.Find(cKey))
                {
                    pTaken->How = Captives::State::kLed;
                    columns[cWhere].push_back(cKey);
                }
            }
        }
        for (auto& [where, keys] : columns)
            m_columns.push_back(Column{cPlace, where, squad.Side, std::move(keys)});
        if (!taken)
        {
            m_tidings.push_back({squad.Side, "Slaves", "Your men got to " + cThere + " but there was nobody to take, or nowhere to keep them. They come home."});
            continue;
        }
        m_tidings.push_back({squad.Side, "Slaves", "Your men took " + std::to_string(taken) + " people of " + cThere + " to work as slaves: " + names + "."});
        m_tidings.push_back({*cOwner, "Captives", std::string(CalledOf(squad.Side).People) + " have taken " + std::to_string(taken) + " of your people at " + cThere + ": " + names + ". Free them to bring them home."});
        m_news.push_back(std::to_string(taken) + " people of " + cThere + " are taken as slaves by " + BattleSide::All()[squad.Side].cpName);
    }
}
