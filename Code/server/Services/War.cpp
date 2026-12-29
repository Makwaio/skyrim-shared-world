#include "War.h"
#include "Settlements.h"

#include <Structs/BattleField.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <sstream>

namespace
{
constexpr double kReported = 120.;   // seconds that everybody can still ask how it ended
constexpr uint32_t kIds = 0xFFFFF;   // it has to fit into a soldier's tag together with the number of their group, and those above are of patrols
constexpr size_t kOrders = 40;       // that are remembered, and deals
constexpr double kDealLasts = 336.;  // hours until somebody who wants to help has to have a reason for it
constexpr size_t kHelpers = 2;       // cities that send soldiers by themselves
constexpr size_t kRivals = 16;       // who can fight each other for the same city, besides those who have it: all who come
constexpr uint32_t kFewest = 5;      // nobody sends fewer
constexpr uint32_t kOwnMen = 19;     // fall in with a player who commands, the rest of an army walks along by itself
constexpr double kWaitsForLead = 900., kLeadIsGone = 180.; // seconds until they go without him: when he doesn't come, or plays no more
constexpr float kFallsIn = 3500.f, kStandsBy = 9000.f;     // so close to them he has to be, and to a place he holds or looks after
constexpr double kHoldsFor = 600.;                         // seconds, then a place counts as held
constexpr uint32_t kRoundMen = 12, kUsualRound = 24, kMostOnRound = 48; // in one group on patrol, when nobody says how many, and at most
constexpr double kUsual = 100.;      // who wait at a place nobody has looked at, as far as the others think
constexpr double kCampPeople = 50.; // what a camp is worth to a ruler, compared with the people of a city
constexpr double kMostAtHome = 2.;   // armies' worth of fighters, however many come back
constexpr float kPassing = 7000.f;   // from the middle of a town to the head of an army that comes by
constexpr float kThroughIt = 2500.f; // a road this close to the middle of a place goes through it, it can't be walked past
constexpr double kAcross = 0.5;       // so much less likely is a raid on a place that none of their own borders on
constexpr float kRoadOff = 6000.f;   // they step over to a road that runs this close
constexpr float kRoadBack = 10000.f; // and so far when a courier calls them back
constexpr double kCourierPace = 3.;  // how much faster than an army somebody is who rides with what was told, at the least
constexpr double kCourierLate = 45.; // seconds on top of that, then he's there whether anybody saw him or not
constexpr double kGathers = 1200.;   // seconds a leader waits for the men of his other places before an attack, at the most
constexpr double kCouncil = 90.;     // seconds their commanders talk it over then
constexpr double kComesFrom = 900.;  // seconds on foot: from so far behind men come to where they meet
constexpr size_t kComeToo = 2;       // from so many places besides those next to it
constexpr double kMenPerHead = 2.5;  // soldiers a place can keep for each of its people, the most
constexpr double kCityAtLeast = 90., kVillageAtLeast = 30.; // however few live there
constexpr double kHolds = 600.;      // seconds the winners stay in a town before anybody is sent on from there
constexpr double kOverruns = 120.;   // and as long it takes to overrun a village that players are watching
constexpr double kRests = 0.;      // seconds a side lays low after a battle it started, nobody new is sent out

const BattleMuster* PostAt(size_t aPlace) noexcept
{
    const auto posts = BattleMuster::All();
    const auto it = std::find_if(posts.begin(), posts.end(), [&](const BattleMuster& acPost) { return acPost.Hold == aPlace; });
    return it == posts.end() ? nullptr : &*it;
}

float Flat(const BattleGround::Point& acA, float aX, float aY) noexcept
{
    return std::hypot(static_cast<float>(acA.X) - aX, static_cast<float>(acA.Y) - aY);
}

// A third of the way across the map: who is further off doesn't hear of it
float MapThird() noexcept
{
    static const float s_third = [] {
        float most = 0.f;
        for (const BattleMuster& one : BattleMuster::All())
        {
            for (const BattleMuster& other : BattleMuster::All())
                most = std::max(most, Flat(one.Middle, static_cast<float>(other.Middle.X), static_cast<float>(other.Middle.Y)));
        }
        return most / 3.f;
    }();
    return s_third;
}

bool IsFar(size_t aOne, size_t aOther) noexcept
{
    const BattleMuster* pOne = PostAt(aOne);
    const BattleMuster* pOther = PostAt(aOther);
    return pOne && pOther && Flat(pOne->Middle, static_cast<float>(pOther->Middle.X), static_cast<float>(pOther->Middle.Y)) > MapThird();
}

// The road to a place that runs closest by where somebody stands, the one from aFirst when that one is close enough
const BattleRoad* RoadBy(const Battle::Spot& acAt, size_t aFirst, size_t aTo, float aOff, size_t& aFrom) noexcept
{
    const BattleRoad* pBest = nullptr;
    float best = aOff;
    for (size_t i = 0; i <= BattleRoad::kPlaces; ++i)
    {
        const size_t cFrom = i ? i - 1 : aFirst;
        const BattleRoad* pRoad = cFrom < BattleRoad::kPlaces && cFrom != aTo ? BattleRoad::Of(cFrom, aTo) : nullptr;
        if (!pRoad)
            continue;
        float off = 0.f;
        static_cast<void>(pRoad->Find(acAt.X, acAt.Y, 0., pRoad->GetLength(), &off));
        if (off < best)
        {
            best = off;
            pBest = pRoad;
            aFrom = cFrom;
            if (!i)
                break;
        }
    }
    return pBest;
}
constexpr double kSoonGone = 0.8;    // of an army: with so many of them on the first day it still takes a while until they leave
constexpr double kFarAway = 40.;     // minutes. A city twice as far is attacked half as often
constexpr uint32_t kFirstField = 1u << 24; // never the number of an army or a patrol
constexpr double kToTheField = 6000.; // so far they step off the road to fight on open land
constexpr double kMeets = 1500.;     // two armies on the same road
constexpr double kEnemies = -40., kAllies = 40., kKeeps = 10.; // feelings that make them, and how far they have to change to end it
constexpr double kAttacked = -40., kFoughtOnTheRoad = -10., kFoughtTogether = 20., kHelped = 25.;
constexpr double kRefused = -5.;                                      // an envoy who comes home with a no
constexpr double kTiredAfter = 240., kEnvoyStays = 48., kAsksAgain = 72.; // hours: of a war until they think of peace, and so on
constexpr size_t kMostReplies = 40, kMostStandings = 500, kLongestName = 32, kLongestPeople = 24;
constexpr double kDusk = 20., kDawn = 5., kLastAttack = 1.; // o'clock, for those who hide from the day. They need the rest of the night for the city
constexpr double kCloseBy = 6000.;   // from the city, that's where they wait for the next one
constexpr double kAgain = 168.;      // hours until the same deed counts again
constexpr double kMorning = 8., kEvening = 20.; // o'clock, when wagons with taxes leave
constexpr double kCloseAtStart = 20.; // feelings of two who have the same enemies and no quarrel
constexpr double kWorthIt = 100.; // gold, less than that waits for the next day

const char* const kPurposes[] = {"attack", "help", "home", "meet"};
const char* const kRelations[] = {"enemy", "neutral", "ally"};
const char* const kSteps[] = {"trains", "marches", "won", "lost", "off"};
// How much an army wants a farm or a mill, next to a village or a city of the same size
constexpr double kFarmDraws = 0.3;

// Where they come from who have no city, in the order of BattleRoad::Camp
struct Place
{
    const char* cpWord{}; // without a space, for the saved world
    const char* cpName{};
};
constexpr Place kPlaces[] = {
    {"shore", "the shore"},
    {"reach", "the Reach"},
    {"embassy", "the Thalmor Embassy"},
    {"dunmethpass", "Dunmeth Pass"},
    {"hammerfell", "Hammerfell"},
    {"largashbur", "Largashbur"},
    {"icewater", "Icewater Jetty"},
    {"dayspring", "Dayspring Canyon"},
    {"vigilhall", "the Hall of the Vigilant"},
    {"town", "the Dragonborn's town"},
    {"valtheim", "Valtheim Towers"},
};
static_assert(BattleRoad::kShore + std::size(kPlaces) == BattleRoad::kVillages);

const Place& CampAt(size_t aPlace) noexcept
{
    return kPlaces[std::min<size_t>(aPlace - BattleRoad::kShore, std::size(kPlaces) - 1)];
}

std::string Text(double aValue) noexcept
{
    std::ostringstream text;
    text << std::round(aValue * 10000.) / 10000.;
    return text.str();
}

double Number(const std::string& acText) noexcept
{
    const double cValue = std::strtod(acText.c_str(), nullptr);
    return std::isfinite(cValue) ? cValue : 0.;
}

uint32_t Count(double aValue) noexcept
{
    return static_cast<uint32_t>(std::lround(std::clamp(aValue, 0., 5000.)));
}

std::string WordOf(size_t aPlace) noexcept
{
    const BattleMuster* pVillage = aPlace >= BattleRoad::kVillages ? BattleMuster::At(aPlace) : nullptr;
    return aPlace < BattleGround::All().size() ? BattleGround::All()[aPlace].cpName : pVillage ? pVillage->cpName : CampAt(aPlace).cpWord;
}

const char* MenOf(uint8_t aSide) noexcept
{
    return BattleSide::All()[aSide].cpMen;
}

// Hours they can walk from here on, 0 when they have to wait for the next night
double DarkFor(double aHour, bool aIsClose) noexcept
{
    const double cEnd = aIsClose ? kLastAttack : kDawn;
    return aHour >= kDusk ? 24. - aHour + cEnd : std::max(0., cEnd - aHour);
}
} // namespace

War::War() noexcept
{
    const auto& sides = BattleSide::All();
    for (const BattleGround& ground : BattleGround::All())
    {
        m_cities.emplace_back();
        m_cities.back().Owner = ground.Side;
        m_cities.back().Guards = m_rules.Guards;
    }
    for (size_t place = BattleRoad::kVillages; place < BattleRoad::kPlaces; ++place)
    {
        m_villages.emplace_back();
        m_villages.back().Owner = FirstOwnerOf(place);
        m_villages.back().Guards = MostGuards(place);
    }
    m_treasury.Start(sides.size(), std::vector<uint32_t>(m_cities.size() + m_villages.size()));
    CountPeople();
    for (uint8_t side = 0; side < sides.size(); ++side)
        m_treasury.Of(side).Thrift = std::array{0.1, 0.3, 0.5}[m_random() % 3]; // bold, ordinary and patient rulers
    // They don't all leave at the same time
    std::uniform_real_distribution<double> part(0., kSoonGone);
    for (const BattleSide& side : sides)
        m_camps.push_back({side.IsAsleep ? static_cast<double>(side.Ready) : std::floor(m_rules.Muster * part(m_random)), !side.IsAsleep, side.HasCamp, 0., std::nullopt});
    for (uint8_t one = 0; one < sides.size(); ++one)
    {
        for (uint8_t other = one + 1; other < sides.size(); ++other)
        {
            const uint32_t cOne = 1u << one, cOther = 1u << other;
            const bool cAreEnemies = sides[one].Enemies & cOther || sides[other].Enemies & cOne, cAreAllies = sides[one].Allies & cOther || sides[other].Allies & cOne;
            Bond& bond = BondOf(one, other);
            bond.Is = cAreEnemies ? Relation::kEnemy : cAreAllies ? Relation::kAlly : Relation::kNeutral;
            bond.Feelings = cAreEnemies ? kEnemies - 2. * kKeeps : cAreAllies ? kAllies + 2. * kKeeps : sides[one].Close & cOther || sides[other].Close & cOne ? kCloseAtStart : 0.;
        }
    }
}

const char* War::NameOf(size_t aPlace) noexcept
{
    const BattleMuster* pVillage = aPlace >= BattleRoad::kVillages ? BattleMuster::At(aPlace) : nullptr;
    return aPlace < BattleGround::All().size() ? BattleGround::All()[aPlace].cpName : pVillage ? pVillage->cpTitle : CampAt(aPlace).cpName;
}

const char* War::NameOf(Relation aRelation) noexcept
{
    return kRelations[static_cast<size_t>(aRelation)];
}

size_t War::FindPlace(const std::string& acName) noexcept
{
    const auto it = std::find_if(std::begin(kPlaces), std::end(kPlaces), [&](const Place& acPlace) { return acName == acPlace.cpWord; });
    if (it != std::end(kPlaces))
        return BattleRoad::kShore + (it - std::begin(kPlaces));
    for (size_t place = BattleRoad::kVillages; place < BattleRoad::kPlaces; ++place)
    {
        if (acName == WordOf(place) || acName == NameOf(place))
            return place;
    }
    const size_t cCity = BattleGround::Find(acName);
    return cCity < BattleGround::All().size() ? cCity : static_cast<size_t>(BattleRoad::kPlaces);
}

void War::SetRules(const Rules& acRules) noexcept
{
    m_rules = acRules;
    m_treasury.SetRules(acRules.Money);
    m_captives.SetRules(acRules.Prison);
    CountPeople();
    for (size_t i = 0; i < m_villages.size(); ++i)
        m_villages[i].Guards = std::min<double>(m_villages[i].Guards, MostGuards(BattleRoad::kVillages + i));
}

// ---- Villages --------------------------------------------------------------------------------------------------------------

War::City* War::TownAt(size_t aPlace) noexcept
{
    if (aPlace < m_cities.size())
        return &m_cities[aPlace];
    return HasVillages() && aPlace >= BattleRoad::kVillages && aPlace < BattleRoad::kPlaces ? &m_villages[aPlace - BattleRoad::kVillages] : nullptr;
}

std::vector<size_t> War::Towns() const noexcept
{
    std::vector<size_t> towns;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (TownAt(place))
            towns.push_back(place);
    }
    return towns;
}

size_t War::CityOf(size_t aTown) noexcept
{
    const BattleMuster* pVillage = aTown >= BattleRoad::kVillages ? BattleMuster::At(aTown) : nullptr;
    return pVillage ? pVillage->City : aTown;
}

uint8_t War::FirstOwnerOf(size_t aTown) noexcept
{
    static const size_t s_dragonborn = BattleSide::Find("dragonborn");
    if (aTown == BattleRoad::kSeat && s_dragonborn < BattleSide::All().size())
        return static_cast<uint8_t>(s_dragonborn);
    return BattleGround::All()[std::min(CityOf(aTown), BattleGround::All().size() - 1)].Side;
}

size_t War::CountVillages(uint8_t aSide) const noexcept
{
    return HasVillages() ? std::count_if(m_villages.begin(), m_villages.end(), [&](const City& acVillage) { return acVillage.Owner == aSide; }) : 0;
}

std::optional<uint8_t> War::WhoseIs(size_t aPlace) const noexcept
{
    const City* pTown = TownAt(aPlace);
    return pTown ? std::optional(pTown->Owner) : LordOf(aPlace);
}

// Nobody goes for a city that is switched off, or for what belongs to it
bool War::IsAttackable(size_t aPlace) const noexcept
{
    const size_t cCity = CityOf(aPlace);
    return TownAt(aPlace) ? cCity < m_rules.IsOpen.size() && m_rules.IsOpen[cCity] : m_rules.Camps > 0.;
}

// Whoever lives in a village pays there, or in the city when it goes with that
void War::CountPeople() noexcept
{
    const auto& grounds = BattleGround::All();
    for (size_t i = 0; i < grounds.size(); ++i)
        m_treasury.At(i).People = grounds[i].Folk;
    for (size_t place = BattleRoad::kVillages; place < BattleRoad::kPlaces; ++place)
    {
        const BattleMuster* pVillage = BattleMuster::At(place);
        uint32_t& city = m_treasury.At(pVillage->City).People;
        // Only the nine villages of the holds were counted with their city. The farms, mines and new towns bring their own people:
        // taken out of the cities too, Windhelm and Falkreath had nobody left who paid
        const bool cIsOfCity = place < BattleRoad::kSeat;
        const uint32_t cHere = !HasVillages() ? 0 : cIsOfCity ? std::min(city, pVillage->Folk) : pVillage->Folk;
        if (cIsOfCity)
            city -= cHere;
        m_treasury.At(TillOf(place)).People = cHere;
    }
}

// ---- Barracks --------------------------------------------------------------------------------------------------------------

std::optional<uint8_t> War::HolderOf(size_t aPlace) const noexcept
{
    if (const City* pTown = TownAt(aPlace))
        return pTown->Owner;
    const auto cLord = LordOf(aPlace);
    return cLord && m_camps[*cLord].IsStanding ? cLord : std::nullopt;
}

double War::ReadyOf(uint8_t aSide) const noexcept
{
    double all = m_camps[aSide].Fighters;
    const auto posts = BattleMuster::All();
    for (size_t i = 0; m_rules.Posts.IsOn && i < posts.size(); ++i)
        all += HolderOf(posts[i].Hold) == aSide ? m_posts[i].Ready : 0.;
    return all;
}

double War::ReadyAt(size_t aPlace) const noexcept
{
    if (!m_rules.Posts.IsOn)
    {
        if (aPlace < m_cities.size())
            return m_camps[m_cities[aPlace].Owner].Fighters / static_cast<double>(std::max<size_t>(1, CountCities(m_cities[aPlace].Owner)));
        const auto cLord = LordOf(aPlace);
        return cLord ? m_camps[*cLord].Fighters : 0.;
    }
    const auto posts = BattleMuster::All();
    double all = 0.;
    for (size_t i = 0; i < posts.size(); ++i)
        all += posts[i].Hold == aPlace ? m_posts[i].Ready : 0.;
    return all;
}

double War::WhoCanGo(uint8_t aSide, size_t aFrom) const noexcept
{
    if (!m_rules.Posts.IsOn)
        return std::floor(m_camps[aSide].Fighters);
    const double cReady = ReadyAt(aFrom), cStays = std::max(cReady * m_rules.Posts.Stays, static_cast<double>(m_rules.Posts.Garrison));
    return std::min<double>(std::max(0., std::floor(cReady - cStays)), m_rules.Posts.Most);
}

void War::Spend(uint8_t aSide, double aCount, size_t aPlace) noexcept
{
    aCount = m_rules.Posts.IsOn ? std::round(aCount) : aCount;
    const auto cTake = [&](double& aFrom) {
        const double cTaken = std::clamp(aCount, 0., aFrom);
        aFrom -= cTaken;
        aCount -= cTaken;
    };
    const auto posts = BattleMuster::All();
    for (const bool cIsThere : {true, false})
    {
        for (size_t i = 0; m_rules.Posts.IsOn && i < posts.size(); ++i)
        {
            if ((posts[i].Hold == aPlace) == cIsThere && HolderOf(posts[i].Hold) == aSide)
                cTake(m_posts[i].Ready);
        }
    }
    cTake(m_camps[aSide].Fighters);
}

void War::SetFighters(uint8_t aSide, double aFighters) noexcept
{
    Spend(aSide, 1e9);
    m_camps[aSide].Fighters = std::clamp(aFighters, 0., 5000.); // with barracks they're at the seat of their ruler a second later
}

std::vector<BattleMuster::Door> War::DoorsOf(size_t aPost) const noexcept
{
    const BattleMuster& post = BattleMuster::All()[aPost];
    std::vector<BattleMuster::Door> doors(post.Doors.begin(), post.Doors.end());
    for (const auto& [_, built] : m_built)
    {
        if (built.Post == aPost)
            doors.push_back(built.Door);
    }
    return doors;
}

uint32_t War::BarracksOf(size_t aPost) const noexcept
{
    const BattleMuster& post = BattleMuster::All()[aPost];
    const auto cBuilt = static_cast<uint32_t>(std::count_if(m_built.begin(), m_built.end(), [&](const auto& acOne) { return acOne.second.Post == aPost; }));
    switch (post.Is)
    {
    case BattleMuster::Kind::kCity: return m_rules.Posts.City + cBuilt;
    case BattleMuster::Kind::kTown: return m_rules.Posts.Town + cBuilt;
    case BattleMuster::Kind::kHome: return m_rules.Posts.Home + cBuilt;
    case BattleMuster::Kind::kBuilt: return cBuilt;
    default: return 1 + cBuilt;
    }
}

void War::Build(uint32_t aNumber, const BattleMuster::Door& acDoor) noexcept
{
    const auto posts = BattleMuster::All();
    const auto cAway = [&](const BattleMuster& acPost) { return std::hypot(static_cast<double>(acPost.Middle.X) - acDoor.At.X, static_cast<double>(acPost.Middle.Y) - acDoor.At.Y); };
    const auto it = std::min_element(posts.begin(), posts.end(), [&](const BattleMuster& acA, const BattleMuster& acB) { return cAway(acA) < cAway(acB); });
    if (it != posts.end())
        m_built[aNumber] = {static_cast<size_t>(it - posts.begin()), acDoor};
}

double War::PerMinute(size_t aPlace) const noexcept
{
    const auto cHolder = HolderOf(aPlace);
    uint32_t each = 0;
    for (size_t i = 0; cHolder && i < m_posts.size(); ++i)
        each += BattleMuster::All()[i].Hold == aPlace ? BarracksOf(i) : 0;
    return each ? each * 60. / std::max(m_rules.Posts.Every, 0.1) * m_rules.Trains * m_camps[*cHolder].Speed : 0.;
}

uint32_t War::RaidsOf(uint8_t aSide) const noexcept
{
    std::set<size_t> goals;
    for (const Army& army : m_armies)
    {
        if (army.Side == aSide && army.Why == Purpose::kAttack && army.Is <= State::kSiege)
            goals.insert(army.To);
    }
    return static_cast<uint32_t>(goals.size());
}

void War::Recruit(double aSeconds) noexcept
{
    const auto posts = BattleMuster::All();
    if (!m_rules.Posts.IsOn)
    {
        for (size_t i = 0; i < posts.size(); ++i) // it was on before
        {
            if (const double cReady = std::exchange(m_posts[i].Ready, 0.); cReady > 0. && HolderOf(posts[i].Hold))
                m_camps[*HolderOf(posts[i].Hold)].Fighters += cReady;
        }
        return;
    }
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_camps[side].Fighters > 0. && SeatOf(side) < BattleRoad::kPlaces)
            GoHome(side, std::exchange(m_camps[side].Fighters, 0.));
    }
    for (uint8_t side = 0; side < m_camps.size(); ++side)
        Return(side);
    const double cEvery = std::max(m_rules.Posts.Every, 0.1);
    for (size_t i = 0; i < posts.size(); ++i)
    {
        Post& post = m_posts[i];
        const size_t cPlace = posts[i].Hold;
        const auto cHolder = HolderOf(cPlace);
        if (!cHolder)
        {
            post = {};
            continue;
        }
        const Camp& camp = m_camps[*cHolder];
        const double cMost = MostAt(i);
        const uint32_t cAttackers = CountAttackers(cPlace);
        if (ReadyAt(cPlace) >= cMost || (cAttackers && !m_rules.Battles.IsOn) || IsPaused(cPlace))
        {
            post.Due = 0.;
            continue;
        }
        // Nobody comes out of a barracks where somebody else's flag flies, or their own is down
        const auto flags = FlagsAt(cPlace);
        const auto cShut = cAttackers ? static_cast<uint32_t>(std::count_if(flags.begin(), flags.empty() ? flags.end() : flags.end() - 1, [&](const Flagpole& acFlag) { return acFlag.Side != *cHolder || (acFlag.Raises != Flagpole::kNobody && acFlag.Up >= 0.5); })) : 0u;
        const uint32_t cOpen = BarracksOf(i) - std::min(BarracksOf(i), cShut);
        post.Due += aSeconds * m_rules.Trains * camp.Speed;
        for (; post.Due >= cEvery; post.Due -= cEvery)
        {
            // In the middle of a fight only as long as they can be paid
            for (uint32_t left = cOpen; left && ReadyAt(cPlace) < cMost; --left)
            {
                if (m_treasury.IsOn() && !cAttackers && ReadyAt(cPlace) >= m_rules.Posts.Garrison && m_treasury.Of(*cHolder).Chest < m_treasury.PriceOf(*cHolder) * (m_rules.Posts.Reserve + 1.))
                    break; // the rest is for the walls
                post.Ready += m_treasury.Buy(*cHolder, PriceFactor(*cHolder, MixAt(*cHolder, cPlace))) || (!cAttackers && std::uniform_real_distribution<double>(0., 1.)(m_random) < m_rules.Posts.Poor) ? 1. : 0.;
            }
        }
    }
}

void War::Return(uint8_t aSide) noexcept
{
    Camp& camp = m_camps[aSide];
    const BattleSide& side = BattleSide::All()[aSide];
    if (!IsBeaten(aSide) || RaidsOf(aSide) || side.Decides) // what becomes of the Dragonborn's own people is his to say
    {
        camp.BurntAt.reset();
        return;
    }
    camp.BurntAt = camp.BurntAt.value_or(m_hours);
    if (m_hours - *camp.BurntAt < m_rules.Posts.Back)
        return;
    camp.BurntAt.reset();
    if (side.HasCamp)
    {
        camp.IsStanding = true;
        GoHome(aSide, m_rules.Posts.Hides);
        m_news.push_back(std::string(side.cpName) + " have a camp again, at " + NameOf(side.Camp));
        return;
    }
    // Those who never had one gather in the woods and go for the city that was theirs
    const size_t cHome = HomeOf(aSide);
    std::vector<std::pair<size_t, double>> roads;
    for (size_t i = 0; cHome < m_cities.size() && i < m_cities.size(); ++i)
    {
        if (const BattleRoad* pRoad = i == cHome ? nullptr : BattleRoad::Of(i, cHome))
            roads.emplace_back(i, 1. / std::max(pRoad->GetLength(), 1.));
    }
    if (roads.empty())
        return;
    const size_t cFrom = Pick(roads);
    camp.IsAwake = true;
    if (const Army* pArmy = Send(aSide, Purpose::kAttack, cFrom, cHome, m_rules.Posts.Rises, true, BattleRoad::Of(cFrom, cHome)->GetLength() * 0.6))
        m_news.push_back(std::to_string(pArmy->Sent) + " " + CalledOf(aSide).People + " have come together in the woods, they want " + NameOf(cHome) + " back");
}

void War::SendOut() noexcept
{
    for (uint8_t side = 0; side < m_camps.size() && m_rules.Posts.IsOn; ++side)
    {
        Camp& camp = m_camps[side];
        if (!camp.IsAwake || IsBeaten(side) || camp.Rests > 0. || m_hours < camp.ThinksAt || RaidsOf(side) >= m_rules.Posts.Raids || m_operations.count(side))
            continue;
        // Who has soldiers to spare, and isn't about to be attacked. Whoever is far away yet stops nobody, by then there are others
        const auto cIsClose = [&](size_t aPlace) {
            return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aPlace && acArmy.Why == Purpose::kAttack && (acArmy.Is == State::kSiege || (acArmy.Is == State::kMarch && TimeOf(acArmy) < m_rules.Posts.Stay)); });
        };
        std::vector<size_t> ready;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            if (HolderOf(i) == side && WhoCanGo(side, i) >= MusterOf(side) && !cIsClose(i) && !IsHeld(i) && !(TownAt(i) && TownAt(i)->Holds > 0.))
                ready.push_back(i);
        }
        if (ready.empty())
            continue;
        camp.ThinksAt = m_hours + 1.;
        if (camp.Goal)
        {
            const size_t cGoal = *camp.Goal;
            const uint8_t cOwner = *WhoseIs(cGoal);
            const auto cWay = [&](size_t aFrom) { return aFrom == cGoal || !BattleRoad::Of(aFrom, cGoal) ? 1e9 : BattleRoad::Of(aFrom, cGoal)->GetLength(); };
            const size_t cFrom = *std::min_element(ready.begin(), ready.end(), [&](size_t aA, size_t aB) { return cWay(aA) < cWay(aB); });
            if (cOwner == side || GetRelation(side, cOwner) == Relation::kAlly || HasTruce(side, cOwner) || !Launch(side, cGoal, cFrom))
                camp.Goal.reset();
        }
        else if (!BattleSide::All()[side].IsPeaceful && !Raid(side, ready))
            camp.Idle += 1.;
    }
}

// From one place, or from several who get there together. Only where they see a chance: more soldiers come out all the time, on both sides
bool War::Raid(uint8_t aSide, const std::vector<size_t>& acReady) noexcept
{
    struct Aim
    {
        size_t Goal{};
        std::vector<std::pair<uint8_t, size_t>> From;
        double Weight{};
    };
    Camp& camp = m_camps[aSide];
    const Barracks& rules = m_rules.Posts;
    const auto cTime = [&](size_t aFrom, size_t aTo) {
        const BattleRoad* pRoad = aFrom == aTo ? nullptr : BattleRoad::Of(aFrom, aTo);
        return pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
    };
    // A leader who plans attacks where it pays most, takes a little more risk for it, and leaves no place open that an enemy
    // with as many men could be in within ten minutes
    const bool cPlans = m_rules.LeadersPlan && !m_played.count(aSide);
    std::vector<size_t> ready = acReady;
    std::erase_if(ready, [&](size_t aFrom) {
        for (size_t place = 0; cPlans && place < BattleRoad::kPlaces; ++place)
        {
            if (const auto cHolder = HolderOf(place); cHolder && *cHolder != aSide && GetRelation(aSide, *cHolder) == Relation::kEnemy && cTime(place, aFrom) < 600. && ReadyAt(place) > ReadyAt(aFrom) * 0.8)
                return true;
        }
        return false;
    });
    if (ready.empty())
        return false;
    std::vector<Aim> aims;
    for (size_t goal = 0; goal < BattleRoad::kPlaces; ++goal)
    {
        const bool cIsTown = TownAt(goal) != nullptr;
        const auto cOwner = HolderOf(goal);
        // Against a settlement one army is enough, they don't all pile up there
        const bool cIsVillage = cIsTown && goal >= m_cities.size();
        if (!cOwner || cOwner == aSide || !IsAttackable(goal))
            continue;
        const Relation cRelation = GetRelation(aSide, *cOwner);
        if (cRelation == Relation::kAlly || HasTruce(aSide, *cOwner) || (!cIsTown && BattleSide::All()[*cOwner].IsPeaceful && cRelation != Relation::kEnemy) || cTime(ready.front(), goal) > 1e8 ||
            std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return (cIsVillage || acArmy.Side == aSide) && acArmy.To == goal && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }))
            continue;
        // Traders and beggars tell what they've seen there. It's not as good as what a scout says
        if (!IsKnown(aSide, goal))
            camp.Known[goal] = {std::round(DefendersAt(goal) * std::uniform_real_distribution<double>(1. - rules.Hearsay, 1. + rules.Hearsay)(m_random)), m_hours};
        std::vector<size_t> closest = ready;
        std::sort(closest.begin(), closest.end(), [&](size_t aA, size_t aB) { return cTime(aA, goal) < cTime(aB, goal); });
        const auto cFriends = PartnersFor(aSide, *cOwner, goal);
        double men = 0.;
        for (const auto& [who, from] : cFriends)
            men += WhoCanGo(who, from);
        Aim aim{goal, cFriends, 0.};
        for (size_t i = 0; i < closest.size() && i < rules.Together; ++i)
        {
            if (cTime(closest[i], goal) > (i ? rules.TogetherWay : 1e8))
                break;
            aim.From.insert(aim.From.begin() + i, {aSide, closest[i]});
            men += WhoCanGo(aSide, closest[i]);
            const double cSees = Believes(aSide, goal, men);
            // With everything full nobody new comes out, so they may as well go
            // Whoever has no city and has waited long with a full band takes the risk
            const double cTired = CountCities(aSide) ? 0. : std::min(0.35, camp.Idle * 0.004);
            if (m_rules.Rulers.IsOn && cSees < Dares(aSide) - (cPlans ? 0.12 : 0.) - cTired - (men >= 0.75 * rules.Most * static_cast<double>(i + 1) ? rules.Bolder : 0.))
                continue;
            const double cPeople = cIsTown ? PeopleOf(goal) : kCampPeople * m_rules.Camps;
            aim.Weight = (cPeople + 15.) / (cTime(closest[0], goal) / 60. + 10.) * cSees * (cRelation == Relation::kEnemy ? 1. : m_rules.Covets) * (camp.Target == cOwner && camp.TargetUntil > m_hours ? m_rules.Allies.Strikes : 1.) * (Borders(aSide, goal) ? 1. : kAcross) * (goal >= BattleRoad::kFarms && goal < BattleRoad::kTowns ? kFarmDraws : 1.); // cities stay what they are after
            aims.push_back(aim);
            break;
        }
    }
    if (aims.empty())
        return false;
    std::vector<std::pair<size_t, double>> weights;
    for (size_t i = 0; i < aims.size(); ++i)
        weights.emplace_back(i, cPlans ? std::pow(aims[i].Weight, 4.) : aims[i].Weight);
    const Aim& aim = aims[Pick(weights)];
    const uint8_t cOwner = *HolderOf(aim.Goal);
    // A leader who plans has them meet first, at his place that is nearest to it: the others walk there, the commanders agree
    // who goes in where, and then they all march together (29/12 22:47)
    if (cPlans && m_rules.Councils)
    {
        Operation operation{aim.Goal, BattleRoad::kPlaces};
        for (const auto& [who, from] : aim.From)
        {
            if (who != aSide)
                operation.Partners.emplace_back(who, from);
            else if (operation.Stage == BattleRoad::kPlaces)
                operation.Stage = from;
            else
            {
                const uint32_t cSoldiers = Count(WhoCanGo(aSide, from));
                Army* pArmy = cSoldiers >= kFewest ? Send(aSide, Purpose::kHelp, from, operation.Stage, cSoldiers, false) : nullptr;
                if (!pArmy)
                    continue;
                Spend(aSide, cSoldiers, from);
                m_setOffs.push_back({from, operation.Stage, aSide, pArmy->Id, cSoldiers});
                operation.Comes.push_back(pArmy->Id);
            }
        }
        // And whoever stands around further back with nothing to do comes too, from the nearest places
        std::vector<std::pair<double, size_t>> behind;
        for (const size_t cFrom : ready)
        {
            const bool cIsIn = std::any_of(aim.From.begin(), aim.From.end(), [&](const auto& acOne) { return acOne.first == aSide && acOne.second == cFrom; });
            if (const double cSeconds = cTime(cFrom, operation.Stage); !cIsIn && operation.Stage != BattleRoad::kPlaces && cSeconds <= kComesFrom)
                behind.emplace_back(cSeconds, cFrom);
        }
        std::sort(behind.begin(), behind.end());
        for (size_t i = 0; i < behind.size() && i < kComeToo; ++i)
        {
            const size_t cFrom = behind[i].second;
            const uint32_t cSoldiers = Count(WhoCanGo(aSide, cFrom));
            Army* pArmy = cSoldiers >= kFewest ? Send(aSide, Purpose::kHelp, cFrom, operation.Stage, cSoldiers, false) : nullptr;
            if (!pArmy)
                continue;
            Spend(aSide, cSoldiers, cFrom);
            m_setOffs.push_back({cFrom, operation.Stage, aSide, pArmy->Id, cSoldiers});
            operation.Comes.push_back(pArmy->Id);
        }
        if (operation.Stage != BattleRoad::kPlaces)
        {
            m_news.push_back(std::string("the leader of ") + BattleSide::All()[aSide].cpName + " wants " + NameOf(aim.Goal) + ": his commanders meet at " + NameOf(operation.Stage) + " first" +
                             (operation.Comes.empty() ? "" : ", men from " + std::to_string(operation.Comes.size()) + " more of his places are on their way there"));
            m_operations[aSide] = std::move(operation);
            camp.Idle = 0.;
            if (camp.Target == cOwner)
                camp.Target.reset();
            return true;
        }
    }
    double last = 0.;
    for (const auto& [_, from] : aim.From)
        last = std::max(last, cTime(from, aim.Goal));
    bool isOff = false;
    for (const auto& [who, from] : aim.From)
    {
        const uint32_t cSoldiers = Count(WhoCanGo(who, from));
        Army* pArmy = Send(who, Purpose::kAttack, from, aim.Goal, cSoldiers, TownAt(aim.Goal) && who == FirstOwnerOf(aim.Goal), 0., last - cTime(from, aim.Goal));
        if (!pArmy)
            continue;
        pArmy->For = aSide; // whoever began has the city
        Spend(who, cSoldiers, from);
        m_setOffs.push_back({from, aim.Goal, who, pArmy->Id, cSoldiers});
        isOff = true;
    }
    camp.Idle = 0.;
    if (camp.Target == cOwner)
        camp.Target.reset();
    return isOff;
}

