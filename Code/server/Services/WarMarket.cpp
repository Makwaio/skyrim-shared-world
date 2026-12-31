#include "War.h"

#include <Structs/BattleGround.h>
#include <Structs/BattleRoad.h>
#include <Structs/BattleSide.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <tuple>

// What becomes of the captives of War: to jail or into slavery, onto the market, into the army, or free to live there. A side's commanders
// decide that by themselves after a while, whoever stands at its War Table can do it before and after. Captives has the people and the
// hours, this has the gold and the leaders who trade with each other
namespace
{
constexpr uint32_t kMostOffers = 60, kSettled = 30;
constexpr double kPoor = 8., kRich = 12.; // soldiers a leader could pay: with fewer he sells what he can, with more he buys
constexpr double kPartOfChest = 0.25; // that a leader spends at once
constexpr uint32_t kKeepsFree = 4;   // places in a jail, for those of the next battle

// How likely a commander of that side makes a slave of somebody, by what is told about them. In the order of BattleSide::All
constexpr std::array<double, 13> kSlavers{0.2, 0.3, 0.1, 0., 0.7, 0.8, 0.8, 0.4, 0.5, 0.9, 0., 0., 0.};

bool IsSoldier(const Captives::Captive& acOne) noexcept
{
    return acOne.Is >= Captives::Kind::kSoldier;
}

std::string Many(size_t aCount) noexcept
{
    return std::to_string(aCount) + (aCount == 1 ? " captive" : " captives");
}
} // namespace

uint32_t War::GroupOf(const Captives::Captive& acOne) noexcept
{
    return (static_cast<uint32_t>(acOne.City) * 32 + acOne.Side) * 4 + static_cast<uint32_t>(acOne.As) + 1;
}

// Rulers are kept for something else, and whoever walks to the block isn't anybody's to sell
bool War::IsForUse(const Captives::Captive& acOne) const noexcept
{
    return acOne.How == Captives::State::kHeld && acOne.As != Captives::Fate::kVillager && !m_captives.IsBusy(acOne.Key) && !m_joining.count(acOne.Key) && !IsLeaderKey(acOne.Key) &&
           std::none_of(m_arrests.begin(), m_arrests.end(), [&](const Arrest& acArrest) { return acArrest.Key == acOne.Key; });
}

std::vector<War::CaptiveGroup> War::GetCaptiveGroups(uint8_t aSide) const noexcept
{
    std::map<uint32_t, CaptiveGroup> groups;
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.Holder != aSide || captive.Offer || !IsForUse(captive))
            continue;
        CaptiveGroup& group = groups[GroupOf(captive)];
        const double cLeft = std::max(0., m_captives.GetRules().DecideAfter - captive.Waits);
        group.Left = group.Soldiers + group.People ? std::min(group.Left, cLeft) : cLeft;
        group.Id = GroupOf(captive);
        group.Place = captive.City;
        group.Of = captive.Side;
        group.Is = captive.As;
        ++(IsSoldier(captive) ? group.Soldiers : group.People);
    }
    std::vector<CaptiveGroup> all;
    for (const auto& [_, group] : groups)
        all.push_back(group);
    return all;
}

std::vector<War::Offer> War::GetOffers(uint8_t aFor) const noexcept
{
    std::vector<Offer> all;
    for (const Offer& offer : m_offers)
    {
        if (offer.Side != aFor && !MayTrade(aFor, offer))
            continue;
        Offer& one = all.emplace_back(offer);
        one.Soldiers = one.People = 0;
        for (const Captives::Captive& captive : m_captives.All())
        {
            if (captive.Offer == offer.Id && IsForUse(captive))
                ++(IsSoldier(captive) ? one.Soldiers : one.People);
        }
        if (!(one.Soldiers + one.People))
            all.pop_back();
    }
    return all;
}

// Nobody sells to an enemy, but everybody gets their own people back for gold
bool War::MayTrade(uint8_t aBuyer, const Offer& acOffer) const noexcept
{
    if (acOffer.Side == aBuyer)
        return false;
    if (acOffer.Of == aBuyer)
        return true;
    return BattleSide::All()[aBuyer].Holds && GetRelation(aBuyer, acOffer.Side) != Relation::kEnemy;
}

