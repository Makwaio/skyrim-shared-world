#include <Services/War.h>

#include <Structs/LookoutPlaces.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

// Outposts (31/12/2026 10:54, 11:30 and 13:33): a tower of wood, put up by soldiers at one of the lookout places, two in each territory
// (LookoutPlaces.h). Whoever is up there sees all of that territory and the provinces that touch it, for the side he is of. A group without
// a commander is sent there and builds it, a player's platoon does it by hand. An outpost can be conquered: four men and more than the others
// have around it, for a while. And whoever comes over the border with more than a few men is told of everywhere.

namespace
{
constexpr double kBuildSeconds = 240.;       // of four men, and never less than a quarter of that
constexpr double kBurnSeconds = 90.;         // until it falls
constexpr double kMannedFor = 20.;           // seconds: how long it counts what a game has said of who is up there
constexpr float kLooksFor = 4000.f;          // a lookout place so close to where somebody points at
constexpr float kNextTo = 3000.f;            // men who stand that close to one of their own go up there
constexpr float kSetsFire = 1800.f;          // an army that passes by so close
constexpr float kNearWork = 1200.f;          // whose men build it have to be around
constexpr uint32_t kBreach = 15;             // more than so many
constexpr double kSaidAgain = 6.;            // hours, about the same army and the same land
constexpr double kLeft = 0.3, kSaved = 0.6;  // of one that burnt down, and of one whose fire was put out
constexpr double kPutsOut = 25.;             // seconds that takes, with a few men there
constexpr double kWreckLasts = 96.;          // hours, then nothing is left of it that could be used
constexpr double kHolds = 900., kManHacks = 2., kMostHack = 8.; // what the wood stands, counted like a gate, and what a man who hacks at it does in a second
constexpr double kPlayerHacks = 15., kOneBlow = 45., kArmSaved = 5.; // a player in a second, with one blow, and seconds of strength saved up
constexpr std::array<double, static_cast<size_t>(Gates::Hit::kCount)> kOnWood{0.6, 0.8, 1.3, 1., 0.15, 0.8, 2.5, 0.2};
constexpr double kCatches = 0.6;               // fire sets it alight when no more than that is left of it
constexpr double kMendsOwn = 240., kMendsAfter = 15.; // seconds four men need to make a damaged one whole, and how long nobody may have struck it
constexpr double kToldAttack = 120.;           // seconds without a blow, then it's another attack
constexpr double kRepairPart = 1. / 3.;      // of what a new one costs
constexpr double kLooksAgain = 1.;           // hours between two looks at what is broken
constexpr float kSendsMenders = 45000.f;     // from a place this close
constexpr Flagpole::Rules kPoint{120., 0.2, 40., 90., 4}; // of taking one: a minute and a half with three men more than they have
constexpr float kGoesFor = 60000.f;          // a leader sends men to a lookout place this close to one of his own
constexpr double kNextTower = 6.;            // hours until he sends somebody to another one
constexpr uint32_t kMenders = 4;             // so many go, and where so many stand nobody has to be sent
constexpr double kMendsFor = 8.;             // hours
constexpr size_t kBows = 3;                  // of War::Kinds

float Apart(float aX, float aY, float aOtherX, float aOtherY) noexcept
{
    return std::hypot(aX - aOtherX, aY - aOtherY);
}

const LookoutPlace* PlaceBy(float aX, float aY, float aReach) noexcept
{
    const LookoutPlace* pBest = nullptr;
    for (const LookoutPlace& place : LookoutPlace::All())
    {
        const float cAway = Apart(static_cast<float>(place.X), static_cast<float>(place.Y), aX, aY);
        if (cAway < aReach)
            aReach = cAway, pBest = &place;
    }
    return pBest;
}

const char* TowardsWhat(float aX, float aY) noexcept
{
    constexpr const char* kWinds[] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    return kWinds[static_cast<size_t>(std::lround((std::atan2(aX, aY) / 6.2831853f + 1.f) * 8.f)) % 8];
}

// So many men of the first six kinds, no more and no fewer: every share rounded by itself makes four out of five
template <class TKinds> TKinds Whole(const WarMix::Men& acEach, uint32_t aMen) noexcept
{
    TKinds kinds{};
    uint32_t sum = 0;
    for (size_t i = 0; i < 6; ++i)
        sum += kinds[i] = static_cast<uint16_t>(std::max(0., std::floor(acEach[i])));
    for (; sum < aMen; ++sum)
    {
        size_t most = 0;
        for (size_t i = 1; i < 6; ++i)
        {
            if (acEach[i] - kinds[i] > acEach[most] - kinds[most])
                most = i;
        }
        ++kinds[most];
    }
    return kinds;
}

std::string About(uint32_t aMen)
{
    return aMen < 20 ? "a band of" : aMen < 100 ? "some " + std::to_string((aMen + 5) / 10 * 10) : "more than " + std::to_string(aMen / 50 * 50);
}
} // namespace

const War::Outpost* War::OutpostOf(uint32_t aId) const noexcept
{
    const auto it = std::find_if(m_outposts.begin(), m_outposts.end(), [&](const War::Outpost& acOne) { return acOne.Id == aId; });
    return it == m_outposts.end() ? nullptr : &*it;
}

std::string War::OutpostName(const Outpost& acPost) const
{
    return acPost.Near < BattleRoad::kPlaces ? std::string("the outpost by ") + NameOf(acPost.Near) : std::string("the outpost");
}