void War::Convene(uint8_t aSide, const Operation& acOperation) noexcept
{
    const size_t cGoal = acOperation.Goal, cStage = acOperation.Stage;
    const uint32_t cMen = Count(WhoCanGo(aSide, cStage));
    const uint32_t cCommanders = std::max<uint32_t>(1, (cMen + BattleSide::kPlatoon - 1) / BattleSide::kPlatoon);
    const auto cKnown = m_camps[aSide].Known.find(cGoal);
    const double cThere = cKnown != m_camps[aSide].Known.end() ? cKnown->second.Men : static_cast<double>(DefendersAt(cGoal));
    const double cChance = Believes(aSide, cGoal, static_cast<double>(cMen));
    const uint32_t cFlags = CountFlags(cGoal);
    Briefing council{aSide, cStage, cGoal, {}};
    council.Lines.push_back("We march on " + std::string(NameOf(cGoal)) + " with " + std::to_string(cMen) + " men. The scouts count about " + std::to_string(std::lround(cThere)) + " who hold it.");
    static const char* const kCompanies[] = {"First", "Second", "Third", "Fourth"};
    for (uint32_t i = 0; i < std::min<uint32_t>(cCommanders, 4); ++i)
    {
        // The way their commanders pick their points once they're there: one after the other, the last one is kept for the end
        const std::string cPoint = cFlags > 1 ? std::string("point ") + static_cast<char>('A' + i % (cFlags - 1)) : i == 0 ? std::string("the gate") : std::string("the walls beside it");
        council.Lines.push_back(std::string(kCompanies[i]) + " company" + (i == 0 ? " goes straight in and takes " : i % 2 ? " goes round the left and takes " : " goes round the right and takes ") + cPoint + ".");
    }
    if (cCommanders > 1)
        council.Lines.push_back("Every third man goes on to the next point, so they can't stop us all at one.");
    council.Lines.push_back(cChance > 0.75   ? "We are far more than they are. Run them down before help comes."
                            : cChance > 0.55 ? "We are more than they are. Stay together, take one point after the other."
                                             : "It will be close. Shields in front, bows behind, and nobody goes alone.");
    if (!acOperation.Partners.empty())
        council.Lines.push_back(std::string("Our allies come from ") + NameOf(acOperation.Partners.front().second) + " at the same time.");
    council.Lines.push_back("We leave when the horn sounds. Make ready.");
    m_news.push_back(std::string("the commanders of ") + BattleSide::All()[aSide].cpName + " hold council at " + NameOf(cStage) + ": " + std::to_string(cMen) + " men march on " + NameOf(cGoal) + " in " + std::to_string(std::lround(kCouncil)) + " seconds");
    m_briefings.push_back(std::move(council));
}

void War::Gather(double aSeconds) noexcept
{
    const auto cTime = [&](size_t aFrom, size_t aTo) {
        const BattleRoad* pRoad = aFrom == aTo ? nullptr : BattleRoad::Of(aFrom, aTo);
        return pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 0.;
    };
    for (auto it = m_operations.begin(); it != m_operations.end();)
    {
        const uint8_t cSide = it->first;
        Operation& operation = it->second;
        operation.Since += aSeconds;
        const auto cOwner = HolderOf(operation.Goal);
        const char* cpWhy = HolderOf(operation.Stage) != cSide || IsBeaten(cSide)                                                                            ? "they have other worries"
                            : !cOwner || *cOwner == cSide || GetRelation(cSide, *cOwner) == Relation::kAlly || HasTruce(cSide, *cOwner) || !IsAttackable(operation.Goal) ? "there's nobody to fight there now"
                            : IsThreatened(operation.Stage)                                                                                                   ? "somebody comes for them first"
                            : m_played.count(cSide)                                                                                                           ? "a player leads them now"
                                                                                                                                                              : nullptr;
        if (cpWhy)
        {
            m_news.push_back(std::string("the commanders of ") + BattleSide::All()[cSide].cpName + " at " + NameOf(operation.Stage) + " call off the attack on " + NameOf(operation.Goal) + ", " + cpWhy);
            it = m_operations.erase(it);
            continue;
        }
        if (operation.Talks < 0.)
        {
            const bool cAreComing = std::any_of(operation.Comes.begin(), operation.Comes.end(), [&](uint32_t aId) {
                const Army* pArmy = Find(aId);
                return pArmy && pArmy->Is == State::kMarch;
            });
            // Those who hide from the day hold their council when it's dark, and march out of it
            if ((!cAreComing || operation.Since >= kGathers) && !(BattleSide::All()[cSide].IsNocturnal && IsDaylight()))
            {
                operation.Talks = kCouncil;
                Convene(cSide, operation);
            }
            ++it;
            continue;
        }
        if ((operation.Talks -= aSeconds) > 0.)
        {
            ++it;
            continue;
        }
        const uint32_t cSoldiers = Count(WhoCanGo(cSide, operation.Stage));
        Army* pArmy = cSoldiers >= kFewest && RaidsOf(cSide) < m_rules.Posts.Raids ? Send(cSide, Purpose::kAttack, operation.Stage, operation.Goal, cSoldiers, TownAt(operation.Goal) && cSide == FirstOwnerOf(operation.Goal)) : nullptr;
        if (!pArmy)
            m_news.push_back(std::string("too few of ") + BattleSide::All()[cSide].cpName + " are left at " + NameOf(operation.Stage) + ", nobody marches on " + NameOf(operation.Goal));
        else
        {
            pArmy->For = cSide;
            Spend(cSide, cSoldiers, operation.Stage);
            m_setOffs.push_back({operation.Stage, operation.Goal, cSide, pArmy->Id, cSoldiers});
            const double cOurs = cTime(operation.Stage, operation.Goal);
            for (const auto& [who, from] : operation.Partners)
            {
                if (HolderOf(from) != who || GetRelation(who, cSide) != Relation::kAlly || GetRelation(who, *cOwner) != Relation::kEnemy || HasTruce(who, *cOwner))
                    continue;
                const uint32_t cTheirs = Count(WhoCanGo(who, from));
                Army* pHelp = cTheirs >= kFewest ? Send(who, Purpose::kAttack, from, operation.Goal, cTheirs, TownAt(operation.Goal) && who == FirstOwnerOf(operation.Goal), 0., std::max(0., cOurs - cTime(from, operation.Goal))) : nullptr;
                if (!pHelp)
                    continue;
                pHelp->For = cSide;
                Spend(who, cTheirs, from);
                m_setOffs.push_back({from, operation.Goal, who, pHelp->Id, cTheirs});
            }
        }
        it = m_operations.erase(it);
    }
}

std::optional<BattleGround::Point> War::MiddleOf(size_t aPlace) noexcept
{
    if (aPlace < BattleGround::All().size())
        return BattleGround::All()[aPlace].Middle;
    if (const BattleMuster* pPost = PostAt(aPlace))
        return pPost->Middle;
    return std::nullopt;
}

std::vector<War::Aimed> War::GetAims() const noexcept
{
    std::vector<Aimed> aims;
    for (const auto& [side, operation] : m_operations)
        aims.push_back({side, operation.Goal, operation.Stage, Count(WhoCanGo(side, operation.Stage)), operation.Talks < 0. ? -1. : operation.Talks});
    // And whoever stands ready at a place and only waits for the others to be as far
    for (const Army& army : m_armies)
    {
        if (army.Is == State::kMarch && army.Why == Purpose::kAttack && army.Waits > 0.)
            aims.push_back({army.Side, army.To, army.From, army.Walk.GetAlive(), army.Waits});
    }
    return aims;
}

std::vector<std::pair<uint8_t, size_t>> War::PartnersFor(uint8_t aSide, uint8_t aAgainst, size_t aGoal) const noexcept
{
    std::vector<std::pair<uint8_t, size_t>> partners;
    for (uint8_t other = 0; other < m_camps.size() && TownAt(aGoal); ++other)
    {
        if (other == aSide || other == aAgainst || !m_camps[other].IsAwake || BattleSide::All()[other].IsPeaceful || GetRelation(other, aSide) != Relation::kAlly || GetRelation(other, aAgainst) != Relation::kEnemy || HasTruce(other, aAgainst) ||
            RaidsOf(other) >= m_rules.Posts.Raids)
            continue;
        std::optional<std::pair<double, size_t>> best;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            const BattleRoad* pRoad = HolderOf(i) == other && i != aGoal && WhoCanGo(other, i) >= m_rules.Posts.Enough && !IsThreatened(i) && !IsHeld(i) ? BattleRoad::Of(i, aGoal) : nullptr;
            const double cSeconds = pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
            if (cSeconds <= m_rules.Posts.PartnerWay && (!best || cSeconds < best->first))
                best = {cSeconds, i};
        }
        if (best)
            partners.emplace_back(other, best->second);
    }
    return partners;
}

// ---- Money -----------------------------------------------------------------------------------------------------------------

size_t War::SeatOf(uint8_t aSide) const noexcept
{
    const auto& grounds = BattleGround::All();
    size_t seat = BattleRoad::kPlaces;
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        if (m_cities[i].Owner != aSide)
            continue;
        if (grounds[i].Side == aSide)
            return i;
        if (seat >= m_cities.size() || m_treasury.At(i).People > m_treasury.At(seat).People)
            seat = i;
    }
    if (seat < m_cities.size())
        return seat;
    if (m_camps[aSide].IsStanding)
        return BattleSide::All()[aSide].Camp;
    for (const size_t cPlace : Towns())
    {
        if (TownAt(cPlace)->Owner == aSide && (seat >= BattleRoad::kPlaces || PeopleOf(cPlace) > PeopleOf(seat)))
            seat = cPlace;
    }
    return seat;
}

double War::TaxesOf(uint8_t aSide) const noexcept
{
    double taxes = 0.;
    for (const size_t cPlace : Towns())
        taxes += TownAt(cPlace)->Owner == aSide ? TaxOf(cPlace) : 0.;
    return taxes;
}

double War::BetterOf(uint8_t aSide) const noexcept
{
    return GearOf(aSide) ? 1. : m_camps[aSide].Better;
}

void War::Supply(uint8_t aSide, double aHours) noexcept
{
    Camp& camp = m_camps[aSide];
    const double cHours = aHours * m_rules.Trains * camp.Speed, cAll = TaxesOf(aSide), cReady = camp.IsAwake ? MusterOf(aSide) * (camp.WaitsSince ? m_rules.Rulers.More : 1.) : BattleSide::All()[aSide].Ready;
    const size_t cSeat = SeatOf(aSide);
    double here = 0.;
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        if (m_cities[i].Owner != aSide || IsStormed(i)) // nobody works while they fight in the streets
            continue;
        const double cComes = TaxOf(i) + m_captives.EarnAt(i);
        if (i == cSeat || !m_rules.HasWagons || !BattleRoad::Of(i, cSeat))
            here += cComes;
        else
            m_treasury.At(i).Gold += cComes * cHours;
    }
    // What a village has is no wagon's load, somebody brings it along
    for (size_t place = m_cities.size(); place < BattleRoad::kPlaces; ++place)
        here += TownAt(place) && TownAt(place)->Owner == aSide && !IsStormed(place) ? TaxOf(place) : 0.;
    here += cSeat >= m_cities.size() && cSeat < BattleRoad::kPlaces ? m_captives.EarnAt(cSeat) : 0.;
    m_treasury.Earn(aSide, cHours, here, cAll, HomeGold(aSide), !camp.IsAwake);
    // First half an army, then the smiths
    if (camp.IsAwake && (m_rules.Posts.IsOn || ReadyOf(aSide) * 2. > cReady))
        m_treasury.Save(aSide, cHours);
    if (!m_rules.Posts.IsOn && camp.Fighters < cReady)
        camp.Fighters += m_treasury.Train(aSide, cHours, cReady - camp.Fighters);
}

void War::SendWagons() noexcept
{
    if (!m_rules.HasWagons || m_clock < kMorning || m_clock >= kEvening || m_hours - m_wagonsAt < kEvening - kMorning)
        return;
    m_wagonsAt = m_hours;
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        Treasury::Till& till = m_treasury.At(i);
        const size_t cSeat = SeatOf(m_cities[i].Owner);
        if (till.Gold < kWorthIt || i == cSeat || m_cities[i].Fight || CountAttackers(i))
            continue;
        m_loads.push_back({i, cSeat, m_cities[i].Owner, std::floor(till.Gold)});
        till.Gold -= std::floor(till.Gold);
    }
}

// ---- Captives --------------------------------------------------------------------------------------------------------------

double War::HoursTo(size_t aFrom, size_t aTo) const noexcept
{
    const BattleRoad* pRoad = BattleRoad::Of(aFrom, aTo);
    if (!pRoad)
        pRoad = BattleRoad::Of(aTo, aFrom);
    return pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) * m_timeScale / 3600. : 0.;
}

size_t War::LockUp(Captives::Captive aWho, size_t aFrom, bool aIsRuler) noexcept
{
    std::vector<std::pair<double, size_t>> places;
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        if (m_cities[i].Owner == aWho.Holder && !m_cities[i].Fight)
            places.emplace_back(i == aFrom ? 0. : HoursTo(aFrom, i) + 0.01, i);
    }
    if (m_camps[aWho.Holder].IsStanding && places.empty())
        places.emplace_back(0., BattleSide::All()[aWho.Holder].Camp);
    std::sort(places.begin(), places.end());
    for (const auto& [_, place] : places)
    {
        aWho.City = place;
        if (m_captives.Take(aWho, aIsRuler))
            return place;
    }
    return BattleRoad::kPlaces;
}

size_t War::LeadAway(size_t aFrom, size_t aTo, double aSince) noexcept
{
    if (aFrom >= m_cities.size() || aTo >= BattleRoad::kPlaces || !BattleRoad::Of(aFrom, aTo))
        return 0;
    const uint8_t cSide = m_cities[aFrom].Owner;
    Column column{aFrom, aTo, cSide, {}};
    std::vector<std::string> keys;
    for (const Captives::Captive& captive : m_captives.All())
    {
        // Whoever has a name and a home nearby stays where they work
        if (captive.City == aFrom && captive.Holder == cSide && captive.How == Captives::State::kHeld && captive.Is >= Captives::Kind::kSoldier && captive.Since >= aSince)
            keys.push_back(captive.Key);
    }
    for (const std::string& key : keys)
    {
        if (column.Keys.size() < m_rules.Prison.Together && m_captives.Lead(key, aTo))
            column.Keys.push_back(key);
    }
    const size_t cCount = column.Keys.size();
    if (cCount)
    {
        m_news.push_back(std::to_string(cCount) + " captives of " + BattleSide::All()[cSide].cpName + " are led from " + NameOf(aFrom) + " to " + NameOf(aTo));
        m_columns.push_back(std::move(column));
    }
    return cCount;
}

size_t War::HomeOf(uint8_t aSide) noexcept
{
    std::vector<size_t> homes;
    for (size_t city = 0; city < m_cities.size(); ++city)
    {
        if (BattleGround::All()[city].Side == aSide)
            homes.push_back(city);
    }
    return homes.empty() ? static_cast<size_t>(BattleRoad::kPlaces) : homes[m_random() % homes.size()]; // or from outside of Skyrim
}

void War::GiveUp(size_t aPlace, uint8_t aWinner, uint8_t aSide, uint32_t aSoldiers) noexcept
{
    if (!m_rules.Prison.IsOn || aWinner == aSide)
        return;
    // Of the last quarter every third
    uint32_t count = 0, kept = 0;
    for (uint32_t i = 0; i < aSoldiers / 4; ++i)
        count += m_random() % 3 == 0;
    for (uint32_t i = 0; i < std::min(count, m_rules.Prison.InBattle); ++i)
    {
        Captives::Captive soldier;
        soldier.Key = m_captives.NewKey();
        soldier.Is = m_random() % 10 == 0 ? Captives::Kind::kElite : Captives::Kind::kSoldier;
        soldier.Side = aSide;
        soldier.Holder = aWinner;
        soldier.Home = HomeOf(aSide);
        kept += LockUp(std::move(soldier), aPlace) < BattleRoad::kPlaces;
    }
    if (kept)
        m_news.push_back(std::to_string(kept) + " " + MenOf(aSide) + " gave up at " + NameOf(aPlace) + " and are captives of " + BattleSide::All()[aWinner].cpName);
}

void War::SendBand(uint8_t aSide) noexcept
{
    std::vector<std::pair<size_t, double>> goals;
    for (const auto& [city, people] : m_outside)
    {
        if (city >= m_cities.size() || people.empty() || m_cities[city].Owner == aSide || GetRelation(aSide, m_cities[city].Owner) != Relation::kEnemy || HasTruce(aSide, m_cities[city].Owner))
            continue;
        const size_t cSeat = SeatOf(aSide);
        goals.emplace_back(city, 1. / (1. + (cSeat < BattleRoad::kPlaces ? HoursTo(cSeat, city) : 10.)));
    }
    if (goals.empty())
        return;
    const size_t cCity = Pick(goals);
    std::vector<Captives::Captive> people = m_outside[cCity];
    std::shuffle(people.begin(), people.end(), m_random);
    const size_t cMost = 1 + m_random() % 2;
    size_t count = 0;
    for (Captives::Captive& person : people)
    {
        person.Side = m_cities[cCity].Owner;
        person.Holder = aSide;
        person.Home = cCity;
        const std::string cKey = person.Key;
        if (const size_t cWhere = count < cMost ? LockUp(std::move(person), cCity) : static_cast<size_t>(BattleRoad::kPlaces); cWhere < BattleRoad::kPlaces)
        {
            ++count;
            m_news.push_back(cKey + " from " + NameOf(cCity) + " was taken away by " + BattleSide::All()[aSide].cpName + ", to " + NameOf(cWhere));
        }
    }
}

void War::KeepCaptives(double aHours) noexcept
{
    if (!m_rules.Prison.IsOn)
        return;
    std::vector<double> guards;
    for (const City& city : m_cities)
        guards.push_back(city.Guards);
    m_captives.Pass(aHours, m_clock, guards, m_random);
    for (Captives::Release& release : m_captives.TakeReleased())
    {
        // A soldier fights again, with whoever is left of their side
        if (release.Who.Is >= Captives::Kind::kSoldier && release.Why != Captives::Reason::kDied && !IsBeaten(release.Who.Side))
            GoHome(release.Who.Side, 1.);
        m_released.push_back(std::move(release));
    }
    std::vector<std::string> friends;
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.How != Captives::State::kWalks && (captive.Side == captive.Holder || GetRelation(captive.Side, captive.Holder) == Relation::kAlly))
            friends.push_back(captive.Key);
    }
    for (const std::string& key : friends)
        m_captives.Free(key, HoursTo(m_captives.Find(key)->City, m_captives.Find(key)->Home));
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (!(BattleSide::All()[side].Holds & (BattleSide::kPeople | BattleSide::kTrades)) || !m_camps[side].IsAwake || IsBeaten(side))
            continue;
        double& left = m_bandAt.try_emplace(side, std::uniform_real_distribution<double>(0., m_rules.Prison.Bands)(m_random)).first->second;
        // Some of them only come out at night
        if ((left -= aHours) > 0. || (BattleSide::All()[side].IsNocturnal && DarkFor(m_clock, false) <= 0.))
            continue;
        left = m_rules.Prison.Bands;
        SendBand(side);
    }
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        m_treasury.At(i).Away = m_captives.CountAway(i);
        // In the morning, when nobody is at the walls: to the city or the camp they come from themselves
        const size_t cSeat = SeatOf(m_cities[i].Owner);
        if (m_rules.Prison.AreLed && m_clock >= kMorning && m_clock < kEvening && cSeat != i && BattleGround::All()[i].Side != m_cities[i].Owner && !m_cities[i].Fight && !CountAttackers(i))
            LeadAway(i, cSeat, m_rules.Prison.LedAfter);
    }
}

void War::Plunder(size_t aPlace, uint8_t aFrom, uint8_t aTo, std::optional<uint8_t> aAlong) noexcept
{
    if (!m_treasury.IsOn())
        return;
    const bool cIsSeat = SeatOf(aFrom) == aPlace;
    double found = 0.;
    if (TownAt(aPlace))
        found = m_treasury.Loot(TillOf(aPlace), aFrom, aTo, cIsSeat);
    else if (cIsSeat)
    {
        found = m_treasury.Of(aFrom).Chest * m_rules.Money.SeatShare;
        m_treasury.Of(aFrom).Chest -= found;
        m_treasury.Of(aTo).Chest += found;
    }
    m_news.push_back(std::string(BattleSide::All()[aTo].cpName) + (BattleSide::All()[aTo].IsMany ? " find " : " finds ") + std::to_string(std::lround(found)) + " gold in " + NameOf(aPlace));
    if (!aAlong)
        return;
    const double cShare = std::min(found * m_rules.Allies.Share, m_treasury.Of(aTo).Chest);
    m_treasury.Of(aTo).Chest -= cShare;
    m_treasury.Of(*aAlong).Chest += cShare;
    m_news.push_back(std::to_string(std::lround(cShare)) + " of it " + "for " + BattleSide::All()[*aAlong].cpName);
}

March::Outcome War::Settle(uint32_t aAttackers, double aTheirs, uint32_t aDefenders, double aOurs) noexcept
{
    March::Outcome ends = March::Decide(static_cast<uint32_t>(std::lround(aAttackers * aTheirs)), static_cast<uint32_t>(std::lround(aDefenders * aOurs)), m_random(), m_rules.Walls);
    const auto cBack = [](uint32_t aLeft, double aStrength, uint32_t aOf) { return aLeft ? std::clamp(static_cast<uint32_t>(std::lround(aLeft / aStrength)), 1u, std::max(aOf, 1u)) : 0u; };
    ends.AttackersLeft = cBack(ends.AttackersLeft, aTheirs, aAttackers);
    ends.DefendersLeft = cBack(ends.DefendersLeft, aOurs, aDefenders);
    return ends;
}

March::Outcome War::Decide(size_t aCity, uint32_t aAttackers, uint32_t aDefenders) noexcept
{
    return Settle(aAttackers, StrengthOfAttackers(aCity), aDefenders, m_treasury.StrengthOf(m_cities[aCity].Owner) * DefendFactor(m_cities[aCity].Owner, MixAt(m_cities[aCity].Owner, aCity)));
}

double War::StrengthOfAttackers(size_t aPlace) const noexcept
{
    double men = 0., strength = 0.;
    for (const Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege)
            continue;
        const double cMen = army.Left.value_or(army.Walk.GetAlive());
        men += cMen;
        strength += cMen * m_rules.Money.Steps[m_treasury.IsOn() ? army.Gear : 0].Strength * AttackFactor(army.Side, army.Mix);
    }
    return men > 0. ? strength / men : 1.;
}

// ---- Who owns what ---------------------------------------------------------------------------------------------------------

bool War::IsTaken(size_t aCity) const noexcept
{
    const City* pTown = TownAt(aCity);
    return pTown && pTown->Owner != FirstOwnerOf(aCity);
}

void War::SetOwner(size_t aCity, uint8_t aSide) noexcept
{
    City& city = *TownAt(aCity);
    if (city.Owner == aSide)
        return;
    const uint8_t cBefore = city.Owner;
    const std::optional<uint8_t> cRuled = city.Ruler;
    city.Owner = aSide;
    city.Again = 0.;
    city.IsCalled = false;
    city.Guests.clear();
    city.Ruler.reset(); // the Jarl comes back when it's their own city again
    city.RulerIn = m_rules.RulerAfter;
    m_news.push_back(std::string(NameOf(aCity)) + " belongs to " + BattleSide::All()[aSide].cpName + " now, " + std::to_string(CountCities(aSide)) + " of " + std::to_string(m_cities.size()) + " cities" + (HasVillages() ? " and " + std::to_string(CountVillages(aSide)) + " of " + std::to_string(m_villages.size()) + " villages" : ""));
    for (size_t i = 0; i < m_posts.size(); ++i)
    {
        if (BattleMuster::All()[i].Hold == aCity)
            m_posts[i] = {};
    }
    Treasury::Till& till = m_treasury.At(TillOf(aCity));
    till.Gold = till.Since = 0.;
    m_captives.Fall(aCity, aSide, [&](uint8_t aWhose) { return aWhose == aSide || GetRelation(aWhose, aSide) == Relation::kAlly; }, [&](const Captives::Captive& acCaptive) { return HoursTo(aCity, acCaptive.Home); });
    // He is taken, or he gets away
    if (cRuled && !TakePrisoner(aCity, cBefore, *cRuled, aSide))
        m_exiles.push_back({cBefore, *cRuled, aCity});
    if (IsBeaten(cBefore))
    {
        m_treasury.Forget(cBefore);
        m_news.push_back(std::string(BattleSide::All()[cBefore].cpName) + " lost the last place, nobody trains there any more");
    }
}

size_t War::CountCities(uint8_t aSide) const noexcept
{
    return std::count_if(m_cities.begin(), m_cities.end(), [&](const City& acCity) { return acCity.Owner == aSide; });
}

size_t War::CountWon(uint8_t aSide) const noexcept
{
    const auto& grounds = BattleGround::All();
    const size_t cAtFirst = std::count_if(grounds.begin(), grounds.end(), [&](const BattleGround& acGround) { return acGround.Side == aSide; }), cNow = CountCities(aSide);
    return cNow > cAtFirst ? cNow - cAtFirst : 0;
}

uint32_t War::MusterOf(uint8_t aSide) const noexcept
{
    if (m_rules.Posts.IsOn) // and at one place
    {
        const int64_t cMost = CountCities(aSide) ? std::max(m_rules.Posts.Most, kFewest) : std::max(m_rules.Posts.TinyMuster, kFewest);
        return static_cast<uint32_t>(std::clamp<int64_t>(int64_t{m_rules.Posts.Enough} + m_camps[aSide].Extra, kFewest, cMost));
    }
    return static_cast<uint32_t>(std::max<int64_t>(kFewest, int64_t{m_rules.Muster} + int64_t{m_rules.PerCity} * static_cast<int64_t>(CountWon(aSide)) + m_camps[aSide].Extra));
}

double War::HomeGold(uint8_t aSide) const noexcept
{
    if (!m_rules.Posts.IsOn)
        return m_rules.Money.Least;
    double makes = 0.;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        makes += HolderOf(i) == aSide ? PerMinute(i) : 0.;
    return CountCities(aSide) || makes <= 0. ? 0. : m_rules.Posts.TinyGold / 24.;
}

double War::RateOf(uint8_t aSide) const noexcept
{
    if (m_rules.Posts.IsOn)
    {
        double all = 0.;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
            all += HolderOf(i) == aSide ? PerMinute(i) : 0.;
        return all * 60. / std::max(m_timeScale, 0.01);
    }
    if (m_treasury.IsOn())
        return m_rules.Trains * m_camps[aSide].Speed * m_treasury.RateOf(aSide, TaxesOf(aSide));
    return m_rules.Trains * m_camps[aSide].Speed * (1. + m_rules.Faster * static_cast<double>(CountWon(aSide)));
}

uint32_t War::GuardsOf(size_t aCity) const noexcept
{
    const City& city = *TownAt(aCity);
    const double cReady = city.Warned < 0. ? 0. : std::min(1., city.Warned / std::max(m_rules.ReadyAfter, 1.));
    const double cFighters = std::floor(ReadyAt(aCity));
    const auto cFound = std::count_if(city.People.begin(), city.People.end(), [](const auto& acEntry) { return acEntry.second.Role == "recruit" && !IsVolunteer(acEntry.first, acEntry.second); });
    return Count(std::floor(city.Guards) + std::floor(city.Again) + cFighters + std::min(m_rules.Warned, MostGuards(aCity)) * cReady + static_cast<double>(cFound));
}

// Whoever passes by has no body the world knows, they're one more soldier
bool War::IsVolunteer(const std::string& acKey, const Fighter& acFighter) noexcept
{
    return (acFighter.Role == "fight" || acFighter.Role == "recruit") && !acKey.starts_with("temp");
}

uint32_t War::VolunteersOf(size_t aCity) const noexcept
{
    const auto& people = TownAt(aCity)->People;
    return static_cast<uint32_t>(std::count_if(people.begin(), people.end(), [](const auto& acEntry) { return IsVolunteer(acEntry.first, acEntry.second); }));
}

bool War::OnGuardDead(size_t aCity) noexcept
{
    City& city = *TownAt(aCity);
    if (city.Again >= 1.)
    {
        city.Again -= 1.;
        return false;
    }
    city.Guards = std::max(0., city.Guards - 1.);
    if (city.Guards >= 1. || !IsTaken(aCity))
        return false;
    // Their fighters who were in there went down with them
    Spend(city.Owner, ReadyAt(aCity), aCity);
    SetOwner(aCity, FirstOwnerOf(aCity));
    city.Guards = MostGuards(aCity) / 2.;
    return true;
}

uint32_t War::GuestsOf(size_t aCity) const noexcept
{
    uint32_t count = 0;
    for (const Guest& guest : TownAt(aCity)->Guests)
        count += guest.Count;
    return count;
}

void War::ChooseRuler(size_t aCity) noexcept
{
    City& city = m_cities[aCity];
    const uint8_t cSide = city.Owner;
    const uint8_t cRulers = BattleSide::All()[cSide].Rulers;
    // Whoever leads while somebody is held comes first
    for (const Arrest& arrest : m_arrests)
    {
        const bool cIsBusy = std::any_of(m_cities.begin(), m_cities.end(), [&](const City& acCity) { return acCity.Owner == cSide && acCity.Ruler == arrest.Heir; });
        if (!city.Ruler && arrest.Side == cSide && arrest.Heir != arrest.Number && !cIsBusy)
            city.Ruler = arrest.Heir;
    }
    if (city.Ruler)
        std::erase_if(m_exiles, [&](const Exile& acExile) { return acExile.Side == cSide && acExile.Number == *city.Ruler; });
    // Whoever had it before comes back
    const auto it = std::find_if(m_exiles.begin(), m_exiles.end(), [&](const Exile& acExile) { return acExile.Side == cSide && acExile.City == aCity; });
    if (!city.Ruler && it != m_exiles.end())
    {
        city.Ruler = it->Number;
        m_exiles.erase(it);
    }
    for (uint8_t number = 0; !city.Ruler && number < cRulers; ++number)
    {
        const bool cIsBusy = std::any_of(m_cities.begin(), m_cities.end(), [&](const City& acCity) { return acCity.Owner == cSide && acCity.Ruler == number; }) || std::any_of(m_exiles.begin(), m_exiles.end(), [&](const Exile& acExile) { return acExile.Side == cSide && acExile.Number == number; }) || std::any_of(m_arrests.begin(), m_arrests.end(), [&](const Arrest& acArrest) { return acArrest.Side == cSide && acArrest.Number == number; });
        if (!cIsBusy)
            city.Ruler = number;
    }
    const auto cAny = std::find_if(m_exiles.begin(), m_exiles.end(), [&](const Exile& acExile) { return acExile.Side == cSide; });
    if (!city.Ruler && cAny != m_exiles.end())
    {
        city.Ruler = cAny->Number;
        m_exiles.erase(cAny);
    }
    if (!city.Ruler) // nobody of them is free, or their own leader sees to it
    {
        city.RulerIn = m_rules.RulerAfter;
        return;
    }
    m_news.push_back(std::string(NameOf(aCity)) + " has a new ruler of " + BattleSide::All()[cSide].cpName + ", number " + std::to_string(*city.Ruler));
}

void War::OnRulerDead(size_t aCity) noexcept
{
    m_cities[aCity].Ruler.reset();
    m_cities[aCity].RulerIn = m_rules.RulerAfter;
}

// ---- Rulers who are held, and what else costs or brings a side -------------------------------------------------------------

