// Captured faction leaders, and thieves who get people out of an enemy's jails and mines. Members of War, like Strategy.cpp.
#include <Services/War.h>
#include <Services/WarNames.h>

#include <Structs/BattleRoad.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace
{
constexpr double kPace = 1.5;          // of what men walk
constexpr double kKeepsOff = 3000.;    // where they leave the road and creep on
constexpr double kSneakFor = 240.;     // seconds until they strike, where nobody watches
constexpr double kSeenAnyway = 0.25, kSeenEach = 0.004, kSeenMost = 0.85; // of one thief: always, for every man who stands guard, at most
constexpr double kBusyGuards = 0.35;  // of it, while there is fighting at the place
constexpr double kAlarmed = 1.5;       // so much more, once one of them was noticed
constexpr double kWatchedCell = 1.5;   // and so much more on the way to a leader
constexpr double kCutDown = 0.5;       // of those who are noticed
constexpr uint32_t kEachGets = 2;      // people one thief gets out
constexpr double kListed = 600.;       // seconds a dead one stays on the list
constexpr double kThinksAgain = 12.;   // hours from one squad of a leader to the next

std::string PlaceWord(size_t aPlace) noexcept
{
    std::string word = War::NameOf(aPlace);
    std::replace(word.begin(), word.end(), ' ', '_');
    return word;
}

// What the War Table calls somebody who is held: the game's name for them where it has one, never the number they're kept by
std::string CalledBy(const std::string& acKey) noexcept
{
    if (acKey.starts_with("captive"))
        return "A soldier";
    const auto cUnder = acKey.rfind('_');
    if (cUnder == std::string::npos)
        return "Somebody";
    std::string mod = acKey.substr(0, cUnder);
    std::transform(mod.begin(), mod.end(), mod.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
    if (const auto cDot = mod.rfind("_es"); cDot != std::string::npos && cDot + 4 == mod.size())
        mod[cDot] = '.';
    const auto cRef = static_cast<uint32_t>(std::strtoul(acKey.c_str() + cUnder + 1, nullptr, 16));
    for (const auto& plugin : WarNames::kPlugins)
    {
        if (mod != plugin.File)
            continue;
        const auto* pEnd = plugin.Rows + plugin.Count;
        const auto* pRow = std::lower_bound(plugin.Rows, pEnd, cRef, [](const WarNames::Row& acRow, uint32_t aRef) { return acRow.Ref < aRef; });
        if (pRow != pEnd && pRow->Ref == cRef)
            return WarNames::kNames[pRow->Name];
    }
    return "Somebody";
}
} // namespace

// ---- Who is held ------------------------------------------------------------------------------------------------------------

War::Jailed War::JailedOf(const Captives::Captive& acOne) const noexcept
{
    Jailed one;
    one.Key = acOne.Key;
    one.Name = CalledBy(acOne.Key);
    one.Side = acOne.Side;
    one.Holder = acOne.Holder;
    one.Place = acOne.City;
    one.IsMine = acOne.As == Captives::Fate::kSlave;
    one.IsNamed = acOne.Is <= Captives::Kind::kTrade && !acOne.Key.starts_with("captive");
    if (acOne.Is <= Captives::Kind::kTrade && !one.IsNamed)
        one.Name = "A villager";
    if (const auto it = m_leadersHeld.find(acOne.Side); it != m_leadersHeld.end() && it->second == acOne.Key)
    {
        one.IsLeader = true;
        one.Name = TitleOf(acOne.Side);
    }
    const auto cLord = acOne.City < BattleRoad::kPlaces ? HolderOf(acOne.City) : std::nullopt;
    one.IsGuest = cLord && *cLord != acOne.Holder;
    return one;
}

War::Jailed War::JailedOf(const HeldPlayer& acOne) const noexcept
{
    Jailed one;
    one.Name = one.Key = "@" + acOne.Account;
    one.Side = SideOf(acOne).value_or(0xFF);
    one.Holder = acOne.Holder;
    one.Place = acOne.Place;
    one.IsMine = acOne.IsMine;
    one.IsPlayer = true;
    const auto cLord = acOne.Place < BattleRoad::kPlaces ? HolderOf(acOne.Place) : std::nullopt;
    one.IsGuest = cLord && *cLord != acOne.Holder;
    return one;
}

std::vector<War::Jailed> War::HeldOf(uint8_t aSide) const noexcept
{
    std::vector<Jailed> all;
    for (const HeldPlayer& held : m_heldPlayers)
    {
        if (SideOf(held) == std::optional<uint8_t>{aSide} && (held.Holder != aSide || IsDeposed(aSide, held.Account)) && !m_freedAt.count(held.Account))
            all.push_back(JailedOf(held));
    }
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.Side == aSide && (captive.Holder != aSide || IsDeposedKey(captive.Key)) && captive.How == Captives::State::kHeld && captive.As != Captives::Fate::kVillager)
            all.push_back(JailedOf(captive));
    }
    // The leader first, then players, then whoever has a name
    std::stable_sort(all.begin(), all.end(), [](const Jailed& acA, const Jailed& acB) {
        const auto cWorth = [](const Jailed& acOne) { return acOne.IsLeader ? 3 : acOne.IsPlayer ? 2 : acOne.IsNamed ? 1 : 0; };
        return cWorth(acA) > cWorth(acB);
    });
    return all;
}