bool War::MayBuildAt(uint8_t aSide, float aX, float aY, std::string& aWhyNot, bool aIsPaid) const noexcept
{
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || !std::isfinite(aX) || !std::isfinite(aY))
        return cNo("nobody said where");
    const LookoutPlace* pSpot = PlaceBy(aX, aY, kLooksFor);
    if (!pSpot)
    {
        const LookoutPlace* const pNext = PlaceBy(aX, aY, 1e9f);
        const float cEast = static_cast<float>(pNext->X) - aX, cNorth = static_cast<float>(pNext->Y) - aY;
        return cNo("outposts only stand where one sees the whole territory. The closest such place is by " + std::string(pNext->Province < BattleRoad::kPlaces ? NameOf(pNext->Province) : "the road") + ", " +
                   std::to_string(static_cast<int>(std::hypot(cEast, cNorth) / 700.f) * 10) + " steps " + TowardsWhat(cEast, cNorth) + " of here");
    }
    for (const Outpost& post : m_outposts)
    {
        if (post.Place == pSpot->Id)
            return cNo(post.Side == aSide ? "an outpost of yours stands there already" : "an outpost of " + std::string(BattleSide::All()[post.Side].cpName) + " stands there, take that one");
    }
    if (!aIsPaid && m_treasury.IsOn() && (m_played.count(aSide) ? !CanPay(aSide, OutpostGold()) : m_treasury.Of(aSide).Chest < OutpostGold()))
        return cNo("an outpost costs " + std::to_string(OutpostGold()) + " gold, the chest has " + std::to_string(static_cast<int>(m_treasury.Of(aSide).Chest)) + (m_played.count(aSide) ? ". The barracks save up for it now" : ""));
    return true;
}

uint32_t War::BeginOutpost(uint8_t aSide, float aX, float aY, uint32_t aSquad, const std::string& acPlayer, std::string& aWhyNot, bool aIsPaid) noexcept
{
    if (!MayBuildAt(aSide, aX, aY, aWhyNot, aIsPaid))
        return 0;
    if (!aIsPaid && m_treasury.IsOn())
        m_treasury.Of(aSide).Chest -= OutpostGold();
    Outpost post{};
    post.Id = ++m_lastOutpost;
    post.Side = post.Built = aSide;
    const LookoutPlace& spot = *PlaceBy(aX, aY, kLooksFor);
    post.Place = spot.Id;
    post.X = static_cast<float>(spot.X), post.Y = static_cast<float>(spot.Y), post.Z = static_cast<float>(spot.Z), post.Turn = static_cast<int16_t>(spot.Turn);
    post.Near = static_cast<uint8_t>(spot.Province);
    post.Squad = aSquad;
    post.By = acPlayer;
    m_outposts.push_back(post);
    m_news.push_back(BattleSide::TheMen(aSide) + " put up an outpost by " + NameOf(post.Near));
    return post.Id;
}

// Two groups that are at the same outpost, whichever road each of them came by
bool War::AreAtOneOutpost(uint32_t aSquad, uint32_t aOther) const noexcept
{
    const auto one = m_squads.find(aSquad), other = m_squads.find(aOther);
    if (one == m_squads.end() || other == m_squads.end() || !one->second.IsThere || !other->second.IsThere)
        return false;
    const SquadOrder &here = one->second.Squad::Order, &there = other->second.Squad::Order;
    return (here.Builds || here.Razes) && (there.Builds || there.Razes) && std::hypot(here.X - there.X, here.Y - there.Y) < kNextTo;
}

uint32_t War::MendersAt(size_t aPlace) const noexcept
{
    const auto cMiddle = MiddleOf(aPlace);
    uint32_t men = 0;
    for (const auto& [_, squad] : m_squads)
    {
        const SquadOrder& order = squad.Squad::Order;
        if (cMiddle && order.Mends && squad.IsThere && std::hypot(order.X - cMiddle->X, order.Y - cMiddle->Y) < 100.)
            men += squad.Count;
    }
    uint32_t more = 0; // and a commander with his men
    for (const Army& army : m_armies)
        more += army.IsWorking && !army.Works.empty() && army.Is == State::kMarch && army.Works.front().Place == aPlace && HolderOf(aPlace) == army.Side ? army.Walk.GetAlive() : 0u;
    return more + men;
}

bool War::IsMender(uint32_t aSquad, size_t aPlace) const noexcept
{
    const auto it = m_squads.find(aSquad);
    const auto cMiddle = MiddleOf(aPlace);
    return it != m_squads.end() && cMiddle && it->second.Squad::Order.Mends && std::hypot(it->second.Squad::Order.X - cMiddle->X, it->second.Squad::Order.Y - cMiddle->Y) < 100.;
}

void War::TakeOutpost(uint32_t aId, const std::string& acPlayer) noexcept
{
    for (Outpost& post : m_outposts)
    {
        if (post.Id == aId)
            post.By = acPlayer;
    }
}

// Those who are sent out to walk the roads of a place or to stand on one of them don't leave its outpost empty: somebody with a bow goes
// along and climbs up there (31/12/2026 12:32)
void War::SendLookout(uint8_t aSide, uint8_t aFrom, const SquadOrder& acOrder, const std::string& acPlayer) noexcept
{
    const auto cMiddle = MiddleOf(acOrder.Place);
    if (!cMiddle || WhoCanGo(aSide, aFrom) < 1.)
        return;
    const Outpost* pEmpty = nullptr;
    float close = 1e9f;
    const uint8_t cLand = LookoutPlace::TerritoryAt(cMiddle->X, cMiddle->Y);
    for (const Outpost& post : m_outposts)
    {
        if (post.Side != aSide || post.Burns > 0. || !post.IsBuilt() || post.Men || post.Watched > 0.)
            continue;
        const bool cHasSomebody = std::any_of(m_squads.begin(), m_squads.end(), [&](const auto& acOne) {
            const SquadOrder& order = acOne.second.Squad::Order;
            return acOne.second.Side == aSide && order.Builds && acOne.second.Count && (post.Squad == acOne.first || Apart(static_cast<float>(order.X), static_cast<float>(order.Y), post.X, post.Y) < kNextTo);
        });
        const float cAway = Apart(static_cast<float>(cMiddle->X), static_cast<float>(cMiddle->Y), post.X, post.Y);
        const LookoutPlace* const pPlace = LookoutPlace::Get(post.Place);
        if (!cHasSomebody && pPlace && pPlace->Territory == cLand && cAway < close)
            close = cAway, pEmpty = &post;
    }
    if (!pEmpty)
        return;
    Kinds one{};
    one[kBows] = 1;
    one = PickMen(aSide, aFrom, one, 1.);
    if (!one[kBows]) // nobody has a bow there: whoever there are most of
    {
        const WarMix::Men cThere = WarMix::Of(StockAt(aFrom), std::floor(ReadyAt(aFrom)));
        one[static_cast<size_t>(std::max_element(cThere.begin(), cThere.end()) - cThere.begin())] = 1;
    }
    SquadOrder order{};
    order.Does = Duty::kWait;
    order.Place = aFrom;
    order.Past = static_cast<uint8_t>(BattleRoad::kPlaces);
    order.X = pEmpty->X, order.Y = pEmpty->Y;
    order.Builds = true;
    const std::string cName = OutpostName(*pEmpty);
    std::string why;
    if (SendMen(aSide, aFrom, one, order, acPlayer, "nobody kept watch in " + cName, why))
        m_news.push_back(std::string(one[kBows] ? "an archer" : "somebody") + " of " + NameOf(aFrom) + " goes along to keep watch in " + cName);
}