bool War::TakePrisoner(size_t aCity, uint8_t aSide, uint8_t aNumber, uint8_t aWinner) noexcept
{
    if (!m_rules.Prison.IsOn || !m_rules.RulerKey || std::uniform_real_distribution<double>(0., 1.)(m_random) >= m_rules.ArrestsRulers)
        return false;
    Captives::Captive ruler;
    ruler.Key = m_rules.RulerKey(aSide, aNumber);
    if (ruler.Key.empty())
        return false;
    ruler.Is = Captives::Kind::kPerson;
    ruler.Side = aSide;
    ruler.Holder = aWinner;
    ruler.Home = aCity;
    const std::string cKey = ruler.Key;
    const size_t cWhere = LockUp(std::move(ruler), aCity, true);
    if (cWhere >= BattleRoad::kPlaces)
        return false;
    // Somebody who neither rules, nor is in exile, nor is held
    Arrest arrest{aSide, aNumber, aNumber, aCity, cKey, m_hours + m_rules.TriesEvery};
    const uint8_t cRulers = BattleSide::All()[aSide].Rulers;
    for (uint8_t number = 0; number < cRulers; ++number)
    {
        if (number != aNumber && std::none_of(m_cities.begin(), m_cities.end(), [&](const City& acCity) { return acCity.Owner == aSide && acCity.Ruler == number; }) &&
            std::none_of(m_arrests.begin(), m_arrests.end(), [&](const Arrest& acArrest) { return acArrest.Side == aSide && (acArrest.Number == number || acArrest.Heir == number); }) &&
            std::none_of(m_exiles.begin(), m_exiles.end(), [&](const Exile& acExile) { return acExile.Side == aSide && acExile.Number == number; }))
        {
            arrest.Heir = number;
            break;
        }
    }
    // Who already leads for somebody else leads for this one too
    for (const Arrest& other : m_arrests)
    {
        if (other.Side == aSide && other.Heir != other.Number && other.Heir != aNumber)
            arrest.Heir = other.Heir;
    }
    for (Arrest& other : m_arrests)
    {
        if (other.Side == aSide && other.Heir == aNumber)
            other.Heir = arrest.Heir == aNumber ? other.Number : arrest.Heir;
    }
    m_arrests.push_back(std::move(arrest));
    m_news.push_back("the ruler of " + std::string(NameOf(aCity)) + " is a prisoner of " + BattleSide::All()[aWinner].cpName + " now, " + BattleSide::All()[aSide].cpName + " name a new leader");
    return true;
}

void War::OnArrestEnded(const std::string& acKey, bool aIsDead) noexcept
{
    const auto it = std::find_if(m_arrests.begin(), m_arrests.end(), [&](const Arrest& acArrest) { return acArrest.Key == acKey; });
    if (it == m_arrests.end())
        return;
    if (!aIsDead)
        m_exiles.push_back({it->Side, it->Number, it->City});
    m_news.push_back(std::string("the ruler who was taken at ") + NameOf(it->City) + (aIsDead ? " died as a prisoner" : " is free again"));
    m_arrests.erase(it);
}

// The new leader does what he can, with all he knows: an army when he thinks it can win, gold when that is taken, or a few men at night
void War::FreeRulers() noexcept
{
    std::vector<std::string> back;
    for (Arrest& arrest : m_arrests)
    {
        Captives::Captive* pCaptive = m_captives.Find(arrest.Key);
        if (!pCaptive || pCaptive->How == Captives::State::kWalks)
        {
            back.push_back(arrest.Key);
            continue;
        }
        const uint8_t cSide = arrest.Side, cHolder = pCaptive->Holder;
        const size_t cJail = pCaptive->City;
        if (m_hours < arrest.NextTry || IsBeaten(cSide) || cHolder == cSide)
            continue;
        arrest.NextTry = m_hours + m_rules.TriesEvery;
        const std::string cThem = BattleSide::All()[cSide].cpName;
        Camp& camp = m_camps[cSide];
        const bool cCanMarch = !BattleSide::All()[cSide].IsPeaceful && IsAttackable(cJail) && HolderOf(cJail) == cHolder && !HasTruce(cSide, cHolder);
        if (cCanMarch && Believes(cSide, cJail) >= Dares(cSide))
        {
            camp.IsAwake = true;
            camp.Goal = cJail;
            std::string friends;
            for (uint8_t other = 0; other < m_camps.size(); ++other)
            {
                if (other == cSide || other == cHolder || IsBeaten(other) || m_camps[other].Goal || !m_camps[other].IsAwake || BattleSide::All()[other].IsPeaceful || GetRelation(cSide, other) != Relation::kAlly || GetRelation(other, cHolder) != Relation::kEnemy || HasTruce(other, cHolder))
                    continue;
                m_camps[other].Goal = cJail;
                friends += std::string(friends.empty() ? ", and ask " : " and ") + BattleSide::All()[other].cpName;
            }
            m_news.push_back(cThem + " want their ruler back, they get ready to march on " + NameOf(cJail) + friends);
            continue;
        }
        double& chest = m_treasury.Of(cSide).Chest;
        const bool cTakesGold = (BattleSide::All()[cHolder].Holds & BattleSide::kBuys) || GetRelation(cSide, cHolder) != Relation::kEnemy || m_treasury.Of(cHolder).Chest < m_rules.Ransom / 3.;
        if (m_treasury.IsOn() && cTakesGold && chest >= m_rules.Ransom && m_captives.Free(arrest.Key, HoursTo(cJail, arrest.City)))
        {
            chest -= m_rules.Ransom;
            m_treasury.Of(cHolder).Chest += m_rules.Ransom;
            m_news.push_back(cThem + " bought their ruler free from " + BattleSide::All()[cHolder].cpName);
            back.push_back(arrest.Key);
            continue;
        }
        if (std::uniform_real_distribution<double>(0., 1.)(m_random) < m_rules.BreakOut && m_captives.Free(arrest.Key, HoursTo(cJail, arrest.City)))
        {
            m_news.push_back("men of " + cThem + " broke their ruler out at " + NameOf(cJail) + " at night");
            back.push_back(arrest.Key);
        }
        else
        {
            camp.Fighters = std::max(0., camp.Fighters - 5.);
            m_news.push_back("men of " + cThem + " tried to break their ruler out at " + NameOf(cJail) + ", they did not come back");
        }
    }
    for (const std::string& key : back)
        OnArrestEnded(key, false);
}

void War::AddStanding(uint8_t aSide, const std::string& acPlayer, int aBy) noexcept
{
    if (aSide >= m_camps.size() || acPlayer.empty() || acPlayer.find_first_of("\r\n\t") != std::string::npos || (m_standings.size() >= kMostStandings && !m_standings.count({aSide, acPlayer})))
        return;
    int8_t& value = m_standings[{aSide, acPlayer}];
    value = static_cast<int8_t>(std::clamp(int{value} + aBy, -100, 100));
}

std::optional<double> War::OnMurder(size_t aCity, const std::string& acPlayer) noexcept
{
    if (aCity >= m_cities.size() || acPlayer.empty() || m_cities[aCity].Fight)
        return std::nullopt;
    const uint8_t cSide = m_cities[aCity].Owner;
    double& chest = m_treasury.Of(cSide).Chest;
    const double cLost = m_treasury.IsOn() ? std::clamp(chest, 0., m_rules.MurderCosts) : 0.;
    chest -= cLost;
    AddStanding(cSide, acPlayer, -25);
    for (uint8_t other = 0; other < m_camps.size(); ++other)
    {
        if (other != cSide && GetRelation(cSide, other) == Relation::kAlly)
            AddStanding(other, acPlayer, -10);
    }
    m_news.push_back(acPlayer + " murdered somebody of " + NameOf(aCity) + ", " + BattleSide::All()[cSide].cpName + " will not forget it");
    return cLost;
}

// A flag that went all the way up pays, and whoever helped a friend there gets twice as much
void War::PayFlags(size_t aPlace, const std::vector<Flagpole>& acBefore, const std::vector<Flagpole>& acNow) noexcept
{
    if (!m_treasury.IsOn() || acBefore.size() != acNow.size())
        return;
    for (size_t i = 0; i < acNow.size(); ++i)
    {
        const uint8_t cSide = acNow[i].Side;
        if (cSide == acBefore[i].Side || cSide >= m_camps.size())
            continue;
        m_treasury.Of(cSide).Chest += m_rules.FlagGold;
        std::set<uint8_t> helpers;
        for (const Army& army : m_armies)
        {
            if (army.To == aPlace && army.Is == State::kSiege && army.For == cSide && army.Side != cSide)
                helpers.insert(army.Side);
        }
        for (const uint8_t helper : helpers)
            m_treasury.Of(helper).Chest += 2. * m_rules.FlagGold;
    }
}

// ---- Who is whose enemy ----------------------------------------------------------------------------------------------------

War::Bond& War::BondOf(uint8_t aOne, uint8_t aOther) noexcept
{
    return m_bonds[std::minmax(aOne, aOther)];
}

War::Relation War::GetRelation(uint8_t aOne, uint8_t aOther) const noexcept
{
    return aOne == aOther ? Relation::kAlly : m_bonds.at(std::minmax(aOne, aOther)).Is;
}

double War::GetFeelings(uint8_t aOne, uint8_t aOther) const noexcept
{
    return aOne == aOther ? 100. : m_bonds.at(std::minmax(aOne, aOther)).Feelings;
}

void War::Move(uint8_t aOne, uint8_t aOther, double aBy, bool aIsAgreed) noexcept
{
    const auto& sides = BattleSide::All();
    if (aOne == aOther || aOne >= sides.size() || aOther >= sides.size())
        return;
    Bond& bond = BondOf(aOne, aOther);
    bond.Feelings = std::clamp(bond.Feelings + aBy, -100., 100.);
    const double cIs = bond.Feelings;
    Relation relation = cIs <= kEnemies ? Relation::kEnemy : cIs >= kAllies ? Relation::kAlly : Relation::kNeutral;
    if ((bond.Is == Relation::kEnemy && cIs < kEnemies + kKeeps) || (bond.Is == Relation::kAlly && cIs > kAllies - kKeeps))
        relation = bond.Is;
    if (relation == Relation::kAlly && bond.Is != Relation::kAlly && !aIsAgreed && (sides[aOne].Decides || sides[aOther].Decides))
    {
        // They'd like to, but it's his word that makes them friends
        relation = bond.Is;
        Visit(sides[aOne].Decides ? aOther : aOne, sides[aOne].Decides ? aOne : aOther);
    }
    if (std::exchange(bond.Is, relation) == relation)
        return;
    bond.Since = m_hours;
    m_news.push_back(CalledOf(aOne).Name + " and " + CalledOf(aOther).Name + (relation == Relation::kEnemy ? " are enemies now" : relation == Relation::kAlly ? " are allies now" : " keep out of each other's way now"));
    if (relation != Relation::kEnemy)
    {
        if (aIsAgreed)
            CallBack(aOne, aOther);
        return;
    }
    // Nobody stays in the city of an enemy
    for (const size_t cPlace : Towns())
    {
        if (const uint8_t cOwner = TownAt(cPlace)->Owner; cOwner == aOne || cOwner == aOther)
            SendGuestsHome(cPlace, cOwner == aOne ? aOther : aOne);
    }
}

void War::BringCloser(uint8_t aOne, uint8_t aOther, double aBy) noexcept
{
    if (!m_rules.Allies.IsOn || aOne == aOther)
        return;
    Bond& bond = BondOf(aOne, aOther);
    if (m_hours - bond.CloserAt >= m_rules.Allies.Week)
    {
        bond.CloserAt = m_hours;
        bond.Closer = 0;
    }
    if (bond.Closer < 2)
        ChangeFeelings(aOne, aOther, bond.Closer++ ? aBy / 2. : aBy);
}

std::optional<uint8_t> War::CommonEnemy(uint8_t aOne, uint8_t aOther) const noexcept
{
    for (uint8_t third = 0; third < m_camps.size(); ++third)
    {
        if (third != aOne && third != aOther && !IsBeaten(third) && GetRelation(aOne, third) == Relation::kEnemy && GetRelation(aOther, third) == Relation::kEnemy)
            return third;
    }
    return std::nullopt;
}

std::optional<double> War::WayTo(uint8_t aSide, size_t aPlace) const noexcept
{
    double nearest = 0.;
    for (const auto& [from, weight] : HomesOf(aSide, aPlace))
        nearest = std::max(nearest, weight);
    return nearest > 0. ? std::optional(1. / nearest / std::max(m_rules.Road.Pace, 1.)) : std::nullopt;
}

War::Called War::CalledOf(uint8_t aSide) const noexcept
{
    const auto it = m_names.find(aSide);
    const BattleSide& side = BattleSide::All()[aSide];
    return it != m_names.end() ? it->second : Called{side.cpName, side.cpMen};
}

void War::SetName(uint8_t aSide, const std::string& acName, const std::string& acPeople) noexcept
{
    if (aSide >= m_camps.size() || !BattleSide::All()[aSide].Decides)
        return;
    const auto cPlain = [](const std::string& acText, size_t aMost) {
        std::string text;
        for (const char c : acText)
        {
            if (static_cast<unsigned char>(c) >= 0x80)
                continue;
            const bool cIsLetter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '\'' || c == '-';
            if (cIsLetter || (!text.empty() && text.back() != ' '))
                text += cIsLetter ? c : ' ';
        }
        text.resize(std::min(text.size(), aMost));
        while (!text.empty() && text.back() == ' ')
            text.pop_back();
        return text;
    };
    Called called{cPlain(acName, kLongestName), cPlain(acPeople, kLongestPeople)};
    const Called cBefore = CalledOf(aSide);
    if (called.Name.empty())
        m_names.erase(aSide);
    else
    {
        if (called.People.empty())
            called.People = BattleSide::All()[aSide].cpMen;
        m_names[aSide] = std::move(called);
    }
    if (const Called cNow = CalledOf(aSide); !(cNow == cBefore))
        m_news.push_back(cBefore.Name + " is called " + cNow.Name + " now, and its people " + cNow.People);
}

void War::SetStanding(uint8_t aSide, const std::string& acPlayer, int8_t aValue) noexcept
{
    if (aSide >= m_camps.size() || !BattleSide::All()[aSide].Decides || acPlayer.empty() || acPlayer.find_first_of("\r\n\t") != std::string::npos || (m_standings.size() >= kMostStandings && !m_standings.count({aSide, acPlayer})))
        return;
    m_standings[{aSide, acPlayer}] = std::clamp<int8_t>(aValue, -100, 100);
}

void War::Visit(uint8_t aFrom, uint8_t aTo) noexcept
{
    const Relation cIs = GetRelation(aFrom, aTo);
    const auto cAsked = m_askedAt.find(std::minmax(aFrom, aTo));
    const bool cIsFond = cIs == Relation::kNeutral && GetFeelings(aFrom, aTo) >= kAllies;
    if (cIs == Relation::kAlly || (!m_camps[aFrom].IsAwake && !cIsFond) || IsBeaten(aFrom) || IsBeaten(aTo) || (cAsked != m_askedAt.end() && m_hours - cAsked->second < m_rules.Allies.Week) ||
        std::any_of(m_envoys.begin(), m_envoys.end(), [&](const auto& acOne) { return acOne.second.From == aFrom && acOne.second.To == aTo; }))
        return;
    double chance = m_rules.Allies.Listens;
    std::optional<uint8_t> against = CommonEnemy(aFrom, aTo);
    if (cIs == Relation::kEnemy)
    {
        // They have enough of it
        if (HasTruce(aFrom, aTo) || m_hours - GetSince(aFrom, aTo) < kTiredAfter)
            return;
        chance /= 2.;
        against.reset();
    }
    else if (cIsFond)
        chance = 1.;
    else if (GetFeelings(aFrom, aTo) < 0.)
        return;
    else if (!against)
    {
        // A strong friend against somebody he has no quarrel with, that's a lot to ask
        for (uint8_t third = 0; third < m_camps.size(); ++third)
        {
            if (third != aFrom && third != aTo && !IsBeaten(third) && GetRelation(aFrom, third) == Relation::kEnemy && GetRelation(aTo, third) == Relation::kNeutral && (!against || CountCities(third) > CountCities(*against)))
                against = third;
        }
        chance /= 4.;
    }
    if ((cIs == Relation::kNeutral && !against && !cIsFond) || std::uniform_real_distribution<double>(0., 1.)(m_random) >= chance)
        return;
    const uint32_t cNumber = m_envoys.empty() ? std::max(1u, static_cast<uint32_t>(m_hours * 100.)) : m_envoys.rbegin()->first + 1;
    m_envoys[cNumber] = {aFrom, aTo, cIs == Relation::kEnemy ? Relation::kNeutral : Relation::kAlly, against, m_hours + kEnvoyStays};
    m_askedAt[std::minmax(aFrom, aTo)] = m_hours;
    m_news.push_back("an envoy of " + CalledOf(aFrom).Name + " has come to " + CalledOf(aTo).Name + " and asks for " + (cIs == Relation::kEnemy ? std::string("peace") : against ? "a friend against " + CalledOf(*against).Name : std::string("a friend")) + ", number " + std::to_string(cNumber));
}

void War::AnswerEnvoy(uint32_t aNumber, bool aIsYes) noexcept
{
    const auto it = m_envoys.find(aNumber);
    if (it == m_envoys.end())
        return;
    const Envoy cEnvoy = it->second;
    m_envoys.erase(it);
    m_news.push_back(CalledOf(cEnvoy.To).Name + (aIsYes ? " says yes to " : " says no to ") + CalledOf(cEnvoy.From).Name);
    // It can have changed since they came
    const Relation cIs = GetRelation(cEnvoy.From, cEnvoy.To);
    if (!aIsYes)
        ChangeFeelings(cEnvoy.From, cEnvoy.To, kRefused);
    else if (cEnvoy.Wants == Relation::kAlly ? cIs == Relation::kNeutral : cIs == Relation::kEnemy)
        SetRelation(cEnvoy.From, cEnvoy.To, cEnvoy.Wants);
}

const War::Reply& War::Propose(uint32_t aNumber, uint8_t aSide, uint8_t aOther, Relation aWants) noexcept
{
    if (const auto it = m_replies.find(aNumber); it != m_replies.end())
        return it->second;
    while (m_replies.size() >= kMostReplies)
        m_replies.erase(m_replies.begin());
    Reply& reply = m_replies[aNumber];
    if (aSide >= m_camps.size() || aOther >= m_camps.size() || aSide == aOther)
    {
        reply.Why = "there is no such side";
        return reply;
    }
    const Relation cIs = GetRelation(aSide, aOther);
    const std::string cThem = CalledOf(aOther).Name;
    if (aWants == Relation::kEnemy)
    {
        reply = {true, "it is war"};
        SetRelation(aSide, aOther, Relation::kEnemy);
        Wake(aOther);
        return reply;
    }
    if (cIs == aWants || (aWants == Relation::kNeutral && cIs != Relation::kEnemy))
    {
        // He can also leave a friend
        reply = {true, cIs == aWants ? "it is like that already" : "they are no friends any more, and no enemies"};
        if (cIs != aWants)
            SetRelation(aSide, aOther, aWants);
        return reply;
    }
    if (IsBeaten(aOther))
    {
        reply.Why = "nobody is left who could answer for them";
        return reply;
    }
    if (cIs == Relation::kEnemy && aWants == Relation::kAlly)
    {
        reply.Why = "there is war between them, peace comes first";
        return reply;
    }
    const auto cAsked = m_askedAt.find(std::minmax(aSide, aOther));
    if (cAsked != m_askedAt.end() && m_hours - cAsked->second < kAsksAgain)
    {
        reply.Why = "they gave their answer not long ago";
        return reply;
    }
    m_askedAt[std::minmax(aSide, aOther)] = m_hours;
    const double cFeelings = GetFeelings(aSide, aOther);
    double chance = 0.;
    std::optional<uint8_t> friendOfTheirs;
    if (aWants == Relation::kNeutral)
        chance = 0.4 + (cFeelings + 100.) / 200. + (m_hours - GetSince(aSide, aOther) >= kTiredAfter ? 0.2 : 0.);
    else
    {
        for (uint8_t third = 0; third < m_camps.size(); ++third)
        {
            if (third != aSide && third != aOther && !IsBeaten(third) && GetRelation(aOther, third) == Relation::kAlly && GetRelation(aSide, third) == Relation::kEnemy)
                friendOfTheirs = third;
        }
        chance = 0.2 + cFeelings / 50. + (CommonEnemy(aSide, aOther) ? 0.4 : 0.) - (friendOfTheirs ? 0.5 : 0.);
    }
    reply.IsYes = std::uniform_real_distribution<double>(0., 1.)(m_random) < std::clamp(chance, 0., 0.95);
    reply.Why = reply.IsYes ? (aWants == Relation::kAlly ? "they stand together from now on" : "there is peace")
                            : aWants == Relation::kNeutral ? "they are not done with this war" : friendOfTheirs ? "they are friends of " + CalledOf(*friendOfTheirs).Name : cFeelings < 15. ? "they do not know them well enough" : "they want to wait";
    m_news.push_back(CalledOf(aSide).Name + " asked " + cThem + " for " + (aWants == Relation::kAlly ? "an alliance" : "peace") + (reply.IsYes ? ", they say yes" : ", they say no: " + reply.Why));
    if (reply.IsYes)
        SetRelation(aSide, aOther, aWants);
    return reply;
}

// Two who have no quarrel and an enemy in common talk about it
void War::SendEnvoys() noexcept
{
    const auto& sides = BattleSide::All();
    const auto cCanTalk = [&](uint8_t aSide) { return m_camps[aSide].IsAwake && !sides[aSide].IsPeaceful && !IsBeaten(aSide); };
    for (auto& [pair, bond] : m_bonds)
    {
        const auto [one, other] = pair;
        if (sides[one].Decides || sides[other].Decides)
        {
            if (sides[one].Decides != sides[other].Decides && cCanTalk(sides[one].Decides ? other : one))
                Visit(sides[one].Decides ? other : one, sides[one].Decides ? one : other);
            continue;
        }
        if (bond.Is != Relation::kNeutral || bond.Feelings < kEnemies / 2. || !cCanTalk(one) || !cCanTalk(other))
            continue;
        if (!CommonEnemy(one, other) || std::uniform_real_distribution<double>(0., 1.)(m_random) >= m_rules.Allies.Listens)
            continue;
        m_news.push_back(std::string("an envoy of ") + sides[one].cpName + " is with " + sides[other].cpName + ", they talk about their enemies");
        BringCloser(one, other, m_rules.Allies.Envoy);
    }
    // When only two friends are left in all of Skyrim it's over with that, one side can have all of it
    std::set<uint8_t> owners;
    for (const City& city : m_cities)
        owners.insert(city.Owner);
    if (owners.size() == 2 && GetRelation(*owners.begin(), *owners.rbegin()) == Relation::kAlly)
        SetRelation(*owners.begin(), *owners.rbegin(), Relation::kNeutral);
}

void War::Aim(uint8_t aSide, uint8_t aTarget) noexcept
{
    m_camps[aSide].Target = aTarget;
    m_camps[aSide].TargetUntil = m_hours + m_rules.Allies.StrikesFor;
    m_news.push_back(std::string("the next army of ") + BattleSide::All()[aSide].cpName + " rather goes for " + BattleSide::All()[aTarget].cpName);
}

void War::Answer(uint8_t aAttacker, uint8_t aOwner) noexcept
{
    const Friends& rules = m_rules.Allies;
    if (!rules.IsOn || aAttacker == aOwner)
        return;
    const auto cChance = [&](double aPart) { return std::uniform_real_distribution<double>(0., 1.)(m_random) < aPart; };
    const std::vector<size_t> cTowns = Towns();
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (side == aAttacker || side == aOwner || IsBeaten(side))
            continue;
        const bool cCanGo = m_camps[side].IsAwake && !BattleSide::All()[side].IsPeaceful;
        const bool cIsHis = GetRelation(side, aOwner) == Relation::kAlly, cIsTheirs = GetRelation(side, aAttacker) == Relation::kAlly;
        if (cIsHis)
        {
            ChangeFeelings(side, aAttacker, rules.HurtsFriend);
            // Those who couldn't be there in time have the next army for it. A friend of both keeps out of it
            const bool cHasHelped = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Side == side && acArmy.Why == Purpose::kHelp && TownAt(acArmy.To) && TownAt(acArmy.To)->Owner == aOwner; }) ||
                                    std::any_of(cTowns.begin(), cTowns.end(), [&](size_t aTown) { const City& town = *TownAt(aTown); return town.Owner == aOwner && std::any_of(town.Guests.begin(), town.Guests.end(), [&](const Guest& acGuest) { return acGuest.Side == side; }); });
            if (cCanGo && !cIsTheirs && !cHasHelped && cChance(GetRelation(side, aAttacker) == Relation::kEnemy ? rules.StrikesEnemy : rules.StrikesOther))
                Aim(side, aAttacker);
        }
        else if (cIsTheirs && cCanGo && GetRelation(side, aOwner) == Relation::kEnemy && cChance(rules.StrikesAlong))
            Aim(side, aOwner);
        // The enemy of an enemy
        if (const auto it = m_struck.find({side, aOwner}); it != m_struck.end() && m_hours - it->second < rules.Week)
            BringCloser(side, aAttacker, rules.SameEnemy);
    }
    m_struck[{aAttacker, aOwner}] = m_hours;
}

void War::SetRelation(uint8_t aOne, uint8_t aOther, Relation aRelation) noexcept
{
    const double cGoal = aRelation == Relation::kEnemy ? kEnemies - 2. * kKeeps : aRelation == Relation::kAlly ? kAllies + 2. * kKeeps : 0., cIs = GetFeelings(aOne, aOther);
    const bool cIsEnough = (aRelation == Relation::kEnemy && cIs <= kEnemies) || (aRelation == Relation::kAlly && cIs >= kAllies);
    Move(aOne, aOther, cIsEnough ? 0. : cGoal - cIs, true);
}

void War::MakeTruce(uint8_t aOne, uint8_t aOther) noexcept
{
    const auto& sides = BattleSide::All();
    if (aOne == aOther || aOne >= sides.size() || aOther >= sides.size())
        return;
    BondOf(aOne, aOther).TruceUntil = m_hours + m_rules.Truce;
    m_news.push_back(CalledOf(aOne).Name + " and " + CalledOf(aOther).Name + " have a truce for " + std::to_string(std::lround(m_rules.Truce / 24.)) + " days");
    CallBack(aOne, aOther);
}

void War::Rout(uint8_t aSide) noexcept
{
    for (Army& army : m_armies)
    {
        if (army.Side != aSide || army.Why == Purpose::kHome || army.Is > State::kSiege || !std::bernoulli_distribution(0.5)(m_random))
            continue;
        const double cLeft = army.Left.value_or(army.Walk.GetAlive());
        m_news.push_back(std::to_string(std::lround(cLeft)) + " " + MenOf(army.Side) + " break and run home from " + NameOf(army.To));
        GoHome(army.Side, cLeft);
        army.Walk.Stop();
        army.Is = State::kHeld;
        if (const auto it = m_deals.find(army.Deal); it != m_deals.end() && it->second.Is == Deal::Step::kMarches)
            EndDeal(it->second, Deal::Step::kOff, "they ran home");
    }
}

void War::CallBack(uint8_t aOne, uint8_t aOther) noexcept
{
    for (Army& army : m_armies)
    {
        const auto cOwner = WhoseIs(army.To);
        if (army.Why != Purpose::kAttack || army.Is > State::kSiege || !cOwner || !((army.For == aOne && *cOwner == aOther) || (army.For == aOther && *cOwner == aOne)))
            continue;
        double left = army.Left.value_or(army.Walk.GetAlive());
        if (army.To < m_cities.size() && army.Is == State::kSiege && m_cities[army.To].Fight && !m_cities[army.To].Fight->IsLong)
            left *= static_cast<double>(m_cities[army.To].Fight->Ends.AttackersLeft) / std::max(1u, m_cities[army.To].Fight->Attackers); // nobody saw it. As many as it would have cost them
        m_news.push_back(std::to_string(std::lround(left)) + " " + MenOf(army.Side) + (army.Is == State::kSiege ? " stop fighting at " : " turn around on the way to ") + NameOf(army.To) + ", there is peace");
        GoHome(army.Side, left);
        army.Walk.Stop();
        army.Is = State::kHeld;
        if (const auto it = m_deals.find(army.Deal); it != m_deals.end() && it->second.Is == Deal::Step::kMarches)
            EndDeal(it->second, Deal::Step::kOff, "there is peace");
    }
}

bool War::IsStormed(size_t aCity) const noexcept
{
    return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aCity && acArmy.Is == State::kSiege; });
}

bool War::HasTruce(uint8_t aOne, uint8_t aOther) const noexcept
{
    return aOne != aOther && m_bonds.at(std::minmax(aOne, aOther)).TruceUntil > m_hours;
}

double War::GetSince(uint8_t aOne, uint8_t aOther) const noexcept
{
    return aOne == aOther ? 0. : m_bonds.at(std::minmax(aOne, aOther)).Since;
}

void War::Rest(uint8_t aSide) noexcept
{
    if (aSide < m_camps.size() && BattleSide::All()[aSide].IsAsleep && std::exchange(m_camps[aSide].IsAwake, false))
        m_news.push_back(std::string(BattleSide::All()[aSide].cpName) + " keep out of it again");
}

void War::Wake(uint8_t aSide, std::optional<uint8_t> aAgainst) noexcept
{
    if (aSide >= m_camps.size())
        return;
    if (!std::exchange(m_camps[aSide].IsAwake, true))
        m_news.push_back(std::string(BattleSide::All()[aSide].cpName) + (BattleSide::All()[aSide].IsMany ? " train" : " trains") + " fighters from now on");
    if (aAgainst && *aAgainst != aSide && GetRelation(aSide, *aAgainst) != Relation::kEnemy)
        SetRelation(aSide, *aAgainst, Relation::kEnemy);
}

// ---- Armies ----------------------------------------------------------------------------------------------------------------

War::Army* War::Find(uint32_t aId) noexcept
{
    const auto it = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Id == aId; });
    return it == m_armies.end() ? nullptr : &*it;
}

// A city that somebody comes for calls out as many of its own guards again, they go home when nobody does any more
void War::CallOutGuards() noexcept
{
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        City& city = m_cities[i];
        const bool cIsThreatened = IsThreatened(i);
        if (cIsThreatened && !city.IsCalled)
        {
            city.Again = std::floor(city.Guards);
            m_news.push_back(std::string(NameOf(i)) + " calls out twice the guards");
        }
        else if (!cIsThreatened)
            city.Again = 0.;
        city.IsCalled = cIsThreatened;
    }
}

// A place next to it on some road is theirs
bool War::Borders(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto& next = Settlement::NeighborsOf(aPlace);
    return std::any_of(next.begin(), next.end(), [&](size_t aNext) { return HolderOf(aNext) == aSide; });
}

bool War::IsThreatened(size_t aCity) const noexcept
{
    return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aCity && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; });
}

void War::SetMeans(uint8_t aSide, double aSpeed, int32_t aExtra, double aBetter) noexcept
{
    Camp& camp = m_camps[aSide];
    camp.Speed = std::clamp(aSpeed, 0., 100.);
    camp.Extra = std::clamp(aExtra, -1000, 1000);
    camp.Better = std::clamp(aBetter, 0., 1.);
}

void War::SetClock(double aHour, double aTimeScale) noexcept
{
    m_clock = std::fmod(std::max(aHour, 0.), 24.);
    m_timeScale = std::max(aTimeScale, 0.1);
}

bool War::IsHiding(const Army& acArmy) const noexcept
{
    return BattleSide::All()[acArmy.Side].IsNocturnal && acArmy.Is == State::kMarch && acArmy.Walk.IsOn() && DarkFor(m_clock, acArmy.Walk.GetRoad().GetLength() - acArmy.Walk.GetWay() < kCloseBy) <= 0.;
}

double War::TimeOf(const Army& acArmy) const noexcept
{
    if (acArmy.Is != State::kMarch || !acArmy.Walk.IsOn())
        return 0.;
    const double cPace = std::max(m_rules.Road.Pace, 1.), cHours = m_timeScale / 3600.; // of the game in a second
    double left = std::max(0., acArmy.Walk.GetRoad().GetLength() - m_rules.Road.Doorstep - acArmy.Walk.GetWay()) / cPace;
    if (!BattleSide::All()[acArmy.Side].IsNocturnal)
        return acArmy.Waits + left;
    const double cClose = (kCloseBy - m_rules.Road.Doorstep) / cPace;
    double time = acArmy.Waits, hour = std::fmod(m_clock + time * cHours, 24.);
    for (int i = 0; i < 100 && left > 0.; ++i)
    {
        const bool cIsClose = left < cClose;
        const double cDark = DarkFor(hour, cIsClose) / cHours;
        const double cStep = cDark > 0. ? std::min(cDark + 0.01, cIsClose ? left : left - cClose + 0.01) : std::max(kDusk - hour, 0.) / cHours + 0.01;
        time += cStep;
        hour = std::fmod(hour + cStep * cHours, 24.);
        left -= cDark > 0. ? cStep : 0.;
    }
    return time;
}

// The same army is still known by its number after the server was started again
uint32_t War::NewId() noexcept
{
    const auto cNow = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    uint32_t id = static_cast<uint32_t>(cNow / 8) & kIds;
    while (!id || id == m_lastId || Find(id))
        id = (id + 1) & kIds;
    return m_lastId = id;
}

// The nearer the likelier
std::vector<std::pair<size_t, double>> War::HomesOf(uint8_t aSide, size_t aGoal) const noexcept
{
    std::vector<std::pair<size_t, double>> homes;
    const auto cAdd = [&](size_t aFrom) {
        if (const BattleRoad* pRoad = aFrom == aGoal ? nullptr : BattleRoad::Of(aFrom, aGoal))
            homes.emplace_back(aFrom, 1. / std::max(pRoad->GetLength(), 1.));
    };
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        if (m_cities[i].Owner == aSide)
            cAdd(i);
    }
    for (size_t place = m_cities.size(); place < BattleRoad::kPlaces; ++place)
    {
        if (TownAt(place) && TownAt(place)->Owner == aSide)
            cAdd(place);
    }
    const size_t cCamp = BattleSide::All()[aSide].Camp;
    if ((homes.empty() || m_camps[aSide].IsStanding) && std::none_of(homes.begin(), homes.end(), [&](const auto& acHome) { return acHome.first == cCamp; }))
        cAdd(cCamp);
    return homes;
}

std::optional<uint8_t> War::LordOf(size_t aPlace) const noexcept
{
    const auto& sides = BattleSide::All();
    const auto it = std::find_if(sides.begin(), sides.end(), [&](const BattleSide& acSide) { return acSide.HasCamp && acSide.Camp == aPlace; });
    return aPlace < m_cities.size() || it == sides.end() ? std::nullopt : std::optional(static_cast<uint8_t>(it - sides.begin()));
}

