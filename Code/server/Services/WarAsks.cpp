// Commanders who ask a player for help, offer theirs, warn them and answer when they're asked, and how a commander in front of a
// place decides when to go in (31/12/2026). See WarAsks.h.
#include "War.h"

#include <Structs/BattleRoad.h>
#include <Structs/BattleSide.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
constexpr double kLooksEvery = 10., kAmongEvery = 30.;
constexpr double kClose = 600.;        // seconds: an army that is that near is something to ask about
constexpr double kNearBy = 30000.;     // units: who is that close knows of an army, and may offer their men
constexpr double kThere = 9000.;       // a player that close to the place has come
constexpr double kRunPace = 400.;     // units a second: a player who is on the way
constexpr double kBackupReach = 900.; // seconds on foot: further away a player is told there is nobody
constexpr double kAllyReach = 1500.;  // and an allied commander is asked from as far as this
constexpr double kRiderPace = 700.;    // units a second, for the time a courier takes when no road is known
constexpr uint32_t kSendsMen = 8;      // a commander with fewer keeps them
// In front of a place
constexpr double kEnough = 0.85;       // of what stands against them: they go in
constexpr double kHopeless = 0.4;      // below this they go home
constexpr double kPatience = 420.;     // seconds they wait for others at the most
constexpr double kLeadersWord = 1800.; // where a player is in the side, hopeless men wait that long before they give up
constexpr double kForYou = 600.;       // and for a player who said yes
constexpr double kThinking = 60.;      // and for one who hasn't answered yet
constexpr double kLooks = 90.;         // and so long when nobody is coming
constexpr double kEnoughSent = 0.6;    // the same for those a player sent: he has a reason
constexpr double kPatienceFed = 1200.; // while men who were sent after him are still on their way
constexpr double kSureThing = 1.6;     // with that much they break a camp they were told to make
constexpr double kFromThere = 30000.;  // units before the place: from there a camp can be broken

double Flat(double aX, double aY, double bX, double bY) noexcept { return std::hypot(aX - bX, aY - bY); }

size_t NearestPlace(double aX, double aY) noexcept
{
    size_t best = BattleRoad::kPlaces;
    double least = std::numeric_limits<double>::max();
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        const auto cMiddle = War::MiddleOf(i);
        if (cMiddle && Flat(cMiddle->X, cMiddle->Y, aX, aY) < least)
            least = Flat(cMiddle->X, cMiddle->Y, aX, aY), best = i;
    }
    return best;
}

const char* TowardsOf(double aX, double aY) noexcept // where something lies, seen from a player. North is +Y
{
    if (std::abs(aX) > std::abs(aY))
        return aX > 0. ? "the east" : "the west";
    return aY > 0. ? "the north" : "the south";
}

bool IsFriend(const War& acWar, uint8_t aOne, uint8_t aOther) noexcept
{
    return aOne == aOther || acWar.GetRelation(aOne, aOther) == War::Relation::kAlly;
}

// Who says yes may take that place himself: it goes on their own path (the army's War::AddToPath, from update 63 on)
template <class W> void Expect(W& aWar, uint8_t aSide, const std::string& acAccount, size_t aPlace)
{
    if constexpr (requires { aWar.AddToPath(aSide, acAccount, static_cast<uint8_t>(aPlace)); })
        aWar.AddToPath(aSide, acAccount, static_cast<uint8_t>(aPlace));
}

// "75 Imperials", but "5 of Whiterun's men" and "12 of the Forsworn"
std::string HeadCount(uint32_t aCount, uint8_t aSide)
{
    const std::string cMen = BattleSide::All()[aSide].cpMen;
    return std::to_string(aCount) + (cMen.starts_with("the ") || cMen.starts_with("Whiterun's") ? " of " : " ") + cMen;
}

std::string Minutes(double aSeconds)
{
    const int cCount = std::max(1, static_cast<int>(std::lround(aSeconds / 60.)));
    return std::to_string(cCount) + (cCount == 1 ? " minute" : " minutes");
}
} // namespace

// ---- A commander in front of a place ---------------------------------------------------------------------------------

uint32_t War::WantsOf(uint32_t aArmy) const noexcept
{
    const auto it = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Id == aArmy; });
    return it == m_armies.end() || it->Is != State::kMarch ? 0 : it->Wants;
}

bool War::IsSent(const Army& acArmy) const noexcept
{
    bool isSent = false;
    for (const auto& [order, issued] : m_issued)
    {
        if (issued.Army != acArmy.Id)
            continue;
        if (!issued.Cmd.To.empty())
            return false;
        isSent |= !issued.Cmd.Player.empty() && issued.Cmd.What == Command::Kind::kAttack;
    }
    return isSent;
}