// Now and then every side has a look at what is broken: an outpost of theirs that burnt, houses and gates where nobody is left to repair them
void War::KeepWorks() noexcept
{
    std::erase_if(m_outposts, [&](const Outpost& acOne) { return acOne.IsWreck && !acOne.Men && acOne.Fell >= 0. && m_hours - acOne.Fell > kWreckLasts; });
    if (m_hours < m_nextWorks && m_nextWorks - m_hours <= kLooksAgain)
        return;
    m_nextWorks = m_hours + kLooksAgain;
    const auto cSend = [&](uint8_t aSide, float aX, float aY, size_t aNot, uint32_t aMen, bool aIsOutpost, const std::string& acWhat) {
        if (!IsAutoOn(aSide)) // their player sends a commander (WarWorks.cpp)
            return false;
        const bool cHasCommander = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) {
            return acArmy.Side == aSide && acArmy.Is <= State::kField && std::any_of(acArmy.Works.begin(), acArmy.Works.end(), [&](const WorkSpot& acSpot) {
                const Outpost* pTower = TowerAt(acSpot);
                return aIsOutpost ? pTower && Apart(pTower->X, pTower->Y, aX, aY) < kNextTo : !acSpot.IsTower() && acSpot.Place == aNot;
            });
        });
        if (cHasCommander)
            return false;
        const auto cIsOnIt = [&](const auto& acOne) {
            const SquadOrder& order = acOne.second.Squad::Order;
            return acOne.second.Side == aSide && (order.Builds || order.Mends) && acOne.second.Count && Apart(static_cast<float>(order.X), static_cast<float>(order.Y), aX, aY) < kNextTo;
        };
        if (std::any_of(m_squads.begin(), m_squads.end(), cIsOnIt))
            return false;
        size_t from = BattleRoad::kPlaces;
        double close = kSendsMenders;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cMiddle = place != aNot && HolderOf(place) == aSide && !IsHeld(place) && !IsRung(place) && WhoCanGo(aSide, place) >= 2. * aMen ? MiddleOf(place) : std::nullopt;
            const double cAway = cMiddle ? std::hypot(cMiddle->X - aX, cMiddle->Y - aY) : 1e18;
            if (cAway < close)
                close = cAway, from = place;
        }
        if (from >= BattleRoad::kPlaces)
            return false;
        const Kinds kinds = Whole<Kinds>(WarMix::Of(StockAt(from), static_cast<double>(aMen)), aMen);
        SquadOrder order{};
        order.Does = Duty::kWait;
        order.Place = static_cast<uint8_t>(from);
        order.Past = static_cast<uint8_t>(BattleRoad::kPlaces);
        order.X = aX, order.Y = aY;
        order.Builds = aIsOutpost, order.Mends = !aIsOutpost;
        order.Hours = aIsOutpost ? 0. : kMendsFor;
        std::string why;
        if (!SendMen(aSide, static_cast<uint8_t>(from), kinds, order, {}, acWhat + " has to be repaired", why))
            return false;
        m_news.push_back(std::to_string(aMen) + " " + BattleSide::All()[aSide].cpMen + " of " + NameOf(from) + " go to repair " + acWhat);
        return true;
    };
    std::set<uint8_t> busy; // one thing after the other, for each of them
    for (Outpost& post : m_outposts)
    {
        const double cGold = OutpostGold() * kRepairPart;
        // One that somebody only hacked at, too, once he's gone and nobody of theirs is in it
        if ((!post.IsWreck && !(post.IsBuilt() && post.Health < 0.95 && post.Hurt > kToldAttack && post.Watched <= 0.)) || post.Burns > 0. || post.Men || busy.count(post.Side) || (m_treasury.IsOn() && m_treasury.Of(post.Side).Chest < cGold))
            continue;
        if (cSend(post.Side, post.X, post.Y, BattleRoad::kPlaces, kMenders, true, OutpostName(post)))
            busy.insert(post.Side);
    }
    for (const auto& [place, count] : m_damage)
    {
        const auto cHolder = HolderOf(place);
        const auto cMiddle = MiddleOf(place);
        if (!count || !cHolder || !cMiddle || busy.count(*cHolder) || IsHeld(place) || IsStormed(place) || CountDefenders(place) >= kMenders)
            continue;
        if (cSend(*cHolder, static_cast<float>(cMiddle->X), static_cast<float>(cMiddle->Y), place, kMenders, false, NameOf(place)))
            busy.insert(*cHolder);
    }
}

// Who is sent out to build one takes along what it needs. Going into one that stands there costs nothing
void War::PayOutpost(SquadOut& aSquad) noexcept
{
    SquadOrder& order = aSquad.Squad::Order;
    if (!order.Builds || order.IsPaid || !m_treasury.IsOn() || std::any_of(m_outposts.begin(), m_outposts.end(), [&](const Outpost& acOne) { return acOne.Burns <= 0. && Apart(acOne.X, acOne.Y, static_cast<float>(order.X), static_cast<float>(order.Y)) < kNextTo; }))
        return;
    double& chest = m_treasury.Of(aSquad.Side).Chest;
    order.IsPaid = chest >= OutpostGold();
    chest -= order.IsPaid ? OutpostGold() : 0.;
}

void War::SeeOutpost(uint32_t aId, std::optional<uint8_t> aInside, uint32_t aBuilders, std::vector<Flagpole::Crowd> aAround) noexcept
{
    for (Outpost& post : m_outposts)
    {
        if (post.Id != aId)
            continue;
        post.Watched = kMannedFor;
        post.Inside = aInside;
        post.Hands = aBuilders;
        post.Around = std::move(aAround);
    }
}