size_t War::Pick(const std::vector<std::pair<size_t, double>>& acChoices) noexcept
{
    double all = 0.;
    for (const auto& [choice, weight] : acChoices)
        all += weight;
    double left = std::uniform_real_distribution<double>(0., all)(m_random);
    for (const auto& [choice, weight] : acChoices)
    {
        left -= weight;
        if (left <= 0.)
            return choice;
    }
    return acChoices.back().first;
}

War::Army* War::Send(uint8_t aSide, Purpose aWhy, size_t aFrom, size_t aTo, uint32_t aSoldiers, bool aIsFriend, double aWay, double aWaits, uint32_t aId) noexcept
{
    const BattleRoad* pRoad = BattleRoad::Of(aFrom, aTo);
    if (!pRoad || !aSoldiers || aSide >= BattleSide::All().size())
        return nullptr;
    Army& army = m_armies.emplace_back();
    army.Id = aId ? aId & kIds : NewId();
    army.Start = aFrom;
    army.Side = army.For = aSide;
    army.Why = aWhy;
    army.From = aFrom;
    army.To = aTo;
    army.IsFriend = aIsFriend;
    army.Sent = Count(aSoldiers);
    army.Waits = aWaits;
    March::Rules rules = m_rules.Road;
    rules.Riders = aIsFriend || aSide != 0 ? 0 : m_rules.Riders; // only the Legion's raiders have horses
    rules.HasMages = BattleSide::All()[aSide].HasMages;
    army.Gear = GearOf(aSide);
    rules.Better = static_cast<float>(BetterOf(aSide));
    rules.HasCaptains = true;
    rules.HasLord = BattleSide::All()[aSide].IsNocturnal;
    rules.Mix = army.Mix = MixAt(aSide, aFrom);
    army.Walk.Start(*pRoad, rules, army.Sent, std::clamp(aWay, 0., pRoad->GetLength()), m_random());
    std::ostringstream text;
    text << army.Sent << " " << BattleSide::All()[aSide].cpMen << " leave " << NameOf(aFrom) << " for " << NameOf(aTo) << " to " << (aWhy == Purpose::kAttack ? "attack it" : aWhy == Purpose::kHelp ? "help it" : aWhy == Purpose::kMeet ? "meet somebody on the way" : "go home") << ", " << std::lround(TimeOf(army) / 60.) << " min on foot, number "
         << army.Id;
    m_news.push_back(text.str());
    return &army;
}

double War::Wants(uint8_t aSide, size_t aPlace) const noexcept
{
    // The chance counts twice: nobody runs into a wall because there is much behind it
    const double cSees = Believes(aSide, aPlace);
    return cSees * cSees * ((TownAt(aPlace) ? PeopleOf(aPlace) : kCampPeople) + 15.);
}

bool War::IsKnown(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto& known = m_camps[aSide].Known;
    const auto it = known.find(aPlace);
    return it != known.end() && m_hours - it->second.At < m_rules.Rulers.Old;
}

bool War::Launch(uint8_t aSide, std::optional<size_t> aPlace, std::optional<size_t> aFrom) noexcept
{
    Camp& camp = m_camps[aSide];
    const double cPace = std::max(m_rules.Road.Pace, 1.);
    const auto cIsGoing = [&](uint8_t aWho, size_t aTo) { return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Side == aWho && acArmy.To == aTo && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }); };
    const bool cHasCouncil = m_rules.Rulers.IsOn && !aPlace; // whoever was talked into something asks nobody
    std::vector<std::pair<size_t, double>> enemies, neutrals;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        // The others' camps too, but nobody goes for one of those who keep out of everything
        const bool cIsCity = TownAt(i) != nullptr;
        const auto cLord = WhoseIs(i);
        if (!cLord || *cLord == aSide || (!cIsCity && (!m_camps[*cLord].IsStanding || (BattleSide::All()[*cLord].IsPeaceful && GetRelation(aSide, *cLord) != Relation::kEnemy))))
            continue;
        const Relation cRelation = GetRelation(aSide, *cLord);
        if (aPlace ? i != *aPlace : cRelation == Relation::kAlly || HasTruce(aSide, *cLord) || !IsAttackable(i) || cIsGoing(aSide, i))
            continue;
        double nearest = 0.;
        for (const auto& [from, weight] : HomesOf(aSide, i))
            nearest = aFrom && *aFrom != from ? nearest : std::max(nearest, weight);
        if (nearest > 0.)
        {
            double cWeight = (cIsCity ? 1. : m_rules.Camps) / (1. + 1. / nearest / cPace / 60. / kFarAway) * (Borders(aSide, i) ? 1. : kAcross);
            if (cHasCouncil)
                cWeight *= Wants(aSide, i) * (IsKnown(aSide, i) ? 1. : m_rules.Rulers.Blind);
            if (camp.Target == cLord && camp.TargetUntil > m_hours)
                enemies.emplace_back(i, cWeight * m_rules.Allies.Strikes * (cRelation == Relation::kEnemy ? 1. : m_rules.Covets));
            else
                (cRelation == Relation::kEnemy || aPlace ? enemies : neutrals).emplace_back(i, cWeight);
        }
    }
    if (enemies.empty() && !aPlace && (m_rules.Patience < 0. || camp.Idle < m_rules.Patience))
        return false;
    for (auto& [city, weight] : neutrals)
        weight *= m_rules.Covets;
    enemies.insert(enemies.end(), neutrals.begin(), neutrals.end());
    if (enemies.empty())
        return false;
    const size_t cGoal = Pick(enemies);
    if (cHasCouncil)
    {
        const Council& rulers = m_rules.Rulers;
        const double cWants = Dares(aSide), cSees = Believes(aSide, cGoal);
        const bool cIsKnown = IsKnown(aSide, cGoal);
        if (cSees < cWants || !cIsKnown)
        {
            if (!camp.WaitsSince)
                m_news.push_back(std::string("the ruler of ") + BattleSide::All()[aSide].cpName + (cIsKnown ? " waits for a better chance than " + std::to_string(std::lround(100. * cSees)) + " of 100 at " : " waits for somebody who has seen ") + NameOf(cGoal));
            camp.WaitsSince = camp.WaitsSince.value_or(m_hours);
            if (m_hours - *camp.WaitsSince < rulers.Waits)
                return false;
        }
    }
    const uint8_t cOwner = *WhoseIs(cGoal);
    const auto cLeaves = [&](uint8_t aWho, size_t aFrom, uint32_t aSoldiers, double aWaits) {
        Camp& home = m_camps[aWho];
        Army* pArmy = Send(aWho, Purpose::kAttack, aFrom, cGoal, aSoldiers, TownAt(cGoal) && aWho == FirstOwnerOf(cGoal), 0., aWaits);
        if (pArmy)
            pArmy->For = aSide; // whoever began has the city
        if (m_rules.Posts.IsOn)
            Spend(aWho, aSoldiers, aFrom);
        else
            home.Fighters -= aSoldiers;
        if (pArmy)
            m_setOffs.push_back({aFrom, cGoal, aWho, pArmy->Id, aSoldiers});
        return pArmy != nullptr;
    };
    const size_t cFrom = aFrom.value_or(Pick(HomesOf(aSide, cGoal)));
    // One of their allies goes along with some of its fighters, so that they get there at the same time
    double waits = 0.;
    for (uint8_t other = 0; other < m_camps.size(); ++other)
    {
        if (other == aSide || BattleSide::All()[other].IsPeaceful || GetRelation(other, aSide) != Relation::kAlly || GetRelation(other, cOwner) == Relation::kAlly || HasTruce(other, cOwner) || ReadyOf(other) < m_rules.Allies.Ready || (m_rules.Posts.IsOn && RaidsOf(other) >= m_rules.Posts.Raids) || cIsGoing(other, cGoal) || !TownAt(cGoal) ||
            std::uniform_real_distribution<double>(0., 1.)(m_random) >= (GetRelation(other, cOwner) == Relation::kEnemy ? m_rules.Together : m_rules.TogetherOther))
            continue;
        auto cHomes = HomesOf(other, cGoal);
        std::erase_if(cHomes, [&](const auto& acHome) { return BattleRoad::Of(acHome.first, cGoal)->GetLength() / cPace > m_rules.Allies.AlongWay || WhoCanGo(other, acHome.first) < m_rules.Allies.Ready; });
        if (cHomes.empty())
            continue;
        const size_t cOther = Pick(cHomes);
        const double cLater = (BattleRoad::Of(cFrom, cGoal)->GetLength() - BattleRoad::Of(cOther, cGoal)->GetLength()) / cPace;
        cLeaves(other, cOther, m_rules.Posts.IsOn ? Count(WhoCanGo(other, cOther)) : std::min(m_rules.Allies.Along, Count(WhoCanGo(other, cOther))), std::max(0., cLater));
        waits = std::max(0., -cLater);
        break;
    }
    camp.Goal.reset();
    camp.WaitsSince.reset();
    camp.Idle = 0.;
    if (camp.Target == cOwner)
        camp.Target.reset();
    const bool cIsOff = cLeaves(aSide, cFrom, Count(WhoCanGo(aSide, cFrom)), waits);
    if (!m_rules.Posts.IsOn)
        camp.Fighters = 0.;
    return cIsOff;
}

// ---- What a ruler knows ----------------------------------------------------------------------------------------------------

uint32_t War::DefendersAt(size_t aPlace) const noexcept
{
    if (TownAt(aPlace))
        return GuardsOf(aPlace) + GuestsOf(aPlace) + VolunteersOf(aPlace);
    const auto cLord = LordOf(aPlace);
    return cLord ? Count(std::floor(ReadyAt(aPlace))) + m_rules.Guards + m_camps[*cLord].Own : 0;
}

void War::Learn(uint8_t aSide, size_t aPlace, double aMen) noexcept
{
    if (aSide >= m_camps.size() || aPlace >= BattleRoad::kPlaces)
        return;
    m_camps[aSide].Known[aPlace] = {std::max(aMen, 0.), m_hours};
    m_news.push_back(std::string("a scout of ") + BattleSide::All()[aSide].cpName + " is back, about " + std::to_string(std::lround(aMen)) + " at " + NameOf(aPlace));
}

double War::Dares(uint8_t aSide) const noexcept
{
    return m_rules.Rulers.Dares + m_rules.Rulers.Careful * m_treasury.Of(aSide).Thrift + (m_hours < m_camps[aSide].SoreUntil ? m_rules.Rulers.Sore : 0.);
}

double War::Believes(uint8_t aSide, size_t aPlace, std::optional<double> aMen) const noexcept
{
    const auto cLord = WhoseIs(aPlace);
    if (!cLord)
        return 0.;
    const double cGuards = TownAt(aPlace) ? MostGuards(aPlace) : m_rules.Guards;
    // Without a scout they only know how many such a place usually has: its guards, and half an army in training for all the cities of a
    // side. Either way somebody will warn them
    double there = m_rules.Warned + (IsKnown(aSide, aPlace) ? m_camps[aSide].Known.at(aPlace).Men : cGuards + 0.5 * MusterOf(*cLord) / static_cast<double>(std::max<size_t>(1, CountCities(*cLord))));
    double men = std::floor(m_camps[aSide].Fighters);
    if (m_rules.Posts.IsOn)
    {
        // Everybody knows how many come out there in the meantime, and from how many places they could go themselves
        const double cSince = IsKnown(aSide, aPlace) ? (m_hours - m_camps[aSide].Known.at(aPlace).At) * 60. / std::max(m_timeScale, 0.01) : 0.;
        there = std::min<double>(m_rules.Posts.Most + cGuards + m_rules.Warned, (IsKnown(aSide, aPlace) ? there : m_rules.Warned + cGuards + (aPlace < m_cities.size() ? 1. : 0.4) * kUsual) + cSince * PerMinute(aPlace));
        for (size_t i = 0; !aMen && i < BattleRoad::kPlaces; ++i)
            men = HolderOf(i) == aSide && BattleRoad::Of(i, aPlace) ? std::max(men, WhoCanGo(aSide, i)) : men;
        men = aMen.value_or(men);
    }
    std::array<uint8_t, 6> mine{};
    double most = 0.;
    for (size_t i = 0; m_rules.Posts.IsOn && i < BattleRoad::kPlaces; ++i)
    {
        if (HolderOf(i) == aSide && BattleRoad::Of(i, aPlace) && WhoCanGo(aSide, i) > most)
            most = WhoCanGo(aSide, i), mine = MixAt(aSide, i);
    }
    const double cThere = there, cStrong = men * m_treasury.StrengthOf(aSide) * AttackFactor(aSide, mine), cHold = cThere * m_treasury.StrengthOf(*cLord) * DefendFactor(*cLord, MixAt(*cLord, aPlace));
    return cStrong / (cStrong + m_rules.Walls * cHold + 1.); // as in March::Decide
}

double War::Loot(size_t aCity) noexcept
{
    if (aCity >= m_cities.size())
        return 0.;
    // What the farms have to give, but not more than there is
    double& till = m_treasury.At(aCity).Gold;
    double& chest = m_treasury.Of(m_cities[aCity].Owner).Chest;
    const double cGold = std::floor(std::min(till + chest, TaxOf(aCity) * 24. * m_rules.Rulers.Loot)), cTill = std::min(till, cGold);
    till -= cTill;
    chest -= cGold - cTill;
    return cGold;
}

void War::Retreat(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aSoldiers) noexcept
{
    if (aSoldiers && !IsBeaten(aSide) && !Send(aSide, Purpose::kHome, aFrom, aTo, aSoldiers, false))
        GoHome(aSide, aSoldiers);
}

// Those who are small stand together against whoever has most of the land: then they go for the same place, at the same time
void War::MakePact(uint8_t aSide) noexcept
{
    std::vector<uint32_t> held(m_camps.size());
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        if (const auto cLord = HolderOf(i))
            ++held[*cLord];
    }
    const auto cStrongest = static_cast<uint8_t>(std::max_element(held.begin(), held.end()) - held.begin());
    const auto cIsSmall = [&](uint8_t aWho) {
        return aWho != cStrongest && held[aWho] && held[aWho] * 2 <= held[cStrongest] && m_camps[aWho].IsAwake && !BattleSide::All()[aWho].IsPeaceful && !BattleSide::All()[aWho].Decides &&
               GetRelation(aWho, cStrongest) == Relation::kEnemy;
    };
    if (!cIsSmall(aSide))
        return;
    std::optional<uint8_t> found;
    for (uint8_t other = 0; other < m_camps.size(); ++other)
    {
        if (other == aSide || !cIsSmall(other))
            continue;
        if (GetRelation(aSide, other) == Relation::kAlly)
            return; // they have one
        if (!found && GetRelation(aSide, other) == Relation::kNeutral)
            found = other;
    }
    if (!found)
        return;
    SetRelation(aSide, *found, Relation::kAlly);
    m_news.push_back(CalledOf(aSide).Name + " and " + CalledOf(*found).Name + " make a pact against " + CalledOf(cStrongest).Name);
}

void War::HoldCouncil(uint8_t aSide) noexcept
{
    MakePact(aSide);
    const Council& rulers = m_rules.Rulers;
    Camp& camp = m_camps[aSide];
    const auto cWay = [&](size_t aPlace) { return WayTo(aSide, aPlace); };
    const auto cHome = [&](size_t aPlace) {
        const auto cHomes = HomesOf(aSide, aPlace);
        return cHomes.empty() ? static_cast<size_t>(BattleRoad::kPlaces) : std::max_element(cHomes.begin(), cHomes.end(), [](const auto& acA, const auto& acB) { return acA.second < acB.second; })->first;
    };
    if (m_hours >= camp.LooksAt && ReadyOf(aSide) > MusterOf(aSide) * 0.4)
    {
        // At the places this side would most like to have, as in Launch
        camp.LooksAt = m_hours + rulers.Looks;
        std::vector<std::pair<double, size_t>> aims;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            const bool cIsCity = TownAt(i) != nullptr;
            const auto cLord = WhoseIs(i);
            if (!cLord || *cLord == aSide || !IsAttackable(i) || (!cIsCity && (!m_camps[*cLord].IsStanding || BattleSide::All()[*cLord].IsPeaceful)) || GetRelation(aSide, *cLord) == Relation::kAlly || HasTruce(aSide, *cLord))
                continue;
            const auto it = camp.Known.find(i);
            if (const auto cSeconds = cWay(i); cSeconds && (it == camp.Known.end() || m_hours - it->second.At > rulers.Old / 2.))
                aims.emplace_back(Wants(aSide, i) * (cIsCity ? 1. : m_rules.Camps) / (1. + *cSeconds / 60. / kFarAway) * (GetRelation(aSide, *cLord) == Relation::kEnemy ? 1. : m_rules.Covets), i);
        }
        std::sort(aims.rbegin(), aims.rend());
        for (size_t i = 0; i < aims.size() && i < rulers.Scouts; ++i)
            m_errands.push_back({aSide, cHome(aims[i].second), aims[i].second, 0});
    }
    if (camp.RaidsAt < 0.)
        camp.RaidsAt = m_hours + std::uniform_real_distribution<double>(0., rulers.RaidEvery)(m_random);
    if (m_hours < camp.RaidsAt || !m_treasury.IsOn() || !rulers.Raiders || ReadyOf(aSide) < rulers.Raiders * 2.)
        return;
    camp.RaidsAt = m_hours + rulers.RaidEvery;
    // Whoever has gold enough stays at home
    if (m_treasury.Of(aSide).Chest >= m_treasury.PriceOf(aSide) * 24.)
        return;
    std::vector<std::pair<size_t, double>> aims;
    for (size_t i = 0; i < m_cities.size() && i < m_rules.IsOpen.size(); ++i)
    {
        if (m_cities[i].Owner == aSide || !m_rules.IsOpen[i] || GetRelation(aSide, m_cities[i].Owner) != Relation::kEnemy || HasTruce(aSide, m_cities[i].Owner))
            continue;
        if (const auto cSeconds = cWay(i))
            aims.emplace_back(i, 1. / (*cSeconds / 60. + 10.));
    }
    if (aims.empty())
        return;
    const size_t cGoal = Pick(aims);
    Spend(aSide, rulers.Raiders, cHome(cGoal));
    m_errands.push_back({aSide, cHome(cGoal), cGoal, rulers.Raiders});
}

void War::Pass(double aHours) noexcept
{
    m_hours += aHours;
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        City& city = m_cities[i];
        city.Guards = std::min<double>(m_rules.Guards, city.Guards + m_rules.GuardsBack * aHours);
        if (city.Ruler || !IsTaken(i))
            continue;
        city.RulerIn -= aHours;
        if (city.RulerIn <= 0.)
            ChooseRuler(i);
    }
    for (size_t i = 0; i < m_villages.size(); ++i)
        m_villages[i].Guards = std::min<double>(MostGuards(BattleRoad::kVillages + i), m_villages[i].Guards + m_rules.GuardsBack * aHours);
    KeepCaptives(aHours);
    FreeRulers();
    std::erase_if(m_envoys, [&](const auto& acOne) { return acOne.second.Until <= m_hours; });
    if (m_rules.Allies.IsOn && m_hours - m_envoysAt >= m_rules.Allies.Envoys)
    {
        m_envoysAt = m_hours;
        SendEnvoys();
    }
    if (m_treasury.IsOn())
    {
        for (const uint8_t side : m_treasury.Pass(aHours))
            m_news.push_back(std::string("the smiths of ") + BattleSide::All()[side].cpName + " are done, their gear is at step " + std::to_string(GearOf(side) + 1) + " now");
        SendWagons();
    }
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        Camp& camp = m_camps[side];
        const double cMuster = MusterOf(side);
        if (IsBeaten(side))
            continue;
        for (double left = m_treasury.IsOn() ? aHours : 0.; left > 0.; left -= 1.)
            Supply(side, std::min(left, 1.));
        if (!camp.IsAwake)
            continue;
        const double cMost = cMuster * (camp.WaitsSince ? m_rules.Rulers.More : 1.);
        if (!m_treasury.IsOn() && !m_rules.Posts.IsOn && camp.Fighters < cMost)
            camp.Fighters = std::min(cMost, camp.Fighters + RateOf(side) * aHours);
        if (m_rules.Rulers.IsOn && !BattleSide::All()[side].IsPeaceful)
            HoldCouncil(side);
        if (m_rules.Posts.IsOn || camp.Fighters < cMuster - 1e-6) // from a barracks they go by themselves
            continue;
        camp.Fighters = std::max(camp.Fighters, cMuster);
        // They stay as long as somebody attacks one of their own cities
        bool isNeeded = false;
        for (size_t i = 0; i < m_cities.size(); ++i)
            isNeeded = isNeeded || (m_cities[i].Owner == side && m_cities[i].Warned >= 0.);
        if (isNeeded)
            continue;
        if (camp.Goal && (GetRelation(side, m_cities[*camp.Goal].Owner) == Relation::kAlly || HasTruce(side, m_cities[*camp.Goal].Owner) || !Launch(side, camp.Goal)))
            camp.Goal.reset();
        else if (!BattleSide::All()[side].IsPeaceful && camp.Fighters >= cMuster && (!m_rules.Rulers.IsOn || m_hours >= camp.ThinksAt))
        {
            // A ruler sleeps on it for an hour, or the dice would find somebody weak at once
            camp.ThinksAt = m_hours + 1.;
            if (!Launch(side) && !camp.WaitsSince)
                camp.Idle += m_rules.Rulers.IsOn ? std::max(aHours, 1.) : aHours;
        }
    }
}

War::Order War::Ask(size_t aFrom, size_t aTo, Purpose aWhy, double aPart, const std::string& acPlayer, uint32_t aNumber) noexcept
{
    if (const auto it = m_orders.find(aNumber); aNumber && it != m_orders.end())
        return it->second;
    const auto cDecide = [&]() -> Order {
        // A city belongs to somebody, a camp to whoever has none
        const auto& sides = BattleSide::All();
        const size_t cSide = WhoseIs(aFrom).value_or(static_cast<uint8_t>(sides.size()));
        if (cSide >= sides.size() || !TownAt(aTo) || aFrom == aTo || aWhy == Purpose::kHome || !(aPart > 0.))
            return {0, "nobody knows the way"};
        const auto cWho = static_cast<uint8_t>(cSide);
        const uint8_t cOther = TownAt(aTo)->Owner;
        const Relation cRelation = GetRelation(cWho, cOther);
        if (aWhy == Purpose::kAttack && cWho == cOther)
            return {0, "it's one of their own cities"};
        if (aWhy == Purpose::kAttack && cRelation == Relation::kAlly)
            return {0, "they're allies"};
        if (aWhy == Purpose::kAttack && HasTruce(cWho, cOther))
            return {0, "they have a truce"};
        if (aWhy == Purpose::kHelp && cRelation == Relation::kEnemy)
            return {0, "nobody helps their enemies"};
        Camp& camp = m_camps[cWho];
        // For an attack all the fighters go, and wait for the others first when there are only a few. For help it's a part, and up to half of the guards
        const bool cIsAttack = aWhy == Purpose::kAttack;
        const double cPart = std::min(aPart, 1.), cFighters = m_rules.Posts.IsOn && !cIsAttack ? std::floor(ReadyAt(aFrom)) : WhoCanGo(cWho, aFrom), cGuards = TownAt(aFrom) ? std::floor(TownAt(aFrom)->Guards) : 0.;
        if (cIsAttack && m_rules.Posts.IsOn && RaidsOf(cWho) >= m_rules.Posts.Raids)
            return {0, "they attack as many places as they can already"};
        if (cIsAttack && (!camp.IsAwake || cFighters < MusterOf(cWho) / 2.))
        {
            Wake(cWho);
            camp.Goal = aTo;
            return {0, "they train fighters first and leave when there are " + std::to_string(MusterOf(cWho))};
        }
        const double cAll = cIsAttack ? cFighters : std::round(cPart * (cFighters + cGuards)), cFromGuards = std::clamp(cAll - cFighters, 0., std::floor(cGuards / 2.)), cSoldiers = std::min(cAll, cFighters) + cFromGuards;
        if (cSoldiers < kFewest)
            return {0, "they have too few soldiers"};
        Army* pArmy = Send(cWho, aWhy, aFrom, aTo, Count(cSoldiers), true);
        if (!pArmy)
            return {0, "there's no road"};
        Spend(cWho, cSoldiers - cFromGuards, aFrom);
        m_setOffs.push_back({aFrom, aTo, cWho, pArmy->Id, Count(cSoldiers)});
        if (cFromGuards > 0.)
            TownAt(aFrom)->Guards -= cFromGuards;
        if (!acPlayer.empty())
            pArmy->Told.insert(acPlayer);
        // Others of that side who go for the same city fight next to them, and so for the same players
        for (Army& army : m_armies)
        {
            if (cIsAttack && army.To == aTo && army.Side == cWho && army.Why == aWhy && army.Is == State::kMarch && !army.Walk.CountBodies())
                army.IsFriend = true;
        }
        return {pArmy->Id, {}};
    };
    const Order cOrder = cDecide();
    if (aNumber)
    {
        m_orders[aNumber] = cOrder;
        while (m_orders.size() > kOrders)
            m_orders.erase(m_orders.begin());
    }
    return cOrder;
}

// ---- Deals -----------------------------------------------------------------------------------------------------------------

const War::Deal& War::Agree(uint32_t aNumber, uint8_t aSide, uint8_t aFor, Purpose aWhy, size_t aCity, uint32_t aSoldiers, const std::string& acPlayer) noexcept
{
    if (const auto it = m_deals.find(aNumber); it != m_deals.end())
        return it->second;
    while (m_deals.size() >= kOrders)
    {
        const auto it = std::find_if(m_deals.begin(), m_deals.end(), [](const auto& acEntry) { return acEntry.second.Is >= Deal::Step::kWon; });
        m_deals.erase(it == m_deals.end() ? m_deals.begin() : it);
    }
    Deal& deal = m_deals[aNumber];
    deal.Side = aSide;
    deal.For = aFor;
    deal.Why = aWhy;
    deal.City = aCity;
    deal.Soldiers = std::clamp(aSoldiers, kFewest, std::max(kFewest, m_rules.Posts.IsOn ? static_cast<uint32_t>(m_rules.Posts.Most * (1. - m_rules.Posts.Stays)) : MusterOf(aSide)));
    deal.Player = acPlayer;
    deal.Until = m_hours + kDealLasts;
    deal.WereAsleep = !m_camps[aSide].IsAwake;
    const uint8_t cOwner = m_cities[aCity].Owner;
    const char* const cpWhyNot = aWhy == Purpose::kHome ? "nobody knows what for" : IsBeaten(aSide) ? "they have nobody left" : HomesOf(aSide, aCity).empty() ? "there's no road" : aWhy != Purpose::kAttack ? nullptr : cOwner == aSide || cOwner == aFor ? "it's one of their own cities" : nullptr;
    if (cpWhyNot)
    {
        EndDeal(deal, Deal::Step::kOff, cpWhyNot);
        return deal;
    }
    m_news.push_back(std::string(BattleSide::All()[aSide].cpName) + " made a deal, number " + std::to_string(aNumber) + ": " + std::to_string(deal.Soldiers) + " of them to " + (aWhy == Purpose::kAttack ? "attack " : "defend ") + NameOf(aCity) + (aFor == aSide ? " for themselves" : std::string(" for ") + BattleSide::All()[aFor].cpName));
    Wake(aSide);
    KeepDeals();
    return deal;
}

void War::EndDeal(Deal& aDeal, Deal::Step aHow, const std::string& acWhyNot) noexcept
{
    aDeal.Is = aHow;
    aDeal.WhyNot = acWhyNot;
    const bool cHaveMore = std::any_of(m_deals.begin(), m_deals.end(), [&](const auto& acEntry) { return acEntry.second.Side == aDeal.Side && acEntry.second.Is < Deal::Step::kWon; });
    // Whoever was attacked in the meantime has a reason of their own
    const bool cAreThreatened = std::any_of(m_cities.begin(), m_cities.end(), [&](const City& acCity) { return acCity.Owner == aDeal.Side && acCity.Warned >= 0.; });
    if (aDeal.WereAsleep && !cHaveMore && !cAreThreatened)
        Rest(aDeal.Side);
}

void War::CallOff(uint32_t aDeal) noexcept
{
    const auto it = m_deals.find(aDeal);
    if (it == m_deals.end() || it->second.Is >= Deal::Step::kWon)
        return;
    if (Army* pArmy = it->second.Is == Deal::Step::kMarches ? Find(it->second.ArmyId) : nullptr; pArmy && pArmy->Is == State::kMarch)
    {
        GoHome(pArmy->Side, pArmy->Walk.GetAlive());
        pArmy->Walk.Stop();
        pArmy->Is = State::kHeld;
    }
    EndDeal(it->second, Deal::Step::kOff, "somebody broke it");
}

// They go as soon as there are as many as it was agreed. For help only when it's needed, then with whoever is there
void War::KeepDeals() noexcept
{
    for (auto& [number, deal] : m_deals)
    {
        if (deal.Is != Deal::Step::kTrains)
            continue;
        Camp& camp = m_camps[deal.Side];
        const bool cIsAttack = deal.Why == Purpose::kAttack;
        const uint8_t cOwner = m_cities[deal.City].Owner;
        if (IsBeaten(deal.Side))
            EndDeal(deal, Deal::Step::kOff, "they have nobody left");
        else if (cIsAttack && (cOwner == deal.Side || cOwner == deal.For))
            EndDeal(deal, Deal::Step::kOff, "the city is theirs already");
        else if (!cIsAttack && m_hours > deal.Until)
            EndDeal(deal, Deal::Step::kOff, "nobody came");
        const uint32_t cNeeds = cIsAttack ? deal.Soldiers : kFewest;
        if (deal.Is != Deal::Step::kTrains || ReadyOf(deal.Side) < cNeeds || (!cIsAttack && !IsThreatened(deal.City)))
            continue;
        auto homes = HomesOf(deal.Side, deal.City);
        const bool cHasRoad = !homes.empty();
        std::erase_if(homes, [&](const auto& acHome) { return WhoCanGo(deal.Side, acHome.first) < cNeeds; });
        if (cHasRoad && homes.empty())
            continue; // enough of them, but not at the same place
        const size_t cFrom = homes.empty() ? static_cast<size_t>(BattleRoad::kPlaces) : Pick(homes);
        const uint32_t cSoldiers = homes.empty() ? 0 : std::min(deal.Soldiers, Count(WhoCanGo(deal.Side, cFrom)));
        Army* pArmy = homes.empty() ? nullptr : Send(deal.Side, deal.Why, cFrom, deal.City, cSoldiers, true);
        if (!pArmy)
        {
            EndDeal(deal, Deal::Step::kOff, "there's no road");
            continue;
        }
        pArmy->For = deal.For;
        pArmy->Deal = number;
        if (!deal.Player.empty())
            pArmy->Told.insert(deal.Player);
        Spend(deal.Side, cSoldiers, cFrom);
        m_setOffs.push_back({cFrom, deal.City, deal.Side, pArmy->Id, cSoldiers});
        deal.ArmyId = pArmy->Id;
        deal.Is = Deal::Step::kMarches;
    }
}

// ---- What happens at the city ----------------------------------------------------------------------------------------------

void War::Warn(size_t aCity) noexcept
{
    City& city = *TownAt(aCity);
    if (city.Warned >= 0.)
        return;
    city.Warned = 0.;
    double time = 0.; // until the first of them are there
    for (const Army& army : m_armies)
    {
        if (army.To == aCity && army.Why == Purpose::kAttack && army.Is <= State::kSiege)
            time = time > 0. ? std::min(time, TimeOf(army)) : TimeOf(army);
    }
    // Who is a friend of theirs too stays at home
    const auto cIsWithThem = [&](uint8_t aSide) { return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aCity && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege && GetRelation(aSide, acArmy.Side) == Relation::kAlly; }); };
    std::vector<std::pair<double, size_t>> helpers; // the fighters who are at home, by city
    for (const size_t cFrom : Towns())
    {
        const uint8_t cOwner = TownAt(cFrom)->Owner;
        const BattleRoad* pRoad = cFrom == aCity ? nullptr : BattleRoad::Of(cFrom, aCity);
        const double cWay = pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 0.;
        if (pRoad && cWay <= time && GetRelation(cOwner, city.Owner) == Relation::kAlly && !IsThreatened(cFrom) && !cIsWithThem(cOwner))
            helpers.emplace_back(cWay, cFrom);
    }
    std::sort(helpers.begin(), helpers.end());
    size_t sent = 0;
    std::set<uint8_t> allies;
    for (const auto& [way, from] : helpers)
    {
        const uint8_t cSide = TownAt(from)->Owner;
        const bool cIsOwn = cSide == city.Owner;
        Camp& camp = m_camps[cSide];
        // From barracks friends send as many as their own people do: half of those who wait there
        const uint32_t cSoldiers = m_rules.Posts.IsOn ? (ReadyAt(from) >= m_rules.Allies.Ready ? Count(std::floor(ReadyAt(from) / 2.)) : 0)
                                   : cIsOwn           ? Count(std::floor(camp.Fighters * m_rules.Lends))
                                   : camp.Fighters >= m_rules.Allies.Ready ? m_rules.Allies.Helps
                                                                           : 0;
        const Army* pArmy = (cIsOwn ? sent >= kHelpers : allies.size() >= kHelpers || allies.count(cSide)) || cSoldiers < kFewest ? nullptr : Send(cSide, Purpose::kHelp, from, aCity, cSoldiers, true);
        if (!pArmy)
            continue;
        Spend(cSide, cSoldiers, from);
        m_setOffs.push_back({from, aCity, cSide, pArmy->Id, cSoldiers});
        sent += cIsOwn;
        if (!cIsOwn)
            allies.insert(cSide);
    }
}