bool War::HoldsBack(Army& aArmy) noexcept
{
    auto& since = m_asks.Since;
    aArmy.Wants = 0;
    const bool cIsSent = aArmy.IsFriend && aArmy.Why == Purpose::kAttack && IsSent(aArmy);
    // Those a player leads do as the player does, and helpers of players aren't held back
    if (aArmy.Why != Purpose::kAttack || (aArmy.IsFriend && !cIsSent) || !m_rules.Battles.IsOn || aArmy.To >= BattleRoad::kPlaces)
        return false;
    if (cIsSent && (aArmy.IsUrged || aArmy.Rally)) // told again, or they have met the others and storm it together
    {
        since.erase(aArmy.Id);
        return false;
    }
    if (aArmy.Own.IsForced) // sent in by hand, whatever he thinks of it
        return false;
    if (aArmy.Plan.Takes == BattlePlan::On::kInvade) // their leader said: every one of them, however strong
        return false;
    for (const Commander& one : CommandersOf(aArmy.Side))
    {
        if (one.Army == aArmy.Id && !one.Leader.empty())
            return false;
    }
    if (!TownAt(aArmy.To))
        return false;
    double mine = ForceOf(aArmy), soon = 0., soonest = 0.;
    const Army* pLate = nullptr;
    const auto cStarted = since.find(aArmy.Id);
    const double cWaited = cStarted == since.end() ? 0. : m_asks.Now - cStarted->second;
    for (const Army& other : m_armies)
    {
        if (other.Id == aArmy.Id || other.To != aArmy.To || other.Why != Purpose::kAttack || (other.Side != aArmy.Side && GetRelation(other.Side, aArmy.Side) != Relation::kAlly))
            continue;
        if (other.Is == State::kSiege) // they're in already, we don't stand and watch
        {
            since.erase(aArmy.Id);
            return false;
        }
        if (other.Is != State::kMarch || !other.Walk.IsOn() || other.Waits > 0.)
            continue;
        const double cIn = TimeOf(other);
        if (cIn < 30.)
            mine += ForceOf(other);
        else if (cIn <= kPatience - cWaited)
        {
            soon += ForceOf(other);
            if (!pLate || cIn < soonest)
                pLate = &other, soonest = cIn;
        }
    }
    const double cFoe = ForceAt(aArmy.To);
    // A player who said yes is waited for, unless it's a sure thing without him; one who is still asked, for a moment
    for (const WarAsks::Ask& ask : m_asks.GetAsks())
    {
        const bool cSaidYes = ask.Now == WarAsks::State::kAccepted && !ask.Came && m_asks.Now < ask.Waits;
        const bool cThinks = ask.Now == WarAsks::State::kOpen && ask.Seconds > WarAsks::kAnswers - kThinking;
        if (ask.Army == aArmy.Id && (cSaidYes || cThinks) && cFoe > 0. && mine < kSureThing * cFoe)
        {
            aArmy.Says = cSaidYes ? "We hold out here until you're with us." : "We wait a moment for an answer.";
            return true;
        }
    }
    if (cFoe <= 0. || mine >= (cIsSent && cStarted == since.end() ? kEnoughSent : kEnough) * cFoe)
    {
        if (cStarted != since.end())
        {
            since.erase(aArmy.Id);
            aArmy.Says = std::string("Now is the time. Into ") + NameOf(aArmy.To) + "!";
        }
        return false;
    }
    if (cStarted == since.end())
    {
        since[aArmy.Id] = m_asks.Now;
        // What he lacks he asks his leader for, once in front of every place
        const uint32_t cMen = aArmy.Walk.GetAlive();
        const double cEach = cMen ? ForceOf(aArmy) / cMen : 0.;
        if (const double cLacks = kEnough * cFoe - mine - soon; cLacks > 0. && cEach > 0. && !aArmy.Follows && !cIsSent)
            m_hungry[aArmy.Id] = static_cast<uint32_t>(std::clamp(std::ceil(cLacks / cEach * 1.1), 5., 150.));
        if (cIsSent)
            m_news.push_back("the commander of " + HeadCount(cMen, aArmy.Side) + " waits outside " + NameOf(aArmy.To) + ": too many of them there. Send him more men, or tell him again and he goes in");
    }
    if (const uint32_t cMen = aArmy.Walk.GetAlive(); cIsSent && cMen)
        aArmy.Wants = static_cast<uint32_t>(std::clamp(std::ceil((kEnough * cFoe - mine) / (ForceOf(aArmy) / cMen)), 1., 150.));
    // Men run after him, or a courier rides to him with what he should do
    const bool cIsHelped = !FeedsOf(aArmy.Id).empty() || std::any_of(m_riding.begin(), m_riding.end(), [&](const auto& acOne) { return acOne.second.Army == aArmy.Id; });
    if (cWaited < (cIsSent && cIsHelped ? kPatienceFed : kPatience) && (pLate || cIsSent || cWaited < kLooks))
    {
        aArmy.Says = pLate ? "Too many of them. We wait out here for " + HeadCount(pLate->Walk.GetAlive(), pLate->Side) + ", " + Minutes(soonest) + " away."
                           : cIsSent ? "There are too many of them in there. We wait out here for " + std::to_string(aArmy.Wants) + " more men, or for the order to go in."
                                     : std::string("There are too many of them behind those walls. We wait out here and look.");
        return true;
    }
    // A leader who is a player may still send help or call them back
    if (mine < kHopeless * cFoe && m_played.count(aArmy.Side) && cWaited < kLeadersWord)
    {
        aArmy.Says = "Far too many of them for us. We wait out here for help, or for word to come home.";
        return true;
    }
    since.erase(aArmy.Id);
    aArmy.Wants = 0;
    aArmy.IsUrged = cIsSent; // he has waited long enough, once
    if (mine < kHopeless * cFoe && !cIsSent)
    {
        m_news.push_back(HeadCount(aArmy.Walk.GetAlive(), aArmy.Side) + " won't throw their lives away at " + NameOf(aArmy.To) + " and go home");
        TurnHome(aArmy, std::string("We can't take ") + NameOf(aArmy.To) + " like this. We go home.");
        return true;
    }
    aArmy.Says = std::string("We have waited long enough. Into ") + NameOf(aArmy.To) + "!";
    return false;
}

