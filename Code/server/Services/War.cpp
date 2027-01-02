#include "War.h"
#include "ArcheryRange.h"
#include "Settlements.h"

#include <Structs/BattleField.h>
#include <Structs/WarRanks.h>

#include <algorithm>
#include <numeric>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <memory>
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
constexpr uint32_t kLeastSaves = 15; // and to an attack that goes on already not fewer than this
constexpr double kWarDares = 0.12; // how much more of a risk a leader takes in his own war
constexpr size_t kWide = 12;       // places, and whoever holds more has only so many in the small ones:
constexpr uint32_t kWideGuard = 2;
constexpr uint32_t kHomeGuard = 6; // men a small place has before the others gather for a war
constexpr double kComesAlong = 12.; // men of somebody who joined a war, at one place
constexpr double kCanBeSaved = 0.6;  // of the strength of those who defend it, with everybody who comes
constexpr uint32_t kOwnMen = 19;     // fall in with a player who commands, the rest of an army walks along by itself
constexpr double kWaitsForLead = 900., kLeadIsGone = 180.; // seconds until they go without him: when he doesn't come, or plays no more
constexpr float kFallsIn = 3500.f, kStandsBy = 9000.f;     // so close to them he has to be, and to a place he holds or looks after
constexpr double kHoldsFor = 600.;                         // seconds, then a place counts as held
constexpr uint32_t kRoundMen = 12, kUsualRound = 24, kMostOnRound = 48; // in one group on patrol, when nobody says how many, and at most
constexpr double kUsual = 100.;      // who wait at a place nobody has looked at, as far as the others think
constexpr uint32_t kTakenAlong = 4; // of the people of a place that falls to somebody who wants them
constexpr double kCampsAt = 14000.; // from the end of the road: whoever waits there isn't seen from the walls yet
std::string HoursText(double aHours)
{
    const int cHours = std::max(1, static_cast<int>(std::lround(aHours)));
    return std::to_string(cHours) + (cHours == 1 ? " hour" : " hours");
}
constexpr double kCampPeople = 50.; // what a camp is worth to a ruler, compared with the people of a city
constexpr double kMostAtHome = 2.;   // armies' worth of fighters, however many come back
constexpr float kPassing = 7000.f;   // from the middle of a town to the head of an army that comes by
constexpr float kThroughIt = 2500.f; // a road this close to the middle of a place goes through it, it can't be walked past
constexpr double kAcross = 0.5;       // so much less likely is a raid on a place that none of their own borders on
constexpr float kRoadOff = 6000.f;   // they step over to a road that runs this close
constexpr float kRoadBack = 10000.f; // and so far when a courier calls them back
constexpr double kCourierPace = 3.;  // how much faster than an army somebody is who rides with what was told, at the least
constexpr double kCourierLate = 45.; // seconds on top of that, then he's there whether anybody saw him or not
constexpr uint32_t kBandIsTroop = 40;       // men who don't wait for others when they come to help
constexpr double kBandWaits = 240.;    // seconds a small band waits for the next ones, at the most
constexpr double kFrontFewest = 60., kFrontMost = 200.; // soldiers a place can keep so that a leader has them gather there, and how many he wants
constexpr double kFarthest = 2700.; // seconds on foot to a goal
constexpr double kFrontReady = 110., kFrontAims = 2.5; // who can go from there before they march, and how much rather against a city
constexpr double kFrontHours = 12., kFrontPace = 2., kFrontGold = 45.; // of the game with one place, how much faster they come there, and gold for so many soldiers stays for it
constexpr double kWaitsFor = 900.;   // seconds men stand in front of a place for others who are to come, at the most
constexpr double kWaitsBy = 30.;     // seconds a courier stands by while the men he's after fight on the road
constexpr double kBirdPace = 20.;    // how much faster than men on a road a bird is, straight across the land
constexpr double kBirdLost = 0.05;   // of them never get there
constexpr double kNewBird = 1800.;   // seconds until a commander has another one then, from a barracks
constexpr double kBirdLooks = 20.;   // seconds between a commander's thoughts about sending his
constexpr double kOutnumbered = 1.3; // so many times his own men in front of him, and he asks for more
constexpr double kAnswersIn = 180.;  // seconds a leader's table has for an answer, then he gives it himself
constexpr double kBirdKept = 900.;   // seconds an answered one can still be read
constexpr double kGathers = 1200.;   // seconds a leader waits for the men of his other places before an attack, at the most
constexpr double kCouncil = 90.;     // seconds their commanders talk it over then
constexpr double kComesFrom = 900.;  // seconds on foot: from so far behind men come to where they meet
constexpr size_t kComeToo = 4;       // from so many places besides those next to it
constexpr double kHelpFrom = 1200.;  // seconds on foot: whoever is so close to a place comes to help it before it falls
constexpr double kHelpPart = 0.5;    // of those who can go there
constexpr double kForgets = 72.;     // hours until a leader tries it again as if nothing had been
constexpr size_t kPlansFrom = 6;     // places a leader who plans takes men from for one attack
constexpr double kWants = 0.5;       // the chance he wants to see
constexpr double kMenPerHead = 2.5;  // soldiers a place can keep for each of its people, the most
constexpr double kCityAtLeast = 90., kVillageAtLeast = 30.; // however few live there
constexpr double kHolds = 600.;      // seconds the winners stay in a town before anybody is sent on from there
constexpr double kOverruns = 120.;   // and as long it takes to overrun a village that players are watching
constexpr double kMusters = 90., kMusterMost = 600.; // seconds everybody of a place gathers outside before they go, and with those who have to come in from the roads
constexpr double kBand = 20., kNextAttack = 0.25;     // men who go for a farm, and hours until a leader thinks of the next place after he has sent somebody
constexpr double kSurely = 0.68, kLongs = 0.45;
constexpr size_t kFewPlaces = 4;            // a side that holds no more goes for the small ones with a band, city or not
constexpr double kGathersFor = 18., kMarches = 30.; // hours of the game without an attack until so many are enough at the front
constexpr double kTownMen = 50., kCityMen = 120.; // and so many at the least for a town and for a city
constexpr double kWantsBack = 5. * 24., kBackAgain = 0.25; // hours a side still wants what it has lost, and between two looks at it
constexpr double kBackFrom = 1500., kBackChance = 0.6;      // seconds on foot from there at the most, and the chance he wants to see
constexpr double kBackCity = 10., kBackSmall = 4., kBackMost = 70.; // men who stay in a city and in a smaller place, and how many gather for it
constexpr double kInTime = 1000.; // seconds on foot: from further away nobody runs to a village, it's over in a few minutes there
constexpr double kSavedBy = 0.4; // of as many as the attackers: with fewer nobody runs to a village that will fall anyway, they gather and take it back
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
    // In front of a gate that the usual roads don't come by it's further to one of them
    if (!pBest && aOff >= kRoadBack && aOff < kRoadBack * 2.f)
        return RoadBy(acAt, aFirst, aTo, kRoadBack * 2.5f, aFrom);
    return pBest;
}
// And one that goes over other places first. aUpTo: they step onto it before that way
const BattleRoad* RoadOver(const Battle::Spot& acAt, size_t aFirst, const std::vector<uint8_t>& acVia, size_t aTo, float aOff, size_t& aFrom, double& aUpTo) noexcept
{
    aUpTo = 0.;
    const bool cIsGate = !acVia.empty() && acVia.front() >= BattleRoad::kInto; // straight there, only to another gate of it
    const BattleRoad* pLeg = RoadBy(acAt, aFirst, acVia.empty() || cIsGate ? aTo : acVia.front(), aOff, aFrom);
    if (!pLeg || acVia.empty())
        return pLeg;
    aUpTo = cIsGate ? 0. : pLeg->GetLength();
    return BattleRoad::Along(aFrom, acVia, aTo);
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
            if (AreArchFoes(one, other))
                bond.Is = Relation::kEnemy, bond.Feelings = -90.;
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
    if (const BattleMuster* pPost = aTown >= BattleRoad::kVillages ? BattleMuster::At(aTown) : nullptr; pPost && pPost->cpOwner)
    {
        if (const size_t cSide = BattleSide::Find(pPost->cpOwner); cSide < BattleSide::All().size())
            return static_cast<uint8_t>(cSide);
    }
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
    if (PartOf(aPlace) != aPlace)
        return false;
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
    // Where somebody has counted them, the dead pay nothing
    for (size_t place = 0; HasVillages() && place < std::min(m_living.size(), m_lived.size()); ++place)
    {
        if (m_lived[place] && TownAt(place))
            m_treasury.At(TillOf(place)).People = m_living[place];
    }
}

void War::SetPeople(std::vector<uint32_t> aLiving, std::vector<uint32_t> aAll) noexcept
{
    if (aLiving == m_living && aAll == m_lived)
        return;
    m_living = std::move(aLiving), m_lived = std::move(aAll);
    CountPeople();
}

uint32_t War::PeopleMost(size_t aPlace) const noexcept
{
    return aPlace < m_lived.size() && m_lived[aPlace] ? m_lived[aPlace] : TownAt(aPlace) ? PeopleOf(aPlace) : 0;
}

uint32_t War::MenAt(size_t aPlace) const noexcept
{
    const auto it = m_watched.find(aPlace);
    return it == m_watched.end() ? CountDefenders(aPlace) : it->second;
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
    // Auto patrol: the posts around a place guard it as well as men who sit in its barracks
    const double cReady = ReadyAt(aFrom), cStays = m_fillsPosts || m_byHand ? std::max(cReady * m_rules.Posts.Stays, kStayWithAuto) : std::max(cReady * m_rules.Posts.Stays, static_cast<double>(m_rules.Posts.Garrison));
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

double War::ShareOf(size_t aPlace) const noexcept
{
    const auto it = m_houses.find(aPlace);
    return it == m_houses.end() ? 1. : it->second.IsKnown ? it->second.Share : it->second.Lost >= m_rules.Posts.House ? 0. : 1.;
}

uint32_t War::OpenAt(size_t aPost) const noexcept
{
    const uint32_t cAll = BarracksOf(aPost);
    const double cShare = ShareOf(BattleMuster::All()[aPost].Hold);
    return cShare >= 1. ? cAll : cShare <= 0. ? 0 : std::max<uint32_t>(1, static_cast<uint32_t>(std::floor(cAll * cShare)));
}

std::optional<War::BarracksHouse> War::BarracksAt(size_t aPlace) const noexcept
{
    constexpr float kBehind = 600.f, kWide = 900.f; // units, from the door to the middle of the house, and how wide it is about
    std::optional<BattleMuster::Door> door;
    const auto posts = BattleMuster::All();
    for (size_t i = 0; i < posts.size() && !door; ++i)
    {
        if (posts[i].Hold != aPlace)
            continue;
        if (!posts[i].Doors.empty() && posts[i].Is != BattleMuster::Kind::kBuilt)
            door = posts[i].Doors.front();
        for (const auto& [_, built] : m_built)
        {
            if (!door && built.Post == i)
                door = built.Door;
        }
    }
    if (!door || !m_rules.Posts.IsOn)
        return std::nullopt;
    BarracksHouse house{};
    house.Place = aPlace;
    house.Most = m_rules.Posts.House;
    house.Health = house.Most;
    if (const auto it = m_houses.find(aPlace); it != m_houses.end())
    {
        house.Health = it->second.IsKnown ? house.Most * it->second.Share : std::max(0., house.Most - it->second.Lost);
        house.IsPaid = it->second.Hours >= 0.;
        house.Hours = std::max(0., it->second.Hours);
    }
    house.Share = ShareOf(aPlace);
    house.IsRuined = house.Share <= 0.;
    const double cTurn = door->Turn * 3.14159265358979 / 180.;
    house.At = door->At;
    house.At.X -= static_cast<decltype(house.At.X)>(kBehind * std::sin(cTurn));
    house.At.Y -= static_cast<decltype(house.At.Y)>(kBehind * std::cos(cTurn));
    house.Wide = kWide;
    return house;
}

bool War::HitBarracks(size_t aPlace, float aDamage, uint8_t aBySide) noexcept
{
    if (!(aDamage > 0.f) || !BarracksAt(aPlace) || ShareOf(aPlace) <= 0.)
        return false;
    House& house = m_houses[aPlace];
    if (house.IsKnown)
        return false;
    house.Lost += aDamage;
    house.Hours = -1.; // whoever worked on it runs
    if (house.Lost < m_rules.Posts.House)
        return true;
    house.Lost = m_rules.Posts.House;
    m_news.push_back(std::string("the barracks of ") + NameOf(aPlace) + " lie in ruins" + (aBySide < BattleSide::All().size() ? std::string(", brought down by ") + BattleSide::All()[aBySide].cpName : "") + ": nobody is trained there until they're built up again");
    return true;
}

void War::SetBarracks(size_t aPlace, double aShare) noexcept
{
    if (aPlace >= BattleRoad::kPlaces || !BarracksAt(aPlace))
        return;
    aShare = std::clamp(aShare, 0., 1.);
    const auto it = m_houses.find(aPlace);
    if (aShare >= 1.)
    {
        if (it != m_houses.end() && it->second.IsKnown)
            m_houses.erase(it);
        return;
    }
    House& house = m_houses[aPlace];
    house = {0., aShare, -1., true};
}

void War::Rebuild(double aHours) noexcept
{
    for (auto it = m_houses.begin(); it != m_houses.end();)
    {
        House& house = it->second;
        const size_t cPlace = it->first;
        const auto cHolder = HolderOf(cPlace);
        if (house.IsKnown || !cHolder || IsStormed(cPlace) || IsThreatened(cPlace))
        {
            ++it;
            continue;
        }
        const double cGone = std::clamp(house.Lost / std::max(m_rules.Posts.House, 1.), 0., 1.);
        if (house.Hours < 0.)
        {
            const double cPrice = m_treasury.IsOn() ? m_rules.Posts.RebuildPrice * m_treasury.PriceOf(*cHolder) * cGone : 0.;
            double& chest = m_treasury.Of(*cHolder).Chest;
            if (chest < cPrice)
            {
                ++it;
                continue;
            }
            chest -= cPrice;
            house.Hours = m_rules.Posts.Rebuild * cGone;
            if (cGone >= 1.)
                m_news.push_back(std::string(BattleSide::All()[*cHolder].cpName) + " build up the barracks of " + NameOf(cPlace) + " again");
        }
        house.Hours -= aHours;
        if (house.Hours > 0.)
        {
            ++it;
            continue;
        }
        if (cGone >= 1.)
            m_news.push_back(std::string("the barracks of ") + NameOf(cPlace) + " stand again");
        it = m_houses.erase(it);
    }
}

std::optional<size_t> War::BarracksToRetake(size_t aPlace) const noexcept
{
    const auto cHolder = HolderOf(aPlace);
    if (!cHolder || !m_rules.Posts.IsOn)
        return std::nullopt;
    const auto flags = FlagsAt(aPlace);
    for (size_t i = 0; i + 1 < flags.size(); ++i) // the last one is the town hall's
    {
        const auto cIsFoe = [&](uint8_t aSide) { return aSide != Flagpole::kNobody && aSide != *cHolder && GetRelation(aSide, *cHolder) != Relation::kAlly; };
        if (cIsFoe(flags[i].Side) || (flags[i].Up > 0. && cIsFoe(flags[i].Raises)))
            return i;
    }
    return std::nullopt;
}

// Somebody stands in a barracks and raises his flag: those who live there come out of the rooms, and what the gold of their side
// still buys. The same for everybody, and whether somebody sees it or not
void War::WatchBarracks(double aSeconds) noexcept
{
    for (auto it = m_burstIn.begin(); it != m_burstIn.end();)
        it = (it->second -= aSeconds) <= 0. ? m_burstIn.erase(it) : std::next(it);
    if (!m_rules.Posts.IsOn || !m_rules.Posts.Burst)
        return;
    const auto posts = BattleMuster::All();
    for (size_t place = 0; place < m_flags.size(); ++place)
    {
        const auto cHolder = HolderOf(place);
        if (!cHolder || m_flags[place].size() < 2 || ShareOf(place) <= 0.)
            continue;
        for (size_t flag = 0; flag + 1 < m_flags[place].size(); ++flag)
        {
            const Flagpole& pole = m_flags[place][flag];
            if (pole.Side != *cHolder || pole.Raises == Flagpole::kNobody || pole.Raises == *cHolder || pole.Up <= 0. || m_burstIn.count({place, flag}) || GetRelation(pole.Raises, *cHolder) == Relation::kAlly)
                continue;
            const auto cPost = static_cast<size_t>(std::find_if(posts.begin(), posts.end(), [&](const BattleMuster& acPost) { return acPost.Hold == place; }) - posts.begin());
            if (cPost >= m_posts.size())
                break;
            const auto cMix = MixAt(*cHolder, place);
            const double cFactor = PriceFactor(*cHolder, cMix);
            uint32_t men = 0;
            while (men < m_rules.Posts.Burst && m_treasury.Buy(*cHolder, cFactor))
                ++men;
            m_burstIn[{place, flag}] = m_rules.Posts.BurstEvery;
            if (!men)
                continue;
            AddTo(place, *cHolder, cMix, men);
            m_posts[cPost].Ready += men;
            m_posts[cPost].Made += men;
            m_bursts.push_back({place, flag, *cHolder, pole.Raises, men});
            m_news.push_back(std::to_string(men) + " " + MenOf(*cHolder) + " come out of the rooms of a barracks in " + NameOf(place) + " to throw " + BattleSide::TheMen(pole.Raises) + " out");
        }
    }
}

double War::PerMinute(size_t aPlace) const noexcept
{
    const auto cHolder = HolderOf(aPlace);
    uint32_t each = 0;
    for (size_t i = 0; cHolder && i < m_posts.size(); ++i)
        each += BattleMuster::All()[i].Hold == aPlace ? OpenAt(i) : 0;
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

size_t War::FrontOf(uint8_t aSide) noexcept
{
    Camp& camp = m_camps[aSide];
    const BattleSide& side = BattleSide::All()[aSide];
    if (IsCalm(aSide) || (side.Decides && !IsAtArchWar(aSide)) || !camp.IsAwake || !m_rules.LeadersPlan || m_played.count(aSide) || IsBeaten(aSide))
        return BattleRoad::kPlaces;
    if (camp.Front < BattleRoad::kPlaces && HolderOf(camp.Front) == aSide && m_hours < camp.FrontUntil)
        return camp.Front;
    const auto posts = BattleMuster::All();
    const bool cHasCity = HasCity(aSide);
    const Size cReach = ReachesFor(aSide);
    size_t best = BattleRoad::kPlaces;
    double most = 0.;
    for (size_t i = 0; i < posts.size(); ++i)
    {
        const size_t cPlace = posts[i].Hold;
        if (HolderOf(cPlace) != aSide || !OpenAt(i) || MostAt(i) < kFrontFewest)
            continue;
        for (size_t goal = 0; goal < BattleRoad::kPlaces; ++goal)
        {
            const auto cOwner = goal == cPlace || (!TownAt(goal) && !m_rules.Diplomacy) ? std::nullopt : HolderOf(goal);
            const BattleRoad* pRoad = cOwner && *cOwner != aSide ? BattleRoad::Of(cPlace, goal) : nullptr;
            if (!pRoad || GetRelation(aSide, *cOwner) == Relation::kAlly || HasSworn(aSide, *cOwner))
                continue;
            const double cMinutes = pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) / 60.;
            const double cStep = cHasCity ? 1. : SizeOf(goal) == cReach ? 4. : SizeOf(goal) > cReach ? 0.1 : 1.; // what's next for whoever has no city
            const bool cIsWar = m_rules.Diplomacy && cOwner && Shares(aSide, *cOwner, false);
            if (!TownAt(goal) && !cIsWar)
                continue; // a camp matters only when they are at war with those who live there
            const double cWeight = (TownAt(goal) ? PeopleOf(goal) : kCampPeople * m_rules.Camps) / (cMinutes + 10.) * Longs(aSide, goal) * cStep * (GetRelation(aSide, *cOwner) == Relation::kEnemy ? 1. : 0.4) * (cIsWar ? 5. : 1.) * std::sqrt(MostAt(i));
            if (cWeight > most)
                most = cWeight, best = cPlace;
        }
    }
    if (best != camp.Front && best < BattleRoad::kPlaces)
        m_news.push_back(TitleOf(aSide) + " has the soldiers gather at " + NameOf(best));
    camp.Front = best;
    camp.FrontUntil = m_hours + kFrontHours;
    return best;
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
    SetUpTents();
    const double cEvery = std::max(m_rules.Posts.Every, 0.1);
    // Whoever needs them first gets the gold first: places in danger, then those without a garrison, then where the soldiers gather
    std::vector<size_t> fronts(m_camps.size(), BattleRoad::kPlaces);
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        const size_t cFront = FrontOf(side);
        fronts[side] = cFront < BattleRoad::kPlaces && ReadyAt(cFront) < (m_rules.Diplomacy ? std::min<double>(kFrontMost, MostMenAt(static_cast<uint8_t>(cFront))) : kFrontMost) && !IsStormed(cFront) ? cFront : BattleRoad::kPlaces;
    }
    std::vector<size_t> backs(m_camps.size(), BattleRoad::kPlaces); // and where they gather for what they lost
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        const size_t cFrom = RegainsFrom(side);
        backs[side] = cFrom < BattleRoad::kPlaces && ReadyAt(cFrom) < kBackMost && !IsStormed(cFrom) ? cFrom : BattleRoad::kPlaces;
    }
    const auto cIsFront = [&](uint8_t aSide, size_t aPlace) { return fronts[aSide] == aPlace || backs[aSide] == aPlace; };
    const auto cHasFront = [&](uint8_t aSide) { return fronts[aSide] < BattleRoad::kPlaces || backs[aSide] < BattleRoad::kPlaces; };
    std::vector<size_t> held(m_camps.size());
    for (size_t place = 0; m_rules.LeadersPlan && place < BattleRoad::kPlaces; ++place)
    {
        if (const auto cOwner = HolderOf(place))
            ++held[*cOwner];
    }
    std::vector<std::pair<int, size_t>> order;
    for (size_t i = 0; i < posts.size(); ++i)
    {
        const size_t cPlace = posts[i].Hold;
        const auto cHolder = HolderOf(cPlace);
        const uint32_t cGuard = m_rules.Diplomacy && cPlace >= m_cities.size() && SizeOf(cPlace) != Size::kCity ? std::min(cHolder && held[*cHolder] > kWide ? kWideGuard : kHomeGuard, m_rules.Posts.Garrison) : m_rules.Posts.Garrison;
        order.emplace_back(!cHolder ? 4 : IsThreatened(cPlace) || CountAttackers(cPlace) ? 0 : ReadyAt(cPlace) < cGuard ? 1 : cIsFront(*cHolder, cPlace) ? 2 : 3, i);
    }
    std::sort(order.begin(), order.end());
    for (const auto& [need, i] : order)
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
        const uint32_t cStands = OpenAt(i);
        if (!cStands)
        {
            post.Due = 0.; // nothing but ruins
            continue;
        }
        // Those their leader paid for on top come out whatever else is so, as fast as the usual ones
        if (post.More)
        {
            if (post.MoreFor != *cHolder)
                post.More = 0;
            post.Pace = m_rules.Trains * camp.Speed;
            post.MoreDue += aSeconds * post.Pace;
            for (; post.More && post.MoreDue >= cEvery; post.MoreDue -= cEvery)
            {
                const uint32_t cOut = std::min(post.More, cStands);
                AddTo(cPlace, *cHolder, post.MoreAre, cOut);
                CountNew(cPlace, *cHolder, post.MoreAre, cOut);
                post.Ready += cOut;
                post.Made += cOut;
                post.More -= cOut;
            }
            if (!post.More)
                post.MoreDue = 0.;
        }
        const bool cEndless = m_played.count(*cHolder) != 0 && IsEndless(*cHolder) && IsRaiding(*cHolder);
        // Out of a raid the infinite button makes only what waiting commanders still lack (Supply)
        const bool cSupplies = !cEndless && m_owed.count(*cHolder) != 0;
        if ((ReadyAt(cPlace) >= cMost && !cEndless) || (cAttackers && !m_rules.Battles.IsOn) || IsPaused(cPlace) || !TrainsByItself(*cHolder, cPlace))
        {
            post.Due = 0.;
            continue;
        }
        // Nobody comes out of a barracks where somebody else's flag flies, or their own is down
        const auto flags = FlagsAt(cPlace);
        const auto cShut = cAttackers ? static_cast<uint32_t>(std::count_if(flags.begin(), flags.empty() ? flags.end() : flags.end() - 1, [&](const Flagpole& acFlag) { return acFlag.Side != *cHolder || (acFlag.Raises != Flagpole::kNobody && acFlag.Up >= 0.5); })) : 0u;
        const uint32_t cOpen = cStands - std::min(cStands, cShut);
        post.Pace = m_rules.Trains * camp.Speed * (cIsFront(*cHolder, cPlace) ? kFrontPace : 1.);
        post.Due += aSeconds * post.Pace;
        for (; post.Due >= cEvery; post.Due -= cEvery)
        {
            // In the middle of a fight only as long as they can be paid
            for (uint32_t left = cOpen; left && (!cSupplies || m_owed.count(*cHolder)) && (cEndless || ReadyAt(cPlace) < cMost); --left)
            {
                const bool cIsQueued = !cSupplies && QueueOf(*cHolder, cPlace) != nullptr; // somebody says who comes out here
                const int cQueued = cIsQueued ? NextInQueue(*cHolder, cPlace) : -1;
                if (cIsQueued && cQueued < 0)
                    break;
                if (m_treasury.IsOn() && !cIsQueued && !cEndless && !cSupplies && !cAttackers && ReadyAt(cPlace) >= m_rules.Posts.Garrison && m_treasury.Of(*cHolder).Chest < m_treasury.PriceOf(*cHolder) * ((HomeGold(*cHolder) > 0. ? m_rules.Posts.TinyReserve : m_rules.Posts.Reserve) + 1.))
                    break; // the rest is for the walls
                if (need && !cAttackers && m_treasury.IsOn() && SavesOf(*cHolder) > 0. && m_treasury.Of(*cHolder).Chest < SavesOf(*cHolder) + m_treasury.PriceOf(*cHolder))
                    break; // somebody at the War Table saves up for something
                // Whoever fills every garrison first never marches: half of the gold is for those who gather
                if (m_treasury.IsOn() && !cIsQueued && !cEndless && !cSupplies && need == 1 && m_rules.Diplomacy && (cPlace >= m_cities.size() || backs[*cHolder] < BattleRoad::kPlaces) && cHasFront(*cHolder) && !cIsFront(*cHolder, cPlace) &&
                    m_treasury.Of(*cHolder).Chest < m_treasury.PriceOf(*cHolder) * kFrontGold && std::uniform_real_distribution<double>(0., 1.)(m_random) < 0.5)
                    break;
                if (m_treasury.IsOn() && !cIsQueued && !cEndless && !cSupplies && need == 3 && cHasFront(*cHolder) && (m_rules.Diplomacy || ReadyAt(cPlace) >= m_rules.Posts.Garrison) && m_treasury.Of(*cHolder).Chest < m_treasury.PriceOf(*cHolder) * kFrontGold)
                    break; // and this is for those who gather
                auto cMix = TrainsAt(*cHolder, cPlace);
                if (cEndless && !cIsQueued)
                {
                    // without end: any common sort this place can put out, each as likely as the next
                    std::vector<size_t> sorts;
                    for (size_t kind = 0; kind < cMix.size(); ++kind)
                    {
                        if (MayQueue(*cHolder, cPlace, kind) && WarBalance::kMost[*cHolder][kind] >= 100)
                            sorts.push_back(kind);
                    }
                    if (!sorts.empty())
                    {
                        cMix = {};
                        cMix[sorts[std::uniform_int_distribution<size_t>(0, sorts.size() - 1)(m_random)]] = 100;
                    }
                }
                const bool cIsPaid = m_treasury.Buy(*cHolder, PriceFactor(*cHolder, cMix));
                if (!cIsPaid && (cIsQueued || cSupplies))
                    break; // they wait for the gold
                if (cIsQueued)
                    CountQueued(cPlace, cQueued);
                if (!cIsPaid && (cAttackers || std::uniform_real_distribution<double>(0., 1.)(m_random) >= m_rules.Posts.Poor))
                    continue;
                AddTo(cPlace, *cHolder, cIsPaid ? cMix : HasRange(cPlace) ? WarMix::kPoor : BattleSide::Mix{100}, 1.);
                CountNew(cPlace, *cHolder, cIsPaid ? cMix : HasRange(cPlace) ? WarMix::kPoor : BattleSide::Mix{100}, 1.);
                post.Ready += 1.;
                ++post.Made;
                if (const auto it = m_owed.find(*cHolder); cSupplies && it != m_owed.end() && !--it->second)
                    m_owed.erase(it);
            }
        }
    }
}

bool War::TrainMore(uint8_t aSide, int aKind, uint32_t aCount, std::string& aWhyNot, size_t aAt) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || IsBeaten(aSide) || !m_rules.Posts.IsOn)
        return cNo("they have no barracks");
    const std::string cName = BattleSide::All()[aSide].cpName;
    if (!aCount)
        return cNo("how many?");
    if (aKind < -1 || aKind >= static_cast<int>(WarMix::kKinds))
        return cNo("nobody knows that kind of soldier");
    if (aKind >= 0 && !WarBalance::CanTrain(aSide, aKind))
        return cNo(cName + (aKind == 4 ? " have no mages" : " can't train that kind of soldier"));
    const bool cNeedsRange = aKind == static_cast<int>(WarMix::kHorse) || aKind == static_cast<int>(WarMix::kBow);
    if (cNeedsRange && !HasAnyRange(aSide))
        return cNo("archers come out of an archery range, and " + cName + " have lost all of theirs");
    if (cNeedsRange && aAt < BattleRoad::kPlaces && !HasRange(aAt))
        return cNo("archers come out of an archery range, and " + std::string(NameOf(aAt)) + " has none. Every city and large town does");
    const auto posts = BattleMuster::All();
    const size_t cSeat = SeatOf(aSide);
    const auto cRoomAt = [&](size_t aPost) { return std::floor(MostAt(aPost) - m_posts[aPost].Ready - (m_posts[aPost].MoreFor == aSide ? m_posts[aPost].More : 0.)); };
    std::vector<std::pair<double, size_t>> rooms;
    for (size_t i = 0; i < posts.size(); ++i)
    {
        const size_t cPlace = posts[i].Hold;
        if ((aAt >= BattleRoad::kPlaces || aAt == cPlace) && HolderOf(cPlace) == aSide && !IsStormed(cPlace) && OpenAt(i) && cRoomAt(i) >= 1. && (!cNeedsRange || HasRange(cPlace)))
            rooms.emplace_back(cPlace == cSeat ? 1e9 : cRoomAt(i), i);
    }
    if (rooms.empty())
        return cNo(aAt < BattleRoad::kPlaces ? std::string("no more fit into the barracks of ") + NameOf(aAt) + ", or nobody can come out there now" : "the barracks of " + cName + " are full");
    std::sort(rooms.rbegin(), rooms.rend());
    uint32_t left = aCount, paid = 0;
    bool isBroke = false, isScarce = false;
    for (size_t r = 0; r < rooms.size() && left && !isBroke; ++r)
    {
        const size_t cPost = rooms[r].second, cPlace = posts[cPost].Hold;
        Post& post = m_posts[cPost];
        BattleSide::Mix mix = TrainsAt(aSide, cPlace);
        auto room = static_cast<uint32_t>(cRoomAt(cPost));
        if (aKind >= 0)
        {
            mix = {};
            mix[static_cast<size_t>(aKind)] = 100;
            // Of the rare ones a place has only so many in a hundred
            if (const int cRare = WarBalance::kMost[aSide][aKind]; cRare < 100)
            {
                const double cHas = MenByKind(aSide, static_cast<uint8_t>(cPlace))[static_cast<size_t>(aKind)] + (post.MoreFor == aSide ? WarMix::Of(post.MoreAre, post.More)[static_cast<size_t>(aKind)] : 0.);
                const auto cCan = static_cast<uint32_t>(std::max(0., std::max(1., std::floor(MostAt(cPost) * cRare / 100.)) - cHas));
                isScarce = isScarce || cCan < room;
                room = std::min(room, cCan);
            }
        }
        const double cFactor = PriceFactor(aSide, mix);
        uint32_t here = 0;
        for (; left && room; --left, --room, ++here)
        {
            if (!m_treasury.Buy(aSide, cFactor))
            {
                isBroke = true;
                break;
            }
        }
        if (!here)
            continue;
        if (post.MoreFor != aSide)
            post.More = 0;
        WarMix::Men comes = WarMix::Of(post.MoreAre, post.More);
        WarMix::Add(comes, WarMix::Of(WarMix::IsEmpty(mix) ? WarMix::Usual(aSide) : mix, here));
        post.MoreAre = WarMix::Parts(comes);
        post.MoreFor = aSide;
        post.More += here;
        paid += here;
    }
    if (!paid)
        return cNo(isScarce && !isBroke ? cName + " have as many of those as they can have" : "the chest of " + cName + " doesn't pay for one more");
    m_news.push_back(cName + " train " + std::to_string(paid) + " more " + (paid == 1 ? "soldier" : "soldiers") + " than usual");
    if (paid < aCount)
        aWhyNot = isBroke ? "only " + std::to_string(paid) + ", the chest is empty" : "only " + std::to_string(paid) + (isScarce ? ", more of those can't be had" : ", the barracks are full then");
    return true;
}

bool War::WishMix(uint8_t aSide, size_t aPlace, int aKind, std::string& aWhyNot) noexcept
{
    constexpr double kHolds = 72.;
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return cNo("that place isn't theirs");
    if (m_played.count(aSide) || BattleSide::All()[aSide].Decides)
        return cNo("the one who leads them decides that himself");
    if (aKind < 0 || aKind >= static_cast<int>(WarMix::kKinds) || !WarBalance::CanTrain(aSide, aKind))
        return cNo("they can't train that kind of soldier");
    if ((aKind == static_cast<int>(WarMix::kHorse) || aKind == static_cast<int>(WarMix::kBow)) && !HasRange(aPlace))
        return cNo("there's no archery range there");
    const BattleSide::Mix cUsual = WarMix::Usual(aSide);
    uint32_t all = 0;
    for (const uint8_t cOne : cUsual)
        all += cOne;
    BattleSide::Mix mix{};
    for (size_t i = 0; i < mix.size() && all; ++i)
        mix[i] = static_cast<uint8_t>(cUsual[i] * 40u / all + (static_cast<int>(i) == aKind ? 60u : 0u));
    m_wishedMix[aPlace] = {aSide, mix, m_hours + kHolds};
    return SetMix(aSide, static_cast<uint8_t>(aPlace), mix);
}

void War::SetHeart(uint8_t aSide, Heart aHeart) noexcept
{
    if (aSide >= BattleSide::All().size() || BattleSide::All()[aSide].Decides)
        return;
    const std::string cBefore = MoodOf(aSide);
    aHeart.Fear = std::clamp(aHeart.Fear, 0., 100.);
    aHeart.Revenge = std::clamp(aHeart.Revenge, 0., 100.);
    aHeart.Trust = std::clamp(aHeart.Trust, 0., 100.);
    aHeart.At = m_hours;
    m_hearts[aSide] = aHeart;
    if (const std::string cNow = MoodOf(aSide); cNow != cBefore)
        m_news.push_back(TitleOf(aSide) + " is " + cNow + " now, as his people are: fear " + std::to_string(std::lround(aHeart.Fear)) + ", revenge " + std::to_string(std::lround(aHeart.Revenge)));
}

const War::Heart* War::HeartOf(uint8_t aSide) const noexcept
{
    const auto it = m_hearts.find(aSide);
    return it != m_hearts.end() && m_hours - it->second.At < 48. ? &it->second : nullptr;
}

const char* War::MoodOf(uint8_t aSide) const noexcept
{
    if (aSide >= BattleSide::All().size())
        return "careful";
    const Heart* pHeart = HeartOf(aSide);
    if (pHeart && pHeart->Fear >= 60. && CountCities(aSide) + CountVillages(aSide) <= 2)
        return "desperate";
    if (pHeart && pHeart->Revenge >= 50. && pHeart->Revenge >= pHeart->Fear)
        return "vengeful";
    return (pHeart && pHeart->Fear >= 35.) || m_treasury.Of(aSide).Thrift > 0.6 || m_hours < m_camps[aSide].SoreUntil ? "careful" : "bold";
}

bool War::TakeBack(Army& aArmy) noexcept
{
    const uint8_t cSide = aArmy.Side;
    const size_t cPlace = aArmy.To;
    const auto cOwner = HolderOf(cPlace);
    if (!m_rules.LeadersPlan || !m_rules.Councils || m_played.count(cSide) || aArmy.Deal || !cOwner || GetRelation(cSide, *cOwner) != Relation::kEnemy || HasSworn(cSide, *cOwner) || !IsAttackable(cPlace))
        return false;
    Operation* pOperation = OperationAt(cSide, cPlace);
    // They see for themselves who stands there now
    Learn(cSide, cPlace, DefendersAt(cPlace));
    const uint32_t cSoldiers = aArmy.Walk.GetAlive();
    size_t stage = pOperation ? pOperation->Stage : BattleRoad::kPlaces;
    double closest = kHelpFrom;
    for (size_t place = 0; !pOperation && place < BattleRoad::kPlaces; ++place)
    {
        const BattleRoad* pRoad = place != cPlace && HolderOf(place) == cSide && !IsThreatened(place) ? BattleRoad::Of(cPlace, place) : nullptr;
        if (const double cSeconds = pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9; cSeconds < closest)
            closest = cSeconds, stage = place;
    }
    if (stage == BattleRoad::kPlaces || HolderOf(stage) != cSide)
        return false;
    std::vector<uint32_t> comes;
    if (!pOperation)
    {
        double men = cSoldiers + WhoCanGo(cSide, stage);
        for (const Army& army : m_armies)
        {
            if (&army == &aArmy || army.Side != cSide || army.Is != State::kMarch || army.Why != Purpose::kHelp || (army.To != cPlace && army.To != stage) || TimeOf(army) > kComesFrom)
                continue;
            men += army.Walk.GetAlive();
            comes.push_back(army.Id);
        }
        if (Believes(cSide, cPlace, men) < kWants)
            return false;
    }
    Army* pBack = Send(cSide, Purpose::kHelp, cPlace, stage, cSoldiers, false);
    if (!pBack)
        return false;
    Dress(pBack, aArmy.Mix);
    aArmy.Walk.Stop();
    aArmy.Is = State::kHeld;
    m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(cSide) + (!pOperation ? " come too late for " : " come too late for it too, ") + NameOf(cPlace) + (!pOperation ? ". They gather at " : ": on to the others at ") + NameOf(stage) + (!pOperation ? " to take it back together" : ""));
    Operation& operation = pOperation ? *pOperation : m_operations.emplace(cSide, Operation{})->second;
    if (operation.Comes.empty() && comes.size())
        operation.Comes = std::move(comes);
    operation.Goal = cPlace;
    operation.Stage = stage;
    operation.Comes.push_back(pBack->Id);
    return true;
}

double War::HelpFor(size_t aPlace) const noexcept
{
    const auto cLord = HolderOf(aPlace);
    double men = 0.;
    for (size_t place = 0; cLord && place < BattleRoad::kPlaces; ++place)
    {
        if (place == aPlace || HolderOf(place) != cLord)
            continue;
        const BattleRoad* pRoad = BattleRoad::Of(place, aPlace);
        const double cSeconds = pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
        men += cSeconds < kHelpFrom ? kHelpPart * WhoCanGo(*cLord, place) * (1. - cSeconds / (2. * kHelpFrom)) : 0.;
    }
    return men;
}

uint32_t War::BeatenAt(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto& beaten = m_camps[aSide].Beaten;
    const auto it = beaten.find(aPlace);
    return it != beaten.end() && m_hours - it->second.second < kForgets ? it->second.first : 0;
}

double War::Draws(uint8_t aSide, size_t aGoal, uint32_t* apOwn) const noexcept
{
    constexpr double kEach = 0.03, kMostOwn = 0.3, kSlave = 0.015, kMostSlaves = 0.15;
    double own = 0., slaves = 0.;
    uint32_t count = 0;
    for (const HeldPlayer& held : m_heldPlayers)
    {
        if (held.Place == aGoal && held.Holder != aSide && SideOf(held) == std::optional<uint8_t>{aSide} && !m_freedAt.count(held.Account))
            own += 3., ++count;
    }
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.City != aGoal || captive.How != Captives::State::kHeld || captive.As == Captives::Fate::kVillager || captive.Holder == aSide)
            continue;
        if (captive.Side == aSide)
            own += IsLeaderKey(captive.Key) ? 5. : 1., ++count;
        else if (captive.Side < m_camps.size() && GetRelation(aSide, captive.Side) == Relation::kAlly)
            own += 0.5;
        else if (captive.As == Captives::Fate::kSlave && Captives::Holds(aSide, captive.Is)) // they would work for them
            slaves += 1.;
    }
    if (apOwn)
        *apOwn = count;
    return 1. + std::min(kMostOwn, own * kEach) + std::min(kMostSlaves, slaves * kSlave);
}

double War::Longs(uint8_t aSide, size_t aGoal) const noexcept
{
    if (aGoal < BattleRoad::kPlaces && BandGoal(aSide) == aGoal)
        return 6.; // that's what they gather for
    if (const auto cOwner = aGoal < BattleRoad::kPlaces ? HolderOf(aGoal) : std::nullopt; cOwner && AreArchFoes(aSide, *cOwner))
        return 2.5;
    const Heart* pHeart = HeartOf(aSide);
    return (pHeart && pHeart->Wants == aGoal ? 1.5 + pHeart->Revenge / 100. : 1.) * Draws(aSide, aGoal) * HeadDraws(aSide, aGoal);
}

std::vector<War::Decision> War::GetDecisions() const noexcept
{
    std::vector<Decision> all;
    const auto cAims = GetAims();
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (BattleSide::All()[side].Decides || IsBeaten(side))
            continue;
        Decision one{side};
        // Somebody comes for the place where the most of them live
        double people = 0.;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (HolderOf(place) != side || !(IsThreatened(place) || IsStormed(place)))
                continue;
            if (const double cLive = TownAt(place) ? PeopleOf(place) + 15. : 40.; cLive > people)
                people = cLive, one.cpWhat = "defend", one.Target = place, one.Men = Count(ReadyAt(place)), one.Seconds = 0.;
        }
        // The army of theirs that is out with the most men
        for (const Army& army : m_armies)
        {
            if (army.Side == side && army.Is == State::kMarch && army.Why == Purpose::kAttack && army.Waits <= 0. && army.To < BattleRoad::kPlaces && (!one.cpWhat || std::string_view(one.cpWhat) != "attack" || army.Walk.GetAlive() > one.Men) && people < 60.)
                one.cpWhat = "attack", one.Target = army.To, one.From = army.From, one.Men = army.Walk.GetAlive(), one.Seconds = TimeOf(army);
        }
        for (const Aimed& aim : cAims)
        {
            if (aim.Side != side || one.cpWhat || aim.Goal >= BattleRoad::kPlaces)
                continue;
            const auto it = std::find_if(m_operations.begin(), m_operations.end(), [&](const auto& acOne) { return acOne.first == side && acOne.second.Goal == aim.Goal; });
            const bool cIsCouncil = it != m_operations.end() && it->second.Talks >= 0.;
            const bool cGathers = it != m_operations.end() && it->second.Talks < 0. && it->second.Stage < BattleRoad::kPlaces;
            one.cpWhat = cIsCouncil ? "council" : cGathers ? "gather" : "attack";
            one.Target = cIsCouncil || cGathers ? it->second.Stage : aim.Goal;
            one.From = cIsCouncil || cGathers ? BattleRoad::kPlaces : aim.From;
            one.Men = aim.Men;
            one.Seconds = aim.Seconds;
        }
        for (const Army& army : m_armies)
        {
            if (!one.cpWhat && army.Side == side && army.Is == State::kMarch && army.Why == Purpose::kHelp && army.To < BattleRoad::kPlaces && army.For == side)
                one.cpWhat = "reinforce", one.Target = army.To, one.From = army.From, one.Men = army.Walk.GetAlive(), one.Seconds = TimeOf(army);
        }
        if (const size_t cSeat = SeatOf(side); !one.cpWhat && cSeat < BattleRoad::kPlaces && HolderOf(cSeat) == side)
            one.cpWhat = "recruit", one.Target = cSeat, one.Men = MoreDue(side);
        if (one.cpWhat)
            all.push_back(one);
    }
    return all;
}

uint32_t War::Fetch(size_t aTo, size_t aFrom, std::string& aWhyNot) noexcept
{
    constexpr double kSpares = 0.5; // of those who can go
    constexpr uint32_t kFetchMost = 40;
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return 0u;
    };
    const auto cOurs = aTo < BattleRoad::kPlaces ? HolderOf(aTo) : std::nullopt, cTheirs = aFrom < BattleRoad::kPlaces ? HolderOf(aFrom) : std::nullopt;
    if (!cOurs || !cTheirs || aTo == aFrom)
        return cNo("nobody knows that place");
    for (const auto& [number, issued] : m_issued) // two have asked for the same, or the server was started again
    {
        if (issued.Status == Status::kAccepted && issued.Cmd.What == Command::Kind::kReinforce && issued.Cmd.From == aFrom && issued.Cmd.Target == aTo)
            return number;
    }
    const bool cIsAlly = *cOurs != *cTheirs;
    if (cIsAlly && GetRelation(*cOurs, *cTheirs) != Relation::kAlly)
        return cNo(std::string(NameOf(aFrom)) + " isn't ours, and no friend holds it");
    if (IsThreatened(aFrom) || IsStormed(aFrom))
        return cNo("they need everybody themselves in " + std::string(NameOf(aFrom)));
    Command command{};
    command.What = Command::Kind::kReinforce;
    command.Side = *cTheirs;
    command.From = static_cast<uint8_t>(aFrom);
    command.Target = static_cast<uint8_t>(aTo);
    command.IsRecruit = cIsAlly;
    command.Count = static_cast<uint16_t>(std::min<double>(kFetchMost, std::floor(kSpares * WhoCanGo(*cTheirs, aFrom))));
    if (!command.Count)
        return cNo("nobody can be spared in " + std::string(NameOf(aFrom)));
    m_leavesFrom = aTo;
    const uint32_t cOrder = Issue(command, aWhyNot);
    m_leavesFrom.reset();
    if (cOrder)
        m_news.push_back("somebody goes from " + std::string(NameOf(aTo)) + " to " + NameOf(aFrom) + " to bring " + std::to_string(command.Count) + " men");
    return cOrder;
}

uint32_t War::MoreDue(uint8_t aSide) const noexcept
{
    uint32_t all = 0;
    const auto posts = BattleMuster::All();
    for (size_t i = 0; i < posts.size() && i < m_posts.size(); ++i)
        all += m_posts[i].MoreFor == aSide && HolderOf(posts[i].Hold) == aSide ? m_posts[i].More : 0;
    return all;
}

bool War::AskTraining(uint8_t aAsker, uint8_t aAlly, int aKind, uint32_t aCount, std::string& aAnswer) noexcept
{
    constexpr double kAsksEvery = 6.; // hours of the game between two askings of the same leader
    constexpr double kKeeps = 10.;    // soldiers' worth of gold he keeps
    const auto cNo = [&](std::string aWhy) {
        aAnswer = std::move(aWhy);
        return false;
    };
    aAnswer.clear();
    if (aAsker >= BattleSide::All().size() || aAlly >= BattleSide::All().size() || aAsker == aAlly)
        return cNo("nobody to ask");
    const std::string cName = BattleSide::All()[aAlly].cpName;
    if (GetRelation(aAsker, aAlly) != Relation::kAlly)
        return cNo(cName + " are no allies of yours");
    if (m_played.count(aAlly) || BattleSide::All()[aAlly].Decides)
        return cNo("the one who leads " + cName + " decides that himself, ask him");
    if (IsBeaten(aAlly))
        return cNo(cName + " have nothing left to train with");
    if (const auto it = m_trainAsked.find({aAsker, aAlly}); it != m_trainAsked.end() && m_hours - it->second < kAsksEvery)
        return cNo("the leader of " + cName + " has answered that not long ago, ask again later");
    m_trainAsked[{aAsker, aAlly}] = m_hours;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (HolderOf(place) == aAlly && (IsThreatened(place) || IsStormed(place)))
            return cNo(cName + " need their gold themselves, somebody comes for " + NameOf(place));
    }
    uint32_t count = std::min(aCount, kAskMost);
    if (m_treasury.IsOn())
    {
        BattleSide::Mix mix{};
        const bool cIsKind = aKind >= 0 && WarBalance::CanTrain(aAlly, aKind);
        if (cIsKind)
            mix[static_cast<size_t>(aKind)] = 100;
        const double cUsual = std::max(m_treasury.PriceOf(aAlly), 0.01), cEach = cUsual * std::max(cIsKind ? PriceFactor(aAlly, mix) : 1., 0.1);
        const double cCan = std::floor((m_treasury.Of(aAlly).Chest - kKeeps * cUsual) / cEach);
        if (cCan < 1.)
            return cNo("the chest of " + cName + " is too low for that");
        count = std::min(count, static_cast<uint32_t>(cCan));
    }
    std::string why;
    if (!TrainMore(aAlly, aKind, count, why))
        return cNo(why);
    aAnswer = "the leader of " + cName + " has " + std::to_string(MoreDue(aAlly)) + " more trained, with his own gold" + (count < aCount ? ". More he won't pay for now" : "");
    return true;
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

// Everybody has a camp in their own land at least. Whoever takes it keeps it for some days, then those who live there put up new tents beside it
void War::SetUpTents() noexcept
{
    constexpr double kTentsAgain = 5. * 24., kLeftAlone = 2.; // hours
    for (size_t place = BattleRoad::kTents; HasVillages() && place < BattleRoad::kNewCities; ++place)
    {
        City& tents = *TownAt(place);
        const uint8_t cFirst = FirstOwnerOf(place), cHas = tents.Owner;
        if (cHas == cFirst)
        {
            m_tentsLost.erase(place);
            continue;
        }
        double& since = m_tentsLost.try_emplace(place, m_hours).first->second;
        if (m_hours - since < kTentsAgain)
            continue;
        // Not in the middle of a fight, not while soldiers are on their way there, and somebody has to be left who can
        const bool cIsMarchedOn = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == place && acArmy.Is <= State::kSiege; });
        if (tents.Fight || cIsMarchedOn || IsHeld(place) || IsBeaten(cFirst) || BattleSide::All()[cFirst].Decides)
        {
            since = std::max(since, m_hours - kTentsAgain + kLeftAlone);
            continue;
        }
        // Those who held it go home, nobody dies for a few tents
        double men = 0.;
        const auto posts = BattleMuster::All();
        for (size_t i = 0; i < posts.size(); ++i)
            men += posts[i].Hold == place ? std::exchange(m_posts[i].Ready, 0.) : 0.;
        const Bond cBond = BondOf(cHas, cFirst);
        SetOwner(place, cFirst);
        m_lost.erase({cHas, place});
        BondOf(cHas, cFirst) = cBond; // no new grudge
        if (men > 0. && !IsBeaten(cHas) && SeatOf(cHas) < BattleRoad::kPlaces)
            GoHome(cHas, men);
        tents.Guards = MostGuards(place);
        tents.Quiet = std::max(tents.Quiet, 600.); // time to breathe
        tents.Ruler.reset();
        tents.RulerIn = 0.;
        m_tentsLost.erase(place);
        m_news.push_back(CalledOf(cFirst).Name + " have put up their tents again, at " + NameOf(place));
    }
}

void War::SendOut() noexcept
{
    for (uint8_t side = 0; side < m_camps.size() && m_rules.Posts.IsOn; ++side)
    {
        Camp& camp = m_camps[side];
        // Whoever has no city can't sit still, however peaceful they are
        if (!camp.IsAwake && !BattleSide::All()[side].Decides && !IsCalm(side) && !IsBeaten(side) && BattleSide::All()[side].Camp >= m_cities.size())
            Wake(side, std::nullopt);
        if (!camp.IsAwake || IsBeaten(side) || camp.Rests > 0. || m_hours < camp.ThinksAt || RaidsOf(side) >= m_rules.Posts.Raids)
            continue;
        if (Regain(side))
            continue;
        // Who has soldiers to spare, and isn't about to be attacked. Whoever is far away yet stops nobody, by then there are others
        const auto cIsClose = [&](size_t aPlace) {
            return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aPlace && acArmy.Why == Purpose::kAttack && (acArmy.Is == State::kSiege || (acArmy.Is == State::kMarch && TimeOf(acArmy) < m_rules.Posts.Stay)); });
        };
        std::vector<size_t> ready;
        const auto cIsMet = [&](size_t aPlace) { return std::any_of(m_operations.begin(), m_operations.end(), [&](const auto& acOne) { return acOne.first == side && acOne.second.Stage == aPlace; }); }; // they stand there for another attack
        // A band is enough for a farm
        // The same for a side that has little besides its city: that alone never makes it an army
        size_t has = 0;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
            has += HolderOf(i) == side;
        const double cBand = HasCity(side) && has > kFewPlaces ? MusterOf(side) : std::min<double>(kBand, MusterOf(side));
        // The longer nobody has marched, the fewer have to be there
        double& since = m_gathersSince.try_emplace(side, m_hours).first->second;
        if (RaidsOf(side))
            since = m_hours;
        const double cPart = 1. - std::clamp((m_hours - since) / kGathersFor, 0., 1.);
        // Where the soldiers gather they aren't sent out in handfuls. Whoever has no city has to do with a band
        const size_t cFront = FrontOf(side);
        const double cGathers = has <= kFewPlaces ? cBand : CountCities(side) ? std::max<double>(std::min<double>(kMarches, MusterOf(side)), cPart * std::min(kFrontReady, 0.6 * MostMenAt(static_cast<uint8_t>(std::min<size_t>(cFront, BattleRoad::kPlaces - 1))))) : MusterOf(side);
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            if (HolderOf(i) == side && WhoCanGo(side, i) >= (i == cFront ? cGathers : cBand) && !cIsMet(i) && !cIsClose(i) && !IsHeld(i) && !(TownAt(i) && TownAt(i)->Holds > 0.))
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
            if (cOwner == side || GetRelation(side, cOwner) == Relation::kAlly || HasSworn(side, cOwner) || !Launch(side, cGoal, cFrom))
                camp.Goal.reset();
        }
        else if (!IsCalm(side) && (MaySetOut(side) || !HasCity(side)) && !Raid(side, ready))
            camp.Idle += 1.;
        else if (!IsCalm(side) && (MaySetOut(side) || !HasCity(side)))
            camp.ThinksAt = m_hours + kNextAttack; // and what else is there to take
    }
}

bool War::CanBeSaved(size_t aPlace, uint32_t aAttackers) const noexcept
{
    const auto cOwner = HolderOf(aPlace);
    if (aPlace < m_cities.size() || !cOwner || !m_rules.LeadersPlan || m_played.count(*cOwner))
        return true; // nobody leaves a city alone
    double men = DefendersAt(aPlace);
    for (const Army& army : m_armies)
        men += army.To == aPlace && army.Why == Purpose::kHelp && army.Is == State::kMarch ? army.Walk.GetAlive() : 0.;
    for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
    {
        const BattleRoad* pRoad = from != aPlace && HolderOf(from) == cOwner && !IsThreatened(from) ? BattleRoad::Of(from, aPlace) : nullptr;
        men += pRoad && !IsFar(from, aPlace) && pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) <= kInTime ? std::floor(ReadyAt(from) * (1. - m_rules.Posts.AlarmStays)) : 0.;
    }
    return men >= kSavedBy * aAttackers;
}

bool War::WantsBack(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto cHolder = HolderOf(aPlace);
    return cHolder && *cHolder != aSide && m_lost.count({aSide, aPlace}) && GetRelation(aSide, *cHolder) != Relation::kAlly && !HasSworn(aSide, *cHolder) && IsAttackable(aPlace);
}

size_t War::RegainsFrom(uint8_t aSide) noexcept
{
    if (m_lost.empty() || !m_rules.LeadersPlan || m_played.count(aSide) || BattleSide::All()[aSide].Decides)
        return BattleRoad::kPlaces;
    auto& [from, until] = m_regainsFrom.try_emplace(aSide, BattleRoad::kPlaces, 0.).first->second;
    if (m_hours < until && until < m_hours + 2. && (from == BattleRoad::kPlaces || HolderOf(from) == aSide))
        return from;
    from = BattleRoad::kPlaces;
    until = m_hours + 1.;
    double most = 0.;
    const auto posts = BattleMuster::All();
    for (size_t i = 0; i < posts.size(); ++i)
    {
        if (HolderOf(posts[i].Hold) != aSide || !OpenAt(i) || MostAt(i) < kFrontFewest)
            continue;
        double weight = 0.;
        for (const auto& [lost, _] : m_lost)
        {
            const BattleRoad* pRoad = lost.first == aSide && WantsBack(aSide, lost.second) ? BattleRoad::Of(posts[i].Hold, lost.second) : nullptr;
            const double cSeconds = pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
            weight += cSeconds <= kBackFrom ? 1. / (cSeconds / 60. + 5.) : 0.;
        }
        if (weight > most)
            most = weight, from = posts[i].Hold;
    }
    return from;
}

bool War::Regain(uint8_t aSide) noexcept
{
    const BattleSide& side = BattleSide::All()[aSide];
    if (m_lost.empty() || !m_rules.LeadersPlan || m_played.count(aSide) || (side.IsNocturnal && IsDaylight()))
        return false;
    double& next = m_regainsAt.try_emplace(aSide, 0.).first->second;
    if (m_hours < next && next < m_hours + 1.)
        return false;
    next = m_hours + kBackAgain;
    const auto cTime = [&](size_t aFrom, size_t aTo) {
        const BattleRoad* pRoad = aFrom == aTo ? nullptr : BattleRoad::Of(aFrom, aTo);
        return pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
    };
    std::vector<std::pair<size_t, uint32_t>> bestFrom;
    size_t best = BattleRoad::kPlaces;
    double most = 0.;
    for (auto it = m_lost.begin(); it != m_lost.end();)
    {
        const auto [who, goal] = it->first;
        const auto cHolder = HolderOf(goal);
        if (m_hours - it->second > kWantsBack || m_hours < it->second - 1. || !cHolder || *cHolder == who || IsBeaten(who))
        {
            it = m_lost.erase(it);
            continue;
        }
        ++it;
        if (who != aSide || !WantsBack(aSide, goal) || OperationAt(aSide, goal) || SiegeAt(goal) ||
            std::any_of(m_armies.begin(), m_armies.end(), [&, to = goal](const Army& acArmy) { return acArmy.To == to && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }))
            continue;
        std::vector<std::pair<double, size_t>> closest;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            const double cSeconds = HolderOf(i) == aSide ? cTime(i, goal) : 1e9;
            if (cSeconds <= kBackFrom && !IsThreatened(i) && !IsHeld(i) && !SiegeAt(i))
                closest.emplace_back(cSeconds, i);
        }
        std::sort(closest.begin(), closest.end());
        // Those who got away from there have told how many they were
        if (!closest.empty() && !IsKnown(aSide, goal))
            Learn(aSide, goal, static_cast<double>(DefendersAt(goal)));
        const double cWants = kBackChance + 0.08 * std::min(BeatenAt(aSide, goal), 3u);
        std::vector<std::pair<size_t, uint32_t>> from;
        double men = 0., sees = 0.;
        for (size_t i = 0; i < closest.size() && from.size() < 4 && sees < cWants; ++i)
        {
            const size_t cPlace = closest[i].second;
            const double cReady = std::floor(ReadyAt(cPlace) - (cPlace < m_cities.size() ? kBackCity : kBackSmall));
            if (cReady < kFewest)
                continue;
            const uint32_t cGo = Count(std::min<double>(cReady, m_rules.Posts.Most));
            from.emplace_back(cPlace, cGo);
            men += cGo;
            sees = Believes(aSide, goal, men);
        }
        // No more than it takes, the others stay
        for (double enough = kFewest * 2.; sees >= cWants && enough < men; enough *= 1.2)
        {
            if (Believes(aSide, goal, enough) < std::min(cWants + 0.1, sees))
                continue;
            for (auto it2 = from.rbegin(); it2 != from.rend(); ++it2)
            {
                const auto cToo = static_cast<uint32_t>(std::max(0., men - enough));
                const uint32_t cLess = std::min(it2->second, cToo);
                it2->second -= cLess;
                men -= cLess;
            }
            std::erase_if(from, [](const auto& acOne) { return acOne.second < 3; });
            break;
        }
        const double cWeight = sees < cWants ? 0. : (PeopleOf(goal) + 15.) / (cTime(from.front().first, goal) / 60. + 5.) * sees * (FirstOwnerOf(goal) == aSide ? 1.5 : 1.);
        if (cWeight > most)
            most = cWeight, best = goal, bestFrom = std::move(from);
    }
    if (best == BattleRoad::kPlaces)
        return false;
    double last = 0.;
    for (const auto& [from, _] : bestFrom)
        last = std::max(last, cTime(from, best));
    uint32_t men = 0;
    std::string places;
    for (const auto& [from, go] : bestFrom)
    {
        Army* pArmy = Send(aSide, Purpose::kAttack, from, best, go, TownAt(best) && aSide == FirstOwnerOf(best), 0., last - cTime(from, best));
        if (!pArmy)
            continue;
        pArmy->For = aSide;
        Spend(aSide, go, from);
        m_setOffs.push_back({from, best, aSide, pArmy->Id, go});
        places += (men ? ", " : "") + std::string(NameOf(from));
        men += go;
    }
    if (!men)
        return false;
    m_news.push_back(TitleOf(aSide) + " wants " + NameOf(best) + " back: " + std::to_string(men) + " men go there at once, from " + places);
    m_tidings.push_back({aSide, "Orders", "We take " + std::string(NameOf(best)) + " back. " + std::to_string(men) + " men have set out from " + places + "."}); // at the War Table of that side
    m_camps[aSide].Idle = 0.;
    return true;
}

// From one place, or from several who get there together. Only where they see a chance: more soldiers come out all the time, on both sides
bool War::Raid(uint8_t aSide, const std::vector<size_t>& acReady) noexcept
{
    struct Aim
    {
        size_t Goal{};
        std::vector<std::pair<uint8_t, size_t>> From;
        double Weight{};
        uint32_t Men{}; // are enough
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
    // Without a city: one step after the other
    const bool cHasCity = HasCity(aSide);
    const Size cReach = ReachesFor(aSide);
    size_t weakest = BattleRoad::kPlaces; // and of the cities the one that can keep the fewest
    for (size_t place = 0; !cHasCity && cReach == Size::kCity && place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = HolderOf(place);
        if (SizeOf(place) == Size::kCity && cHolder && GetRelation(aSide, *cHolder) != Relation::kAlly && !HasTruce(aSide, *cHolder) && cTime(ready.front(), place) < 1e8 &&
            (weakest == BattleRoad::kPlaces || MostMenAt(static_cast<uint8_t>(place)) < MostMenAt(static_cast<uint8_t>(weakest))))
            weakest = place;
    }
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
        const Size cSize = SizeOf(goal);
        const bool cWasOurs = goal < m_cities.size() && FirstOwnerOf(goal) == aSide; // that one they want back before anything else
        if ((!cHasCity && cSize > cReach && !cWasOurs) || OperationAt(aSide, goal))
            continue;
        if (cRelation == Relation::kAlly || (BattleSide::All()[aSide].Decides && !m_played.count(aSide) && !AreArchFoes(aSide, *cOwner)) || IsBarred(aSide, *cOwner, goal) || IsSpared(aSide, *cOwner) || (!cIsTown && BattleSide::All()[*cOwner].IsPeaceful && cRelation != Relation::kEnemy) || cTime(ready.front(), goal) > 1e8 ||
            std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return (cIsVillage || acArmy.Side == aSide) && acArmy.To == goal && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }))
            continue;
        // Traders and beggars tell what they've seen there. It's not as good as what a scout says
        if (!IsKnown(aSide, goal))
            camp.Known[goal] = {std::round(DefendersAt(goal) * std::uniform_real_distribution<double>(1. - rules.Hearsay, 1. + rules.Hearsay)(m_random)), m_hours};
        std::vector<size_t> closest = ready;
        std::sort(closest.begin(), closest.end(), [&](size_t aA, size_t aB) { return cTime(aA, goal) < cTime(aB, goal); });
        // Nobody walks across all of Skyrim for it as long as there are places closer by
        if (cPlans && CountCities(aSide) && cTime(closest[0], goal) > kFarthest)
            continue;
        const auto cFriends = PartnersFor(aSide, *cOwner, goal);
        double men = 0.;
        for (const auto& [who, from] : cFriends)
            men += WhoCanGo(who, from);
        Aim aim{goal, cFriends, 0.};
        const uint32_t cBeaten = BeatenAt(aSide, goal);
        for (size_t i = 0; i < closest.size() && i < (cPlans ? std::max<size_t>(rules.Together, kPlansFrom) : rules.Together); ++i)
        {
            if (cTime(closest[i], goal) > (i ? rules.TogetherWay : 1e8))
                break;
            aim.From.insert(aim.From.begin() + i, {aSide, closest[i]});
            men += WhoCanGo(aSide, closest[i]);
            const double cSees = Believes(aSide, goal, men);
            // With everything full nobody new comes out, so they may as well go
            // Whoever has no city and has waited long with a full band takes the risk
            // and whoever leads a war goes sooner than he would without one
            const Campaign* pWar = m_rules.Diplomacy ? Shares(aSide, *cOwner, false) : nullptr;
            const double cTired = (CountCities(aSide) ? 0. : std::min(0.35, camp.Idle * 0.004)) + (pWar && (pWar->World || pWar->Lead[0] == aSide || pWar->Lead[1] == aSide) ? kWarDares : 0.);
            const double cWants = cPlans ? std::max(kWants, Dares(aSide)) + 0.08 * std::min(cBeaten, 3u) : Dares(aSide);
            // Bands that never come back bring no gold: they go where they'll surely win. The next step up they long for
            if (!cHasCity && cPlans && cSees < (cSize == Size::kSmall ? kSurely : cSize == cReach || cWasOurs ? kLongs : kWants))
                continue;
            if (m_rules.Rulers.IsOn && cSees < cWants - cTired - (men >= 0.75 * rules.Most * static_cast<double>(i + 1) ? rules.Bolder : 0.))
                continue;
            const double cPeople = cIsTown ? PeopleOf(goal) : kCampPeople * m_rules.Camps;
            aim.Weight = (cPeople + 15.) / (cTime(closest[0], goal) / 60. + 10.) * cSees * (cRelation == Relation::kEnemy ? 1. : m_rules.Covets) * (camp.Target == cOwner && camp.TargetUntil > m_hours ? m_rules.Allies.Strikes : 1.) * (Borders(aSide, goal) ? 1. : kAcross) * (goal >= BattleRoad::kFarms && goal < BattleRoad::kTowns ? kFarmDraws : 1.); // cities stay what they are after
            // Its gates want a ram: that's being made, or somebody goes there only when there's nothing better
            if (LacksRam(aSide, closest[0], goal))
            {
                if (AwaitsRam(aSide))
                    break;
                aim.Weight *= 0.3;
            }
            aim.Weight *= (goal < m_cities.size() && CountCities(aSide) && closest[0] == camp.Front ? kFrontAims : 1.) * AnswersAt(aSide, goal) * Longs(aSide, goal) * std::pow(0.6, std::min(cBeaten, 4u));
            if (!cHasCity)
            {
                aim.Weight *= cWasOurs ? 6. : cSize == cReach ? 4. : 1.;
                aim.Weight *= goal == weakest ? 4. : 1.;
                aim.Weight /= cRelation == Relation::kNeutral ? std::max(m_rules.Covets, 0.3) : 1.; // they take it from whoever has it
            }
            // No more than it takes: the others go somewhere else at the same time
            const double cLeast = cSize == Size::kCity ? kCityMen : cSize == Size::kTown ? kTownMen : kBand;
            if (cSize != Size::kSmall && men < std::min<double>(cLeast, rules.Most) && cSees < 0.8)
                continue;
            aim.Men = 0;
            for (double enough = cLeast; cPlans && enough < men * 0.9; enough *= 1.25)
            {
                if (Believes(aSide, goal, enough) < std::min(cWants + 0.15, 0.85))
                    continue;
                aim.Men = Count(enough);
                break;
            }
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
    if (uint32_t own = 0; Draws(aSide, aim.Goal, &own) > 1.05)
        m_news.push_back(std::string("the leader of ") + BattleSide::All()[aSide].cpName + " looks at " + NameOf(aim.Goal) + (own ? ": " + std::to_string(own) + " of his own are held there" : ": there are many slaves"));
    if (LacksRam(aSide, aim.Goal) && OrderRam(aSide))
    {
        m_news.push_back(std::string("the leader of ") + BattleSide::All()[aSide].cpName + " has a battering ram made for " + NameOf(aim.Goal));
        return false; // it's ready in five minutes
    }
    // A leader who plans has them meet first, at his place that is nearest to it: the others walk there, the commanders agree
    // who goes in where, and then they all march together (29/12 22:47)
    if (cPlans && FromBothSides(aSide, aim.Goal, aim.Men, ready))
    {
        camp.Idle = 0.;
        if (camp.Target == cOwner)
            camp.Target.reset();
        return true;
    }
    if (cPlans && m_rules.Councils)
    {
        Operation operation{aim.Goal, BattleRoad::kPlaces};
        operation.Men = aim.Men;
        double have = 0.;
        for (const auto& [who, from] : aim.From)
        {
            if (who != aSide)
                operation.Partners.emplace_back(who, from);
            else if (operation.Stage == BattleRoad::kPlaces)
            {
                operation.Stage = from;
                have = WhoCanGo(aSide, from);
            }
            else if (!aim.Men || have < aim.Men)
            {
                const uint32_t cSoldiers = Count(aim.Men ? std::min(WhoCanGo(aSide, from), std::max<double>(aim.Men - have, kBand)) : WhoCanGo(aSide, from));
                have += cSoldiers;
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
        for (size_t i = 0; i < behind.size() && i < kComeToo && (!aim.Men || have < aim.Men); ++i)
        {
            const size_t cFrom = behind[i].second;
            const uint32_t cSoldiers = Count(aim.Men ? std::min(WhoCanGo(aSide, cFrom), std::max<double>(aim.Men - have, kBand)) : WhoCanGo(aSide, cFrom));
            have += cSoldiers;
            Army* pArmy = cSoldiers >= kFewest ? Send(aSide, Purpose::kHelp, cFrom, operation.Stage, cSoldiers, false) : nullptr;
            if (!pArmy)
                continue;
            Spend(aSide, cSoldiers, cFrom);
            m_setOffs.push_back({cFrom, operation.Stage, aSide, pArmy->Id, cSoldiers});
            operation.Comes.push_back(pArmy->Id);
        }
        if (operation.Stage != BattleRoad::kPlaces)
        {
            m_news.push_back(TitleOf(aSide) + " wants " + NameOf(aim.Goal) + ": his commanders meet at " + NameOf(operation.Stage) + " first" +
                             (operation.Comes.empty() ? "" : ", men from " + std::to_string(operation.Comes.size()) + " more of his places are on their way there"));
            m_operations.emplace(aSide, std::move(operation));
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
        const uint32_t cSoldiers = Count(aim.Men && who == aSide ? std::min<double>(aim.Men, WhoCanGo(who, from)) : WhoCanGo(who, from));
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
    const Mind cMind = Settled(aSide, {}, ToldMind(aSide));
    if (cMind.Mercy == Mind::Yield::kNone)
        council.Lines.push_back("No prisoners. Nobody walks away from this.");
    else if (cMind.Goes == Mind::First::kTake)
        council.Lines.push_back("Take them alive wherever you can. Who kneels is worth more than who bleeds.");
    else
        council.Lines.push_back("Whoever throws down his sword is spared. Bind him and go on.");
    if (cMind.People == Mind::Folk::kSpare)
        council.Lines.push_back("Leave the people alone, we fight soldiers.");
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
                            : !cOwner || *cOwner == cSide || GetRelation(cSide, *cOwner) == Relation::kAlly || IsBarred(cSide, *cOwner, operation.Goal) || !IsAttackable(operation.Goal) ? "there's nobody to fight there now"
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
                if (WhoCanGo(cSide, operation.Stage) < kFewest)
                {
                    m_news.push_back(std::string("too few of ") + BattleSide::All()[cSide].cpName + " are ready at " + NameOf(operation.Stage) + ", no council, nobody marches on " + NameOf(operation.Goal));
                    it = m_operations.erase(it);
                    continue;
                }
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
        const uint32_t cSoldiers = Count(operation.Men ? std::min<double>(operation.Men * 1.15, WhoCanGo(cSide, operation.Stage)) : WhoCanGo(cSide, operation.Stage));
        std::vector<uint8_t> cVia = OnTheWay(cSide, operation.Stage, operation.Goal, cSoldiers);
        const bool cTakesAlong = !cVia.empty();
        if (const auto cWay = cTakesAlong ? std::nullopt : PickWay(cSide, operation.Stage, operation.Goal, cSoldiers))
            cVia = cWay->Via;
        Army* pArmy = cSoldiers >= kFewest && RaidsOf(cSide) < m_rules.Posts.Raids ? Send(cSide, Purpose::kAttack, operation.Stage, operation.Goal, cSoldiers, TownAt(operation.Goal) && cSide == FirstOwnerOf(operation.Goal), 0., 0., 0, cVia) : nullptr;
        if (!pArmy)
            m_news.push_back(std::string("too few of ") + BattleSide::All()[cSide].cpName + " are left at " + NameOf(operation.Stage) + ", nobody marches on " + NameOf(operation.Goal));
        else
        {
            pArmy->For = cSide;
            pArmy->Plan.Via = pArmy->Via;
            if (!cVia.empty() && !cTakesAlong)
                m_news.push_back(TitleOf(cSide) + " has them go to " + NameOf(operation.Goal) + OverText(cVia, operation.Goal));
            else if (!cVia.empty())
            {
                std::string over;
                for (size_t i = 0; i < cVia.size(); ++i)
                    over += (i ? i + 1 < cVia.size() ? ", " : " and " : "") + std::string(NameOf(cVia[i]));
                m_news.push_back(TitleOf(cSide) + " has them take " + over + " on the way to " + NameOf(operation.Goal));
            }
            if (!operation.Partners.empty())
                pArmy->Plan.Way = BattlePlan::How::kWaitForOthers;
            Spend(cSide, cSoldiers, operation.Stage);
            m_setOffs.push_back({operation.Stage, operation.Goal, cSide, pArmy->Id, cSoldiers});
            const double cOurs = cTime(operation.Stage, operation.Goal);
            for (const auto& [who, from] : operation.Partners)
            {
                if (HolderOf(from) != who || !GoesAlong(who, cSide, *cOwner))
                    continue;
                const uint32_t cTheirs = Count(WhoCanGo(who, from));
                Army* pHelp = cTheirs >= kFewest ? Send(who, Purpose::kAttack, from, operation.Goal, cTheirs, TownAt(operation.Goal) && who == FirstOwnerOf(operation.Goal), 0., std::max(0., cOurs - cTime(from, operation.Goal))) : nullptr;
                if (!pHelp)
                    continue;
                pHelp->For = cSide;
                pHelp->Plan.Way = BattlePlan::How::kWaitForOthers;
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
        if (other == aSide || other == aAgainst || !m_camps[other].IsAwake || IsCalm(other) || !GoesAlong(other, aSide, aAgainst) ||
            RaidsOf(other) >= m_rules.Posts.Raids)
            continue;
        std::optional<std::pair<double, size_t>> best;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            const BattleRoad* pRoad = HolderOf(i) == other && i != aGoal && WhoCanGo(other, i) >= (m_rules.Diplomacy ? kComesAlong : m_rules.Posts.Enough) && !IsThreatened(i) && !IsHeld(i) ? BattleRoad::Of(i, aGoal) : nullptr;
            const double cSeconds = pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
            if (cSeconds <= m_rules.Posts.PartnerWay * (m_rules.Diplomacy ? 2. : 1.) && (!best || cSeconds < best->first))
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
    if (const auto it = m_leads.find(aSide); it != m_leads.end() && it->second.Chosen && HolderOf(*it->second.Chosen) == aSide)
        return *it->second.Chosen;
    const auto& grounds = BattleGround::All();
    size_t seat = BattleRoad::kPlaces;
    for (size_t i = 0; i < m_cities.size(); ++i)
    {
        if (m_cities[i].Owner != aSide)
            continue;
        if (grounds[i].Side == aSide)
            return i;
        if (seat >= m_cities.size() || PeopleMost(i) > PeopleMost(seat))
            seat = i;
    }
    if (seat < m_cities.size())
        return seat;
    if (m_camps[aSide].IsStanding)
        return BattleSide::All()[aSide].Camp;
    for (const size_t cPlace : Towns())
    {
        if (TownAt(cPlace)->Owner == aSide && (seat >= BattleRoad::kPlaces || PeopleMost(cPlace) > PeopleMost(seat)))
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
    const double cLandless = HomeGold(aSide); // above 0 only without a city
    if (cLandless > 0.)
        here *= 1. + (m_rules.Money.SmallTimes - 1.) * NeedsHelp(aSide);
    const double cChest = m_treasury.Of(aSide).Chest;
    // A city with hardly anybody left in it makes nobody poorer than he was without one
    const double cLeast = cLandless > 0. ? cLandless : m_rules.Diplomacy && CountCities(aSide) && !BattleSide::All()[aSide].Decides ? LandlessGold() : 0.;
    m_treasury.Earn(aSide, cHours, here, cLandless > 0. ? 0. : cAll, cLeast, !camp.IsAwake);
    PayLevies(aSide, m_treasury.Of(aSide).Chest - cChest);
    if (m_rules.Diplomacy && !camp.IsAwake && m_treasury.Of(aSide).Chest < WorldWarGold())
        m_treasury.Of(aSide).Chest += std::max(0., HomeGold(aSide) * cHours);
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
        if (captive.City == aFrom && captive.Holder == cSide && !captive.Offer && IsForUse(captive) && captive.Is >= Captives::Kind::kSoldier && captive.Since >= aSince)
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
    // Of the last quarter every third, or as the winner is known for
    const Mind cMind = MindAt(aPlace, aWinner);
    const Yields cYields = YieldsTo(cMind);
    uint32_t count = 0, kept = 0;
    for (uint32_t i = 0; i < Count(aSoldiers * cYields.From); ++i)
        count += std::uniform_real_distribution<double>(0., 1.)(m_random) < cYields.Chance;
    for (uint32_t i = 0; i < std::min(count, Count(m_rules.Prison.InBattle * cYields.Most)); ++i)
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

// ---- What they care for ----------------------------------------------------------------------------------------------------

namespace
{
// Whoever wants them alive holds back, and somebody who knows that nobody is spared doesn't
constexpr double kNothingToLose = 1.1;

double MightOf(const War::Mind& acMind) noexcept
{
    return acMind.Goes == War::Mind::First::kKill ? 1.05 : acMind.Goes == War::Mind::First::kTake ? 0.85 : 1.;
}

War::Mind OwnMind(uint8_t aSide) noexcept
{
    using Mind = War::Mind;
    const std::string_view cKey = BattleSide::All()[aSide].cpKey;
    const bool cIsWild = cKey == "forsworn" || cKey == "bandits" || cKey == "argonians";
    const bool cTakes = cKey == "thalmor" || cKey == "darkelves" || cKey == "vampires"; // for their cells, their mines and their cattle
    Mind mind{};
    mind.Goes = cIsWild ? Mind::First::kKill : cTakes ? Mind::First::kTake : Mind::First::kPoints;
    mind.Mercy = cKey == "bandits" ? Mind::Yield::kNone : Mind::Yield::kSpare;
    mind.People = BattleSide::All()[aSide].IsPeaceful && cKey != "vampires" ? Mind::Folk::kSpare : cTakes ? Mind::Folk::kTake : Mind::Folk::kNone;
    return mind; // Heads stays kOwn: whoever falls into their hands is arrested, and they look for him once they know where he is
}
} // namespace

void War::SetMind(uint8_t aSide, const Mind& acMind, const std::string& acPlayer) noexcept
{
    if (aSide >= BattleSide::All().size() || ToldMind(aSide) == acMind)
        return;
    if (acMind == Mind{})
        m_minds.erase(aSide);
    else
        m_minds[aSide] = acMind;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    static constexpr const char* s_goes[] = {"their commanders decide what comes first", "the points come first", "whoever fights them comes first", "as many as they can are taken alive"};
    static constexpr const char* s_mercy[] = {"", ", whoever gives up is spared", ", nobody is spared"};
    static constexpr const char* s_folk[] = {"", ", the people are left alone", ", the people are taken along", ", the people aren't spared either"};
    static constexpr const char* s_heads[] = {"", ", they look for the enemy's leaders and bring them in alive", ", the enemy's leaders are left alone"};
    m_news.push_back(std::string("from now on ") + BattleSide::All()[aSide].cpName + " fight like this: " + s_goes[static_cast<size_t>(acMind.Goes)] + s_mercy[static_cast<size_t>(acMind.Mercy)] + s_folk[static_cast<size_t>(acMind.People)] + s_heads[std::min<size_t>(static_cast<size_t>(acMind.Heads), 2)]);
}

War::Mind War::ToldMind(uint8_t aSide) const noexcept
{
    const auto it = m_minds.find(aSide);
    return it == m_minds.end() ? Mind{} : it->second;
}

War::Mind War::Settled(uint8_t aSide, const Mind& acTold, const Mind& acUsual) const noexcept
{
    const Mind cOwn = OwnMind(aSide);
    Mind mind{};
    mind.Goes = acTold.Goes != Mind::First::kOwn ? acTold.Goes : acUsual.Goes != Mind::First::kOwn ? acUsual.Goes : cOwn.Goes;
    mind.Mercy = acTold.Mercy != Mind::Yield::kOwn ? acTold.Mercy : acUsual.Mercy != Mind::Yield::kOwn ? acUsual.Mercy : cOwn.Mercy;
    mind.People = acTold.People != Mind::Folk::kOwn ? acTold.People : acUsual.People != Mind::Folk::kOwn ? acUsual.People : cOwn.People;
    mind.Heads = acTold.Heads != Mind::Head::kOwn ? acTold.Heads : acUsual.Heads != Mind::Head::kOwn ? acUsual.Heads : cOwn.Heads;
    // Somebody who keeps no captives can't take any
    if (!Captives::Holds(aSide, Captives::Kind::kSoldier) && mind.Goes == Mind::First::kTake)
        mind.Goes = Mind::First::kPoints;
    if (!Captives::Holds(aSide, Captives::Kind::kPerson) && mind.People == Mind::Folk::kTake)
        mind.People = Mind::Folk::kSpare;
    return mind;
}

War::Mind War::MindAt(size_t aPlace, uint8_t aSide) const noexcept
{
    if (aSide >= BattleSide::All().size())
        return {Mind::First::kPoints, Mind::Yield::kSpare, Mind::Folk::kNone};
    // The largest of those who are there for it, or were a moment ago
    const Army* pBest = nullptr;
    for (const Army& army : m_armies)
    {
        if (army.To == aPlace && army.For == aSide && army.Why == Purpose::kAttack && army.Is != State::kField && (!pBest || std::pair(army.Is == State::kSiege, army.Sent) > std::pair(pBest->Is == State::kSiege, pBest->Sent)))
            pBest = &army;
    }
    Mind mind = pBest ? Settled(aSide, pBest->Plan.Minds, pBest->Usual) : Settled(aSide, {}, ToldMind(aSide));
    // Whoever fights beside a player ties people up, unless they were told to kill them
    if (pBest && pBest->IsFriend && mind.People == Mind::Folk::kNone && pBest->Plan.Minds.People == Mind::Folk::kOwn && pBest->Usual.People == Mind::Folk::kOwn && Captives::Holds(aSide, Captives::Kind::kPerson))
        mind.People = Mind::Folk::kTake;
    return mind;
}

War::Yields War::YieldsTo(const Mind& acMind) noexcept
{
    if (acMind.Mercy == Mind::Yield::kNone)
        return {0., 1000, 0., 0., 0.};
    if (acMind.Goes == Mind::First::kTake)
        return {0.5, 2, 0.6, 0.3, 2.5};
    return acMind.Goes == Mind::First::kKill ? Yields{0.2, 3, 0.25, 0.05, 1.} : Yields{};
}

// Some of those who were outside when the place fell
size_t War::TakeOne(Captives::Captive aWho, size_t aPlace, uint8_t aWinner, uint8_t aLoser) noexcept
{
    aWho.Side = aLoser;
    aWho.Holder = aWinner;
    aWho.Home = aPlace;
    return LockUp(std::move(aWho), aPlace);
}

namespace
{
// Of those who could be taken from a place that falls, which part a side's leader takes when nobody tells them anything.
// Harsh ones take all they may, hard ones half, a fair one few, and who is honorable or merciful none
double SlaveTaste(uint8_t aSide) noexcept
{
    const std::string_view cKey = BattleSide::All()[aSide].cpKey;
    if (cKey == "thalmor" || cKey == "vampires" || cKey == "bandits")
        return 1.; // Elenwen, Lord Harkon
    if (cKey == "forsworn" || cKey == "redguards" || cKey == "orcs")
        return 0.5; // Madanach, Kematu, Chief Burguk
    if (cKey == "darkelves")
        return 0.25; // Lleril Morvayn: "work for a debt", and not much of it
    return 0.; // Tullius, Ulfric, Balgruuf, Scouts-Many-Marshes, Isran, Carcette. The Dragonborn only when he says so
}
} // namespace

std::string War::CalledByKey(const std::string& acKey) const noexcept
{
    Captives::Captive one{};
    one.Key = acKey;
    return JailedOf(one).Name;
}

void War::TakeSlaves(size_t aPlace, uint8_t aWinner, uint8_t aLoser) noexcept
{
    const auto it = m_outside.find(aPlace);
    if (!m_rules.Prison.IsOn || aWinner == aLoser || aWinner >= BattleSide::All().size() || it == m_outside.end())
        return;
    // What was said wins over character: by the orders of the army that took it, or for the whole side
    Mind::Folk said = ToldMind(aWinner).People;
    for (const Army& army : m_armies)
    {
        if (army.To != aPlace || army.For != aWinner || army.Why != Purpose::kAttack)
            continue;
        if (army.Plan.Minds.People != Mind::Folk::kOwn)
            said = army.Plan.Minds.People;
        else if (army.Usual.People != Mind::Folk::kOwn)
            said = army.Usual.People;
    }
    const double cPart = said == Mind::Folk::kTake ? 1. : said == Mind::Folk::kOwn ? SlaveTaste(aWinner) : 0.;
    const auto cWanted = static_cast<uint32_t>(std::ceil(FolkToTake(aPlace) * cPart));
    if (!cWanted)
        return;
    std::vector<Captives::Captive> people = it->second;
    std::shuffle(people.begin(), people.end(), m_random);
    std::string names;
    uint32_t taken = 0;
    for (size_t i = 0; i < people.size() && taken < cWanted; ++i)
    {
        Captives::Captive one = people[i];
        one.Side = aLoser;
        one.Holder = aWinner;
        one.Home = aPlace;
        one.As = Captives::Fate::kSlave;
        const std::string cKey = one.Key;
        if (LockUp(std::move(one), aPlace) >= BattleRoad::kPlaces)
            continue;
        ++taken;
        names += (names.empty() ? "" : ", ") + CalledByKey(cKey);
    }
    if (!taken)
        return;
    const std::string cThere = NameOf(aPlace), cWho = CalledOf(aWinner).Name;
    const std::string cHow = std::to_string(taken) + (taken == 1 ? " person of " : " people of ") + cThere;
    m_tidings.push_back({aWinner, "Slaves", cThere + " is yours. " + cHow + " work for you as slaves now: " + names + "."});
    m_tidings.push_back({aLoser, "Captives", cWho + " took " + cHow + " as slaves: " + names + ". Free them to bring them home."});
    m_news.push_back(cWho + " took " + cHow + " as slaves: " + names);
}

// ---- Commanders who wait ---------------------------------------------------------------------------------------------------

uint32_t War::WaitHere(uint32_t aArmy, double aHours, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    Change change{};
    change.Hours = std::clamp(std::isfinite(aHours) ? aHours : 0., 0.25, kMostRest);
    if (const Army* pArmy = Find(aArmy))
        change.Plan = pArmy->Plan;
    return RideAfter(aArmy, std::move(change), acPlayer, aWhyNot);
}

void War::Rest(double aSeconds) noexcept
{
    const double cHours = aSeconds * m_timeScale / 3600.;
    for (Army& army : m_armies)
    {
        if (army.Is != State::kMarch || army.Waits > 0.)
            continue;
        if (m_hours - army.RestDay >= 24.)
        {
            army.RestDay = m_hours;
            army.Rested = 0.;
        }
        // Their commander rules the field: told to wait, he goes in all the same when it is the moment
        if (army.Rests > 0. && Strikes(army))
        {
            army.Rests = 0.;
            army.HasCamped = true;
            army.Walk.Halt(false);
            army.Says = std::string("Why wait? This is the moment. On to ") + NameOf(army.To) + "!";
            m_news.push_back("the commander of " + std::to_string(army.Walk.GetAlive()) + " " + MenOf(army.Side) + " does not wait and goes in at " + NameOf(army.To));
        }
        // Up to where their plan says they wait
        if (army.Plan.Hours && !army.HasCamped && army.Why == Purpose::kAttack && army.Walk.IsOn() && army.Walk.GetRoad().GetLength() - army.Walk.GetWay() < kCampsAt)
        {
            army.HasCamped = true;
            army.Rests = std::min<double>(army.Plan.Hours, kMostRest - army.Rested);
            if (army.Rests > 0.)
                army.Says = std::string("We camp in front of ") + NameOf(army.To) + " for " + HoursText(army.Rests) + ", then we go in.";
        }
        // Where they meet the others, for as long as it takes
        const auto cRally = m_rallies.find(army.Rally);
        const bool cGathers = army.Rally && cRally != m_rallies.end() && cRally->second.Is != Rally::State::kStorms; // called off: until the courier is there
        const bool cMeets = cGathers && army.Walk.GetWay() >= army.MeetsAt;
        if (cGathers)
            army.HasCamped = true; // that's their camp
        army.Awaits = std::max(0., army.Awaits - aSeconds);
        const bool cWaits = army.Rests > 0. || cMeets || army.Lags || army.IsWorking || army.Awaits > 0.;
        army.Walk.Halt(cWaits);
        if (army.Rests <= 0.)
            continue;
        army.Rested += cHours;
        army.Rests = army.Rested >= kMostRest ? 0. : army.Rests - cHours;
        if (army.Rests > 0.)
            continue;
        army.Rests = 0.;
        if (cMeets)
            continue;
        army.Walk.Halt(false);
        army.Says = std::string("We have waited long enough. On to ") + NameOf(army.To) + "!";
        m_news.push_back(std::to_string(army.Walk.GetAlive()) + " " + MenOf(army.Side) + " have waited long enough and go on to " + NameOf(army.To));
    }
    for (auto it = m_heldUntil.begin(); it != m_heldUntil.end();)
    {
        const auto cHeld = m_held.find(it->first);
        if (cHeld != m_held.end() && m_hours < it->second)
        {
            ++it;
            continue;
        }
        if (cHeld != m_held.end())
        {
            m_held.erase(cHeld);
            m_news.push_back(std::string("the commander at ") + NameOf(it->first) + " has held it as long as he was told, he decides for himself again");
        }
        it = m_heldUntil.erase(it);
    }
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
        if (release.Why == Captives::Reason::kDied && release.Who.As == Captives::Fate::kSlave)
            m_diedAt.emplace_back(release.Who.Holder, m_hours);
        // A soldier fights again, with whoever is left of their side
        if (release.Who.Is >= Captives::Kind::kSoldier && release.Why != Captives::Reason::kDied && !IsBeaten(release.Who.Side))
            GoHome(release.Who.Side, 1.);
        m_released.push_back(std::move(release));
    }
    std::vector<std::string> friends;
    for (const Captives::Captive& captive : m_captives.All())
    {
        if (captive.How != Captives::State::kWalks && !(captive.How == Captives::State::kLed && captive.Side == captive.Holder) && (captive.Side == captive.Holder ? !IsDeposedKey(captive.Key) : GetRelation(captive.Side, captive.Holder) == Relation::kAlly))
            friends.push_back(captive.Key);
    }
    for (const std::string& key : friends)
        m_captives.Free(key, HoursTo(m_captives.Find(key)->City, m_captives.Find(key)->Home));
    KeepMarket(aHours);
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
    return Settle(aAttackers, WorthOfAttackers(aCity), aDefenders, WorthOf(TroopsAt(aCity), TownAt(aCity)->Owner));
}

double War::WorthOfAttackers(size_t aPlace) const noexcept
{
    double men = 0., worth = 0.;
    const auto cTroops = TroopsAt(aPlace);
    for (const Troop& troop : cTroops)
    {
        const double cMen = troop.IsHome ? 0. : WarMix::Count(troop.Men);
        men += cMen;
        worth += cMen * WarMix::Worth(troop.Side, troop.Gear, troop.Men, cTroops.front().Men, true);
    }
    return men > 0. ? worth / men : 1.;
}

// ---- Who they are ----------------------------------------------------------------------------------------------------------

void War::AddTo(size_t aPlace, uint8_t aSide, const BattleSide::Mix& acMix, double aMen) noexcept
{
    if (aPlace >= BattleRoad::kPlaces || aMen <= 0.)
        return;
    const auto it = m_stock.find(aPlace);
    const double cThere = ReadyAt(aPlace), cWere = it != m_stock.end() && it->second.first == aSide ? WarMix::Count(it->second.second) : 0.;
    WarMix::Men men = cWere > 0. ? it->second.second : WarMix::Of(WarMix::Usual(aSide), cThere);
    for (double& one : men)
        one *= cWere > 0. ? cThere / cWere : 1.;
    const BattleSide::Mix cMore = WarMix::Fit(aSide, acMix);
    // One kind alone can be more than there may be in an army
    WarMix::Add(men, WarMix::Of(!WarMix::IsEmpty(cMore) ? cMore : !WarMix::IsEmpty(acMix) ? acMix : WarMix::Usual(aSide), aMen));
    m_stock[aPlace] = {aSide, men};
}

BattleSide::Mix War::StockAt(size_t aPlace) const noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    if (!cHolder)
        return {};
    if (*cHolder == BattleSide::Find("dragonborn")) // 31/12: sword and shield, or a bow
    {
        WarMix::Men men{};
        men[0] = 6., men[WarMix::kBow] = 4.;
        return WarMix::Parts(men);
    }
    const auto it = m_stock.find(aPlace);
    return it != m_stock.end() && it->second.first == *cHolder && WarMix::Count(it->second.second) > 0. ? WarMix::Parts(it->second.second) : WarMix::Usual(*cHolder);
}

BattleSide::Mix War::MixOf(uint8_t aSide, size_t aPlace, bool aAttacks) const noexcept
{
    if (!aAttacks && HolderOf(aPlace) == aSide)
        return StockAt(aPlace);
    WarMix::Men men{};
    for (const Army& army : m_armies)
    {
        if (army.To == aPlace && army.Is == State::kSiege && (army.Side == aSide || army.For == aSide))
            WarMix::Add(men, WarMix::Of(army.Mix, army.Left.value_or(army.Walk.GetAlive())));
    }
    return WarMix::Count(men) > 0. ? WarMix::Parts(men) : WarMix::Usual(aSide);
}

std::string War::TitleOf(uint8_t aSide) noexcept
{
    const BattleSide& side = BattleSide::All()[aSide];
    if (const std::string_view cKey = side.cpKey; cKey == "stormcloaks" || cKey == "argonians" || cKey == "vampires")
        return cKey == "stormcloaks" ? "the Jarl of Windhelm" : cKey == "argonians" ? "the Elder of the Argonians" : "the Vampire Lord";
    return side.Decides ? std::string("the Dragonborn") : std::string("the ") + WarRanks::Of(aSide, WarRanks::kLeader) + " of " + side.cpName;
}

// A place that won and has no commander: one of its best takes over. Nobody rises in rank otherwise (2/1/2027)
void War::FillCommand(size_t aPlace) noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    const double cMen = std::floor(ReadyAt(aPlace));
    if (!cHolder || cMen < 1.)
        return;
    m_stock[aPlace] = {*cHolder, WarMix::Of(StockAt(aPlace), cMen)};
    if (const auto it = m_leaderless.find(aPlace); it != m_leaderless.end() && it->second)
    {
        const uint32_t cUp = std::min(it->second, static_cast<uint32_t>(std::floor(m_stock[aPlace].second[5])));
        it->second -= cUp;
        if (cUp)
            m_news.push_back(std::to_string(cUp) + " " + WarRanks::Of(*cHolder, WarRanks::kElite) + (cUp == 1 ? "" : "s") + " at " + NameOf(aPlace) + (cUp == 1 ? " takes" : " take") + " over as " + WarRanks::Of(*cHolder, WarRanks::kCommander));
    }
}

War::Army* War::Dress(Army* apArmy, const BattleSide::Mix& acMix) noexcept
{
    if (apArmy && !WarMix::IsEmpty(acMix))
    {
        apArmy->Mix = acMix;
        apArmy->Walk.SetMix(acMix);
        LineUp(*apArmy);
    }
    return apArmy;
}

std::vector<War::Troop> War::TroopsAt(size_t aPlace) const noexcept
{
    std::vector<Troop> troops;
    const auto cOwner = HolderOf(aPlace);
    if (!cOwner)
        return troops;
    troops.push_back({*cOwner, *cOwner, m_treasury.GearOf(*cOwner), WarMix::Of(StockAt(aPlace), CountDefenders(aPlace)), 1., true});
    for (const Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege)
            continue;
        const auto cLead = m_leads.find(army.Side);
        const bool cIsLed = cLead != m_leads.end() && cLead->second.Is == Seat::State::kWithArmy && cLead->second.Army == army.Id;
        troops.push_back({army.For, army.Side, m_treasury.IsOn() ? army.Gear : uint8_t{0}, WarMix::Of(army.Mix, army.Left.value_or(army.Walk.GetAlive())), cIsLed ? 1.15 : 1., false}); // they fight better with him
    }
    return troops;
}

std::vector<War::Troop> War::TroopsIn(const Field& acField) const noexcept
{
    std::vector<Troop> troops;
    for (const Army& army : m_armies)
    {
        if (army.Is == State::kField && army.Field == acField.Id)
            troops.push_back({static_cast<uint8_t>(army.Half), army.Side, m_treasury.IsOn() ? army.Gear : uint8_t{0}, WarMix::Of(army.Mix, army.Left.value_or(army.Walk.GetAlive())), 1., false});
    }
    return troops;
}

double War::StrengthOf(const std::vector<Troop>& acTroops, uint8_t aFor) noexcept
{
    WarMix::Men foes{};
    for (const Troop& troop : acTroops)
    {
        if (troop.For != aFor)
            WarMix::Add(foes, troop.Men);
    }
    double men = 0., strength = 0.;
    for (const Troop& troop : acTroops)
    {
        const double cMen = troop.For == aFor ? WarMix::Count(troop.Men) : 0.;
        men += cMen;
        strength += cMen > 0. ? cMen * troop.Led * WarMix::Strength(troop.Side, troop.Gear, troop.Men, foes, !troop.IsHome) : 0.;
    }
    return men > 0. ? strength / men : 1.;
}

double War::WorthOf(const std::vector<Troop>& acTroops, uint8_t aFor) noexcept
{
    return std::sqrt(StrengthOf(acTroops, aFor));
}

double War::WorthOf(const Army& acArmy, bool aAttacks, const WarMix::Men& acFoes) const noexcept
{
    return WarMix::Worth(acArmy.Side, m_treasury.IsOn() ? acArmy.Gear : uint8_t{0}, WarMix::Of(acArmy.Mix, 100.), acFoes, aAttacks);
}

double War::WorthAt(size_t aPlace, bool aAttacks, const WarMix::Men& acFoes) const noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    return cHolder ? WarMix::Worth(*cHolder, m_treasury.GearOf(*cHolder), WarMix::Of(StockAt(aPlace), 100.), acFoes, aAttacks) : 1.;
}

double War::ForceOf(const Army& acArmy) const noexcept
{
    const uint32_t cMen = acArmy.Is == State::kSiege ? acArmy.Left.value_or(acArmy.Walk.GetAlive()) : acArmy.Walk.GetAlive();
    return cMen * WorthOf(acArmy, true, acArmy.To < BattleRoad::kPlaces ? WarMix::Of(StockAt(acArmy.To), 100.) : WarMix::Men{});
}

double War::ForceAt(size_t aPlace) const noexcept
{
    return aPlace < BattleRoad::kPlaces ? (DefendersAt(aPlace) + HelpFor(aPlace)) * WorthAt(aPlace) : 0.;
}

War::Passing War::Weighs(const Army& acArmy, size_t aPlace, bool aIsSent) const noexcept
{
    const uint32_t cMen = acArmy.Walk.GetAlive();
    const double cOurs = cMen * WorthOf(acArmy, true, WarMix::Of(StockAt(aPlace), 100.));
    // Behind walls they want more than stand inside, a village they overrun
    const double cTheirs = (DefendersAt(aPlace) + HelpFor(aPlace)) * WorthAt(aPlace, false, WarMix::Of(acArmy.Mix, 100.)) * (aPlace < m_cities.size() ? 1.2 : 0.8);
    if (cTheirs <= 0.)
        return Passing::kTake;
    if (!aIsSent && cMen < (DefendersAt(aPlace) + HelpFor(aPlace)) * (aPlace < m_cities.size() ? 1.2 : 0.8)) // better men alone don't make up for it
        return Passing::kTooStrong;
    // How their leader feels, and what kind of a man their commander is himself
    const std::string cMood = MoodOf(acArmy.Side);
    double wants = aIsSent ? 1.6 : cMood == "careful" ? 1.3 : cMood == "vengeful" ? 0.9 : 1.;
    if (const auto cLeads = OfficerIn(acArmy.Id, 0))
        wants *= 0.9 + 0.1 * (cLeads->Id % 3);
    if (cOurs < wants * cTheirs)
        return Passing::kTooStrong;
    // Those who'd be left have to do for the place they were sent to, if all of them would
    const double cLeft = std::sqrt(std::max(0., 1. - std::pow(cTheirs / cOurs, 2.)));
    if (acArmy.Why == Purpose::kAttack && acArmy.To < BattleRoad::kPlaces && acArmy.To != aPlace)
    {
        const double cGoal = ForceAt(acArmy.To), cForce = ForceOf(acArmy);
        if (cGoal > 0. && cForce >= cGoal && cForce * cLeft < 0.9 * cGoal)
            return Passing::kTooDear;
    }
    return Passing::kTake;
}

double War::PriceFactor(uint8_t aSide, const BattleSide::Mix& acMix) const noexcept
{
    return m_treasury.PriceOf(aSide, acMix) / std::max(m_treasury.PriceOf(aSide), 0.001);
}

double War::PriceOfKind(uint8_t aSide, uint8_t aKind) const noexcept
{
    return m_treasury.GetRules().Fighter / 24. * WarBalance::Gold(aSide, aKind, m_treasury.GearOf(aSide));
}

namespace
{
// How fast a fight goes doesn't hang on how good both sides are, only on who is better
void Even(std::vector<Struggle::Force>& aForces) noexcept
{
    double men = 0., sum = 0.;
    for (const Struggle::Force& force : aForces)
    {
        men += force.Men;
        sum += force.Men * std::log(std::max(force.Strength, 0.01));
    }
    for (Struggle::Force& force : aForces)
        force.Strength /= men > 0. ? std::exp(sum / men) : 1.;
}
} // namespace

// What lies in the middle of another place belongs to whoever has that one, and the men who came home there stand with the others
void War::KeepParts() noexcept
{
    for (size_t place = BattleRoad::kVillages; HasVillages() && place < BattleRoad::kPlaces; ++place)
    {
        const size_t cWhole = PartOf(place);
        City* pPart = cWhole != place ? TownAt(place) : nullptr;
        const City* pWhole = pPart ? TownAt(cWhole) : nullptr;
        if (!pWhole)
            continue;
        const auto posts = BattleMuster::All();
        const auto cPost = [&](size_t aPlace) { return static_cast<size_t>(std::find_if(posts.begin(), posts.end(), [&](const BattleMuster& acPost) { return acPost.Hold == aPlace; }) - posts.begin()); };
        const size_t cFrom = cPost(place), cTo = cPost(cWhole);
        if (pPart->Owner == pWhole->Owner && cFrom < m_posts.size() && cTo < m_posts.size() && m_posts[cFrom].Ready >= 1.)
        {
            const double cMen = m_posts[cFrom].Ready;
            AddTo(cWhole, pWhole->Owner, StockAt(place), cMen);
            m_posts[cTo].Ready += cMen;
            m_posts[cFrom].Ready = 0.;
        }
        if (pPart->Owner == pWhole->Owner)
            continue;
        m_news.push_back(std::string(NameOf(place)) + " goes with " + NameOf(cWhole) + ", to " + BattleSide::TheMen(pWhole->Owner));
        pPart->Owner = pWhole->Owner;
        pPart->Again = 0.;
        pPart->IsCalled = false;
        pPart->Guests.clear();
        pPart->Ruler.reset();
        if (cFrom < m_posts.size())
            m_posts[cFrom] = {};
    }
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
    const bool cHeSits = LeaderAt(cBefore).Is == Seat::State::kSits && SeatOf(cBefore) == aCity;
    const std::optional<uint8_t> cRuled = city.Ruler;
    city.Owner = aSide;
    city.Again = 0.;
    city.IsCalled = false;
    city.Guests.clear();
    city.Ruler.reset(); // the Jarl comes back when it's their own city again
    m_lost.erase({aSide, aCity});
    m_lost[{cBefore, aCity}] = m_hours;
    Wound(cBefore, aSide, 1., true);
    CountPlace(aSide, cBefore);
    Regard(cBefore, aSide, -5., CalledOf(aSide).Name + " took " + NameOf(aCity));
    if (m_rules.Diplomacy && aCity < m_cities.size() && CountHeld(aSide) * 5 >= BattleRoad::kPlaces * 2) // too big for everybody's taste
    {
        for (uint8_t other = 0; other < m_camps.size(); ++other)
        {
            if (other != aSide && other != cBefore && !IsBeaten(other) && GetRelation(other, aSide) != Relation::kEnemy)
                Regard(other, aSide, -5., CalledOf(aSide).Name + " grows too big");
        }
    }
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
    // A player's side took it in a battle: its leader gets out with what's left of them, and has to be run down
    if (cHeSits && !(m_flightMen && m_played.count(aSide) && LeaderFlees(cBefore, aSide, aCity, *m_flightMen)))
        HeadFalls(cBefore, aSide, aCity);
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

double War::NeedsHelp(uint8_t aSide) const noexcept
{
    constexpr double kFew = 4., kEach = 0.1, kLeast = 0.2; // places with all of it, less with each one more, and what's left in the end
    return std::clamp(1. - (static_cast<double>(CountHeld(aSide)) - kFew) * kEach, kLeast, 1.);
}

double War::HomeGold(uint8_t aSide) const noexcept
{
    if (!m_rules.Posts.IsOn)
        return m_rules.Money.Least;
    double makes = 0.;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        makes += HolderOf(i) == aSide ? PerMinute(i) : 0.;
    constexpr double kRich = 6000.; // whoever has that much in the chest gets nothing more (the Dragonborn's side had 41,000 after 24 days, with nothing to buy for it)
    return CountCities(aSide) || makes <= 0. || m_treasury.Of(aSide).Chest > kRich ? 0. : LandlessGold() * NeedsHelp(aSide);
}

double War::LandlessGold() const noexcept
{
    return m_rules.Money.Landless * m_rules.Money.Fighter / 24. * WarBalance::kUsualGold / 24.;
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
    const size_t cWhere = IsLeaderKey(cKey) ? aCity : LockUp(std::move(ruler), aCity, true); // he leads the side too, and they have him already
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
    LeaderEnded(acKey, aIsDead);
    const auto it = std::find_if(m_arrests.begin(), m_arrests.end(), [&](const Arrest& acArrest) { return acArrest.Key == acKey; });
    if (it == m_arrests.end())
        return;
    if (!aIsDead)
        m_exiles.push_back({it->Side, it->Number, it->City});
    m_news.push_back(std::string("the ruler who was taken at ") + NameOf(it->City) + (aIsDead ? " died as a prisoner" : " is free again"));
    m_arrests.erase(it);
}

// The new leader does what he can, with all he knows: an army when he thinks it can win, gold when that is taken, or a few men at night
std::optional<uint8_t> War::SideOf(const HeldPlayer& acHeld) const noexcept
{
    if (acHeld.Side < m_camps.size())
        return acHeld.Side;
    const auto it = m_commands.find(acHeld.Account);
    return it == m_commands.end() ? std::nullopt : std::optional<uint8_t>{it->second};
}

// Players of theirs in an enemy's jail or mine come first: their leader marches on the place when he dares to, and pays for them
// when he doesn't. He hears of it a little later than it happened, sooner by the captive's own bird
void War::FreePlayers() noexcept
{
    constexpr double kHears = 0.5, kAgain = 3.; // hours
    std::erase_if(m_freeTries, [&](const auto& acOne) { return !HeldAt(acOne.first); });
    std::erase_if(m_freedAt, [&](const auto& acOne) { return acOne.second <= m_hours; });
    for (const HeldPlayer& held : m_heldPlayers)
    {
        const auto cSide = SideOf(held);
        const auto [it, cIsNew] = m_freeTries.try_emplace(held.Account, m_hours + kHears);
        if (cIsNew || m_hours < it->second || !cSide || *cSide == held.Holder || held.Holder >= m_camps.size() || held.Place >= BattleRoad::kPlaces || IsBeaten(*cSide) || m_freedAt.count(held.Account))
            continue;
        if (!IsRescueOn(*cSide) || std::any_of(m_thieves.begin(), m_thieves.end(), [&](const Thief& acOne) {
                return acOne.Side == *cSide && acOne.Place == held.Place && (acOne.Is == Thief::State::kTravels || acOne.Is == Thief::State::kSneaks);
            }))
            continue;
        it->second = m_hours + kAgain;
        const uint8_t cHolder = held.Holder;
        const size_t cJail = held.Place;
        const std::string cThem = BattleSide::All()[*cSide].cpName;
        // Men are on the way there already, and enough of them to have a chance
        uint32_t coming = 0;
        for (const Army& army : m_armies)
        {
            if (army.Side == *cSide && army.To == cJail && army.Why == Purpose::kAttack && army.Is <= State::kSiege)
                coming += army.Walk.GetAlive();
        }
        if (coming && coming * 2 >= DefendersAt(cJail))
            continue;
        Camp& camp = m_camps[*cSide];
        const bool cCanMarch = !BattleSide::All()[*cSide].IsPeaceful && IsAttackable(cJail) && HolderOf(cJail) == cHolder && !HasTruce(*cSide, cHolder);
        if (cCanMarch && Believes(*cSide, cJail) >= Dares(*cSide))
        {
            camp.IsAwake = true;
            camp.Goal = cJail;
            m_news.push_back(cThem + " want their own back from the " + (held.IsMine ? "mine" : "jail") + " of " + NameOf(cJail) + ", they get ready to march on it");
            continue;
        }
        double& chest = m_treasury.Of(*cSide).Chest;
        const double cAsked = PlayerPrice(held.Account);
        const double cPays = std::min(chest, cAsked); // all he has, when it isn't enough: they rather take a third than wait, not for a commander
        if (m_treasury.IsOn() && cPays * (cAsked > m_rules.PlayerRansom ? 1. : 3.) >= cAsked)
        {
            chest -= cPays;
            m_treasury.Of(cHolder).Chest += cPays;
            m_freed.push_back({held.Account, true});
            m_freedAt[held.Account] = m_hours + 1.;
            m_news.push_back(cThem + " bought one of their own free from " + BattleSide::All()[cHolder].cpName);
        }
    }
}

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

int War::GiftPoints(uint8_t aSide, const std::string& acPlayer, double aGold) noexcept
{
    constexpr int kMostADay = 4;
    if (aSide >= m_camps.size() || acPlayer.empty() || !(aGold >= 250.) || (m_goldGiven.size() >= kMostStandings && !m_goldGiven.count({aSide, acPlayer})))
        return 0;
    auto& [day, points] = m_goldGiven[{aSide, acPlayer}];
    if (const double cToday = std::floor(m_hours / 24.); day != cToday)
        day = cToday, points = 0;
    const int cGets = static_cast<int>(std::min(std::floor(aGold / 250.), static_cast<double>(kMostADay - points)));
    points += cGets;
    return cGets;
}

// Nobody is angry for ever. Those who decide for themselves count that on their own
void War::FadeStandings(double aFrom) noexcept
{
    const int cDays = static_cast<int>(std::clamp(std::floor(m_hours / 24.) - std::floor(aFrom / 24.), 0., 100.));
    for (auto& [who, value] : m_standings)
    {
        if (cDays && value < 0 && !BattleSide::All()[who.first].Decides)
            value = static_cast<int8_t>(std::min(0, value + cDays));
    }
}

std::optional<double> War::OnMurder(size_t aCity, const std::string& acPlayer, int aMinds) noexcept
{
    const City* const cpTown = TownAt(aCity);
    if (!cpTown || acPlayer.empty() || cpTown->Fight)
        return std::nullopt;
    const uint8_t cSide = cpTown->Owner;
    double& chest = m_treasury.Of(cSide).Chest;
    const double cLost = m_treasury.IsOn() ? std::clamp(chest, 0., m_rules.MurderCosts) : 0.;
    chest -= cLost;
    AddStanding(cSide, acPlayer, aMinds);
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
    CountPoints(aPlace, acBefore, acNow);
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

const War::Bond& War::BondBetween(uint8_t aOne, uint8_t aOther) const noexcept
{
    static const Bond s_none{};
    const auto it = m_bonds.find({std::min(aOne, aOther), std::max(aOne, aOther)});
    return it == m_bonds.end() ? s_none : it->second;
}

War::Relation War::GetRelation(uint8_t aOne, uint8_t aOther) const noexcept
{
    if (aOne == aOther)
        return Relation::kAlly;
    // In a war whoever joined the same half counts as a friend, and everybody on the other one as an enemy
    if (!m_campaigns.empty())
    {
        if (Shares(aOne, aOther, true))
            return Relation::kAlly;
        if (Shares(aOne, aOther, false))
            return Relation::kEnemy;
    }
    return BondBetween(aOne, aOther).Is;
}

double War::GetFeelings(uint8_t aOne, uint8_t aOther) const noexcept
{
    return aOne == aOther ? 100. : BondBetween(aOne, aOther).Feelings;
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

void War::BringCloser(uint8_t aOne, uint8_t aOther, double aBy, const std::string& acWhy) noexcept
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
        Regard(aOne, aOther, bond.Closer++ ? aBy / 2. : aBy, acWhy);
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
    if (aSide >= m_camps.size() || acPlayer.empty() || acPlayer.find_first_of("\r\n\t") != std::string::npos || (m_standings.size() >= kMostStandings && !m_standings.count({aSide, acPlayer})))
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
        if (HasSworn(aFrom, aTo) || m_hours - GetSince(aFrom, aTo) < kTiredAfter)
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
    chance *= Relents(aFrom, aTo);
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
        Regard(cEnvoy.From, cEnvoy.To, kRefused, "an envoy went home with a no");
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
    chance = std::clamp(chance, 0., 0.95) * Relents(aOther, aSide);
    reply.IsYes = std::uniform_real_distribution<double>(0., 1.)(m_random) < chance;
    reply.Why = reply.IsYes ? (aWants == Relation::kAlly ? "they stand together from now on" : "there is peace")
                            : AreArchFoes(aSide, aOther) ? "they are your sworn enemies" : aWants == Relation::kNeutral ? "they are not done with this war" : friendOfTheirs ? "they are friends of " + CalledOf(*friendOfTheirs).Name : cFeelings < 15. ? "they do not know them well enough" : "they want to wait";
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
        BringCloser(one, other, m_rules.Allies.Envoy, "their envoys talked about their enemies");
    }
    // When only two friends are left in all of Skyrim it's over with that, one side can have all of it
    std::set<uint8_t> owners;
    for (const City& city : m_cities)
        owners.insert(city.Owner);
    if (owners.size() == 2 && BondBetween(*owners.begin(), *owners.rbegin()).Is == Relation::kAlly)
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
            Regard(side, aAttacker, rules.HurtsFriend, CalledOf(aAttacker).Name + " attacked " + CalledOf(aOwner).Name + ", their friends");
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
            BringCloser(side, aAttacker, rules.SameEnemy, "both fought " + CalledOf(aOwner).Name);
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
        GoHome(army.Side, cLeft, BattleRoad::kPlaces, army.Mix);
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
        GoHome(army.Side, left, BattleRoad::kPlaces, army.Mix);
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
    return aOne != aOther && (HasSworn(aOne, aOther) || IsCalm(aOne, aOther));
}

double War::GetSince(uint8_t aOne, uint8_t aOther) const noexcept
{
    return aOne == aOther ? 0. : BondBetween(aOne, aOther).Since;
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
    return HidesIn(acArmy) || (BattleSide::All()[acArmy.Side].IsNocturnal && acArmy.Is == State::kMarch && acArmy.Walk.IsOn() && DarkFor(m_clock, acArmy.Walk.GetRoad().GetLength() - acArmy.Walk.GetWay() < kCloseBy) <= 0.);
}

double War::TimeOf(const Army& acArmy) const noexcept
{
    if (acArmy.Is != State::kMarch || !acArmy.Walk.IsOn())
        return 0.;
    const double cPace = std::max(m_rules.Road.Pace, 1.), cHours = m_timeScale / 3600.; // of the game in a second
    double left = std::max(0., acArmy.Walk.GetRoad().GetLength() - m_rules.Road.Doorstep - acArmy.Walk.GetWay()) / cPace;
    const double cRests = (std::max(acArmy.Rests, 0.) + (acArmy.Plan.Hours && !acArmy.HasCamped && acArmy.Why == Purpose::kAttack ? std::min<double>(acArmy.Plan.Hours, kMostRest) : 0.)) / cHours;
    if (!BattleSide::All()[acArmy.Side].IsNocturnal)
        return acArmy.Waits + cRests + left;
    const double cClose = (kCloseBy - m_rules.Road.Doorstep) / cPace;
    double time = acArmy.Waits + cRests, hour = std::fmod(m_clock + time * cHours, 24.);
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
    while (!id || id == m_lastId || Find(id) || std::any_of(m_officers.begin(), m_officers.end(), [&](const auto& acOne) { return acOne.Army == id; }))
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

War::Army* War::Send(uint8_t aSide, Purpose aWhy, size_t aFrom, size_t aTo, uint32_t aSoldiers, bool aIsFriend, double aWay, double aWaits, uint32_t aId, const std::vector<uint8_t>& acVia) noexcept
{
    const BattleRoad* pOver = acVia.empty() ? nullptr : BattleRoad::Along(aFrom, acVia, aTo);
    const BattleRoad* pRoad = pOver ? pOver : BattleRoad::Of(aFrom, aTo);
    if (!pRoad || !aSoldiers || aSide >= BattleSide::All().size())
        return nullptr;
    Army& army = m_armies.emplace_back();
    army.Id = aId ? aId & kIds : NewId();
    army.Start = aFrom;
    army.Side = army.For = aSide;
    army.Why = aWhy;
    army.From = aFrom;
    army.To = aTo;
    if (pOver)
        army.Via = acVia;
    army.IsFriend = aIsFriend;
    army.Sent = Count(aSoldiers);
    army.Waits = aWaits;
    army.Usual = ToldMind(aSide);
    March::Rules rules = m_rules.Road;
    rules.Riders = aIsFriend || aSide != 0 ? 0 : m_rules.Riders; // only the Legion's raiders have horses
    rules.HasMages = BattleSide::All()[aSide].HasMages;
    army.Gear = GearOf(aSide);
    rules.Better = static_cast<float>(BetterOf(aSide));
    rules.HasCaptains = true;
    rules.HasLord = BattleSide::All()[aSide].IsNocturnal;
    rules.Mix = army.Mix = aFrom < BattleRoad::kPlaces && HolderOf(aFrom) == aSide ? StockAt(aFrom) : WarMix::Usual(aSide);
    const uint32_t cRiders = (rules.Riders + rules.PerGroup - 1) / std::max(rules.PerGroup, 1u) * rules.PerGroup;
    if (const uint32_t cId = army.Id; !aId && m_rules.Posts.IsOn && army.Sent > cRiders)
        rules.Platoons = Line(aSide, aFrom, army.Sent - cRiders, army.Mix, cId);
    army.Walk.Start(*pRoad, rules, army.Sent, std::clamp(aWay, 0., pRoad->GetLength()), m_random());
    LineUp(army);
    std::ostringstream text;
    text << army.Sent << " " << BattleSide::All()[aSide].cpMen << " leave " << NameOf(aFrom) << " for " << NameOf(aTo) << " to " << (aWhy == Purpose::kAttack ? "attack it" : aWhy == Purpose::kHelp ? "help it" : aWhy == Purpose::kMeet ? "meet somebody on the way" : "go home") << ", " << std::lround(TimeOf(army) / 60.) << " min on foot, number "
         << army.Id;
    if (aWhy == Purpose::kAttack)
    {
        const uint32_t cId = army.Id;
        MakeWar(aSide, aTo);
        m_news.push_back(text.str());
        return Find(cId); // a war calls others back, and so on
    }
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
    if (cHasCouncil && LacksRam(aSide, cGoal) && (AwaitsRam(aSide) || OrderRam(aSide)))
    {
        if (!camp.WaitsSince)
            m_news.push_back(std::string("the ruler of ") + BattleSide::All()[aSide].cpName + " waits for a battering ram before he goes to " + NameOf(cGoal));
        camp.WaitsSince = camp.WaitsSince.value_or(m_hours);
        if (m_hours - *camp.WaitsSince < m_rules.Rulers.Waits)
            return false;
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
    // The same scouts come back every few hours: it's only news when something is different there (31/12: a quarter of all lines)
    const auto cKnown = m_camps[aSide].Known.find(aPlace);
    const bool cIsSame = cKnown != m_camps[aSide].Known.end() && m_hours - cKnown->second.At < 24. && std::abs(cKnown->second.Men - std::max(aMen, 0.)) < 3.;
    m_camps[aSide].Known[aPlace] = {std::max(aMen, 0.), m_hours};
    if (cIsSame)
        return;
    m_news.push_back(std::string("a scout of ") + BattleSide::All()[aSide].cpName + " is back, about " + std::to_string(std::lround(aMen)) + " at " + NameOf(aPlace));
}

double War::Dares(uint8_t aSide) const noexcept
{
    const Heart* pHeart = HeartOf(aSide);
    const double cHeart = pHeart ? 0.12 * pHeart->Fear / 100. - 0.1 * pHeart->Revenge / 100. : 0.;
    return std::max(0.05, m_rules.Rulers.Dares + m_rules.Rulers.Careful * m_treasury.Of(aSide).Thrift + (m_hours < m_camps[aSide].SoreUntil ? m_rules.Rulers.Sore : 0.) + cHeart);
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
        // Everybody knows how many come out there in the meantime, until the army is there, and from how many places they could go themselves
        double march = -1.;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            if (const auto* pRoad = HolderOf(i) == aSide ? BattleRoad::Of(i, aPlace) : nullptr)
            {
                const double cMinutes = pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) / 60.;
                march = march < 0. ? cMinutes : std::min(march, cMinutes);
            }
        }
        const double cSince = std::max(march, 0.) + (IsKnown(aSide, aPlace) ? (m_hours - m_camps[aSide].Known.at(aPlace).At) * 60. / std::max(m_timeScale, 0.01) : 0.);
        // A city that somebody comes for calls out as many of its guards again (CallOutGuards)
        const double cCalled = aPlace < m_cities.size() ? cGuards : 0.;
        there = cCalled + std::min<double>(m_rules.Posts.Most + cGuards + m_rules.Warned, (IsKnown(aSide, aPlace) ? there : m_rules.Warned + cGuards + (aPlace < m_cities.size() ? 1. : 0.4) * kUsual) + cSince * PerMinute(aPlace));
        for (size_t i = 0; !aMen && i < BattleRoad::kPlaces; ++i)
            men = HolderOf(i) == aSide && BattleRoad::Of(i, aPlace) ? std::max(men, WhoCanGo(aSide, i)) : men;
        men = aMen.value_or(men);
        there += HelpFor(aPlace);
    }
    BattleSide::Mix mine = WarMix::Usual(aSide);
    double most = 0.;
    for (size_t i = 0; m_rules.Posts.IsOn && i < BattleRoad::kPlaces; ++i)
    {
        if (HolderOf(i) == aSide && BattleRoad::Of(i, aPlace) && WhoCanGo(aSide, i) > most)
            most = WhoCanGo(aSide, i), mine = StockAt(i);
    }
    // Who stands there exactly only a spy sees
    const WarMix::Men cOurs = WarMix::Of(mine, 100.), cTheirs = WarMix::Of(Watches(aSide, aPlace) ? StockAt(aPlace) : WarMix::Usual(*cLord), 100.);
    // Hours in front of a gate that swords don't open, under everybody's bows
    constexpr double kWithoutRam = 1.7;
    const double cThere = there * (LacksRam(aSide, aPlace) ? kWithoutRam : 1.), cStrong = men * WarMix::Worth(aSide, m_treasury.GearOf(aSide), cOurs, cTheirs, true), cHold = cThere * WarMix::Worth(*cLord, m_treasury.GearOf(*cLord), cTheirs, cOurs, false);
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

void War::Retreat(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aSoldiers, const BattleSide::Mix& acMix) noexcept
{
    const BattleSide::Mix cMix = acMix;
    if (aSoldiers && !IsBeaten(aSide) && !Dress(Send(aSide, Purpose::kHome, aFrom, aTo, aSoldiers, false), cMix))
        GoHome(aSide, aSoldiers, BattleRoad::kPlaces, cMix);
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
    GoForKey(aSide);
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
    FadeStandings(m_hours - aHours);
    for (auto& [side, saving] : m_saves)
    {
        if (saving.IsThere || !SavingOf(side) || m_treasury.Of(side).Chest < saving.Gold)
            continue;
        saving.IsThere = true;
        m_news.push_back(std::string(BattleSide::All()[side].cpName) + " have saved up " + std::to_string(static_cast<int>(saving.Gold)) + " gold");
    }
    for (const uint8_t cSide : m_played.Pass(m_hours))
        m_news.push_back(TitleOf(cSide) + " leads them again, nobody at the War Table has said anything for a day");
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
    PassBusy(aHours);
    KeepCaptives(aHours);
    for (const Helped& cOne : TakeHelped())
        Thank(cOne.Helper, cOne.Side, cOne.Place, cOne.Fought, cOne.Fell, cOne.HasHeld);
    Negotiate(aHours);
    TrySpies(aHours);
    Rebuild(aHours);
    MoveLeaders(aHours);
    FreeRulers();
    FreePlayers();
    PlanRescues();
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
        if (aWhy == Purpose::kAttack && HasSworn(cWho, cOther))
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
        GoHome(pArmy->Side, pArmy->Walk.GetAlive(), BattleRoad::kPlaces, pArmy->Mix);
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
            if (!cIsOnTheRoad(army) || (army.Why == Purpose::kHome && !IsKeen(army)) || army.Passed.count(field.Id))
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
                const bool cIsMeant = one->Hunts == other->Id || other->Hunts == one->Id || IsKeen(*one) || IsKeen(*other);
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
                Regard(first.Side, second.Side, kFoughtOnTheRoad, "they fought on the road");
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
            Regard(winner.Side, loser.Side, kFoughtOnTheRoad, "they fought on the road");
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
    // Who fell, and where nobody saw it some of those who lead
    if (m_rules.Posts.IsOn && cLeft)
    {
        const uint32_t cWere = std::max(1u, aArmy.Walk.GetAlive());
        const double cLost = aArmy.Walk.CountBodies() || cLeft >= cWere ? 0. : 1. - static_cast<double>(cLeft) / cWere;
        std::vector<uint32_t> dead;
        for (const Named& one : m_officers)
        {
            if (one.Army == aArmy.Id && (!aArmy.Walk.IsPlatoonLed(one.Slot) || std::uniform_real_distribution<double>(0., 1.)(m_random) < cLost * 0.5))
                dead.push_back(one.Id);
        }
        for (const uint32_t cId : dead)
            Falls(cId, PlaceNear(BattleRoad::Place{aArmy.Walk.GetRoad().At(cWay)}));
    }
    March::Rules rules = m_rules.Road;
    rules.HasMages = BattleSide::All()[aArmy.Side].HasMages;
    rules.Mix = aArmy.Mix;
    rules.Better = static_cast<float>(m_camps[aArmy.Side].Better);
    rules.HasCaptains = aArmy.Walk.CountCaptains() != 0;
    rules.HasLord = aArmy.Walk.HasLord();
    if (cLeft)
    {
        aArmy.Walk.Start(aArmy.Walk.GetRoad(), rules, cLeft, cWay, m_random());
        if (m_rules.Posts.IsOn)
            NameThem(aArmy);
    }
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

void War::FightInFields(double aSeconds) noexcept
{
    for (Field& field : m_fields)
    {
        field.Since += aSeconds;
        field.How.Due += aSeconds;
        for (; field.How.Due >= Struggle::kStep && !field.Winner; field.How.Due -= Struggle::kStep)
        {
            const auto cTroops = TroopsIn(field);
            std::vector<Struggle::Force> forces{{field.Sides[0], CountIn(field, 0), StrengthOf(cTroops, 0)}, {field.Sides[1], CountIn(field, 1), StrengthOf(cTroops, 1)}};
            Even(forces);
            const auto cLosses = field.How.Step(m_rules.Battles, forces, {}, m_random);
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

void War::SeeFields(double aX, double aY) noexcept
{
    constexpr double kSeen = 9000.;
    std::erase_if(m_fields, [&](const Field& acField) {
        if (acField.Winner || std::hypot(acField.At.X - aX, acField.At.Y - aY) > kSeen)
            return false;
        for (Army& army : m_armies)
        {
            if (army.Is != State::kField || army.Field != acField.Id)
                continue;
            army.Is = State::kMarch;
            army.Field = 0;
            Regroup(army);
        }
        return true;
    });
}

void War::EndField(Field& aField) noexcept
{
    m_news.push_back(BattleSide::TheMen(aField.Sides[*aField.Winner]) + " have won on the road after " + std::to_string(std::lround(aField.Since / 60.)) + " min, " + std::to_string(CountIn(aField, *aField.Winner)) + " of " + std::to_string(aField.Came[*aField.Winner]) + " are left, and " + std::to_string(CountIn(aField, 1 - *aField.Winner)) + " of " +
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
        Army* pHome = aMen && !IsBeaten(acArmy.Side) ? Dress(Send(acArmy.Side, Purpose::kHome, acArmy.To, acArmy.From, aMen, false, aBack), acArmy.Mix) : nullptr;
        if (!pHome)
            GoHome(acArmy.Side, aMen, acArmy.From, acArmy.Mix);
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
        if (!army.Via.empty() && army.Via.back() >= BattleRoad::kInto)
            continue; // not the way they're expected
        const size_t cComes = army.Via.empty() ? army.From : army.Via.back(); // the last piece of their road is from there
        if (army.IsMet || army.Why != Purpose::kAttack || army.Is != State::kMarch || army.Waits > 0. || !army.Walk.IsOn() || army.Walk.AreHiding() || TimeOf(army) > m_rules.Posts.OutWay)
            continue;
        const auto cOwner = HolderOf(army.To);
        if (!cOwner || *cOwner == army.Side || SiegeAt(army.To) || !BattleRoad::Of(army.To, cComes) || TimeOf(army) < m_rules.Posts.OutWay / 4.)
            continue;
        army.IsMet = true;
        // Everybody who gets there at the same time
        double theirs = 0.;
        for (const Army& other : m_armies)
            theirs += other.To == army.To && other.Why == Purpose::kAttack && other.Is == State::kMarch && TimeOf(other) < m_rules.Posts.OutWay * 1.2 ? other.Walk.GetAlive() * WorthOf(other, true) : 0.;
        const double cReady = std::floor(ReadyAt(army.To));
        if (cReady < 40. || cReady * WorthAt(army.To, true, WarMix::Of(army.Mix, 100.)) < m_rules.Posts.OutAt * theirs || part(m_random) >= m_rules.Posts.GoesOut)
            continue;
        for (Army& other : m_armies)
            other.IsMet = other.IsMet || (other.To == army.To && other.Why == Purpose::kAttack && other.Is == State::kMarch && TimeOf(other) < m_rules.Posts.OutWay * 1.2);
        if (Army* pOut = Send(*cOwner, Purpose::kMeet, army.To, cComes, Count(cReady), false))
        {
            pOut->Hunts = army.Id;
            Spend(*cOwner, cReady, army.To);
            m_setOffs.push_back({army.To, cComes, *cOwner, pOut->Id, Count(cReady)});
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
        if (!IsBeaten(army.Side) && !Dress(Send(army.Side, Purpose::kHome, army.To, army.From, cMen, false, cBack), army.Mix))
            GoHome(army.Side, cMen, army.From, army.Mix);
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

static const char* AnswerTo(War::Missive::Ask aAsk) noexcept
{
    switch (aAsk)
    {
    case War::Missive::Ask::kRetreat: return "come home";
    case War::Missive::Ask::kReinforcements: return "more men are on their way";
    case War::Missive::Ask::kCarriage: return "a carriage is on its way to you";
    case War::Missive::Ask::kRescue: return "hold out, men are coming for you";
    default: return "";
    }
}

War::Missive War::Sight(const Army& acArmy) const noexcept
{
    Missive report{};
    report.Army = acArmy.Id;
    report.Side = acArmy.Side;
    report.Target = acArmy.To;
    report.Men = acArmy.Is == State::kMarch ? acArmy.Walk.GetAlive() : acArmy.Left.value_or(acArmy.Walk.GetAlive());
    report.Lost = acArmy.Sent > report.Men ? acArmy.Sent - report.Men : 0;
    if (const auto cWhere = WhereIs(acArmy.Id))
    {
        report.X = cWhere->X, report.Y = cWhere->Y, report.Z = cWhere->Z;
        report.Near = PlaceNear(*cWhere);
    }
    if (const auto cOwner = HolderOf(acArmy.To))
        report.Foe = *cOwner;
    report.Foes = TownAt(acArmy.To) ? DefendersAt(acArmy.To) : 0;
    if (acArmy.Is == State::kSiege)
    {
        for (const Flagpole& flag : FlagsAt(acArmy.To))
            report.Taken += flag.Side == acArmy.For;
    }
    return report;
}

uint32_t War::Fly(Missive aReport, double& aBirdIn) noexcept
{
    const auto cSeat = MiddleOf(SeatOf(aReport.Side));
    const double cAway = cSeat ? std::hypot(cSeat->X - aReport.X, cSeat->Y - aReport.Y) : 0.;
    aReport.Id = ++m_lastReport;
    aReport.Is = Missive::State::kFlying;
    aReport.Seconds = aReport.All = cAway / (kBirdPace * std::max(m_rules.Road.Pace, 1.)) + 5.;
    aReport.ToX = cSeat ? cSeat->X : aReport.X, aReport.ToY = cSeat ? cSeat->Y : aReport.Y, aReport.ToZ = cSeat ? cSeat->Z : aReport.Z;
    aReport.Dies = std::uniform_real_distribution<double>(0., 1.)(m_random) < kBirdLost;
    aBirdIn = aReport.Dies ? kNewBird : aReport.Seconds * 2. + 60.;
    m_reports.push_back(std::move(aReport));
    return m_lastReport;
}

void War::Birds(double aSeconds) noexcept
{
    // Whose jail or mine belongs to his own side now, or to a friend of it, is free. Where nobody knows his side: to an enemy of
    // those who hold him
    for (const HeldPlayer& held : m_heldPlayers)
    {
        const auto cOwner = held.Place < BattleRoad::kPlaces ? HolderOf(held.Place) : std::nullopt;
        if (!cOwner || *cOwner == held.Holder || held.Holder >= m_camps.size() || m_freedAt.count(held.Account))
            continue;
        const auto cSide = SideOf(held);
        if (cSide ? *cOwner != *cSide && GetRelation(*cOwner, *cSide) != Relation::kAlly : GetRelation(*cOwner, held.Holder) != Relation::kEnemy)
            continue;
        m_news.push_back(std::string(NameOf(held.Place)) + " is in the hands of " + BattleSide::All()[*cOwner].cpName + ": whoever " + BattleSide::TheMen(held.Holder) + " held there is free");
        m_freed.push_back({held.Account, false});
        m_freedAt[held.Account] = m_hours + 1.;
    }
    if (!m_rules.Birds)
        return;
    for (Army& army : m_armies)
        army.BirdIn = std::max(0., army.BirdIn - aSeconds);
    for (auto& [_, bird] : m_birds)
        bird.first = std::max(0., bird.first - aSeconds);
    if ((m_birdsIn -= aSeconds) <= 0.)
    {
        m_birdsIn = kBirdLooks;
        for (Army& army : m_armies)
        {
            if (army.Why != Purpose::kAttack || army.Is > State::kSiege || army.Is == State::kField || !army.Walk.IsOn() || army.BirdIn > 0. || army.Deal || army.Waits > 0.)
                continue;
            // A player who leads them sends his own when he wants to
            if (std::any_of(m_issued.begin(), m_issued.end(), [&](const auto& acOne) { return acOne.second.Army == army.Id && !acOne.second.Cmd.To.empty(); }))
                continue;
            // Somebody is on the way to them with what they should do: he waits for that
            if (std::any_of(m_riding.begin(), m_riding.end(), [&](const auto& acOne) { return acOne.second.Army == army.Id; }))
                continue;
            Missive report = Sight(army);
            const bool cIsClose = army.Is == State::kSiege || TimeOf(army) < m_rules.Posts.SeenAt;
            // Whoever stands at the same walls for the same side, or for its friends, fights with him
            const uint32_t cTogether = report.Men + std::accumulate(m_armies.begin(), m_armies.end(), 0u, [&](uint32_t aSum, const Army& acOther) {
                const bool cIsWithHim = acOther.Id != army.Id && acOther.To == army.To && acOther.Why == Purpose::kAttack && acOther.Is == State::kSiege && acOther.Walk.IsOn() && (acOther.For == army.For || GetRelation(acOther.For, army.For) == Relation::kAlly);
                return aSum + (cIsWithHim ? acOther.Left.value_or(acOther.Walk.GetAlive()) : 0u);
            });
            const bool cHelpComes = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acOther) {
                return acOther.Id != army.Id && acOther.To == army.To && acOther.Why == Purpose::kAttack && acOther.Is == State::kMarch && acOther.Walk.IsOn() && (acOther.Side == army.Side || GetRelation(acOther.Side, army.Side) == Relation::kAlly);
            });
            if (army.Is == State::kSiege && army.Sent && report.Men * 2 <= army.Sent && !report.Taken && cTogether <= report.Foes * 1.5 && army.Plan.Back == BattlePlan::FallBack::kNever && !cHelpComes &&
                !(army.Asked & (1 << static_cast<int>(Missive::Ask::kRetreat))))
            {
                report.What = Missive::Ask::kRetreat;
                report.Text = "Half my men are down and we hold nothing here. Let us fall back.";
            }
            else if (cIsClose && report.Foes > cTogether * kOutnumbered && !cHelpComes && !(army.Asked & (1 << static_cast<int>(Missive::Ask::kReinforcements))))
            {
                report.What = Missive::Ask::kReinforcements;
                report.Count = Count(report.Foes * 1.5) - cTogether;
                report.Text = "They are " + std::to_string(report.Foes) + ", we are " + std::to_string(cTogether) + ". Send " + std::to_string(report.Count) + " more, or we break on them.";
            }
            else
                continue;
            army.Asked |= static_cast<uint8_t>(1 << static_cast<int>(report.What));
            const Missive::Ask cWhat = report.What;
            const size_t cNear = report.Near;
            Fly(std::move(report), army.BirdIn);
            m_news.push_back(std::string("the commander of ") + BattleSide::TheMen(army.Side) + " near " + NameOf(cNear < BattleRoad::kPlaces ? cNear : army.To) + " sends his bird to his leader: he " +
                             (cWhat == Missive::Ask::kRetreat ? "wants to fall back" : "asks for more men"));
        }
    }
    for (Missive& report : m_reports)
    {
        if (report.Is == Missive::State::kFlying)
        {
            if ((report.Seconds -= aSeconds) > 0.)
                continue;
            report.Seconds = 0.;
            report.Is = report.Dies ? Missive::State::kKilled : Missive::State::kWaits;
            if (report.Dies)
                m_news.push_back(std::string("a bird of ") + BattleSide::All()[report.Side].cpName + " never gets to its leader");
        }
        else
            report.Seconds += aSeconds;
        // Nobody of theirs sits at the table, or nobody there says anything: their leader does
        if (report.Is == Missive::State::kWaits && (!m_played.count(report.Side) || report.Seconds >= kAnswersIn))
            Answer(report);
    }
    std::erase_if(m_reports, [](const Missive& acReport) { return acReport.Is > Missive::State::kWaits && acReport.Seconds > kBirdKept; });
}

bool War::SendMore(const Missive& acReport, uint32_t aCount, std::optional<size_t> aFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const size_t cTo = acReport.Target;
    if (cTo >= BattleRoad::kPlaces)
    {
        aWhyNot = "he didn't say where";
        return false;
    }
    Command command{};
    command.What = Command::Kind::kAttack;
    command.Side = acReport.Side;
    command.Player = acPlayer;
    command.Target = static_cast<uint8_t>(cTo);
    uint32_t count = aCount ? aCount : acReport.Count;
    if (!count && acReport.What == Missive::Ask::kRescue)
        count = std::max<uint32_t>(20, Count(acReport.Foes * 1.5));
    command.Count = static_cast<uint16_t>(std::min<uint32_t>(count, 60000));
    if (const Army* pArmy = Find(acReport.Army))
        command.Plan = pArmy->Plan;
    if (!aFrom)
    {
        // The closest place that can spare them
        double least = 0.;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const BattleRoad* pRoad = place != cTo && HolderOf(place) == acReport.Side ? BattleRoad::Of(place, cTo) : nullptr;
            command.From = static_cast<uint8_t>(place);
            std::string no;
            if (!pRoad || (aFrom && pRoad->GetLength() >= least) || !Carry(command, no, 0, true))
                continue;
            aFrom = place, least = pRoad->GetLength();
        }
        if (!aFrom)
        {
            aWhyNot = "none of our places can spare men for it";
            return false;
        }
    }
    command.From = static_cast<uint8_t>(*aFrom);
    const bool cWasPlayed = m_played.count(acReport.Side) != 0;
    const uint32_t cOrder = Issue(command, aWhyNot);
    if (acPlayer.empty() && !cWasPlayed)
        m_played.erase(acReport.Side);
    return cOrder != 0;
}

void War::Answer(Missive& aReport) noexcept
{
    std::string why;
    bool isYes = true;
    if (aReport.What == Missive::Ask::kRetreat)
        isYes = CallHome(aReport.Army, "", why) != 0;
    else if (aReport.What == Missive::Ask::kReinforcements || aReport.What == Missive::Ask::kRescue)
        isYes = SendMore(aReport, 0, std::nullopt, "", why);
    else if (aReport.What == Missive::Ask::kCarriage)
        isYes = OrderCarriage({aReport.Side, aReport.X, aReport.Y, aReport.Near, aReport.Count, aReport.From, aReport.Army}, "", why);
    aReport.Is = isYes ? Missive::State::kGranted : Missive::State::kRefused;
    aReport.Seconds = 0.;
    aReport.Answer = isYes ? AnswerTo(aReport.What) : why;
    if (aReport.What == Missive::Ask::kRescue)
    {
        m_news.push_back(TitleOf(aReport.Side) + " hears that one of theirs is held" + (aReport.Target < BattleRoad::kPlaces ? std::string(" at ") + NameOf(aReport.Target) : std::string()) + ": " + (isYes ? "men leave to free him" : "nobody comes, " + why));
        // He knows now, and thinks about it again soon when no men could go
        m_freeTries[aReport.From] = m_hours + (isYes ? 3. : 0.25);
    }
    if (isYes && aReport.What == Missive::Ask::kCarriage)
        m_news.push_back(TitleOf(aReport.Side) + " sends a prisoner carriage for " + std::to_string(aReport.Count) + " captives near " + NameOf(aReport.Near < BattleRoad::kPlaces ? aReport.Near : SeatOf(aReport.Side)));
    if (aReport.What == Missive::Ask::kRetreat || aReport.What == Missive::Ask::kReinforcements)
    {
        m_news.push_back(TitleOf(aReport.Side) + " answers his commander at " + NameOf(aReport.Target) + ": " +
                         (isYes ? aReport.Answer : "no, " + why));
        if (Army* pArmy = isYes ? nullptr : Find(aReport.Army))
            pArmy->Says = "Our leader says no: " + why + ". We hold on.";
    }
}

bool War::ShootBird(uint32_t aReport, const std::string& acPlayer) noexcept
{
    const auto it = std::find_if(m_reports.begin(), m_reports.end(), [&](const Missive& acReport) { return acReport.Id == aReport; });
    if (it == m_reports.end() || it->Is != Missive::State::kFlying)
        return false;
    it->Is = Missive::State::kKilled;
    it->Seconds = 0.;
    it->By = acPlayer;
    if (!it->From.empty())
        m_birds[it->From] = {kNewBird, true};
    else if (Army* pArmy = Find(it->Army))
        pArmy->BirdIn = kNewBird;
    m_news.push_back(acPlayer + " shoots a bird of " + BattleSide::All()[it->Side].cpName + " out of the sky");
    return true;
}

uint32_t War::TryBird(uint8_t aSide, size_t aFrom) noexcept
{
    const auto cFrom = MiddleOf(aFrom);
    if (!cFrom || aSide >= BattleSide::All().size() || !MiddleOf(SeatOf(aSide)))
        return 0;
    Missive report{};
    report.Side = aSide;
    report.X = cFrom->X, report.Y = cFrom->Y, report.Z = cFrom->Z;
    report.Near = aFrom;
    report.Text = std::string("we stand at ") + NameOf(aFrom) + ".";
    double back = 0.;
    const uint32_t cId = Fly(std::move(report), back);
    m_reports.back().Dies = false;
    return cId;
}

std::vector<War::Missive> War::ReportsOf(uint8_t aSide) const noexcept
{
    std::vector<Missive> all;
    std::copy_if(m_reports.begin(), m_reports.end(), std::back_inserter(all), [&](const Missive& acReport) {
        return acReport.Side == aSide || (acReport.What == Missive::Ask::kRescue && acReport.Is != Missive::State::kFlying && acReport.Is != Missive::State::kKilled && GetRelation(acReport.Side, aSide) == Relation::kAlly);
    });
    return all;
}

bool War::Grant(uint32_t aReport, uint32_t aCount, std::optional<size_t> aFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = std::find_if(m_reports.begin(), m_reports.end(), [&](const Missive& acReport) { return acReport.Id == aReport; });
    if (it == m_reports.end() || it->Is != Missive::State::kWaits)
    {
        aWhyNot = "that one is answered already";
        return false;
    }
    bool isYes = true;
    if (it->What == Missive::Ask::kRetreat)
        isYes = CallHome(it->Army, acPlayer, aWhyNot) != 0;
    else if (it->What == Missive::Ask::kReinforcements || it->What == Missive::Ask::kRescue)
        isYes = SendMore(*it, aCount, aFrom, acPlayer, aWhyNot);
    else if (it->What == Missive::Ask::kCarriage)
        isYes = OrderCarriage({it->Side, it->X, it->Y, it->Near, aCount ? aCount : it->Count, it->From, it->Army}, acPlayer, aWhyNot);
    if (!isYes)
        return false;
    if (!acPlayer.empty())
        m_played.insert(it->Side);
    it->Is = Missive::State::kGranted;
    it->Seconds = 0.;
    it->Answer = AnswerTo(it->What);
    return true;
}

bool War::Refuse(uint32_t aReport, const std::string& acPlayer) noexcept
{
    const auto it = std::find_if(m_reports.begin(), m_reports.end(), [&](const Missive& acReport) { return acReport.Id == aReport; });
    if (it == m_reports.end() || it->Is != Missive::State::kWaits)
        return false;
    if (!acPlayer.empty())
        m_played.insert(it->Side);
    it->Is = Missive::State::kRefused;
    it->Seconds = 0.;
    it->Answer = "no";
    if (Army* pArmy = Find(it->Army))
        pArmy->Says = "Our leader says no. We hold on.";
    return true;
}

uint32_t War::SendBird(uint8_t aSide, const std::string& acAccount, Missive::Ask aAsk, int aKind, uint32_t aCount, const std::string& acText, std::string& aWhyNot) noexcept
{
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    aWhyNot.clear();
    // Whoever is held may call for help, commander or not
    const auto cHeld = aAsk == Missive::Ask::kRescue ? HeldAt(acAccount) : std::nullopt;
    if (aAsk == Missive::Ask::kRescue && !cHeld)
        return cNo("nobody holds you");
    const auto cWho = m_commands.find(acAccount);
    if (!cHeld && (cWho == m_commands.end() || cWho->second != aSide))
        return cNo("only commanders have a bird");
    if (aAsk == Missive::Ask::kCarriage && !BoundBy(acAccount))
        return cNo("you have no captives with you");
    auto& [in, isDead] = m_birds[acAccount];
    if (in > 0.)
        return cNo(isDead ? "your bird never came back, a new one is on its way from the barracks" : "your bird isn't back yet");
    Missive report{};
    report.Side = aSide;
    // The men he leads, when he has some out
    for (const auto& [_, issued] : m_issued)
    {
        const Army* pArmy = issued.Cmd.To == acAccount && issued.Cmd.Side == aSide ? Find(issued.Army) : nullptr;
        if (pArmy && pArmy->Is <= State::kSiege && pArmy->Walk.IsOn())
            report = Sight(*pArmy);
    }
    if (cHeld)
    {
        report = Missive{};
        report.Side = aSide;
        report.Near = report.Target = cHeld->Place;
        report.Foe = cHeld->Holder;
        report.Foes = cHeld->Place < BattleRoad::kPlaces && TownAt(cHeld->Place) ? DefendersAt(cHeld->Place) : 0;
    }
    report.From = acAccount;
    if (const auto cMiddle = cHeld && cHeld->Place < BattleRoad::kPlaces ? MiddleOf(cHeld->Place) : std::nullopt)
        report.X = cMiddle->X, report.Y = cMiddle->Y;
    else if (const auto cAt = m_present.find(acAccount); cAt != m_present.end())
    {
        report.X = cAt->second.X, report.Y = cAt->second.Y, report.Z = cAt->second.Z;
        report.Near = PlaceNear(cAt->second);
    }
    else if (!report.Army)
        return cNo("nobody knows where you are");
    if (aAsk == Missive::Ask::kRetreat && (!report.Army || report.Taken || report.Men * 2 > report.Men + report.Lost))
        return cNo("only who has lost half his men and holds nothing asks to fall back");
    if (aAsk == Missive::Ask::kReinforcements && report.Target >= BattleRoad::kPlaces)
        report.Target = report.Near;
    report.What = aAsk;
    report.Kind = aKind;
    report.Count = aAsk == Missive::Ask::kCarriage ? BoundBy(acAccount) : aCount;
    report.Text = acText;
    const uint32_t cId = Fly(std::move(report), in);
    isDead = m_reports.back().Dies;
    return cId;
}

War::Bird War::BirdOf(uint8_t aSide, const std::string& acAccount) const noexcept
{
    static_cast<void>(aSide);
    const auto it = m_birds.find(acAccount);
    if (it == m_birds.end() || it->second.first <= 0.)
        return {};
    return {static_cast<uint8_t>(it->second.second ? 2 : 1), it->second.first};
}

bool War::Knows(BattlePlan::How aWay) noexcept
{
    return aWay == BattlePlan::How::kStraight || aWay == BattlePlan::How::kWaitForOthers;
}

bool War::Knows(BattlePlan::First aAim) noexcept
{
    return aAim == BattlePlan::First::kFlags || aAim == BattlePlan::First::kCommander;
}

bool War::Knows(BattlePlan::FallBack) noexcept
{
    return true;
}

std::vector<War::Attack> War::PlansOf(uint8_t aSide) const noexcept
{
    std::vector<Attack> all;
    if (const auto it = m_operations.find(aSide); it != m_operations.end())
    {
        Attack attack{};
        attack.Side = aSide;
        attack.From = it->second.Stage;
        attack.Target = it->second.Goal;
        attack.Men = Count(WhoCanGo(aSide, it->second.Stage));
        attack.Seconds = -1.;
        attack.Word = it->second.Talks >= 0. ? "We hold council. We march in a moment." : std::string("We wait for the others at ") + NameOf(it->second.Stage) + ".";
        all.push_back(std::move(attack));
    }
    for (const Army& army : m_armies)
    {
        if (army.Side != aSide || army.Is > State::kSiege || !army.Walk.IsOn() || (army.Why != Purpose::kAttack && army.Why != Purpose::kHome))
            continue;
        Attack attack{};
        attack.Army = army.Id;
        attack.Side = aSide;
        attack.From = army.From;
        attack.Target = army.To;
        attack.Men = army.Is == State::kMarch ? army.Walk.GetAlive() : army.Left.value_or(army.Walk.GetAlive());
        attack.State = army.Why == Purpose::kHome ? 3 : army.Is != State::kMarch ? 2 : army.Waits > 0. ? 0 : 1;
        attack.Seconds = army.Is == State::kMarch ? TimeOf(army) : 0.;
        attack.Rests = army.Is == State::kMarch ? army.Rests : 0.;
        attack.Plan = army.Plan;
        attack.Word = army.Says;
        for (const auto& [order, issued] : m_issued)
        {
            if (issued.Army == army.Id && !issued.Cmd.To.empty())
                attack.Leader = issued.Cmd.To;
        }
        for (const auto& [order, riding] : m_riding)
        {
            if (riding.Army == army.Id)
                attack.Courier = order;
        }
        all.push_back(std::move(attack));
    }
    return all;
}

std::vector<War::Commander> War::CommandersOf(uint8_t aSide) const noexcept
{
    std::vector<Commander> all;
    for (const Army& army : m_armies)
    {
        if ((army.Side != aSide && army.For != aSide) || army.Is > State::kSiege || !army.Walk.IsOn())
            continue;
        Commander one{};
        one.Army = army.Id;
        one.Side = army.Side;
        one.For = army.For;
        one.From = army.From;
        one.To = army.To;
        one.Via = ViaLeft(army);
        one.Why = army.Why;
        one.Men = army.Is == State::kMarch ? army.Walk.GetAlive() : army.Left.value_or(army.Walk.GetAlive());
        one.Sent = army.Sent;
        one.Captains = army.Walk.CountCaptains();
        one.HasLord = army.Walk.HasLord();
        one.State = static_cast<uint8_t>(army.Why == Purpose::kHome ? 3 : army.Is != State::kMarch ? 2 : army.Waits > 0. ? 0 : 1);
        one.Seconds = army.Is == State::kMarch ? TimeOf(army) : 0.;
        one.Rests = army.Is == State::kMarch ? army.Rests : 0.;
        if (const auto cWhere = WhereIs(army.Id))
        {
            one.X = cWhere->X, one.Y = cWhere->Y;
            one.Near = PlaceNear(*cWhere);
        }
        for (const auto& [order, issued] : m_issued)
        {
            if (issued.Army == army.Id && !issued.Cmd.To.empty())
                one.Leader = issued.Cmd.To;
        }
        all.push_back(std::move(one));
    }
    return all;
}

uint32_t War::ChangePlan(uint32_t aArmy, std::optional<size_t> aTarget, const BattlePlan& acPlan, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    Change change{};
    change.Target = aTarget;
    change.Plan = acPlan;
    return RideAfter(aArmy, std::move(change), acPlayer, aWhyNot);
}

uint32_t War::CallHome(uint32_t aArmy, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    Change change{};
    change.IsHome = true;
    return RideAfter(aArmy, std::move(change), acPlayer, aWhyNot);
}

uint32_t War::RideAfter(uint32_t aArmy, Change aChange, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    aWhyNot.clear();
    const Army* pArmy = Find(aArmy);
    if (!pArmy || pArmy->Is > State::kSiege || !pArmy->Walk.IsOn() || pArmy->Why == Purpose::kMeet || pArmy->Follows || (pArmy->Why != Purpose::kAttack && !aChange.Target && !aChange.IsWorks && (!aChange.IsHome || (pArmy->Why == Purpose::kHome && pArmy->Works.empty()))))
        return cNo("those men aren't out any more");
    if (pArmy->Deal)
        return cNo("they were hired for that place, nobody else tells them where to go");
    const uint32_t cRider = RiderTo("a" + std::to_string(aArmy));
    if (!cRider && acPlayer.empty() && std::any_of(m_riding.begin(), m_riding.end(), [&](const auto& acOne) { return acOne.second.Army == aArmy; }))
        return cNo("a courier is on his way to them already");
    const uint8_t cSide = pArmy->Side;
    if (aChange.Hours > 0.)
    {
        if (pArmy->Is != State::kMarch)
            return cNo("they are in a fight and can't stop now");
        if (pArmy->Waits > 0.)
            return cNo("they haven't left yet");
        if (m_hours - pArmy->RestDay < 24. && pArmy->Rested >= kMostRest - 0.25)
            return cNo("they have waited 12 hours today already");
    }
    else if (aChange.IsWorks)
    {
        if (pArmy->Is != State::kMarch)
            return cNo("they are in a fight and can't leave now");
    }
    else if (aChange.Storms)
    {
        if (pArmy->Is != State::kMarch || !pArmy->Rally)
            return cNo("nobody waits there any more");
    }
    else if (!aChange.IsHome)
    {
        if (!Knows(aChange.Plan.Way) || !Knows(aChange.Plan.Aim) || !Knows(aChange.Plan.Back))
            return cNo("they don't know how to do that yet");
        if (aChange.Target && *aChange.Target == pArmy->To && pArmy->Why == Purpose::kAttack) // not when he was told to stop on the way
            aChange.Target.reset();
        if (aChange.Target)
        {
            const size_t cTo = *aChange.Target;
            const auto cOwner = cTo < BattleRoad::kPlaces ? HolderOf(cTo) : std::nullopt;
            if (!cOwner)
                return cNo("there's nobody to go to");
            if (*cOwner == cSide)
                return cNo("that place is yours");
            if (GetRelation(cSide, *cOwner) == Relation::kAlly)
                return cNo("they're allies");
            if (HasSworn(cSide, *cOwner))
                return cNo("you have a truce with them");
            if (!IsAttackable(cTo))
                return cNo("nobody can take that place now");
            if (pArmy->Is != State::kMarch)
                return cNo("they are in a fight and can't go somewhere else now. Call them home, or let them finish");
        }
        else if (aChange.Plan == pArmy->Plan && !pArmy->Wants) // he waits outside, and is told to go in
            return cNo("that's what they do already");
        if (aChange.Plan.Via != pArmy->Plan.Via && !aChange.Plan.Via.empty())
        {
            if (pArmy->Is != State::kMarch)
                return cNo("they are in a fight and can't go somewhere else now. Call them home, or let them finish");
            std::vector<uint8_t> path = aChange.Plan.Via;
            path.push_back(static_cast<uint8_t>(aChange.Target.value_or(pArmy->To)));
            if (!CheckPath(cSide, BattleRoad::kPlaces, path, aWhyNot))
                return 0u;
        }
    }
    // From the barracks closest to them, on the road to where they go
    const double cLeft = pArmy->Is == State::kMarch ? std::max(0., pArmy->Walk.GetRoad().GetLength() - pArmy->Walk.GetWay()) : 0.;
    size_t from = BattleRoad::kPlaces;
    double least = 0.;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (place == pArmy->To || HolderOf(place) != cSide || !PostAt(place))
            continue;
        const BattleRoad* pRoad = BattleRoad::Of(place, pArmy->To);
        if (!pRoad)
            continue;
        const double cRide = std::max(0., pRoad->GetLength() - cLeft);
        if (from == BattleRoad::kPlaces || cRide < least)
            from = place, least = cRide;
    }
    // Where their leader sits, when a road leads from there: the further away he is, the longer it takes
    if (const size_t cSeat = SeatOf(cSide); cSeat < BattleRoad::kPlaces && HolderOf(cSeat) == cSide)
    {
        const BattleRoad* pRoad = cSeat != pArmy->To ? BattleRoad::Of(cSeat, pArmy->To) : nullptr;
        const auto cMiddle = MiddleOf(cSeat);
        const auto cHead = WhereIs(aArmy);
        if (pRoad && cMiddle && cHead)
        {
            from = cSeat;
            least = std::max(pRoad->GetLength() - cLeft, std::hypot(cMiddle->X - cHead->X, cMiddle->Y - cHead->Y) * 1.15);
        }
    }
    if (from == BattleRoad::kPlaces)
        return cNo("there's no barracks to send somebody from");
    if (!acPlayer.empty())
        m_played.insert(cSide);
    // What he told them before and what is still on its way isn't true any more
    if (!cRider)
    {
        std::vector<uint32_t> old;
        for (const auto& [order, riding] : m_riding)
        {
            if (riding.Army == aArmy)
                old.push_back(order);
        }
        for (const uint32_t cOld : old)
        {
            std::vector<uint32_t> all = CarriedBy(cOld);
            all.push_back(cOld);
            for (const uint32_t cOrder : all)
            {
                m_changes.erase(cOrder);
                if (const auto it = m_issued.find(cOrder); it != m_issued.end())
                    it->second.Status = Status::kChanged, it->second.Why = "a later order is on its way instead";
            }
            m_carried.erase(cOld);
            m_riding.erase(cOld);
            std::erase_if(m_dispatches, [&](const auto& acDispatch) { return acDispatch.Order == cOld; });
        }
    }
    Command command{};
    command.What = aChange.Hours > 0. ? Command::Kind::kWait : aChange.IsHome ? Command::Kind::kHome : Command::Kind::kPlan;
    command.Hours = static_cast<uint8_t>(std::lround(aChange.Hours));
    command.Side = cSide;
    command.Player = acPlayer;
    command.From = static_cast<uint8_t>(pArmy->From);
    command.Target = static_cast<uint8_t>(aChange.Target.value_or(pArmy->To));
    command.Plan = aChange.Plan;
    command.Out = aChange.Storms ? 1. : 0.;
    Issued issued{command};
    issued.Army = aArmy;
    issued.Why = std::string("a courier rides after them from ") + NameOf(from);
    m_issued[++m_lastIssued] = issued;
    aChange.Army = aArmy;
    m_changes[m_lastIssued] = std::move(aChange);
    if (cRider)
    {
        m_carried[cRider].push_back(m_lastIssued);
        return m_lastIssued;
    }
    if (!acPlayer.empty() && !m_batch) // one click on the War Table: as fast as any other, see WarPoints.cpp
    {
        RideTo(m_lastIssued, *pArmy);
        return m_lastIssued;
    }
    if (m_batch)
        m_batch->Riders["a" + std::to_string(aArmy)] = {m_lastIssued, std::string("the commander of the men on the way to ") + NameOf(pArmy->To), cSide};
    m_dispatches.push_back({m_lastIssued, cSide, from, pArmy->To, aArmy});
    Riding riding{};
    riding.Latest = least / (kCourierPace * std::max(m_rules.Road.Pace, 1.)) + kCourierLate;
    riding.To = pArmy->To;
    riding.Army = aArmy;
    riding.Side = cSide;
    riding.From = from;
    m_riding[m_lastIssued] = riding;
    return m_lastIssued;
}

void War::Tell(uint32_t aOrder, const Change& acChange, bool aIsThere) noexcept
{
    const auto it = m_issued.find(aOrder);
    if (it == m_issued.end())
        return;
    Issued& issued = it->second;
    const std::string cWhose = BattleSide::All()[issued.Cmd.Side].cpName;
    Army* pArmy = Find(acChange.Army);
    const std::string cGoal = NameOf(pArmy ? pArmy->To : issued.Cmd.Target);
    if (!acChange.Orders.empty())
        return TellOrders(aOrder, acChange, aIsThere);
    if (!aIsThere)
    {
        issued.Status = Status::kLost;
        issued.Why = "the courier was killed on the way to them. They go on as they were told";
        m_news.push_back("a courier of " + cWhose + " was killed on the way to the men who march on " + cGoal + ", they never hear what he had for them");
        return;
    }
    if (!pArmy || pArmy->Is > State::kSiege || !pArmy->Walk.IsOn() || (pArmy->Why != Purpose::kAttack && !acChange.Target && !acChange.IsWorks && !acChange.IsHome))
    {
        issued.Status = Status::kLost;
        issued.Why = "the courier came too late, it was over";
        return;
    }
    Army& army = *pArmy;
    if (ClimbOf(army) && !army.IsDown) // at a watchtower: they come down to him
    {
        army.Works.clear();
        NextWork(army);
    }
    if (army.Is == State::kField || ClimbOf(army))
    {
        // He stands by until they are done with whoever met them on the road
        m_changes[aOrder] = acChange;
        Riding riding{};
        riding.Latest = kWaitsBy;
        riding.To = army.To;
        riding.Army = army.Id;
        riding.Side = army.Side;
        riding.From = army.From;
        if (const auto cHead = army.Walk.Head())
            riding.At = BattleRoad::Place{cHead->X, cHead->Y, 0.f};
        m_riding[aOrder] = riding;
        issued.Why = army.Is == State::kField ? "the courier is with them and waits until their fight on the road is over" : "the courier is with them, they come down from the watchtower first";
        return;
    }
    const uint32_t cMen = army.Is == State::kMarch ? army.Walk.GetAlive() : army.Left.value_or(army.Walk.GetAlive());
    const std::string cFound = "a courier of " + cWhose + " has caught up with " + std::to_string(cMen) + " " + MenOf(army.Side) + (army.Is == State::kMarch ? " on the way to " : " in the fight for ") + cGoal + ": ";
    if (acChange.Hours > 0.)
    {
        if (army.Is != State::kMarch)
        {
            issued.Status = Status::kLost;
            issued.Why = "the courier came too late, they are in the fight already";
            return;
        }
        if (m_hours - army.RestDay >= 24.)
        {
            army.RestDay = m_hours;
            army.Rested = 0.;
        }
        army.Rests = std::clamp(kMostRest - army.Rested, 0., acChange.Hours);
        const bool cIsLess = army.Rests < acChange.Hours - 0.5;
        army.Says = army.Rests > 0. ? "We wait here for " + HoursText(army.Rests) + ". Rest, but keep your eyes open." : std::string("We have waited all day. We go on.");
        issued.Status = cIsLess ? Status::kChanged : Status::kDone;
        issued.Why = army.Rests > 0. ? "they wait where they are for " + HoursText(army.Rests) + (cIsLess ? ", more isn't possible today" : "") : std::string("they have waited 12 hours today already and go on");
        m_news.push_back(cFound + issued.Why);
        return;
    }
    if (acChange.Storms)
    {
        const auto cRally = m_rallies.find(army.Rally);
        if (cRally == m_rallies.end() || cRally->second.Is != Rally::State::kGathers)
        {
            issued.Status = Status::kLost;
            issued.Why = "they don't wait for that any more";
            return;
        }
        cRally->second.Is = Rally::State::kStorms;
        cRally->second.Why = "they were told to storm";
        army.Says = std::string("The order is here. We storm ") + NameOf(army.To) + "!";
        issued.Status = Status::kDone;
        issued.Why = "they storm it now";
        m_news.push_back(cFound + "they storm it now");
        return;
    }
    // The next thing they're told ends every wait
    army.Rests = 0.;
    army.Follows = 0;
    army.Lags = false;
    army.Own.Next.clear();
    if (acChange.IsWorks && army.Is != State::kMarch)
    {
        issued.Status = Status::kLost;
        issued.Why = "the courier came too late, they are in the fight already";
        return;
    }
    if (const bool cWorked = !std::exchange(army.Works, acChange.Works).empty(); cWorked || acChange.IsWorks)
    {
        army.IsWorking = false;
        army.WorkLegs = 0;
        if (acChange.IsWorks)
        {
            army.Rally = 0;
            issued.Status = Status::kDone;
            issued.Why = army.Works.empty() ? "they leave everything and come home" : (army.Works.front().Meet ? "they go to wait at " : "they go to repair ") + NameOfSpot(army.Works.front()) + (army.Works.size() > 1 ? " and " + std::to_string(army.Works.size() - 1) + " more" : "");
            m_news.push_back(cFound + issued.Why);
            if (army.Works.empty())
                TurnHome(army, "Leave the hammers. We go home.");
            else
                NextWork(army);
            return;
        }
    }
    // They were on their way home, to a friend or to work: nobody has asked yet whom they go to
    const Purpose cWas = army.Why;
    if (acChange.Target && army.Is == State::kMarch)
        army.Why = Purpose::kAttack;
    if (acChange.IsHome || acChange.Target)
        army.Rally = 0; // the others storm it without them
    army.Walk.Halt(false);
    if (acChange.IsHome)
    {
        m_news.push_back(cFound + "they are called home");
        issued.Status = Status::kDone;
        if (army.Is != State::kMarch)
        {
            LeaveFight(army, "they are called home");
            issued.Why = "they break off and come home";
            return;
        }
        issued.Why = "they turn around and come home";
        TurnHome(army, "We were called home.");
        return;
    }
    army.HasCamped = army.HasCamped && !acChange.Target && acChange.Plan.Hours == army.Plan.Hours;
    army.IsUrged = army.Wants && !issued.Cmd.Player.empty() && acChange.Target.value_or(army.To) == army.To; // he stands outside, and here it is again
    army.Wants = 0;
    const bool cIsNewRoad = acChange.Plan.Via != army.Plan.Via;
    army.Plan = acChange.Plan;
    army.Lingers = 0.;
    army.Says.clear();
    issued.Status = Status::kDone;
    issued.Why = "they have it";
    std::string what = "they have a new plan";
    if (acChange.Target || cIsNewRoad)
    {
        const size_t cTo = acChange.Target.value_or(army.To);
        const auto cOwner = HolderOf(cTo);
        const bool cMay = army.Is == State::kMarch && cOwner && *cOwner != army.Side && GetRelation(army.Side, *cOwner) != Relation::kAlly && !HasSworn(army.Side, *cOwner) && IsAttackable(cTo);
        const auto cHead = army.Walk.Head();
        size_t from = army.From;
        double upTo = 0.;
        std::vector<uint8_t> via = army.Plan.Via;
        const BattleRoad* pRoad = cMay && cHead ? RoadOver(*cHead, army.From, via, cTo, kRoadBack, from, upTo) : nullptr;
        if (!pRoad && cMay && cHead && !via.empty())
        {
            via.clear(); // the usual road is better than none
            pRoad = RoadOver(*cHead, army.From, via, cTo, kRoadBack, from, upTo);
        }
        if (!pRoad && cWas != Purpose::kAttack)
        {
            army.Why = cWas;
            issued.Status = Status::kLost;
            issued.Why = cMay ? "no road leads there from where they are" : "nobody can attack that place now";
            m_news.push_back(cFound + issued.Why);
            TurnHome(army, "We can't get there. Home.");
            return;
        }
        if (!pRoad)
        {
            army.Plan.Via = army.Via;
            army.Says = army.Is != State::kMarch ? std::string("We are in the fight for ") + NameOf(army.To) + ", we can't leave it for another place."
                        : cMay                   ? std::string("No road leads from here to ") + NameOf(cTo) + ". We go on to " + NameOf(army.To) + "."
                                                 : std::string("Nobody can attack ") + NameOf(cTo) + " now. We go on to " + NameOf(army.To) + ".";
            issued.Status = Status::kChanged;
            issued.Why = "they keep to " + std::string(NameOf(army.To)) + ", the rest of the plan they have";
            what = "they keep to " + std::string(NameOf(army.To));
        }
        else
        {
            what = (cTo == army.To ? std::string("they go on to ") : std::string("they turn to ")) + NameOf(cTo) + OverText(via, cTo);
            issued.Why = what;
            army.To = cTo;
            army.From = from;
            army.Via = army.Plan.Via = std::move(via);
            army.Then = BattleRoad::kPlaces;
            army.IsMet = false;
            army.Told.clear();
            army.Walk.Turn(*pRoad, upTo);
        }
    }
    m_news.push_back(cFound + what);
}

void War::TurnHome(Army& aArmy, const std::string& acSays) noexcept
{
    Army& army = aArmy;
    army.Rally = army.Follows = 0;
    army.Lags = army.Musters = false;
    if (ClimbOf(army) && army.Is == State::kMarch) // down to the road first
    {
        army.Works.clear();
        NextWork(army);
        return;
    }
    army.Walk.Halt(false);
    const size_t cHome = army.Start < BattleRoad::kPlaces && HolderOf(army.Start) == army.Side ? army.Start : HolderOf(army.From) == army.Side ? army.From : SeatOf(army.Side);
    const auto cHead = army.Walk.Head();
    size_t from = army.From;
    const BattleRoad* pRoad = cHead && cHome < BattleRoad::kPlaces && army.Waits <= 0. ? RoadBy(*cHead, army.From, cHome, kRoadBack, from) : nullptr;
    // From a watchtower the next road home may be far off: over a second one then
    float off = 1e9f;
    if (pRoad)
        static_cast<void>(pRoad->Find(cHead->X, cHead->Y, 0., pRoad->GetLength(), &off));
    size_t via = BattleRoad::kPlaces;
    if (cHead && cHome < BattleRoad::kPlaces && army.Waits <= 0. && off > 1500.f && army.Is == State::kMarch)
    {
        const auto cMiddle = MiddleOf(cHome);
        if (const auto cOver = cMiddle ? Over(army.Side, cHead->X, cHead->Y, cMiddle->X, cMiddle->Y, 1e9, cHome) : std::nullopt)
            pRoad = cOver->pRoad, from = cOver->From, via = cOver->Via;
    }
    if (!pRoad)
    {
        // They hadn't left yet, or no road leads back from where they are: they're at home again
        const uint32_t cMen = army.Walk.GetAlive();
        army.Is = State::kHeld;
        army.Over = 0.;
        army.Walk.Stop();
        GoHome(army.Side, cMen, army.From, army.Mix);
        return;
    }
    army.Why = Purpose::kHome;
    army.To = cHome;
    army.From = from;
    army.Via.clear();
    if (via < BattleRoad::kPlaces)
        army.Via.push_back(static_cast<uint8_t>(via));
    army.Then = BattleRoad::kPlaces;
    army.IsMet = true;
    army.Told.clear();
    army.Says = acSays;
    army.Walk.Turn(*pRoad);
}

// Whoever comes in while they still gather, or has caught up with them
void War::AddMen(Army& aArmy, uint32_t aMen, const BattleSide::Mix& acMix) noexcept
{
    const uint32_t cWere = aArmy.Walk.GetAlive();
    if (!cWere || !aMen)
        return;
    WarMix::Men men = WarMix::Of(WarMix::IsEmpty(aArmy.Mix) ? WarMix::Usual(aArmy.Side) : aArmy.Mix, cWere);
    WarMix::Add(men, WarMix::Of(WarMix::IsEmpty(acMix) ? WarMix::Usual(aArmy.Side) : acMix, aMen));
    aArmy.Mix = WarMix::Parts(men);
    aArmy.Sent += aMen;
    aArmy.Left = cWere + aMen;
    Regroup(aArmy);
}

void War::LeaveFight(Army& aArmy, const std::string& acWhy) noexcept
{
    const uint32_t cMen = Count(aArmy.Left.value_or(aArmy.Walk.GetAlive()) * m_rules.Battles.GetsAway);
    const size_t cPlace = aArmy.To, cFrom = aArmy.From;
    const uint8_t cSide = aArmy.Side;
    aArmy.Is = State::kHeld;
    aArmy.Over = 0.;
    aArmy.Walk.Stop();
    m_news.push_back(std::to_string(cMen) + " " + MenOf(cSide) + " leave the fight for " + NameOf(cPlace) + ": " + acWhy);
    Retreat(cSide, cPlace, cFrom, cMen, aArmy.Mix);
}

// Those who were told to fall back when so many of them are down do it, whatever the others do
void War::FallBack(size_t aPlace) noexcept
{
    for (Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege || army.Plan.Back == BattlePlan::FallBack::kNever || !army.Sent)
            continue;
        const bool cIsHalf = army.Plan.Back == BattlePlan::FallBack::kHalf;
        const double cLeft = army.Left.value_or(army.Walk.GetAlive());
        if (cLeft * (cIsHalf ? 2. : 3.) > army.Sent)
            continue;
        // A leader who plans by himself doesn't call them back when the gate has just come down, or when as many again are nearly there
        constexpr double kGoesIn = 180., kNearly = 180.; // seconds
        if (!m_played.count(army.Side) && cLeft * 5. > army.Sent)
        {
            const auto cGates = CityGate::Of(aPlace);
            const bool cIsOpen = std::any_of(cGates.begin(), cGates.end(), [&](const CityGate& acGate) { const Gates::Gate& gate = m_gates.Of(acGate.GetIndex()); return gate.IsThere && gate.Is == Gates::State::kBroken && gate.Since < kGoesIn; });
            const bool cHelpIsNear = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acOther) { return acOther.Id != army.Id && acOther.To == aPlace && acOther.Why == Purpose::kAttack && acOther.Is == State::kMarch && acOther.Walk.IsOn() && acOther.Waits <= 0. && (acOther.Side == army.Side || GetRelation(acOther.Side, army.Side) == Relation::kAlly) && acOther.Walk.GetAlive() >= cLeft && TimeOf(acOther) < kNearly; });
            if (cIsOpen || cHelpIsNear)
                continue;
        }
        LeaveFight(army, cIsHalf ? "half of them are down, that's when they were told to fall back" : "two of three are down, that's when they were told to fall back");
    }
}

bool War::WaitsForOthers(Army& aArmy) noexcept
{
    if (aArmy.Plan.Way != BattlePlan::How::kWaitForOthers || aArmy.Lingers >= kWaitsFor)
        return false;
    const Army* pLate = nullptr;
    double soonest = 0.;
    for (const Army& other : m_armies)
    {
        if (other.Id == aArmy.Id || other.To != aArmy.To || other.Why != Purpose::kAttack || other.Is != State::kMarch || !other.Walk.IsOn() || other.Walk.IsThere())
            continue;
        if (other.Side != aArmy.Side && GetRelation(other.Side, aArmy.Side) != Relation::kAlly)
            continue;
        const double cIn = TimeOf(other);
        if (cIn <= kWaitsFor - aArmy.Lingers && (!pLate || cIn < soonest))
            pLate = &other, soonest = cIn;
    }
    if (!pLate)
    {
        aArmy.Says.clear();
        return false;
    }
    aArmy.Says = "We wait for " + std::to_string(pLate->Walk.GetAlive()) + " " + MenOf(pLate->Side) + " from " + NameOf(pLate->From) + ", they are " + std::to_string(static_cast<int>(soonest / 60.) + 1) + " minutes out.";
    return true;
}

std::vector<War::Rider> War::RidersOf(uint8_t aSide) const noexcept
{
    std::vector<Rider> all;
    for (const auto& [order, riding] : m_riding)
    {
        if (riding.Side != aSide || riding.From >= BattleRoad::kPlaces)
            continue;
        Rider rider{};
        rider.Order = order;
        rider.Side = riding.Side;
        rider.From = riding.From;
        rider.To = riding.To;
        rider.Army = riding.Army;
        rider.Seconds = std::max(0., riding.Latest);
        if (riding.At)
            rider.X = riding.At->X, rider.Y = riding.At->Y;
        else if (const auto cMiddle = MiddleOf(riding.From))
            rider.X = cMiddle->X, rider.Y = cMiddle->Y;
        all.push_back(rider);
    }
    return all;
}

void War::SetRiderAt(uint32_t aOrder, double aX, double aY) noexcept
{
    if (const auto it = m_riding.find(aOrder); it != m_riding.end())
        it->second.At = BattleRoad::Place{static_cast<float>(aX), static_cast<float>(aY), 0.f};
}

std::optional<BattleRoad::Place> War::WhereIs(uint32_t aArmy) const noexcept
{
    const Army* pArmy = Find(aArmy);
    if (!pArmy || pArmy->Is > State::kSiege || !pArmy->Walk.IsOn())
        return std::nullopt;
    if (pArmy->Is == State::kMarch)
    {
        if (const auto cHead = pArmy->Walk.Head())
            return BattleRoad::Place{cHead->X, cHead->Y, 0.f};
    }
    if (const auto cMiddle = MiddleOf(pArmy->To))
        return BattleRoad::Place{static_cast<float>(cMiddle->X), static_cast<float>(cMiddle->Y), 0.f};
    return std::nullopt;
}

std::string War::Say(const Command& acCommand) const noexcept
{
    const std::string cMen = acCommand.Count ? std::to_string(acCommand.Count) + " men" : std::string("the men");
    const std::string cFrom = NameOf(acCommand.From), cTo = NameOf(acCommand.Target);
    switch (acCommand.What)
    {
    case Command::Kind::kAttack:
        if (acCommand.IsMuster)
            return "everybody who can fight leaves " + cFrom + " and attacks " + cTo;
        return "take " + cMen + " from " + cFrom + (acCommand.Rally ? " and meet the others in front of " : " and attack ") + cTo;
    case Command::Kind::kDefend:
        return acCommand.From == acCommand.Target ? "defend " + cTo : "take " + cMen + " from " + cFrom + " and defend " + cTo;
    case Command::Kind::kReinforce:
        if (acCommand.IsMuster)
            return "everybody who can fight leaves " + cFrom + " for " + cTo;
        if (acCommand.Joins)
            return cMen + " from " + cFrom + " go after the commander on the way to " + cTo + " and join him";
        return acCommand.IsRecruit && acCommand.What != Command::Kind::kAttack ? "your allies ask for " + cMen + " from " + cFrom + ", they go to " + cTo + " and stay there" : "bring " + cMen + " from " + cFrom + " to " + cTo;
    case Command::Kind::kPatrol:
        return acCommand.From == acCommand.Target ? "patrol around " + cFrom + " with " + cMen : "patrol the road from " + cFrom + " to " + cTo + " with " + cMen;
    case Command::Kind::kHold:
        return "hold " + cTo + (acCommand.Hours ? " for " + HoursText(acCommand.Hours) : "");
    case Command::Kind::kShutGates:
        return "shut the gates of " + cTo;
    case Command::Kind::kOpenGates:
        return "open the gates of " + cTo;
    case Command::Kind::kRetreat:
        return "ring the bell of " + cTo + ", everybody comes back to defend it";
    case Command::Kind::kWait:
        return "wait where you are for " + HoursText(acCommand.Hours);
    case Command::Kind::kPlan:
        return acCommand.Out > 0. ? "storm " + cTo + " now" : "a new plan for the attack on " + cTo;
    case Command::Kind::kHome:
        return "come home";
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
    // Those three are told to the place itself
    if (acCommand.What >= Command::Kind::kShutGates && acCommand.What <= Command::Kind::kRetreat && acCommand.From != acCommand.Target)
    {
        Command command = acCommand;
        command.From = command.Target;
        command.To.clear();
        return Issue(command, aWhyNot);
    }
    aWhyNot.clear();
    if (acCommand.What == Command::Kind::kPlan || acCommand.What == Command::Kind::kHome || acCommand.What == Command::Kind::kWait)
    {
        aWhyNot = "that is told to men who are out, by ChangePlan, CallHome or WaitHere";
        return 0;
    }
    if (!acCommand.Player.empty() && cSide < BattleSide::All().size() && !acCommand.IsRecruit)
        m_played.insert(cSide);
    if (!m_rules.OrdersRide || cSide >= BattleSide::All().size() || acCommand.From >= BattleRoad::kPlaces || acCommand.Target >= BattleRoad::kPlaces)
        return Carry(acCommand, aWhyNot, 0, false);
    // Whoever calls an ally's men over sends his own courier
    const bool cIsCalledOver = acCommand.IsRecruit && acCommand.What != Command::Kind::kAttack;
    const uint8_t cSender = cIsCalledOver ? HolderOf(acCommand.Target).value_or(cSide) : cSide;
    const size_t cSeat = m_leavesFrom.value_or(SeatOf(cSender));
    size_t to = acCommand.From;
    if (const auto cLead = m_present.find(acCommand.To); !acCommand.To.empty() && cLead != m_present.end())
        to = PlaceNear(cLead->second);
    // The commander is where the one stands who says it: he hears it himself
    if (IsBeside(acCommand.Player, to, acCommand.To))
        return Carry(acCommand, aWhyNot, 0, false);
    uint8_t sender = cSender;
    size_t from = cSeat;
    std::string receiver = acCommand.To.empty() ? "p" + std::to_string(to) : "c" + acCommand.To;
    std::string who = acCommand.To.empty() ? std::string("the commander at ") + NameOf(to) : acCommand.To;
    uint8_t whose = cSender;
    // An ally's men, as part of a whole plan: his leader gets it, where he sits, one courier for all of it. None when somebody
    // of his sits at the table with them
    if (m_batch && acCommand.IsRecruit && cSide != m_batch->Side)
    {
        if (const auto cGuests = m_atTable.find(m_batch->Side); cGuests != m_atTable.end() && cGuests->second.count(cSide))
            return Carry(acCommand, aWhyNot, 0, false);
        if (const size_t cTheirs = SeatOf(cSide), cOurs = SeatOf(m_batch->Side); cTheirs < BattleRoad::kPlaces && cOurs < BattleRoad::kPlaces && cTheirs != cOurs && BattleRoad::Of(cOurs, cTheirs))
        {
            sender = m_batch->Side;
            from = cOurs;
            to = cTheirs;
            receiver = "s" + std::to_string(cSide);
            who = TitleOf(cSide);
            whose = cSide;
        }
    }
    const uint32_t cRider = RiderTo(receiver);
    const BattleRoad* pRoad = from < BattleRoad::kPlaces && to < BattleRoad::kPlaces && from != to ? BattleRoad::Of(from, to) : nullptr;
    if (!pRoad && !cRider)
        return Carry(acCommand, aWhyNot, 0, false);
    if (!Carry(acCommand, aWhyNot, 0, true))
        return 0;
    Issued issued{acCommand};
    issued.Why = "a courier rides to " + (acCommand.To.empty() ? std::string(NameOf(to)) : acCommand.To + " at " + NameOf(to));
    m_issued[++m_lastIssued] = issued;
    if (cRider)
    {
        m_carried[cRider].push_back(m_lastIssued);
        return m_lastIssued;
    }
    m_dispatches.push_back({m_lastIssued, sender, from, to});
    // Nobody may have seen him on the road: he's there by then all the same
    Riding riding{};
    riding.Latest = pRoad->GetLength() / (kCourierPace * std::max(m_rules.Road.Pace, 1.)) + kCourierLate;
    riding.To = to;
    riding.Side = sender;
    riding.From = from;
    m_riding[m_lastIssued] = riding;
    if (m_batch)
        m_batch->Riders[receiver] = {m_lastIssued, who, whose};
    return m_lastIssued;
}

uint32_t War::RiderTo(const std::string& acReceiver) const noexcept
{
    if (!m_batch)
        return 0;
    const auto it = m_batch->Riders.find(acReceiver);
    return it != m_batch->Riders.end() && m_riding.count(it->second.Order) ? it->second.Order : 0;
}

bool War::IsBeside(const std::string& acPlayer, size_t aPlace, const std::string& acCommander) const noexcept
{
    constexpr double kBeside = 5000., kTogether = 3000.;
    const auto cWho = m_present.find(acPlayer);
    if (acPlayer.empty() || cWho == m_present.end())
        return false;
    if (!acCommander.empty())
    {
        const auto cOther = m_present.find(acCommander);
        return acCommander == acPlayer || (cOther != m_present.end() && std::hypot(cOther->second.X - cWho->second.X, cOther->second.Y - cWho->second.Y) < kTogether);
    }
    const auto cMiddle = aPlace < BattleRoad::kPlaces ? MiddleOf(aPlace) : std::nullopt;
    return cMiddle && std::hypot(cMiddle->X - cWho->second.X, cMiddle->Y - cWho->second.Y) < kBeside;
}

void War::BeginBatch(uint8_t aSide, const std::string& acPlayer) noexcept
{
    m_batch = Batch{aSide, acPlayer, {}};
}

std::vector<War::Sent> War::EndBatch() noexcept
{
    std::vector<Sent> all;
    if (!m_batch)
        return all;
    for (const auto& [receiver, courier] : m_batch->Riders)
    {
        const auto cRiding = m_riding.find(courier.Order);
        if (cRiding == m_riding.end())
            continue;
        Sent sent{};
        sent.Rider = courier.Order;
        sent.To = courier.To;
        sent.Side = courier.Side;
        sent.Place = cRiding->second.To;
        sent.Seconds = std::max(0., cRiding->second.Latest);
        sent.Orders = 1 + static_cast<uint32_t>(CarriedBy(courier.Order).size());
        all.push_back(std::move(sent));
    }
    m_batch.reset();
    return all;
}

void War::SetAtTable(uint8_t aSide, std::vector<uint8_t> aAllies) noexcept
{
    if (aAllies.empty())
        m_atTable.erase(aSide);
    else
        m_atTable[aSide] = std::set<uint8_t>(aAllies.begin(), aAllies.end());
}

std::vector<uint32_t> War::CarriedBy(uint32_t aRider) const noexcept
{
    const auto it = m_carried.find(aRider);
    return it == m_carried.end() ? std::vector<uint32_t>{} : it->second;
}

void War::Deliver(uint32_t aOrder, bool aIsThere) noexcept
{
    const auto cRiding = m_riding.find(aOrder);
    if (cRiding == m_riding.end())
        return;
    const size_t cTo = cRiding->second.To;
    m_riding.erase(cRiding);
    if (IsEnvoy(aOrder))
    {
        EnvoyIsThere(aOrder, aIsThere);
        return;
    }
    std::vector<uint32_t> all{aOrder};
    if (const auto cMore = m_carried.find(aOrder); cMore != m_carried.end())
    {
        all.insert(all.end(), cMore->second.begin(), cMore->second.end());
        m_carried.erase(cMore);
    }
    for (const uint32_t cOrder : all)
        Hand(cOrder, cTo, aIsThere);
}

void War::Hand(uint32_t aOrder, size_t aTo, bool aIsThere) noexcept
{
    const size_t cTo = aTo;
    if (const auto cChange = m_changes.find(aOrder); cChange != m_changes.end())
    {
        const Change cWhat = cChange->second;
        m_changes.erase(cChange);
        Tell(aOrder, cWhat, aIsThere);
        const auto cTold = m_issued.find(aOrder);
        const Army* const pArmy = aIsThere && cWhat.Orders.empty() && cTold != m_issued.end() && cTold->second.Status == Status::kDone ? Find(cWhat.Army) : nullptr;
        if (pArmy) // and his men hear it from him
            YellOrder(*pArmy, cWhat.Hours > 0. ? std::vector<std::string>{"stop"} : cWhat.IsHome ? std::vector<std::string>{"garrison"} : cWhat.IsWorks ? std::vector<std::string>{"move"} : std::vector<std::string>{"attack", "=" + std::to_string(pArmy->To)});
        return;
    }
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
    if (const Army* const pSent = Find(m_issued[aOrder].Army)) // whoever sets out now
        YellOrder(*pSent, {cCommand.What == Command::Kind::kAttack ? "attack" : "move", "=" + std::to_string(cCommand.Target)});
    if (cCommand.To.empty())
        m_news.push_back("a courier of " + cWhose + " is in " + NameOf(cTo) + ": " + Say(cCommand) + ". They go at once");
    else
        m_news.push_back("a courier of " + cWhose + " has found " + cCommand.To + " near " + NameOf(cTo) + ": " + Say(cCommand));
    if (!cCommand.To.empty())
        m_words.push_back({cCommand.To, "Orders from " + (cCommand.Player.empty() ? "your leader" : cCommand.Player) + ": " + Say(cCommand) + ". The men wait for you at " + NameOf(cCommand.From) + "."});
}

namespace
{
constexpr double kSpyPace = 1.3, kSpyRuns = 1.7; // of what men walk on a road: alone, and with somebody after him
constexpr double kSpyKeepsOff = 6000.;           // so far from the middle of what he watches
constexpr double kSpyListed = 900.;              // seconds a dead one stays on the list
constexpr double kSpyLooks = 240.;               // seconds he looks around at a place for a leader
constexpr double kSpyFinds = 90.;                // and it takes him about so many to see one who is there
constexpr double kLeadPace = 2.2;                // on a horse, of what men walk
constexpr double kLeadGone = 72.;                // hours until there's a leader again (Max: after 3 days)
constexpr double kLeadLate = 15000.;             // he can still catch up with men who are so far on their way
constexpr double kSeenOld = 96.;                 // hours until nobody believes it any more
} // namespace

std::vector<War::Spy> War::SpiesOf(uint8_t aSide) const noexcept
{
    std::vector<Spy> all;
    for (const Spy& spy : m_spies)
    {
        if (spy.Side == aSide)
            all.push_back(spy);
    }
    return all;
}

bool War::Watches(uint8_t aSide, size_t aPlace) const noexcept
{
    return std::any_of(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == aSide && acSpy.Place == aPlace && acSpy.Is == Spy::State::kWatches; });
}

bool War::BuySpy(size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept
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
    const auto cAlive = static_cast<uint32_t>(std::count_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == cSide && acSpy.Is != Spy::State::kDead; }));
    if (cAlive >= kSpiesMost)
        return cNo(cName + " have " + std::to_string(cAlive) + " spies already, more nobody can keep secret");
    if (m_treasury.IsOn())
    {
        double& chest = m_treasury.Of(cSide).Chest;
        if (acPlayer.empty() ? chest < SpyGold() : !CanPay(cSide, SpyGold()))
            return cNo("a spy costs " + std::to_string(SpyGold()) + " gold, the chest of " + cName + " has " + std::to_string(static_cast<int>(chest)) + (acPlayer.empty() ? "" : ". The barracks save up for it now"));
        chest -= SpyGold();
    }
    if (!acPlayer.empty())
        m_played.insert(cSide);
    Spy spy{};
    spy.Id = ++m_lastSpy;
    spy.Side = cSide;
    spy.By = acPlayer;
    spy.From = spy.Place = spy.Start = aPlace;
    if (const auto cMiddle = MiddleOf(aPlace))
        spy.X = static_cast<float>(cMiddle->X), spy.Y = static_cast<float>(cMiddle->Y);
    m_spies.push_back(std::move(spy));
    return true;
}

bool War::SendSpies(uint8_t aSide, size_t aFrom, size_t aTarget, uint32_t aCount, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || aFrom >= BattleRoad::kPlaces || aTarget >= BattleRoad::kPlaces || !aCount)
        return cNo("nobody knows that place");
    if (HolderOf(aTarget) == aSide)
        return cNo(std::string(NameOf(aTarget)) + " is yours, there's nothing to spy out");
    if (aFrom == aTarget || !BattleRoad::Of(aFrom, aTarget) || !BattleRoad::Of(aTarget, aFrom))
        return cNo(std::string("there's no road from ") + NameOf(aFrom) + " to " + NameOf(aTarget));
    const auto cOut = static_cast<uint32_t>(std::count_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) {
        return acSpy.Side == aSide && acSpy.Place == aTarget && (acSpy.Is == Spy::State::kWatches || (acSpy.Is == Spy::State::kTravels && !acSpy.IsBack));
    }));
    if (cOut >= kSpiesAtOnce)
        return cNo(std::to_string(cOut) + " spies of yours are at " + NameOf(aTarget) + " or on the way there, more would be noticed");
    const BattleRoad& road = *BattleRoad::Of(aFrom, aTarget);
    HaveSpies(aSide, aFrom, std::min(aCount, kSpiesAtOnce - cOut), acPlayer);
    uint32_t sent = 0;
    for (Spy& spy : m_spies)
    {
        if (sent == aCount || cOut + sent == kSpiesAtOnce)
            break;
        if (spy.Side != aSide || spy.Is != Spy::State::kWaits || spy.From != aFrom)
            continue;
        spy.Place = aTarget;
        spy.Army = 0;
        spy.Is = Spy::State::kTravels;
        spy.IsBack = false;
        spy.Way = 0.;
        spy.Seconds = std::max(road.GetLength() - kSpyKeepsOff, road.GetLength() / 2.) / std::max(std::max(m_rules.Road.Pace, 1.) * kSpyPace, kRunsAt);
        ++sent;
    }
    if (!sent)
        return cNo(std::string("no spy waits at ") + NameOf(aFrom) + ", buy one first");
    if (!acPlayer.empty())
        m_played.insert(aSide);
    if (sent < aCount)
        aWhyNot = "only " + std::to_string(sent) + (sent == 1 ? " goes" : " go");
    return true;
}

void War::SetHome(Spy& aSpy) const noexcept
{
    if (aSpy.IsScout)
    {
        aSpy.Is = Spy::State::kTravels;
        HomeByRoam(aSpy.Side, aSpy.From, aSpy.Goes);
        aSpy.Start = aSpy.Goes.Start;
        aSpy.Place = aSpy.Goes.Place;
        aSpy.Way = aSpy.Goes.Way;
        aSpy.IsBack = true;
        return;
    }
    // From a place he has reached straight home. From the middle of a road first back to where it began
    const BattleRoad* pRoad = aSpy.Is == Spy::State::kWatches && aSpy.Start != aSpy.From ? BattleRoad::Of(aSpy.From, aSpy.Place) : nullptr;
    if (pRoad)
    {
        aSpy.Start = aSpy.From;
        aSpy.Way = std::max(pRoad->GetLength() - kSpyKeepsOff, pRoad->GetLength() / 2.);
    }
    aSpy.Is = Spy::State::kTravels;
    aSpy.IsBack = true;
    aSpy.Army = 0;
}

War::Seat War::LeaderAt(uint8_t aSide) const noexcept
{
    Seat seat;
    if (aSide >= BattleSide::All().size())
        return seat;
    seat.Place = SeatOf(aSide);
    const auto cSit = [&] {
        if (const auto cMiddle = seat.Place < BattleRoad::kPlaces ? MiddleOf(seat.Place) : std::nullopt)
            seat.X = static_cast<float>(cMiddle->X), seat.Y = static_cast<float>(cMiddle->Y);
    };
    const auto it = m_leads.find(aSide);
    if (it == m_leads.end() || it->second.Is == Seat::State::kSits)
    {
        cSit();
        return seat;
    }
    const Lead& lead = it->second;
    seat.Is = lead.Is;
    if (lead.Is == Seat::State::kHeld)
    {
        if (const auto cHeld = LeaderHeld(aSide))
            seat.Place = cHeld->Place;
        cSit();
        return seat;
    }
    if (lead.Is == Seat::State::kDead)
    {
        seat.Seconds = std::max(0., lead.DeadUntil - m_hours) * 3600.;
        cSit();
    }
    else if (lead.Is == Seat::State::kTravels)
    {
        seat.To = lead.To;
        if (const BattleRoad* pRoad = BattleRoad::Of(lead.Start, lead.To))
        {
            const auto cAt = pRoad->At(std::clamp(lead.Way, 0., pRoad->GetLength()));
            seat.X = static_cast<float>(cAt.X), seat.Y = static_cast<float>(cAt.Y);
            seat.Seconds = std::max(0., pRoad->GetLength() - lead.Way) / (std::max(m_rules.Road.Pace, 1.) * kLeadPace);
        }
    }
    else if (const Army* pArmy = Find(lead.Army))
    {
        seat.Army = lead.Army;
        seat.To = pArmy->To;
        if (const auto cMiddle = pArmy->Is == State::kSiege && pArmy->To < BattleRoad::kPlaces ? MiddleOf(pArmy->To) : std::nullopt)
            seat.X = static_cast<float>(cMiddle->X), seat.Y = static_cast<float>(cMiddle->Y);
        else if (const auto cHead = pArmy->Walk.Head())
            seat.X = static_cast<float>(cHead->X), seat.Y = static_cast<float>(cHead->Y);
        seat.Seconds = pArmy->Is == State::kMarch ? TimeOf(*pArmy) : 0.;
    }
    return seat;
}

bool War::MoveLeader(uint8_t aSide, size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || aPlace >= BattleRoad::kPlaces)
        return cNo("nobody knows that place");
    if (HolderOf(aPlace) != aSide)
        return cNo(std::string(NameOf(aPlace)) + " isn't yours");
    Lead& lead = m_leads[aSide];
    if (lead.Is == Seat::State::kDead)
        return cNo("there's no leader right now, the next one comes in " + std::to_string(static_cast<int>(std::ceil(std::max(0., lead.DeadUntil - m_hours)))) + " hours");
    if (lead.Is == Seat::State::kHeld)
        return cNo("he's a prisoner, your second decides");
    if (lead.Is != Seat::State::kSits)
        return cNo(lead.Is == Seat::State::kWithArmy ? "he's out with his men, wait until he's back" : "he's on the road already");
    const size_t cSeat = SeatOf(aSide);
    if (cSeat == aPlace)
        return cNo("he sits there");
    if (cSeat >= BattleRoad::kPlaces || !BattleRoad::Of(cSeat, aPlace))
        return cNo(std::string("there's no road to ") + NameOf(aPlace));
    if (!acPlayer.empty())
        m_played.insert(aSide);
    lead.Is = Seat::State::kTravels;
    lead.Start = cSeat;
    lead.To = aPlace;
    lead.Way = 0.;
    lead.MovedAt = m_hours;
    return true;
}

bool War::LeaderJoins(uint8_t aSide, uint32_t aArmy, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    Army* pArmy = Find(aArmy);
    if (aSide >= BattleSide::All().size() || !pArmy || pArmy->Side != aSide || pArmy->Is != State::kMarch || pArmy->Why == Purpose::kHome)
        return cNo("nobody of yours is on the way with that number");
    Lead& lead = m_leads[aSide];
    if (lead.Is == Seat::State::kHeld)
        return cNo("he's a prisoner");
    if (lead.Is != Seat::State::kSits)
        return cNo(lead.Is == Seat::State::kDead ? "there's no leader right now" : "he's on the road already");
    if (pArmy->From != SeatOf(aSide))
        return cNo(std::string("he sits in ") + NameOf(SeatOf(aSide)) + ", they leave from " + NameOf(pArmy->From));
    if (pArmy->Walk.GetWay() > kLeadLate)
        return cNo("they're too far already, he doesn't catch up with them");
    if (!acPlayer.empty())
        m_played.insert(aSide);
    lead.Is = Seat::State::kWithArmy;
    lead.Army = aArmy;
    lead.Men = pArmy->Walk.GetAlive();
    lead.IsHomeward = false;
    lead.JoinedAt = m_hours;
    pArmy->Walk.AddLord();
    m_news.push_back(TitleOf(aSide) + " rides with his men");
    return true;
}

bool War::IsLed(const Army& acArmy) const noexcept
{
    const auto it = m_leads.find(acArmy.Side);
    return it != m_leads.end() && it->second.Is == Seat::State::kWithArmy && it->second.Army == acArmy.Id;
}

void War::OnLeaderDead(uint8_t aSide) noexcept
{
    if (aSide >= BattleSide::All().size())
        return;
    Lead& lead = m_leads[aSide];
    if (lead.Is == Seat::State::kDead)
        return;
    if (const auto it = m_leadersHeld.find(aSide); it != m_leadersHeld.end()) // nobody is left in that jail
    {
        const std::string cKey = it->second;
        m_leadersHeld.erase(it);
        m_captives.Keep(cKey, false);
        m_captives.Forget(cKey, Captives::Reason::kDied);
        if (m_deposed.erase({aSide, std::string()}))
            m_loose.push_back({aSide, std::string(), true});
    }
    if (Army* pArmy = Find(lead.Army); pArmy && lead.Is == Seat::State::kWithArmy && !BattleSide::All()[aSide].IsNocturnal)
        pArmy->Walk.LoseLord();
    lead.Is = Seat::State::kDead;
    lead.Army = 0;
    lead.DeadUntil = m_hours + kLeadGone;
    m_news.push_back(TitleOf(aSide) + " has fallen. It takes three days until there's a new one");
}

void War::See(uint8_t aSide, uint8_t aTarget) noexcept
{
    const Seat cSeat = LeaderAt(aTarget);
    if (aSide == aTarget || cSeat.Is == Seat::State::kDead)
        return;
    const auto it = m_sightings.find({aSide, aTarget});
    const size_t cPlace = cSeat.Is == Seat::State::kSits ? cSeat.Place : cSeat.Is == Seat::State::kWithArmy && Find(cSeat.Army) && Find(cSeat.Army)->Is == State::kSiege ? cSeat.To : static_cast<size_t>(BattleRoad::kPlaces);
    if (it == m_sightings.end() || it->second.Place != cPlace || m_hours - it->second.Hours > 6.)
        m_news.push_back(std::string("somebody of ") + BattleSide::All()[aSide].cpName + " has seen " + TitleOf(aTarget) + (cPlace < BattleRoad::kPlaces ? std::string(" at ") + NameOf(cPlace) : " on the road"));
    m_sightings[{aSide, aTarget}] = {aTarget, cPlace, cSeat.X, cSeat.Y, m_hours, cSeat.Army};
}

std::vector<War::Sighting> War::LeadersSeen(uint8_t aSide) const noexcept
{
    std::vector<Sighting> all;
    for (const auto& [who, sighting] : m_sightings)
    {
        if (who.first != aSide)
            continue;
        all.push_back(sighting);
        all.back().Hours = std::max(0., m_hours - sighting.Hours);
    }
    return all;
}

bool War::SeekLeader(uint8_t aSide, size_t aFrom, uint8_t aTarget, std::vector<size_t> aPlaces, uint32_t aCount, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || aTarget >= BattleSide::All().size() || aSide == aTarget || aFrom >= BattleRoad::kPlaces || !aCount)
        return cNo("whom are they to look for?");
    if (aPlaces.empty())
    {
        // His cities and his camp, always on to the closest one. Without any, the villages he has
        std::vector<size_t> theirs;
        for (int villages = 0; villages < 2 && theirs.empty(); ++villages)
        {
            for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
            {
                if (HolderOf(i) == aTarget && (i >= BattleRoad::kVillages) == (villages != 0))
                    theirs.push_back(i);
            }
        }
        size_t at = aFrom;
        while (!theirs.empty())
        {
            const auto cAway = [&](size_t aPlace) { return BattleRoad::Of(at, aPlace) ? BattleRoad::Of(at, aPlace)->GetLength() : 1e12; };
            const auto it = std::min_element(theirs.begin(), theirs.end(), [&](size_t aA, size_t aB) { return cAway(aA) < cAway(aB); });
            if (cAway(*it) < 1e12)
                aPlaces.push_back(at = *it);
            theirs.erase(it);
        }
    }
    else if (std::any_of(aPlaces.begin(), aPlaces.end(), [&](size_t aPlace) { return aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) == aSide; }))
        return cNo("they look only at places that aren't yours");
    size_t at = aFrom;
    for (const size_t cPlace : aPlaces)
    {
        if (cPlace == at || !BattleRoad::Of(at, cPlace) || !BattleRoad::Of(aFrom, cPlace))
            return cNo(std::string("there's no road to ") + NameOf(cPlace));
        at = cPlace;
    }
    if (aPlaces.empty())
        return cNo(std::string(BattleSide::All()[aTarget].cpName) + " have no place where he could be");
    const auto cOut = static_cast<uint32_t>(std::count_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == aSide && acSpy.Seeks == aTarget && !acSpy.IsBack && acSpy.Is != Spy::State::kDead; }));
    if (cOut >= kSpiesAtOnce)
        return cNo(std::to_string(cOut) + " spies of yours look for him already");
    uint32_t sent = 0;
    for (Spy& spy : m_spies)
    {
        if (sent == aCount || cOut + sent == kSpiesAtOnce)
            break;
        if (spy.Side != aSide || spy.Is != Spy::State::kWaits || spy.From != aFrom)
            continue;
        spy.Seeks = aTarget;
        spy.Places = aPlaces;
        // The second one begins at the other end
        if (sent % 2 && aPlaces.size() > 1 && std::all_of(aPlaces.begin(), aPlaces.end() - 1, [&](const size_t& acPlace) { return BattleRoad::Of(*(&acPlace + 1), acPlace) != nullptr; }))
            std::reverse(spy.Places.begin(), spy.Places.end());
        spy.Next = 0;
        spy.Start = aFrom;
        spy.Place = spy.Places.front();
        spy.Army = 0;
        spy.Is = Spy::State::kTravels;
        spy.IsBack = false;
        spy.Way = 0.;
        ++sent;
    }
    if (!sent)
        return cNo(std::string("no spy waits at ") + NameOf(aFrom) + ", buy one first");
    if (!acPlayer.empty())
        m_played.insert(aSide);
    if (sent < aCount)
        aWhyNot = "only " + std::to_string(sent) + (sent == 1 ? " goes" : " go");
    return true;
}

std::vector<War::Hunt> War::HuntsOf(uint8_t aSide) const noexcept
{
    std::vector<Hunt> all;
    for (const Spy& spy : m_spies)
    {
        if (spy.Side != aSide || spy.Seeks >= BattleSide::All().size())
            continue;
        const auto cIs = spy.Is == Spy::State::kDead || spy.Is == Spy::State::kFound ? Hunt::State::kCaught : spy.IsBack ? Hunt::State::kBack : spy.Is == Spy::State::kWatches ? Hunt::State::kLooks : Hunt::State::kRides;
        all.push_back({spy.Id, spy.Seeks, spy.Places, spy.Next, spy.X, spy.Y, spy.Is == Spy::State::kWatches ? std::max(0., spy.Looks) : spy.Seconds, cIs});
    }
    return all;
}

void War::WatchLeaders(double aSeconds) noexcept
{
    std::uniform_real_distribution<double> chance(0., 1.);
    for (auto& [side, lead] : m_leads)
    {
        if (lead.Is == Seat::State::kDead)
        {
            if (m_hours < lead.DeadUntil)
                continue;
            lead.Is = Seat::State::kSits;
            m_news.push_back(std::string(BattleSide::All()[side].cpName) + " have a leader again");
        }
        else if (lead.Is == Seat::State::kTravels)
        {
            const BattleRoad* pRoad = BattleRoad::Of(lead.Start, lead.To);
            lead.Way += std::max(m_rules.Road.Pace, 1.) * kLeadPace * aSeconds;
            if (pRoad && lead.Way < pRoad->GetLength())
                continue;
            lead.Is = Seat::State::kSits;
            if (HolderOf(lead.To) == side)
                lead.Chosen = lead.To;
        }
        else if (lead.Is == Seat::State::kWithArmy)
        {
            Army* pArmy = Find(lead.Army);
            if (pArmy && pArmy->Is <= State::kSiege)
            {
                if (pArmy->Is == State::kMarch)
                    pArmy->Walk.AddLord(); // after a fight they line up anew
                lead.Men = pArmy->Left.value_or(pArmy->Walk.GetAlive());
                lead.IsHomeward = pArmy->Why == Purpose::kHome;
                lead.To = pArmy->To;
                // Those they besiege see him
                const auto cHolder = pArmy->Is == State::kSiege ? HolderOf(pArmy->To) : std::nullopt;
                if (cHolder && *cHolder != side && chance(m_random) < aSeconds / kSpyFinds)
                    See(*cHolder, side);
                continue;
            }
            const uint32_t cArmy = std::exchange(lead.Army, 0u);
            const bool cIsLost = !lead.IsHomeward && (!pArmy || pArmy->Is == State::kLost) && HolderOf(lead.To) != side;
            if (cIsLost)
                lead.Is = Seat::State::kSits; // CaptureLeader looks at it
            if (const auto cWinner = cIsLost ? HolderOf(lead.To) : std::nullopt; cWinner && HeadFalls(side, *cWinner, lead.To))
                continue;
            // Home from where they were
            const size_t cSeat = SeatOf(side);
            lead.Start = lead.To;
            lead.Way = 0.;
            lead.To = cSeat;
            lead.Is = lead.IsHomeward || cSeat >= BattleRoad::kPlaces || lead.Start == cSeat || lead.Start >= BattleRoad::kPlaces || !BattleRoad::Of(lead.Start, cSeat) ? Seat::State::kSits : Seat::State::kTravels;
            lead.Asked = cArmy;
            lead.FledFrom = 0;
        }
    }
    // Whoever watches a place where one sits sees him in time, what somebody is there for doesn't matter
    for (const Spy& spy : m_spies)
    {
        if (spy.Is != Spy::State::kWatches)
            continue;
        const auto cOwner = HolderOf(spy.Place);
        if (!cOwner || *cOwner == spy.Side)
            continue;
        const Seat cSeat = LeaderAt(*cOwner);
        if (cSeat.Is != Seat::State::kSits || cSeat.Place != spy.Place)
            continue;
        const auto it = m_sightings.find({spy.Side, *cOwner});
        if ((it != m_sightings.end() && it->second.Place == spy.Place && m_hours - it->second.Hours < 1.) || chance(m_random) < aSeconds / kSpyFinds)
            See(spy.Side, *cOwner);
    }
    std::erase_if(m_sightings, [&](const auto& acOne) { return m_hours - acOne.second.Hours > kSeenOld; });
}

// Leaders nobody plays: one after the other moves to another city of his now and then, at most every fourth day
void War::MoveLeaders(double aHours) noexcept
{
    if (!m_rules.LeadersTravel)
        return;
    std::uniform_real_distribution<double> chance(0., 1.);
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_played.count(side) || BattleSide::All()[side].Decides || IsBeaten(side))
            continue;
        Lead& lead = m_leads[side];
        const size_t cSeat = SeatOf(side);
        if (lead.Is != Seat::State::kSits || cSeat >= BattleRoad::kPlaces)
            continue;
        // In a village, a farm or a camp only as long as no city is theirs, or as long as one can't get there
        const bool cHasNone = cSeat >= m_cities.size();
        if (m_hours - lead.MovedAt < (cHasNone ? 6. : 96.) || chance(m_random) >= aHours / (cHasNone ? 6. : 24.))
            continue;
        std::vector<size_t> others;
        for (size_t i = 0; i < m_cities.size(); ++i)
        {
            if (i != cSeat && HolderOf(i) == side && BattleRoad::Of(cSeat, i) && !IsThreatened(i))
                others.push_back(i);
        }
        std::string why;
        if (cHasNone && !others.empty() && std::find_if(others.begin(), others.end(), [&](size_t aCity) { return BattleGround::Of(aCity).Side == side; }) != others.end())
            std::erase_if(others, [&](size_t aCity) { return BattleGround::Of(aCity).Side != side; }); // his own hall first
        if (!others.empty())
            MoveLeader(side, others[static_cast<size_t>(chance(m_random) * 0.999 * static_cast<double>(others.size()))], {}, why);
    }
}

uint32_t War::TakeSpies(const Army& acArmy, uint32_t aCount) noexcept
{
    const BattleRoad* pRoad = acArmy.From < BattleRoad::kPlaces && acArmy.To < BattleRoad::kPlaces && acArmy.From != acArmy.To ? BattleRoad::Of(acArmy.From, acArmy.To) : nullptr;
    if (!pRoad || !BattleRoad::Of(acArmy.To, acArmy.From))
        return 0;
    const auto cOut = static_cast<uint32_t>(std::count_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) {
        return acSpy.Side == acArmy.Side && acSpy.Place == acArmy.To && (acSpy.Is == Spy::State::kWatches || (acSpy.Is == Spy::State::kTravels && !acSpy.IsBack));
    }));
    uint32_t sent = 0;
    for (Spy& spy : m_spies)
    {
        if (sent == aCount || cOut + sent >= kSpiesAtOnce)
            break;
        if (spy.Side != acArmy.Side || spy.Is != Spy::State::kWaits || spy.From != acArmy.From)
            continue;
        spy.Place = acArmy.To;
        spy.Army = acArmy.Id;
        spy.Is = Spy::State::kTravels;
        spy.IsBack = false;
        spy.Way = 0.;
        ++sent;
    }
    return sent;
}

bool War::CallSpy(uint32_t aId, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = std::find_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Id == aId; });
    if (it == m_spies.end() || it->Is == Spy::State::kDead)
    {
        aWhyNot = "nobody has heard of that spy any more";
        return false;
    }
    if (it->Is == Spy::State::kWaits || it->IsBack)
    {
        aWhyNot = it->Is == Spy::State::kWaits ? "he is at home" : "he is on his way home already";
        return false;
    }
    if (!acPlayer.empty())
        m_played.insert(it->Side);
    SetHome(*it);
    return true;
}

void War::WatchSpies(double aSeconds) noexcept
{
    AutoSpies(aSeconds);
    const double cPace = std::max(m_rules.Road.Pace, 1.);
    for (Spy& spy : m_spies)
    {
        if (spy.Is == Spy::State::kDead)
        {
            spy.Seconds -= aSeconds;
            continue;
        }
        if (RunsForIt(spy, aSeconds) || m_heldShadows.count(spy.Id))
            continue;
        if (spy.IsScout)
        {
            WalkScout(spy, aSeconds);
            continue;
        }
        if (spy.Is == Spy::State::kWaits)
        {
            if (HolderOf(spy.From) == spy.Side)
                continue;
            // His place is lost: he gets away to where their leader sits, if there's such a place
            const size_t cSeat = SeatOf(spy.Side);
            if (cSeat < BattleRoad::kPlaces && HolderOf(cSeat) == spy.Side)
            {
                spy.From = spy.Place = spy.Start = cSeat;
                if (const auto cMiddle = MiddleOf(cSeat))
                    spy.X = static_cast<float>(cMiddle->X), spy.Y = static_cast<float>(cMiddle->Y);
            }
            else
                spy.Is = Spy::State::kDead, spy.Seconds = kSpyListed;
            continue;
        }
        // His raid is over, or goes somewhere else: home
        if (spy.Army && !spy.IsBack)
        {
            const Army* pArmy = Find(spy.Army);
            if (!pArmy || pArmy->To != spy.Place || pArmy->Why != Purpose::kAttack || pArmy->Is > State::kSiege)
                SetHome(spy);
        }
        const BattleRoad* pRoad = BattleRoad::Of(spy.Start, spy.Place);
        const double cLength = pRoad ? pRoad->GetLength() : 0., cStops = std::max(cLength - kSpyKeepsOff, cLength / 2.);
        if (spy.Is == Spy::State::kWatches)
        {
            spy.Seconds = 0.;
            spy.Way = cStops;
            const bool cSeeks = spy.Seeks < BattleSide::All().size();
            if ((cSeeks || !spy.Places.empty()) && (spy.Looks -= aSeconds) <= 0.)
            {
                // He stays where he found him. Otherwise on to the next, or home when there's none
                const auto cLead = cSeeks ? LeaderAt(spy.Seeks) : decltype(LeaderAt(spy.Seeks)){};
                if (cSeeks && cLead.Is == Seat::State::kSits && cLead.Place == spy.Place && m_sightings.count({spy.Side, spy.Seeks}))
                    spy.Looks = 60.;
                else if (++spy.Next < spy.Places.size() && BattleRoad::Of(spy.Place, spy.Places[spy.Next]))
                {
                    spy.Start = std::exchange(spy.Place, spy.Places[spy.Next]);
                    spy.Way = kSpyKeepsOff;
                    spy.Is = Spy::State::kTravels;
                    continue;
                }
                else
                {
                    SetHome(spy);
                    continue;
                }
            }
            if (HolderOf(spy.Place) == spy.Side && (cSeeks || spy.Places.empty())) // it's theirs now: nothing left to watch
                SetHome(spy);
            else
                m_camps[spy.Side].Known[spy.Place] = {static_cast<double>(DefendersAt(spy.Place)), m_hours};
        }
        else
        {
            const double cSpeed = std::max(cPace * (spy.Is == Spy::State::kFound ? kSpyRuns : kSpyPace), kRunsAt);
            if (!spy.IsBack)
            {
                spy.Way += cSpeed * aSeconds;
                spy.Seconds = std::max(0., cStops - spy.Way) / cSpeed;
                if (spy.Way >= cStops)
                {
                    spy.Way = cStops;
                    spy.Is = Spy::State::kWatches;
                    spy.Looks = kSpyLooks;
                    m_camps[spy.Side].Known[spy.Place] = {static_cast<double>(DefendersAt(spy.Place)), m_hours};
                }
            }
            else
            {
                spy.Way -= cSpeed * aSeconds;
                spy.Seconds = std::max(0., spy.Way) / cSpeed;
                if (const BattleRoad* pHome = spy.Way <= 0. && spy.Start != spy.From ? BattleRoad::Of(spy.From, spy.Start) : nullptr)
                {
                    spy.Place = std::exchange(spy.Start, spy.From);
                    spy.Way = pHome->GetLength();
                    continue;
                }
                if (spy.Way <= 0.)
                {
                    spy.Way = 0.;
                    spy.Start = spy.From;
                    spy.Seeks = 0xFF;
                    spy.Places.clear();
                    spy.Next = 0;
                    spy.Is = Spy::State::kWaits;
                    spy.IsBack = false;
                    spy.Army = 0;
                    spy.Place = spy.From;
                }
            }
        }
        if (pRoad && spy.Is != Spy::State::kWaits)
        {
            const auto cAt = pRoad->At(std::clamp(spy.Way, 0., cLength));
            spy.X = static_cast<float>(cAt.X), spy.Y = static_cast<float>(cAt.Y);
        }
        else if (const auto cMiddle = MiddleOf(spy.From))
            spy.X = static_cast<float>(cMiddle->X), spy.Y = static_cast<float>(cMiddle->Y);
    }
    std::erase_if(m_spies, [](const Spy& acSpy) { return acSpy.Is == Spy::State::kDead && acSpy.Seconds <= 0.; });
}

void War::ComeBack(size_t aPlace, double aHours) noexcept
{
    constexpr float kBellHears = 45000.f; // nobody farther away hears it
    const auto cOwner = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    const auto cMiddle = aPlace < BattleRoad::kPlaces ? MiddleOf(aPlace) : std::nullopt;
    if (!cOwner || !cMiddle)
        return;
    const bool cIsNew = !IsRung(aPlace);
    Bell& bell = m_bells[aPlace];
    bell.Side = *cOwner;
    bell.Until = m_hours + std::max(aHours, 0.1);
    if (!IsHeld(aPlace))
    {
        m_held[aPlace] = *cOwner;
        bell.Holds = true;
    }
    uint32_t back = 0;
    for (Army& army : m_armies)
    {
        if ((army.Side != *cOwner && army.For != *cOwner) || army.Is != State::kMarch || army.To == aPlace || army.Why == Purpose::kHome)
            continue;
        const auto cHead = army.Walk.Head();
        if (!cHead || Flat(*cMiddle, cHead->X, cHead->Y) > kBellHears || PlaceNear(BattleRoad::Place{cHead->X, cHead->Y, 0.f}) != aPlace)
            continue;
        const uint32_t cMen = army.Walk.GetAlive();
        size_t from = army.From;
        const BattleRoad* pRoad = army.Waits <= 0. ? RoadBy(*cHead, army.From, aPlace, kRoadBack, from) : nullptr;
        for (auto& [order, issued] : m_issued)
        {
            if (issued.Army == army.Id && issued.Status != Status::kDone && issued.Status != Status::kLost)
            {
                issued.Status = Status::kChanged;
                issued.Why = std::string("the bell of ") + NameOf(aPlace) + " called them back";
            }
        }
        if (!pRoad)
        {
            // They hadn't left yet, or no road leads back from where they are: only those of the place itself are in again
            if (army.From != aPlace)
                continue;
            army.Is = State::kHeld;
            army.Over = 0.;
            army.Walk.Stop();
            GoHome(army.Side, cMen, aPlace, army.Mix);
        }
        else
        {
            army.Why = Purpose::kHelp;
            army.To = aPlace;
            army.From = from;
            army.Via.clear();
            army.Then = BattleRoad::kPlaces;
            army.IsMet = true;
            army.Told.clear();
            army.Says = std::string("The bell of ") + NameOf(aPlace) + " rings. Back!";
            army.Walk.Turn(*pRoad);
            army.Walk.Hurry(2.f);
        }
        back += cMen;
    }
    for (auto& [id, route] : m_routes)
    {
        if (route.From == aPlace && route.Side == *cOwner)
            route.Is = Route::State::kHome;
    }
    if (cIsNew)
        m_news.push_back(std::string("the bell of ") + NameOf(aPlace) + " rings: " + BattleSide::TheMen(*cOwner) + " on its land come back to defend it" + (back ? ", " + std::to_string(back) + " who had set out turn round" : ""));
}

void War::StopBell(size_t aPlace) noexcept
{
    const auto it = m_bells.find(aPlace);
    if (it == m_bells.end())
        return;
    if (const auto cHeld = m_held.find(aPlace); it->second.Holds && cHeld != m_held.end() && cHeld->second == it->second.Side)
        m_held.erase(cHeld);
    m_bells.erase(it);
}

bool War::IsRung(size_t aPlace) const noexcept
{
    const auto it = m_bells.find(aPlace);
    return it != m_bells.end() && HolderOf(aPlace) == it->second.Side;
}

bool War::IsCalledIn(size_t aPlace) const noexcept
{
    const auto it = m_bells.find(aPlace);
    return IsRung(aPlace) && !it->second.FolkOut;
}

void War::WatchRoads() noexcept
{
    constexpr float kFromTheOutpost = 3500.f, kFromThePlace = 7000.f;
    constexpr uint32_t kNobodyMinds = 5; // so few of them could be anybody
    std::vector<std::pair<uint32_t, std::string>> seen;
    for (const Army& army : m_armies)
    {
        if (army.Why != Purpose::kAttack || army.Is != State::kMarch || army.Waits > 0. || army.Spotted == army.To || army.To >= BattleRoad::kPlaces || army.Walk.GetAlive() < kNobodyMinds || IsHiding(army))
            continue;
        const auto cOwner = HolderOf(army.To);
        const auto cHead = army.Walk.Head();
        const auto cMiddle = MiddleOf(army.To);
        if (!cOwner || !cHead || !cMiddle || *cOwner == army.Side || ReadyAt(army.To) + (TownAt(army.To) ? TownAt(army.To)->Guards : 0.) < 1.)
            continue;
        const auto posts = BattleMuster::OutpostsOf(army.To);
        const bool cByOutpost = std::any_of(posts.begin(), posts.end(), [&](const BattleMuster::Outpost& acPost) { return Flat(acPost.At, cHead->X, cHead->Y) < kFromTheOutpost; });
        if (!cByOutpost && Flat(*cMiddle, cHead->X, cHead->Y) > kFromThePlace)
            continue;
        const uint32_t cMen = army.Walk.GetAlive();
        seen.emplace_back(army.Id, std::string(cByOutpost ? "the outpost of " : "the watch of ") + NameOf(army.To) + " has seen " + (cMen < 20 ? "a band of " : cMen < 60 ? "some " + std::to_string((cMen + 5) / 10 * 10) + " " : cMen < 150 ? "about a hundred " : "an army of ") + MenOf(army.Side) + " on the road");
    }
    for (auto& [id, news] : seen)
    {
        const auto it = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Id == id; });
        if (it == m_armies.end())
            continue;
        it->Spotted = it->To;
        if (!IsRung(it->To)) // the others of a storm come right behind them
            m_news.push_back(std::move(news));
        m_gates.Ring(it->To);
        ComeBack(it->To, 2.);
    }
}

void War::WatchBells() noexcept
{
    WatchRoads();
    std::vector<size_t> over;
    for (const auto& [place, bell] : m_bells)
    {
        if (HolderOf(place) != bell.Side || (m_hours >= bell.Until && !IsThreatened(place) && !IsStormed(place)))
            over.push_back(place);
    }
    for (const size_t cPlace : over)
        StopBell(cPlace);
}

bool War::CheckRoute(uint8_t aSide, size_t aFrom, const std::vector<Route::Stop>& acStops, bool aIsRound, std::string& aWhyNot) const noexcept
{
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    const auto cHasRoad = [](size_t aOne, size_t aOther) { return aOne == aOther || (BattleRoad::Of(aOne, aOther) && BattleRoad::Of(aOther, aOne)); };
    if (aSide >= BattleSide::All().size() || aFrom >= BattleRoad::kPlaces || HolderOf(aFrom) != aSide)
        return cNo("that place isn't yours");
    if (acStops.empty() || acStops.size() > 12)
        return cNo("a route has 1 to 12 stops");
    // Where they stand: at a place, or on the road between two
    size_t one = aFrom, other = aFrom;
    for (const Route::Stop& stop : acStops)
    {
        if (stop.Place >= BattleRoad::kPlaces || stop.To >= BattleRoad::kPlaces)
            return cNo("nobody knows that place");
        if (stop.Place == stop.To)
        {
            const auto cOwner = HolderOf(stop.Place);
            if (cOwner && *cOwner != aSide && GetRelation(aSide, *cOwner) != Relation::kAlly)
                return cNo(std::string(NameOf(stop.Place)) + " is held by others, a patrol can't stop there");
            if (stop.Place != one && stop.Place != other && !(one == other && cHasRoad(one, stop.Place)))
                return cNo(one == other ? std::string("there's no road from ") + NameOf(one) + " to " + NameOf(stop.Place) : std::string("after a point on a road the next stop is one of its two ends"));
            one = other = stop.Place;
            continue;
        }
        if (!cHasRoad(stop.Place, stop.To))
            return cNo(std::string("there's no road between ") + NameOf(stop.Place) + " and " + NameOf(stop.To));
        const bool cIsOnIt = (one == stop.Place || one == stop.To) && (other == stop.Place || other == stop.To);
        if (!cIsOnIt && !(one == other && cHasRoad(one, stop.Place)))
            return cNo(std::string("there's no road from ") + NameOf(one) + " to " + NameOf(stop.Place));
        one = stop.Place, other = stop.To;
    }
    double hours = 0.;
    for (const Route::Stop& stop : acStops)
        hours += std::isfinite(stop.Hours) ? std::max(stop.Hours, 0.) : kMostRest * 2.;
    if (hours > kMostRest)
        return cNo("they wait 12 hours at most, all stops together");
    if (aIsRound && one != aFrom && other != aFrom && !(one == other && cHasRoad(one, aFrom)))
        return cNo(std::string("there's no road from the last stop home to ") + NameOf(aFrom));
    return true;
}

bool War::SendRoute(const Route& acRoute, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    if (!CheckRoute(acRoute.Side, acRoute.From, acRoute.Stops, acRoute.IsRound, aWhyNot))
        return false;
    Route route = acRoute;
    route.Id = ++m_lastRoute;
    route.By = acPlayer;
    route.Men = route.Laps = 0;
    route.Next = 0;
    route.Seconds = 0.;
    route.Version = 1;
    route.Is = Route::State::kRests;
    for (Route::Stop& stop : route.Stops)
        stop.Part = stop.Place == stop.To ? 0. : std::clamp(stop.Part, 0.05, 0.95);
    if (const auto cMiddle = MiddleOf(route.From))
        route.X = cMiddle->X, route.Y = cMiddle->Y;
    Command command{};
    command.What = Command::Kind::kPatrol;
    command.Side = route.Side;
    command.Player = acPlayer;
    command.To = route.Commander;
    command.From = command.Target = static_cast<uint8_t>(route.From);
    command.Count = static_cast<uint16_t>(std::min<uint32_t>(route.Most, 60000));
    command.Route = route.Id;
    const uint32_t cId = route.Id;
    m_routes[cId] = std::move(route);
    const uint32_t cOrder = Issue(command, aWhyNot);
    if (!cOrder)
    {
        m_routes.erase(cId);
        return false;
    }
    m_routeOrders[cId].push_back(cOrder);
    return true;
}

bool War::ChangeRoute(uint32_t aId, std::vector<Route::Stop> aStops, bool aIsRound, uint32_t aMen, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = m_routes.find(aId);
    if (it == m_routes.end() || it->second.Is == Route::State::kHome)
    {
        aWhyNot = "nobody walks that route any more";
        return false;
    }
    Route& route = it->second;
    if (!CheckRoute(route.Side, route.From, aStops, aIsRound, aWhyNot))
        return false;
    for (Route::Stop& stop : aStops)
        stop.Part = stop.Place == stop.To ? 0. : std::clamp(stop.Part, 0.05, 0.95);
    const auto cIsSame = [](const Route::Stop& acOne, const Route::Stop& acOther) { return acOne.Place == acOther.Place && acOne.To == acOther.To && std::abs(acOne.Part - acOther.Part) < 0.01; };
    if (aIsRound != route.IsRound || !std::equal(aStops.begin(), aStops.end(), route.Stops.begin(), route.Stops.end(), cIsSame))
    {
        route.Stops = std::move(aStops);
        route.IsRound = aIsRound;
        ++route.Version;
    }
    if (!acPlayer.empty())
        m_played.insert(route.Side);
    if (aMen > std::max(route.Men, route.Most))
    {
        Command command{};
        command.What = Command::Kind::kPatrol;
        command.Side = route.Side;
        command.Player = acPlayer;
        command.From = command.Target = static_cast<uint8_t>(route.From);
        command.Count = static_cast<uint16_t>(std::min<uint32_t>(aMen - std::max(route.Men, route.Most), 60000));
        command.Route = aId;
        std::string no;
        if (const uint32_t cOrder = Issue(command, no))
            m_routeOrders[aId].push_back(cOrder);
        else
            aWhyNot = "the stops are changed, but no more men go: " + no;
    }
    return true;
}

bool War::EndRoute(uint32_t aId, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = m_routes.find(aId);
    if (it == m_routes.end())
    {
        aWhyNot = "nobody walks that route any more";
        return false;
    }
    if (!acPlayer.empty())
        m_played.insert(it->second.Side);
    it->second.Is = Route::State::kHome;
    return true;
}

const War::Route* War::RouteOf(uint32_t aId) const noexcept
{
    const auto it = m_routes.find(aId);
    return it == m_routes.end() ? nullptr : &it->second;
}

std::vector<War::Route> War::RoutesOf(uint8_t aSide) const noexcept
{
    std::vector<Route> all;
    for (const auto& [id, route] : m_routes)
    {
        if (route.Side == aSide && !route.Squad)
            all.push_back(route);
    }
    return all;
}

void War::SetRouteAt(uint32_t aId, uint32_t aMen, float aX, float aY, size_t aNext, double aSeconds, uint32_t aLaps, Route::State aIs, bool aIsFirst) noexcept
{
    const auto it = m_routes.find(aId);
    if (it == m_routes.end())
        return;
    Route& route = it->second;
    if (!aIsFirst)
    {
        route.Men += aMen;
        return;
    }
    route.Men = aMen;
    route.X = aX, route.Y = aY;
    route.Next = aNext;
    route.Seconds = aSeconds;
    route.Laps = aLaps;
    if (route.Is != Route::State::kHome)
        route.Is = aIs;
}

// A route is over when everything its men went out with is: they're back, dead, or the courier never got there
void War::WatchRoutes() noexcept
{
    for (auto it = m_routes.begin(); it != m_routes.end();)
    {
        const auto cOrders = m_routeOrders.find(it->first);
        const bool cIsOver = cOrders == m_routeOrders.end() || std::all_of(cOrders->second.begin(), cOrders->second.end(), [&](uint32_t aOrder) {
            const auto cIssued = m_issued.find(aOrder);
            return cIssued == m_issued.end() || (!IsRiding(aOrder) && !m_walks.count(aOrder) && (cIssued->second.Status == Status::kDone || cIssued->second.Status == Status::kLost));
        });
        if (cIsOver)
        {
            if (cOrders != m_routeOrders.end())
                m_routeOrders.erase(cOrders);
            it = m_routes.erase(it);
        }
        else
            ++it;
    }
}

void War::WatchRiders(double aSeconds) noexcept
{
    WatchRoutes();
    WatchBells();
    WatchSpies(aSeconds);
    MoveThieves(aSeconds);
    WatchBarracks(aSeconds);
    WatchLeaders(aSeconds);
    m_batch.reset();
    std::vector<uint32_t> there;
    for (auto& [order, riding] : m_riding)
    {
        if ((riding.Latest -= aSeconds) <= 0.)
            there.push_back(order);
    }
    for (const uint32_t cOrder : there)
        Deliver(cOrder, true);
}

uint32_t War::Carry(const Command& acTold, std::string& aWhyNot, uint32_t aOrder, bool aIsDry) noexcept
{
    const ByHand cHand(*this, !acTold.Player.empty());
    const Command acCommand = WithOfficers(acTold);
    if (!acTold.Officers.empty() && acCommand.Officers.empty())
    {
        aWhyNot = "none of those commanders is there any more";
        return 0u;
    }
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
        // Whoever still walks or rides because of one needs it: a patrol without its order was gone from the road (31/12)
        while (m_issued.size() > kOrders)
        {
            const auto cIsOver = [&](const auto& acOne) { return acOne.second.Status >= Status::kDone && !IsRiding(acOne.first) && !m_walks.count(acOne.first); };
            auto it = std::find_if(m_issued.begin(), m_issued.end(), [&](const auto& acOne) { return acOne.second.Cmd.Player.empty() && cIsOver(acOne); });
            if (it == m_issued.end())
                it = std::find_if(m_issued.begin(), m_issued.end(), cIsOver);
            if (it == m_issued.end() && m_issued.size() <= kOrders * 20)
                break;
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
    if (acCommand.What >= Command::Kind::kShutGates && acCommand.What <= Command::Kind::kRetreat)
    {
        if (HolderOf(cTo) != cSide)
            return cNo("that place isn't yours");
        if (acCommand.What != Command::Kind::kRetreat && !m_gates.Has(cTo))
            return cNo("there are no gates");
        if (aIsDry)
            return ~0u;
        if (!(acCommand.What == Command::Kind::kRetreat ? RingRetreat(cTo, acCommand.Player, aWhyNot) : SetGates(cTo, acCommand.What == Command::Kind::kShutGates, acCommand.Player, aWhyNot)))
            return 0;
        issued.Status = Status::kDone;
        return cKeep();
    }
    if (acCommand.What == Command::Kind::kPatrol)
    {
        if (HolderOf(cFrom) != cSide)
            return cNo("that place isn't yours");
        if (cFrom != cTo && (!BattleRoad::Of(cFrom, cTo) || !BattleRoad::Of(cTo, cFrom)))
            return cNo("there's no road");
        if (cIsLed)
            return aIsDry ? ~0u : cTell(cKeep(), acCommand.Count ? acCommand.Count : kOwnMen);
        const auto cSquad = m_routes.find(acCommand.Route);
        const uint32_t cSquadId = acCommand.Route && cSquad != m_routes.end() ? cSquad->second.Squad : 0u;
        const double cCan = WhoCanGo(cSide, cFrom);
        const Kinds cMen = PickMen(cSide, cFrom, acCommand.Men, cCan);
        const uint32_t cPicked = std::accumulate(cMen.begin(), cMen.end(), 0u);
        const bool cHasKinds = std::any_of(acCommand.Men.begin(), acCommand.Men.end(), [](uint16_t aOne) { return aOne; });
        const double cSoldiers = cHasKinds ? cPicked : std::min(static_cast<double>(std::min(acCommand.Count ? uint32_t{acCommand.Count} : kUsualRound, cSquadId ? kMostInSquad : kMostOnRound)), cCan);
        if (cHasKinds && !cPicked)
        {
            aWhyNot = WhoStays(cSide, cFrom);
            return 0u;
        }
        if (cSoldiers < (cSquadId ? 1. : kFewest))
            return cNo("too few can leave, the others guard the place");
        if (aIsDry)
            return ~0u;
        TakeMen(cSide, cFrom, Count(cSoldiers), cMen);
        WarMix::Men each{};
        std::copy(cMen.begin(), cMen.end(), each.begin());
        const BattleSide::Mix cMix = cHasKinds ? WarMix::Parts(each) : BattleSide::Mix{};
        if (acCommand.Count && Count(cSoldiers) < acCommand.Count)
        {
            issued.Status = Status::kChanged;
            issued.Why = "only " + std::to_string(Count(cSoldiers)) + " walk";
        }
        const uint32_t cOrder = cKeep();
        const uint32_t cGroups = (Count(cSoldiers) + kRoundMen - 1) / kRoundMen;
        for (uint32_t i = 0; i < cGroups; ++i)
            m_rounds.push_back({cOrder, cSide, cFrom, cTo, Count(cSoldiers) / cGroups + (i < Count(cSoldiers) % cGroups ? 1u : 0u), acCommand.Player.empty(), acCommand.Route, cMix, cSquadId});
        if (const auto cOut = m_squads.find(cSquadId); cSquadId && cOut != m_squads.end())
        {
            cOut->second.Order = cOrder;
            cOut->second.Sent = cOut->second.Count = Count(cSoldiers);
            cOut->second.Men = cHasKinds ? cMen : acCommand.Men;
        }
        m_walks[cOrder] = {cGroups, 0, cFrom, Count(cSoldiers)};
        if (const auto cRoute = m_routes.find(acCommand.Route); acCommand.Route && cRoute != m_routes.end())
        {
            cRoute->second.Most = cRoute->second.Men + Count(cSoldiers);
            if (cRoute->second.Is == Route::State::kRests)
                cRoute->second.Is = Route::State::kWalks;
        }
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
        m_heldUntil.erase(cTo);
        if (acCommand.Hours)
            m_heldUntil[cTo] = m_hours + std::min<double>(acCommand.Hours, kMostRest);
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
    if (acCommand.Joins)
    {
        const uint32_t cArmy = FollowMen(acCommand, issued, aWhyNot, aIsDry);
        return !cArmy || aIsDry ? cArmy : cKeep();
    }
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
        if (acCommand.Player.empty() && !acCommand.IsRecruit ? IsBarred(cSide, *cOwner, cTo) : HasSworn(cSide, *cOwner))
            return cNo("you have a truce with them");
        if (!IsAttackable(cTo))
            return cNo("nobody can take that place now");
        if (RaidsOf(cSide) >= m_rules.Posts.Raids && !acCommand.Rally)
            return cNo("you attack as many places as you can already");
        if (const auto cRally = m_rallies.find(acCommand.Rally); acCommand.Rally && (cRally == m_rallies.end() || cRally->second.Is != Rally::State::kGathers || cRally->second.Target != cTo))
            return cNo("nobody gathers there any more");
        if (!MayTake(cSide, cFrom, cTo, acCommand.Engines, aWhyNot))
            return 0u;
    }
    else if (*cOwner != cSide && cRelation != Relation::kAlly)
        return cNo("men are sent only to your own places and your allies'");
    if (!acCommand.Plan.Via.empty())
    {
        std::vector<uint8_t> path = acCommand.Plan.Via;
        path.push_back(static_cast<uint8_t>(cTo));
        if (!CheckPath(cSide, cFrom, path, aWhyNot))
            return 0u;
    }
    // To war: everybody but those who can't be missing on the walls
    const double cCan = acCommand.IsMuster ? std::min<double>(std::max(0., std::floor(ReadyAt(cFrom)) - m_rules.Posts.Garrison), m_rules.Posts.Most) : WhoCanGo(cSide, cFrom);
    const Kinds cMen = PickMen(cSide, cFrom, acCommand.Men, cCan);
    const bool cHasKinds = std::any_of(acCommand.Men.begin(), acCommand.Men.end(), [](uint16_t aOne) { return aOne; });
    const uint32_t cOutThere = acCommand.IsMuster && acCommand.RoadGuards ? MenAt(cSide, static_cast<uint8_t>(cFrom)).OnPatrol + MenAt(cSide, static_cast<uint8_t>(cFrom)).AtCheckpoints : 0u;
    const double cSoldiers = cHasKinds ? std::accumulate(cMen.begin(), cMen.end(), 0u) : acCommand.Count ? std::min<double>(acCommand.Count, cCan) : cCan;
    if (cHasKinds && cSoldiers < 1.)
    {
        aWhyNot = WhoStays(cSide, cFrom);
        return 0u;
    }
    if (cSoldiers < (cHasKinds || cOutThere >= kFewest ? 1. : kFewest))
        return cNo("too few can leave, the others guard the place");
    if (aIsDry)
        return BattleRoad::Of(cFrom, cTo) ? ~0u : cNo("there's no road");
    for (const uint32_t cId : acCommand.Officers)
    {
        if (const auto cOne = FindOfficer(cId))
            m_picked.emplace_back(cId, cOne->Men);
    }
    Army* pArmy = Send(cSide, cIsAttack ? Purpose::kAttack : Purpose::kHelp, cFrom, cTo, Count(cSoldiers), !acCommand.Player.empty(), 0., cIsLed ? kWaitsForLead * 2. : 0., 0, acCommand.Plan.Via);
    m_picked.clear();
    if (!pArmy)
        return cNo("there's no road");
    TakeMen(cSide, cFrom, Count(cSoldiers), cMen);
    if (cHasKinds)
    {
        WarMix::Men each{};
        std::copy(cMen.begin(), cMen.end(), each.begin());
        Dress(pArmy, WarMix::Parts(each));
    }
    if (acCommand.IsMuster)
    {
        // Outside, until the others are in
        pArmy->Musters = true;
        pArmy->Waits = kMusters;
        for (auto& [_, squad] : m_squads)
        {
            const auto cRoute = m_routes.find(squad.Route);
            if (!acCommand.RoadGuards || squad.Side != cSide || squad.Home != cFrom || cRoute == m_routes.end())
                continue;
            cRoute->second.Is = Route::State::kHome;
            squad.Then.reset();
            squad.Musters = pArmy->Id;
            pArmy->Waits = kMusterMost;
        }
        for (auto& [_, route] : m_routes)
        {
            if (!acCommand.RoadGuards || route.Squad || route.Side != cSide || route.From != cFrom || route.Is == Route::State::kHome)
                continue;
            route.Is = Route::State::kHome;
            pArmy->Waits = kMusterMost;
        }
        pArmy->Says = std::string("We gather outside of ") + NameOf(cFrom) + ".";
    }
    else
    m_setOffs.push_back({cFrom, cTo, cSide, pArmy->Id, Count(cSoldiers)});
    if (!acCommand.Player.empty())
        pArmy->Told.insert(acCommand.Player);
    if (cIsLed)
        pArmy->Told.insert(acCommand.To);
    m_held.erase(cFrom);
    if (cIsAttack)
        pArmy->Plan = acCommand.Plan;
    if (cIsAttack && acCommand.Rally)
    {
        pArmy->Rally = acCommand.Rally;
        if (!MeetsOthers(*pArmy))
            pArmy->Rally = 0;
        if (const auto cRally = m_rallies.find(acCommand.Rally); acCommand.IsRecruit && cRally != m_rallies.end())
            pArmy->For = cRally->second.Side; // they come because he asked
    }
    if (cIsAttack && (acCommand.Engines != std::array<uint8_t, 2>{} || !acCommand.Player.empty()))
        TakeAlong(*pArmy, acCommand.Engines);
    issued.Army = pArmy->Id;
    if (cIsAttack && acCommand.Spies)
        TakeSpies(*pArmy, acCommand.Spies);
    if (std::string no; cIsAttack && acCommand.WithLeader)
        LeaderJoins(cSide, pArmy->Id, acCommand.Player, no);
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
    if (PartOf(aPlace) != aPlace)
        return 0; // its men are those of the whole
    if (aPlace < m_cities.size())
        return Count(std::clamp(BattleGround::All()[aPlace].Folk * kMenPerHead, std::min(kCityAtLeast, cMost), cMost));
    if (!pPost || !TownAt(aPlace))
        return Count(cMost);
    if (aPlace >= BattleRoad::kFarms && aPlace < BattleRoad::kTowns)
        return Count(std::min(6. + 2. * pPost->Folk, cMost));
    return Count(std::clamp(pPost->Folk * kMenPerHead, std::min(kVillageAtLeast, cMost), std::min<double>(pPost->Folk >= 25 && aPlace >= BattleRoad::kSettlements ? 120. : m_rules.Posts.Village, cMost)));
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
            const BattleRoad* pRoad = pArmy ? BattleRoad::Along(pArmy->From, pArmy->Via, pArmy->To) : nullptr;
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

void War::EndRound(uint32_t aOrder, uint8_t aSide, size_t aFrom, uint32_t aMen, uint32_t aSquad) noexcept
{
    const auto cSquad = m_squads.find(aSquad);
    BattleSide::Mix mix{};
    if (aSquad && cSquad != m_squads.end())
    {
        WarMix::Men men{};
        std::copy(cSquad->second.Men.begin(), cSquad->second.Men.end(), men.begin());
        mix = WarMix::Count(men) > 0. ? WarMix::Parts(men) : mix;
        cSquad->second.Back += aMen;
    }
    const auto cMusters = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Musters && acArmy.Side == aSide && acArmy.From == aFrom && acArmy.Waits > 0. && acArmy.Is == State::kMarch && acArmy.Walk.IsOn(); });
    if (aMen && cMusters != m_armies.end())
        AddMen(*cMusters, aMen, mix); // straight to those who gather outside
    else if (aMen)
        GoHome(aSide, aMen, aFrom, mix);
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
        if (issued.Status == Status::kDone || issued.Status == Status::kLost || !issued.Army || issued.Cmd.What == Command::Kind::kPlan || issued.Cmd.What == Command::Kind::kHome || issued.Cmd.What == Command::Kind::kWait)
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

void War::SaveUp(uint8_t aSide, double aGold) noexcept
{
    if (aSide >= m_camps.size())
        return;
    if (aGold <= 0.)
        m_saves.erase(aSide);
    else
        m_saves[aSide] = {std::min(aGold, 100000.), 0., true};
}

const War::Saving* War::SavingOf(uint8_t aSide) const noexcept
{
    const auto it = m_saves.find(aSide);
    return it == m_saves.end() || !m_played.count(aSide) || (it->second.Until > 0. && it->second.Until < m_hours) ? nullptr : &it->second;
}

bool War::CanPay(uint8_t aSide, double aGold) const noexcept
{
    constexpr double kSavesFor = 4.; // hours of the game
    if (!m_treasury.IsOn())
        return true;
    const auto it = m_saves.find(aSide);
    const bool cIsOwn = it != m_saves.end() && it->second.Until <= 0.; // how much they said themselves stays
    if (m_treasury.Of(aSide).Chest >= aGold)
    {
        if (it != m_saves.end() && !cIsOwn && it->second.Gold <= aGold)
            m_saves.erase(it);
        return true;
    }
    if (!cIsOwn)
        m_saves[aSide] = {SavingOf(aSide) ? std::max(aGold, SavesOf(aSide)) : aGold, m_hours + kSavesFor, false};
    else
        it->second.Gold = std::max(it->second.Gold, aGold);
    return false;
}

std::string War::WhoStays(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto cThere = static_cast<int>(ReadyAt(aPlace)), cCan = static_cast<int>(WhoCanGo(aSide, aPlace));
    if (cCan > 0)
        return "none of that kind is there, " + std::to_string(cCan) + " others could leave";
    return cThere ? "the " + std::to_string(cThere) + " who are there guard it. Train more first" : "nobody is in its barracks. Train some first";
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
    // Those who are there, and one for every kPlatoon of the men none of them takes
    return static_cast<uint16_t>(const_cast<War*>(this)->AtHome(aSide, aPlace).size() + (LooseMenAt(aSide, aPlace) + BattleSide::kPlatoon - 1) / BattleSide::kPlatoon);
}

double War::MostAt(size_t aPost) const noexcept
{
    const auto& post = BattleMuster::All()[aPost];
    const size_t cPlace = post.Hold;
    const auto cHolder = HolderOf(cPlace);
    if (!cHolder)
        return 0.;
    if (cPlace == BattleRoad::kTown && *cHolder == BattleSide::Find("dragonborn")) // 31/12: none of the Covenant wait out in the open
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

bool War::SetMix(uint8_t aSide, uint8_t aPlace, std::span<const uint8_t> aWeights) noexcept
{
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return false;
    BattleSide::Mix weights{};
    std::copy_n(aWeights.begin(), std::min(aWeights.size(), weights.size()), weights.begin());
    weights = WarMix::Fit(aSide, weights);
    if (WarMix::IsEmpty(weights))
        m_mix.erase(aPlace);
    else
        m_mix[aPlace] = {aSide, weights};
    return true;
}

bool War::HasRange(size_t aPlace) const noexcept
{
    // The home bases and the town of the Dragonborn have theirs indoors
    if (aPlace >= BattleRoad::kPlaces || (SizeOf(aPlace) == Size::kSmall && !ArcheryRangeAt(aPlace)))
        return false;
    const auto posts = BattleMuster::All();
    for (size_t i = 0; i < posts.size() && i < m_posts.size(); ++i)
    {
        if (posts[i].Hold == aPlace && OpenAt(i))
            return true;
    }
    return false;
}

bool War::HasAnyRange(uint8_t aSide) const noexcept
{
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (HolderOf(place) == aSide && HasRange(place))
            return true;
    }
    return false;
}

BattleSide::Mix War::TrainsAt(uint8_t aSide, size_t aPlace) const noexcept
{
    if (const int cNext = NextInQueue(aSide, aPlace); cNext >= 0)
    {
        BattleSide::Mix one{};
        one[static_cast<size_t>(cNext)] = 100;
        return one;
    }
    BattleSide::Mix mix = MixAt(aSide, aPlace);
    if (HasRange(aPlace))
    {
        // A leader who plays by himself has a few on horses, as long as there's gold for it
        if (aSide >= BattleSide::All().size() || m_played.count(aSide) || (m_treasury.IsOn() && m_treasury.Of(aSide).Chest < 10. * m_treasury.PriceOf(aSide)))
            return mix;
        if (WarMix::IsEmpty(mix))
            mix = WarMix::Usual(aSide);
        uint32_t all = 0;
        for (const uint8_t cOne : mix)
            all += cOne;
        mix[WarMix::kHorse] = std::max(mix[WarMix::kHorse], static_cast<uint8_t>(std::min(all / 16, 100u)));
        return mix;
    }
    if (WarMix::IsEmpty(mix))
        mix = WarMix::Usual(aSide);
    mix[WarMix::kHorse] = mix[WarMix::kBow] = 0;
    return WarMix::IsEmpty(mix) ? BattleSide::Mix{100} : mix;
}

BattleSide::Mix War::MixAt(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto it = m_mix.find(aPlace);
    return it != m_mix.end() && it->second.first == aSide ? it->second.second : BattleSide::Mix{};
}

War::Heads War::MenByKind(uint8_t aSide, uint8_t aPlace) const noexcept
{
    Heads men{};
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return men;
    const BattleSide::Mix mix = StockAt(aPlace);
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

bool War::IsRaiding(uint8_t aSide) const noexcept
{
    if (IsUnderAttack(aSide))
        return true;
    return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Why == Purpose::kAttack && (acArmy.Side == aSide || HolderOf(acArmy.To) == aSide); });
}

void War::SetEndless(uint8_t aSide, bool aIsOn, const std::string& acPlayer) noexcept
{
    if (aSide >= BattleSide::All().size())
        return;
    if (aIsOn)
        m_endless.insert(aSide);
    else
        m_endless.erase(aSide);
    if (!acPlayer.empty())
        m_played.insert(aSide);
}

bool War::TrainsByItself(uint8_t aSide, size_t aPlace) const noexcept
{
    return !m_played.count(aSide) || (IsRaiding(aSide) && (IsEndless(aSide) || QueueOf(aSide, aPlace) != nullptr)) || (IsEndless(aSide) && m_owed.count(aSide));
}

War::Coming War::ComingAt(uint8_t aSide, uint8_t aPlace) const noexcept
{
    Coming coming;
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return coming;
    const double cPace = m_rules.Trains * m_camps[aSide].Speed, cEvery = std::max(m_rules.Posts.Every, 0.1);
    for (size_t i = 0; i < m_posts.size(); ++i)
    {
        const Post& post = m_posts[i];
        if (BattleMuster::All()[i].Hold != aPlace || !post.More || post.MoreFor != aSide)
            continue;
        const double cIn = cPace > 0. ? std::max(0., cEvery - post.MoreDue) / cPace : 0.;
        if (!coming.Men || cIn < coming.Seconds)
        {
            coming.Seconds = cIn;
            coming.Done = std::clamp(post.MoreDue / cEvery, 0., 1.);
            coming.Kind = static_cast<uint8_t>(std::max_element(post.MoreAre.begin(), post.MoreAre.end()) - post.MoreAre.begin());
        }
        coming.Men += post.More;
    }
    return coming;
}

uint32_t War::MadeAt(size_t aPlace) const noexcept
{
    uint32_t made = 0;
    for (size_t i = 0; i < m_posts.size(); ++i)
        made += BattleMuster::All()[i].Hold == aPlace ? m_posts[i].Made : 0;
    return made;
}

War::Next War::NextOf(uint8_t aSide, uint8_t aPlace) const noexcept
{
    Next next;
    if (!m_rules.Posts.IsOn || aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide || IsPaused(aPlace) || !TrainsByItself(aSide, aPlace))
        return next;
    const double cPace = m_rules.Trains * m_camps[aSide].Speed, cEvery = std::max(m_rules.Posts.Every, 0.1);
    if (cPace <= 0. || (m_treasury.IsOn() && SavesOf(aSide) > 0. && m_treasury.Of(aSide).Chest < SavesOf(aSide) + m_treasury.PriceOf(aSide)) || (m_treasury.IsOn() && ReadyAt(aPlace) >= m_rules.Posts.Garrison && m_treasury.Of(aSide).Chest < m_treasury.PriceOf(aSide)))
        return next;
    for (size_t i = 0; i < m_posts.size(); ++i)
    {
        if (BattleMuster::All()[i].Hold != aPlace || (ReadyAt(aPlace) >= MostAt(i) && !(m_played.count(aSide) && IsEndless(aSide))) || !OpenAt(i))
            continue;
        const double cIn = std::max(0., cEvery - m_posts[i].Due) / (m_posts[i].Pace > 0. ? m_posts[i].Pace : cPace);
        if (next.seconds < 0. || cIn < next.seconds)
        {
            next.seconds = cIn;
            next.done = std::clamp(m_posts[i].Due / cEvery, 0., 1.);
        }
    }
    const auto cMix = TrainsAt(aSide, aPlace);
    const auto cMost = static_cast<size_t>(std::max_element(cMix.begin(), cMix.end()) - cMix.begin());
    static constexpr BattleSide::Mix kOf{BattleSide::kShield, BattleSide::kSword, BattleSide::kGreatsword, BattleSide::kBow, BattleSide::kMage, BattleSide::kElite, BattleSide::kHealer, BattleSide::kSpecial, BattleSide::kOther};
    next.kind = kOf[cMost];
    next.broke = m_treasury.IsOn() && m_treasury.Of(aSide).Chest < m_treasury.PriceOf(aSide);
    return next;
}

uint16_t War::CommandersAt(uint8_t aSide, uint8_t aPlace) const noexcept
{
    return aPlace < BattleRoad::kPlaces && HolderOf(aPlace) == aSide ? static_cast<uint16_t>(const_cast<War*>(this)->AtHome(aSide, aPlace).size()) : uint16_t{0};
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
    Named& one = Raise(aSide, aPlace);
    if (m_played.count(aSide))
        m_news.push_back(RankOf(aSide) + " " + one.Name + " takes the men at " + NameOf(aPlace) + " who had no commander");
    KeepOfficers();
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
    m_asks.Now += aSeconds;
    if (HolderOf(BattleRoad::kTown) == std::optional<uint8_t>(static_cast<uint8_t>(BattleSide::Find("dragonborn"))))
    {
        for (size_t i = 0; i < BattleMuster::All().size(); ++i)
        {
            if (BattleMuster::All()[i].Hold == BattleRoad::kTown)
                m_posts[i].Ready = 0., m_posts[i].More = 0;
        }
    }
    WatchGates(aSeconds);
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
    if ((m_officersIn -= aSeconds) <= 0.)
    {
        m_officersIn = 5.;
        KeepParts();
        KeepOfficers();
        ArrangeOfficers();
    }
    SendOut();
    Gather(aSeconds);
    WatchRiders(aSeconds);
    WatchEnvoys(aSeconds);
    Birds(aSeconds);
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
    Supply();
    FeedHungry();
    WatchFollowers();
    WatchRallies(aSeconds);
    WatchSquads();
    WatchOutposts(aSeconds);
    KeepWorks();
    FillPosts(aSeconds);
    WatchWorks(aSeconds);
    WatchMeetings(aSeconds);
    WatchCommands(aSeconds);
    WatchAid(aSeconds);
    WatchBorders();
    WatchRaids();
    WatchGoals(aSeconds);
    WatchPaths(aSeconds);
    Rest(aSeconds);
    for (Army& army : m_armies)
    {
        army.Waits = std::max(0., army.Waits - aSeconds);
        if (army.Musters && army.Waits <= 0. && army.Is == State::kMarch)
        {
            army.Musters = false;
            army.Says = std::string("Everybody is here. On to ") + NameOf(army.To) + "!";
            m_setOffs.push_back({army.From, army.To, army.Side, army.Id, army.Walk.GetAlive()});
        }
        if (army.Is == State::kMarch && army.To >= m_cities.size() && army.Walk.IsOn() && army.Walk.IsThere() && !ClimbOf(army))
            army.Stands += aSeconds;
        if (army.Is == State::kMarch && army.Plan.Way == BattlePlan::How::kWaitForOthers && army.Walk.IsOn() && army.Walk.IsThere())
            army.Lingers += aSeconds;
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
            if (!m_seen.count(cPlace))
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
        GuestsLeave(cPlace);
    }
}

void War::CallOff() noexcept
{
    for (const Army& army : std::exchange(m_armies, {}))
        GoHome(army.Side, army.Left.value_or(army.Walk.GetAlive()), BattleRoad::kPlaces, army.Mix);
    for (City& city : m_cities)
        city.Fight.reset();
    for (City& village : m_villages)
        village.Fight.reset();
    for (Camp& camp : m_camps)
        camp.Fight.reset();
}

void War::GoHome(uint8_t aSide, double aFighters, size_t aPlace, const BattleSide::Mix& acMix) noexcept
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
            {
                AddTo(cPlace, aSide, acMix, cStay);
                m_posts[it - posts.begin()].Ready += cStay;
            }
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
    if (aArmy.Is != State::kMarch || !cSoldiers || ClimbOf(aArmy))
        return false;
    // Too late for the fight they were sent to: nobody lets them in, WatchAid sends them to a spot outside
    if (aArmy.Own.Returns && aArmy.Why != Purpose::kAttack && aArmy.To == aArmy.Own.Place && !IsAttacked(aArmy.To))
        return false;
    // They stay outside and work. When somebody attacks the place they go in like everybody who comes home
    if (!aArmy.Works.empty() && ((HolderOf(aArmy.To) == aArmy.Side && !IsThreatened(aArmy.To)) || ((aArmy.Works.front().Meet || aArmy.Works.front().IsTower()) && HolderOf(aArmy.To) != aArmy.Side)))
        return false;
    aArmy.Works.clear();
    aArmy.IsWorking = false;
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
                 cSoldiers < std::max<double>(kFewest, DefendersAt(aArmy.To) * (aArmy.To < m_cities.size() || !m_rules.LeadersPlan || m_played.count(aArmy.Side) ? 1.2 : 1.5)))
        {
            // It was lost while they were on the way, and there are too few of them to take it back
            if (TakeBack(aArmy))
                return false;
            const size_t cSeat = SeatOf(aArmy.Side);
            m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(aArmy.Side) + " find somebody else's flag at " + NameOf(aArmy.To));
            aArmy.Walk.Stop();
            aArmy.Is = State::kHeld;
            if (cSeat < BattleRoad::kPlaces && !Dress(Send(aArmy.Side, Purpose::kHome, aArmy.To, cSeat, cSoldiers, false), aArmy.Mix))
                GoHome(aArmy.Side, cSoldiers, BattleRoad::kPlaces, aArmy.Mix);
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
            const bool cHasGround = BattleGround::Has(aArmy.To); // there they fight for the flags, in front of everybody
            const bool cIsSeen = cIsVillage && !cHasGround && (!aArmy.Near.empty() || aArmy.Walk.CountBodies());
            // In front of players it's theirs once nobody is left against them, or after a while of being four times as many
            const double cStanding = std::floor(ReadyAt(aArmy.To)) + std::floor(city.Guards) + GuestsOf(aArmy.To);
            const bool cIsOverrun = cIsSeen && (cStanding <= 2. || (aArmy.Stands >= kOverruns && cSoldiers >= cStanding * 4.));
            if (WaitsForOthers(aArmy) || !MayStorm(aArmy) || (city.Quiet > 0. && m_rules.Battles.IsOn && !IsStormed(aArmy.To)) || (cIsSeen && !cIsOverrun) || HoldsBack(aArmy))
                return false;
            ComeIn(aArmy);
            aArmy.Is = State::kSiege;
            m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(aArmy.Side) + " are at " + NameOf(aArmy.To));
            BondOf(aArmy.Side, city.Owner).TruceUntil = m_hours; // whoever agreed on it while they were on the road was too late
            Regard(aArmy.Side, city.Owner, kAttacked, CalledOf(aArmy.Side).Name + " attacked " + NameOf(aArmy.To));
            if (m_rules.WakesUp)
                Wake(city.Owner, aArmy.Side);
            if (aArmy.For == aArmy.Side)
                Answer(aArmy.Side, city.Owner);
            if (cIsOverrun)
                Conclude(aArmy.To, aArmy.For, true, cSoldiers, 0);
            return !cIsVillage || cHasGround;
        }
        if (aArmy.Joins && city.Owner != aArmy.Side && GetRelation(aArmy.Side, city.Owner) == Relation::kAlly)
        {
            m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(aArmy.Side) + " are in " + NameOf(aArmy.To) + " and fight for " + BattleSide::All()[city.Owner].cpName + " from now on");
            GoHome(city.Owner, cSoldiers, aArmy.To, aArmy.Mix);
            aArmy.Walk.Stop();
            aArmy.Is = State::kHeld;
            return false;
        }
        if (aArmy.Why == Purpose::kHelp && IsThreatened(aArmy.To))
        {
            m_news.push_back(std::to_string(cSoldiers) + " " + MenOf(aArmy.Side) + " have come to help " + NameOf(aArmy.To));
            // Back to where they came from, not to where the road begins that they were on
            const size_t cFrom = aArmy.Own.Returns && aArmy.Start < BattleRoad::kPlaces && aArmy.Start != aArmy.To && HolderOf(aArmy.Start) == aArmy.Side ? aArmy.Start : aArmy.From;
            const auto it = std::find_if(city.Guests.begin(), city.Guests.end(), [&](const Guest& acGuest) { return acGuest.Side == aArmy.Side && acGuest.From == cFrom; });
            if (it != city.Guests.end())
                it->Count += cSoldiers;
            else
                city.Guests.push_back({aArmy.Side, cFrom, cSoldiers});
            Bond* pBond = aArmy.Side == city.Owner ? nullptr : &BondOf(aArmy.Side, city.Owner);
            if (pBond && m_hours - pBond->HelpedAt >= kAgain)
            {
                pBond->HelpedAt = m_hours;
                Regard(aArmy.Side, city.Owner, kHelped, CalledOf(aArmy.Side).Name + " came to help " + NameOf(aArmy.To));
            }
            aArmy.Walk.Stop();
            aArmy.Is = State::kHeld;
            return false;
        }
    }
    GoHome(aArmy.Side, cSoldiers, aArmy.To, aArmy.Mix);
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
        Regard(aArmy.Side, cLord, kAttacked, CalledOf(aArmy.Side).Name + " attacked " + NameOf(aArmy.To));
        if (m_rules.WakesUp)
            Wake(cLord, aArmy.Side);
        return;
    }
    aArmy.Walk.Stop();
    aArmy.Is = State::kHeld;
    if (!camp.IsStanding)
    {
        GoHome(aArmy.Side, cAttackers, BattleRoad::kPlaces, aArmy.Mix);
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
    const March::Outcome cEnds = Settle(cAttackers, WorthOf(aArmy, true, WarMix::Of(StockAt(aArmy.To), 100.)), defenders, WorthAt(aArmy.To, false, WarMix::Of(aArmy.Mix, 100.)));
    for (const auto& [side, count] : friends)
    {
        Spend(side, count * (1. - static_cast<double>(cEnds.DefendersLeft) / std::max(defenders, 1u)));
        m_news.push_back(std::to_string(count) + " " + CalledOf(side).People + " were there to help");
        BringCloser(side, cLord, kHelped, CalledOf(side).Name + " helped to defend " + NameOf(aArmy.To));
    }
    Regard(aArmy.Side, cLord, kAttacked, CalledOf(aArmy.Side).Name + " attacked " + NameOf(aArmy.To));
    if (m_rules.WakesUp)
        Wake(cLord, aArmy.Side);
    m_news.push_back(std::string(NameOf(aArmy.To)) + (cEnds.HasFallen ? " has fallen to " : " has held against ") + BattleSide::All()[aArmy.Side].cpName + ", " + std::to_string(cEnds.AttackersLeft) + " attackers and " + std::to_string(cEnds.DefendersLeft) + " defenders left");
    Spend(cLord, cFighters - std::min(cFighters, cEnds.DefendersLeft), aArmy.To);
    if (!cEnds.HasFallen)
    {
        Wound(aArmy.Side, cLord, 0.35, false);
        Wound(cLord, aArmy.Side, 0.15, false);
        CountHeldOff(aArmy.Side, cLord, aArmy.To);
        FillCommand(aArmy.To);
        if (m_rules.Rulers.IsOn)
        {
            m_camps[aArmy.Side].SoreUntil = m_hours + m_rules.Rulers.SoreFor;
            Retreat(aArmy.Side, aArmy.To, aArmy.From, static_cast<uint32_t>(cAttackers * m_rules.Rulers.Flees), aArmy.Mix);
        }
        return;
    }
    aArmy.Is = State::kLost;
    Burn(aArmy.To, aArmy.Side);
    GoHome(aArmy.Side, cEnds.AttackersLeft, BattleRoad::kPlaces, aArmy.Mix);
}

void War::Burn(size_t aPlace, uint8_t aBy) noexcept
{
    const uint8_t cLord = *LordOf(aPlace);
    if (LeaderAt(cLord).Is == Seat::State::kSits && SeatOf(cLord) == aPlace)
        HeadFalls(cLord, aBy, aPlace);
    Plunder(aPlace, cLord, aBy);
    m_captives.Fall(aPlace, aBy, [](uint8_t) { return true; }, [&](const Captives::Captive& acCaptive) { return HoursTo(aPlace, acCaptive.Home); });
    m_camps[cLord].IsStanding = false;
    Wound(cLord, aBy, 1.5, true);
    CountPlace(aBy, cLord);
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
    if (siege && siege->IsLong && !siege->IsOver)
        FallBack(aPlace);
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
        if (Smashes)
            Smashes(aPlace, 6. * siege->Attackers * Struggle::kStep, siege->Side);
        const auto forces = ForcesAt(aPlace);
        // Behind a shut gate they stand better, and nobody gets to a flag
        Struggle::Rules rules = m_rules.Battles;
        rules.Walls[0] = m_gates.WallsOf(aPlace, rules.Walls[0]) * GuardedAt(aPlace);
        const auto cFlags = m_gates.IsShut(aPlace) ? flags : std::vector<Flagpole>{};
        const auto cWas = flags;
        const auto cFell = siege->How.Step(rules, forces, flags, m_random);
        if (!cFlags.empty())
            flags = cFlags;
        CountPoints(aPlace, cWas, flags);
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
        {
            Conclude(aPlace, cSiege.Side, cSiege.Ends.HasFallen, cSiege.Ends.AttackersLeft, cSiege.Ends.DefendersLeft);
            if (m_stormed.size() < 100)
                m_stormed.emplace_back(aPlace, cSiege.Ends.HasFallen);
        }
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
    const auto cTroops = TroopsAt(aPlace);
    forces.push_back({*cOwner, CountDefenders(aPlace), 0., true});
    for (const Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege)
            continue;
        auto it = std::find_if(forces.begin() + 1, forces.end(), [&](const Struggle::Force& acForce) { return acForce.Side == army.For; });
        if (it == forces.end())
            it = forces.insert(forces.end(), {army.For, 0, 0., false});
        it->Men += army.Left.value_or(army.Walk.GetAlive());
    }
    for (Struggle::Force& force : forces)
    {
        force.Strength = StrengthOf(cTroops, force.Side) * MightOf(MindAt(aPlace, force.Side));
        // Nobody is spared: they have nothing to lose
        if (force.IsHome && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aPlace && acArmy.Is == State::kSiege && acArmy.For != force.Side && MindAt(aPlace, acArmy.For).Mercy == Mind::Yield::kNone; }))
            force.Strength *= kNothingToLose;
    }
    Even(forces);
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
    // and a city always one past the gate, one toward the middle and one at the hall
    if (aPlace >= BattleRoad::kTents && aPlace < BattleRoad::kNewCities)
        return 1; // and a camp just one, in the middle
    return pVillage ? std::max(static_cast<uint32_t>(pVillage->Poles.size()), 2u) : std::max(count + 1, 3u);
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
        BattleSide::Mix Are{};
    };
    std::vector<Rest> rest;
    for (Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege || army.For != aSide)
            continue;
        rest.push_back({army.Side, army.From, Count(army.Left.value_or(army.Walk.GetAlive()) * m_rules.Battles.GetsAway), army.Mix});
        army.Is = State::kHeld;
        army.Over = 0.;
        army.Walk.Stop();
        m_camps[army.Side].SoreUntil = m_hours + m_rules.Rulers.SoreFor;
        if (const auto it = m_deals.find(army.Deal); it != m_deals.end() && it->second.Is == Deal::Step::kMarches)
            EndDeal(it->second, Deal::Step::kLost, "somebody else was stronger");
    }
    for (const Rest& one : rest)
        Retreat(one.Side, aPlace, one.From, one.Men, one.Are);
    m_news.push_back(BattleSide::TheMen(aSide) + " give up " + NameOf(aPlace) + ", others go on fighting for it");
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
            const bool cIsFor = *cHolder == force.Side || (GetRelation(*cHolder, force.Side) == Relation::kAlly && (force.IsHome || !m_rules.Diplomacy || Shares(*cHolder, force.Side, true)) && m_camps[*cHolder].IsAwake && std::none_of(forces.begin(), forces.end(), [&](const Struggle::Force& acForce) { return acForce.Side == *cHolder || (acForce.Side != force.Side && GetRelation(acForce.Side, *cHolder) == Relation::kAlly); }));
            if (const double cWay = pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.); cIsFor && cWay <= (aPlace < m_cities.size() || !m_rules.LeadersPlan || m_played.count(*cHolder) ? m_rules.Posts.HelpWay : std::min(kInTime, m_rules.Posts.HelpWay)))
                ways.push_back({cWay, from});
        }
        std::sort(ways.begin(), ways.end());
        // Who goes is said first. Small bands that would come one by one wait for the next ones, so that they're a troop by the time they get there
        struct Band
        {
            double Way{};
            size_t From{};
            uint32_t Men{};
            double Waits{};
        };
        std::vector<Band> bands;
        uint32_t called = comes;
        for (const auto& [way, from] : ways)
        {
            if ((force.Men + called) * force.Strength > others * m_rules.Posts.EnoughHelp)
                break;
            const uint32_t cMen = Count(std::floor(ReadyAt(from) * m_rules.Posts.HelpSends));
            if (cMen < kFewest)
                continue;
            bands.push_back({way, from, cMen});
            called += cMen;
        }
        // A handful doesn't save an attack, and neither does a troop where three times as many would be needed: they stay at home
        if (!force.IsHome && m_rules.Diplomacy && (called - comes < kLeastSaves || (force.Men + called) * force.Strength < others * kCanBeSaved))
            continue;
        for (size_t first = 0; first < bands.size();)
        {
            size_t end = first + 1;
            for (uint32_t men = bands[first].Men; end < bands.size() && men < kBandIsTroop && bands[end].Way - bands[first].Way <= kBandWaits; ++end)
                men += bands[end].Men;
            for (; first < end; ++first)
                bands[first].Waits = bands[end - 1].Way - bands[first].Way;
        }
        for (const Band& band : bands)
        {
            const size_t from = band.From;
            const uint8_t cSide = *HolderOf(from);
            const uint32_t cMen = band.Men;
            Army* pArmy = Send(cSide, cWhy, from, aPlace, cMen, force.IsHome, 0., band.Waits);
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

uint32_t War::GuardsIn(size_t aPost) const noexcept
{
    const City* pTown = TownAt(BattleMuster::All()[aPost].Hold);
    return pTown ? Count(std::floor(pTown->Guards)) : 0;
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

// "+invade": the next place of those they were told to go over, as soon as their road is as close to it as it gets
void War::TakeInOrder(Army& aArmy) noexcept
{
    if (aArmy.Is != State::kMarch || aArmy.Waits > 0. || aArmy.Hunts || aArmy.Then < BattleRoad::kPlaces || aArmy.Via.empty() || !aArmy.Walk.IsOn())
        return;
    const auto cHead = aArmy.Walk.Head();
    if (!cHead)
        return;
    const BattleRoad& road = aArmy.Walk.GetRoad();
    double way = 0.;
    for (const uint8_t place : aArmy.Via)
    {
        const BattleMuster* pPost = place < BattleRoad::kPlaces && place != aArmy.To && TownAt(place) ? PostAt(place) : nullptr;
        const auto cHolder = pPost ? HolderOf(place) : std::nullopt;
        if (!pPost || !cHolder)
            continue;
        way = road.Find(pPost->Middle.X, pPost->Middle.Y, way, road.GetLength());
        if (way < aArmy.Walk.GetWay() - kPassing)
            continue; // they are past it
        const bool cIsOurs = *cHolder == aArmy.Side || *cHolder == aArmy.For || GetRelation(aArmy.Side, *cHolder) == Relation::kAlly || HasSworn(aArmy.Side, *cHolder) || HasSworn(aArmy.For, *cHolder);
        if (cIsOurs || TownAt(place)->Quiet > 0. || !IsAttackable(place))
            continue; // nothing to take there, or it was only just fought for
        if (way - aArmy.Walk.GetWay() > kPassing && Flat(pPost->Middle, cHead->X, cHead->Y) > kPassing)
            return; // not there yet, and what comes behind it has to wait
        size_t from = aArmy.From;
        const BattleRoad* pRoad = RoadBy(*cHead, aArmy.From, place, kRoadOff, from);
        if (!pRoad)
            continue;
        m_news.push_back(std::to_string(aArmy.Walk.GetAlive()) + " " + MenOf(aArmy.Side) + " on the way to " + NameOf(aArmy.To) + " take " + NameOf(place) + " first, as they were told");
        aArmy.Then = aArmy.To;
        aArmy.ThenWhy = aArmy.Why;
        aArmy.ThenVia.clear();
        const auto cLeft = std::find(aArmy.Via.begin(), aArmy.Via.end(), place);
        aArmy.ThenVia.assign(cLeft + 1, aArmy.Via.end());
        aArmy.Trail.push_back(place);
        aArmy.To = place;
        aArmy.From = from;
        aArmy.Via.clear();
        aArmy.IsMet = true;
        aArmy.Told.clear();
        aArmy.Walk.Turn(*pRoad);
        return;
    }
}

void War::TakeOnTheWay() noexcept
{
    for (Army& army : m_armies)
    {
        const BattleSide& side = BattleSide::All()[army.Side];
        if (army.Why == Purpose::kAttack && army.Plan.Takes == BattlePlan::On::kMarch)
            continue;
        if (army.Why == Purpose::kAttack && army.Plan.Takes == BattlePlan::On::kInvade)
        {
            TakeInOrder(army);
            continue;
        }
        // An army that a player sent: its commander decides as any other, unless the player leads it himself
        bool isSent = false, isLed = false;
        for (const auto& [order, issued] : m_issued)
        {
            isSent |= issued.Army == army.Id && !issued.Cmd.Player.empty();
            isLed |= issued.Army == army.Id && !issued.Cmd.To.empty();
        }
        isSent &= army.Why == Purpose::kAttack;
        if (army.Is != State::kMarch || army.Waits > 0. || army.Why == Purpose::kHelp || (army.IsFriend && !isSent) || army.Deal || army.Hunts || army.Follows || army.Then < BattleRoad::kPlaces)
            continue;
        if (isSent ? isLed || army.Rally || army.Walk.GetAlive() < kFewest : IsCalm(army.Side) || side.Decides || army.Walk.GetAlive() < m_rules.Posts.BandFewest || (army.Why == Purpose::kHome && m_camps[army.Side].Rests > 0.))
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
            if (army.LeftAlone.count(cPlace) || (isSent && GetRelation(army.Side, town.Owner) != Relation::kEnemy)) // nobody starts a war for a player
                continue;
            if (GetRelation(army.Side, town.Owner) == Relation::kNeutral && Flat(pPost->Middle, cClosest.X, cClosest.Y) > kThroughIt)
                continue;
            if (cPlace >= m_cities.size() && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == cPlace && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }))
                continue;
            if (town.Owner == army.For || town.Owner == army.Side || town.Quiet > 0. || !IsAttackable(cPlace) || GetRelation(army.Side, town.Owner) == Relation::kAlly || (isSent ? HasSworn(army.Side, town.Owner) || HasSworn(army.For, town.Owner) : HasTruce(army.Side, town.Owner) || HasTruce(army.For, town.Owner)))
                continue;
            if (const Passing cThinks = Weighs(army, cPlace, isSent); cThinks != Passing::kTake)
            {
                army.LeftAlone.insert(cPlace);
                army.Says = cThinks == Passing::kTooDear ? std::string("We could take ") + NameOf(cPlace) + ", but we need every man at " + NameOf(army.To) + ". We walk on."
                                                         : std::string("Too many of them at ") + NameOf(cPlace) + " for us. We walk on" + (army.Why == Purpose::kHome ? "." : std::string(" to ") + NameOf(army.To) + ".");
                if (isSent)
                    m_news.push_back(std::to_string(cMen) + " " + MenOf(army.Side) + " on the way to " + NameOf(army.To) + " walk past " + NameOf(cPlace) + (cThinks == Passing::kTooDear ? ": they need their men for later" : ": too many of them there"));
                continue;
            }
            size_t from = army.From;
            const BattleRoad* pRoad = RoadBy(*cHead, army.From, cPlace, kRoadOff, from);
            if (!pRoad)
                continue;
            m_news.push_back(std::to_string(cMen) + " " + MenOf(army.Side) + " on the way to " + NameOf(army.To) + " come by " + NameOf(cPlace) + " and turn on it");
            army.Says = std::string(NameOf(cPlace)) + " lies on our way, and there are " + std::to_string(cMen) + " of us. We take it.";
            army.Then = army.To;
            army.ThenWhy = army.Why;
            army.ThenVia = ViaLeft(army);
            std::erase(army.ThenVia, static_cast<uint8_t>(cPlace));
            army.Trail.push_back(cPlace);
            army.To = cPlace;
            army.From = from;
            army.Via.clear();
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
        it->Via.clear();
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
        if (comes <= cStand || m_hasCalled.count(cTown) || BattleSide::All()[cOwner].Decides || !CanBeSaved(cTown, comes))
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
        if (from >= BattleRoad::kPlaces || (cTown >= m_cities.size() && m_rules.LeadersPlan && !m_played.count(cOwner) && best / std::max(m_rules.Road.Pace, 1.) > kInTime))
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
    CallPosts(aPlace);
    const auto cOwner = HolderOf(aPlace);
    if (!cOwner || !m_rules.Posts.IsOn || BattleSide::All()[*cOwner].Decides)
        return;
    if (!CanBeSaved(aPlace, CountAttackers(aPlace)))
    {
        m_news.push_back(std::string("a barracks of ") + BattleSide::All()[*cOwner].cpName + " at " + NameOf(aPlace) + " is under attack, too few could get there in time. They gather to take it back");
        return;
    }
    uint32_t all = 0;
    size_t places = 0;
    for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
    {
        const BattleRoad* pRoad = from != aPlace && HolderOf(from) == cOwner ? BattleRoad::Of(from, aPlace) : nullptr;
        const uint32_t cMen = Count(std::floor(ReadyAt(from) * (1. - m_rules.Posts.AlarmStays)));
        if (!pRoad || IsFar(from, aPlace) || cMen < kFewest || IsStormed(from) || IsThreatened(from) || IsHeld(from) || pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) > (aPlace < m_cities.size() || !m_rules.LeadersPlan || m_played.count(*cOwner) ? m_rules.Posts.AlarmWay : std::min(kInTime, m_rules.Posts.AlarmWay)))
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
                const double cChance = cGoes * WorthAt(from, true) / std::max(1., CountDefenders(to) * WorthAt(to));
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
            m_news.push_back(BattleSide::TheMen(side) + " and " + BattleSide::TheMen(cOther) + " both want " + NameOf(aPlace) + ", so " + std::to_string(cMen) + " " + MenOf(side) + " go around them to " + NameOf(to));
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
            GoHome(cSide, cLeft, BattleRoad::kPlaces, army.Mix);
        else
        {
            m_camps[cSide].SoreUntil = m_hours + m_rules.Rulers.SoreFor;
            Retreat(cSide, aPlace, cFrom, static_cast<uint32_t>(cLeft * m_rules.Battles.GetsAway), army.Mix);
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
        TownAt(aCity)->Fight = Siege{cArmy->Side, 0., CountAttackers(aCity), aDefenders, Decide(aCity, aAttackers, aDefenders)};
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
        BattleSide::Mix Are{};
    };
    std::map<uint8_t, WarMix::Men> kinds; // of those who stormed it
    std::vector<Runs> beaten;
    std::vector<Army*> onward;
    std::set<uint8_t> attackers, defenders{cBefore};
    std::map<uint8_t, double> stormed; // how many of each side
    const auto cCame = WhoCame(aCity);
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
        WarMix::Add(kinds[army.Side], WarMix::Of(army.Mix, army.Left.value_or(army.Walk.GetAlive())));
        beaten.push_back({army.Side, army.From, army.Walk.GetAlive(), army.Mix});
        army.Is = aHasFallen ? State::kLost : State::kHeld;
        army.Over = 0.;
        if (aHasFallen && (army.Side == aSide || army.For == aSide))
            army.Took.push_back(aCity);
        if (aHasFallen && army.Side == winner)
            GoOnAfter(army, aCity); // their leader has more for them to do
        if (aHasFallen && army.Then < BattleRoad::kPlaces && (army.Side == aSide || army.For == aSide))
            onward.push_back(&army);
        else
            army.Walk.Stop();
    }
    if (aHasFallen)
        winner = WhoGetsIt(aCity, winner, cCame, stormed);
    else
        ForgetPoints(aCity);
    for (const Guest& guest : city.Guests)
    {
        const double cFellThere = aHasFallen ? guest.Count * (cWasLong ? 1. - m_rules.Battles.GetsAway : 1.) : guest.Count * (1. - std::clamp(static_cast<double>(aDefendersLeft) / cDefenders, 0., 1.));
        if (guest.Side != cBefore && guest.Count > 0.)
            m_helped.push_back({guest.Side, cBefore, aCity, static_cast<uint32_t>(guest.Count), static_cast<uint32_t>(std::lround(std::max(0., cFellThere))), !aHasFallen});
    }
    // And whoever stormed it for somebody else, or with him
    for (const auto& [side, men] : stormed)
    {
        const double cLeft = all > 0. ? aAttackersLeft * men / all : 0.;
        if (side != winner && men >= 1. && (side != aSide || winner != aSide))
            m_helped.push_back({side, winner, aCity, static_cast<uint32_t>(men), static_cast<uint32_t>(std::lround(std::max(0., men - cLeft))), aHasFallen});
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
                Regard(*one, *other, kFoughtTogether, std::string("they fought side by side at ") + NameOf(aCity));
            }
        }
    }
    city.Fight.reset();
    const bool cWasByHand = aHasFallen && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aCity && acArmy.IsByHand && acArmy.For == winner && acArmy.Over == 0.; }) &&
                            std::none_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aCity && !acArmy.IsByHand && acArmy.Is == State::kLost && acArmy.For == winner && acArmy.Over == 0.; });
    for (const uint8_t cWho : attackers) // they remember it
    {
        if (!aHasFallen && cWho != cBefore)
        {
            Wound(cWho, cBefore, 0.35, false);
            Wound(cBefore, cWho, 0.15, false);
            CountHeldOff(cWho, cBefore, aCity);
        }
        const uint32_t cTimes = BeatenAt(cWho, aCity);
        if (aHasFallen)
            m_camps[cWho].Beaten.erase(aCity);
        else
            m_camps[cWho].Beaten[aCity] = {cTimes + 1, m_hours}, Learn(cWho, aCity, aDefendersLeft);
    }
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
        PayHelpers(aCity, winner, cCame, stormed);
        m_flightMen = aDefendersLeft;
        SetOwner(aCity, winner);
        m_flightMen.reset();
        TakeSlaves(aCity, winner, cBefore);
        city.Warned = -1.;
        if (const auto it = kinds.find(winner); it != kinds.end()) // who stays there are some of them
            m_stock[aCity] = {winner, it->second};
        // Whoever had it done by somebody else sends guards of their own
        city.Guards = cLeftOf(winner) > 0. ? std::min<double>(MostGuards(aCity), std::floor(cLeftOf(winner))) : MostGuards(aCity);
        // Who goes on by the word of his leader leaves only some there
        if (std::any_of(onward.begin(), onward.end(), [&](const Army* apArmy) { return apArmy->Side == winner && !apArmy->Own.Next.empty(); }))
            city.Guards = std::min(city.Guards, std::max(5., std::floor(cLeftOf(winner) * 0.3)));
        if (cWasByHand) // the men stay with their player, a handful of his side comes over to hold it
            city.Guards = std::min<double>(MostGuards(aCity), 5.);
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
            const BattleRoad* pOver = pArmy->ThenVia.empty() ? nullptr : BattleRoad::Along(aCity, pArmy->ThenVia, pArmy->Then);
            const BattleRoad* pRoad = pOver ? pOver : BattleRoad::Of(aCity, pArmy->Then);
            const double cSpare = cLeftOf(pArmy->Side) - gone[pArmy->Side] - (pArmy->Side == winner ? city.Guards : 0.);
            const uint32_t cMen = std::min(pArmy->Walk.GetAlive(), Count(std::max(0., std::floor(cSpare))));
            if (!pRoad || cMen < (pArmy->Own.Next.empty() ? m_rules.Posts.BandFewest : 5u))
            {
                pArmy->Walk.Stop();
                continue;
            }
            pArmy->Walk.Keep(cMen);
            StayBehind(*pArmy, aCity);
            gone[pArmy->Side] += pArmy->Walk.GetAlive();
            pArmy->Is = State::kMarch;
            if (pArmy->Trail.empty() || pArmy->Trail.back() != aCity)
                pArmy->Trail.push_back(aCity);
            pArmy->From = aCity;
            pArmy->To = pArmy->Then;
            pArmy->Via = pOver ? std::exchange(pArmy->ThenVia, {}) : std::vector<uint8_t>{};
            pArmy->Why = pArmy->ThenWhy;
            pArmy->Then = BattleRoad::kPlaces;
            pArmy->Left.reset();
            if (const auto it = kinds.find(pArmy->Side); it != kinds.end())
                Dress(pArmy, WarMix::Parts(it->second));
            pArmy->Walk.Turn(*pRoad);
            m_news.push_back(std::to_string(pArmy->Walk.GetAlive()) + " " + MenOf(pArmy->Side) + " go on from " + NameOf(aCity) + " to " + NameOf(pArmy->To));
        }
        for (const uint8_t side : attackers)
            // Who fought goes home to their ruler, the guards who stay are fresh and its barracks train the next ones
            GoHome(side, std::max(0., (side == winner ? cLeftOf(side) - city.Guards : cLeftOf(side)) - gone[side]), BattleRoad::kPlaces, WarMix::Parts(kinds[side]));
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
            Retreat(one.Side, aCity, one.To, Count(cWasLong ? cAlive * m_rules.Battles.GetsAway : cNobodySaw ? std::max(cAlive, std::floor(one.Came * m_rules.Rulers.Flees)) : cAlive), one.Are);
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
    if (all > 0. && m_rules.Posts.IsOn)
        FillCommand(aCity);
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
    for (const auto& [side, lead] : m_leads)
    {
        const auto cPlace = lead.Is == Seat::State::kTravels && HolderOf(lead.To) == side ? std::optional(lead.To) : lead.Chosen;
        text += std::string("leader ") + sides[side].cpKey + " " + (cPlace ? WordOf(*cPlace) : std::string("-")) + " " + Text(lead.DeadUntil) + " " + Text(lead.MovedAt) + " " + std::to_string(lead.Is == Seat::State::kWithArmy ? lead.Army : 0u) + "\n";
    }
    for (const auto& [who, seen] : m_sightings)
        text += std::string("sighting ") + sides[who.first].cpKey + " " + sides[who.second].cpKey + " " + (seen.Place < BattleRoad::kPlaces ? WordOf(seen.Place) : std::string("-")) + " " + Text(seen.X) + " " + Text(seen.Y) + " " + Text(seen.Hours) + "\n";
    for (size_t i = 0; i < m_camps.size(); ++i)
    {
        for (const auto& [place, beaten] : m_camps[i].Beaten)
            text += m_hours - beaten.second < kForgets ? std::string("beaten ") + sides[i].cpKey + " " + WordOf(place) + " " + std::to_string(beaten.first) + " " + Text(beaten.second) + "\n" : std::string();
    }
    for (const auto& [place, since] : m_tentsLost)
        text += "tents " + WordOf(place) + " " + Text(since) + "\n"; // a camp somebody else has, and the hour they took it
    for (const auto& [lost, since] : m_lost)
        text += "lost " + std::string(sides[lost.first].cpKey) + " " + WordOf(lost.second) + " " + Text(since) + "\n"; // who has lost which place, and the hour
    for (const auto& [place, house] : m_houses)
        text += house.IsKnown ? std::string() : "house " + WordOf(place) + " " + Text(house.Lost) + " " + Text(house.Hours) + "\n";
    text += WriteThieves();
    text += WriteOutposts([](size_t aPlace) { return std::string(WordOf(aPlace)); });
    for (const Spy& spy : m_spies)
    {
        // One who looks for a leader is at home again then
        const bool cIsHome = spy.Seeks < sides.size() || spy.IsScout; // where that one goes round is in a line of his own
        if (spy.Is != Spy::State::kDead)
            text += std::string("spy ") + sides[spy.Side].cpKey + " " + WordOf(spy.From) + " " + WordOf(cIsHome ? spy.From : spy.Place) + " " + std::to_string(spy.Id) + " " + std::to_string(spy.Army) + " " + std::to_string(cIsHome ? 0 : static_cast<int>(spy.Is)) + " " + Text(cIsHome ? 0. : spy.Way) + (spy.IsBack && !cIsHome ? " 1" : " 0") + (spy.By.empty() ? "" : " " + spy.By) + "\n";
    }
    text += WriteRoams([](size_t aPlace) { return std::string(WordOf(aPlace)); });
    for (const auto& [place, wished] : m_wishedMix)
    {
        if (wished.Until <= m_hours)
            continue;
        text += "wished " + WordOf(place) + " " + sides[wished.Side].cpKey + " " + Text(wished.Until - m_hours);
        for (const uint8_t cOne : wished.Mix)
            text += " " + std::to_string(cOne);
        text += "\n";
    }
    for (const auto& [place, mix] : m_mix) // before the armies: they're made of it
    {
        text += "mix " + WordOf(place) + " " + sides[mix.first].cpKey;
        for (const uint8_t cOne : mix.second)
            text += " " + std::to_string(cOne);
        text += "\n";
    }
    const auto cAsText = [](const BattleSide::Mix& acMix) {
        std::string weights;
        for (const uint8_t cOne : acMix)
            weights += " " + std::to_string(cOne);
        return weights;
    };
    for (const auto& [place, stock] : m_stock)
        text += HolderOf(place) == stock.first ? "stock " + WordOf(place) + " " + sides[stock.first].cpKey + cAsText(WarMix::Parts(stock.second)) + "\n" : std::string();
    for (const auto& [pair, mix] : m_met)
        text += std::string("met ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + cAsText(mix) + "\n";
    for (size_t i = 0; i < m_posts.size(); ++i)
        text += m_posts[i].Ready > 0. || m_posts[i].More ? std::string("post ") + BattleMuster::All()[i].cpName + " " + Text(m_posts[i].Ready) + (m_posts[i].More && m_posts[i].MoreFor < sides.size() ? " " + std::to_string(m_posts[i].More) + " " + sides[m_posts[i].MoreFor].cpKey + cAsText(m_posts[i].MoreAre) : std::string()) + "\n" : std::string();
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
        if (army.Is > State::kSiege || !army.Walk.IsOn() || army.Left == 0u || army.IsByHand)
            continue;
        for (const bool cIsLater : {false, true})
        {
            const std::vector<uint8_t>& via = cIsLater ? army.ThenVia : army.Via;
            text += via.empty() ? std::string() : (cIsLater ? "later " : "over ") + std::to_string(army.Id);
            for (const uint8_t cPlace : via)
                text += " " + (cPlace >= BattleRoad::kInto ? "@" + std::to_string(cPlace - BattleRoad::kInto) : std::string(WordOf(cPlace)));
            text += via.empty() ? "" : "\n";
        }
        text += "army " + std::to_string(army.Id) + " " + sides[army.Side].cpKey + " " + kPurposes[static_cast<size_t>(army.Why)] + " " + WordOf(army.From) + " " + WordOf(army.To) + " " + (army.IsFriend ? "1 " : "0 ") + std::to_string(army.Left.value_or(army.Walk.GetAlive())) + " " +
                Text(std::round(ClimbOf(army) ? army.FootWay : army.Walk.GetWay())) + " " + Text(std::round(army.Waits)) + " " + sides[army.For].cpKey + " " + std::to_string(army.Deal) + " " + std::to_string(army.Walk.CountCaptains()) + (army.Walk.HasLord() ? " 1 " : " 0 ") + std::to_string(army.Gear) + "\n";
        for (const std::string& told : army.Told)
            text += "told " + std::to_string(army.Id) + " " + told + "\n";
        text += WarMix::IsEmpty(army.Mix) ? std::string() : "kinds " + std::to_string(army.Id) + cAsText(army.Mix) + "\n";
        text += army.Plan.Takes == BattlePlan::On::kUsual ? std::string() : "takes " + std::to_string(army.Id) + " " + std::to_string(static_cast<int>(army.Plan.Takes)) + "\n";
        if (!(army.Plan == BattlePlan{}) || army.Rests > 0. || army.Rested > 0. || !(army.Usual == Mind{}))
            text += "plan " + std::to_string(army.Id) + " " + std::to_string(static_cast<int>(army.Plan.Way)) + " " + std::to_string(static_cast<int>(army.Plan.Aim)) + " " + std::to_string(static_cast<int>(army.Plan.Back)) + " " + std::to_string(army.Plan.Minds.Pack()) + " " + std::to_string(army.Usual.Pack()) + " " +
                    std::to_string(army.Plan.Hours) + " " + Text(army.Rests) + " " + Text(army.Rested) + " " + Text(army.RestDay) + (army.HasCamped ? " 1" : " 0") + (army.Plan.Text.empty() ? "" : " " + army.Plan.Text) + "\n";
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
    // Before the armies are read these are known, they come last here
    const auto cSquad = [&](uint8_t aSide, uint8_t aHome, const Kinds& acMen, const SquadOrder& acOrder, const std::string& acBy) {
        text += std::string("squad ") + sides[aSide].cpKey + " " + WordOf(aHome) + " " + std::to_string(static_cast<int>(acOrder.Does)) + (acOrder.Builds ? "b " : acOrder.Mends ? "m " : acOrder.Razes ? "r " : " ") + WordOf(acOrder.Place) + " " + (acOrder.Past < BattleRoad::kPlaces ? std::string(WordOf(acOrder.Past)) : std::string("-")) + " " + Text(std::round(acOrder.X)) + " " + Text(std::round(acOrder.Y)) + " " + Text(acOrder.Hours);
        for (const uint16_t cMen : acMen)
            text += " " + std::to_string(cMen);
        text += " " + acBy + "\n";
    };
    // Its groups come home like the patrols of a leader and are sent again
    text += WriteAuto();
    text += WriteMeetings([](size_t aPlace) { return std::string(WordOf(aPlace)); });
    text += WriteWorks([](size_t aPlace) { return std::string(WordOf(aPlace)); });
    text += WriteCommands();
    text += WriteNext();
    text += WriteSpyAuto();
    text += WriteQueues([&](size_t aPlace) { return WordOf(aPlace); });
    // A leader without a player thinks of his own again
    for (const auto& [_, squad] : m_squads)
    {
        const SquadOrder& order = squad.Then ? *squad.Then : squad.Squad::Order;
        // Slavers on their way home have done what they were sent for
        if (const auto cWalks = m_routes.find(squad.Route); order.Does == Duty::kRaid && (cWalks == m_routes.end() || cWalks->second.Is == Route::State::kHome))
            continue;
        if (!squad.By.empty() && order.Does != Duty::kJoin && squad.Home < BattleRoad::kPlaces && order.Place < BattleRoad::kPlaces)
            cSquad(squad.Side, squad.Home, squad.Men, order, squad.Then ? squad.ThenBy : squad.By);
    }
    for (const SquadAgain& one : m_again)
    {
        if (!one.By.empty() && one.Order.Place < BattleRoad::kPlaces)
            cSquad(one.Side, one.Home, one.Men, one.Order, one.By);
    }
    for (const LeftPost& one : m_leftPosts)
    {
        if (one.Again.Order.Place < BattleRoad::kPlaces)
            cSquad(one.Again.Side, one.Again.Home, one.Again.Men, one.Again.Order, one.Again.By);
    }
    for (const auto& [id, rally] : m_rallies)
    {
        if (rally.Is == Rally::State::kOff || rally.Target >= BattleRoad::kPlaces)
            continue;
        text += "rally " + std::to_string(id) + " " + sides[rally.Side].cpKey + " " + WordOf(rally.Target) + " " + (rally.Spot.Past < BattleRoad::kPlaces ? std::string(WordOf(rally.Spot.Past)) : std::string("-")) + " " + Text(std::round(rally.Spot.X)) + " " + Text(std::round(rally.Spot.Y)) + " " +
                Text(std::round(rally.Spot.Z)) + " " + std::to_string(static_cast<int>(rally.Is)) + " " + Text(std::round(rally.Since)) + " " + Text(rally.Until) + (rally.IsFromBothSides ? " 1" : " 0") + (rally.ByThemselves ? " 1" : " 0") + (rally.By.empty() ? "" : " " + rally.By) + "\n";
        for (const Army& army : m_armies)
        {
            if (army.Rally == id && army.Is <= State::kSiege && army.Walk.IsOn())
                text += "meets " + std::to_string(army.Id) + " " + std::to_string(id) + " " + Text(std::round(army.MeetsAt)) + "\n";
        }
    }
    for (const Army& army : m_armies)
        text += army.Follows && army.Is <= State::kSiege && army.Walk.IsOn() ? "follows " + std::to_string(army.Id) + " " + std::to_string(army.Follows) + "\n" : std::string();
    for (const auto& [number, order] : m_orders)
        text += "order " + std::to_string(number) + " " + std::to_string(order.Id) + " " + order.WhyNot + "\n";
    text += OfficersAsText(WordOf);
    for (const auto& [place, missing] : m_leaderless)
        text += missing ? "leaderless " + WordOf(place) + " " + std::to_string(missing) + "\n" : std::string();
    for (const auto& [account, path] : m_paths)
    {
        text += std::string("path ") + sides[path.Side].cpKey + " " + Text(path.Until) + " " + std::to_string(path.Places.size());
        for (const uint8_t cPlace : path.Places)
            text += " " + WordOf(cPlace);
        text += " " + account + "\n";
    }
    for (const auto& [side, last] : m_played.All())
        text += std::string("played ") + sides[side].cpKey + " " + Text(last) + "\n";
    for (const auto& [account, side] : m_commands)
        text += std::string("commander ") + sides[side].cpKey + " " + account + "\n";
    text += WriteHeads([&](size_t aPlace) { return WordOf(aPlace); });
    for (const auto& [side, saving] : m_saves)
        text += std::string("saves ") + sides[side].cpKey + " " + Text(saving.Gold) + " " + Text(saving.Until) + "\n";
    for (const auto& [place, side] : m_paused)
        text += "paused " + WordOf(place) + " " + sides[side].cpKey + "\n";
    for (const uint8_t cSide : m_endless)
        text += std::string("endless ") + sides[cSide].cpKey + "\n";
    for (const auto& [place, side] : m_held)
        text += "held " + WordOf(place) + " " + sides[side].cpKey + "\n";
    for (const auto& [place, until] : m_heldUntil)
        text += "helduntil " + WordOf(place) + " " + Text(until) + "\n";
    for (const auto& [side, mind] : m_minds)
        text += std::string("mind ") + sides[side].cpKey + " " + std::to_string(mind.Pack()) + "\n";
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
    return text + m_captives.Write(keys, places) + WriteMarket(keys, places) + WriteTalks();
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
    m_spies.clear();
    m_thieves.clear();
    m_leadersHeld.clear();
    m_deposed.clear();
    m_loose.clear();
    m_lockUps.clear();
    m_shown.clear();
    m_shownSpies.clear();
    m_shownHunters.clear();
    m_heldShadows.clear();
    m_shadowsAsked.clear();
    m_houses.clear();
    m_leads.clear();
    m_prisonHomes.clear();
    m_sightings.clear();
    m_levies.clear();
    m_wounds.clear();
    m_demandedAt.clear();
    m_gifts.clear();
    m_campaigns.clear();
    m_pacts.clear();
    m_points.clear();
    m_raisers.clear();
    m_polls.clear();
    m_treaties.clear();
    m_proposedAt.clear();
    m_worldAt = -1e6;
    m_grudges.clear();
    m_gloom.clear();
    m_quietUntil = -1.;
    m_isReading = true;
    m_officers.clear();
    m_joins.clear();
    m_ledBy.clear();
    m_lent.clear();
    m_back.clear();
    m_lastOfficer = 0;
    m_arrangesAt = m_ridesAt = 0.;
    const std::shared_ptr<void> cDone(nullptr, [this](void*) { m_isReading = false; });
    m_deeds.clear();
    m_hasArchFoes = false;
    m_demands.clear();
    m_talksAt = -1.;
    std::istringstream lines(acText);
    std::map<uint32_t, std::vector<uint8_t>> over, later; // of armies, by their number
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::vector<std::string> word;
        for (std::string field; fields >> field;)
            word.push_back(field);
        if (word.size() < 2 || word[0][0] == '#')
            continue;
        const std::string& what = word[0];
        if (ReadTalks(word))
            continue;
        const size_t cPlace = FindPlace(word[1]);
        City* const pTown = cPlace < m_cities.size() ? &m_cities[cPlace] : cPlace >= BattleRoad::kVillages && cPlace < BattleRoad::kPlaces ? &m_villages[cPlace - BattleRoad::kVillages] : nullptr;
        if (what == "hours")
        {
            m_hours = std::max(0., Number(word[1])), m_played.Pass(m_hours);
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
        else if (ReadMarket(word, [](const std::string& acName) { return FindPlace(acName); }))
            continue;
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
        else if (what == "leader" && word.size() >= 6 && cIsSide(word[1]))
        {
            Lead& lead = m_leads[cSideOf(word[1])];
            if (const size_t cChosen = FindPlace(word[2]); cChosen < BattleRoad::kPlaces)
                lead.Chosen = cChosen;
            lead.DeadUntil = Number(word[3]);
            lead.MovedAt = Number(word[4]);
            lead.Army = static_cast<uint32_t>(std::max(0., Number(word[5])));
            lead.Is = lead.DeadUntil > m_hours ? Seat::State::kDead : lead.Army ? Seat::State::kWithArmy : Seat::State::kSits;
        }
        else if (what == "sighting" && word.size() >= 7 && cIsSide(word[1]) && cIsSide(word[2]))
            m_sightings[{cSideOf(word[1]), cSideOf(word[2])}] = {cSideOf(word[2]), FindPlace(word[3]), static_cast<float>(Number(word[4])), static_cast<float>(Number(word[5])), Number(word[6]), 0};
        else if (what == "beaten" && word.size() >= 5 && cIsSide(word[1]) && FindPlace(word[2]) < BattleRoad::kPlaces)
            m_camps[cSideOf(word[1])].Beaten[FindPlace(word[2])] = {static_cast<uint32_t>(std::clamp(Number(word[3]), 0., 99.)), std::min(Number(word[4]), m_hours)};
        else if (what == "house" && word.size() >= 4 && cPlace < BattleRoad::kPlaces)
            m_houses[cPlace] = {std::clamp(Number(word[2]), 0., m_rules.Posts.House), 1., Number(word[3]), false};
        else if (ReadThieves(word) || ReadCommands(word) || ReadNext(word) || ReadSpyAuto(word) || ReadQueues(word, [](const std::string& acName) { return FindPlace(acName); }) || ReadOutposts(word) || ReadWorks(word, [](const std::string& acName) { return FindPlace(acName); }) || ReadMeetings(word, [](const std::string& acName) { return FindPlace(acName); }) || ReadRoam(word, [](const std::string& acName) { return FindPlace(acName); }))
        {
        }
        else if (what == "spy" && word.size() >= 9 && cIsSide(word[1]) && FindPlace(word[2]) < BattleRoad::kPlaces && FindPlace(word[3]) < BattleRoad::kPlaces)
        {
            Spy spy{};
            spy.Side = cSideOf(word[1]);
            spy.From = spy.Start = FindPlace(word[2]);
            spy.Place = FindPlace(word[3]);
            spy.Id = static_cast<uint32_t>(std::max(1., Number(word[4])));
            spy.Army = static_cast<uint32_t>(std::max(0., Number(word[5])));
            spy.Is = static_cast<Spy::State>(static_cast<uint8_t>(std::clamp(Number(word[6]), 0., 3.)));
            spy.Way = std::max(0., Number(word[7]));
            spy.IsBack = Number(word[8]) > 0.;
            spy.By = cRest(word, 9);
            if (const auto cMiddle = MiddleOf(spy.From))
                spy.X = static_cast<float>(cMiddle->X), spy.Y = static_cast<float>(cMiddle->Y);
            m_lastSpy = std::max(m_lastSpy, spy.Id);
            m_spies.push_back(std::move(spy));
        }
        else if (what == "post" && word.size() >= 3)
        {
            const auto posts = BattleMuster::All();
            if (const auto it = std::find_if(posts.begin(), posts.end(), [&](const BattleMuster& acPost) { return word[1] == acPost.cpName; }); it != posts.end())
            {
                Post& post = m_posts[it - posts.begin()];
                post.Ready = std::clamp(std::round(Number(word[2])), 0., 5000.);
                if (word.size() >= 5 && cIsSide(word[4]))
                {
                    post.More = static_cast<uint32_t>(std::clamp(std::round(Number(word[3])), 0., 5000.));
                    post.MoreFor = cSideOf(word[4]);
                    for (size_t n = 0; n < post.MoreAre.size() && n + 5 < word.size(); ++n)
                        post.MoreAre[n] = static_cast<uint8_t>(std::clamp(Number(word[n + 5]), 0., 100.));
                    WarBalance::Merge(post.MoreAre);
                }
            }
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
            // One nobody ever fought for (that leaves its hours in the last word), given to the city's holder by update 54
            if (cPlace >= BattleRoad::kSettlements && !city.Ruler && city.RulerIn == 0.)
                city.Owner = FirstOwnerOf(cPlace);
        }
        else if (what == "tents" && word.size() >= 3 && cPlace >= BattleRoad::kTents && cPlace < BattleRoad::kNewCities)
            m_tentsLost[cPlace] = Number(word[2]);
        else if (what == "lost" && word.size() >= 4 && cIsSide(word[1]) && FindPlace(word[2]) < BattleRoad::kPlaces)
            m_lost[{cSideOf(word[1]), FindPlace(word[2])}] = Number(word[3]);
        else if (what == "guest" && pTown && word.size() >= 5 && cIsSide(word[2]))
            pTown->Guests.push_back({cSideOf(word[2]), FindPlace(word[3]), Count(Number(word[4]))});
        else if (what == "warned" && pTown && word.size() >= 3)
            pTown->Warned = std::max(0., Number(word[2]));
        else if (what == "fighter" && pTown && word.size() >= 5)
            pTown->People[word[2]] = {word[3], word[4]};
        else if (what == "exile" && word.size() >= 4 && cIsSide(word[1]) && BattleGround::Find(word[3]) < m_cities.size())
            m_exiles.push_back({cSideOf(word[1]), static_cast<uint8_t>(std::clamp(Number(word[2]), 0., 255.)), BattleGround::Find(word[3])});
        else if (what == "wished" && word.size() >= 13 && cPlace < BattleRoad::kPlaces && cIsSide(word[2]))
        {
            auto& wished = m_wishedMix[cPlace];
            wished.Side = cSideOf(word[2]);
            wished.Until = m_hours + Number(word[3]);
            for (size_t i = 0; i < wished.Mix.size(); ++i)
                wished.Mix[i] = static_cast<uint8_t>(std::clamp(Number(word[4 + i]), 0., 255.));
        }
        else if (what == "mix" && word.size() >= 9 && cPlace < BattleRoad::kPlaces && cIsSide(word[2]))
        {
            auto& mix = m_mix[cPlace];
            mix.first = cSideOf(word[2]);
            for (size_t i = 0; i < mix.second.size(); ++i)
                mix.second[i] = 3 + i < word.size() ? static_cast<uint8_t>(std::clamp(Number(word[3 + i]), 0., 255.)) : uint8_t{0};
            mix.second = WarMix::Fit(mix.first, mix.second);
            if (WarMix::IsEmpty(mix.second))
                m_mix.erase(cPlace);
        }
        else if (what == "stock" && word.size() >= 12 && cPlace < BattleRoad::kPlaces && cIsSide(word[2]))
        {
            auto& stock = m_stock[cPlace];
            stock.first = cSideOf(word[2]);
            for (size_t i = 0; i < stock.second.size(); ++i)
                stock.second[i] = std::clamp(Number(word[3 + i]), 0., 100.);
            WarBalance::Merge(stock.second);
        }
        else if (what == "met" && word.size() >= 12 && cIsSide(word[1]) && cIsSide(word[2]))
        {
            auto& mix = m_met[{cSideOf(word[1]), cSideOf(word[2])}];
            for (size_t i = 0; i < mix.size(); ++i)
                mix[i] = static_cast<uint8_t>(std::clamp(Number(word[3 + i]), 0., 100.));
            WarBalance::Merge(mix);
        }
        else if (what == "plan" && word.size() >= 12)
        {
            if (Army* pArmy = Find(static_cast<uint32_t>(Number(word[1]))))
            {
                const auto cUpTo = [&](size_t aWord, int aMost) { return std::clamp(static_cast<int>(Number(word[aWord])), 0, aMost); };
                pArmy->Plan.Way = static_cast<BattlePlan::How>(cUpTo(2, 3));
                pArmy->Plan.Aim = static_cast<BattlePlan::First>(cUpTo(3, 3));
                pArmy->Plan.Back = static_cast<BattlePlan::FallBack>(cUpTo(4, 2));
                pArmy->Plan.Minds = Mind::Unpack(static_cast<uint8_t>(cUpTo(5, 255)));
                pArmy->Usual = Mind::Unpack(static_cast<uint8_t>(cUpTo(6, 255)));
                pArmy->Plan.Hours = static_cast<uint8_t>(cUpTo(7, 12));
                pArmy->Rests = std::clamp(Number(word[8]), 0., kMostRest);
                pArmy->Rested = std::clamp(Number(word[9]), 0., kMostRest);
                pArmy->RestDay = Number(word[10]);
                pArmy->HasCamped = word[11] == "1";
                for (size_t i = 12; i < word.size(); ++i)
                    pArmy->Plan.Text += (i > 12 ? " " : "") + word[i];
            }
        }
        else if (what == "takes" && word.size() >= 3)
        {
            if (Army* pArmy = Find(static_cast<uint32_t>(Number(word[1]))))
                pArmy->Plan.Takes = static_cast<BattlePlan::On>(std::clamp(static_cast<int>(Number(word[2])), 0, 2));
        }
        else if (what == "helduntil" && word.size() >= 3 && cPlace < BattleRoad::kPlaces)
            m_heldUntil[cPlace] = Number(word[2]);
        else if (what == "mind" && word.size() >= 3 && cIsSide(word[1]))
            m_minds[cSideOf(word[1])] = Mind::Unpack(static_cast<uint8_t>(std::clamp(Number(word[2]), 0., 255.)));
        else if (what == "kinds" && word.size() >= 11)
        {
            BattleSide::Mix mix{};
            for (size_t i = 0; i < mix.size(); ++i)
                mix[i] = static_cast<uint8_t>(std::clamp(Number(word[2 + i]), 0., 100.));
            Dress(Find(static_cast<uint32_t>(Number(word[1]))), WarMix::Merged(mix));
        }
        else if (ReadOfficers(word, FindPlace, [&](const std::string& acKey) { return cIsSide(acKey) ? std::optional(cSideOf(acKey)) : std::nullopt; }))
            continue;
        else if (what == "leaderless" && word.size() >= 3 && cPlace < BattleRoad::kPlaces)
            m_leaderless[cPlace] = static_cast<uint32_t>(std::clamp(Number(word[2]), 0., 250.));
        else if (what == "ordered" && word.size() >= 4 && cIsSide(word[1]))
            m_ordered[word[3]] = {cSideOf(word[1]), Number(word[2])};
        else if (what == "headseen" && word.size() >= 5 && cIsSide(word[1]) && FindPlace(word[2]) < BattleRoad::kPlaces)
            m_headsSeen[{cSideOf(word[1]), word[4]}] = {FindPlace(word[2]), Number(word[3])};
        else if (what == "prisonhome" && word.size() >= 3 && cIsSide(word[1]) && FindPlace(word[2]) < BattleRoad::kPlaces)
            m_prisonHomes[cSideOf(word[1])] = FindPlace(word[2]);
        else if (what == "leaderfled" && word.size() >= 3 && cIsSide(word[1]) && cIsSide(word[2]))
            m_leads[cSideOf(word[1])].FledFrom = static_cast<uint8_t>(cSideOf(word[2]) + 1);
        else if (what == "commander" && word.size() >= 3 && cIsSide(word[1]))
            m_commands[word[2]] = cSideOf(word[1]);
        else if (what == "played" && cIsSide(word[1]))
            m_played.insert(cSideOf(word[1]), word.size() >= 3 ? Number(word[2]) : m_hours);
        else if (what == "endless" && word.size() >= 2 && cIsSide(word[1]))
            m_endless.insert(static_cast<uint8_t>(cSideOf(word[1])));
        else if (what == "saves" && word.size() >= 4 && cIsSide(word[1]))
            m_saves[cSideOf(word[1])] = {Number(word[2]), Number(word[3]), Number(word[3]) <= 0.};
        else if ((what == "paused" || what == "held") && word.size() >= 3 && cPlace < BattleRoad::kPlaces && cIsSide(word[2]))
            (what == "paused" ? m_paused : m_held)[cPlace] = cSideOf(word[2]);
        else if ((what == "aipaused" || what == "aiheld") && word.size() >= 3 && cPlace < BattleRoad::kPlaces && cIsSide(word[2]))
            (what == "aipaused" ? m_aiPaused : m_aiHeld)[cPlace] = cSideOf(word[2]);
        else if (what == "byhand" && word.size() >= 2 && cIsSide(word[1]))
            m_autoOff.insert(cSideOf(word[1]));
        else if (what == "habits" && word.size() >= 3 && cIsSide(word[1]))
            m_habitsOff[cSideOf(word[1])] = static_cast<uint8_t>(std::clamp(Number(word[2]), 0., 255.));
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
        else if ((what == "over" || what == "later") && word.size() >= 3) // before the army it belongs to
        {
            auto& via = (what == "over" ? over : later)[static_cast<uint32_t>(Number(word[1]))];
            for (size_t i = 2; i < word.size() && via.size() < kMostVia + 1; ++i)
            {
                if (word[i].starts_with("@"))
                    via.push_back(static_cast<uint8_t>(BattleRoad::kInto + static_cast<uint8_t>(Number(word[i].substr(1))) % 16));
                else
                if (const size_t cOver = FindPlace(word[i]); cOver < BattleRoad::kPlaces)
                    via.push_back(static_cast<uint8_t>(cOver));
            }
        }
        else if (what == "army" && word.size() >= 10 && cIsSide(word[2]))
        {
            const auto it = std::find(std::begin(kPurposes), std::end(kPurposes), word[3]);
            Army* pArmy = it == std::end(kPurposes) ? nullptr : Send(cSideOf(word[2]), static_cast<Purpose>(it - std::begin(kPurposes)), FindPlace(word[4]), FindPlace(word[5]), Count(Number(word[7])), word[6] == "1", Number(word[8]), std::max(0., Number(word[9])), static_cast<uint32_t>(Number(word[1])), over[static_cast<uint32_t>(Number(word[1]))]);
            if (pArmy)
            {
                pArmy->Plan.Via = pArmy->Via;
                pArmy->ThenVia = later[static_cast<uint32_t>(Number(word[1]))];
            }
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
        else if (what == "squad" && word.size() >= 10 + WarMix::kKinds && cIsSide(word[1]) && FindPlace(word[2]) < BattleRoad::kPlaces && FindPlace(word[4]) < BattleRoad::kPlaces)
        {
            SquadAgain one{};
            one.Side = cSideOf(word[1]);
            one.Home = static_cast<uint8_t>(FindPlace(word[2]));
            one.Order.Does = static_cast<Duty>(std::clamp(static_cast<int>(Number(word[3])), 0, static_cast<int>(Duty::kRaid)));
            one.Order.Builds = one.Order.IsPaid = word[3].ends_with('b');
            one.Order.Mends = word[3].ends_with('m');
            one.Order.Razes = word[3].ends_with('r');
            one.Order.Place = static_cast<uint8_t>(FindPlace(word[4]));
            one.Order.Past = static_cast<uint8_t>(word[5] == "-" ? BattleRoad::kPlaces : FindPlace(word[5]));
            one.Order.X = Number(word[6]);
            one.Order.Y = Number(word[7]);
            one.Order.Hours = std::max(0., Number(word[8]));
            for (size_t i = 0; i < WarMix::kKinds; ++i)
                one.Men[i] = static_cast<uint16_t>(std::clamp(Number(word[9 + i]), 0., static_cast<double>(kMostInSquad)));
            one.By = cRest(word, 9 + WarMix::kKinds);
            one.Until = m_hours + 72.;
            m_again.push_back(std::move(one));
        }
        else if (what == "path" && word.size() >= 5 && cIsSide(word[1]) && Number(word[3]) >= 1. && word.size() >= 5 + static_cast<size_t>(Number(word[3])))
        {
            Path path{cSideOf(word[1]), {}, Number(word[2])};
            const auto cCount = static_cast<size_t>(Number(word[3]));
            for (size_t i = 0; i < cCount; ++i)
            {
                if (const size_t cPlace = FindPlace(word[4 + i]); cPlace < BattleRoad::kPlaces)
                    path.Places.push_back(static_cast<uint8_t>(cPlace));
            }
            if (!path.Places.empty())
                m_paths[cRest(word, 4 + cCount)] = std::move(path);
        }
        else if (what == "rally" && word.size() >= 13 && cIsSide(word[2]) && FindPlace(word[3]) < BattleRoad::kPlaces)
        {
            RallyOf rally{};
            rally.Id = static_cast<uint32_t>(Number(word[1]));
            rally.Side = cSideOf(word[2]);
            rally.Target = FindPlace(word[3]);
            rally.Spot = {static_cast<uint8_t>(word[4] == "-" ? BattleRoad::kPlaces : FindPlace(word[4])), Number(word[5]), Number(word[6]), Number(word[7])};
            rally.Is = Number(word[8]) == 1. ? Rally::State::kStorms : Rally::State::kGathers;
            rally.Since = std::max(0., Number(word[9]));
            rally.Until = Number(word[10]);
            rally.IsFromBothSides = word[11] == "1";
            rally.ByThemselves = word[12] == "1";
            rally.By = cRest(word, 13);
            m_lastRally = std::max(m_lastRally, rally.Id);
            m_rallies[rally.Id] = std::move(rally);
        }
        else if (what == "meets" && word.size() >= 4)
        {
            const uint32_t cRally = static_cast<uint32_t>(Number(word[2]));
            if (Army* pArmy = m_rallies.count(cRally) ? Find(static_cast<uint32_t>(Number(word[1]))) : nullptr)
            {
                pArmy->Rally = cRally;
                pArmy->MeetsAt = Number(word[3]);
            }
        }
        else if (what == "follows" && word.size() >= 3)
        {
            if (Army* pArmy = Find(static_cast<uint32_t>(Number(word[2]))) ? Find(static_cast<uint32_t>(Number(word[1]))) : nullptr)
                pArmy->Follows = static_cast<uint32_t>(Number(word[2]));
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
            // And a town he has just built is whose it was built for
            m_villages[i].Owner = BattleRoad::kVillages + i == BattleRoad::kSeat || BattleRoad::kVillages + i >= BattleRoad::kSettlements ? FirstOwnerOf(BattleRoad::kVillages + i) : m_cities[CityOf(BattleRoad::kVillages + i)].Owner;
    }
    for (auto& [pair, bond] : m_bonds)
    {
        if (!m_hasArchFoes && AreArchFoes(pair.first, pair.second) && !Shares(pair.first, pair.second, true))
            bond.Is = Relation::kEnemy, bond.Feelings = std::min(bond.Feelings, -90.);
    }
    CountPeople();
    AfterReading();
    m_news.clear();
}

// ---- A player with his own men ------------------------------------------------------------------------------------------------

bool War::StormByHand(uint8_t aSide, size_t aPlace, uint32_t aMen, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const City* pTown = TownAt(aPlace);
    if (aSide >= BattleSide::All().size() || !pTown || !BattleGround::Has(aPlace) || !IsAttackable(aPlace) || pTown->Owner == aSide)
    {
        aWhyNot = "Nobody can take " + std::string(NameOf(aPlace)) + ".";
        return false;
    }
    const uint8_t cOwner = pTown->Owner;
    const std::string cPlace = NameOf(aPlace), cTheirs = BattleSide::All()[cOwner].cpName;
    const Relation cRelation = GetRelation(aSide, cOwner);
    if (cRelation == Relation::kAlly)
        aWhyNot = cPlace + " belongs to your allies, " + cTheirs + ".";
    else if (HasSworn(aSide, cOwner)) // as with a player's order at the War Table: only what was sworn holds him back
        aWhyNot = "Your side has sworn peace with " + cTheirs + ", so nobody of you takes " + cPlace + ".";
    // capture65: no route needed, whoever has joined a side may declare war where they stand (31/12 22:20)
    else if (pTown->Quiet > 0. && m_rules.Battles.IsOn && !IsStormed(aPlace))
        aWhyNot = "There has just been a fight for " + cPlace + ". Nobody can take it for another " + std::to_string(static_cast<int>(pTown->Quiet / 60.) + 1) + " minutes.";
    if (!aWhyNot.empty())
        return false;
    // As if they had come over the shortest road from a place of theirs, or from anywhere
    size_t from = BattleRoad::kPlaces;
    for (const bool cIsOurs : {true, false})
    {
        double shortest = 1e300;
        for (size_t place = 0; place < BattleRoad::kPlaces && (cIsOurs || from == BattleRoad::kPlaces || shortest < 1e300); ++place)
        {
            const BattleRoad* pRoad = place != aPlace && (!cIsOurs || HolderOf(place) == aSide) ? BattleRoad::Of(place, aPlace) : nullptr;
            if (pRoad && pRoad->GetLength() < shortest)
            {
                shortest = pRoad->GetLength();
                from = place;
            }
        }
        if (from < BattleRoad::kPlaces)
            break;
    }
    Army* pArmy = from < BattleRoad::kPlaces ? Send(aSide, Purpose::kAttack, from, aPlace, std::max(aMen, 1u), true, 1e300, 0., NewId()) : nullptr;
    if (!pArmy)
    {
        aWhyNot = "No road leads to " + cPlace + ".";
        return false;
    }
    pArmy->IsByHand = true;
    pArmy->Is = State::kSiege;
    pArmy->Told.insert(acPlayer);
    m_news.push_back(acPlayer + " attacks " + cPlace + " for " + BattleSide::All()[aSide].cpName + (aMen ? ", with " + std::to_string(aMen) + " of their own men" : std::string(", alone")));
    BondOf(aSide, cOwner).TruceUntil = m_hours;
    Regard(aSide, cOwner, kAttacked, CalledOf(aSide).Name + " attacked " + cPlace);
    if (m_rules.WakesUp)
        Wake(cOwner, aSide);
    Warn(aPlace); // the bell, and whoever of theirs is close enough
    Answer(aSide, cOwner);
    return true;
}

void War::LeaveByHand(size_t aPlace) noexcept
{
    for (Army& army : m_armies)
    {
        if (army.To != aPlace || !army.IsByHand || army.Is != State::kSiege)
            continue;
        army.Walk.Stop();
        army.Is = State::kHeld;
        army.Over = 0.;
        m_news.push_back(std::string("nobody of the players who attacked it is at ") + NameOf(aPlace) + " any more");
    }
    if (IsStormed(aPlace))
        return;
    if (City* pTown = TownAt(aPlace))
        pTown->Fight.reset();
    ForgetPoints(aPlace);
}

bool War::SetPath(uint8_t aSide, const std::string& acPlayer, const std::vector<uint8_t>& acPlaces, std::string& aWhyNot) noexcept
{
    constexpr double kMeansIt = 72.; // hours
    aWhyNot.clear();
    if (aSide >= BattleSide::All().size() || acPlayer.empty())
        return false;
    Path path{aSide, {}, m_hours + kMeansIt};
    for (const uint8_t cPlace : acPlaces)
    {
        if (cPlace < BattleRoad::kPlaces && TownAt(cPlace) && std::find(path.Places.begin(), path.Places.end(), cPlace) == path.Places.end() && path.Places.size() < kMostVia + 1)
            path.Places.push_back(cPlace);
    }
    if (path.Places.empty())
    {
        const bool cHadOne = m_paths.erase(acPlayer) != 0;
        if (!acPlaces.empty())
            aWhyNot = "nobody can take any of those places";
        return acPlaces.empty() && cHadOne;
    }
    m_paths[acPlayer] = std::move(path);
    m_played.insert(aSide);
    return true;
}

void War::AddToPath(uint8_t aSide, const std::string& acPlayer, uint8_t aPlace) noexcept
{
    const auto it = m_paths.find(acPlayer);
    std::vector<uint8_t> places = it != m_paths.end() && it->second.Side == aSide ? it->second.Places : std::vector<uint8_t>{};
    std::erase(places, aPlace);
    if (places.size() > kMostVia)
        places.erase(places.begin());
    places.push_back(aPlace);
    std::string why;
    (void)SetPath(aSide, acPlayer, places, why);
}

bool War::IsOnPath(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto cHas = [&](const std::vector<uint8_t>& acPlaces) { return std::find(acPlaces.begin(), acPlaces.end(), static_cast<uint8_t>(aPlace)) != acPlaces.end(); };
    return std::any_of(m_paths.begin(), m_paths.end(), [&](const auto& acEntry) { return acEntry.second.Side == aSide && cHas(acEntry.second.Places); }) ||
           std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) {
               return acArmy.Side == aSide && acArmy.Is <= State::kSiege && (acArmy.Why == Purpose::kAttack || acArmy.Then < BattleRoad::kPlaces) && (acArmy.To == aPlace || acArmy.Then == aPlace || (acArmy.Plan.Takes != BattlePlan::On::kMarch && (cHas(acArmy.Via) || cHas(acArmy.ThenVia))));
           }) ||
           std::any_of(m_rallies.begin(), m_rallies.end(), [&](const auto& acEntry) { return acEntry.second.Side == aSide && acEntry.second.Target == aPlace && acEntry.second.Is != Rally::State::kOff; });
}

std::optional<War::Seen> War::LastSeen(uint8_t aSide, size_t aPlace) const noexcept
{
    if (aSide >= m_camps.size())
        return std::nullopt;
    const auto it = m_camps[aSide].Known.find(aPlace);
    if (it == m_camps[aSide].Known.end())
        return std::nullopt;
    return Seen{static_cast<uint32_t>(std::lround(std::max(0., it->second.Men))), SecondsOf(std::max(0., m_hours - it->second.At))};
}

void War::WatchPaths(double aSeconds) noexcept
{
    // Whatever an army walks past it sees, as good as a scout does
    constexpr double kSees = 9000.;
    if ((m_looksIn -= aSeconds) > 0.)
        return;
    m_looksIn = 10.;
    for (const Army& army : m_armies)
    {
        const auto cHead = army.Is <= State::kSiege && army.Walk.IsOn() ? army.Walk.Head() : std::nullopt;
        for (size_t place = 0; cHead && place < BattleRoad::kPlaces; ++place)
        {
            const auto cHolder = HolderOf(place);
            const auto cMiddle = cHolder && *cHolder != army.Side ? MiddleOf(place) : std::nullopt;
            if (cMiddle && std::hypot(cMiddle->X - cHead->X, cMiddle->Y - cHead->Y) < kSees)
                m_camps[army.Side].Known[place] = {static_cast<double>(DefendersAt(place)), m_hours};
        }
    }
    // Everything on it is theirs, or it's an old one
    std::erase_if(m_paths, [&](const auto& acEntry) { return acEntry.second.Until < m_hours || std::all_of(acEntry.second.Places.begin(), acEntry.second.Places.end(), [&](uint8_t aPlace) { return HolderOf(aPlace) == acEntry.second.Side; }); });
}

bool War::SendTour(uint8_t aSide, size_t aFrom, size_t aPlace, uint32_t aCount, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    constexpr double kAround = 90000.; // of road: that's a hold
    constexpr size_t kStops = 10;
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    aWhyNot.clear();
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    if (aSide >= BattleSide::All().size() || aFrom >= BattleRoad::kPlaces || HolderOf(aFrom) != aSide)
        return cNo("they have to come from one of your own places");
    if (!cHolder || *cHolder == aSide)
        return cNo("they look only at places that aren't yours");
    if (!BattleRoad::Of(aFrom, aPlace))
        return cNo(std::string("there's no road to ") + NameOf(aPlace));
    std::vector<size_t> open, places{aPlace};
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleRoad* pRoad = place != aPlace && HolderOf(place) == cHolder && BattleRoad::Of(aFrom, place) ? BattleRoad::Of(aPlace, place) : nullptr;
        if (pRoad && pRoad->GetLength() < kAround)
            open.push_back(place);
    }
    while (!open.empty() && places.size() < kStops) // always on to the closest one
    {
        const auto cAway = [&](size_t aOne) { const BattleRoad* pRoad = BattleRoad::Of(places.back(), aOne); return pRoad ? pRoad->GetLength() : 1e12; };
        const auto it = std::min_element(open.begin(), open.end(), [&](size_t aA, size_t aB) { return cAway(aA) < cAway(aB); });
        if (cAway(*it) >= 1e12)
            break;
        places.push_back(*it);
        open.erase(it);
    }
    uint32_t sent = 0;
    for (Spy& spy : m_spies)
    {
        if (sent == std::max(aCount, 1u))
            break;
        if (spy.Side != aSide || spy.Is != Spy::State::kWaits || spy.From != aFrom)
            continue;
        spy.Seeks = 0xFF;
        spy.Places = places;
        if (sent % 2 && places.size() > 1 && BattleRoad::Of(aFrom, places.back()) && std::all_of(places.begin(), places.end() - 1, [&](const size_t& acPlace) { return BattleRoad::Of(*(&acPlace + 1), acPlace) != nullptr; }))
            std::reverse(spy.Places.begin(), spy.Places.end()); // the second one begins at the other end
        spy.Next = 0;
        spy.Start = aFrom;
        spy.Place = spy.Places.front();
        spy.Army = 0;
        spy.Is = Spy::State::kTravels;
        spy.IsBack = false;
        spy.Way = 0.;
        ++sent;
    }
    if (!sent)
        return cNo(std::string("no spy waits at ") + NameOf(aFrom) + ", buy one first");
    if (!acPlayer.empty())
        m_played.insert(aSide);
    m_news.push_back(std::to_string(sent) + (sent == 1 ? " spy" : " spies") + " of " + BattleSide::All()[aSide].cpName + " set out from " + NameOf(aFrom) + " to look at " + std::to_string(places.size()) + " places around " + NameOf(aPlace));
    aWhyNot = "they look at " + std::to_string(places.size()) + (places.size() == 1 ? " place" : " places") + " around " + NameOf(aPlace) + " and tell what they see";
    return true;
}

// By looking and not where it happens: there are ten reasons to turn, and an eleventh is caught as well
void War::WatchGoals(double aSeconds) noexcept
{
    constexpr double kOld = 1800.;
    constexpr size_t kMostTurned = 40;
    for (Turned& turned : m_turned)
        turned.Seconds += aSeconds;
    while (!m_turned.empty() && (m_turned.size() > kMostTurned || m_turned.front().Seconds > kOld))
        m_turned.pop_front();
    std::map<uint32_t, Goal> goals;
    for (const Army& army : m_armies)
    {
        if (army.IsByHand || army.To >= BattleRoad::kPlaces)
            continue;
        const bool cMarches = army.Is == State::kMarch;
        goals[army.Id] = {army.To, army.Why, cMarches || army.Is == State::kSiege};
        const auto it = m_goals.find(army.Id);
        if (it == m_goals.end() || !it->second.Marches || it->second.Why == Purpose::kHome || it->second.To >= BattleRoad::kPlaces)
            continue;
        const size_t cWas = it->second.To;
        const bool cIsOff = army.Is == State::kHeld && army.To == cWas && army.Walk.GetAlive() == 0 && army.Why == Purpose::kAttack && HolderOf(cWas) != army.Side && !IsStormed(cWas); // sent home before they were there
        if (army.To == cWas && army.Why != Purpose::kHome ? !cIsOff : !cMarches)
            continue;
        if (cIsOff && std::none_of(m_news.end() - static_cast<std::ptrdiff_t>(std::min<size_t>(m_news.size(), 12)), m_news.end(), [&](const std::string& acNews) { return acNews.find("there is peace") != std::string::npos && acNews.find(NameOf(cWas)) != std::string::npos; }))
            continue; // they fell, that's told elsewhere
        const char* pWhy = cIsOff                                                     ? "there is peace"
                           : army.Why == Purpose::kHome                               ? "called back"
                           : army.Why == Purpose::kHelp                               ? "back to defend it"
                           : army.Then == cWas                                        ? "it lies on their way, they take it first"
                           : !army.Trail.empty() && army.Trail.back() == cWas         ? "they are done there and go on"
                                                                                      : "new orders";
        m_turned.push_back({++m_lastTurned, army.Id, army.Side, cWas, cIsOff ? static_cast<size_t>(BattleRoad::kPlaces) : army.To, army.Why, cIsOff ? army.Sent : army.Walk.GetAlive(), 0., pWhy});
    }
    m_goals = std::move(goals);
}

bool War::IsByHand(size_t aPlace) const noexcept
{
    bool is = false;
    for (const Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege)
            continue;
        if (!army.IsByHand)
            return false;
        is = true;
    }
    return is;
}