// Two armies of enemies on the same road, and nobody there to see it
void War::Meet() noexcept
{
    const auto cIsOnTheRoad = [](const Army& acArmy) { return acArmy.Is == State::kMarch && acArmy.Waits <= 0. && acArmy.Walk.IsOn() && acArmy.Near.empty() && !acArmy.Walk.CountBodies() && !acArmy.Walk.AreHiding(); };
    const auto cPlaceOf = [](const Army& acArmy) { return acArmy.Walk.GetRoad().At(acArmy.Walk.GetWay()); };
    const auto cAreEnemies = [&](const Army& acOne, const Army& acOther) { return acOne.Side != acOther.Side && (GetRelation(acOne.Side, acOther.Side) == Relation::kEnemy || acOne.Hunts == acOther.Id || acOther.Hunts == acOne.Id); };
    std::uniform_real_distribution<double> part(0., 1.);
    // Whoever comes by where others fight already
    for (Field& field : m_fields)
    {
        for (Army& army : m_armies)
        {
            if (!cIsOnTheRoad(army) || army.Why == Purpose::kHome || army.Passed.count(field.Id))
                continue;
            const auto cPlace = cPlaceOf(army);
            if (std::hypot(cPlace.X - field.At.X, cPlace.Y - field.At.Y) > kMeets * 2.)
                continue;
            const auto cIsFor = [&](size_t aHalf) {
                const uint8_t cWith = field.Sides[aHalf], cAgainst = field.Sides[1 - aHalf];
                return (army.Side == cWith || GetRelation(army.Side, cWith) == Relation::kAlly) && army.Side != cAgainst && GetRelation(army.Side, cAgainst) != Relation::kAlly;
            };
            if (cIsFor(0) != cIsFor(1))
                Join(army, field, cIsFor(1));
            else
                army.Passed.insert(field.Id);
        }
    }
    for (auto one = m_armies.begin(); one != m_armies.end(); ++one)
    {
        for (auto other = std::next(one); other != m_armies.end(); ++other)
        {
            if (!cAreEnemies(*one, *other) || !cIsOnTheRoad(*one) || !cIsOnTheRoad(*other) || one->Passed.count(other->Id) || other->Passed.count(one->Id))
                continue;
            const BattleRoad::Place cOne = cPlaceOf(*one), cOther = cPlaceOf(*other);
            if (std::hypot(cOne.X - cOther.X, cOne.Y - cOther.Y) > kMeets)
                continue;
            if (m_rules.Battles.IsOn)
            {
                // Not everybody wants to fight everybody, some make way at night or go around
                const bool cIsMeant = one->Hunts == other->Id || other->Hunts == one->Id;
                if (!cIsMeant && part(m_random) >= (one->Why == Purpose::kHome || other->Why == Purpose::kHome ? m_rules.Posts.MeetsHome : m_rules.Posts.Meets))
                {
                    one->Passed.insert(other->Id);
                    other->Passed.insert(one->Id);
                    continue;
                }
                Field& field = m_fields.emplace_back();
                field.Id = kFirstField + ++m_lastField;
                double away = 0.;
                const double cX = (cOne.X + cOther.X) / 2., cY = (cOne.Y + cOther.Y) / 2.;
                const size_t cNearest = BattleField::Nearest(cX, cY, &away);
                field.At = away < kToTheField ? BattleField::All()[cNearest].Middle : BattleGround::Point{static_cast<int32_t>(cX), static_cast<int32_t>(cY), static_cast<int32_t>((cOne.Z + cOther.Z) / 2.)};
                Army &first = one->Why == Purpose::kAttack || other->Why != Purpose::kAttack ? *one : *other, &second = &first == &*one ? *other : *one;
                field.Sides = {first.Side, second.Side};
                m_news.push_back(std::to_string(first.Walk.GetAlive()) + " " + MenOf(first.Side) + " and " + std::to_string(second.Walk.GetAlive()) + " " + MenOf(second.Side) + " met on the road to " + NameOf(first.To) + " and fight at " + BattleField::All()[cNearest].cpName);
                Join(first, field, 0);
                Join(second, field, 1);
                ChangeFeelings(first.Side, second.Side, kFoughtOnTheRoad);
                continue;
            }
            const double cFirst = one->Walk.GetAlive(), cSecond = other->Walk.GetAlive();
            const bool cHasFirst = part(m_random) < cFirst * cFirst / (cFirst * cFirst + cSecond * cSecond);
            Army &winner = cHasFirst ? *one : *other, &loser = cHasFirst ? *other : *one;
            const uint32_t cWas = winner.Walk.GetAlive();
            winner.Left = std::max(1u, Count(cWas * (0.4 + 0.4 * part(m_random))));
            m_news.push_back(std::string(MenOf(winner.Side)) + " and " + MenOf(loser.Side) + " met on the road to " + NameOf(winner.To) + ", " + std::to_string(*winner.Left) + " of " + std::to_string(cWas) + " " + MenOf(winner.Side) + " are left");
            Regroup(winner);
            loser.Walk.Stop();
            ChangeFeelings(winner.Side, loser.Side, kFoughtOnTheRoad);
        }
    }
}

// As many as are left of them go on
void War::Regroup(Army& aArmy) noexcept
{
    if (!aArmy.Left)
        return;
    const uint32_t cLeft = *std::exchange(aArmy.Left, std::nullopt);
    const double cWay = aArmy.Walk.GetWay();
    March::Rules rules = m_rules.Road;
    rules.HasMages = BattleSide::All()[aArmy.Side].HasMages;
    rules.Better = static_cast<float>(m_camps[aArmy.Side].Better);
    rules.HasCaptains = aArmy.Walk.CountCaptains() != 0;
    rules.HasLord = aArmy.Walk.HasLord();
    if (cLeft)
        aArmy.Walk.Start(aArmy.Walk.GetRoad(), rules, cLeft, cWay, m_random());
    else
        aArmy.Walk.Stop();
}

void War::Join(Army& aArmy, Field& aField, size_t aHalf) noexcept
{
    aArmy.Is = State::kField;
    aArmy.Field = aField.Id;
    aArmy.Half = aHalf;
    aField.Came[aHalf] += aArmy.Walk.GetAlive();
    aField.Left[aHalf] = CountIn(aField, aHalf);
}

uint32_t War::CountIn(const Field& acField, size_t aHalf) const noexcept
{
    uint32_t count = 0;
    for (const Army& army : m_armies)
        count += army.Is == State::kField && army.Field == acField.Id && army.Half == aHalf ? army.Left.value_or(army.Walk.GetAlive()) : 0;
    return count;
}

double War::StrengthIn(const Field& acField, size_t aHalf) const noexcept
{
    double men = 0., strength = 0.;
    for (const Army& army : m_armies)
    {
        if (army.Is != State::kField || army.Field != acField.Id || army.Half != aHalf)
            continue;
        const double cMen = army.Left.value_or(army.Walk.GetAlive());
        men += cMen;
        strength += cMen * m_rules.Money.Steps[m_treasury.IsOn() ? army.Gear : 0].Strength * (AttackFactor(army.Side, army.Mix) + DefendFactor(army.Side, army.Mix)) / 2.;
    }
    return men > 0. ? strength / men : 1.;
}

void War::FightInFields(double aSeconds) noexcept
{
    for (Field& field : m_fields)
    {
        field.Since += aSeconds;
        field.How.Due += aSeconds;
        for (; field.How.Due >= Struggle::kStep && !field.Winner; field.How.Due -= Struggle::kStep)
        {
            const Struggle::Force cForces[] = {{field.Sides[0], CountIn(field, 0), StrengthIn(field, 0)}, {field.Sides[1], CountIn(field, 1), StrengthIn(field, 1)}};
            const auto cLosses = field.How.Step(m_rules.Battles, cForces, {}, m_random);
            for (const size_t cHalf : {size_t{0}, size_t{1}})
            {
                uint32_t fell = cLosses[cHalf];
                field.Fallen += fell;
                for (uint32_t all = CountIn(field, cHalf); fell && all; --fell, --all)
                {
                    uint32_t one = std::uniform_int_distribution<uint32_t>(0, all - 1)(m_random);
                    for (Army& army : m_armies)
                    {
                        const uint32_t cMen = army.Is == State::kField && army.Field == field.Id && army.Half == cHalf ? army.Left.value_or(army.Walk.GetAlive()) : 0;
                        if (one < cMen)
                        {
                            army.Left = cMen - 1;
                            break;
                        }
                        one -= cMen;
                    }
                }
                field.Left[cHalf] = CountIn(field, cHalf);
            }
            if (Struggle::IsBroken(m_rules.Battles, field.Left[0], field.Came[0]))
                field.Winner = 1;
            else if (Struggle::IsBroken(m_rules.Battles, field.Left[1], field.Came[1]))
                field.Winner = 0;
        }
        // They made peace, or were called back
        if (!field.Winner && (!field.Left[0] || !field.Left[1] || !CountIn(field, 0) || !CountIn(field, 1)))
            field.Winner = CountIn(field, 0) ? 0 : 1;
        if (field.Winner)
            EndField(field);
    }
    std::erase_if(m_fields, [](const Field& acField) { return acField.Winner.has_value(); });
}

void War::EndField(Field& aField) noexcept
{
    m_news.push_back(std::string("the ") + MenOf(aField.Sides[*aField.Winner]) + " have won on the road after " + std::to_string(std::lround(aField.Since / 60.)) + " min, " + std::to_string(CountIn(aField, *aField.Winner)) + " of " + std::to_string(aField.Came[*aField.Winner]) + " are left, and " + std::to_string(CountIn(aField, 1 - *aField.Winner)) + " of " +
                     std::to_string(aField.Came[1 - *aField.Winner]) + " " + MenOf(aField.Sides[1 - *aField.Winner]));
    if (m_treasury.IsOn())
        m_treasury.Of(aField.Sides[*aField.Winner]).Chest += aField.Fallen * m_rules.Battles.Arms;
    std::set<uint32_t> all; // they've seen enough of each other
    for (const Army& army : m_armies)
    {
        if (army.Is == State::kField && army.Field == aField.Id)
            all.insert(army.Id);
    }
    const auto cGoesBack = [&](const Army& acArmy, uint32_t aMen, double aBack) {
        Army* pHome = aMen && !IsBeaten(acArmy.Side) ? Send(acArmy.Side, Purpose::kHome, acArmy.To, acArmy.From, aMen, false, aBack) : nullptr;
        if (!pHome)
            GoHome(acArmy.Side, aMen, acArmy.From);
        else
            pHome->Passed = all;
    };
    for (Army& army : m_armies)
    {
        if (army.Is != State::kField || army.Field != aField.Id)
            continue;
        const bool cHasWon = army.Half == *aField.Winner;
        army.Is = State::kMarch;
        army.Field = 0;
        army.Passed.insert(aField.Id);
        army.Passed.insert(all.begin(), all.end());
        const uint32_t cLeft = army.Left.value_or(army.Walk.GetAlive());
        const bool cIsEnough = army.Why != Purpose::kAttack || !m_rules.Posts.IsOn || cLeft >= m_rules.Posts.GoesOn * army.Sent;
        if (cHasWon && army.Why != Purpose::kMeet && cLeft && cIsEnough)
        {
            Regroup(army);
            continue;
        }
        // Whoever lost runs, and a city's own people have done what they came for
        const double cBack = army.Walk.GetRoad().GetLength() - army.Walk.GetWay();
        const uint32_t cHome = cHasWon ? cLeft : Count(cLeft * m_rules.Battles.GetsAway);
        if (cHasWon && !cIsEnough)
            m_news.push_back("the last " + std::to_string(cLeft) + " " + MenOf(army.Side) + " turn around on the way to " + NameOf(army.To));
        if (!cHasWon && army.Why == Purpose::kAttack)
            m_camps[army.Side].SoreUntil = m_hours + m_rules.Rulers.SoreFor;
        army.Is = State::kHeld;
        army.Walk.Stop();
        if (const auto it = m_deals.find(army.Deal); it != m_deals.end() && it->second.Is == Deal::Step::kMarches)
            EndDeal(it->second, Deal::Step::kLost, "they were beaten on the way");
        if (cHome)
            cGoesBack(army, cHome, cBack);
    }
}

// An army is close to a city or a camp: if there are enough of them there they don't wait for it behind their walls
void War::GoToMeet() noexcept
{
    std::uniform_real_distribution<double> part(0., 1.);
    for (Army& army : m_armies)
    {
        if (army.IsMet || army.Why != Purpose::kAttack || army.Is != State::kMarch || army.Waits > 0. || !army.Walk.IsOn() || army.Walk.AreHiding() || TimeOf(army) > m_rules.Posts.OutWay)
            continue;
        const auto cOwner = HolderOf(army.To);
        if (!cOwner || *cOwner == army.Side || SiegeAt(army.To) || !BattleRoad::Of(army.To, army.From) || TimeOf(army) < m_rules.Posts.OutWay / 4.)
            continue;
        army.IsMet = true;
        // Everybody who gets there at the same time
        double theirs = 0.;
        for (const Army& other : m_armies)
            theirs += other.To == army.To && other.Why == Purpose::kAttack && other.Is == State::kMarch && TimeOf(other) < m_rules.Posts.OutWay * 1.2 ? other.Walk.GetAlive() * m_rules.Money.Steps[m_treasury.IsOn() ? other.Gear : 0].Strength : 0.;
        const double cReady = std::floor(ReadyAt(army.To));
        if (cReady < 40. || cReady * m_treasury.StrengthOf(*cOwner) < m_rules.Posts.OutAt * theirs || part(m_random) >= m_rules.Posts.GoesOut)
            continue;
        for (Army& other : m_armies)
            other.IsMet = other.IsMet || (other.To == army.To && other.Why == Purpose::kAttack && other.Is == State::kMarch && TimeOf(other) < m_rules.Posts.OutWay * 1.2);
        if (Army* pOut = Send(*cOwner, Purpose::kMeet, army.To, army.From, Count(cReady), false))
        {
            pOut->Hunts = army.Id;
            Spend(*cOwner, cReady, army.To);
            m_setOffs.push_back({army.To, army.From, *cOwner, pOut->Id, Count(cReady)});
        }
    }
    // Whom they went for is gone
    for (Army& army : m_armies)
    {
        if (army.Why != Purpose::kMeet || army.Is != State::kMarch || !army.Hunts)
            continue;
        const Army* pPrey = Find(army.Hunts);
        if (pPrey && pPrey->Is <= State::kField && pPrey->Walk.IsOn())
            continue;
        const uint32_t cMen = army.Left.value_or(army.Walk.GetAlive());
        const double cBack = army.Walk.GetRoad().GetLength() - army.Walk.GetWay();
        army.Is = State::kHeld;
        army.Walk.Stop();
        if (!IsBeaten(army.Side) && !Send(army.Side, Purpose::kHome, army.To, army.From, cMen, false, cBack))
            GoHome(army.Side, cMen, army.From);
    }
}

// Between two enemies who live close to each other, some from both sides look for a fight every now and then
void War::SendBands(double aSeconds) noexcept
{
    const auto cCanSpare = [&](size_t aPlace) { return std::floor(ReadyAt(aPlace)) >= m_rules.Posts.Enough && !IsThreatened(aPlace); };
    for (uint8_t one = 0; one < m_camps.size(); ++one)
    {
        for (uint8_t other = one + 1; other < m_camps.size(); ++other)
        {
            if (!m_camps[one].IsAwake || !m_camps[other].IsAwake || GetRelation(one, other) != Relation::kEnemy || HasTruce(one, other) || BattleSide::All()[one].Decides || BattleSide::All()[other].Decides)
                continue;
            const auto cNext = [&] { return std::uniform_real_distribution<double>(m_rules.Posts.BandsFrom, m_rules.Posts.BandsTo)(m_random); };
            auto [it, isNew] = m_bandIn.try_emplace({one, other}, 0.);
            if (isNew)
                it->second = std::uniform_real_distribution<double>(0., m_rules.Posts.BandsTo)(m_random);
            it->second -= aSeconds;
            if (it->second > 0.)
                continue;
            it->second = cNext();
            std::vector<std::pair<std::pair<size_t, size_t>, double>> ways;
            for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
            {
                for (size_t to = 0; HolderOf(from) == one && cCanSpare(from) && to < BattleRoad::kPlaces; ++to)
                {
                    const BattleRoad* pRoad = from != to && HolderOf(to) == other && cCanSpare(to) ? BattleRoad::Of(from, to) : nullptr;
                    if (const double cWay = pRoad && BattleRoad::Of(to, from) ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9; cWay < m_rules.Posts.BandWay)
                        ways.push_back({{from, to}, 1. / (cWay + 600.)});
                }
            }
            if (ways.empty())
                continue;
            std::vector<double> weights;
            for (const auto& way : ways)
                weights.push_back(way.second);
            const auto [from, to] = ways[std::discrete_distribution<size_t>(weights.begin(), weights.end())(m_random)].first;
            const auto cBand = [&](size_t aPlace) { return std::min(std::uniform_int_distribution<uint32_t>(m_rules.Posts.BandFewest, m_rules.Posts.BandMost)(m_random), Count(ReadyAt(aPlace) / 2.)); };
            const uint32_t cOnes = cBand(from), cOthers = cBand(to);
            Army* pOne = Send(one, Purpose::kMeet, from, to, cOnes, false);
            Army* pOther = Send(other, Purpose::kMeet, to, from, cOthers, false);
            if (!pOne || !pOther)
                continue;
            pOne->Hunts = pOther->Id;
            pOther->Hunts = pOne->Id;
            Spend(one, cOnes, from);
            Spend(other, cOthers, to);
        }
    }
}

std::string War::Say(const Command& acCommand) const noexcept
{
    const std::string cMen = acCommand.Count ? std::to_string(acCommand.Count) + " men" : std::string("the men");
    const std::string cFrom = NameOf(acCommand.From), cTo = NameOf(acCommand.Target);
    switch (acCommand.What)
    {
    case Command::Kind::kAttack:
        return "take " + cMen + " from " + cFrom + " and attack " + cTo;
    case Command::Kind::kDefend:
        return acCommand.From == acCommand.Target ? "defend " + cTo : "take " + cMen + " from " + cFrom + " and defend " + cTo;
    case Command::Kind::kReinforce:
        return acCommand.IsRecruit && acCommand.What != Command::Kind::kAttack ? "your allies ask for " + cMen + " from " + cFrom + ", they go to " + cTo + " and stay there" : "bring " + cMen + " from " + cFrom + " to " + cTo;
    case Command::Kind::kPatrol:
        return acCommand.From == acCommand.Target ? "patrol around " + cFrom + " with " + cMen : "patrol the road from " + cFrom + " to " + cTo + " with " + cMen;
    case Command::Kind::kHold:
        return "hold " + cTo;
    }
    return "go to " + cTo;
}

size_t War::PlaceNear(const BattleRoad::Place& acAt) const noexcept
{
    size_t nearest = BattleRoad::kPlaces;
    float least = 0.f;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleMuster* pPost = PostAt(place);
        if (!pPost)
            continue;
        const float cAway = Flat(pPost->Middle, acAt.X, acAt.Y);
        if (nearest == BattleRoad::kPlaces || cAway < least)
            nearest = place, least = cAway;
    }
    return nearest;
}

// What a board or a leader tells goes out from where the ruler sits. The men are somewhere else, so somebody rides there with it:
// to their place, or to the player who is to lead them, wherever he is. They do it the moment he's there (29/12 22:47)
uint32_t War::Issue(const Command& acCommand, std::string& aWhyNot) noexcept
{
    const uint8_t cSide = acCommand.Side;
    aWhyNot.clear();
    if (!acCommand.Player.empty() && cSide < BattleSide::All().size() && !acCommand.IsRecruit)
        m_played.insert(cSide);
    if (!m_rules.OrdersRide || cSide >= BattleSide::All().size() || acCommand.From >= BattleRoad::kPlaces || acCommand.Target >= BattleRoad::kPlaces)
        return Carry(acCommand, aWhyNot, 0, false);
    // Whoever calls an ally's men over sends his own courier
    const bool cIsCalledOver = acCommand.IsRecruit && acCommand.What != Command::Kind::kAttack;
    const uint8_t cSender = cIsCalledOver ? HolderOf(acCommand.Target).value_or(cSide) : cSide;
    const size_t cSeat = SeatOf(cSender);
    size_t to = acCommand.From;
    if (const auto cLead = m_present.find(acCommand.To); !acCommand.To.empty() && cLead != m_present.end())
        to = PlaceNear(cLead->second);
    const BattleRoad* pRoad = cSeat < BattleRoad::kPlaces && to < BattleRoad::kPlaces && cSeat != to ? BattleRoad::Of(cSeat, to) : nullptr;
    if (!pRoad)
        return Carry(acCommand, aWhyNot, 0, false);
    if (!Carry(acCommand, aWhyNot, 0, true))
        return 0;
    Issued issued{acCommand};
    issued.Why = "a courier rides to " + (acCommand.To.empty() ? std::string(NameOf(to)) : acCommand.To + " at " + NameOf(to));
    m_issued[++m_lastIssued] = issued;
    m_dispatches.push_back({m_lastIssued, cSender, cSeat, to});
    // Nobody may have seen him on the road: he's there by then all the same
    m_riding[m_lastIssued] = {pRoad->GetLength() / (kCourierPace * std::max(m_rules.Road.Pace, 1.)) + kCourierLate, to};
    return m_lastIssued;
}

void War::Deliver(uint32_t aOrder, bool aIsThere) noexcept
{
    const auto cRiding = m_riding.find(aOrder);
    if (cRiding == m_riding.end())
        return;
    const size_t cTo = cRiding->second.To;
    m_riding.erase(cRiding);
    const auto it = m_issued.find(aOrder);
    if (it == m_issued.end())
        return;
    const Command cCommand = it->second.Cmd;
    const std::string cWhose = BattleSide::All()[cCommand.IsRecruit && cCommand.What != Command::Kind::kAttack ? HolderOf(cCommand.Target).value_or(cCommand.Side) : cCommand.Side].cpName;
    if (!aIsThere)
    {
        it->second.Status = Status::kLost;
        it->second.Why = "the courier was killed on the way to " + std::string(NameOf(cTo));
        m_news.push_back("a courier of " + cWhose + " was killed on the way to " + NameOf(cTo) + ", nobody there hears what he had to say");
        return;
    }
    std::string whyNot;
    if (!Carry(cCommand, whyNot, aOrder, false))
    {
        Issued& issued = m_issued[aOrder];
        issued.Status = Status::kLost;
        issued.Why = "the courier got there, but " + whyNot;
        return;
    }
    if (cCommand.To.empty())
        m_news.push_back("a courier of " + cWhose + " is in " + NameOf(cTo) + ": " + Say(cCommand) + ". They go at once");
    else
        m_news.push_back("a courier of " + cWhose + " has found " + cCommand.To + " near " + NameOf(cTo) + ": " + Say(cCommand));
    if (!cCommand.To.empty())
        m_words.push_back({cCommand.To, "Orders from " + (cCommand.Player.empty() ? "your leader" : cCommand.Player) + ": " + Say(cCommand) + ". The men wait for you at " + NameOf(cCommand.From) + "."});
}

void War::WatchRiders(double aSeconds) noexcept
{
    std::vector<uint32_t> there;
    for (auto& [order, riding] : m_riding)
    {
        if ((riding.Latest -= aSeconds) <= 0.)
            there.push_back(order);
    }
    for (const uint32_t cOrder : there)
        Deliver(cOrder, true);
}

uint32_t War::Carry(const Command& acCommand, std::string& aWhyNot, uint32_t aOrder, bool aIsDry) noexcept
{
    const uint8_t cSide = acCommand.Side;
    const size_t cFrom = acCommand.From, cTo = acCommand.Target;
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    aWhyNot.clear();
    if (cSide >= BattleSide::All().size() || cTo >= BattleRoad::kPlaces || cFrom >= BattleRoad::kPlaces)
        return cNo("nobody knows the way");
    Issued issued{acCommand};
    const auto cKeep = [&]() {
        if (aOrder) // the one a courier came with keeps its number
        {
            m_issued[aOrder] = issued;
            return aOrder;
        }
        m_issued[++m_lastIssued] = issued;
        while (m_issued.size() > kOrders)
        {
            const auto it = std::find_if(m_issued.begin(), m_issued.end(), [](const auto& acOne) { return acOne.second.Cmd.Player.empty(); });
            m_issued.erase(it == m_issued.end() ? m_issued.begin() : it);
        }
        return m_lastIssued;
    };
    // A player who commands gets it himself: he has to be one, and to be here
    const bool cIsLed = !acCommand.To.empty();
    if (cIsLed)
    {
        const auto it = m_commands.find(acCommand.To);
        if (it == m_commands.end() || it->second != cSide)
            return cNo("that player isn't one of your commanders");
        if (!m_present.count(acCommand.To))
            return cNo("that commander isn't playing right now");
        if (HolderOf(cFrom) != cSide)
            return cNo("that place isn't yours");
        issued.Why = "waiting for " + acCommand.To;
    }
    const auto cTell = [&](uint32_t aOrder, uint32_t aMen) {
        if (!cIsLed)
            return aOrder;
        if (const auto it = m_tasks.find(acCommand.To); it != m_tasks.end())
            EndTask(it->second, Status::kChanged, acCommand.To + " was told something else");
        m_tasks[acCommand.To] = {aOrder, std::min(aMen, kOwnMen)};
        return aOrder;
    };
    if (acCommand.What == Command::Kind::kPatrol)
    {
        if (HolderOf(cFrom) != cSide)
            return cNo("that place isn't yours");
        if (cFrom != cTo && (!BattleRoad::Of(cFrom, cTo) || !BattleRoad::Of(cTo, cFrom)))
            return cNo("there's no road");
        if (cIsLed)
            return aIsDry ? ~0u : cTell(cKeep(), acCommand.Count ? acCommand.Count : kOwnMen);
        const double cCan = WhoCanGo(cSide, cFrom), cSoldiers = std::min(static_cast<double>(std::min(acCommand.Count ? uint32_t{acCommand.Count} : kUsualRound, kMostOnRound)), cCan);
        if (cSoldiers < kFewest)
            return cNo("too few can leave, the others guard the place");
        if (aIsDry)
            return ~0u;
        Spend(cSide, Count(cSoldiers), cFrom);
        if (acCommand.Count && Count(cSoldiers) < acCommand.Count)
        {
            issued.Status = Status::kChanged;
            issued.Why = "only " + std::to_string(Count(cSoldiers)) + " walk";
        }
        const uint32_t cOrder = cKeep();
        const uint32_t cGroups = (Count(cSoldiers) + kRoundMen - 1) / kRoundMen;
        for (uint32_t i = 0; i < cGroups; ++i)
            m_rounds.push_back({cOrder, cSide, cFrom, cTo, Count(cSoldiers) / cGroups + (i < Count(cSoldiers) % cGroups ? 1u : 0u), acCommand.Player.empty()});
        m_walks[cOrder] = {cGroups, 0, cFrom, Count(cSoldiers)};
        m_news.push_back(std::to_string(Count(cSoldiers)) + " " + BattleSide::All()[cSide].cpMen + " go on patrol from " + NameOf(cFrom) + (cFrom == cTo ? std::string(" around it") : std::string(" to ") + NameOf(cTo)));
        return cOrder;
    }
    if (acCommand.What == Command::Kind::kHold || (cFrom == cTo && (acCommand.What == Command::Kind::kDefend || cIsLed)))
    {
        if (HolderOf(cTo) != cSide)
            return cNo("that place isn't yours");
        if (aIsDry)
            return ~0u;
        m_held[cTo] = cSide;
        if (cIsLed)
            return cTell(cKeep(), acCommand.Count ? acCommand.Count : kOwnMen);
        issued.Status = Status::kDone;
        return cKeep();
    }
    if (!m_rules.Posts.IsOn)
        return cNo("there are no barracks in this war");
    if (acCommand.IsRecruit && acCommand.What == Command::Kind::kAttack)
    {
        // An ally's men go for an enemy because a friend asked: only those who have nothing to do, and what they take is theirs
        if (cIsLed)
            return cNo("a player leads only the men of his own side");
        if (HolderOf(cFrom) != cSide)
            return cNo("that place isn't theirs");
        if (Reserve reserve = ReserveAt(static_cast<uint8_t>(cFrom)); !reserve.WhyNot.empty())
        {
            aWhyNot = std::move(reserve.WhyNot);
            return 0u;
        }
    }
    else if (acCommand.IsRecruit)
    {
        // They are the ally's until they're there, and whose place that is has them from then on
        const auto cTaker = cFrom == cTo ? std::nullopt : HolderOf(cTo);
        if (cIsLed)
            return cNo("a player leads only the men of his own side");
        if (HolderOf(cFrom) != cSide)
            return cNo("that place isn't theirs");
        if (!cTaker || *cTaker == cSide || GetRelation(cSide, *cTaker) != Relation::kAlly)
            return cNo("they give their men only to a place of an ally");
        if (Reserve reserve = ReserveAt(static_cast<uint8_t>(cFrom)); !reserve.WhyNot.empty())
        {
            aWhyNot = std::move(reserve.WhyNot);
            return 0u;
        }
        const double cCan = WhoCanGo(cSide, cFrom), cSoldiers = acCommand.Count ? std::min<double>(acCommand.Count, cCan) : cCan;
        if (cSoldiers < kFewest)
            return cNo("nobody there has nothing to do");
        if (aIsDry)
            return BattleRoad::Of(cFrom, cTo) ? ~0u : cNo("there's no road");
        Army* pArmy = Send(cSide, Purpose::kHelp, cFrom, cTo, Count(cSoldiers), !acCommand.Player.empty());
        if (!pArmy)
            return cNo("there's no road");
        pArmy->Joins = true;
        Spend(cSide, cSoldiers, cFrom);
        m_setOffs.push_back({cFrom, cTo, cSide, pArmy->Id, Count(cSoldiers)});
        if (!acCommand.Player.empty())
            pArmy->Told.insert(acCommand.Player);
        issued.Army = pArmy->Id;
        if (acCommand.Count && Count(cSoldiers) < acCommand.Count)
        {
            issued.Status = Status::kChanged;
            issued.Why = "only " + std::to_string(Count(cSoldiers)) + " could go";
        }
        m_news.push_back(std::to_string(Count(cSoldiers)) + " " + MenOf(cSide) + " leave " + NameOf(cFrom) + " for " + NameOf(cTo) + ": " + BattleSide::All()[*cTaker].cpName + " called them over, they are theirs from there on");
        return cKeep();
    }
    if (HolderOf(cFrom) != cSide)
        return cNo("that place isn't yours");
    if (cFrom == cTo)
        return cNo("they are there already");
    const bool cIsAttack = acCommand.What == Command::Kind::kAttack;
    const auto cOwner = HolderOf(cTo);
    if (!cOwner)
        return cNo("there's nobody to go to");
    const Relation cRelation = GetRelation(cSide, *cOwner);
    if (cIsAttack)
    {
        if (*cOwner == cSide)
            return cNo("that place is yours");
        if (cRelation == Relation::kAlly)
            return cNo("they're allies");
        if (HasTruce(cSide, *cOwner))
            return cNo("you have a truce with them");
        if (!IsAttackable(cTo))
            return cNo("nobody can take that place now");
        if (RaidsOf(cSide) >= m_rules.Posts.Raids)
            return cNo("you attack as many places as you can already");
    }
    else if (*cOwner != cSide && cRelation != Relation::kAlly)
        return cNo("men are sent only to your own places and your allies'");
    const double cCan = WhoCanGo(cSide, cFrom), cSoldiers = acCommand.Count ? std::min<double>(acCommand.Count, cCan) : cCan;
    if (cSoldiers < kFewest)
        return cNo("too few can leave, the others guard the place");
    if (aIsDry)
        return BattleRoad::Of(cFrom, cTo) ? ~0u : cNo("there's no road");
    Army* pArmy = Send(cSide, cIsAttack ? Purpose::kAttack : Purpose::kHelp, cFrom, cTo, Count(cSoldiers), !acCommand.Player.empty(), 0., cIsLed ? kWaitsForLead * 2. : 0.);
    if (!pArmy)
        return cNo("there's no road");
    Spend(cSide, cSoldiers, cFrom);
    m_setOffs.push_back({cFrom, cTo, cSide, pArmy->Id, Count(cSoldiers)});
    if (!acCommand.Player.empty())
        pArmy->Told.insert(acCommand.Player);
    if (cIsLed)
        pArmy->Told.insert(acCommand.To);
    m_held.erase(cFrom);
    issued.Army = pArmy->Id;
    if (acCommand.Count && Count(cSoldiers) < acCommand.Count)
    {
        issued.Status = Status::kChanged;
        issued.Why = "only " + std::to_string(Count(cSoldiers)) + " could go";
    }
    return cTell(cKeep(), Count(cSoldiers));
}

bool War::IsDaylight() const noexcept
{
    return DarkFor(m_clock, false) <= 0.;
}

bool War::IsUnderAttack(uint8_t aSide) const noexcept
{
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (HolderOf(place) != aSide)
            continue;
        if (IsThreatened(place) || (place < m_cities.size() && m_cities[place].Fight))
            return true;
        if (std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == place && acArmy.Why == Purpose::kAttack && acArmy.Side != aSide && acArmy.Is == State::kSiege; }))
            return true;
    }
    return false;
}

War::Reserve War::ReserveAt(uint8_t aPlace) const noexcept
{
    Reserve reserve;
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    if (!cHolder)
    {
        reserve.WhyNot = "nobody holds that place";
        return reserve;
    }
    for (const auto& [_, walk] : m_walks)
        reserve.Patrol += walk.From == aPlace ? walk.Men - std::min(walk.Men, walk.Back) : 0u;
    const bool cIsFought = IsThreatened(aPlace) || (aPlace < m_cities.size() && m_cities[aPlace].Fight) ||
                           std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aPlace && acArmy.Why == Purpose::kAttack && acArmy.Side != *cHolder && acArmy.Is == State::kSiege; });
    const double cCan = WhoCanGo(*cHolder, aPlace);
    if (cIsFought)
        reserve.WhyNot = "they are under attack there, they need their men themselves";
    else if (IsHeld(aPlace))
        reserve.WhyNot = "their leader has told those men to stay";
    else if (cCan < kFewest)
        reserve.WhyNot = "nobody there has nothing to do";
    else
        reserve.Idle = Count(cCan);
    return reserve;
}

// A city by its people, a village and a new town too, a farm feeds only a few
uint32_t War::MostMenAt(uint8_t aPlace) const noexcept
{
    const BattleMuster* pPost = PostAt(aPlace);
    const double cMost = m_rules.Posts.Most;
    if (aPlace < m_cities.size())
        return Count(std::clamp(BattleGround::All()[aPlace].Folk * kMenPerHead, std::min(kCityAtLeast, cMost), cMost));
    if (!pPost || !TownAt(aPlace))
        return Count(cMost);
    if (aPlace >= BattleRoad::kFarms && aPlace < BattleRoad::kTowns)
        return Count(std::min(6. + 2. * pPost->Folk, cMost));
    return Count(std::clamp(pPost->Folk * kMenPerHead, std::min(kVillageAtLeast, cMost), std::min<double>(m_rules.Posts.Village, cMost)));
}