std::vector<size_t> War::HomesFor(uint8_t aSide) const noexcept
{
    std::vector<size_t> homes;
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        if (m_cities[i].Owner == aSide && !m_cities[i].Fight)
            homes.push_back(i);
    }
    if (homes.empty() && m_camps[aSide].IsStanding)
        homes.push_back(BattleSide::All()[aSide].Camp);
    return homes;
}

double War::ArmsFor(uint8_t aSide) const noexcept
{
    return m_treasury.IsOn() ? std::round(m_treasury.PriceOf(aSide) * m_rules.Prison.Arms) : 0.;
}

uint32_t War::JudgeThem(uint8_t aSide, std::vector<std::string> aKeys, CaptiveUse aUse, const std::string& acBy, double aEach, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    if (aKeys.empty())
        return aWhyNot = "none of them are there any more", 0;
    if (aUse == CaptiveUse::kJail) // a slave is only sold, freed or made a soldier
    {
        std::erase_if(aKeys, [&](const std::string& acKey) { return m_captives.Find(acKey)->As == Captives::Fate::kSlave; });
        if (aKeys.empty())
            return aWhyNot = "slaves are only sold, freed or made soldiers", 0;
    }
    const size_t cPlace = m_captives.Find(aKeys.front())->City;
    const uint8_t cOf = m_captives.Find(aKeys.front())->Side;
    uint32_t offer = 0;
    if (aUse == CaptiveUse::kSoldier)
    {
        // Whoever has a name is one of the world's people and stays that
        std::erase_if(aKeys, [&](const std::string& acKey) { return !IsSoldier(*m_captives.Find(acKey)) && m_captives.Find(acKey)->As != Captives::Fate::kSlave; });
        if (aKeys.empty())
            return aWhyNot = "only soldiers and slaves take up arms for you", 0;
        const double cPrice = ArmsFor(aSide);
        const auto cCan = cPrice > 0. ? static_cast<size_t>(std::max(0., m_treasury.Of(aSide).Chest) / cPrice) : aKeys.size();
        if (!cCan)
            return aWhyNot = "the chest is too empty to arm them", 0;
        aKeys.resize(std::min(aKeys.size(), cCan));
        m_treasury.Of(aSide).Chest -= cPrice * static_cast<double>(aKeys.size());
    }
    else if (aUse == CaptiveUse::kMarket)
    {
        std::erase_if(m_offers, [&](const Offer& acOffer) { return std::none_of(m_captives.All().begin(), m_captives.All().end(), [&](const Captives::Captive& acOne) { return acOne.Offer == acOffer.Id; }); });
        if (m_offers.size() >= kMostOffers)
            return aWhyNot = "the market is full", 0;
        aEach = std::clamp(std::round(aEach > 0. ? aEach : m_rules.Prison.Price), 1., m_rules.Prison.MostPrice);
        // The same kind for the same gold is one offer
        const auto it = std::find_if(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return acOffer.Side == aSide && acOffer.Place == cPlace && acOffer.Of == cOf && acOffer.Each == aEach; });
        offer = it != m_offers.end() ? it->Id : m_offers.emplace_back(Offer{++m_lastOffer, aSide, cPlace, cOf, 0, 0, aEach}).Id;
    }
    for (const std::string& key : aKeys)
    {
        Captives::Captive& captive = *m_captives.Find(key);
        captive.By = acBy;
        captive.Offer = offer;
        switch (aUse)
        {
        case CaptiveUse::kJail: captive.As = Captives::Fate::kJail; break;
        case CaptiveUse::kSlave: captive.As = Captives::Fate::kSlave; break;
        case CaptiveUse::kMarket: captive.As = captive.As == Captives::Fate::kNew ? Captives::Fate::kJail : captive.As; break;
        case CaptiveUse::kFree:
            captive.As = Captives::Fate::kVillager;
            captive.Waits = 0.;
            break;
        case CaptiveUse::kSoldier: break;
        }
    }
    if (aUse == CaptiveUse::kSoldier)
    {
        // Slaves run into a barracks and come back out as soldiers (BattleMissing.cpp), the others fall in where they stand
        size_t now = 0;
        for (const std::string& key : aKeys)
        {
            if (m_captives.Find(key)->As == Captives::Fate::kSlave)
                m_joining.insert(key);
            else
                m_captives.Drop(key), ++now; // no release: nobody goes home
        }
        if (now)
            GoHome(aSide, static_cast<double>(now), cPlace, BattleSide::Mix{100}); // they all start at the bottom
    }
    static constexpr const char* s_done[] = {"go to jail", "go into slavery", "join the ranks", "are free and settle there", "are on the market"};
    m_news.push_back(Many(aKeys.size()) + " of " + BattleSide::All()[aSide].cpName + " in " + NameOf(cPlace) + " " + s_done[static_cast<size_t>(aUse)] + (acBy.empty() ? "" : ", says " + acBy));
    return static_cast<uint32_t>(aKeys.size());
}