std::vector<War::Jailed> War::JailedByUs(uint8_t aSide) const noexcept
{
    std::vector<Jailed> all;
    for (const HeldPlayer& held : m_heldPlayers)
    {
        if (held.Holder == aSide)
            all.push_back(JailedOf(held));
    }
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.Holder == aSide && (captive.Side != aSide || IsDeposedKey(captive.Key)) && captive.How == Captives::State::kHeld && captive.As != Captives::Fate::kVillager)
            all.push_back(JailedOf(captive));
    }
    return all;
}

// ---- Leaders in irons --------------------------------------------------------------------------------------------------------

std::optional<War::Jailed> War::LeaderHeld(uint8_t aSide) const noexcept
{
    const auto it = m_leadersHeld.find(aSide);
    if (it == m_leadersHeld.end())
        return std::nullopt;
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.Key == it->second && captive.How != Captives::State::kWalks)
            return JailedOf(captive);
    }
    return std::nullopt;
}

bool War::IsLeaderKey(const std::string& acKey) const noexcept
{
    return std::any_of(m_leadersHeld.begin(), m_leadersHeld.end(), [&](const auto& acOne) { return acOne.second == acKey; });
}

bool War::CaptureLeader(uint8_t aSide, uint8_t aHolder, size_t aPlace, const std::string& acKey, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || aHolder >= BattleSide::All().size() || aSide == aHolder || acKey.empty())
        return cNo("there's nobody to lock up");
    if (aPlace >= BattleRoad::kPlaces || !HolderOf(aPlace) || (aPlace >= m_cities.size() && SeatOf(aHolder) != aPlace))
        return cNo("only a city or their headquarters has a jail for somebody like that");
    const uint8_t cLord = *HolderOf(aPlace);
    if (cLord == aSide)
        return cNo(std::string(NameOf(aPlace)) + " is their own, they'd walk out of that jail");
    if (cLord != aHolder && GetRelation(cLord, aHolder) != Relation::kAlly)
        return cNo(std::string(NameOf(aPlace)) + " is no friend of yours, they won't lock anybody up for you");
    Lead& lead = m_leads[aSide];
    if (lead.Is == Seat::State::kDead || lead.Is == Seat::State::kHeld || m_captives.Find(acKey))
        return cNo(TitleOf(aSide) + " is nobody who can be locked up now");
    Captives::Captive leader;
    leader.Key = acKey;
    leader.Is = Captives::Kind::kPerson;
    leader.Side = aSide;
    leader.Holder = aHolder;
    leader.City = aPlace;
    leader.Home = BattleRoad::kPlaces;
    leader.As = Captives::Fate::kJail;
    m_captives.LockLeader(std::move(leader));
    m_leadersHeld[aSide] = acKey;
    m_captives.Keep(acKey, true);
    if (Army* pArmy = Find(lead.Army); pArmy && lead.Is == Seat::State::kWithArmy && !BattleSide::All()[aSide].IsNocturnal)
        pArmy->Walk.LoseLord();
    lead.Is = Seat::State::kHeld;
    lead.Army = 0;
    m_news.push_back(TitleOf(aSide) + " is a prisoner of " + BattleSide::All()[aHolder].cpName + ", locked up at " + NameOf(aPlace));
    return true;
}

// He's out, one way or the other
bool War::LeaderEnded(const std::string& acKey, bool aIsDead) noexcept
{
    const auto it = std::find_if(m_leadersHeld.begin(), m_leadersHeld.end(), [&](const auto& acOne) { return acOne.second == acKey; });
    if (it == m_leadersHeld.end())
        return false;
    const uint8_t cSide = it->first;
    m_leadersHeld.erase(it);
    m_captives.Keep(acKey, false);
    if (m_deposed.erase({cSide, std::string()}))
        m_loose.push_back({cSide, std::string(), aIsDead});
    m_leads[cSide].Is = Seat::State::kSits;
    if (aIsDead)
        OnLeaderDead(cSide);
    else
        m_news.push_back(TitleOf(cSide) + " is free again");
    return true;
}

bool War::ReleaseLeader(uint8_t aSide, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cHeld = LeaderHeld(aSide);
    if (!cHeld)
    {
        aWhyNot = "they aren't locked up";
        return false;
    }
    if (const auto it = m_commands.find(acPlayer); !acPlayer.empty() && (it == m_commands.end() || it->second != cHeld->Holder))
    {
        aWhyNot = "only those who hold them can let them go";
        return false;
    }
    const size_t cSeat = SeatOf(aSide);
    m_captives.Free(cHeld->Key, cSeat < BattleRoad::kPlaces ? HoursTo(cHeld->Place, cSeat) : 24.);
    m_news.push_back(std::string(BattleSide::All()[cHeld->Holder].cpName) + " let " + TitleOf(aSide) + " go");
    return LeaderEnded(cHeld->Key, false);
}

uint32_t War::RansomGold(uint8_t aSide) const noexcept
{
    const auto cHeld = LeaderHeld(aSide);
#ifdef TOGETHER_DIPLOMACY // Diplomacy.cpp: how much the two like each other
    if (cHeld)
        return static_cast<uint32_t>(std::max(0., RansomFor(aSide, cHeld->Holder, LeaderRansom())));
#endif
    return static_cast<uint32_t>(LeaderRansom());
}