void War::SetCommander(uint8_t aSide, const std::string& acAccount, bool aIsOne) noexcept
{
    if (aSide >= BattleSide::All().size() || acAccount.empty())
        return;
    const auto it = m_commands.find(acAccount);
    if (aIsOne ? it != m_commands.end() && it->second == aSide : it == m_commands.end() || it->second != aSide)
        return;
    if (const auto task = m_tasks.find(acAccount); task != m_tasks.end())
    {
        EndTask(task->second, Status::kChanged, acAccount + " commands nobody there any more");
        m_tasks.erase(task);
    }
    if (aIsOne)
        m_commands[acAccount] = aSide;
    else
        m_commands.erase(it);
}

std::vector<std::string> War::PlayerCommanders(uint8_t aSide) const noexcept
{
    std::vector<std::string> accounts;
    for (const auto& [account, side] : m_commands)
    {
        if (side == aSide)
            accounts.push_back(account);
    }
    return accounts;
}

void War::EndTask(const Task& acTask, Status aStatus, const std::string& acWhy) noexcept
{
    const auto it = m_issued.find(acTask.Order);
    if (it == m_issued.end())
        return;
    Issued& issued = it->second;
    // Their men go anyway, so what comes of it is still told
    if (Army* pArmy = issued.Army ? Find(issued.Army) : nullptr; pArmy && pArmy->Is <= State::kSiege)
    {
        pArmy->Waits = 0.;
        aStatus = Status::kChanged;
    }
    if (issued.Status == Status::kDone || issued.Status == Status::kLost)
        return;
    issued.Status = aStatus;
    issued.Why = acWhy;
}

// Whom a player leads: they wait until he's there, he takes some of them along himself, and the rest walk beside them
void War::WatchTasks(double aSeconds) noexcept
{
    for (auto it = m_tasks.begin(); it != m_tasks.end();)
    {
        const std::string& cWho = it->first;
        Task& task = it->second;
        const auto order = m_issued.find(task.Order);
        if (order == m_issued.end() || order->second.Status == Status::kDone || order->second.Status == Status::kLost)
        {
            it = m_tasks.erase(it);
            continue;
        }
        Issued& issued = order->second;
        const auto cEnds = [&](Status aStatus, const std::string& acWhy) {
            EndTask(task, aStatus, acWhy);
            it = m_tasks.erase(it);
        };
        task.Since += aSeconds;
        const auto here = m_present.find(cWho);
        task.Away = here == m_present.end() ? task.Away + aSeconds : 0.;
        if (task.Away > kLeadIsGone)
        {
            cEnds(Status::kLost, issued.Army ? cWho + " left, the men go alone" : cWho + " left");
            continue;
        }
        const auto cIsNear = [&](const BattleRoad::Place& acAt, float aFar) { return here != m_present.end() && std::hypot(here->second.X - acAt.X, here->second.Y - acAt.Y) < aFar; };
        const auto cIsAt = [&](size_t aPlace, float aFar) {
            const BattleMuster* pPost = BattleMuster::At(aPlace);
            return pPost && cIsNear({static_cast<float>(pPost->Middle.X), static_cast<float>(pPost->Middle.Y), 0.f}, aFar);
        };
        Army* pArmy = issued.Army ? Find(issued.Army) : nullptr;
        if (task.Leads < 0.)
        {
            const BattleRoad* pRoad = pArmy ? BattleRoad::Of(pArmy->From, pArmy->To) : nullptr;
            if (cIsAt(issued.Cmd.From, kFallsIn) || (pRoad && cIsNear(pRoad->At(0.), kFallsIn)))
            {
                task.Leads = 0.;
                issued.Why = cWho + " leads them";
                if (pArmy)
                    pArmy->Waits = 0.;
            }
            else if (task.Since > kWaitsForLead)
            {
                cEnds(Status::kLost, issued.Army ? cWho + " didn't come, the men go alone" : cWho + " didn't come");
                continue;
            }
            ++it;
            continue;
        }
        task.Leads += aSeconds;
        if (!task.IsCalled && task.Leads >= (pArmy ? 12. : 2.))
        {
            task.IsCalled = true;
            m_callouts.push_back({cWho, task.Men});
        }
        if (issued.Army)
        {
            ++it; // WatchIssued sees how it ends
            continue;
        }
        const bool cIsPatrol = issued.Cmd.What == Command::Kind::kPatrol;
        if (HolderOf(cIsPatrol ? issued.Cmd.From : issued.Cmd.Target) != issued.Cmd.Side)
            cEnds(Status::kLost, std::string(NameOf(cIsPatrol ? issued.Cmd.From : issued.Cmd.Target)) + " has fallen");
        else if (cIsPatrol ? (issued.Cmd.From == issued.Cmd.Target ? task.Leads > kHoldsFor : cIsAt(issued.Cmd.Target, kStandsBy)) : task.Leads > kHoldsFor && !IsThreatened(issued.Cmd.Target))
            cEnds(Status::kDone, cIsPatrol ? cWho + " has been there" : cWho + " has held it");
        else
            ++it;
    }
}

void War::EndRound(uint32_t aOrder, uint8_t aSide, size_t aFrom, uint32_t aMen) noexcept
{
    if (aMen)
        GoHome(aSide, aMen, aFrom);
    const auto it = m_walks.find(aOrder);
    if (it == m_walks.end())
        return;
    it->second.Back += aMen;
    if (--it->second.Groups)
        return;
    if (const auto order = m_issued.find(aOrder); order != m_issued.end())
    {
        order->second.Status = it->second.Back ? Status::kDone : Status::kLost;
        order->second.Why = it->second.Back ? std::to_string(it->second.Back) + " are back" : "nobody came back";
    }
    m_walks.erase(it);
}

// What became of those who were sent
void War::WatchIssued() noexcept
{
    for (auto& [_, issued] : m_issued)
    {
        if (issued.Status == Status::kDone || issued.Status == Status::kLost || !issued.Army)
            continue;
        const Army* pArmy = Find(issued.Army);
        if (pArmy && pArmy->Is != State::kHeld && pArmy->Is != State::kLost)
            continue;
        const auto cOwner = HolderOf(issued.Cmd.Target);
        const bool cIsOurs = cOwner == issued.Cmd.Side;
        const bool cWell = issued.Cmd.What == Command::Kind::kAttack ? cIsOurs || (pArmy && pArmy->Is == State::kLost) : cIsOurs || (cOwner && GetRelation(issued.Cmd.Side, *cOwner) == Relation::kAlly);
        issued.Status = cWell ? Status::kDone : Status::kLost;
        if (!issued.Cmd.To.empty())
            issued.Why = cWell ? "it's done" : issued.Cmd.What == Command::Kind::kAttack ? "they were beaten back" : "it has fallen";
    }
}

bool War::Give(uint8_t aFrom, uint8_t aTo, double aGold) noexcept
{
    const size_t cSides = BattleSide::All().size();
    if (!m_treasury.IsOn() || aFrom >= cSides || aTo >= cSides || aFrom == aTo || !(aGold > 0.) || m_treasury.Of(aFrom).Chest < aGold)
        return false;
    m_treasury.Of(aFrom).Chest -= aGold;
    m_treasury.Of(aTo).Chest += aGold;
    return true;
}

void War::SetPaused(uint8_t aSide, uint8_t aPlace, bool aIsPaused) noexcept
{
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return;
    if (aIsPaused)
        m_paused[aPlace] = aSide;
    else
        m_paused.erase(aPlace);
}

uint16_t War::CommandersNeeded(uint8_t aSide, uint8_t aPlace) const noexcept
{
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return 0;
    const auto cMen = static_cast<uint32_t>(std::max(0., std::floor(ReadyAt(aPlace))));
    return static_cast<uint16_t>((cMen + BattleSide::kPlatoon - 1) / BattleSide::kPlatoon);
}

double War::MostAt(size_t aPost) const noexcept
{
    const auto& post = BattleMuster::All()[aPost];
    const size_t cPlace = post.Hold;
    const auto cHolder = HolderOf(cPlace);
    if (!cHolder)
        return 0.;
    const Camp& camp = m_camps[*cHolder];
    // Whoever keeps out of it only fills its cities, a camp has a few at home. A farm feeds only a few
    const bool cIsVillage = cPlace >= m_cities.size() && TownAt(cPlace);
    // By how big the place is (29/12 23:15). Several barracks of a city share what it can keep
    if (m_rules.Posts.BySize && TownAt(cPlace))
    {
        const auto cAll = BattleMuster::All();
        const auto cPosts = static_cast<double>(std::max<size_t>(1, static_cast<size_t>(std::count_if(cAll.begin(), cAll.end(), [&](const BattleMuster& acPost) { return acPost.Hold == cPlace; }))));
        return std::ceil(MostMenAt(static_cast<uint8_t>(cPlace)) / cPosts);
    }
    return cIsVillage ? std::min<double>(std::min(m_rules.Posts.Village, m_rules.Posts.Most), cPlace >= BattleRoad::kFarms && cPlace < BattleRoad::kTowns ? 6. + 2. * post.Folk : 1e9) :
           camp.IsAwake || TownAt(cPlace) || post.Is == BattleMuster::Kind::kBuilt ? m_rules.Posts.Most : std::min<double>(BattleSide::All()[*cHolder].Ready, m_rules.Posts.Most);
}

bool War::SetMix(uint8_t aSide, uint8_t aPlace, const std::array<uint8_t, 6>& acWeights) noexcept
{
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return false;
    std::array<uint8_t, 6> weights = acWeights;
    if (!BattleSide::All()[aSide].HasMages)
        weights[4] = 0;
    const uint32_t cOthers = weights[0] + weights[1] + weights[2] + weights[3] + weights[4];
    weights[5] = static_cast<uint8_t>(std::min<uint32_t>(weights[5], cOthers / 9));
    if (std::all_of(weights.begin(), weights.end(), [](uint8_t aOne) { return !aOne; }))
        m_mix.erase(aPlace);
    else
        m_mix[aPlace] = {aSide, weights};
    return true;
}

std::array<uint8_t, 6> War::MixAt(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto it = m_mix.find(aPlace);
    return it != m_mix.end() && it->second.first == aSide ? it->second.second : std::array<uint8_t, 6>{};
}

std::array<uint16_t, 6> War::MenByKind(uint8_t aSide, uint8_t aPlace) const noexcept
{
    std::array<uint16_t, 6> men{};
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return men;
    std::array<uint8_t, 6> mix = MixAt(aSide, aPlace);
    if (std::all_of(mix.begin(), mix.end(), [](uint8_t aOne) { return !aOne; }))
        mix = BattleSide::All()[aSide].HasMages ? std::array<uint8_t, 6>{18, 12, 12, 18, 30, 10} : std::array<uint8_t, 6>{27, 18, 18, 27, 0, 10};
    uint32_t wanted = 0;
    for (const uint8_t cOne : mix)
        wanted += cOne;
    const auto cMen = static_cast<uint32_t>(std::max(0., std::floor(ReadyAt(aPlace))));
    uint32_t sum = 0, given = 0;
    for (size_t i = 0; i < mix.size() && wanted; ++i)
    {
        sum += mix[i];
        const uint32_t cUpTo = (cMen * sum + wanted / 2) / wanted;
        men[i] = static_cast<uint16_t>(cUpTo - given);
        given = cUpTo;
    }
    return men;
}

War::Next War::NextOf(uint8_t aSide, uint8_t aPlace) const noexcept
{
    Next next;
    if (!m_rules.Posts.IsOn || aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide || IsPaused(aPlace))
        return next;
    const double cPace = m_rules.Trains * m_camps[aSide].Speed, cEvery = std::max(m_rules.Posts.Every, 0.1);
    if (cPace <= 0. || (m_treasury.IsOn() && ReadyAt(aPlace) >= m_rules.Posts.Garrison && m_treasury.Of(aSide).Chest < m_treasury.PriceOf(aSide)))
        return next;
    for (size_t i = 0; i < m_posts.size(); ++i)
    {
        if (BattleMuster::All()[i].Hold != aPlace || ReadyAt(aPlace) >= MostAt(i))
            continue;
        const double cIn = std::max(0., cEvery - m_posts[i].Due) / cPace;
        next.seconds = next.seconds < 0. ? cIn : std::min(next.seconds, cIn);
    }
    const auto cMix = MixAt(aSide, aPlace);
    const auto cMost = static_cast<size_t>(std::max_element(cMix.begin(), cMix.end()) - cMix.begin());
    static constexpr std::array<uint8_t, 6> kOf{BattleSide::kShield, BattleSide::kSword, BattleSide::kGreatsword, BattleSide::kBow, BattleSide::kMage, BattleSide::kElite};
    next.kind = kOf[cMost];
    return next;
}

uint16_t War::CommandersAt(uint8_t aSide, uint8_t aPlace) const noexcept
{
    const uint16_t cNeeded = CommandersNeeded(aSide, aPlace);
    const auto it = m_leaderless.find(aPlace);
    return it == m_leaderless.end() ? cNeeded : static_cast<uint16_t>(cNeeded - std::min<uint32_t>(cNeeded, it->second));
}

void War::LoseCommanders(size_t aPost, uint32_t aCount) noexcept
{
    if (aPost < BattleMuster::All().size() && aCount)
        m_leaderless[BattleMuster::All()[aPost].Hold] += aCount;
}

bool War::Appoint(uint8_t aSide, uint8_t aPlace, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        aWhyNot = "that place isn't yours";
    else if (CommandersAt(aSide, aPlace) >= CommandersNeeded(aSide, aPlace))
        aWhyNot = "they have enough commanders";
    else if (m_treasury.IsOn() && m_treasury.Of(aSide).Chest < 3. * m_treasury.PriceOf(aSide))
        aWhyNot = "there's not enough gold for one";
    if (!aWhyNot.empty())
        return false;
    if (m_treasury.IsOn())
        m_treasury.Of(aSide).Chest -= 3. * m_treasury.PriceOf(aSide);
    // Not more are missing than the men there would need
    uint32_t& missing = m_leaderless[aPlace];
    missing = std::min<uint32_t>(missing, CommandersNeeded(aSide, aPlace));
    if (missing)
        --missing;
    return true;
}

// The leaders who play by themselves never leave their men without commanders for long
void War::AppointWhereShort() noexcept
{
    std::vector<std::pair<uint8_t, uint8_t>> short_;
    for (const auto& [place, missing] : m_leaderless)
    {
        if (const auto cHolder = HolderOf(place); missing && cHolder && !m_played.count(*cHolder) && !BattleSide::All()[*cHolder].Decides)
            short_.emplace_back(*cHolder, static_cast<uint8_t>(place));
    }
    std::string why;
    for (const auto& [side, place] : short_)
        Appoint(side, place, why);
}

void War::Tick(double aSeconds) noexcept
{
    if (m_rules.Battles.IsOn && m_rules.Posts.IsOn)
    {
        GoToMeet();
        SendBands(aSeconds);
    }
    Meet();
    FightInFields(aSeconds);
    Recruit(aSeconds);
    KeepDeals();
    for (Camp& camp : m_camps)
        camp.Rests = std::max(0., camp.Rests - aSeconds);
    if ((m_planIn -= aSeconds) <= 0.)
    {
        m_planIn = 45.;
        Plan();
    }
    SendOut();
    Gather(aSeconds);
    WatchRiders(aSeconds);
    WatchIssued();
    WatchTasks(aSeconds);
    if ((m_appointsIn -= aSeconds) <= 0.)
    {
        m_appointsIn = 120.;
        AppointWhereShort();
    }
    if (m_rules.Battles.IsOn && m_rules.Posts.IsOn)
    {
        TakeOnTheWay();
        TellByCourier(aSeconds);
        CallForHelp();
    }
    CallOutGuards();
    for (Army& army : m_armies)
    {
        army.Waits = std::max(0., army.Waits - aSeconds);
        if (army.Is == State::kMarch && army.To >= m_cities.size() && army.Walk.IsOn() && army.Walk.IsThere())
            army.Stands += aSeconds;
        if (army.Is == State::kMarch && !army.Walk.IsOn())
        {
            m_news.push_back("nobody is left of the army number " + std::to_string(army.Id) + ", they were all killed on the way to " + NameOf(army.To));
            army.Is = State::kHeld;
            if (const auto it = m_deals.find(army.Deal); it != m_deals.end() && it->second.Is == Deal::Step::kMarches && army.Why != Purpose::kHome)
                EndDeal(it->second, Deal::Step::kLost, "they were all killed on the way");
        }
        if (army.Is > State::kSiege)
            army.Over += aSeconds;
    }
    std::erase_if(m_armies, [](const Army& acArmy) { return acArmy.Is > State::kSiege && (acArmy.Over > kReported || acArmy.Why != Purpose::kAttack); });
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (const size_t cCamp = BattleSide::All()[side].Camp; cCamp >= m_cities.size() && cCamp < BattleRoad::kPlaces && LordOf(cCamp) == side)
            FightOn(cCamp, aSeconds);
    }
    // Once an army that comes to take a place is close, the two are enemies, whatever they were on paper
    std::vector<std::pair<uint8_t, uint8_t>> foes;
    for (const Army& army : m_armies)
    {
        if (army.Why != Purpose::kAttack || !(army.Is == State::kSiege || (army.Is == State::kMarch && army.Waits <= 0. && TimeOf(army) < m_rules.Posts.SeenAt)))
            continue;
        if (const auto cOwner = WhoseIs(army.To); cOwner && *cOwner != army.For && GetRelation(*cOwner, army.For) != Relation::kEnemy && !HasTruce(*cOwner, army.For))
            foes.emplace_back(*cOwner, army.For);
    }
    for (const auto& [one, other] : foes)
    {
        if (GetRelation(one, other) != Relation::kEnemy)
            SetRelation(one, other, Relation::kEnemy);
    }
    for (const size_t cPlace : Towns())
    {
        City& town = *TownAt(cPlace);
        if (cPlace >= m_cities.size())
        {
            FightOn(cPlace, aSeconds);
            // Nobody brings them the news as to a city, they see the dust on the road
            if (town.Warned < 0. && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == cPlace && acArmy.Why == Purpose::kAttack && acArmy.Is == State::kMarch && acArmy.Waits <= 0. && TimeOf(acArmy) < m_rules.Posts.SeenAt; }))
                Warn(cPlace);
        }
        town.Quiet = std::max(0., town.Quiet - aSeconds);
        town.Holds = std::max(0., town.Holds - aSeconds);
        if (town.Warned >= 0.)
            town.Warned += aSeconds;
        if (IsThreatened(cPlace))
            continue;
        town.Warned = -1.;
        town.People.clear();
        SendGuestsHome(cPlace);
    }
}

void War::CallOff() noexcept
{
    for (const Army& army : std::exchange(m_armies, {}))
        GoHome(army.Side, army.Left.value_or(army.Walk.GetAlive()));
    for (City& city : m_cities)
        city.Fight.reset();
    for (City& village : m_villages)
        village.Fight.reset();
    for (Camp& camp : m_camps)
        camp.Fight.reset();
}

void War::GoHome(uint8_t aSide, double aFighters, size_t aPlace) noexcept
{
    if (m_rules.Posts.IsOn)
    {
        // Where they are, or the seat of their ruler. Whoever finds no room there goes on to the next place
        aFighters = std::floor(aFighters);
        std::vector<size_t> places{aPlace, SeatOf(aSide)};
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
            places.push_back(i);
        for (const size_t cPlace : places)
        {
            const auto posts = BattleMuster::All();
            const auto it = cPlace >= BattleRoad::kPlaces || HolderOf(cPlace) != aSide ? posts.end() : std::find_if(posts.begin(), posts.end(), [&](const BattleMuster& acPost) { return acPost.Hold == cPlace; });
            const double cStay = it == posts.end() ? 0. : std::clamp(m_rules.Posts.Most - ReadyAt(cPlace), 0., aFighters);
            if (cStay > 0.)
                m_posts[it - posts.begin()].Ready += cStay;
            aFighters -= cStay;
        }
        return;
    }
    m_camps[aSide].Fighters = std::min(std::max(m_camps[aSide].Fighters, kMostAtHome * MusterOf(aSide)), m_camps[aSide].Fighters + aFighters);
}

void War::SendGuestsHome(size_t aCity, std::optional<uint8_t> aSide) noexcept
{
    City& town = *TownAt(aCity);
    for (const Guest& guest : std::exchange(town.Guests, {}))
    {
        if (aSide && guest.Side != *aSide)
        {
            town.Guests.push_back(guest);
            continue;
        }
        // When there's no way back they're simply there again
        const bool cHasHome = WhoseIs(guest.From) == guest.Side;
        if ((town.Owner == guest.Side && (!m_rules.Posts.IsOn || ReadyAt(aCity) + guest.Count <= m_rules.Posts.Most)) || !cHasHome || !Send(guest.Side, Purpose::kHome, aCity, guest.From, guest.Count, true))
            GoHome(guest.Side, guest.Count);
    }
}

// Allies storm a place together, for whoever began. Everybody else fights them for it too, or waits until it's over
bool War::MayStorm(Army& aArmy) noexcept
{
    const auto cIsHere = [&](const Army& acArmy) { return acArmy.To == aArmy.To && acArmy.Is == State::kSiege; };
    const auto cFriend = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return cIsHere(acArmy) && (acArmy.For == aArmy.For || (GetRelation(acArmy.Side, aArmy.Side) == Relation::kAlly && aArmy.For == aArmy.Side)); });
    if (cFriend != m_armies.end())
    {
        aArmy.For = cFriend->For;
        return true;
    }
    if (std::none_of(m_armies.begin(), m_armies.end(), cIsHere))
        return true;
    std::set<uint8_t> forces;
    for (const Army& army : m_armies)
    {
        if (!cIsHere(army))
            continue;
        if (!m_rules.Battles.IsOn || HasTruce(army.Side, aArmy.Side) || GetRelation(army.Side, aArmy.Side) == Relation::kAlly)
            return false;
        forces.insert(army.For);
    }
    return forces.size() < kRivals;
}

bool War::Arrive(Army& aArmy) noexcept
{
    const uint32_t cSoldiers = aArmy.Walk.GetAlive();
    if (aArmy.Is != State::kMarch || !cSoldiers)
        return false;
    City* pTown = TownAt(aArmy.To);
    if (!pTown && aArmy.Why == Purpose::kAttack)
    {
        // Nobody sees a camp fall: while players are close the army stands in front of it
        if (aArmy.Near.empty() && !aArmy.Walk.CountBodies())
            StormCamp(aArmy);
        return false;
    }
    if (pTown)
    {
        City& city = *pTown;
        // Somebody else was faster, on either side
        const Relation cRelation = GetRelation(aArmy.Side, city.Owner);
        if (aArmy.Why == Purpose::kAttack && cRelation == Relation::kAlly)
            aArmy.Why = Purpose::kHelp;
        else if (m_rules.Posts.IsOn && aArmy.Why != Purpose::kAttack && city.Owner != aArmy.Side && cRelation != Relation::kAlly &&
                 cSoldiers < std::max<double>(kFewest, DefendersAt(aArmy.To) * (aArmy.To < m_cities.size() ? 1.2 : 0.5)))
        {
            // It was lost while they were on the way, and there are too few of them to take it back
            const size_t cSeat = SeatOf(aArmy.Side);
            m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(aArmy.Side) + " find somebody else's flag at " + NameOf(aArmy.To));
            aArmy.Walk.Stop();
            aArmy.Is = State::kHeld;
            if (cSeat < BattleRoad::kPlaces && !Send(aArmy.Side, Purpose::kHome, aArmy.To, cSeat, cSoldiers, false))
                GoHome(aArmy.Side, cSoldiers);
            return false;
        }
        else if (cRelation == Relation::kEnemy || (aArmy.Why == Purpose::kHome && city.Owner != aArmy.Side))
            aArmy.Why = Purpose::kAttack;
        if (const auto it = m_deals.find(aArmy.Deal); it != m_deals.end() && it->second.Is == Deal::Step::kMarches && aArmy.Why != it->second.Why)
            EndDeal(it->second, Deal::Step::kOff, "they have made friends in the meantime");
        else if (aArmy.Why == Purpose::kAttack && aArmy.For == city.Owner)
        {
            aArmy.Why = Purpose::kHome;
            if (it != m_deals.end())
                EndDeal(it->second, Deal::Step::kOff, "the city is theirs already");
        }
        if (aArmy.Why == Purpose::kAttack)
        {
            // Nobody sees a village fall either
            const bool cIsVillage = aArmy.To >= m_cities.size();
            const bool cIsSeen = cIsVillage && (!aArmy.Near.empty() || aArmy.Walk.CountBodies());
            // In front of players it's theirs once nobody is left against them, or after a while of being four times as many
            const double cStanding = std::floor(ReadyAt(aArmy.To)) + std::floor(city.Guards) + GuestsOf(aArmy.To);
            const bool cIsOverrun = cIsSeen && (cStanding <= 2. || (aArmy.Stands >= kOverruns && cSoldiers >= cStanding * 4.));
            if (!MayStorm(aArmy) || (city.Quiet > 0. && m_rules.Battles.IsOn && !IsStormed(aArmy.To)) || (cIsSeen && !cIsOverrun))
                return false;
            aArmy.Is = State::kSiege;
            m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(aArmy.Side) + " are at " + NameOf(aArmy.To));
            BondOf(aArmy.Side, city.Owner).TruceUntil = m_hours; // whoever agreed on it while they were on the road was too late
            ChangeFeelings(aArmy.Side, city.Owner, kAttacked);
            if (m_rules.WakesUp)
                Wake(city.Owner, aArmy.Side);
            if (aArmy.For == aArmy.Side)
                Answer(aArmy.Side, city.Owner);
            if (cIsOverrun)
                Conclude(aArmy.To, aArmy.For, true, cSoldiers, 0);
            return !cIsVillage;
        }
        if (aArmy.Joins && city.Owner != aArmy.Side && GetRelation(aArmy.Side, city.Owner) == Relation::kAlly)
        {
            m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(aArmy.Side) + " are in " + NameOf(aArmy.To) + " and fight for " + BattleSide::All()[city.Owner].cpName + " from now on");
            GoHome(city.Owner, cSoldiers, aArmy.To);
            aArmy.Walk.Stop();
            aArmy.Is = State::kHeld;
            return false;
        }
        if (aArmy.Why == Purpose::kHelp && IsThreatened(aArmy.To))
        {
            m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(aArmy.Side) + " have come to help " + NameOf(aArmy.To));
            const auto it = std::find_if(city.Guests.begin(), city.Guests.end(), [&](const Guest& acGuest) { return acGuest.Side == aArmy.Side && acGuest.From == aArmy.From; });
            if (it != city.Guests.end())
                it->Count += cSoldiers;
            else
                city.Guests.push_back({aArmy.Side, aArmy.From, cSoldiers});
            Bond* pBond = aArmy.Side == city.Owner ? nullptr : &BondOf(aArmy.Side, city.Owner);
            if (pBond && m_hours - pBond->HelpedAt >= kAgain)
            {
                pBond->HelpedAt = m_hours;
                ChangeFeelings(aArmy.Side, city.Owner, kHelped);
            }
            aArmy.Walk.Stop();
            aArmy.Is = State::kHeld;
            return false;
        }
    }
    GoHome(aArmy.Side, cSoldiers, aArmy.To);
    aArmy.Walk.Stop();
    aArmy.Is = State::kHeld;
    return false;
}

// The fighters who train there defend it, and as many guards as a city has
void War::StormCamp(Army& aArmy) noexcept
{
    const uint8_t cLord = *LordOf(aArmy.To);
    Camp& camp = m_camps[cLord];
    const uint32_t cAttackers = aArmy.Walk.GetAlive(), cFighters = Count(std::floor(ReadyAt(aArmy.To)));
    uint32_t defenders = cFighters + m_rules.Guards + camp.Own;
    if (m_rules.Battles.IsOn && camp.IsStanding)
    {
        if (!MayStorm(aArmy))
            return;
        aArmy.Is = State::kSiege;
        m_news.push_back(std::to_string(cAttackers) + " " + MenOf(aArmy.Side) + " are at " + NameOf(aArmy.To));
        ChangeFeelings(aArmy.Side, cLord, kAttacked);
        if (m_rules.WakesUp)
            Wake(cLord, aArmy.Side);
        return;
    }
    aArmy.Walk.Stop();
    aArmy.Is = State::kHeld;
    if (!camp.IsStanding)
    {
        GoHome(aArmy.Side, cAttackers);
        return;
    }
    // Friends of theirs who live close by
    std::map<uint8_t, uint32_t> friends;
    for (uint8_t side = 0; side < m_camps.size() && m_rules.Allies.IsOn; ++side)
    {
        if (side == cLord || side == aArmy.Side || !m_camps[side].IsAwake || ReadyOf(side) < m_rules.Allies.Ready || GetRelation(side, cLord) != Relation::kAlly || GetRelation(side, aArmy.Side) == Relation::kAlly || HasTruce(side, aArmy.Side))
            continue;
        // Nobody marches for somebody else without him saying so
        if (const auto cWay = WayTo(side, aArmy.To); !BattleSide::All()[side].Decides && cWay && *cWay <= m_rules.Allies.AlongWay)
            friends[side] = m_rules.Allies.Helps;
    }
    for (const auto& [side, count] : friends)
        defenders += count;
    const March::Outcome cEnds = Settle(cAttackers, m_rules.Money.Steps[m_treasury.IsOn() ? aArmy.Gear : 0].Strength * AttackFactor(aArmy.Side, aArmy.Mix), defenders, m_treasury.StrengthOf(cLord) * DefendFactor(cLord, MixAt(cLord, aArmy.To)));
    for (const auto& [side, count] : friends)
    {
        Spend(side, count * (1. - static_cast<double>(cEnds.DefendersLeft) / std::max(defenders, 1u)));
        m_news.push_back(std::to_string(count) + " " + CalledOf(side).People + " were there to help");
        BringCloser(side, cLord, kHelped);
    }
    ChangeFeelings(aArmy.Side, cLord, kAttacked);
    if (m_rules.WakesUp)
        Wake(cLord, aArmy.Side);
    m_news.push_back(std::string(NameOf(aArmy.To)) + (cEnds.HasFallen ? " has fallen to " : " has held against ") + BattleSide::All()[aArmy.Side].cpName + ", " + std::to_string(cEnds.AttackersLeft) + " attackers and " + std::to_string(cEnds.DefendersLeft) + " defenders left");
    Spend(cLord, cFighters - std::min(cFighters, cEnds.DefendersLeft), aArmy.To);
    if (!cEnds.HasFallen)
    {
        if (m_rules.Rulers.IsOn)
        {
            m_camps[aArmy.Side].SoreUntil = m_hours + m_rules.Rulers.SoreFor;
            Retreat(aArmy.Side, aArmy.To, aArmy.From, static_cast<uint32_t>(cAttackers * m_rules.Rulers.Flees));
        }
        return;
    }
    aArmy.Is = State::kLost;
    Burn(aArmy.To, aArmy.Side);
    GoHome(aArmy.Side, cEnds.AttackersLeft);
}

void War::Burn(size_t aPlace, uint8_t aBy) noexcept
{
    const uint8_t cLord = *LordOf(aPlace);
    Plunder(aPlace, cLord, aBy);
    m_captives.Fall(aPlace, aBy, [](uint8_t) { return true; }, [&](const Captives::Captive& acCaptive) { return HoursTo(aPlace, acCaptive.Home); });
    m_camps[cLord].IsStanding = false;
    if (!IsBeaten(cLord))
        return;
    m_treasury.Forget(cLord);
    m_news.push_back(std::string(BattleSide::All()[cLord].cpName) + " lost the last place, nobody trains there any more");
}

// ---- A battle nobody sees, step by step --------------------------------------------------------------------------------------

std::optional<War::Siege>& War::SiegeAt(size_t aPlace) noexcept
{
    static std::optional<Siege> s_none;
    if (City* pTown = TownAt(aPlace))
        return pTown->Fight;
    const auto cLord = LordOf(aPlace);
    return cLord ? m_camps[*cLord].Fight : (s_none.reset(), s_none);
}

// Those who are neither among the guards nor came out of a barracks: people who took up arms, whoever a player found, the watch of a camp
uint32_t War::NamelessAt(size_t aPlace) const noexcept
{
    if (const City* pTown = TownAt(aPlace))
        return GuardsOf(aPlace) - Count(std::floor(pTown->Guards)) - Count(std::floor(ReadyAt(aPlace))) + VolunteersOf(aPlace);
    const auto cLord = LordOf(aPlace);
    return cLord ? m_rules.Guards + m_camps[*cLord].Own : 0;
}

uint32_t War::CountDefenders(size_t aPlace) const noexcept
{
    const auto& siege = const_cast<War*>(this)->SiegeAt(aPlace);
    const uint32_t cNameless = NamelessAt(aPlace);
    const City* pTown = TownAt(aPlace);
    return cNameless - std::min(cNameless, siege ? siege->Nameless : 0) + Count(std::floor(ReadyAt(aPlace))) + (pTown ? Count(std::floor(pTown->Guards)) + GuestsOf(aPlace) : 0);
}

// Anybody can be the next one
void War::Fell(size_t aPlace, uint32_t aCount, std::optional<uint8_t> aSide) noexcept
{
    auto& siege = SiegeAt(aPlace);
    if (aSide)
    {
        const auto cMenOf = [&](const Army& acArmy) { return acArmy.To == aPlace && acArmy.Is == State::kSiege && acArmy.For == *aSide ? acArmy.Left.value_or(acArmy.Walk.GetAlive()) : 0u; };
        uint32_t all = 0;
        for (const Army& army : m_armies)
            all += cMenOf(army);
        for (; aCount && all; --aCount, --all)
        {
            uint32_t one = std::uniform_int_distribution<uint32_t>(0, all - 1)(m_random);
            for (Army& army : m_armies)
            {
                const uint32_t cMen = cMenOf(army);
                if (one < cMen)
                {
                    army.Left = cMen - 1;
                    break;
                }
                one -= cMen;
            }
        }
        return;
    }
    const auto posts = BattleMuster::All();
    for (uint32_t all = CountDefenders(aPlace); aCount && all; --aCount, --all)
    {
        uint32_t one = std::uniform_int_distribution<uint32_t>(0, all - 1)(m_random);
        const auto cIsOneOf = [&](uint32_t aMen) {
            if (one < aMen)
                return true;
            one -= aMen;
            return false;
        };
        bool isDown = false;
        for (size_t i = 0; i < posts.size() && !isDown; ++i)
        {
            if (posts[i].Hold == aPlace && cIsOneOf(Count(std::floor(m_posts[i].Ready))))
            {
                m_posts[i].Ready -= 1.;
                isDown = true;
            }
        }
        if (isDown)
            continue;
        if (City* pTown = TownAt(aPlace))
        {
            City& city = *pTown;
            if (cIsOneOf(Count(std::floor(city.Guards))))
            {
                city.Guards -= 1.;
                continue;
            }
            const auto it = std::find_if(city.Guests.begin(), city.Guests.end(), [&](const Guest& acGuest) { return cIsOneOf(acGuest.Count); });
            if (it != city.Guests.end())
            {
                --it->Count;
                continue;
            }
        }
        if (siege)
            ++siege->Nameless;
    }
}