// Men who were told to wait in front of a place: their commander goes in all the same when it's the moment
bool War::Strikes(const Army& acArmy) const noexcept
{
    if (acArmy.Why != Purpose::kAttack || (acArmy.IsFriend && !IsSent(acArmy)) || acArmy.To >= BattleRoad::kPlaces || !acArmy.Walk.IsOn() || acArmy.Walk.GetRoad().GetLength() - acArmy.Walk.GetWay() > kFromThere)
        return false;
    for (const Commander& one : CommandersOf(acArmy.Side))
    {
        if (one.Army == acArmy.Id && !one.Leader.empty())
            return false;
    }
    if (std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acOther) { return acOther.Id != acArmy.Id && acOther.To == acArmy.To && acOther.Is == State::kSiege && (acOther.Side == acArmy.Side || GetRelation(acOther.Side, acArmy.Side) == Relation::kAlly); }))
        return true;
    const double cFoe = ForceAt(acArmy.To);
    return cFoe > 0. && ForceOf(acArmy) >= kSureThing * cFoe;
}

// ---- Asking ----------------------------------------------------------------------------------------------------------

const WarAsks::Player* WarAsks::Find(const std::string& acAccount) const noexcept
{
    const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Player& acOne) { return acOne.Account == acAccount; });
    return it == m_players.end() ? nullptr : &*it;
}

void WarAsks::Put(War& aWar, const Player& acPlayer, Ask aAsk) noexcept
{
    aAsk.Id = ++m_last;
    aAsk.To = acPlayer.Account;
    m_next[acPlayer.Account] = Now + kRest;
    m_told[{acPlayer.Account, aAsk.Place}] = Now + kSame;
    double x = 0., y = 0.;
    if (const auto cAt = aAsk.Army ? aWar.WhereIs(aAsk.Army) : std::nullopt)
        x = cAt->X, y = cAt->Y, aAsk.From = NearestPlace(x, y);
    else if (const auto cMiddle = War::MiddleOf(aAsk.From))
        x = cMiddle->X, y = cMiddle->Y;
    if (Flat(x, y, acPlayer.X, acPlayer.Y) < kNear)
    {
        aAsk.Now = State::kOpen;
        aAsk.Seconds = kAnswers;
        Hear(aWar, aAsk);
    }
    else
    {
        aAsk.Now = State::kRides;
        aAsk.Seconds = Flat(x, y, acPlayer.X, acPlayer.Y) / kRiderPace + 10.;
        m_couriers.push_back({aAsk.Id, aAsk.Side, aAsk.From, NearestPlace(acPlayer.X, acPlayer.Y)});
    }
    m_asks.push_back(std::move(aAsk));
}

void WarAsks::Hear(War&, Ask& aAsk) noexcept
{
    Tell(aAsk.To, aAsk.By, aAsk.Text + " (Page Up: yes, Page Down: no)");
}