uint32_t War::Judge(uint8_t aSide, uint32_t aGroup, uint32_t aCount, CaptiveUse aUse, const std::string& acBy, double aEach, std::string& aWhyNot) noexcept
{
    // Soldiers first, the others when they're to live there
    std::vector<std::pair<bool, std::string>> found;
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.Holder == aSide && !captive.Offer && IsForUse(captive) && GroupOf(captive) == aGroup)
            found.emplace_back(IsSoldier(captive) == (aUse == CaptiveUse::kFree), captive.Key);
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });
    std::vector<std::string> keys;
    for (auto& [_, key] : found)
    {
        if (keys.size() < aCount)
            keys.push_back(std::move(key));
    }
    return JudgeThem(aSide, std::move(keys), aUse, acBy, aEach, aWhyNot);
}

uint32_t War::JudgeOne(uint8_t aSide, const std::string& acKey, size_t aPlace, CaptiveUse aUse, const std::string& acBy, std::string& aWhyNot) noexcept
{
    uint32_t count = 0;
    std::map<uint8_t, std::vector<std::string>> keys; // by the side they come from
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.Holder == aSide && IsForUse(captive) && (acKey == "all" ? aPlace >= BattleRoad::kPlaces || captive.City == aPlace : captive.Key == acKey))
            keys[captive.Side].push_back(captive.Key);
    }
    if (keys.empty())
        return aWhyNot = "they're no captive of yours", 0;
    for (auto& [_, some] : keys)
    {
        std::map<size_t, std::vector<std::string>> places;
        for (std::string& key : some)
            places[m_captives.Find(key)->City].push_back(key);
        for (auto& [_2, them] : places)
        {
            std::string why;
            count += JudgeThem(aSide, std::move(them), aUse, acBy, 0., why);
            if (!why.empty())
                aWhyNot = why;
        }
    }
    if (count)
        aWhyNot.clear();
    return count;
}

uint32_t War::Withdraw(uint8_t aSide, uint32_t aOffer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = std::find_if(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return acOffer.Id == aOffer && acOffer.Side == aSide; });
    if (it == m_offers.end())
        return aWhyNot = "that offer is gone", 0;
    uint32_t count = 0;
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.Offer == aOffer)
        {
            m_captives.Find(captive.Key)->Offer = 0;
            ++count;
        }
    }
    m_offers.erase(it);
    return count;
}