// Somebody else has it now (31/12/2026 13:34: outposts can be conquered)
void War::ConquerOutpost(Outpost& aPost, uint8_t aBy, uint32_t aSquad) noexcept
{
    if (aBy >= BattleSide::All().size() || aBy == aPost.Side)
        return;
    const uint8_t cWas = std::exchange(aPost.Side, aBy);
    aPost.Squad = aSquad;
    aPost.By.clear();
    aPost.Point = {};
    aPost.Around.clear();
    aPost.Men = 0;
    aPost.IsUp = false;
    aPost.Eyes = Flagpole::kNobody;
    const std::string cName = OutpostName(aPost);
    m_news.push_back(BattleSide::TheMen(aBy) + " have conquered " + cName + ", it was " + BattleSide::All()[cWas].cpName + "'s");
    Regard(cWas, aBy, -5., std::string(BattleSide::All()[aBy].cpName) + " conquered an outpost of " + BattleSide::All()[cWas].cpName);
    for (const uint8_t cSide : {cWas, aBy})
    {
        Breach said{};
        said.Side = cSide;
        said.By = aBy;
        said.X = aPost.X, said.Y = aPost.Y;
        said.Hour = m_hours;
        said.Outpost = aPost.Id;
        said.Says = cSide == aBy ? "We hold " + cName + " now!" : "We have lost " + cName + " to " + BattleSide::All()[aBy].cpMen + "!";
        m_toldBreaches.push_back(std::move(said));
    }
}

void War::TellOfOutpost(const Outpost& acPost, uint8_t aSide, uint8_t aBy, std::string aSays) noexcept
{
    Breach said{};
    said.Side = aSide;
    said.By = aBy;
    said.X = acPost.X, said.Y = acPost.Y;
    said.Hour = m_hours;
    said.Outpost = acPost.Id;
    said.Says = std::move(aSays);
    m_toldBreaches.push_back(std::move(said));
}

double War::OutpostHolds() noexcept
{
    return kHolds;
}

bool War::IsRazing(uint32_t aSquad, uint32_t aOutpost) const noexcept
{
    const auto it = m_squads.find(aSquad);
    const Outpost* const pPost = OutpostOf(aOutpost);
    return it != m_squads.end() && pPost && it->second.Squad::Order.Razes && it->second.Side != pPost->Side && Apart(static_cast<float>(it->second.Squad::Order.X), static_cast<float>(it->second.Squad::Order.Y), pPost->X, pPost->Y) < kNextTo;
}

double War::StrikeOutpost(uint32_t aId, const std::string& acAccount, int aSide, Gates::Hit aWith, double aDamage) noexcept
{
    const auto it = std::find_if(m_outposts.begin(), m_outposts.end(), [&](const Outpost& acOne) { return acOne.Id == aId; });
    if (it == m_outposts.end() || it->Burns > 0. || it->IsWreck || aWith >= Gates::Hit::kCount || !std::isfinite(aDamage))
        return 0.;
    if (aSide >= 0 && (aSide == it->Side || GetRelation(static_cast<uint8_t>(aSide), it->Side) == Relation::kAlly))
        return 0.; // a stray blow
    double& left = m_towerArms.try_emplace(acAccount, kPlayerHacks * kArmSaved).first->second;
    const double cDoes = std::min(std::clamp(aDamage * kOnWood[static_cast<size_t>(aWith)], 0., kOneBlow), left);
    left -= cDoes;
    HurtOutpost(*it, aSide, cDoes / kHolds, aWith == Gates::Hit::kFire);
    return cDoes;
}

void War::HackOutpost(uint32_t aId, uint8_t aBy, uint32_t aMen, double aSeconds) noexcept
{
    for (Outpost& post : m_outposts)
    {
        if (post.Id == aId && post.Side != aBy && post.Burns <= 0. && !post.IsWreck)
            HurtOutpost(post, aBy, std::min<double>(aMen, kMostHack) * kManHacks * aSeconds / kHolds, false);
    }
}

void War::HurtOutpost(Outpost& aPost, int aBy, double aPart, bool aIsFire) noexcept
{
    if (aPart <= 0.)
        return;
    const bool cIsNew = std::exchange(aPost.Hurt, 0.) > kToldAttack, cHasSide = aBy >= 0 && aBy < static_cast<int>(BattleSide::All().size());
    const uint8_t cBy = cHasSide ? static_cast<uint8_t>(aBy) : Flagpole::kNobody;
    const std::string cName = OutpostName(aPost), cWho = cHasSide ? BattleSide::TheMen(cBy) : "Somebody";
    if (cIsNew)
    {
        m_news.push_back(cWho + (cHasSide ? " attack " : " attacks ") + cName + " of " + BattleSide::All()[aPost.Side].cpName);
        TellOfOutpost(aPost, aPost.Side, cBy, cWho + (cHasSide ? " are" : " is") + " tearing down our outpost" + cName.substr(std::min(cName.size(), cName.find(" by "))) + "!");
        if (cHasSide)
            Regard(aPost.Side, cBy, -5., std::string(BattleSide::All()[cBy].cpName) + " attacked an outpost of " + BattleSide::All()[aPost.Side].cpName);
    }
    if (!aPost.IsBuilt()) // what stands of it so far
    {
        aPost.Work = std::max(0., aPost.Work - aPart);
        if (aPost.Work <= 0.)
            aPost.Burns = 0.0005; // nothing is left
        return;
    }
    aPost.Health = std::max(0., aPost.Health - aPart);
    if (aPost.Health > 0.)
    {
        if (aIsFire && aPost.Health < kCatches)
            BurnOutpost(aPost.Id, cBy);
        return;
    }
    aPost.Health = 1.; // of the next one
    aPost.Work = kLeft;
    aPost.IsWreck = true;
    aPost.Fell = m_hours;
    aPost.Point = {};
    aPost.IsUp = false;
    aPost.Eyes = Flagpole::kNobody;
    m_news.push_back(cWho + (cHasSide ? " have" : " has") + " torn down " + cName + " of " + BattleSide::All()[aPost.Side].cpName + ", it can be repaired");
    TellOfOutpost(aPost, aPost.Side, cBy, cWho + (cHasSide ? " have" : " has") + " torn down our outpost" + cName.substr(std::min(cName.size(), cName.find(" by "))) + ". Our men can put it up again.");
    if (cHasSide)
        TellOfOutpost(aPost, cBy, cBy, "The enemy's outpost" + cName.substr(std::min(cName.size(), cName.find(" by "))) + " is down!");
}