void WarAsks::Arrived(War& aWar, uint32_t aAsk, bool aIsThere) noexcept
{
    const auto it = std::find_if(m_asks.begin(), m_asks.end(), [&](const Ask& acOne) { return acOne.Id == aAsk && acOne.Now == State::kRides; });
    if (it == m_asks.end())
        return;
    if (!aIsThere) // the courier is dead, nobody ever hears of it
    {
        m_asks.erase(it);
        return;
    }
    const auto& armies = std::as_const(aWar).GetArmies();
    if (std::none_of(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return acArmy.Why == War::Purpose::kAttack && acArmy.To == it->Place && acArmy.Is <= War::State::kSiege; }))
    {
        Tell(it->To, it->By, std::string("It was over at ") + War::NameOf(it->Place) + " before my courier found you.");
        m_asks.erase(it);
        return;
    }
    it->Now = State::kOpen;
    it->Seconds = kAnswers;
    Hear(aWar, *it);
}

std::vector<WarAsks::Mark> WarAsks::MarksOf(const std::string& acAccount) const noexcept
{
    std::vector<Mark> all;
    for (const Ask& ask : m_asks)
    {
        if (ask.To == acAccount && ask.Now != State::kRides)
            all.push_back({ask.Id, ask.Is, ask.Now, ask.Side, ask.Place, static_cast<uint32_t>(std::max(0., ask.Seconds)), ask.By});
    }
    return all;
}