bool War::RansomLeader(uint8_t aSide, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    const auto cHeld = LeaderHeld(aSide);
    if (!cHeld)
        return cNo("your leader isn't locked up");
    if (!m_treasury.IsOn())
        return cNo("there's no gold in this war");
    const uint8_t cHolder = cHeld->Holder;
    const std::string cThem = BattleSide::All()[cHolder].cpName;
    if (cHolder == aSide)
        return cNo("your own men hold them, let them go at the table");
    // A commander of theirs decides it themselves (and lets them go at their table). Otherwise: who sells people takes the gold,
    // and so does who is short of it
    const bool cIsLed = std::any_of(m_commands.begin(), m_commands.end(), [&](const auto& acOne) { return acOne.second == cHolder; });
    if (cIsLed)
        return cNo(cThem + " have a commander of their own, ask them");
    const double cPrice = RansomGold(aSide);
    double& chest = m_treasury.Of(aSide).Chest;
    if (chest < cPrice)
        return cNo("that takes " + std::to_string(static_cast<int>(cPrice)) + " gold, your chest has " + std::to_string(static_cast<int>(chest)));
#ifdef TOGETHER_DIPLOMACY
    if (!TakesRansom(aSide, cHolder))
        return cNo(cThem + " don't take your gold for them");
#else
    if (!(BattleSide::All()[cHolder].Holds & BattleSide::kBuys) && GetRelation(aSide, cHolder) == Relation::kEnemy && m_treasury.Of(cHolder).Chest >= cPrice)
        return cNo(cThem + " don't take your gold for them");
#endif
    const size_t cSeat = SeatOf(aSide);
    if (!m_captives.Free(cHeld->Key, cSeat < BattleRoad::kPlaces ? HoursTo(cHeld->Place, cSeat) : 24.))
        return cNo("they can't be had right now");
    chest -= cPrice;
    m_treasury.Of(cHolder).Chest += cPrice;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    m_news.push_back(std::string(BattleSide::All()[aSide].cpName) + " bought " + TitleOf(aSide) + " free from " + cThem);
    return LeaderEnded(cHeld->Key, false);
}

// ---- Thieves ------------------------------------------------------------------------------------------------------------------

std::vector<War::Thief> War::ThievesOf(uint8_t aSide) const noexcept
{
    std::vector<Thief> all;
    for (const Thief& thief : m_thieves)
    {
        if (thief.Side == aSide)
            all.push_back(thief);
    }
    return all;
}

std::vector<War::Thief> War::ThievesAt(size_t aPlace) const noexcept
{
    std::vector<Thief> all;
    for (const Thief& thief : m_thieves)
    {
        if (thief.Place == aPlace && thief.Is == Thief::State::kSneaks)
            all.push_back(thief);
    }
    return all;
}

bool War::BuyThief(size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    const auto cOwner = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    if (!cOwner)
        return cNo("nobody holds that place");
    const uint8_t cSide = *cOwner;
    const std::string cName = BattleSide::All()[cSide].cpName;
    if (IsStormed(aPlace))
        return cNo("they fight at " + std::string(NameOf(aPlace)) + ", nobody is to be had there now");
    const auto cAlive = static_cast<uint32_t>(std::count_if(m_thieves.begin(), m_thieves.end(), [&](const Thief& acOne) { return acOne.Side == cSide && acOne.Is != Thief::State::kDead; }));
    if (cAlive >= kThievesMost)
        return cNo(cName + " have " + std::to_string(cAlive) + " thieves already, there are no more to be had");
    if (m_treasury.IsOn())
    {
        double& chest = m_treasury.Of(cSide).Chest;
        if (acPlayer.empty() ? chest < ThiefGold() : !CanPay(cSide, ThiefGold()))
            return cNo("a thief costs " + std::to_string(ThiefGold()) + " gold, the chest of " + cName + " has " + std::to_string(static_cast<int>(chest)) + (acPlayer.empty() ? "" : ". The barracks save up for it now"));
        chest -= ThiefGold();
    }
    if (!acPlayer.empty())
        m_played.insert(cSide);
    Thief thief{};
    thief.Id = ++m_lastThief;
    thief.Side = cSide;
    thief.By = acPlayer;
    thief.From = thief.Place = aPlace;
    if (const auto cMiddle = MiddleOf(aPlace))
        thief.X = static_cast<float>(cMiddle->X), thief.Y = static_cast<float>(cMiddle->Y);
    m_thieves.push_back(std::move(thief));
    return true;
}

bool War::SendThieves(uint8_t aSide, size_t aFrom, size_t aTarget, uint32_t aCount, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || aFrom >= BattleRoad::kPlaces || aTarget >= BattleRoad::kPlaces || !aCount)
        return cNo("nobody knows that place");
    const auto cHeld = HeldOf(aSide);
    const bool cHasSomebody = std::any_of(cHeld.begin(), cHeld.end(), [&](const Jailed& acOne) { return acOne.Place == aTarget; }) ||
                              std::any_of(m_deposed.begin(), m_deposed.end(), [&](const auto& acOne) { return acOne.second.Place == aTarget && GetRelation(aSide, acOne.first.first) == Relation::kAlly; });
    if (!cHasSomebody)
        return cNo(std::string("nobody of yours is held at ") + NameOf(aTarget));
    if (HolderOf(aTarget) == aSide)
        return cNo(std::string(NameOf(aTarget)) + " is yours, you can open that door yourself");
    const BattleRoad* pRoad = aFrom != aTarget && BattleRoad::Of(aTarget, aFrom) ? BattleRoad::Of(aFrom, aTarget) : nullptr;
    if (!pRoad)
        return cNo(std::string("there's no road from ") + NameOf(aFrom) + " to " + NameOf(aTarget));
    const auto cOut = static_cast<uint32_t>(std::count_if(m_thieves.begin(), m_thieves.end(), [&](const Thief& acOne) {
        return acOne.Side == aSide && acOne.Place == aTarget && (acOne.Is == Thief::State::kTravels || acOne.Is == Thief::State::kSneaks);
    }));
    if (cOut >= kThievesAtOnce)
        return cNo(std::to_string(cOut) + " thieves of yours are at " + NameOf(aTarget) + " or on the way there, more would be noticed");
    uint32_t sent = 0;
    const uint32_t cSquad = m_lastThief + 1;
    for (Thief& thief : m_thieves)
    {
        if (sent == aCount || cOut + sent == kThievesAtOnce)
            break;
        if (thief.Side != aSide || thief.Is != Thief::State::kWaits || thief.From != aFrom)
            continue;
        thief.Place = aTarget;
        thief.Squad = cSquad;
        thief.Is = Thief::State::kTravels;
        thief.Way = 0.;
        thief.Seconds = std::max(pRoad->GetLength() - kKeepsOff, pRoad->GetLength() / 2.) / std::max(std::max(m_rules.Road.Pace, 1.) * kPace, kRunsAt);
        ++sent;
    }
    if (!sent)
        return cNo(std::string("no thief waits at ") + NameOf(aFrom) + ", buy one first");
    ++m_lastThief; // the squad's number isn't given to anybody else
    if (!acPlayer.empty())
        m_played.insert(aSide);
    if (sent < aCount)
        aWhyNot = "only " + std::to_string(sent) + (sent == 1 ? " goes" : " go");
    return true;
}