void War::BurnOutpost(uint32_t aId, uint8_t aBy) noexcept
{
    for (Outpost& post : m_outposts)
    {
        if (post.Id != aId || post.Burns > 0.)
            continue;
        post.Burns = kBurnSeconds;
        m_news.push_back((aBy < BattleSide::All().size() ? BattleSide::TheMen(aBy) : std::string("somebody")) + " set fire to " + OutpostName(post) + " of " + BattleSide::All()[post.Side].cpName);
        if (aBy < BattleSide::All().size() && aBy != post.Side)
            Regard(post.Side, aBy, -4., std::string(BattleSide::All()[aBy].cpName) + " burnt an outpost of " + BattleSide::All()[post.Side].cpName);
    }
}

void War::MendTower(Outpost& aPost, double aPart) noexcept
{
    aPost.Work = std::min(1., aPost.Work + aPart);
    // For one that burnt they need some of the wood anew
    if (aPost.IsWreck && aPost.Fell >= 0.)
    {
        if (m_treasury.IsOn())
            m_treasury.Of(aPost.Side).Chest -= std::min(m_treasury.Of(aPost.Side).Chest, OutpostGold() * kRepairPart);
        aPost.Fell = -1.;
    }
    if (aPost.IsBuilt())
        m_news.push_back(OutpostName(aPost) + (std::exchange(aPost.IsWreck, false) ? " is repaired, " : " stands, ") + BattleSide::TheMen(aPost.Side) + " see far across the land from there");
}

void War::WatchOutposts(double aSeconds) noexcept
{
    std::vector<uint32_t> home;
    std::erase_if(m_towerArms, [&](auto& aArm) { return (aArm.second += kPlayerHacks * aSeconds) >= kPlayerHacks * kArmSaved; });
    // Those who were told to tear one down. In front of a player it goes by who is at it (BattleOutposts.inl)
    for (const auto& [id, squad] : m_squads)
    {
        if (!squad.Squad::Order.Razes || !squad.IsThere || !squad.Count)
            continue;
        const auto next = std::find_if(m_outposts.begin(), m_outposts.end(), [&, cId = id](const Outpost& acOne) { return acOne.Burns <= 0. && !acOne.IsWreck && IsRazing(cId, acOne.Id); });
        if (next == m_outposts.end() || GetRelation(squad.Side, next->Side) != Relation::kEnemy || HasTruce(squad.Side, next->Side))
            home.push_back(id);
        else if (const auto cOwn = m_squads.find(next->Squad); next->Watched <= 0. && !(next->Squad && cOwn != m_squads.end() && cOwn->second.IsThere && cOwn->second.Count))
            HackOutpost(next->Id, squad.Side, squad.Count, aSeconds);
    }
    // Those who were told to build one and stand there now
    for (const auto& [id, squad] : m_squads)
    {
        const SquadOrder& order = squad.Squad::Order;
        if (!order.Builds || !squad.IsThere || !squad.Count || std::any_of(m_outposts.begin(), m_outposts.end(), [&, cId = id](const Outpost& acOne) { return acOne.Squad == cId; }))
            continue;
        const auto cX = static_cast<float>(squad.X), cY = static_cast<float>(squad.Y);
        const auto cClose = [&](const Outpost& acOne) {
            return acOne.Burns <= 0. && (Apart(acOne.X, acOne.Y, cX, cY) < kNextTo || (order.Does == Duty::kWait && Apart(acOne.X, acOne.Y, static_cast<float>(order.X), static_cast<float>(order.Y)) < kNextTo));
        };
        const auto next = std::find_if(m_outposts.begin(), m_outposts.end(), cClose);
        if (next != m_outposts.end())
        {
            const auto cOwn = next->Squad ? m_squads.find(next->Squad) : m_squads.end();
            const bool cHasOwn = cOwn != m_squads.end() && cOwn->second.IsThere && cOwn->second.Count;
            if (next->Side == squad.Side)
                next->Squad = cHasOwn ? next->Squad : id;
            // Others' is theirs as soon as nobody is left there who would hold it: two groups that meet fight (Patrols). In front of a player
            // it goes by who stands around it, see below
            else if (!cHasOwn && next->Watched <= 0. && squad.Count >= kPoint.Least && GetRelation(squad.Side, next->Side) == Relation::kEnemy)
                ConquerOutpost(*next, squad.Side, id);
            // Somebody was faster whom they don't fight
            else if (GetRelation(squad.Side, next->Side) != Relation::kEnemy || HasTruce(squad.Side, next->Side))
            {
                home.push_back(id);
                m_news.push_back(OutpostName(*next) + " is " + BattleSide::All()[next->Side].cpName + "'s by now, the men of " + NameOf(squad.Home) + " turn back");
            }
            continue;
        }
        if (m_noOutpost.count(id))
            continue;
        if (squad.Sent < kLeastBuilders) // came to one that isn't there any more
        {
            m_noOutpost.insert(id);
            home.push_back(id);
            continue;
        }
        // Beside the road, where there's room for it
        const float cAtX = order.Does == Duty::kWait ? static_cast<float>(order.X) : cX, cAtY = order.Does == Duty::kWait ? static_cast<float>(order.Y) : cY;
        std::string why;
        if (!BeginOutpost(squad.Side, cAtX, cAtY, id, squad.By, why, order.IsPaid))
        {
            m_noOutpost.insert(id);
            if (!squad.By.empty()) // what others fail at is nobody's business
                m_news.push_back(BattleSide::TheMen(squad.Side) + " can't put up an outpost by " + NameOf(squad.Home) + ": " + why);
        }
    }
    for (const uint32_t cId : home)
    {
        std::string why;
        EndSquad(cId, {}, why);
    }
    std::erase_if(m_noOutpost, [&](uint32_t aId) { return !m_squads.count(aId); });

    for (Outpost& post : m_outposts)
    {
        post.Watched = std::max(0., post.Watched - aSeconds);
        post.Hurt += aSeconds;
        if (post.Watched <= 0.)
            post.Around.clear();
        post.Point.Side = post.Side;
        if (post.Burns <= 0. && post.Point.Stand(kPoint, post.Around, aSeconds))
            ConquerOutpost(post, post.Point.Side, 0);
        const auto cSquad = post.Squad ? m_squads.find(post.Squad) : m_squads.end();
        // Told to do something else, it isn't theirs to watch any more
        if (post.Squad && (cSquad == m_squads.end() || !cSquad->second.Squad::Order.Builds ||
                           (cSquad->second.Squad::Order.Does == Duty::kWait && Apart(static_cast<float>(cSquad->second.Squad::Order.X), static_cast<float>(cSquad->second.Squad::Order.Y), post.X, post.Y) >= kNextTo)))
            post.Squad = 0;
        if (post.Burns > 0.)
        {
            post.Burns -= aSeconds;
            post.IsUp = false;
            post.Eyes = Flagpole::kNobody;
            const uint32_t cHelp = std::max(cSquad != m_squads.end() && cSquad->second.IsThere ? cSquad->second.Count : 0u, post.Watched > 0. ? post.Hands : 0u);
            const bool cIsOut = cHelp >= 2 && post.Burns < kBurnSeconds - kPutsOut;
            if (post.Burns > 0. && !cIsOut)
                continue;
            // What's left of it can be put up again. One that was never done is gone
            post.Burns = post.Work >= 1. || cIsOut || post.IsWreck ? 0. : 0.0005;
            post.Work = std::min(post.Work, cIsOut ? kSaved : kLeft);
            post.Health = 1.; // what they put up anew is whole
            if (post.Burns <= 0.)
            {
                post.IsWreck = true;
                post.Fell = m_hours;
                m_news.push_back(OutpostName(post) + (cIsOut ? " burnt, but they put the fire out" : " burnt down, it can be repaired"));
            }
            continue;
        }
        const bool cIsThere = cSquad != m_squads.end() && cSquad->second.IsThere;
        post.Men = cIsThere ? cSquad->second.Count : 0;
        if (!post.IsBuilt())
        {
            // A player's men count as long as a game says that they are at it
            const uint32_t cHands = std::max(post.Men, post.Watched > 0. ? post.Hands : 0u);
            if (cHands)
                MendTower(post, aSeconds / kBuildSeconds * std::clamp(cHands / 4., 0.25, 4.));
        }
        // Its own men repair what somebody has done to it
        else if (const uint32_t cHands = post.Watched > 0. ? post.Hands : post.Men; post.Health < 1. && post.Hurt > kMendsAfter && cHands)
        {
            post.Health = std::min(1., post.Health + aSeconds / kMendsOwn * std::clamp(cHands / 4., 0.25, 3.));
            if (post.Health >= 1.)
                m_news.push_back(OutpostName(post) + " is whole again");
        }
        // Whoever is up there sees for his side. Where nobody looks, a few men by themselves always have one up there
        if (post.Watched > 0.)
            post.Eyes = post.IsBuilt() && post.Inside ? *post.Inside : Flagpole::kNobody;
        else
            post.Eyes = post.IsBuilt() && post.Men > 0 ? post.Side : Flagpole::kNobody;
        post.IsUp = post.Eyes == post.Side;
        // An enemy's army that comes by an empty one takes it, or sets fire to it where it has nobody close by who could man it
        if (post.Men || post.Watched > 0. || post.IsWreck)
            continue;
        for (const Army& army : m_armies)
        {
            const auto cHead = army.Is == State::kMarch && army.Waits <= 0. && army.Why == Purpose::kAttack ? army.Walk.Head() : std::nullopt;
            if (cHead && army.Side != post.Side && GetRelation(army.Side, post.Side) == Relation::kEnemy && Apart(post.X, post.Y, static_cast<float>(cHead->X), static_cast<float>(cHead->Y)) < kSetsFire)
            {
                bool canHold = army.Walk.GetAlive() >= kPoint.Least;
                if (canHold)
                {
                    canHold = false;
                    for (size_t place = 0; place < BattleRoad::kPlaces && !canHold; ++place)
                    {
                        const auto cMiddle = HolderOf(place) == army.Side ? MiddleOf(place) : std::nullopt;
                        canHold = cMiddle && Apart(static_cast<float>(cMiddle->X), static_cast<float>(cMiddle->Y), post.X, post.Y) < kSendsMenders;
                    }
                }
                if (canHold)
                    ConquerOutpost(post, army.Side, 0);
                else
                    BurnOutpost(post.Id, army.Side);
                break;
            }
        }
    }
    std::erase_if(m_outposts, [](const Outpost& acOne) { return acOne.Burns > 0. && acOne.Burns < 0.001; });
}