uint32_t War::BuyCaptives(uint8_t aSide, uint32_t aOffer, uint32_t aCount, size_t aHome, const std::string& acBy, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = std::find_if(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return acOffer.Id == aOffer; });
    if (it == m_offers.end())
        return aWhyNot = "somebody else was faster, that offer is gone", 0;
    const Offer cOffer = *it;
    if (!MayTrade(aSide, cOffer))
        return aWhyNot = cOffer.Side == aSide ? "they are yours already" : !BattleSide::All()[aSide].Holds ? "your side keeps no captives" : "they sell nothing to an enemy", 0;
    const auto cHomes = HomesFor(aSide);
    if (std::find(cHomes.begin(), cHomes.end(), aHome) == cHomes.end())
        return aWhyNot = "only a city of yours has room for captives, or your camp when you have no city", 0;
    if (!BattleRoad::Of(cOffer.Place, aHome))
        return aWhyNot = std::string("no road goes from ") + NameOf(cOffer.Place) + " to " + NameOf(aHome), 0;
    if (cOffer.Place < m_cities.size() && (m_cities[cOffer.Place].Fight || CountAttackers(cOffer.Place)))
        return aWhyNot = std::string("nobody leaves ") + NameOf(cOffer.Place) + " while it's under attack", 0;
    const bool cAreOwn = cOffer.Of == aSide; // they go on home from there, nobody locks them up
    const uint32_t cRoom = cAreOwn ? aCount : Captives::RoomOf(aHome) - std::min(Captives::RoomOf(aHome), m_captives.CountAt(aHome));
    if (!cRoom)
        return aWhyNot = std::string("there's no room in ") + NameOf(aHome), 0;
    double& chest = m_treasury.Of(aSide).Chest;
    const auto cPays = static_cast<uint32_t>(std::clamp(std::floor(chest / std::max(cOffer.Each, 1.)), 0., 1e6));
    if (!cPays)
        return aWhyNot = "there isn't enough gold in your chest", 0;
    std::vector<std::string> keys;
    for (const bool cSoldiers : {true, false})
    {
        for (const Captives::Captive& captive : m_captives.All())
        {
            if (captive.Offer == aOffer && IsSoldier(captive) == cSoldiers && IsForUse(captive) && (cAreOwn || Captives::Holds(aSide, captive.Is)) && keys.size() < std::min({aCount, cRoom, cPays}))
                keys.push_back(captive.Key);
        }
    }
    if (keys.empty())
        return aWhyNot = "your side doesn't keep people like that", 0;
    const uint8_t cSeller = cOffer.Side;
    std::vector<Column> columns;
    uint32_t count = 0;
    for (const std::string& key : keys)
    {
        Captives::Captive& captive = *m_captives.Find(key);
        captive.Holder = aSide;
        captive.Before = cSeller;
        captive.Paid = cOffer.Each;
        captive.By = acBy;
        captive.Offer = 0;
        captive.City = aHome;
        captive.How = Captives::State::kLed;
        captive.As = captive.As == Captives::Fate::kSlave ? captive.As : Captives::Fate::kNew; // whoever bought them says what they're for
        captive.Waits = 0.;
        if (columns.empty() || columns.back().Keys.size() >= m_rules.Prison.InCart)
            columns.push_back(Column{cOffer.Place, aHome, aSide, {}});
        columns.back().Keys.push_back(key);
        ++count;
    }
    const double cGold = cOffer.Each * count;
    chest -= cGold;
    m_treasury.Of(cSeller).Chest += cGold;
    for (Column& column : columns)
        m_columns.push_back(std::move(column));
    const std::string cThem = count == 1 ? std::string("one of ") + BattleSide::TheMen(cOffer.Of) : std::to_string(count) + " " + BattleSide::All()[cOffer.Of].cpMen;
    m_news.push_back(std::string(BattleSide::All()[aSide].cpName) + " bought " + cThem + " in " + NameOf(cOffer.Place) + " for " + std::to_string(std::lround(cGold)) + " gold, a carriage brings them to " + NameOf(aHome));
    m_tidings.push_back({cSeller, "Market", BattleSide::TheMen(aSide, true) + " bought " + cThem + " in " + NameOf(cOffer.Place) + " for " + std::to_string(std::lround(cGold)) + " gold."});
    m_tidings.push_back({aSide, "Market", (count == 1 ? "O" + cThem.substr(1) + " is" : cThem + " are") + " bought for " + std::to_string(std::lround(cGold)) + " gold. A carriage brings them from " + NameOf(cOffer.Place) + " to " + NameOf(aHome) + "."});
    return count;
}

uint32_t War::CountDied(uint8_t aSide) const noexcept
{
    return static_cast<uint32_t>(std::count_if(m_diedAt.begin(), m_diedAt.end(), [&](const auto& acOne) { return acOne.first == aSide; }));
}