bool War::CallThief(uint32_t aId, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = std::find_if(m_thieves.begin(), m_thieves.end(), [&](const Thief& acOne) { return acOne.Id == aId; });
    if (it == m_thieves.end() || it->Is == Thief::State::kDead)
    {
        aWhyNot = "nobody has heard of that thief any more";
        return false;
    }
    if (it->Is == Thief::State::kWaits || it->Is == Thief::State::kLeaves)
    {
        aWhyNot = it->Is == Thief::State::kWaits ? "they're at home" : "they're on the way home already";
        return false;
    }
    if (!acPlayer.empty())
        m_played.insert(it->Side);
    it->Is = Thief::State::kLeaves;
    return true;
}

double War::ThiefSeenChance(const Thief& acThief, bool aIsGuest) const noexcept
{
    double chance = std::min(kSeenAnyway + kSeenEach * DefendersAt(acThief.Place), kSeenMost);
    if (!IsDaylight())
        chance *= 0.5;
    if (IsRung(acThief.Place))
        chance *= 2.;
    if (IsStormed(acThief.Place))
        chance *= 0.5;
    if (aIsGuest) // a friend's jail: they look after somebody else's prisoner less than after their own
        chance *= 0.5;
    return std::min(chance, kSeenMost);
}

// Gets one of their own, or a friend's, out. False: there's nobody left there
bool War::ThiefFrees(uint32_t aId, const std::string& acKey) noexcept
{
    const auto it = std::find_if(m_thieves.begin(), m_thieves.end(), [&](const Thief& acOne) { return acOne.Id == aId; });
    if (it == m_thieves.end() || it->Is != Thief::State::kSneaks)
        return false;
    std::vector<Jailed> there;
    for (const Jailed& one : HeldOf(it->Side))
    {
        if (one.Place == it->Place)
            there.push_back(one);
    }
    for (uint8_t other = 0; there.empty() && other < m_camps.size(); ++other)
    {
        if (other == it->Side || GetRelation(it->Side, other) != Relation::kAlly)
            continue;
        for (const Jailed& one : HeldOf(other))
        {
            if (one.Place == it->Place)
                there.push_back(one);
        }
    }
    if (!acKey.empty())
        std::erase_if(there, [&](const Jailed& acOne) { return acOne.Key != acKey; });
    if (there.empty())
        return false;
    const Jailed cOne = there.front();
    if (cOne.IsPlayer)
    {
        m_freed.push_back({cOne.Key.substr(1), false});
        m_freedAt[cOne.Key.substr(1)] = m_hours + 1.;
    }
    else
    {
        const size_t cSeat = SeatOf(cOne.Side);
        if (!m_captives.Free(cOne.Key, cSeat < BattleRoad::kPlaces ? HoursTo(cOne.Place, cSeat) : 24.))
            return false;
        if (cOne.IsLeader)
            LeaderEnded(cOne.Key, false);
    }
    it->Got.push_back(cOne.Name);
    return true;
}

void War::ThiefFell(uint32_t aId) noexcept
{
    const auto it = std::find_if(m_thieves.begin(), m_thieves.end(), [&](const Thief& acOne) { return acOne.Id == aId; });
    if (it == m_thieves.end() || it->Is == Thief::State::kDead)
        return;
    it->Is = Thief::State::kDead;
    it->Seconds = kListed;
}

void War::ThievesLeave(uint32_t aSquad) noexcept
{
    uint32_t got = 0, alive = 0;
    const Thief* pOne = nullptr;
    for (Thief& thief : m_thieves)
    {
        if (thief.Squad != aSquad)
            continue;
        got += static_cast<uint32_t>(thief.Got.size());
        pOne = &thief;
        if (thief.Is != Thief::State::kSneaks)
            continue;
        ++alive;
        thief.Is = Thief::State::kLeaves;
    }
    m_shown.erase(aSquad);
    if (!pOne || pOne->Side >= BattleSide::All().size())
        return;
    const std::string cWhose = BattleSide::All()[pOne->Side].cpName, cWhere = NameOf(pOne->Place);
    if (got)
        m_news.push_back("thieves of " + cWhose + " got " + std::to_string(got) + (got == 1 ? " captive" : " captives") + " out at " + cWhere);
    else if (!alive)
        m_news.push_back("thieves of " + cWhose + " were caught at " + cWhere + ", none of them got away");
    else
        m_news.push_back("thieves of " + cWhose + " leave " + cWhere + " with nobody");
}