// What one player should be asked now, the most pressing first. And what comes for them
void WarAsks::Look(War& aWar, const Player& acPlayer) noexcept
{
    const uint8_t cSide = acPlayer.Side;
    const auto& armies = std::as_const(aWar).GetArmies();
    // The friends' commanders, once for all of it
    std::vector<War::Officer> officers;
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (IsFriend(aWar, cSide, side))
        {
            const auto cTheirs = aWar.OfficersOf(side);
            officers.insert(officers.end(), cTheirs.begin(), cTheirs.end());
        }
    }
    const auto cAtHome = [&](size_t aPlace) -> const War::Officer* {
        const War::Officer* pBest = nullptr;
        for (const War::Officer& one : officers)
        {
            if (!one.Army && one.Home == aPlace && (!pBest || one.Men > pBest->Men))
                pBest = &one;
        }
        return pBest;
    };
    const auto cWith = [&](uint32_t aArmy) -> const War::Officer* {
        const War::Officer* pBest = nullptr;
        for (const War::Officer& one : officers)
        {
            if (one.Army == aArmy && (!pBest || one.Men > pBest->Men))
                pBest = &one;
        }
        return pBest;
    };
    const auto cIsComing = [&](const War::Army& acArmy, size_t aPlace) {
        return acArmy.Why == War::Purpose::kAttack && acArmy.To == aPlace && (acArmy.Is == War::State::kSiege || (acArmy.Is == War::State::kMarch && acArmy.Waits <= 0. && aWar.TimeOf(acArmy) < kClose));
    };

    // Enemies on their way near the player: whoever of theirs is close says so
    for (const War::Army& army : armies)
    {
        if (army.Why != War::Purpose::kAttack || army.Is != War::State::kMarch || army.Waits > 0. || IsFriend(aWar, cSide, army.Side) || m_warned.count({acPlayer.Account, army.Id}))
            continue;
        const auto cAt = aWar.WhereIs(army.Id);
        if (!cAt || Flat(cAt->X, cAt->Y, acPlayer.X, acPlayer.Y) > kNearBy)
            continue;
        const auto cTheirs = aWar.HolderOf(army.To);
        if (!cTheirs || !IsFriend(aWar, cSide, *cTheirs))
            continue;
        const size_t cBy = NearestPlace(acPlayer.X, acPlayer.Y);
        const War::Officer* pWho = cAtHome(cBy);
        m_warned.insert({acPlayer.Account, army.Id});
        Tell(acPlayer.Account, pWho ? aWar.OfficerName(pWho->Id) : std::string("A scout"),
             HeadCount(army.Walk.GetAlive(), army.Side) + " are coming from " + TowardsOf(cAt->X - acPlayer.X, cAt->Y - acPlayer.Y) + ", they march on " + War::NameOf(army.To) + ".");
        break;
    }

    size_t accepted = 0;
    for (const Ask& ask : m_asks)
    {
        if (ask.To != acPlayer.Account)
            continue;
        if (ask.Now != State::kAccepted)
            return; // one is waiting already
        ++accepted;
    }
    if (accepted >= kMostAccepted || (m_next.count(acPlayer.Account) && Now < m_next[acPlayer.Account]))
        return;

    Ask best{};
    double score = 0.;
    const auto cOffer = [&](double aScore, size_t aPlace, const Ask& acAsk) {
        const auto cBefore = m_told.find({acPlayer.Account, aPlace});
        const auto cMiddle = War::MiddleOf(aPlace);
        if (!cMiddle || (cBefore != m_told.end() && Now < cBefore->second) || std::any_of(m_asks.begin(), m_asks.end(), [&](const Ask& acOne) { return acOne.To == acPlayer.Account && acOne.Place == aPlace; }))
            return;
        const double cScore = aScore - Flat(cMiddle->X, cMiddle->Y, acPlayer.X, acPlayer.Y) / 200000.;
        if (cScore > score)
            score = cScore, best = acAsk;
    };

    // A friend's place that can't hold alone
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = aWar.HolderOf(place);
        if (!cHolder || !IsFriend(aWar, cSide, *cHolder))
            continue;
        const War::City* pTown = std::as_const(aWar).TownAt(place);
        double foe = 0.;
        uint32_t men = 0;
        uint8_t who = 0;
        bool isIn = false;
        for (const War::Army& army : armies)
        {
            if (!cIsComing(army, place) || IsFriend(aWar, army.Side, *cHolder) || (army.Is != War::State::kSiege && !(pTown && pTown->Warned >= 0.) && !army.Told.count(acPlayer.Name)))
                continue;
            foe += aWar.ForceOf(army);
            men += army.Walk.GetAlive();
            who = army.Side;
            isIn |= army.Is == War::State::kSiege;
        }
        if (!men)
            continue;
        const double cOwn = aWar.ForceAt(place);
        if (foe < cOwn * 0.7)
            continue;
        const War::Officer* pWho = cAtHome(place);
        Ask ask{};
        ask.Side = *cHolder;
        ask.Officer = pWho ? pWho->Id : 0u;
        ask.By = pWho ? aWar.OfficerName(pWho->Id) : std::string("The commander at ") + War::NameOf(place);
        ask.Is = What::kDefend;
        ask.Place = ask.From = place;
        ask.Text = HeadCount(men, who) + (isIn ? " are in " : " are marching on ") + War::NameOf(place) + ". Fall back and defend it with us.";
        cOffer(3. + std::min(foe / std::max(cOwn, 1.), 2.), place, ask);
    }

    // A friend's army that has a hard fight in front of it
    for (const War::Army& army : armies)
    {
        if (army.Why != War::Purpose::kAttack || !IsFriend(aWar, cSide, army.Side) || army.To >= BattleRoad::kPlaces || !(army.Is == War::State::kSiege || cIsComing(army, army.To)))
            continue;
        const War::Officer* pWho = cWith(army.Id);
        if (!pWho)
            continue;
        const double cFoe = aWar.ForceAt(army.To), cMine = aWar.ForceOf(army);
        const uint32_t cLeft = static_cast<uint32_t>(army.Left.value_or(army.Walk.GetAlive()));
        const bool cIsLosing = army.Is == War::State::kSiege && army.Sent && cLeft * 10u < army.Sent * 6u;
        if (!cIsLosing && cMine >= cFoe * 1.5)
            continue;
        Ask ask{};
        ask.Side = army.Side;
        ask.Officer = pWho->Id;
        ask.Army = army.Id;
        ask.By = aWar.OfficerName(pWho->Id);
        ask.Is = cIsLosing ? What::kRelieve : What::kAttack;
        ask.Place = ask.From = army.To;
        ask.Text = cIsLosing ? "We are being cut down at " + std::string(War::NameOf(army.To)) + ", " + std::to_string(cLeft) + " of us are left. Come to our aid!"
                             : "We march on " + std::string(War::NameOf(army.To)) + " with " + std::to_string(cLeft) + (cLeft == 1 ? " man" : " men") + ". Join us on our front.";
        cOffer(cIsLosing ? 4.5 : 2. + std::min(cFoe / std::max(cMine, 1.), 1.5), army.To, ask);
    }

    // Somebody close with men to spare offers them for the fight the player is at
    if (score <= 0.)
    {
        size_t front = BattleRoad::kPlaces;
        double closest = 40000.;
        for (const War::Army& army : armies)
        {
            if (army.Why != War::Purpose::kAttack || army.Is > War::State::kSiege || army.To >= BattleRoad::kPlaces)
                continue;
            const auto cHolder = aWar.HolderOf(army.To);
            if (!IsFriend(aWar, cSide, army.Side) && !(cHolder && IsFriend(aWar, cSide, *cHolder)))
                continue;
            const auto cMiddle = War::MiddleOf(army.To);
            if (cMiddle && Flat(cMiddle->X, cMiddle->Y, acPlayer.X, acPlayer.Y) < closest)
                closest = Flat(cMiddle->X, cMiddle->Y, acPlayer.X, acPlayer.Y), front = army.To;
        }
        for (const War::Officer& one : officers)
        {
            if (front >= BattleRoad::kPlaces || one.Army || one.Home == front || one.Home >= BattleRoad::kPlaces || one.Men < kSendsMen || one.IsCouncil)
                continue;
            const auto cMiddle = War::MiddleOf(one.Home);
            if (!cMiddle || Flat(cMiddle->X, cMiddle->Y, acPlayer.X, acPlayer.Y) > kNearBy || std::any_of(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return cIsComing(acArmy, one.Home); }))
                continue;
            Ask ask{};
            ask.Side = one.Side;
            ask.Officer = one.Id;
            ask.By = aWar.OfficerName(one.Id);
            ask.Is = What::kOffer;
            ask.Place = front;
            ask.From = one.Home;
            ask.Text = "I have " + std::to_string(one.Men) + " men with nothing to do. Say the word and we join you at " + War::NameOf(front) + ".";
            cOffer(1., front, ask);
            break;
        }
    }

    if (score > 0.)
        Put(aWar, acPlayer, std::move(best));
}