void War::FightOn(size_t aPlace, double aSeconds) noexcept
{
    auto& siege = SiegeAt(aPlace);
    const bool cIsCity = aPlace < m_cities.size();
    const auto cIsHere = [&](const Army& acArmy) { return acArmy.To == aPlace && acArmy.Is == State::kSiege; };
    const auto cFirst = std::find_if(m_armies.begin(), m_armies.end(), cIsHere);
    if (cFirst == m_armies.end())
    {
        siege.reset();
        return;
    }
    if (!siege)
    {
        siege = Siege{};
        siege->IsLong = true;
        siege->Side = cFirst->For;
    }
    if (siege->IsOver)
        return;
    siege->Since += aSeconds;
    siege->How.Due += aSeconds;
    siege->HelpIn -= aSeconds;
    std::vector<Flagpole>& flags = PolesAt(aPlace);
    const auto cIsHelpNear = [&](uint8_t aSide) { return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aPlace && acArmy.Is == State::kMarch && acArmy.Why == Purpose::kAttack && (acArmy.For == aSide || GetRelation(acArmy.Side, aSide) == Relation::kAlly) && TimeOf(acArmy) < m_rules.Battles.Soon; }); };
    for (;;)
    {
        std::map<uint8_t, uint32_t> came;
        for (const Army& army : m_armies)
        {
            if (cIsHere(army))
                came[army.For] += army.Walk.GetAlive();
        }
        siege->Came = std::move(came);
        siege->Attackers = 0;
        for (const auto& [_, count] : siege->Came)
            siege->Attackers += count;
        siege->Defenders = siege->Down + CountDefenders(aPlace);
        if (siege->How.Due < Struggle::kStep || siege->IsOver)
            break;
        siege->How.Due -= Struggle::kStep;
        const auto forces = ForcesAt(aPlace);
        const auto cFell = siege->How.Step(m_rules.Battles, forces, flags, m_random);
        for (size_t i = 0; i < forces.size(); ++i)
        {
            Fell(aPlace, cFell[i], forces[i].IsHome ? std::nullopt : std::optional(forces[i].Side));
            siege->Down += forces[i].IsHome ? cFell[i] : 0;
            siege->Fallen += cFell[i];
        }
        // Whoever has too few left goes, the last ones when it's over
        uint32_t most = 0, stay = 0;
        std::vector<uint8_t> broken;
        for (const Struggle::Force& force : ForcesAt(aPlace))
        {
            if (force.IsHome)
                continue;
            if (Struggle::IsBroken(m_rules.Battles, force.Men, siege->Came[force.Side]) && !cIsHelpNear(force.Side))
            {
                broken.push_back(force.Side);
                continue;
            }
            ++stay;
            if (force.Men >= most)
            {
                most = force.Men;
                siege->Side = force.Side;
            }
        }
        if (!stay && !broken.empty())
        {
            siege->IsOver = true;
            siege->Side = broken.back();
            broken.pop_back();
        }
        const auto cWinner = Struggle::OwnerOf(flags);
        const bool cHasFallen = !siege->IsOver && cWinner && siege->Came.count(*cWinner);
        if (cHasFallen)
        {
            siege->IsOver = true;
            siege->Side = *cWinner;
            for (const auto& [side, _] : siege->Came)
            {
                if (side != *cWinner && std::find(broken.begin(), broken.end(), side) == broken.end())
                    broken.push_back(side);
            }
        }
        for (const uint8_t cSide : broken)
            PullOut(aPlace, cSide);
        siege->Ends = {cHasFallen, CountAttackers(aPlace), CountDefenders(aPlace)};
    }
    if (siege->IsOver && !cIsCity)
    {
        if (const Siege cSiege = *siege; TownAt(aPlace))
            Conclude(aPlace, cSiege.Side, cSiege.Ends.HasFallen, cSiege.Ends.AttackersLeft, cSiege.Ends.DefendersLeft);
        else
            EndAtCamp(aPlace);
        return;
    }
    // Somebody has pulled a barracks flag down by a twentieth, once in a battle
    const auto cOwns = HolderOf(aPlace);
    if (!siege->IsOver && !siege->IsAlarm && cOwns && std::any_of(flags.begin(), flags.end() - 1, [&](const Flagpole& acFlag) { return acFlag.Side != *cOwns || (acFlag.Raises != Flagpole::kNobody && acFlag.Raises != *cOwns && acFlag.Up >= 0.025); }))
    {
        siege->IsAlarm = true;
        Alarm(aPlace);
    }
    if (!siege->IsOver && siege->HelpIn <= 0.)
    {
        siege->HelpIn = m_rules.Posts.Asks;
        Reinforce(aPlace);
        Flank(aPlace);
    }
    for (auto& [_, ago] : siege->Flanked)
        ago += aSeconds;
}

std::vector<Struggle::Force> War::ForcesAt(size_t aPlace) const noexcept
{
    const auto cOwner = HolderOf(aPlace);
    std::vector<Struggle::Force> forces;
    if (!cOwner)
        return forces;
    forces.push_back({*cOwner, CountDefenders(aPlace), m_treasury.StrengthOf(*cOwner) * DefendFactor(*cOwner, MixAt(*cOwner, aPlace)), true});
    for (const Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege)
            continue;
        auto it = std::find_if(forces.begin() + 1, forces.end(), [&](const Struggle::Force& acForce) { return acForce.Side == army.For; });
        if (it == forces.end())
            it = forces.insert(forces.end(), {army.For, 0, 0., false});
        const uint32_t cMen = army.Left.value_or(army.Walk.GetAlive());
        const double cAll = it->Strength * it->Men + cMen * m_rules.Money.Steps[m_treasury.IsOn() ? army.Gear : 0].Strength * AttackFactor(army.Side, army.Mix);
        it->Men += cMen;
        it->Strength = it->Men ? cAll / it->Men : 1.;
    }
    return forces;
}

uint32_t War::CountFlags(size_t aPlace) const noexcept
{
    const auto posts = BattleMuster::All();
    uint32_t count = 0;
    for (size_t i = 0; i < posts.size(); ++i)
        count += posts[i].Hold == aPlace ? BarracksOf(i) : 0;
    // A village or farm has a flag on every spot that was found for one
    const BattleMuster* pVillage = aPlace >= BattleRoad::kVillages ? BattleMuster::At(aPlace) : nullptr;
    return std::max(std::max(count, 1u) + 1, pVillage ? static_cast<uint32_t>(pVillage->Poles.size()) : 0u);
}

std::vector<Flagpole>& War::PolesAt(size_t aPlace) noexcept
{
    m_flags.resize(BattleRoad::kPlaces);
    std::vector<Flagpole>& flags = m_flags[std::min<size_t>(aPlace, BattleRoad::kPlaces - 1)];
    const uint8_t cOwner = HolderOf(aPlace).value_or(Flagpole::kNobody);
    const uint32_t cCount = CountFlags(aPlace);
    while (flags.size() < cCount)
        flags.insert(flags.begin(), Flagpole{cOwner});
    while (flags.size() > cCount)
        flags.erase(flags.begin());
    // Between two battles it's theirs again
    if (!CountAttackers(aPlace))
        std::fill(flags.begin(), flags.end(), Flagpole{cOwner});
    return flags;
}

void War::PullOut(size_t aPlace, uint8_t aSide) noexcept
{
    struct Rest
    {
        uint8_t Side{};
        size_t From{};
        uint32_t Men{};
    };
    std::vector<Rest> rest;
    for (Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege || army.For != aSide)
            continue;
        rest.push_back({army.Side, army.From, Count(army.Left.value_or(army.Walk.GetAlive()) * m_rules.Battles.GetsAway)});
        army.Is = State::kHeld;
        army.Over = 0.;
        army.Walk.Stop();
        m_camps[army.Side].SoreUntil = m_hours + m_rules.Rulers.SoreFor;
        if (const auto it = m_deals.find(army.Deal); it != m_deals.end() && it->second.Is == Deal::Step::kMarches)
            EndDeal(it->second, Deal::Step::kLost, "somebody else was stronger");
    }
    for (const Rest& one : rest)
        Retreat(one.Side, aPlace, one.From, one.Men);
    m_news.push_back(std::string("the ") + MenOf(aSide) + " give up " + NameOf(aPlace) + ", others go on fighting for it");
}

void War::Reinforce(size_t aPlace) noexcept
{
    const auto cOwner = HolderOf(aPlace);
    if (!cOwner || !m_rules.Posts.IsOn)
        return;
    const auto forces = ForcesAt(aPlace);
    for (const Struggle::Force& force : forces)
    {
        double others = 0.;
        for (const Struggle::Force& other : forces)
            others += other.Side == force.Side ? 0. : other.Men * other.Strength;
        const Purpose cWhy = force.IsHome ? Purpose::kHelp : Purpose::kAttack;
        uint32_t comes = 0;
        for (const Army& army : m_armies)
            comes += army.To == aPlace && army.Is == State::kMarch && army.Why == cWhy && (force.IsHome || army.For == force.Side) ? army.Walk.GetAlive() : 0;
        // Those who win anyway stay where they are
        if ((force.Men + comes) * force.Strength > others * m_rules.Posts.EnoughHelp)
            continue;
        std::vector<std::pair<double, size_t>> ways;
        for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
        {
            const auto cHolder = HolderOf(from);
            const BattleRoad* pRoad = from != aPlace && cHolder ? BattleRoad::Of(from, aPlace) : nullptr;
            if (!pRoad || IsFar(from, aPlace) || ReadyAt(from) < m_rules.Posts.HelpFewest || IsThreatened(from) || BattleSide::All()[*cHolder].Decides)
                continue;
            const bool cIsFor = *cHolder == force.Side || (GetRelation(*cHolder, force.Side) == Relation::kAlly && m_camps[*cHolder].IsAwake && std::none_of(forces.begin(), forces.end(), [&](const Struggle::Force& acForce) { return acForce.Side == *cHolder || (acForce.Side != force.Side && GetRelation(acForce.Side, *cHolder) == Relation::kAlly); }));
            if (const double cWay = pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.); cIsFor && cWay <= m_rules.Posts.HelpWay)
                ways.push_back({cWay, from});
        }
        std::sort(ways.begin(), ways.end());
        for (const auto& [_, from] : ways)
        {
            if ((force.Men + comes) * force.Strength > others * m_rules.Posts.EnoughHelp)
                break;
            const uint8_t cSide = *HolderOf(from);
            const uint32_t cMen = Count(std::floor(ReadyAt(from) * m_rules.Posts.HelpSends));
            Army* pArmy = cMen >= kFewest ? Send(cSide, cWhy, from, aPlace, cMen, force.IsHome) : nullptr;
            if (!pArmy)
                continue;
            pArmy->For = force.IsHome ? cSide : force.Side;
            pArmy->IsMet = true; // the city has other things to do than to go and meet them
            Spend(cSide, cMen, from);
            m_setOffs.push_back({from, aPlace, cSide, pArmy->Id, cMen});
            comes += cMen;
            m_news.push_back(std::to_string(cMen) + " " + MenOf(cSide) + " hurry from " + NameOf(from) + " to the battle for " + NameOf(aPlace));
        }
    }
}

uint32_t War::ExtrasAt(size_t aPost) const noexcept
{
    const size_t cPlace = BattleMuster::All()[aPost].Hold;
    const City* pTown = TownAt(cPlace);
    return pTown ? Count(std::floor(pTown->Guards)) + GuestsOf(cPlace) : 0;
}

void War::LoseAt(size_t aPost, uint32_t aCount) noexcept
{
    double left = aCount;
    const double cReady = std::min(left, std::floor(m_posts[aPost].Ready));
    m_posts[aPost].Ready -= cReady;
    left -= cReady;
    City* pTown = TownAt(BattleMuster::All()[aPost].Hold);
    if (!pTown)
        return;
    for (Guest& guest : pTown->Guests)
    {
        const uint32_t cOfThem = std::min(guest.Count, static_cast<uint32_t>(left));
        guest.Count -= cOfThem;
        left -= cOfThem;
    }
    std::erase_if(pTown->Guests, [](const Guest& acGuest) { return acGuest.Count == 0; });
    pTown->Guards = std::max(0., pTown->Guards - left);
}

void War::TakeOnTheWay() noexcept
{
    for (Army& army : m_armies)
    {
        const BattleSide& side = BattleSide::All()[army.Side];
        if (army.Is != State::kMarch || army.Waits > 0. || army.Why == Purpose::kHelp || army.IsFriend || army.Deal || army.Hunts || army.Then < BattleRoad::kPlaces || side.IsPeaceful || side.Decides ||
            army.Walk.GetAlive() < m_rules.Posts.BandFewest || (army.Why == Purpose::kHome && m_camps[army.Side].Rests > 0.))
            continue;
        const uint32_t cMen = army.Walk.GetAlive();
        const auto cHead = army.Walk.Head();
        if (!cHead)
            continue;
        // The places their road comes by, one after the other
        for (const Settlement::Node& node : Settlement::Along(army.Walk.GetRoad()))
        {
            const size_t cPlace = node.Place;
            const BattleMuster* pPost = cPlace != army.To && cPlace != army.From && TownAt(cPlace) ? PostAt(cPlace) : nullptr;
            if (!pPost || Flat(pPost->Middle, cHead->X, cHead->Y) > kPassing)
                continue;
            const City& town = *TownAt(cPlace);
            const auto cClosest = army.Walk.GetRoad().At(node.Way);
            if (GetRelation(army.Side, town.Owner) == Relation::kNeutral && Flat(pPost->Middle, cClosest.X, cClosest.Y) > kThroughIt)
                continue;
            if (cPlace >= m_cities.size() && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == cPlace && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }))
                continue;
            if (town.Owner == army.For || town.Owner == army.Side || town.Quiet > 0. || !IsAttackable(cPlace) || GetRelation(army.Side, town.Owner) == Relation::kAlly || HasTruce(army.Side, town.Owner) || HasTruce(army.For, town.Owner))
                continue;
            // Behind walls they want more than stand inside, a village they overrun
            if (cMen < DefendersAt(cPlace) * (cPlace < m_cities.size() ? 1.2 : 0.5))
                continue;
            size_t from = army.From;
            const BattleRoad* pRoad = RoadBy(*cHead, army.From, cPlace, kRoadOff, from);
            if (!pRoad)
                continue;
            m_news.push_back(std::to_string(cMen) + " " + MenOf(army.Side) + " on the way to " + NameOf(army.To) + " come by " + NameOf(cPlace) + " and turn on it");
            army.Then = army.To;
            army.ThenWhy = army.Why;
            army.Trail.push_back(cPlace);
            army.To = cPlace;
            army.From = from;
            army.Why = Purpose::kAttack;
            army.IsMet = true;
            army.Told.clear();
            army.Walk.Turn(*pRoad);
            break;
        }
    }
}

void War::TellByCourier(double aSeconds) noexcept
{
    const double cPace = std::max(m_rules.Road.Pace, 1.);
    for (const size_t cTown : Towns())
    {
        const uint8_t cOwner = TownAt(cTown)->Owner;
        const BattleMuster* pPost = PostAt(cTown);
        if (!pPost || BattleSide::All()[cOwner].Decides || std::none_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) {
                return acArmy.To == cTown && acArmy.Why == Purpose::kAttack && acArmy.For != cOwner && (acArmy.Is == State::kSiege || (acArmy.Is == State::kMarch && acArmy.Waits <= 0. && TimeOf(acArmy) < m_rules.Posts.SeenAt));
            }))
            continue;
        for (const Army& army : m_armies)
        {
            if (army.Side != cOwner || army.Is != State::kMarch || army.Why != Purpose::kAttack || army.IsFriend || army.Deal || army.To == cTown || m_hasCourier.count({army.Id, cTown}))
                continue;
            const auto cHead = army.Walk.Head();
            const float cAway = cHead ? Flat(pPost->Middle, cHead->X, cHead->Y) : 0.f;
            if (!cHead || cAway > MapThird())
                continue;
            m_hasCourier.emplace(army.Id, cTown);
            m_couriers.push_back({army.Id, cTown, cAway / (3. * cPace)}); // he rides
        }
    }
    std::erase_if(m_couriers, [&](Courier& aCourier) {
        if ((aCourier.In -= aSeconds) > 0.)
            return false;
        const auto it = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Id == aCourier.Army; });
        if (it == m_armies.end() || it->Is != State::kMarch || it->Why != Purpose::kAttack || !IsThreatened(aCourier.Town) || TownAt(aCourier.Town)->Owner != it->Side)
            return true;
        const auto cHead = it->Walk.Head();
        size_t from = it->From;
        const BattleRoad* pRoad = cHead ? RoadBy(*cHead, it->From, aCourier.Town, kRoadBack, from) : nullptr;
        if (!pRoad)
            return true;
        m_news.push_back("a courier reaches " + std::to_string(it->Walk.GetAlive()) + " " + MenOf(it->Side) + " on the way to " + NameOf(it->To) + ", they turn back to defend " + NameOf(aCourier.Town));
        it->Why = Purpose::kHelp;
        it->To = aCourier.Town;
        it->From = from;
        it->Then = BattleRoad::kPlaces;
        it->IsMet = true;
        it->Told.clear();
        it->Walk.Turn(*pRoad);
        it->Walk.Hurry(1.5f);
        return true;
    });
}

void War::CallForHelp() noexcept
{
    for (const size_t cTown : Towns())
    {
        uint32_t comes = 0;
        for (const Army& army : m_armies)
        {
            if (army.To == cTown && army.Why == Purpose::kAttack && (army.Is == State::kSiege || (army.Is == State::kMarch && army.Waits <= 0. && TimeOf(army) < m_rules.Posts.SeenAt)))
                comes += army.Walk.GetAlive();
        }
        if (!comes)
        {
            m_hasCalled.erase(cTown);
            continue;
        }
        const uint8_t cOwner = TownAt(cTown)->Owner;
        const uint32_t cStand = DefendersAt(cTown);
        if (comes <= cStand || m_hasCalled.count(cTown) || BattleSide::All()[cOwner].Decides)
            continue;
        // The closest place of their own that has somebody to send
        size_t from = BattleRoad::kPlaces;
        double best = 1e18;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            const BattleRoad* pRoad = i != cTown && HolderOf(i) == cOwner && !IsFar(i, cTown) ? BattleRoad::Of(i, cTown) : nullptr;
            if (pRoad && pRoad->GetLength() < best && ReadyAt(i) >= kFewest * 2 && !IsThreatened(i) && !IsStormed(i))
            {
                best = pRoad->GetLength();
                from = i;
            }
        }
        if (from >= BattleRoad::kPlaces)
            continue;
        const uint32_t cMen = std::min(Count(std::floor(ReadyAt(from) * m_rules.Posts.HelpSends)), comes - cStand + 10);
        Army* pArmy = cMen >= kFewest ? Send(cOwner, Purpose::kHelp, from, cTown, cMen, true) : nullptr;
        if (!pArmy)
            continue;
        pArmy->IsMet = true;
        pArmy->Walk.Hurry(2.f);
        Spend(cOwner, cMen, from);
        m_setOffs.push_back({from, cTown, cOwner, pArmy->Id, cMen});
        m_hasCalled.insert(cTown);
        m_news.push_back(std::string("the captain at ") + NameOf(cTown) + " sends a guard to " + NameOf(from) + " for help, " + std::to_string(cMen) + " " + MenOf(cOwner) + " set out");
    }
}

void War::Alarm(size_t aPlace) noexcept
{
    const auto cOwner = HolderOf(aPlace);
    if (!cOwner || !m_rules.Posts.IsOn || BattleSide::All()[*cOwner].Decides)
        return;
    uint32_t all = 0;
    size_t places = 0;
    for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
    {
        const BattleRoad* pRoad = from != aPlace && HolderOf(from) == cOwner ? BattleRoad::Of(from, aPlace) : nullptr;
        const uint32_t cMen = Count(std::floor(ReadyAt(from) * (1. - m_rules.Posts.AlarmStays)));
        if (!pRoad || IsFar(from, aPlace) || cMen < kFewest || IsStormed(from) || IsThreatened(from) || IsHeld(from) || pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) > m_rules.Posts.AlarmWay)
            continue;
        Army* pArmy = Send(*cOwner, Purpose::kHelp, from, aPlace, cMen, true);
        if (!pArmy)
            continue;
        pArmy->IsMet = true;
        pArmy->Walk.Hurry(2.f);
        Spend(*cOwner, cMen, from);
        m_setOffs.push_back({from, aPlace, *cOwner, pArmy->Id, cMen});
        all += cMen;
        ++places;
    }
    if (all)
        m_news.push_back(std::string("a barracks of ") + BattleSide::All()[*cOwner].cpName + " at " + NameOf(aPlace) + " is under attack, " + std::to_string(all) + " " + MenOf(*cOwner) + " run there from " + std::to_string(places) + (places == 1 ? " place" : " places"));
}

void War::Flank(size_t aPlace) noexcept
{
    auto& siege = SiegeAt(aPlace);
    if (!siege || siege->Came.size() < 2 || !m_rules.Posts.IsOn)
        return;
    for (const auto& [side, _] : siege->Came)
    {
        const auto cLast = siege->Flanked.find(side);
        if ((cLast != siege->Flanked.end() && cLast->second < 600.) || BattleSide::All()[side].Decides || RaidsOf(side) >= m_rules.Posts.Raids)
            continue;
        // The strongest of the others, and whether enough are left there to hold the own line
        const auto cForces = ForcesAt(aPlace);
        const auto cMine = std::find_if(cForces.begin(), cForces.end(), [&](const Struggle::Force& acForce) { return acForce.Side == side; });
        const Struggle::Force* pRival = nullptr;
        for (const Struggle::Force& force : cForces)
            pRival = force.Side != side && (!pRival || force.Men > pRival->Men) ? &force : pRival;
        if (cMine == cForces.end() || !pRival || cMine->Men < 0.7 * pRival->Men)
            continue;
        const uint8_t cRival = pRival->Side;
        // From wherever enough of them can go and enough stay to hold their own line
        double best = 0.;
        std::pair<size_t, size_t> way;
        for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
        {
            const double cGoes = HolderOf(from) == side && !IsThreatened(from) && !IsHeld(from) ? std::floor(ReadyAt(from) * (1. - m_rules.Posts.Stays)) : 0.;
            for (size_t to = 0; cGoes >= m_rules.Posts.Enough && to < BattleRoad::kPlaces; ++to)
            {
                const auto cHolder = HolderOf(to);
                const BattleRoad* pRoad = to != aPlace && to != from && cHolder && *cHolder == cRival ? BattleRoad::Of(from, to) : nullptr;
                if (!pRoad || SiegeAt(to) || HasTruce(side, *cHolder) || pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) > 2700.)
                    continue;
                const double cChance = cGoes * m_treasury.StrengthOf(side) / std::max(1., CountDefenders(to) * m_treasury.StrengthOf(*cHolder));
                const double cWorth = cChance / (1. + pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) / 1800.);
                if (cChance >= m_rules.Posts.FlankAt && cWorth > best)
                {
                    best = cWorth;
                    way = {from, to};
                }
            }
        }
        if (best <= 0.)
            continue;
        siege->Flanked[side] = 0.;
        const auto [from, to] = way;
        const uint32_t cMen = Count(std::floor(ReadyAt(from) * (1. - m_rules.Posts.Stays)));
        const uint8_t cOther = *HolderOf(to);
        if (const Army* pArmy = Send(side, Purpose::kAttack, from, to, cMen, false))
        {
            Spend(side, cMen, from);
            m_setOffs.push_back({from, to, side, pArmy->Id, cMen});
            m_news.push_back(std::string("the ") + MenOf(side) + " and the " + MenOf(cOther) + " both want " + NameOf(aPlace) + ", so " + std::to_string(cMen) + " " + MenOf(side) + " go around them to " + NameOf(to));
        }
    }
}

void War::EndAtCamp(size_t aPlace) noexcept
{
    const uint8_t cLord = *LordOf(aPlace);
    const Siege cSiege = *std::exchange(m_camps[cLord].Fight, std::nullopt);
    m_news.push_back(std::string(NameOf(aPlace)) + (cSiege.Ends.HasFallen ? " has fallen to " : " has held against ") + BattleSide::All()[cSiege.Side].cpName + ", " + std::to_string(cSiege.Ends.AttackersLeft) + " attackers and " + std::to_string(cSiege.Ends.DefendersLeft) + " defenders left");
    if (cSiege.Ends.HasFallen)
        Burn(aPlace, cSiege.Side);
    m_treasury.Of(cSiege.Ends.HasFallen ? cSiege.Side : cLord).Chest += m_treasury.IsOn() ? cSiege.Fallen * m_rules.Battles.Arms : 0.;
    for (Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege)
            continue;
        const uint32_t cLeft = army.Left.value_or(army.Walk.GetAlive());
        const uint8_t cSide = army.Side;
        const size_t cFrom = army.From;
        army.Is = cSiege.Ends.HasFallen ? State::kLost : State::kHeld;
        army.Over = 0.;
        army.Walk.Stop();
        if (cSiege.Ends.HasFallen)
            GoHome(cSide, cLeft);
        else
        {
            m_camps[cSide].SoreUntil = m_hours + m_rules.Rulers.SoreFor;
            Retreat(cSide, aPlace, cFrom, static_cast<uint32_t>(cLeft * m_rules.Battles.GetsAway));
        }
    }
}

uint32_t War::CountAttackers(size_t aCity) const noexcept
{
    uint32_t count = 0;
    for (const Army& army : m_armies)
        count += army.To == aCity && army.Is == State::kSiege ? army.Left.value_or(army.Walk.GetAlive()) : 0;
    return count;
}

void War::SetLeft(size_t aCity, uint32_t aAttackers) noexcept
{
    uint32_t all = 0;
    for (const Army& army : m_armies)
        all += army.To == aCity && army.Is == State::kSiege ? army.Walk.GetAlive() : 0;
    for (Army& army : m_armies)
    {
        if (army.To != aCity || army.Is != State::kSiege)
            continue;
        const uint32_t cCame = army.Walk.GetAlive();
        army.Left = std::min({cCame, aAttackers, Count(std::ceil(static_cast<double>(aAttackers) * cCame / std::max(1u, all)))});
        aAttackers -= *army.Left;
        all -= cCame;
    }
}

void War::Resume(size_t aCity, uint32_t aAttackers, uint32_t aDefenders) noexcept
{
    SetLeft(aCity, aAttackers);
    const auto cArmy = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aCity && acArmy.Is == State::kSiege; });
    if (cArmy == m_armies.end())
        return;
    if (!m_rules.Battles.IsOn)
    {
        m_cities[aCity].Fight = Siege{cArmy->Side, 0., CountAttackers(aCity), aDefenders, Decide(aCity, aAttackers, aDefenders)};
        return;
    }
    // Whoever fell in front of somebody is missing now
    FightOn(aCity, 0.);
    const uint32_t cStand = CountDefenders(aCity), cFell = cStand - std::min(cStand, aDefenders);
    Fell(aCity, cFell, std::nullopt);
    TownAt(aCity)->Fight->Down += cFell;
}

void War::Fight(size_t aCity, double aSeconds, double aLasts) noexcept
{
    City& city = m_cities[aCity];
    if (m_rules.Battles.IsOn)
    {
        FightOn(aCity, aSeconds);
        return;
    }
    const auto cArmy = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aCity && acArmy.Is == State::kSiege; });
    if (cArmy == m_armies.end())
    {
        city.Fight.reset();
        return;
    }
    // Whoever comes later, on either side, changes how it can end
    const uint32_t cAttackers = CountAttackers(aCity), cDefenders = GuardsOf(aCity) + GuestsOf(aCity) + VolunteersOf(aCity);
    if (!city.Fight)
        city.Fight = Siege{cArmy->Side, 0., cAttackers, cDefenders, Decide(aCity, cAttackers, cDefenders)};
    else if (city.Fight->Attackers != cAttackers)
    {
        const auto [attackers, defenders] = CountLeft(aCity, aLasts);
        const uint32_t cMore = cAttackers - std::min(cAttackers, city.Fight->Attackers);
        *city.Fight = Siege{cArmy->Side, 0., cAttackers, defenders, Decide(aCity, attackers + cMore, defenders)};
        city.Fight->Ends.AttackersLeft = std::min(city.Fight->Ends.AttackersLeft, cAttackers);
    }
    city.Fight->Since += aSeconds;
    city.Fight->IsOver = city.Fight->Since >= aLasts;
}

std::vector<War::Party> War::PartiesAt(size_t aCity, const std::function<bool(const Army&)>& acIsKnown, double aLasts) const noexcept
{
    std::vector<Party> attack, joined, helps;
    const auto cAdd = [](std::vector<Party>& aTo, const Party& acParty) {
        const auto it = std::find_if(aTo.begin(), aTo.end(), [&](const Party& acOther) { return acOther.Side == acParty.Side && acOther.Seconds <= 0. && acParty.Seconds <= 0.; });
        if (it == aTo.end())
        {
            aTo.push_back(acParty);
            return;
        }
        it->Soldiers += acParty.Soldiers;
        it->Sent += acParty.Sent;
    };
    const City& city = *TownAt(aCity);
    const auto cLeft = CountLeft(aCity, aLasts);
    const uint32_t cCame = CountAttackers(aCity);
    const auto cScaled = [](uint32_t aCount, uint32_t aLeft, uint32_t aOf) { return aOf ? static_cast<uint32_t>(std::lround(static_cast<double>(aCount) * std::min(aLeft, aOf) / aOf)) : aCount; };
    bool isFight = city.Fight.has_value();
    for (const Army& army : m_armies)
    {
        if (army.To != aCity || army.Is > State::kSiege || army.Why == Purpose::kHome || !acIsKnown(army))
            continue;
        const uint32_t cMen = army.Left.value_or(army.Walk.GetAlive());
        const bool cIsThere = army.Is == State::kSiege;
        cAdd(army.Why == Purpose::kHelp ? helps : army.Side == army.For ? attack : joined, {army.Side, army.Why == Purpose::kAttack, cIsThere && isFight ? cScaled(cMen, cLeft.first, cCame) : cMen, army.Sent, cIsThere ? 0. : std::max(TimeOf(army), 1.)});
    }
    // Whoever came for themselves and with somebody else too
    std::erase_if(joined, [&](const Party& acParty) {
        const auto it = std::find_if(attack.begin(), attack.end(), [&](const Party& acOther) { return acOther.Side == acParty.Side && acOther.Seconds <= 0. && acParty.Seconds <= 0.; });
        if (it == attack.end())
            return false;
        it->Soldiers += acParty.Soldiers;
        it->Sent += acParty.Sent;
        return true;
    });
    const auto cSooner = [](const Party& acA, const Party& acB) { return acA.Seconds < acB.Seconds; };
    std::stable_sort(attack.begin(), attack.end(), cSooner);
    std::stable_sort(joined.begin(), joined.end(), cSooner);
    std::stable_sort(helps.begin(), helps.end(), cSooner);
    const uint32_t cOwn = GuardsOf(aCity) + VolunteersOf(aCity), cAll = cOwn + GuestsOf(aCity);
    std::vector<Party> all = std::move(attack);
    all.insert(all.end(), joined.begin(), joined.end());
    const size_t cOwner = all.size();
    all.push_back({city.Owner, false, isFight ? cScaled(cOwn, cLeft.second, cAll) : cOwn, isFight ? (city.Fight->IsLong ? std::max(cOwn, city.Fight->Defenders - std::min(city.Fight->Defenders, GuestsOf(aCity))) : cOwn) : 0, 0.});
    std::vector<Party> guests;
    for (const Guest& guest : city.Guests)
    {
        const Party cGuest{guest.Side, false, isFight ? cScaled(guest.Count, cLeft.second, cAll) : guest.Count, guest.Count, 0.};
        if (guest.Side != city.Owner)
            cAdd(guests, cGuest);
        else // their own people who came to help
        {
            all[cOwner].Soldiers += cGuest.Soldiers;
            all[cOwner].Sent += isFight ? cGuest.Sent : 0;
        }
    }
    all.insert(all.end(), guests.begin(), guests.end());
    all.insert(all.end(), helps.begin(), helps.end());
    return all;
}

std::pair<uint32_t, uint32_t> War::CountLeft(size_t aCity, double aLasts) const noexcept
{
    const auto& fight = TownAt(aCity)->Fight;
    if (fight && fight->IsLong)
        return {CountAttackers(aCity), CountDefenders(aCity)};
    if (!fight)
        return {CountAttackers(aCity), GuardsOf(aCity) + GuestsOf(aCity) + VolunteersOf(aCity)};
    const double cPart = std::clamp(fight->Since / std::max(aLasts, 1.), 0., 1.);
    const auto cLeft = [&](uint32_t aFrom, uint32_t aTo) { return aFrom - static_cast<uint32_t>((aFrom - std::min(aFrom, aTo)) * cPart); };
    return {cLeft(fight->Attackers, fight->Ends.AttackersLeft), cLeft(fight->Defenders, fight->Ends.DefendersLeft)};
}