// Somebody can see them: the game decides from now on what happens to them, not the dice
void War::ShowThieves(uint32_t aSquad, bool aIsShown) noexcept
{
    if (aIsShown)
        m_shown.insert(aSquad);
    else
        m_shown.erase(aSquad);
}

// Where nobody watches, it's decided in one go: who is noticed fights or runs, everybody else gets people out
void War::Strike(uint32_t aSquad) noexcept
{
    std::uniform_real_distribution<double> chance(0., 1.);
    std::vector<uint32_t> squad;
    bool isGuest = false;
    for (const Thief& thief : m_thieves)
    {
        if (thief.Squad != aSquad || thief.Is != Thief::State::kSneaks)
            continue;
        squad.push_back(thief.Id);
        for (const Jailed& one : HeldOf(thief.Side))
            isGuest = isGuest || (one.Place == thief.Place && one.IsGuest);
    }
    bool isAlarm = false;
    for (const uint32_t cId : squad)
    {
        const auto it = std::find_if(m_thieves.begin(), m_thieves.end(), [&](const Thief& acOne) { return acOne.Id == cId; });
        const auto cHeld = HeldOf(it->Side);
        const bool cForLeader = std::any_of(cHeld.begin(), cHeld.end(), [&](const Jailed& acOne) { return acOne.IsLeader && acOne.Place == it->Place; });
        const double cSeen = std::min(ThiefSeenChance(*it, isGuest) * (IsStormed(it->Place) ? kBusyGuards : 1.) * (isAlarm ? kAlarmed : 1.) * (cForLeader ? kWatchedCell : 1.), kSeenMost);
        if (chance(m_random) < cSeen)
        {
            isAlarm = true;
            if (chance(m_random) < kCutDown)
                ThiefFell(cId);
            if (cForLeader)
                break;
            continue;
        }
        for (uint32_t i = 0; i < kEachGets && ThiefFrees(cId); ++i)
        {
        }
    }
    ThievesLeave(aSquad);
}

void War::MoveThieves(double aSeconds) noexcept
{
    const double cPace = std::max(std::max(m_rules.Road.Pace, 1.) * kPace, kRunsAt);
    std::set<uint32_t> strikes;
    for (Thief& thief : m_thieves)
    {
        if (thief.Is == Thief::State::kDead)
        {
            thief.Seconds -= aSeconds;
            continue;
        }
        if (WalkHunter(thief, aSeconds))
            continue;
        const BattleRoad* pRoad = thief.Place != thief.From ? BattleRoad::Of(thief.From, thief.Place) : nullptr;
        const double cLength = pRoad ? pRoad->GetLength() : 0., cStops = std::max(cLength - kKeepsOff, cLength / 2.);
        if (thief.Is == Thief::State::kTravels)
        {
            thief.Way += cPace * aSeconds;
            thief.Seconds = std::max(0., cStops - thief.Way) / cPace;
            if (thief.Way >= cStops)
            {
                thief.Way = cStops;
                thief.Is = Thief::State::kSneaks;
                thief.Seconds = kSneakFor;
            }
        }
        else if (thief.Is == Thief::State::kSneaks)
        {
            if (m_shown.count(thief.Squad))
                continue;
            thief.Seconds -= aSeconds;
            if (thief.Seconds <= 0.)
                strikes.insert(thief.Squad);
        }
        else if (thief.Is == Thief::State::kLeaves)
        {
            thief.Way -= cPace * aSeconds;
            thief.Seconds = std::max(0., thief.Way) / cPace;
            if (thief.Way <= 0.)
            {
                thief.Way = thief.Seconds = 0.;
                thief.Place = thief.From;
                thief.Squad = 0;
                thief.Got.clear();
                thief.Is = Thief::State::kWaits;
            }
        }
        else if (HolderOf(thief.From) != thief.Side)
        {
            // Their place is lost: they get away to where their leader sits, if there's such a place
            const size_t cSeat = SeatOf(thief.Side);
            if (cSeat < BattleRoad::kPlaces && HolderOf(cSeat) == thief.Side)
                thief.From = thief.Place = cSeat;
            else
                thief.Is = Thief::State::kDead, thief.Seconds = kListed;
        }
        if (pRoad && (thief.Is == Thief::State::kTravels || thief.Is == Thief::State::kSneaks || thief.Is == Thief::State::kLeaves))
        {
            const auto cAt = pRoad->At(std::clamp(thief.Way, 0., cLength));
            thief.X = static_cast<float>(cAt.X), thief.Y = static_cast<float>(cAt.Y);
        }
        else if (const auto cMiddle = MiddleOf(thief.From))
            thief.X = static_cast<float>(cMiddle->X), thief.Y = static_cast<float>(cMiddle->Y);
    }
    for (const uint32_t cSquad : strikes)
        Strike(cSquad);
    std::erase_if(m_thieves, [](const Thief& acOne) { return acOne.Is == Thief::State::kDead && acOne.Seconds <= 0.; });
}

void War::SetRescue(uint8_t aSide, bool aIsOn, const std::string& acPlayer) noexcept
{
    if (aSide >= BattleSide::All().size())
        return;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    if (!aIsOn)
    {
        m_rescueOff.insert(aSide);
        return;
    }
    m_rescueOff.erase(aSide);
    std::erase_if(m_rescueAsked, [&](const auto& acOne) { return acOne.first.first == aSide; }); // they look right away
}