// Those who have said yes: whether they came, and when it's over
void WarAsks::Watch(War& aWar) noexcept
{
    std::erase_if(m_asks, [&](Ask& aAsk) {
        const Player* pPlayer = Find(aAsk.To);
        if (!pPlayer)
            return true; // they're gone
        if (aAsk.Now == State::kRides)
            return false;
        const War::Army* pArmy = aAsk.Army ? aWar.Find(aAsk.Army) : nullptr;
        const bool cIsOn = std::any_of(std::as_const(aWar).GetArmies().begin(), std::as_const(aWar).GetArmies().end(), [&](const War::Army& acArmy) {
            return acArmy.Why == War::Purpose::kAttack && acArmy.To == aAsk.Place && acArmy.Is <= War::State::kSiege;
        });
        if (aAsk.Now == State::kOpen)
        {
            if (cIsOn && aAsk.Seconds > 0.)
                return false;
            Tell(aAsk.To, aAsk.By, cIsOn ? "We couldn't wait for your answer." : "Never mind, it's over.");
            return true;
        }
        if (const auto cMiddle = War::MiddleOf(aAsk.Place); cMiddle && Flat(cMiddle->X, cMiddle->Y, pPlayer->X, pPlayer->Y) < kThere)
            aAsk.Came = true;
        if (pArmy)
        {
            if (const auto cAt = aWar.WhereIs(aAsk.Army); cAt && Flat(cAt->X, cAt->Y, pPlayer->X, pPlayer->Y) < kNear)
                aAsk.Came = true;
        }
        if (cIsOn && aAsk.Seconds > 0.)
            return false;
        if (aAsk.Is != What::kOffer && !aAsk.Came && Now < aAsk.Due)
            Tell(aAsk.To, aAsk.By, std::string("It's over at ") + War::NameOf(aAsk.Place) + " already. Never mind.");
        else if (aAsk.Is != What::kOffer)
        {
            const auto cHad = aWar.GetStandings().find({aAsk.Side, aAsk.To});
            const int cNow = cHad == aWar.GetStandings().end() ? 0 : cHad->second;
            aWar.SetStanding(aAsk.Side, aAsk.To, static_cast<int8_t>(std::clamp(cNow + (aAsk.Came ? 5 : -5), -100, 100)));
            Tell(aAsk.To, aAsk.By, aAsk.Came ? "You came when we asked. We won't forget it." : std::string("We waited for you at ") + War::NameOf(aAsk.Place) + ".");
        }
        return true;
    });
}