// More than fifteen on somebody's land who don't belong there: a villager comes running, and who has a lookout knows it sooner
void War::WatchBorders() noexcept
{
    std::erase_if(m_breaches, [&](const Breach& acOne) { return m_hours - acOne.Hour > kSaidAgain * 4. || m_hours < acOne.Hour; });
    for (const Army& army : m_armies)
    {
        const uint32_t cMen = army.Walk.GetAlive();
        if (army.Why != Purpose::kAttack || army.Is != State::kMarch || army.Waits > 0. || cMen <= kBreach || IsHiding(army))
            continue;
        const auto cHead = army.Walk.Head();
        if (!cHead)
            continue;
        const auto cX = static_cast<float>(cHead->X), cY = static_cast<float>(cHead->Y);
        size_t land = BattleRoad::kPlaces;
        double nearest = 1e18;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cMiddle = MiddleOf(place);
            const double cAway = cMiddle ? std::hypot(cMiddle->X - cHead->X, cMiddle->Y - cHead->Y) : 1e18;
            if (cAway < nearest)
                nearest = cAway, land = place;
        }
        for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
        {
            if (side == army.Side || GetRelation(side, army.Side) != Relation::kEnemy)
                continue;
            const Outpost* pLookout = nullptr;
            for (const Outpost& post : m_outposts)
            {
                if (post.Eyes < BattleSide::All().size() && (post.Eyes == side || GetRelation(side, post.Eyes) == Relation::kAlly) && LookoutPlace::Covers(post.Place, cX, cY))
                    pLookout = &post;
            }
            const bool cIsOnLand = land < BattleRoad::kPlaces && HolderOf(land) == side;
            if (!cIsOnLand && !pLookout)
                continue;
            if (std::any_of(m_breaches.begin(), m_breaches.end(), [&](const Breach& acOne) { return acOne.Side == side && acOne.Army == army.Id && (acOne.Place == land || (pLookout && m_hours - acOne.Hour < kSaidAgain)); }))
                continue;
            Breach breach{};
            breach.Side = side;
            breach.By = army.Side;
            breach.Army = army.Id;
            breach.Men = cMen;
            breach.Place = land;
            breach.X = cX, breach.Y = cY;
            breach.Hour = m_hours;
            breach.Outpost = pLookout ? pLookout->Id : 0;
            const std::string cAll = BattleSide::All()[army.Side].cpMen; // "some 40 of Whiterun's men"
            const std::string cWho = About(cMen) + (cMen >= 20 && cAll.find("'s ") != std::string::npos ? " of " : " ") + cAll;
            const std::string cFrom = army.From < BattleRoad::kPlaces ? std::string(" from ") + NameOf(army.From) : std::string{};
            if (pLookout)
                breach.Says = "The lookout in " + OutpostName(*pLookout) + " sees " + cWho + " coming" + cFrom + (land < BattleRoad::kPlaces ? std::string(", they are by ") + NameOf(land) : std::string{}) + "!";
            else
                breach.Says = "Somebody from " + std::string(NameOf(land)) + " comes running: " + cWho + " are on our land" + cFrom + "!";
            m_breaches.push_back(breach);
            m_toldBreaches.push_back(std::move(breach));
        }
    }
}