uint32_t War::PlayerPrice(const std::string& acAccount) const noexcept
{
    return static_cast<uint32_t>(m_rules.PlayerRansom * (m_commands.count(acAccount) ? 2. : 1.));
}

bool War::RansomPlayer(uint8_t aSide, const std::string& acWho, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    const auto cHeld = HeldAt(acWho);
    if (!cHeld || aSide >= BattleSide::All().size() || SideOf(*cHeld) != std::optional<uint8_t>{aSide} || cHeld->Holder == aSide || cHeld->Holder >= m_camps.size() || m_freedAt.count(acWho))
        return cNo("nobody of yours by that name is held");
    if (!m_treasury.IsOn())
        return cNo("there's no gold in this war");
    const double cPrice = PlayerPrice(acWho);
    double& chest = m_treasury.Of(aSide).Chest;
    if (chest < cPrice)
        return cNo("that takes " + std::to_string(static_cast<int>(cPrice)) + " gold, your chest has " + std::to_string(static_cast<int>(chest)));
    chest -= cPrice;
    m_treasury.Of(cHeld->Holder).Chest += cPrice;
    m_freed.push_back({acWho, true});
    m_freedAt[acWho] = m_hours + 1.;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    m_news.push_back(std::string(BattleSide::All()[aSide].cpName) + " bought one of their own free from " + BattleSide::All()[cHeld->Holder].cpName);
    return true;
}

// Where players lead: one party at a time, the leader first, then players, then soldiers
void War::RescueOurs(uint8_t aSide) noexcept
{
    const auto cHeld = HeldOf(aSide);
    for (const Jailed& one : cHeld)
    {
        if (one.Place >= BattleRoad::kPlaces || HolderOf(one.Place) == aSide)
            continue;
        const auto cKey = std::make_pair(aSide, one.Place);
        if (const auto it = m_rescueAsked.find(cKey); it != m_rescueAsked.end() && m_hours < it->second)
            continue;
        if (std::any_of(m_thieves.begin(), m_thieves.end(), [&](const Thief& acOne) {
                return acOne.Side == aSide && acOne.Place == one.Place && (acOne.Is == Thief::State::kTravels || acOne.Is == Thief::State::kSneaks);
            }))
            continue;
        // Three go for the leader, a player or somebody with a name, for soldiers one for every two of them
        uint32_t there = 0;
        bool isBig = false;
        for (const Jailed& other : cHeld)
        {
            if (other.Place != one.Place)
                continue;
            ++there;
            isBig = isBig || other.IsLeader || other.IsPlayer || other.IsNamed;
        }
        const uint32_t cGo = isBig ? kThievesAtOnce : std::clamp((there + 1) / kEachGets, 1u, kThievesAtOnce);
        const size_t cSeat = SeatOf(aSide) < BattleRoad::kPlaces && HolderOf(SeatOf(aSide)) == aSide ? SeatOf(aSide) : BattleRoad::kPlaces;
        size_t from = BattleRoad::kPlaces;
        double nearest = 1e18;
        for (size_t i = 0; i < m_cities.size(); ++i)
        {
            if (m_cities[i].Owner != aSide || i == one.Place || !BattleRoad::Of(i, one.Place) || !BattleRoad::Of(one.Place, i))
                continue;
            const double cFar = i == cSeat ? 0. : BattleRoad::Of(i, one.Place)->GetLength();
            if (cFar < nearest)
                nearest = cFar, from = i;
        }
        if (from >= BattleRoad::kPlaces)
            continue;
        uint32_t ready = 0;
        for (const Thief& thief : m_thieves)
            ready += thief.Side == aSide && thief.Is == Thief::State::kWaits && thief.From == from;
        std::string why;
        // for soldiers alone the chest keeps something back
        while (ready < cGo && m_treasury.Of(aSide).Chest >= (isBig ? 1. : 1.5) * ThiefGold() && BuyThief(from, {}, why))
            ++ready;
        if (!ready || !SendThieves(aSide, from, one.Place, std::min(ready, cGo), {}, why))
        {
            m_rescueAsked[cKey] = m_hours + 1.;
            continue;
        }
        m_rescueAsked[cKey] = m_hours + (isBig ? kThinksAgain / 2. : kThinksAgain);
        m_rescuesSent.emplace_back(aSide, one.Place);
        spdlog::info("War: thieves of {} set out by themselves for {}", BattleSide::All()[aSide].cpName, NameOf(one.Place));
        return;
    }
}