std::string WarAsks::Answer(War& aWar, const std::string& acAccount, uint32_t aAsk, bool aIsYes) noexcept
{
    const auto it = std::find_if(m_asks.begin(), m_asks.end(), [&](const Ask& acOne) { return acOne.To == acAccount && acOne.Now == State::kOpen && (!aAsk || acOne.Id == aAsk); });
    if (it == m_asks.end())
        return "Nobody waits for an answer from you.";
    const std::string cBy = it->By;
    const Player* const pPlayer = Find(acAccount);
    if (!aIsYes)
    {
        m_asks.erase(it);
        return cBy + ": Understood. We'll manage.";
    }
    std::string said = cBy + ": Good. " + War::NameOf(it->Place) + " is marked on your map.";
    if (it->Is == What::kOffer)
    {
        // Their own order: the men march there as anybody of theirs does
        const auto cHolder = aWar.HolderOf(it->Place);
        War::Command command{};
        command.What = cHolder && IsFriend(aWar, it->Side, *cHolder) ? War::Command::Kind::kReinforce : War::Command::Kind::kAttack;
        command.Side = it->Side;
        command.From = static_cast<uint8_t>(it->From);
        command.Target = static_cast<uint8_t>(it->Place);
        command.Officers = {it->Officer};
        std::string why;
        if (!aWar.Carry(command, why, 0, false))
        {
            m_asks.erase(it);
            return cBy + ": I can't after all, " + (why.empty() ? std::string("something has come up") : why) + ".";
        }
        said = cBy + ": We're on our way to " + War::NameOf(it->Place) + ".";
    }
    Expect(aWar, pPlayer ? pPlayer->Side : it->Side, acAccount, it->Place);
    it->Now = State::kAccepted;
    it->Seconds = kHolds;
    if (const War::Army* pArmy = it->Army ? aWar.Find(it->Army) : nullptr; pArmy && pArmy->Is == War::State::kMarch && it->Is != What::kDefend)
        said = cBy + ": Good. We'll wait for you outside " + War::NameOf(it->Place) + ". It's marked on your map.";
    const auto cMiddle = War::MiddleOf(it->Place);
    it->Due = Now + 90. + (pPlayer && cMiddle ? Flat(cMiddle->X, cMiddle->Y, pPlayer->X, pPlayer->Y) / kRunPace : 0.);
    it->Waits = std::min(it->Due, Now + kForYou);
    return said;
}

std::string WarAsks::Backup(War& aWar, const std::string& acAccount) noexcept
{
    const Player* pPlayer = Find(acAccount);
    if (!pPlayer)
        return "You serve no side, nobody would come.";
    if (m_backupAt.count(acAccount) && Now < m_backupAt[acAccount])
        return "Your last call for help is still going round.";
    const size_t cTo = NearestPlace(pPlayer->X, pPlayer->Y);
    if (cTo >= BattleRoad::kPlaces)
        return "Nobody knows where you are.";
    const auto cHolder = aWar.HolderOf(cTo);
    const auto& armies = std::as_const(aWar).GetArmies();
    struct Near
    {
        War::Officer Who;
        double Seconds;
        double Away;
    };
    std::vector<Near> all;
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (!IsFriend(aWar, pPlayer->Side, side))
            continue;
        for (const War::Officer& one : aWar.OfficersOf(side))
        {
            if (one.Army || one.Home >= BattleRoad::kPlaces || one.Home == cTo || one.IsCouncil || !one.Men)
                continue;
            const auto cMiddle = War::MiddleOf(one.Home);
            const double cSeconds = cMiddle ? aWar.PathSeconds(one.Home, {static_cast<uint8_t>(cTo)}) : -1.;
            if (cSeconds >= 0.)
                all.push_back({one, cSeconds, Flat(cMiddle->X, cMiddle->Y, pPlayer->X, pPlayer->Y)});
        }
    }
    std::sort(all.begin(), all.end(), [](const Near& acOne, const Near& acOther) { return acOne.Seconds < acOther.Seconds; });
    m_backupAt[acAccount] = Now + 60.;
    if (!all.empty() && all.front().Seconds > kBackupReach)
        return "Nobody is close enough to help. The nearest is " + aWar.OfficerName(all.front().Who.Id) + " at " + War::NameOf(all.front().Who.Home) + ", " + Minutes(all.front().Seconds) + " away.";
    std::erase_if(all, [](const Near& acOne) { return acOne.Seconds > kBackupReach; });
    std::string whyNot;
    for (size_t i = 0; i < all.size() && i < 8; ++i)
    {
        const War::Officer& one = all[i].Who;
        std::string why;
        if (std::any_of(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return acArmy.Why == War::Purpose::kAttack && acArmy.To == one.Home && acArmy.Is <= War::State::kSiege && (acArmy.Is == War::State::kSiege || aWar.TimeOf(acArmy) < kClose); }))
            why = "we have our own fight coming at " + std::string(War::NameOf(one.Home));
        else if (one.Men < kSendsMen)
            why = "I have only " + std::to_string(one.Men) + (one.Men == 1 ? " man" : " men");
        else
        {
            War::Command command{};
            command.What = cHolder && IsFriend(aWar, one.Side, *cHolder) ? War::Command::Kind::kReinforce : War::Command::Kind::kAttack;
            command.Side = one.Side;
            command.From = static_cast<uint8_t>(one.Home);
            command.Target = static_cast<uint8_t>(cTo);
            command.Officers = {one.Id};
            if (aWar.Carry(command, why, 0, false))
                return aWar.OfficerName(one.Id) + ": Aye. " + std::to_string(one.Men) + " of us march from " + War::NameOf(one.Home) + " to " + War::NameOf(cTo) + ", about " + Minutes(all[i].Seconds) + ".";
        }
        if (whyNot.empty())
            whyNot = aWar.OfficerName(one.Id) + ": I can't, " + why + ".";
    }
    return whyNot.empty() ? std::string("No commander of yours can get to ") + War::NameOf(cTo) + "." : whyNot;
}