bool War::IsSeenFromOutpost(uint8_t aSide, const Army& acArmy) const noexcept
{
    const auto cHead = m_outposts.empty() || IsHiding(acArmy) ? std::nullopt : acArmy.Walk.Head();
    return cHead && std::any_of(m_outposts.begin(), m_outposts.end(), [&](const Outpost& acOne) {
        return acOne.Eyes < BattleSide::All().size() && (acOne.Eyes == aSide || GetRelation(aSide, acOne.Eyes) == Relation::kAlly) && LookoutPlace::Covers(acOne.Place, cHead->X, cHead->Y);
    });
}

std::vector<War::Breach> War::BreachesOf(uint8_t aSide) const noexcept
{
    std::vector<Breach> all;
    for (const Breach& breach : m_breaches)
    {
        const bool cIsThere = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acOne) { return acOne.Id == breach.Army && acOne.Is <= State::kSiege; });
        if (breach.Side == aSide && cIsThere && m_hours - breach.Hour < kSaidAgain * 4.)
            all.push_back(breach);
    }
    return all;
}

// A leader who plays by himself: some of those who hold a road towards an enemy put one up there, and an empty one gets men again
void War::WantOutposts(uint8_t aSide) noexcept
{
    if (!m_treasury.IsOn() || m_treasury.Of(aSide).Chest < 4. * OutpostGold())
        return;
    size_t places = 0, own = 0;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        places += HolderOf(place) == aSide;
    for (const Outpost& post : m_outposts)
        own += post.Side == aSide && post.Burns <= 0.;
    // Nobody up there: the closest place that can spare a few sends them
    for (const Outpost& post : m_outposts)
    {
        if (post.Side != aSide || post.Burns > 0. || post.IsWreck || post.Men || post.Watched > 0. || post.Near >= BattleRoad::kPlaces || !post.By.empty())
            continue;
        const bool cAreComing = std::any_of(m_squads.begin(), m_squads.end(), [&](const auto& acOne) {
            const SquadOrder& order = acOne.second.Squad::Order;
            return acOne.second.Side == aSide && order.Builds && Apart(static_cast<float>(order.X), static_cast<float>(order.Y), post.X, post.Y) < kNextTo;
        });
        size_t from = BattleRoad::kPlaces;
        double close = 45000.;
        for (size_t place = 0; place < BattleRoad::kPlaces && !cAreComing; ++place)
        {
            const auto cMiddle = HolderOf(place) == aSide && !IsHeld(place) && !IsRung(place) && WhoCanGo(aSide, place) >= 3. * kLeastBuilders ? MiddleOf(place) : std::nullopt;
            const double cAway = cMiddle ? std::hypot(cMiddle->X - post.X, cMiddle->Y - post.Y) : 1e18;
            if (cAway < close)
                close = cAway, from = place;
        }
        if (from >= BattleRoad::kPlaces)
            continue;
        const Kinds kinds = Whole<Kinds>(WarMix::Of(StockAt(from), static_cast<double>(kLeastBuilders)), kLeastBuilders);
        SquadOrder order{};
        order.Does = Duty::kWait;
        order.Place = static_cast<uint8_t>(from);
        order.Past = static_cast<uint8_t>(BattleRoad::kPlaces);
        order.X = post.X, order.Y = post.Y;
        order.Builds = true;
        std::string why;
        if (SendMen(aSide, static_cast<uint8_t>(from), kinds, order, {}, "nobody was left in " + OutpostName(post), why))
            break;
    }
    // The lookout places of the territories where he or an enemy has something: one that is free, or an enemy's that few men hold
    if (const auto it = m_nextTower.find(aSide); it != m_nextTower.end() && m_hours < it->second && it->second - m_hours <= kNextTower)
        return;
    const LookoutPlace* pBest = nullptr;
    const Outpost* pTheirs = nullptr;
    size_t home = BattleRoad::kPlaces;
    double best = 1e18;
    uint32_t men = 0;
    for (const LookoutPlace& spot : LookoutPlace::All())
    {
        const auto cX = static_cast<float>(spot.X), cY = static_cast<float>(spot.Y);
        const auto cStands = std::find_if(m_outposts.begin(), m_outposts.end(), [&](const Outpost& acOne) { return acOne.Place == spot.Id; });
        const Outpost* const pPost = cStands == m_outposts.end() ? nullptr : &*cStands;
        if (pPost && (pPost->Side == aSide || pPost->Burns > 0. || GetRelation(aSide, pPost->Side) != Relation::kEnemy || HasTruce(aSide, pPost->Side)))
            continue;
        if (!pPost && own >= std::min<size_t>(kMostOutposts, 1 + places / 3))
            continue;
        const bool cAreGoing = std::any_of(m_squads.begin(), m_squads.end(), [&](const auto& acOne) {
            const SquadOrder& order = acOne.second.Squad::Order;
            return acOne.second.Side == aSide && (order.Builds || order.Razes) && Apart(static_cast<float>(order.X), static_cast<float>(order.Y), cX, cY) < kNextTo;
        });
        if (cAreGoing)
            continue;
        const uint32_t cWants = pPost ? std::clamp<uint32_t>(pPost->Men * 2, kLeastBuilders + 1, 14) : kLeastBuilders;
        bool isHis = false, isEnemys = false;
        double close = kGoesFor;
        size_t from = BattleRoad::kPlaces;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cHolder = HolderOf(place);
            const auto cMiddle = cHolder ? MiddleOf(place) : std::nullopt;
            if (!cMiddle)
                continue;
            const bool cIsIn = LookoutPlace::TerritoryAt(cMiddle->X, cMiddle->Y) == spot.Territory;
            isEnemys = isEnemys || (cIsIn && GetRelation(aSide, *cHolder) == Relation::kEnemy);
            if (*cHolder != aSide)
                continue;
            isHis = isHis || cIsIn;
            const double cAway = std::hypot(cMiddle->X - cX, cMiddle->Y - cY);
            if (cAway < close && !IsHeld(place) && !IsRung(place) && WhoCanGo(aSide, place) >= 3. * cWants)
                close = cAway, from = place;
        }
        // One of an enemy in his own land bothers him most. And one in theirs shows what they have, before he goes for that land (13:42)
        const double cCosts = close * (pPost ? 0.7 : 1.) * (isHis ? 1. : 1.6);
        if ((isHis || isEnemys) && from < BattleRoad::kPlaces && cCosts < best)
            best = cCosts, pBest = &spot, pTheirs = pPost, home = from, men = cWants;
    }
    if (!pBest)
        return;
    m_nextTower[aSide] = m_hours + kNextTower;
    const Kinds kinds = Whole<Kinds>(WarMix::Of(StockAt(home), static_cast<double>(men)), men);
    SquadOrder order{};
    order.Does = Duty::kWait;
    order.Place = static_cast<uint8_t>(home);
    order.Past = static_cast<uint8_t>(BattleRoad::kPlaces);
    order.X = pBest->X, order.Y = pBest->Y;
    // Who has as many as he can man already has theirs torn down
    order.Razes = pTheirs && own >= std::min<size_t>(kMostOutposts, 1 + places / 3);
    order.Builds = !order.Razes;
    const std::string cWhere = pBest->Province < BattleRoad::kPlaces ? NameOf(pBest->Province) : "the road";
    std::string why;
    if (SendMen(aSide, static_cast<uint8_t>(home), kinds, order, {}, pTheirs ? "from " + OutpostName(*pTheirs) + " they see everything we do" : "from there one sees the whole territory", why))
        m_news.push_back(std::to_string(men) + " " + BattleSide::All()[aSide].cpMen + " of " + NameOf(home) + (pTheirs ? (order.Razes ? " go to tear down " : " go to conquer ") + OutpostName(*pTheirs) : " go to put up an outpost by " + cWhere));
}