void War::Conclude(size_t aCity, uint8_t aSide, bool aHasFallen, uint32_t aAttackersLeft, uint32_t aDefendersLeft) noexcept
{
    City& city = *TownAt(aCity);
    const uint8_t cBefore = city.Owner;
    const uint32_t cDefenders = std::max(1u, GuardsOf(aCity) + GuestsOf(aCity) + VolunteersOf(aCity));
    uint8_t winner = aSide;
    const bool cNobodySaw = city.Fight.has_value(), cWasLong = cNobodySaw && city.Fight->IsLong;
    const uint32_t cFell = cWasLong ? city.Fight->Fallen : 0;
    std::map<uint8_t, double> away; // of the defenders, when they lose it
    if (cWasLong && aHasFallen)
    {
        away[cBefore] += (std::floor(ReadyAt(aCity)) + std::floor(city.Guards)) * m_rules.Battles.GetsAway;
        for (const Guest& guest : city.Guests)
            away[guest.Side] += guest.Count * m_rules.Battles.GetsAway;
    }
    if (m_rules.Battles.IsOn)
        city.Quiet = m_rules.Battles.Quiet;
    struct Runs
    {
        uint8_t Side{};
        size_t To{};
        uint32_t Came{};
    };
    std::vector<Runs> beaten;
    std::vector<Army*> onward;
    std::set<uint8_t> attackers, defenders{cBefore};
    std::map<uint8_t, double> stormed; // how many of each side
    double all = 0.;
    for (const Guest& guest : city.Guests)
        defenders.insert(guest.Side);
    for (Army& army : m_armies)
    {
        if (army.To != aCity || army.Is != State::kSiege)
            continue;
        attackers.insert(army.Side);
        m_camps[army.For].Rests = kRests;
        stormed[army.Side] += army.Left.value_or(army.Walk.GetAlive());
        all += army.Left.value_or(army.Walk.GetAlive());
        if (army.Side == aSide || army.For == aSide)
            winner = army.For;
        beaten.push_back({army.Side, army.From, army.Walk.GetAlive()});
        army.Is = aHasFallen ? State::kLost : State::kHeld;
        army.Over = 0.;
        if (aHasFallen && (army.Side == aSide || army.For == aSide))
            army.Took.push_back(aCity);
        if (aHasFallen && army.Then < BattleRoad::kPlaces && (army.Side == aSide || army.For == aSide))
            onward.push_back(&army);
        else
            army.Walk.Stop();
    }
    // Whoever stood next to each other thinks better of the other one
    for (const std::set<uint8_t>& together : {attackers, defenders})
    {
        for (auto one = together.begin(); one != together.end(); ++one)
        {
            for (auto other = std::next(one); other != together.end(); ++other)
            {
                Bond& bond = BondOf(*one, *other);
                if (m_hours - bond.FoughtAt < kAgain)
                    continue;
                bond.FoughtAt = m_hours;
                ChangeFeelings(*one, *other, kFoughtTogether);
            }
        }
    }
    city.Fight.reset();
    m_news.push_back(std::string(NameOf(aCity)) + (aHasFallen ? " has fallen, " : " has held, ") + std::to_string(aAttackersLeft) + " attackers and " + std::to_string(aDefendersLeft) + " defenders left");
    // What's left of everybody who stood there. The other fighters of that side were in its other cities
    const double cPart = aHasFallen ? 0. : cWasLong ? 1. : std::clamp(static_cast<double>(aDefendersLeft) / cDefenders, 0., 1.);
    const double cWere = std::floor(ReadyAt(aCity));
    if (m_rules.Posts.IsOn)
        Spend(cBefore, std::round(cWere * (1. - cPart)), aCity);
    else
        m_camps[cBefore].Fighters -= cWere * (1. - cPart);
    for (auto& [_, deal] : m_deals)
    {
        if (deal.Is == Deal::Step::kMarches && deal.City == aCity)
            EndDeal(deal, aHasFallen == (deal.Why == Purpose::kAttack) ? Deal::Step::kWon : Deal::Step::kLost);
    }
    // Everybody who isn't needed there goes home again
    const auto cLeftOf = [&](uint8_t aOf) { return all > 0. ? aAttackersLeft * stormed[aOf] / all : aOf == aSide ? static_cast<double>(aAttackersLeft) : 0.; };
    if (aHasFallen)
    {
        const auto cAlong = std::find_if(attackers.begin(), attackers.end(), [&](uint8_t aOther) { return aOther != winner && attackers.count(winner); });
        Plunder(aCity, cBefore, winner, cAlong != attackers.end() ? std::optional(*cAlong) : std::nullopt);
        SetOwner(aCity, winner);
        city.Warned = -1.;
        // Whoever had it done by somebody else sends guards of their own
        city.Guards = cLeftOf(winner) > 0. ? std::min<double>(MostGuards(aCity), std::floor(cLeftOf(winner))) : MostGuards(aCity);
        for (const auto& [side, men] : away)
        {
            if (!IsBeaten(side))
                GoHome(side, men);
        }
        if (cFell && m_treasury.IsOn())
            m_treasury.Of(winner).Chest += cFell * m_rules.Battles.Arms;
        city.Holds = kHolds;
        // Who only took it on the way leaves some there and goes on
        std::map<uint8_t, double> gone;
        for (Army* pArmy : onward)
        {
            const BattleRoad* pRoad = BattleRoad::Of(aCity, pArmy->Then);
            const double cSpare = cLeftOf(pArmy->Side) - gone[pArmy->Side] - (pArmy->Side == winner ? city.Guards : 0.);
            const uint32_t cMen = std::min(pArmy->Walk.GetAlive(), Count(std::max(0., std::floor(cSpare))));
            if (!pRoad || cMen < m_rules.Posts.BandFewest)
            {
                pArmy->Walk.Stop();
                continue;
            }
            pArmy->Walk.Keep(cMen);
            gone[pArmy->Side] += pArmy->Walk.GetAlive();
            pArmy->Is = State::kMarch;
            if (pArmy->Trail.empty() || pArmy->Trail.back() != aCity)
                pArmy->Trail.push_back(aCity);
            pArmy->From = aCity;
            pArmy->To = pArmy->Then;
            pArmy->Why = pArmy->ThenWhy;
            pArmy->Then = BattleRoad::kPlaces;
            pArmy->Left.reset();
            pArmy->Walk.Turn(*pRoad);
            m_news.push_back(std::to_string(pArmy->Walk.GetAlive()) + " " + MenOf(pArmy->Side) + " go on from " + NameOf(aCity) + " to " + NameOf(pArmy->To));
        }
        for (const uint8_t side : attackers)
            // Who fought goes home to their ruler, the guards who stay are fresh and its barracks train the next ones
            GoHome(side, std::max(0., (side == winner ? cLeftOf(side) - city.Guards : cLeftOf(side)) - gone[side]));
        return;
    }
    if (cFell && m_treasury.IsOn())
        m_treasury.Of(cBefore).Chest += cFell * m_rules.Battles.Arms;
    if (m_rules.Rulers.IsOn)
    {
        // The captain calls them back when it's lost. In front of players only those who are still alive
        for (const Runs& one : beaten)
        {
            m_camps[one.Side].SoreUntil = m_hours + m_rules.Rulers.SoreFor;
            const double cAlive = all > 0. ? aAttackersLeft * stormed[one.Side] / all : 0.;
            Retreat(one.Side, aCity, one.To, Count(cWasLong ? cAlive * m_rules.Battles.GetsAway : cNobodySaw ? std::max(cAlive, std::floor(one.Came * m_rules.Rulers.Flees)) : cAlive));
        }
    }
    // Two of three guards are down: whoever is locked up there and belongs to the attackers gets away
    if (cPart * 3. <= 1.)
    {
        std::vector<std::string> freed;
        for (const Captives::Captive& captive : m_captives.All())
        {
            if (captive.City == aCity && captive.How == Captives::State::kHeld && attackers.count(captive.Side))
                freed.push_back(captive.Key);
        }
        for (const std::string& key : freed)
            m_captives.Free(key, HoursTo(aCity, m_captives.Find(key)->Home));
        if (!freed.empty())
            m_news.push_back(std::to_string(freed.size()) + " captives broke out of " + NameOf(aCity));
    }
    city.Guards *= cPart;
    for (Guest& guest : city.Guests)
        guest.Count = Count(guest.Count * cPart);
    std::erase_if(city.Guests, [](const Guest& acGuest) { return acGuest.Count == 0; });
}

// ---- What is kept ----------------------------------------------------------------------------------------------------------

std::string War::Write() const noexcept
{
    const auto& sides = BattleSide::All();
    std::string text = "# hours: that have gone by, and when the last taxes were sent\n"
                       "# side: how many fighters it has trained, whether it trains any, whether its camp stands, for how many hours they had nobody to attack, which city somebody talked them into, how much faster it trains, how many more are in its armies and what part of them has the better armor\n"
                       "# post: how many wait outside of a city, a village or a camp\n"
                       "# relation: of two sides, from -100 to 100, what that makes them, and in hours when they last fought together, when one last helped the other, since when it's like that and until when they have a truce\n"
                       "# city: who owns it, its guards, who rules it and in how many hours somebody does. With barracks a village too\n"
                       "# army: its number, whose it is, what for, from where, to where, whether it's with the players, how many, how far they are, seconds until they leave, who gets the city, by which deal, how many captains they have, whether a lord, and which step of the gear they wear\n"
                       "# deal: its number, who fights, who gets the city, what for, which one, how many, how it is, until which hour, the army, whether they slept before, whether the player was there and has fought, and why not\n"
                       "# dealer: the number of a deal, and which player made it\n"
                       "hours " + Text(m_hours) + " " + Text(m_wagonsAt) + "\n";
    for (size_t i = 0; i < m_camps.size(); ++i)
        text += std::string("side ") + sides[i].cpKey + " " + Text(m_camps[i].Fighters) + " " + (m_camps[i].IsAwake ? "1 " : "0 ") + (m_camps[i].IsStanding ? "1 " : "0 ") + Text(m_camps[i].Idle) + " " + (m_camps[i].Goal ? WordOf(*m_camps[i].Goal) : "-") + " " + Text(m_camps[i].Speed) + " " + std::to_string(m_camps[i].Extra) + " " + Text(m_camps[i].Better) + "\n";
    for (const auto& [place, mix] : m_mix) // before the armies: they're made of it
    {
        text += "mix " + WordOf(place) + " " + sides[mix.first].cpKey;
        for (const uint8_t cOne : mix.second)
            text += " " + std::to_string(cOne);
        text += "\n";
    }
    for (size_t i = 0; i < m_posts.size(); ++i)
        text += m_posts[i].Ready > 0. ? std::string("post ") + BattleMuster::All()[i].cpName + " " + Text(m_posts[i].Ready) + "\n" : std::string();
    for (const auto& [pair, bond] : m_bonds)
        text += std::string("relation ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + Text(bond.Feelings) + " " + NameOf(bond.Is) + " " + Text(bond.FoughtAt) + " " + Text(bond.HelpedAt) + " " + Text(bond.Since) + " " + Text(bond.TruceUntil) + "\n";
    for (const size_t cPlace : Towns())
    {
        const City& city = *TownAt(cPlace);
        const std::string cName = WordOf(cPlace);
        text += "city " + cName + " " + sides[city.Owner].cpKey + " " + Text(city.Guards) + " " + (city.Ruler ? std::to_string(*city.Ruler) : std::string("-")) + " " + Text(city.RulerIn) + "\n";
        for (const Guest& guest : city.Guests)
            text += "guest " + cName + " " + sides[guest.Side].cpKey + " " + WordOf(guest.From) + " " + std::to_string(guest.Count) + "\n";
        if (city.Warned >= 0.)
            text += "warned " + cName + " " + Text(std::round(city.Warned)) + "\n";
        for (const auto& [key, fighter] : city.People)
            text += "fighter " + cName + " " + key + " " + fighter.Role + " " + fighter.Weapon + "\n";
    }
    for (uint8_t side = 0; side < m_camps.size() && m_rules.Rulers.IsOn; ++side)
    {
        const Camp& camp = m_camps[side];
        text += std::string("council ") + sides[side].cpKey + " " + Text(camp.WaitsSince.value_or(-1.)) + " " + Text(camp.LooksAt) + " " + Text(camp.RaidsAt) + " " + Text(camp.SoreUntil) + "\n";
        for (const auto& [place, report] : camp.Known)
        {
            if (m_hours - report.At < m_rules.Rulers.Old)
                text += std::string("report ") + sides[side].cpKey + " " + WordOf(place) + " " + Text(report.Men) + " " + Text(report.At) + "\n";
        }
    }
    text += "envoys " + Text(m_envoysAt) + "\n";
    for (const auto& [side, called] : m_names)
        text += std::string("called ") + sides[side].cpKey + " " + called.Name + "\npeople " + sides[side].cpKey + " " + called.People + "\n";
    for (const auto& [number, envoy] : m_envoys)
        text += "envoy " + std::to_string(number) + " " + sides[envoy.From].cpKey + " " + sides[envoy.To].cpKey + " " + NameOf(envoy.Wants) + " " + (envoy.Against ? sides[*envoy.Against].cpKey : "-") + " " + Text(envoy.Until) + "\n";
    for (const auto& [pair, at] : m_askedAt)
    {
        if (m_hours - at < m_rules.Allies.Week)
            text += std::string("asked ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + Text(at) + "\n";
    }
    for (const auto& [number, reply] : m_replies)
        text += "reply " + std::to_string(number) + (reply.IsYes ? " 1 " : " 0 ") + reply.Why + "\n";
    for (const auto& [who, value] : m_standings)
        text += std::string("standing ") + sides[who.first].cpKey + " " + std::to_string(value) + " " + who.second + "\n";
    for (const Arrest& arrest : m_arrests)
        text += std::string("arrest ") + sides[arrest.Side].cpKey + " " + std::to_string(arrest.Number) + " " + std::to_string(arrest.Heir) + " " + WordOf(arrest.City) + " " + Text(arrest.NextTry) + " " + arrest.Key + "\n";
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_camps[side].Own)
            text += std::string("own ") + sides[side].cpKey + " " + std::to_string(m_camps[side].Own) + "\n";
    }
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_camps[side].Target && m_camps[side].TargetUntil > m_hours)
            text += std::string("aims ") + sides[side].cpKey + " " + sides[*m_camps[side].Target].cpKey + " " + Text(m_camps[side].TargetUntil) + "\n";
    }
    for (const auto& [pair, at] : m_struck)
    {
        if (m_hours - at < m_rules.Allies.Week)
            text += std::string("struck ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + Text(at) + "\n";
    }
    for (const auto& [pair, bond] : m_bonds)
    {
        if (bond.Closer && m_hours - bond.CloserAt < m_rules.Allies.Week)
            text += std::string("closer ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + Text(bond.CloserAt) + " " + std::to_string(bond.Closer) + "\n";
    }
    for (const Exile& exile : m_exiles)
        text += std::string("exile ") + sides[exile.Side].cpKey + " " + std::to_string(exile.Number) + " " + NameOf(exile.City) + "\n";
    for (const Army& army : m_armies)
    {
        if (army.Is > State::kSiege || !army.Walk.IsOn() || army.Left == 0u)
            continue;
        text += "army " + std::to_string(army.Id) + " " + sides[army.Side].cpKey + " " + kPurposes[static_cast<size_t>(army.Why)] + " " + WordOf(army.From) + " " + WordOf(army.To) + " " + (army.IsFriend ? "1 " : "0 ") + std::to_string(army.Left.value_or(army.Walk.GetAlive())) + " " +
                Text(std::round(army.Walk.GetWay())) + " " + Text(std::round(army.Waits)) + " " + sides[army.For].cpKey + " " + std::to_string(army.Deal) + " " + std::to_string(army.Walk.CountCaptains()) + (army.Walk.HasLord() ? " 1 " : " 0 ") + std::to_string(army.Gear) + "\n";
        for (const std::string& told : army.Told)
            text += "told " + std::to_string(army.Id) + " " + told + "\n";
        if (army.Then < BattleRoad::kPlaces || !army.Trail.empty() || !army.Took.empty() || army.Start != army.From)
        {
            const auto cWord = [](size_t aPlace) { return aPlace < BattleRoad::kPlaces ? std::string(WordOf(aPlace)) : std::string("-"); };
            text += "trail " + std::to_string(army.Id) + " " + cWord(army.Start) + " " + cWord(army.Then) + " " + kPurposes[static_cast<size_t>(army.ThenWhy)] + " " + std::to_string(army.Trail.size());
            for (const size_t cPlace : army.Trail)
                text += " " + cWord(cPlace);
            for (const size_t cPlace : army.Took)
                text += " " + cWord(cPlace);
            text += "\n";
        }
    }
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_camps[side].Rests > 0.)
            text += std::string("resting ") + sides[side].cpKey + " " + Text(std::round(m_camps[side].Rests)) + "\n";
    }
    for (const auto& [number, order] : m_orders)
        text += "order " + std::to_string(number) + " " + std::to_string(order.Id) + " " + order.WhyNot + "\n";
    for (const auto& [place, missing] : m_leaderless)
        text += missing ? "leaderless " + WordOf(place) + " " + std::to_string(missing) + "\n" : std::string();
    for (const uint8_t cSide : m_played)
        text += std::string("played ") + sides[cSide].cpKey + "\n";
    for (const auto& [account, side] : m_commands)
        text += std::string("commander ") + sides[side].cpKey + " " + account + "\n";
    for (const auto& [place, side] : m_paused)
        text += "paused " + WordOf(place) + " " + sides[side].cpKey + "\n";
    for (const auto& [place, side] : m_held)
        text += "held " + WordOf(place) + " " + sides[side].cpKey + "\n";
    for (const auto& [place, side] : m_aiPaused)
        text += "aipaused " + WordOf(place) + " " + sides[side].cpKey + "\n";
    for (const auto& [place, side] : m_aiHeld)
        text += "aiheld " + WordOf(place) + " " + sides[side].cpKey + "\n";
    for (const auto& [number, deal] : m_deals)
        text += "deal " + std::to_string(number) + " " + sides[deal.Side].cpKey + " " + sides[deal.For].cpKey + " " + kPurposes[static_cast<size_t>(deal.Why)] + " " + NameOf(deal.City) + " " + std::to_string(deal.Soldiers) + " " + kSteps[static_cast<size_t>(deal.Is)] + " " + Text(deal.Until) + " " +
                std::to_string(deal.ArmyId) + (deal.WereAsleep ? " 1" : " 0") + (deal.WasThere ? " 1" : " 0") + (deal.HasFought ? " 1" : " 0") + (deal.WhyNot.empty() ? "" : " " + deal.WhyNot) + (deal.Player.empty() ? "" : "\ndealer " + std::to_string(number) + " " + deal.Player) + "\n";
    std::vector<std::string> keys, places;
    for (const BattleSide& side : sides)
        keys.push_back(side.cpKey);
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        places.push_back(WordOf(i));
    std::vector<std::string> towns(places.begin(), places.begin() + m_cities.size());
    towns.insert(towns.end(), places.begin() + BattleRoad::kVillages, places.end());
    text += m_treasury.Write(keys, towns);
    for (const auto& [side, left] : m_bandAt)
        text += std::string("band ") + keys[side] + " " + Text(left) + "\n";
    return text + m_captives.Write(keys, places);
}

void War::Read(const std::string& acText) noexcept
{
    const auto cSideOf = [](const std::string& acKey) { return static_cast<uint8_t>(BattleSide::Find(acKey)); };
    const auto cIsSide = [](const std::string& acKey) { return BattleSide::Find(acKey) < BattleSide::All().size(); };
    const auto cRest = [](const std::vector<std::string>& acWords, size_t aFrom) {
        std::string text;
        for (size_t i = aFrom; i < acWords.size(); ++i)
            text += (i > aFrom ? " " : "") + acWords[i];
        return text;
    };
    // Of a village that nobody wrote down: it's still with its city
    std::set<size_t> read;
    std::istringstream lines(acText);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::vector<std::string> word;
        for (std::string field; fields >> field;)
            word.push_back(field);
        if (word.size() < 2 || word[0][0] == '#')
            continue;
        const std::string& what = word[0];
        const size_t cPlace = FindPlace(word[1]);
        City* const pTown = cPlace < m_cities.size() ? &m_cities[cPlace] : cPlace >= BattleRoad::kVillages && cPlace < BattleRoad::kPlaces ? &m_villages[cPlace - BattleRoad::kVillages] : nullptr;
        if (what == "hours")
        {
            m_hours = std::max(0., Number(word[1]));
            m_wagonsAt = word.size() >= 3 ? Number(word[2]) : m_wagonsAt;
            m_captives.SetHours(m_hours);
        }
        else if (what == "envoys")
            m_envoysAt = Number(word[1]);
        else if (what == "council" && word.size() >= 6 && cIsSide(word[1]))
        {
            Camp& camp = m_camps[cSideOf(word[1])];
            camp.WaitsSince = Number(word[2]) >= 0. ? std::optional(Number(word[2])) : std::nullopt;
            camp.LooksAt = Number(word[3]);
            camp.RaidsAt = Number(word[4]);
            camp.SoreUntil = Number(word[5]);
        }
        else if (what == "report" && word.size() >= 5 && cIsSide(word[1]) && FindPlace(word[2]) < BattleRoad::kPlaces)
            m_camps[cSideOf(word[1])].Known[FindPlace(word[2])] = {std::max(0., Number(word[3])), Number(word[4])};
        else if ((what == "called" || what == "people") && word.size() >= 3 && cIsSide(word[1]))
        {
            const Called cBefore = CalledOf(cSideOf(word[1]));
            const std::string cText = cRest(word, 2);
            SetName(cSideOf(word[1]), what == "called" ? cText : cBefore.Name, what == "called" ? cBefore.People : cText);
            m_news.clear();
        }
        else if (what == "envoy" && word.size() >= 7 && cIsSide(word[2]) && cIsSide(word[3]) && word[2] != word[3])
            m_envoys[static_cast<uint32_t>(std::strtoul(word[1].c_str(), nullptr, 10))] = {cSideOf(word[2]), cSideOf(word[3]), word[4] == NameOf(Relation::kAlly) ? Relation::kAlly : Relation::kNeutral, cIsSide(word[5]) ? std::optional(cSideOf(word[5])) : std::nullopt, Number(word[6])};
        else if (what == "asked" && word.size() >= 4 && cIsSide(word[1]) && cIsSide(word[2]))
            m_askedAt[std::minmax(cSideOf(word[1]), cSideOf(word[2]))] = Number(word[3]);
        else if (what == "reply" && word.size() >= 3)
            m_replies[static_cast<uint32_t>(std::strtoul(word[1].c_str(), nullptr, 10))] = {word[2] == "1", cRest(word, 3)};
        else if (what == "standing" && word.size() >= 4 && cIsSide(word[1]))
            AddStanding(cSideOf(word[1]), cRest(word, 3), static_cast<int>(std::clamp(Number(word[2]), -100., 100.)));
        else if (what == "arrest" && word.size() >= 7 && cIsSide(word[1]) && BattleGround::Find(word[4]) < m_cities.size())
            m_arrests.push_back({cSideOf(word[1]), static_cast<uint8_t>(Count(Number(word[2]))), static_cast<uint8_t>(Count(Number(word[3]))), BattleGround::Find(word[4]), cRest(word, 6), Number(word[5])});
        else if (what == "own" && word.size() >= 3 && cIsSide(word[1]))
            SetOwn(cSideOf(word[1]), Count(Number(word[2])));
        else if (what == "aims" && word.size() >= 4 && cIsSide(word[1]) && cIsSide(word[2]))
        {
            m_camps[cSideOf(word[1])].Target = cSideOf(word[2]);
            m_camps[cSideOf(word[1])].TargetUntil = Number(word[3]);
        }
        else if (what == "struck" && word.size() >= 4 && cIsSide(word[1]) && cIsSide(word[2]))
            m_struck[{cSideOf(word[1]), cSideOf(word[2])}] = Number(word[3]);
        else if (what == "closer" && word.size() >= 5 && cIsSide(word[1]) && cIsSide(word[2]) && word[1] != word[2])
        {
            Bond& bond = BondOf(cSideOf(word[1]), cSideOf(word[2]));
            bond.CloserAt = Number(word[3]);
            bond.Closer = Count(Number(word[4]));
        }
        else if (what == "purse" || what == "till")
            m_treasury.Read(word, BattleSide::Find(word[1]), pTown ? TillOf(cPlace) : m_cities.size() + m_villages.size());
        else if (what == "band" && word.size() >= 3 && cIsSide(word[1]))
            m_bandAt[cSideOf(word[1])] = std::clamp(Number(word[2]), 0., 1000.);
        else if (what == "taken")
            m_captives.Remember(word[1], word.size() >= 3 ? std::optional(Number(word[2])) : std::nullopt);
        else if (what == "captive" && word.size() >= 10 && cIsSide(word[3]) && cIsSide(word[4]) && FindPlace(word[5]) < BattleRoad::kPlaces)
        {
            Captives::Captive captive;
            captive.Key = word[1];
            captive.Side = cSideOf(word[3]);
            captive.Holder = cSideOf(word[4]);
            captive.City = FindPlace(word[5]);
            captive.Home = FindPlace(word[6]);
            captive.Since = std::max(0., Number(word[7]));
            captive.Left = std::max(0., Number(word[9]));
            for (size_t i = 10; i < word.size(); ++i)
                captive.Player += (i > 10 ? " " : "") + word[i];
            m_captives.Add(std::move(captive), word[2], word[8]);
        }
        else if (what == "side" && word.size() >= 6 && cIsSide(word[1]))
        {
            Camp& camp = m_camps[cSideOf(word[1])];
            camp.Fighters = std::clamp(Number(word[2]), 0., 5000.);
            camp.IsAwake = word[3] == "1";
            camp.IsStanding = word[4] == "1";
            camp.Idle = std::max(0., Number(word[5]));
            if (const size_t cGoal = word.size() >= 7 ? FindPlace(word[6]) : static_cast<size_t>(BattleRoad::kPlaces); TownAt(cGoal))
                camp.Goal = cGoal;
            if (word.size() >= 10)
                SetMeans(cSideOf(word[1]), Number(word[7]), static_cast<int32_t>(std::clamp(Number(word[8]), -1000., 1000.)), Number(word[9]));
        }
        else if (what == "post" && word.size() >= 3)
        {
            const auto posts = BattleMuster::All();
            if (const auto it = std::find_if(posts.begin(), posts.end(), [&](const BattleMuster& acPost) { return word[1] == acPost.cpName; }); it != posts.end())
                m_posts[it - posts.begin()].Ready = std::clamp(std::round(Number(word[2])), 0., 5000.);
        }
        else if (what == "relation" && word.size() >= 7 && cIsSide(word[1]) && cIsSide(word[2]) && word[1] != word[2])
        {
            const auto it = std::find(std::begin(kRelations), std::end(kRelations), word[4]);
            if (it != std::end(kRelations))
                BondOf(cSideOf(word[1]), cSideOf(word[2])) = {std::clamp(Number(word[3]), -100., 100.), static_cast<Relation>(it - std::begin(kRelations)), Number(word[5]), Number(word[6]), word.size() >= 9 ? Number(word[7]) : 0., word.size() >= 9 ? Number(word[8]) : -1e9};
        }
        else if (what == "city" && pTown && word.size() >= 6 && cIsSide(word[2]))
        {
            City& city = *pTown;
            read.insert(cPlace);
            city.Owner = cSideOf(word[2]);
            city.Guards = std::clamp(Number(word[3]), 0., 5000.);
            if (word[4] != "-")
                city.Ruler = static_cast<uint8_t>(std::clamp(Number(word[4]), 0., 255.));
            city.RulerIn = Number(word[5]);
        }
        else if (what == "guest" && pTown && word.size() >= 5 && cIsSide(word[2]))
            pTown->Guests.push_back({cSideOf(word[2]), FindPlace(word[3]), Count(Number(word[4]))});
        else if (what == "warned" && pTown && word.size() >= 3)
            pTown->Warned = std::max(0., Number(word[2]));
        else if (what == "fighter" && pTown && word.size() >= 5)
            pTown->People[word[2]] = {word[3], word[4]};
        else if (what == "exile" && word.size() >= 4 && cIsSide(word[1]) && BattleGround::Find(word[3]) < m_cities.size())
            m_exiles.push_back({cSideOf(word[1]), static_cast<uint8_t>(std::clamp(Number(word[2]), 0., 255.)), BattleGround::Find(word[3])});
        else if (what == "mix" && word.size() >= 9 && cPlace < BattleRoad::kPlaces && cIsSide(word[2]))
        {
            auto& mix = m_mix[cPlace];
            mix.first = cSideOf(word[2]);
            for (size_t i = 0; i < mix.second.size(); ++i)
                mix.second[i] = static_cast<uint8_t>(std::clamp(Number(word[3 + i]), 0., 255.));
        }
        else if (what == "leaderless" && word.size() >= 3 && cPlace < BattleRoad::kPlaces)
            m_leaderless[cPlace] = static_cast<uint32_t>(std::clamp(Number(word[2]), 0., 250.));
        else if (what == "commander" && word.size() >= 3 && cIsSide(word[1]))
            m_commands[word[2]] = cSideOf(word[1]);
        else if (what == "played" && cIsSide(word[1]))
            m_played.insert(cSideOf(word[1]));
        else if ((what == "paused" || what == "held") && word.size() >= 3 && cPlace < BattleRoad::kPlaces && cIsSide(word[2]))
            (what == "paused" ? m_paused : m_held)[cPlace] = cSideOf(word[2]);
        else if ((what == "aipaused" || what == "aiheld") && word.size() >= 3 && cPlace < BattleRoad::kPlaces && cIsSide(word[2]))
            (what == "aipaused" ? m_aiPaused : m_aiHeld)[cPlace] = cSideOf(word[2]);
        else if (what == "resting" && word.size() >= 3 && cIsSide(word[1]))
            m_camps[cSideOf(word[1])].Rests = std::clamp(Number(word[2]), 0., kRests);
        else if (what == "trail" && word.size() >= 6)
        {
            Army* pArmy = Find(static_cast<uint32_t>(Number(word[1])));
            const auto it = std::find(std::begin(kPurposes), std::end(kPurposes), word[4]);
            if (pArmy && it != std::end(kPurposes))
            {
                pArmy->Start = std::min<size_t>(FindPlace(word[2]), BattleRoad::kPlaces);
                pArmy->Then = std::min<size_t>(FindPlace(word[3]), BattleRoad::kPlaces);
                pArmy->ThenWhy = static_cast<Purpose>(it - std::begin(kPurposes));
                const size_t cPassed = static_cast<size_t>(std::max(0., Number(word[5])));
                for (size_t n = 6; n < word.size(); ++n)
                {
                    if (const size_t cPlace = FindPlace(word[n]); cPlace < BattleRoad::kPlaces)
                        (n - 6 < cPassed ? pArmy->Trail : pArmy->Took).push_back(cPlace);
                }
            }
        }
        else if (what == "army" && word.size() >= 10 && cIsSide(word[2]))
        {
            const auto it = std::find(std::begin(kPurposes), std::end(kPurposes), word[3]);
            Army* pArmy = it == std::end(kPurposes) ? nullptr : Send(cSideOf(word[2]), static_cast<Purpose>(it - std::begin(kPurposes)), FindPlace(word[4]), FindPlace(word[5]), Count(Number(word[7])), word[6] == "1", Number(word[8]), std::max(0., Number(word[9])), static_cast<uint32_t>(Number(word[1])));
            if (pArmy && word.size() >= 12 && cIsSide(word[10]))
            {
                pArmy->For = cSideOf(word[10]);
                pArmy->Deal = static_cast<uint32_t>(Number(word[11]));
                for (uint32_t i = pArmy->Walk.CountCaptains(); word.size() >= 13 && i > static_cast<uint32_t>(std::max(0., Number(word[12]))); --i)
                    pArmy->Walk.LoseCaptain();
                if (word.size() >= 14 && word[13] != "1")
                    pArmy->Walk.LoseLord();
                if (word.size() >= 15)
                    pArmy->Gear = static_cast<uint8_t>(std::clamp(Number(word[14]), 0., static_cast<double>(m_rules.Money.Steps.size() - 1)));
            }
        }
        else if (what == "told" && word.size() >= 3)
        {
            if (Army* pArmy = Find(static_cast<uint32_t>(Number(word[1]))))
                pArmy->Told.insert(line.substr(line.find(word[1]) + word[1].size() + 1));
        }
        else if (what == "order" && word.size() >= 3)
        {
            Order& order = m_orders[static_cast<uint32_t>(Number(word[1]))];
            order.Id = static_cast<uint32_t>(Number(word[2]));
            for (size_t i = 3; i < word.size(); ++i)
                order.WhyNot += (i > 3 ? " " : "") + word[i];
        }
        else if (what == "deal" && word.size() >= 13 && cIsSide(word[2]) && cIsSide(word[3]) && BattleGround::Find(word[5]) < m_cities.size())
        {
            const auto cWhy = std::find(std::begin(kPurposes), std::end(kPurposes), word[4]), cStep = std::find(std::begin(kSteps), std::end(kSteps), word[7]);
            if (cWhy == std::end(kPurposes) || cStep == std::end(kSteps))
                continue;
            Deal& deal = m_deals[static_cast<uint32_t>(Number(word[1]))];
            deal = {cSideOf(word[2]), cSideOf(word[3]), static_cast<Purpose>(cWhy - std::begin(kPurposes)), BattleGround::Find(word[5]), Count(Number(word[6])), {}, static_cast<Deal::Step>(cStep - std::begin(kSteps)), Number(word[8]),
                    static_cast<uint32_t>(Number(word[9])), word[10] == "1", word[11] == "1", word[12] == "1", {}};
            for (size_t i = 13; i < word.size(); ++i)
                deal.WhyNot += (i > 13 ? " " : "") + word[i];
        }
        else if (what == "dealer" && word.size() >= 3)
        {
            if (const auto it = m_deals.find(static_cast<uint32_t>(Number(word[1]))); it != m_deals.end())
                it->second.Player = line.substr(line.find(word[1]) + word[1].size() + 1);
        }
        // Until update 34 only Whiterun was attacked, by two sides
        else if (what == "march" && word.size() >= 4 && cIsSide(word[1]))
            Send(cSideOf(word[1]), Purpose::kAttack, FindPlace(word[1] == "imperials" ? "Solitude" : "shore"), 0, Count(Number(word[3])), false, Number(word[2]));
        else if (what == "held" && cIsSide(word[1]))
            m_cities[0].Owner = cSideOf(word[1]);
    }
    for (size_t i = 0; i < m_villages.size() && !read.empty(); ++i)
    {
        if (!read.count(BattleRoad::kVillages + i))
            // The farm on the open grass is the Dragonborn's from the start, a world from before it has no line for it
            m_villages[i].Owner = BattleRoad::kVillages + i == BattleRoad::kSeat ? FirstOwnerOf(BattleRoad::kSeat) : m_cities[CityOf(BattleRoad::kVillages + i)].Owner;
    }
    CountPeople();
    m_news.clear();
}