// Commanders decide, offers without anybody go, and a few times a day the leaders without a player at their table trade
void War::KeepMarket(double aHours) noexcept
{
    std::erase_if(m_diedAt, [&](const auto& acOne) { return m_hours - acOne.second > 7. * 24.; });
    if (!m_rules.Prison.HasMarket)
        return;
    // So many who came without a name are remembered at a place, the older ones are simply its people
    std::map<size_t, uint32_t> settled;
    std::vector<std::string> forgotten;
    for (auto it = m_captives.All().rbegin(); it != m_captives.All().rend(); ++it)
    {
        if (it->As == Captives::Fate::kVillager && IsSoldier(*it) && ++settled[it->City] > kSettled)
            forgotten.push_back(it->Key);
    }
    for (const std::string& key : forgotten)
        m_captives.Drop(key);
    std::uniform_real_distribution<double> luck(0., 1.);
    std::map<std::pair<uint32_t, bool>, std::vector<std::string>> decided;
    for (const Captives::Captive& captive : m_captives.All())
    {
        Captives::Captive& one = *m_captives.Find(captive.Key);
        if (const auto it = std::find_if(m_offers.begin(), m_offers.end(), [&](const Offer& acOffer) { return acOffer.Id == one.Offer; }); one.Offer && (it == m_offers.end() || it->Side != one.Holder || it->Place != one.City || one.How != Captives::State::kHeld))
            one.Offer = 0; // the place is somebody else's, or they got away
        if (one.As != Captives::Fate::kNew || !IsForUse(one) || one.Waits < m_captives.GetRules().DecideAfter)
            continue;
        decided[{GroupOf(one) * 32 + one.Holder, luck(m_random) < (one.Holder < kSlavers.size() ? kSlavers[one.Holder] : 0.)}].push_back(one.Key);
    }
    for (auto& [which, keys] : decided)
    {
        std::string why;
        const uint8_t cHolder = m_captives.Find(keys.front())->Holder, cOf = m_captives.Find(keys.front())->Side;
        const size_t cPlace = m_captives.Find(keys.front())->City;
        const uint32_t cCount = JudgeThem(cHolder, std::move(keys), which.second ? CaptiveUse::kSlave : CaptiveUse::kJail, {}, 0., why);
        if (cCount)
            m_tidings.push_back({cHolder, "Captives", "Your commander in " + std::string(NameOf(cPlace)) + (which.second ? " makes slaves of " : " sends to jail: ") + std::to_string(cCount) + " " + BattleSide::All()[cOf].cpMen + "."});
    }
    std::erase_if(m_offers, [&](const Offer& acOffer) { return std::none_of(m_captives.All().begin(), m_captives.All().end(), [&](const Captives::Captive& acOne) { return acOne.Offer == acOffer.Id; }); });

    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (IsBeaten(side) || !m_treasury.IsOn())
            continue;
        double& left = m_tradesIn.try_emplace(side, luck(m_random) * m_rules.Prison.Trades).first->second;
        if ((left -= aHours) > 0.)
            continue;
        left = m_rules.Prison.Trades * (0.75 + 0.5 * luck(m_random));
        if (!m_atMarket.count(side))
            TradeCaptives(side);
    }
}