// Once in a while: a leader nobody plays looks who of theirs is held, and sends thieves, pays or marches
void War::PlanRescues() noexcept
{
    for (auto it = m_leadersHeld.begin(); it != m_leadersHeld.end();)
    {
        Captives::Captive* pCaptive = m_captives.Find(it->second);
        if (!pCaptive) // dead or freed, the word about it is on the way (OnArrestEnded)
        {
            ++it;
            continue;
        }
        const std::string cKey = it->second;
        ++it;
        if (pCaptive->How == Captives::State::kWalks)
        {
            LeaderEnded(cKey, false);
            break; // the map has changed, the rest next time
        }
        pCaptive->As = Captives::Fate::kJail; // whoever has them now: he stays locked up
        m_captives.Keep(cKey, true);
    }
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (IsBeaten(side) || !m_treasury.IsOn())
            continue;
        // Where players lead, only thieves set out by themselves: gold for a leader and marching stay the players' word
        const auto cIsOurs = [&](const HeldPlayer& acOne) { return SideOf(acOne) == std::optional<uint8_t>{side}; };
        if (m_played.count(side) || !PlayerCommanders(side).empty() || std::any_of(m_heldPlayers.begin(), m_heldPlayers.end(), cIsOurs))
        {
            if (IsRescueOn(side))
                RescueOurs(side);
            continue;
        }
        if (BattleSide::All()[side].Decides)
            continue;
        if (const auto it = m_thiefAsked.find(side); it != m_thiefAsked.end() && m_hours < it->second)
            continue;
        const auto cHeld = HeldOf(side);
        if (cHeld.empty())
            continue;
        const Jailed& one = cHeld.front();
        // For a few soldiers nobody takes the risk
        if (!one.IsLeader && !one.IsPlayer && !one.IsNamed && cHeld.size() < 3)
            continue;
        m_thiefAsked[side] = m_hours + kThinksAgain;
        std::string why;
        if (one.IsLeader)
        {
            // Once a day, and only with ten soldiers' gold left over
            if (const auto it = m_boughtBack.find(side); (it == m_boughtBack.end() || m_hours >= it->second) && m_treasury.Of(side).Chest > RansomGold(side) + 10. * m_rules.Money.Fighter)
            {
                m_boughtBack[side] = m_hours + 24.;
                if (RansomLeader(side, {}, why))
                    continue;
            }
            Camp& camp = m_camps[side];
            const bool cCanMarch = !BattleSide::All()[side].IsPeaceful && one.Place < BattleRoad::kPlaces && IsAttackable(one.Place) && !HasTruce(side, one.Holder) && !camp.Goal;
            if (cCanMarch && Believes(side, one.Place) >= Dares(side))
            {
                camp.IsAwake = true;
                camp.Goal = one.Place;
                m_news.push_back(std::string(BattleSide::All()[side].cpName) + " want their leader back, they get ready to march on " + NameOf(one.Place));
                continue;
            }
        }
        if (one.Place >= BattleRoad::kPlaces || HolderOf(one.Place) == side)
            continue;
        const size_t cSeat = SeatOf(side) < BattleRoad::kPlaces && HolderOf(SeatOf(side)) == side ? SeatOf(side) : BattleRoad::kPlaces;
        size_t from = BattleRoad::kPlaces;
        double nearest = 1e18;
        for (size_t i = 0; i < m_cities.size(); ++i)
        {
            if (m_cities[i].Owner != side || i == one.Place || !BattleRoad::Of(i, one.Place) || !BattleRoad::Of(one.Place, i))
                continue;
            const double cFar = i == cSeat ? 0. : BattleRoad::Of(i, one.Place)->GetLength();
            if (cFar < nearest)
                nearest = cFar, from = i;
        }
        if (from >= BattleRoad::kPlaces || m_treasury.Of(side).Chest < 1.5 * ThiefGold())
            continue;
        uint32_t ready = 0;
        for (const Thief& thief : m_thieves)
            ready += thief.Side == side && thief.Is == Thief::State::kWaits && thief.From == from;
        while (ready < kThievesAtOnce && m_treasury.Of(side).Chest >= 1.5 * ThiefGold() && BuyThief(from, {}, why))
            ++ready;
        if (ready)
            SendThieves(side, from, one.Place, ready, {}, why);
    }
}

// ---- The save ------------------------------------------------------------------------------------------------------------------

std::string War::WriteThieves() const noexcept
{
    const auto& sides = BattleSide::All();
    std::string text;
    for (const uint8_t cSide : m_rescueOff)
        text += std::string("norescue ") + sides[cSide].cpKey + "\n";
    for (const auto& [side, key] : m_leadersHeld)
        text += std::string("jailedleader ") + sides[side].cpKey + " " + key + "\n";
    for (const auto& [who, one] : m_deposed)
        text += std::string("deposed ") + sides[who.first].cpKey + " " + std::to_string(one.Place) + " " + (who.second.empty() ? std::string("-") : who.second) + "\n";
    for (const Thief& thief : m_thieves)
    {
        if (thief.Is == Thief::State::kDead)
            continue;
        text += std::string("thief ") + sides[thief.Side].cpKey + " " + PlaceWord(thief.From) + " " + PlaceWord(thief.Hunts ? thief.From : thief.Place) + " " + std::to_string(thief.Id) + " " + std::to_string(thief.Squad) + " " + std::to_string(thief.Hunts ? 0 : static_cast<int>(thief.Is)) + " " + std::to_string(thief.Way) + (thief.By.empty() ? "" : " " + thief.By) + "\n";
    }
    return text;
}