// A commander whose place is about to be overrun asks the neighbors, their own side's and the allies'
void WarAsks::Among(War& aWar) noexcept
{
    const auto& armies = std::as_const(aWar).GetArmies();
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = aWar.HolderOf(place);
        if (!cHolder || aWar.IsPlayed(*cHolder)) // a player's side is run by the player
            continue;
        double foe = 0.;
        uint8_t who = 0;
        for (const War::Army& army : armies)
        {
            if (army.Why != War::Purpose::kAttack || army.To != place || !(army.Is == War::State::kSiege || (army.Is == War::State::kMarch && army.Waits <= 0. && aWar.TimeOf(army) < kClose)))
                continue;
            foe += aWar.ForceOf(army);
            who = army.Side;
        }
        if (foe <= 0. || foe < aWar.ForceAt(place) * 1.2)
            continue;
        const auto cBefore = m_helped.find({*cHolder, place});
        if (cBefore != m_helped.end() && Now < cBefore->second)
            continue;
        m_helped[{*cHolder, place}] = Now + kSame;
        // Only an ally's commander: the side's own men are already called by its leader and by the commander's bird
        War::Officer helper{};
        double least = kAllyReach;
        for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
        {
            if (side == *cHolder || aWar.GetRelation(*cHolder, side) != War::Relation::kAlly || aWar.IsPlayed(side))
                continue;
            for (const War::Officer& one : aWar.OfficersOf(side))
            {
                if (one.Army || one.Home >= BattleRoad::kPlaces || one.Men < kSendsMen || one.IsCouncil ||
                    std::any_of(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return acArmy.Why == War::Purpose::kAttack && acArmy.To == one.Home && acArmy.Is <= War::State::kSiege; }))
                    continue;
                const double cSeconds = aWar.PathSeconds(one.Home, {static_cast<uint8_t>(place)});
                if (cSeconds >= 0. && cSeconds < least)
                    least = cSeconds, helper = one;
            }
        }
        if (!helper.Id)
            continue;
        War::Command command{};
        command.What = War::Command::Kind::kReinforce;
        command.Side = helper.Side;
        command.From = static_cast<uint8_t>(helper.Home);
        command.Target = static_cast<uint8_t>(place);
        command.Officers = {helper.Id};
        std::string why;
        if (!aWar.Carry(command, why, 0, false))
            continue;
        aWar.m_news.push_back(aWar.OfficerName(helper.Id) + " takes " + HeadCount(helper.Men, helper.Side) + " to " + War::NameOf(place) + ", its commander asked for help against " + BattleSide::TheMen(who));
        // Whoever stands there hears them say it
        const auto cMiddle = War::MiddleOf(place);
        for (const Player& player : m_players)
        {
            if (cMiddle && Flat(cMiddle->X, cMiddle->Y, player.X, player.Y) < kNear)
                Tell(player.Account, std::string("The commander at ") + War::NameOf(place), "I've sent to " + aWar.OfficerName(helper.Id) + ". They're coming.");
        }
    }
}

void WarAsks::Tick(War& aWar, double aSeconds, const std::vector<Player>& acPlayers) noexcept
{
    m_players = acPlayers;
    for (Ask& ask : m_asks)
        ask.Seconds -= aSeconds;
    // A courier who is overdue has arrived, whatever became of the one on the road
    std::vector<uint32_t> there;
    for (const Ask& ask : m_asks)
    {
        if (ask.Now == State::kRides && ask.Seconds <= 0.)
            there.push_back(ask.Id);
    }
    for (const uint32_t cAsk : there)
        Arrived(aWar, cAsk, true);
    Watch(aWar);
    std::erase_if(Since, [&](const auto& acEntry) { return !aWar.Find(acEntry.first); });
    if ((m_lookIn -= aSeconds) <= 0.)
    {
        m_lookIn = kLooksEvery;
        for (const Player& player : m_players)
        {
            if (player.IsOutside)
                Look(aWar, player);
        }
    }
    if ((m_amongIn -= aSeconds) <= 0.)
    {
        m_amongIn = kAmongEvery;
        Among(aWar);
    }
}