void War::TradeCaptives(uint8_t aSide) noexcept
{
    std::string why;
    std::uniform_real_distribution<double> luck(0., 1.);
    const Treasury::Purse& purse = m_treasury.Of(aSide);
    const double cSoldier = m_treasury.PriceOf(aSide);
    // Their own people first, as many as he can pay for. Then others, when he keeps such people and has more than he needs
    for (const bool cOwn : {true, false})
    {
        if (!cOwn && (!(BattleSide::All()[aSide].Holds & BattleSide::kBuys) || purse.Chest < kRich * cSoldier))
            break;
        for (const Offer& offer : GetOffers(aSide))
        {
            if (offer.Side == aSide || (offer.Of == aSide) != cOwn || (!cOwn && offer.Each > m_rules.Prison.Price * 1.25))
                continue;
            size_t home = BattleRoad::kPlaces;
            uint32_t room = 0;
            for (const size_t cHome : HomesFor(aSide))
            {
                const uint32_t cFree = Captives::RoomOf(cHome) - std::min(Captives::RoomOf(cHome), m_captives.CountAt(cHome));
                const bool cIsCloser = home >= BattleRoad::kPlaces || HoursTo(offer.Place, cHome) < HoursTo(offer.Place, home);
                if (BattleRoad::Of(offer.Place, cHome) && (cOwn || cFree > kKeepsFree) && cIsCloser)
                {
                    home = cHome;
                    room = cOwn ? 1000u : cFree - kKeepsFree;
                }
            }
            const auto cPays = static_cast<uint32_t>(purse.Chest * (cOwn ? 2. : 1.) * kPartOfChest / std::max(offer.Each, 1.));
            if (home < BattleRoad::kPlaces && std::min(room, cPays) && BuyCaptives(aSide, offer.Id, std::min(room, cPays), home, {}, why))
                return;
        }
    }
    // What he has himself: sold when he needs the gold or the room, armed when he's short of men
    const size_t cReady = static_cast<size_t>(ReadyOf(aSide));
    for (const CaptiveGroup& group : GetCaptiveGroups(aSide))
    {
        if (group.Is == Captives::Fate::kNew)
            continue;
        const uint32_t cAll = group.Soldiers + group.People, cHere = m_captives.CountAt(group.Place);
        const bool cIsFull = cHere + kKeepsFree > Captives::RoomOf(group.Place), cIsPoor = purse.Chest < kPoor * cSoldier;
        if (group.Soldiers && cReady < 20 && purse.Chest > ArmsFor(aSide) * 3.)
            Judge(aSide, group.Id, std::max(1u, static_cast<uint32_t>(purse.Chest * kPartOfChest / std::max(ArmsFor(aSide), 1.))), CaptiveUse::kSoldier, {}, 0., why);
        else if (cIsFull || cIsPoor)
            Judge(aSide, group.Id, cAll, CaptiveUse::kMarket, {}, std::round(m_rules.Prison.Price * (0.8 + 0.4 * luck(m_random)) / 5.) * 5., why);
        else if (group.Is == Captives::Fate::kJail && group.Id % 3 == 0 && !(aSide < kSlavers.size() && kSlavers[aSide] > 0.3))
            Judge(aSide, group.Id, std::max(1u, cAll / 4), CaptiveUse::kFree, {}, 0., why); // whoever has behaved
        else
            continue;
        return;
    }
}

std::string War::WriteMarket(const std::vector<std::string>& acSides, const std::vector<std::string>& acPlaces) const noexcept
{
    std::string text = "# offer: its number, who sells captives, where, whose they are, and the gold for each\n";
    for (const Offer& offer : m_offers)
        text += "offer " + std::to_string(offer.Id) + " " + acSides[offer.Side] + " " + (offer.Place < acPlaces.size() ? acPlaces[offer.Place] : "-") + " " + acSides[offer.Of] + " " + std::to_string(std::lround(offer.Each)) + "\n";
    return text;
}

bool War::ReadMarket(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlace) noexcept
{
    const auto cNumber = [&](size_t aAt) { return static_cast<uint32_t>(std::strtoul(acWord[aAt].c_str(), nullptr, 10)); };
    if (acWord[0] == "offer" && acWord.size() >= 6)
    {
        const size_t cSide = BattleSide::Find(acWord[2]), cOf = BattleSide::Find(acWord[4]), cPlace = acPlace(acWord[3]);
        if (cSide < BattleSide::All().size() && cOf < BattleSide::All().size() && cPlace < BattleRoad::kPlaces && cNumber(1) && m_offers.size() < kMostOffers)
        {
            m_offers.push_back({cNumber(1), static_cast<uint8_t>(cSide), cPlace, static_cast<uint8_t>(cOf), 0, 0, std::clamp(static_cast<double>(cNumber(5)), 1., 10000.)});
            m_lastOffer = std::max(m_lastOffer, cNumber(1));
        }
        return true;
    }
    return acWord[0] == "fate" && m_captives.ReadFate(acWord);
}