bool War::ReadThieves(const std::vector<std::string>& acWord) noexcept
{
    if (acWord.size() >= 2 && acWord[0] == "norescue")
    {
        if (const auto cOff = BattleSide::Find(acWord[1]); cOff < BattleSide::All().size())
            m_rescueOff.insert(static_cast<uint8_t>(cOff));
        return true;
    }
    if (acWord.size() < 3)
        return false;
    const auto cSide = BattleSide::Find(acWord[1]);
    if (acWord[0] == "jailedleader")
    {
        if (cSide < BattleSide::All().size())
        {
            m_leadersHeld[static_cast<uint8_t>(cSide)] = acWord[2];
            m_captives.Keep(acWord[2], true);
            m_leads[static_cast<uint8_t>(cSide)].Is = Seat::State::kHeld;
        }
        return true;
    }
    if (acWord[0] == "deposed")
    {
        if (cSide < BattleSide::All().size() && acWord.size() >= 4)
        {
            std::string account = acWord[3];
            for (size_t i = 4; i < acWord.size(); ++i)
                account += " " + acWord[i];
            m_deposed[{static_cast<uint8_t>(cSide), account == "-" ? std::string() : account}] = {static_cast<size_t>(std::strtoul(acWord[2].c_str(), nullptr, 10)), account == "-"};
        }
        return true;
    }
    if (acWord[0] != "thief")
        return false;
    const auto cPlaceOf = [](std::string aWord) {
        std::replace(aWord.begin(), aWord.end(), '_', ' ');
        return FindPlace(aWord);
    };
    if (acWord.size() < 8 || cSide >= BattleSide::All().size() || cPlaceOf(acWord[2]) >= BattleRoad::kPlaces || cPlaceOf(acWord[3]) >= BattleRoad::kPlaces)
        return true;
    Thief thief{};
    thief.Side = static_cast<uint8_t>(cSide);
    thief.From = cPlaceOf(acWord[2]);
    thief.Place = cPlaceOf(acWord[3]);
    thief.Id = static_cast<uint32_t>(std::max(1., std::strtod(acWord[4].c_str(), nullptr)));
    thief.Squad = static_cast<uint32_t>(std::max(0., std::strtod(acWord[5].c_str(), nullptr)));
    thief.Is = static_cast<Thief::State>(static_cast<uint8_t>(std::clamp(std::strtod(acWord[6].c_str(), nullptr), 0., 3.)));
    thief.Way = std::max(0., std::strtod(acWord[7].c_str(), nullptr));
    thief.Seconds = thief.Is == Thief::State::kSneaks ? kSneakFor : 0.;
    if (acWord.size() > 8)
        thief.By = acWord[8];
    if (const auto cMiddle = MiddleOf(thief.From))
        thief.X = static_cast<float>(cMiddle->X), thief.Y = static_cast<float>(cMiddle->Y);
    m_lastThief = std::max({m_lastThief, thief.Id, thief.Squad});
    m_thieves.push_back(std::move(thief));
    return true;
}

void War::GoForPrisoners(uint8_t aSide, size_t aPlace, bool aIsOn, const std::string& acPlayer) noexcept
{
    constexpr double kRemembers = 72.; // hours of the game
    if (aSide >= BattleSide::All().size() || aPlace >= BattleRoad::kPlaces)
        return;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    if (aIsOn)
        m_jailbreaks[{aSide, aPlace}] = {m_hours + kRemembers, -1., 0};
    else
        m_jailbreaks.erase({aSide, aPlace});
}

// Everybody of theirs or of their allies who is locked up there gets out. How many
uint32_t War::OpenCells(uint8_t aSide, size_t aPlace) noexcept
{
    std::vector<Jailed> there;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (side != aSide && GetRelation(aSide, side) != Relation::kAlly)
            continue;
        for (const Jailed& one : HeldOf(side))
        {
            if (one.Place == aPlace && one.Holder != aSide)
                there.push_back(one);
        }
    }
    uint32_t out = 0;
    for (const Jailed& one : there)
    {
        if (one.IsPlayer)
        {
            const std::string cAccount = one.Key.substr(1);
            if (m_freedAt.count(cAccount))
                continue;
            m_freed.push_back({cAccount, false});
            m_freedAt[cAccount] = m_hours + 1.;
        }
        else
        {
            const size_t cSeat = SeatOf(one.Side);
            if (!m_captives.Free(one.Key, cSeat < BattleRoad::kPlaces ? HoursTo(one.Place, cSeat) : 24.))
                continue;
            if (one.IsLeader)
                LeaderEnded(one.Key, false);
        }
        ++out;
    }
    return out;
}

void War::WatchJailbreaks() noexcept
{
    constexpr double kBreaksIn = 0.25; // hours of fighting at least before they reach the cells
    for (auto it = m_jailbreaks.begin(); it != m_jailbreaks.end();)
    {
        const auto [cSide, cPlace] = it->first;
        Jailbreak& plan = it->second;
        uint32_t attackers = 0;
        for (const Army& army : m_armies)
        {
            if (army.Side == cSide && army.To == cPlace && army.Is == State::kSiege && army.Why == Purpose::kAttack)
                attackers += army.Left.value_or(army.Walk.GetAlive());
        }
        if (!attackers)
        {
            plan.Since = -1.;
            it = m_hours > plan.Until ? m_jailbreaks.erase(it) : std::next(it);
            continue;
        }
        const std::string cWho = std::string("A commander of ") + BattleSide::All()[cSide].cpName + ": ";
        if (plan.Since < 0.)
        {
            plan.Since = m_hours;
            plan.Defenders = DefendersAt(cPlace);
            m_briefings.push_back({cSide, cPlace, cPlace, {cWho + "Check the jails! Through the gates, cut a way to the cells!"}});
            ++it;
            continue;
        }
        // The upper hand: as many as still stand against them, and those are fewer than they were by far, or half as many as they are
        const uint32_t cNow = DefendersAt(cPlace);
        if (m_hours - plan.Since < kBreaksIn || attackers < cNow || (cNow * 10 > plan.Defenders * 6 && attackers < cNow * 2))
        {
            ++it;
            continue;
        }
        if (const uint32_t cOut = OpenCells(cSide, cPlace))
        {
            m_briefings.push_back({cSide, cPlace, cPlace, {cWho + "The cells are open. Get them out of here!"}});
            m_news.push_back(std::string(BattleSide::All()[cSide].cpName) + " broke into the jail of " + NameOf(cPlace) + ": " + std::to_string(cOut) + (cOut == 1 ? " is free" : " are free"));
        }
        it = m_jailbreaks.erase(it);
    }
}