std::string War::WriteOutposts(const std::function<std::string(size_t)>& acWordOf) const noexcept
{
    std::string text;
    const auto cText = [](double aValue) { return std::to_string(static_cast<long long>(std::lround(aValue))); };
    for (const Outpost& post : m_outposts)
    {
        if (post.Burns > 0. || post.Near >= BattleRoad::kPlaces)
            continue;
        text += std::string("tower ") + BattleSide::All()[post.Side].cpKey + " " + acWordOf(post.Near) + " " + cText(post.X) + " " + cText(post.Y) + " " + cText(post.Z) + " " + std::to_string(post.Turn) + (post.IsWreck ? " 2" : " 1") + (post.Health < 1. ? "h" + cText(post.Health * 1000.) : "") + " " +
                cText(post.Work * 1000.) + " " + BattleSide::All()[post.Built].cpKey + " " + post.By + "\n";
    }
    return text;
}

bool War::ReadOutposts(const std::vector<std::string>& acWord) noexcept
{
    if (acWord.empty() || acWord[0] != "tower")
        return false;
    if (acWord.size() < 10)
        return true;
    std::string where = acWord[2];
    std::replace(where.begin(), where.end(), '_', ' ');
    const size_t cSide = BattleSide::Find(acWord[1]), cBuilt = BattleSide::Find(acWord[9]), cNear = FindPlace(where);
    const auto cNumber = [&](size_t aAt) { return std::strtod(acWord[aAt].c_str(), nullptr); };
    if (cSide >= BattleSide::All().size() || cNear >= BattleRoad::kPlaces || m_outposts.size() >= LookoutPlace::All().size())
        return true;
    Outpost post{};
    post.Id = ++m_lastOutpost;
    post.Side = static_cast<uint8_t>(cSide);
    post.Built = static_cast<uint8_t>(cBuilt < BattleSide::All().size() ? cBuilt : cSide);
    post.Near = static_cast<uint8_t>(cNear);
    post.X = static_cast<float>(cNumber(3)), post.Y = static_cast<float>(cNumber(4)), post.Z = static_cast<float>(cNumber(5));
    post.Turn = static_cast<int16_t>(std::clamp(cNumber(6), -360., 360.));
    const LookoutPlace* const pSpot = PlaceBy(post.X, post.Y, 500.f);
    if (!pSpot || std::any_of(m_outposts.begin(), m_outposts.end(), [&](const Outpost& acOne) { return acOne.Place == pSpot->Id; }))
        return true;
    post.Place = pSpot->Id;
    post.Work = std::clamp(cNumber(8) / 1000., 0., 1.);
    post.IsWreck = acWord[7].starts_with('2');
    if (const size_t cHealth = acWord[7].find('h'); cHealth != std::string::npos)
        post.Health = std::clamp(std::strtod(acWord[7].c_str() + cHealth + 1, nullptr) / 1000., 0.01, 1.);
    post.Fell = m_hours;
    for (size_t i = 10; i < acWord.size(); ++i)
        post.By += (i > 10 ? " " : "") + acWord[i];
    if (std::isfinite(post.X) && std::isfinite(post.Y) && std::isfinite(post.Z))
        m_outposts.push_back(std::move(post));
    return true;
}
