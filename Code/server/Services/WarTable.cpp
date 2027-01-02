#include <Services/WarTable.h>
#include <Structs/LookoutPlaces.h>
#include "Lookouts.h"

#include <Services/War.h>
#include <Services/WorldStoreService.h> // WorldFiles

#include <GameServer.h>
#include <World.h>

#include <Game/Player.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <ChatMessageTypes.h>
#include <Structs/BattleGround.h>
#include <Structs/BattleMuster.h>
#include <Structs/WarBalance.h>
#include <Structs/WarRanks.h>
#if __has_include(<Structs/WarBalance.h>)
#include <Structs/WarBalance.h>
#endif
#include <Structs/BattleRoad.h>
#include "WarTablePlaces.inl"
#include <Structs/PlaceSize.h>
#include <Structs/BattleSide.h>
#include <Structs/BattleLeader.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <span>
#include <sstream>
#include <tuple>
#include <utility>

namespace
{
constexpr size_t kNowhere = BattleRoad::kPlaces;
constexpr double kGift = 500.;                 // gold a courier carries to another side
constexpr uint32_t kBought = 20;               // soldiers that gold buys from an ally
constexpr double kRich = 3000., kDry = 300.; // a leader with that much helps an ally with less than this
constexpr double kMeeting = 900.;             // seconds an ally stays at the table
constexpr uint32_t kLeadersEvery = 900;       // seconds somebody plays
// Six kinds of soldiers, and nine once every side has its healer and two of its own. War says how many there are
constexpr const char* kKinds[] = {"shield", "horse", "two", "bow", "mage", "elite", "healer", "special", "other"};
constexpr size_t kKindCount = std::min(std::size(kKinds), std::tuple_size_v<std::decay_t<decltype(std::declval<const War&>().MixAt(uint8_t{}, size_t{}))>>);
constexpr const char* kQueued[] = {"shield", "horse", "two", "bow", "mage", "captain", "elite", "elite"}; // BattleSide::Kind

std::string Json(const std::string& acText)
{
    std::string out = "\"";
    for (const char c : acText)
    {
        if (c == '"' || c == '\\')
            out += '\\', out += c;
        else if (static_cast<unsigned char>(c) < 32)
            out += ' ';
        else
            out += c;
    }
    return out + "\"";
}

// The name an account goes by, the same as WorldStoreService::AccountKey
std::string Account(const Player& acPlayer)
{
    return GameServer::Get()->GetWorld().GetWorldStoreService().AccountOf(&acPlayer);
}

const char* KeyOf(size_t aPlace)
{
    const BattleMuster* pPost = BattleMuster::At(aPlace);
    return pPost ? pPost->cpName : nullptr;
}

size_t PlaceOf(const std::string& acKey)
{
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (const char* cpKey = KeyOf(place); cpKey && acKey == cpKey)
            return place;
    }
    return kNowhere;
}

const char* SideKey(uint8_t aSide)
{
    return aSide < BattleSide::All().size() ? BattleSide::All()[aSide].cpKey : "";
}

uint32_t Men(War& aWar, size_t aPlace)
{
    return aWar.CountDefenders(aPlace);
}

bool Owns(War& aWar, uint8_t aSide, size_t aPlace)
{
    const auto cHolder = aWar.HolderOf(aPlace);
    return cHolder && *cHolder == aSide;
}

bool IsAllied(War& aWar, uint8_t aSide, size_t aPlace)
{
    const auto cHolder = aWar.HolderOf(aPlace);
    return cHolder && *cHolder != aSide && aWar.GetRelation(aSide, *cHolder) == War::Relation::kAlly;
}

// Somebody is on the way there to take it, or fights there
bool IsAttacked(War& aWar, size_t aPlace)
{
    return std::any_of(aWar.GetArmies().begin(), aWar.GetArmies().end(), [aPlace](const War::Army& acArmy) {
        return acArmy.Why == War::Purpose::kAttack && acArmy.Is <= War::State::kSiege && acArmy.To == aPlace && acArmy.Left.value_or(acArmy.Walk.GetAlive()) > 0;
    });
}

// What War can tell since update 53 is asked for, what it can't yet is worked out here
struct Reserve
{
    uint32_t Idle{}, Patrol{}; // may leave, and walk around the place
    std::string WhyNot;        // nobody can be taken along. Empty: they can
};
Reserve ReserveOf(War& aWar, size_t aPlace)
{
    Reserve reserve;
    [&](auto& aAny) {
        if constexpr (requires { aAny.ReserveAt(uint8_t{}).WhyNot; })
        {
            const auto cThere = aAny.ReserveAt(static_cast<uint8_t>(aPlace));
            reserve = {static_cast<uint32_t>(cThere.Idle), static_cast<uint32_t>(cThere.Patrol), cThere.WhyNot};
        }
        else
        {
            const auto& posts = aAny.GetRules().Posts;
            const double cReady = aAny.ReadyAt(aPlace);
            reserve.Idle = static_cast<uint32_t>(std::max(0., std::floor(cReady - std::max<double>(cReady * posts.Stays, posts.Garrison))));
        }
    }(aWar);
    if (reserve.WhyNot.empty() && IsAttacked(aWar, aPlace))
        reserve.WhyNot = "they are under attack";
    return reserve;
}

// So many soldiers have room there
uint32_t MostAt(War& aWar, size_t aPlace)
{
    return [&](auto& aAny) -> uint32_t {
        if constexpr (requires { aAny.MostMenAt(uint8_t{}); })
            return static_cast<uint32_t>(aAny.MostMenAt(static_cast<uint8_t>(aPlace)));
        else
            return static_cast<uint32_t>(BattleMuster::At(aPlace)->Is == BattleMuster::Kind::kVillage ? aAny.GetRules().Posts.Village : aAny.GetRules().Posts.Most);
    }(aWar);
}

bool MarkRecruit(War::Command& aCommand)
{
    return [](auto& aAny) {
        if constexpr (requires { aAny.IsRecruit; })
            return aAny.IsRecruit = true;
        else
            return false;
    }(aCommand);
}

double Apart(size_t aOne, size_t aOther)
{
    const BattleMuster *pOne = BattleMuster::At(aOne), *pOther = BattleMuster::At(aOther);
    return pOne && pOther ? std::hypot(double(pOne->Middle.X - pOther->Middle.X), double(pOne->Middle.Y - pOther->Middle.Y)) : 1e12;
}

// The place of that side that is best to send from: close, and with men to spare
size_t BestFrom(War& aWar, uint8_t aSide, size_t aTo, bool aIsAlly = false)
{
    size_t best = kNowhere;
    double score = 1e30;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = aWar.HolderOf(place);
        if (place == aTo || !cHolder || *cHolder != aSide || !KeyOf(place))
            continue;
        const double cReady = aWar.ReadyAt(place);
        if (cReady < 8. || (aIsAlly && !ReserveOf(aWar, place).WhyNot.empty())) // an ally who is attacked keeps his men
            continue;
        if (const double cScore = (Apart(place, aTo) + 20000.) / (cReady + 10.); cScore < score)
            score = cScore, best = place;
    }
    return best;
}

const char* Words(War::Command::Kind aKind)
{
    switch (aKind)
    {
    case War::Command::Kind::kAttack: return "attack";
    case War::Command::Kind::kDefend: return "defend";
    case War::Command::Kind::kReinforce: return "reinforce";
    case War::Command::Kind::kPatrol: return "patrol";
    default: return "hold";
    }
}

// ---- What the gates, the siege camps and the patrol routes can do, as soon as War has them. The screen shows what is there
const char* const kEngineKeys[] = {"ram", "trebuchet"};
const char* const kEngineNames[] = {"Battering ram", "Trebuchet"};
constexpr const char* kGateWords[] = {"shut", "open", "retreat"};

template <class K>
std::optional<K> GateOrder(size_t aWhat)
{
    if constexpr (requires { K::kShutGates; K::kOpenGates; K::kRetreat; })
        return aWhat == 0 ? K::kShutGates : aWhat == 1 ? K::kOpenGates : K::kRetreat;
    else
        return std::nullopt;
}
// Shut, open or retreat, -1: another order
int GateWord(War::Command::Kind aKind)
{
    for (size_t i = 0; i < std::size(kGateWords); ++i)
    {
        if (const auto cKind = GateOrder<War::Command::Kind>(i); cKind && *cKind == aKind)
            return static_cast<int>(i);
    }
    return -1;
}
template <class W>
constexpr bool kHasGates = requires(W& aWar, std::string& aWhy) { aWar.GateOf(size_t{}); aWar.SetGates(size_t{}, true, aWhy, aWhy); aWar.RingRetreat(size_t{}, aWhy, aWhy); };
template <class W>
constexpr bool kHasCamps = requires(W& aWar, std::string& aWhy) { aWar.SiegeCampAt(size_t{}); W::kEngines; W::EngineGold(static_cast<typename W::Engine>(0)); aWar.BuildEngine(size_t{}, static_cast<typename W::Engine>(0), aWhy, aWhy); };
template <class W>
constexpr bool kHasSpies = requires(W& aWar, std::string& aWhy) { aWar.SpiesOf(uint8_t{}); W::SpyGold(); W::kSpiesAtOnce; aWar.BuySpy(size_t{}, aWhy, aWhy); aWar.SendSpies(uint8_t{}, size_t{}, size_t{}, uint32_t{}, aWhy, aWhy); aWar.CallSpy(uint32_t{}, aWhy, aWhy); };
// The places a side's spies watch right now
// Who is held where, as far as a side's spies have seen it (War::HeldSeen, the captives thread's)
template <class W>
std::string HeldList(W& aWar, uint8_t aSide)
{
    std::string out;
    if constexpr (requires { aWar.HeldSeen(aSide, size_t{}); })
    {
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const char* cpKey = KeyOf(place);
            const auto cSeen = aWar.HeldSeen(aSide, place);
            if (!cpKey || !cSeen || cSeen->Who.empty())
                continue;
            std::string who;
            for (const auto& one : cSeen->Who)
                who += std::string(who.empty() ? "" : ",") + "{\"name\":" + Json(one.Name) + ",\"from\":" + Json(one.From) + ",\"soldier\":" + (one.IsSoldier ? "true" : "false") + "}";
            out += std::string(out.empty() ? "" : ",") + Json(cpKey) + ":{\"ago\":" + std::to_string(static_cast<long>(cSeen->Seconds)) + ",\"who\":[" + who + "]}";
        }
        if (!out.empty())
            out = "\"held\":{" + out + "},";
    }
    return out;
}
template <class W>
std::set<size_t> Watched(W& aWar, uint8_t aSide)
{
    std::set<size_t> all;
    if constexpr (kHasSpies<W>)
    {
        if constexpr (requires { aWar.Watches(aSide, size_t{}); })
        {
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
            {
                if (aWar.Watches(aSide, place))
                    all.insert(place);
            }
        }
        else
        {
            for (const auto& spy : aWar.SpiesOf(aSide))
            {
                if (static_cast<size_t>(spy.Is) == 2)
                    all.insert(static_cast<size_t>(spy.Place));
            }
        }
    }
    return all;
}
template <class W>
uint32_t SpyGold(W&)
{
    if constexpr (kHasSpies<W>)
        return static_cast<uint32_t>(W::SpyGold());
    else
        return 0;
}
template <class W>
uint32_t SpiesAt(W& aWar, uint8_t aSide, size_t aPlace) // who wait there to be sent
{
    uint32_t count = 0;
    if constexpr (kHasSpies<W>)
    {
        for (const auto& spy : aWar.SpiesOf(aSide))
            count += static_cast<size_t>(spy.Is) == 0 && static_cast<size_t>(spy.From) == aPlace ? 1 : 0;
    }
    return count;
}
// The territories somebody goes round, by their city, and whose land they keep out of
template <class R> std::string RoamOf(const R& acRoam, const char* acpName)
{
    std::string out;
    for (const uint8_t cHold : acRoam.Holds)
        out += std::string(out.empty() ? "" : ",") + Json(KeyOf(cHold) ? KeyOf(cHold) : "");
    const std::string cStays = std::string(acRoam.Avoids & 1 ? "e" : "") + (acRoam.Avoids & 2 ? "a" : "") + (acRoam.Avoids & 4 ? "n" : "");
    return std::string(",\"") + acpName + "\":[" + out + "],\"stays\":" + Json(cStays);
}
template <class W>
std::string SpyList(W& aWar, uint8_t aSide)
{
    std::string out;
    if constexpr (kHasSpies<W>)
    {
        static constexpr const char* s_states[] = {"waits", "travel", "watch", "found", "dead"};
        for (const auto& spy : aWar.SpiesOf(aSide))
        {
            const char *cpFrom = KeyOf(spy.From), *cpAt = KeyOf(spy.Place);
            if (static_cast<size_t>(spy.Is) == 0 || !cpAt)
                continue;
            out += std::string(out.empty() ? "" : ",") + "{\"id\":" + std::to_string(spy.Id) + (spy.IsScout && spy.Goes.IsFree ? ",\"free\":1" : "") + (cpFrom ? ",\"from\":" + Json(cpFrom) : std::string{}) + ",\"at\":" + Json(cpAt) + ",\"army\":" + std::to_string(spy.Army) + ",\"x\":" + std::to_string(static_cast<long>(spy.X)) + ",\"y\":" + std::to_string(static_cast<long>(spy.Y)) + ",\"is\":\"" + s_states[std::min<size_t>(static_cast<size_t>(spy.Is), 4)] + "\",\"left\":" + std::to_string(static_cast<long>(std::max(0., static_cast<double>(spy.Seconds)))) + (spy.IsScout ? RoamOf(spy.Goes, "scout") : std::string{}) + "}";
        }
        const uint8_t cAvoids = aWar.SpyAvoids(aSide);
        out = std::string("\"spyauto\":{\"on\":") + (aWar.IsSpyAuto(aSide) ? "1" : "0") + ",\"stays\":\"" + (cAvoids & 1 ? "e" : "") + (cAvoids & 2 ? "a" : "") + (cAvoids & 4 ? "n" : "") + "\"},\"spies\":[" + out + "],\"spyMost\":" + std::to_string(static_cast<uint32_t>(W::kSpiesAtOnce)) + ",";
    }
    return out;
}
template <class W>
bool TellSpies(W& aWar, uint8_t aSide, const std::string& acAccount, const std::string& acWhat, const std::string& acFirst, const std::string& acTo, uint32_t aCount, std::string& aWhy)
{
    if constexpr (kHasSpies<W>)
    {
        if (acWhat == "back")
        {
            const auto cId = static_cast<uint32_t>(std::strtoul(acFirst.c_str(), nullptr, 10));
            const auto cAll = aWar.SpiesOf(aSide);
            if (std::none_of(cAll.begin(), cAll.end(), [&](const auto& acOne) { return acOne.Id == cId; }))
                return aWhy = "he isn't there any more", false;
            return static_cast<bool>(aWar.CallSpy(cId, acAccount, aWhy));
        }
        const size_t cFrom = PlaceOf(acFirst), cTo = PlaceOf(acTo);
        if (cFrom == kNowhere || !Owns(aWar, aSide, cFrom))
            return aWhy = "he has to come from one of your own places", false;
        if (acWhat == "buy")
            return static_cast<bool>(aWar.BuySpy(cFrom, acAccount, aWhy));
        if (acWhat == "send" && cTo != kNowhere)
            return static_cast<bool>(aWar.SendSpies(aSide, cFrom, cTo, std::clamp<uint32_t>(aCount, 1, W::kSpiesAtOnce), acAccount, aWhy));
    }
    return aWhy = "nobody there does that", false;
}

// ---- The leader: where he sits, where the others were last seen, the spies who look for them --------------------------------------
template <class W>
constexpr bool kHasLeaders = requires(W& aWar, std::string& aWhy) { aWar.LeaderAt(uint8_t{}); aWar.MoveLeader(uint8_t{}, size_t{}, aWhy, aWhy); aWar.SeekLeader(uint8_t{}, size_t{}, uint8_t{}, std::vector<size_t>{}, uint32_t{}, aWhy, aWhy); aWar.HuntsOf(uint8_t{}); aWar.LeadersSeen(uint8_t{}); };

inline std::string Spot(float aX, float aY)
{
    return ",\"x\":" + std::to_string(static_cast<long>(aX)) + ",\"y\":" + std::to_string(static_cast<long>(aY));
}

template <class W>
std::string LeaderList(W& aWar, uint8_t aSide)
{
    std::string out;
    if constexpr (kHasLeaders<W>)
    {
        static constexpr const char* s_seat[] = {"sits", "travels", "army", "dead"};
        static constexpr const char* s_hunt[] = {"rides", "looks", "back", "caught"};
        const auto cSeat = aWar.LeaderAt(aSide);
        const char *cpAt = KeyOf(cSeat.Place), *cpTo = KeyOf(cSeat.To);
        out = "\"leader\":{\"is\":\"" + std::string(s_seat[static_cast<size_t>(cSeat.Is) % 4]) + "\"" + (cpAt ? ",\"at\":" + Json(cpAt) : std::string{}) + (cpTo ? ",\"to\":" + Json(cpTo) : std::string{}) + Spot(cSeat.X, cSeat.Y) + ",\"army\":" + std::to_string(cSeat.Army) + ",\"left\":" + std::to_string(static_cast<long>(std::max(0., static_cast<double>(cSeat.Seconds)))) + "},";

        std::string hunts;
        for (const auto& hunt : aWar.HuntsOf(aSide))
        {
            std::string places;
            for (const size_t place : hunt.Places)
            {
                if (const char* cpKey = KeyOf(place))
                    places += (places.empty() ? "" : ",") + Json(cpKey);
            }
            hunts += std::string(hunts.empty() ? "" : ",") + "{\"id\":" + std::to_string(hunt.Id) + ",\"side\":" + Json(SideKey(hunt.Target)) + ",\"places\":[" + places + "],\"next\":" + std::to_string(hunt.Next) + Spot(hunt.X, hunt.Y) + ",\"left\":" + std::to_string(static_cast<long>(std::max(0., static_cast<double>(hunt.Seconds)))) + ",\"is\":\"" + s_hunt[static_cast<size_t>(hunt.Is) % 4] + "\"}";
        }
        out += "\"hunts\":[" + hunts + "],";

        std::string sightings;
        for (const auto& seen : aWar.LeadersSeen(aSide))
        {
            const char* cpPlace = KeyOf(seen.Place);
            sightings += std::string(sightings.empty() ? "" : ",") + "{\"side\":" + Json(SideKey(seen.Target)) + (cpPlace ? ",\"at\":" + Json(cpPlace) : std::string{}) + Spot(seen.X, seen.Y) + ",\"hours\":" + std::to_string(static_cast<long>(std::max(0., static_cast<double>(seen.Hours)))) + ",\"army\":" + std::to_string(seen.Army) + "}";
        }
        out += "\"sightings\":[" + sightings + "],";
    }
    return out;
}

// "leader move <place>", "leader join <army>", "spy seek <from> <side> <places or -> <count>"
template <class W>
bool TellLeader(W& aWar, uint8_t aSide, const std::string& acAccount, const std::string& acWhat, const std::string& acFirst, std::string& aWhy)
{
    if constexpr (kHasLeaders<W>)
    {
        if (acWhat == "move" && PlaceOf(acFirst) != kNowhere)
            return static_cast<bool>(aWar.MoveLeader(aSide, PlaceOf(acFirst), acAccount, aWhy));
        if (acWhat == "join")
            return static_cast<bool>(aWar.LeaderJoins(aSide, static_cast<uint32_t>(std::strtoul(acFirst.c_str(), nullptr, 10)), acAccount, aWhy));
    }
    return aWhy = "nobody there does that", false;
}
template <class W>
bool TellHunt(W& aWar, uint8_t aSide, const std::string& acAccount, const std::string& acFrom, const std::string& acTarget, const std::string& acPlaces, uint32_t aCount, std::string& aWhy)
{
    if constexpr (kHasLeaders<W>)
    {
        const size_t cFrom = PlaceOf(acFrom), cTarget = BattleSide::Find(acTarget);
        if (cFrom == kNowhere || !Owns(aWar, aSide, cFrom))
            return aWhy = "he has to come from one of your own places", false;
        if (cTarget >= BattleSide::All().size())
            return aWhy = "whom are they to look for?", false;
        std::vector<size_t> places;
        std::istringstream list(acPlaces);
        for (std::string one; std::getline(list, one, ',') && places.size() < 12;)
        {
            if (PlaceOf(one) != kNowhere)
                places.push_back(PlaceOf(one));
        }
        return static_cast<bool>(aWar.SeekLeader(aSide, cFrom, static_cast<uint8_t>(cTarget), places, std::clamp<uint32_t>(aCount, 1, 6), acAccount, aWhy));
    }
    return aWhy = "nobody there does that", false;
}

template <class W>
constexpr bool kHasRoutes = requires(W& aWar, const typename W::Route& acRoute, std::string& aWhy) { aWar.RoutesOf(uint8_t{}); aWar.SendRoute(acRoute, aWhy, aWhy); aWar.ChangeRoute(uint32_t{}, acRoute.Stops, true, uint32_t{}, aWhy, aWhy); aWar.EndRoute(uint32_t{}, aWhy, aWhy); };

// "ram:2,trebuchet:1" onto an order
template <class C>
void TakeEngines(C& aCommand, const std::string& acEngines)
{
    if constexpr (requires { aCommand.Engines[1] = 1; })
    {
        std::istringstream list(acEngines);
        for (std::string one; std::getline(list, one, ',');)
        {
            for (size_t i = 0; i < std::size(kEngineKeys); ++i)
            {
                if (one.starts_with(std::string(kEngineKeys[i]) + ":"))
                    aCommand.Engines[i] = static_cast<uint8_t>(std::clamp(std::atoi(one.c_str() + one.find(':') + 1), 0, 9));
            }
        }
    }
    if constexpr (requires { aCommand.Spies = 1; })
    {
        if (const size_t cAt = acEngines.find("spy:"); cAt != std::string::npos)
            aCommand.Spies = static_cast<uint8_t>(std::clamp(std::atoi(acEngines.c_str() + cAt + 4), 0, 9));
    }
    if constexpr (requires { aCommand.WithLeader = true; })
    {
        if (acEngines.find("leader:") != std::string::npos)
            aCommand.WithLeader = true;
    }
}

// Gates and siege camp of a place, for the screen
template <class W>
std::string WorksOf(W& aWar, size_t aPlace, bool aIsMine)
{
    std::string out;
    if constexpr (requires { aWar.IsRung(aPlace); })
    {
        if (aIsMine && aWar.IsRung(aPlace))
            out += ",\"bell\":1"; // the garrison bell is in force
    }
    if constexpr (kHasGates<W>)
    {
        if (const auto cGate = aWar.GateOf(aPlace))
        {
            static constexpr const char* s_states[] = {"open", "shut", "broken"};
            out += std::string(",\"gate\":{\"is\":\"") + s_states[std::min<size_t>(static_cast<size_t>(cGate->Is), 2)] + "\",\"hp\":" + std::to_string(std::clamp(static_cast<int>(cGate->Health * 100.f + 0.5f), 0, 100) / 100.) + ",\"n\":" + std::to_string(cGate->Count) + ",\"rams\":" + std::to_string(cGate->Rams);
            if constexpr (requires { cGate->Trebuchets; })
                out += ",\"trebuchets\":" + std::to_string(cGate->Trebuchets);
            out += std::string(",\"rings\":") + (cGate->Rings ? "1}" : "0}");
        }
    }
    if constexpr (kHasCamps<W>)
    {
        if (const auto cCamp = aIsMine ? aWar.SiegeCampAt(aPlace) : std::nullopt)
        {
            out += ",\"camp\":{\"ready\":{";
            for (size_t i = 0; i < std::min<size_t>(W::kEngines, std::size(kEngineKeys)); ++i)
                out += std::string(i ? "," : "") + "\"" + kEngineKeys[i] + "\":" + std::to_string(cCamp->Ready[i]);
            out += "}";
            out += aWar.MakesEngine(aPlace, static_cast<typename W::Engine>(1)) ? ",\"can\":[\"ram\",\"trebuchet\"]"
                 : aWar.MakesEngine(aPlace, static_cast<typename W::Engine>(0)) ? ",\"can\":[\"ram\"]" : ",\"can\":[]";
            if (cCamp->Builds)
                out += std::string(",\"builds\":\"") + kEngineKeys[std::min<size_t>(static_cast<size_t>(*cCamp->Builds), 1)] + "\",\"left\":" + std::to_string(static_cast<long>(std::max(0., static_cast<double>(cCamp->Seconds))));
            out += "}";
        }
    }
    return out;
}
template <class W>
std::string EnginesOf(W&)
{
    std::string out;
    if constexpr (kHasCamps<W>)
    {
        for (size_t i = 0; i < std::min<size_t>(W::kEngines, std::size(kEngineKeys)); ++i)
            out += std::string(i ? "," : "\"engines\":[") + "{\"key\":\"" + kEngineKeys[i] + "\",\"name\":\"" + kEngineNames[i] + "\",\"gold\":" + std::to_string(static_cast<uint32_t>(W::EngineGold(static_cast<typename W::Engine>(i)))) + "}";
        out += out.empty() ? "" : "],";
    }
    return out;
}
template <class W>
bool BuildEngine(W& aWar, size_t aPlace, const std::string& acWhat, const std::string& acAccount, std::string& aWhy)
{
    if constexpr (kHasCamps<W>)
    {
        for (size_t i = 0; i < std::min<size_t>(W::kEngines, std::size(kEngineKeys)); ++i)
        {
            if (acWhat == kEngineKeys[i])
                return aWar.BuildEngine(aPlace, static_cast<typename W::Engine>(i), acAccount, aWhy);
        }
    }
    return aWhy = "nobody there can build that", false;
}

// Routes. A stop is a place, "riften", or a point on the road between two, "riften:shorsstone:40", 40 of 100 of the way
template <class W>
bool StopsOf(const std::string& acList, std::vector<typename W::Route::Stop>& aStops)
{
    std::istringstream list(acList);
    for (std::string one; std::getline(list, one, ',');)
    {
        const size_t cFirst = one.find(':'), cSecond = cFirst == std::string::npos ? cFirst : one.find(':', cFirst + 1);
        typename W::Route::Stop stop{};
        const size_t cPlace = PlaceOf(one.substr(0, cFirst)), cTo = cSecond == std::string::npos ? cPlace : PlaceOf(one.substr(cFirst + 1, cSecond - cFirst - 1));
        if (cPlace == kNowhere || cTo == kNowhere || aStops.size() >= 12)
            return false;
        stop.Place = static_cast<decltype(stop.Place)>(cPlace);
        stop.To = static_cast<decltype(stop.To)>(cTo);
        if (cTo != cPlace)
            stop.Part = std::clamp(std::atoi(one.c_str() + cSecond + 1), 5, 95) / 100.;
        aStops.push_back(stop);
    }
    return !aStops.empty();
}
template <class S>
std::string StopKey(const S& acStop)
{
    const char *cpAt = KeyOf(acStop.Place), *cpTo = KeyOf(acStop.To);
    return std::string(cpAt ? cpAt : "") + (acStop.To == acStop.Place || !cpTo ? std::string{} : std::string(":") + cpTo + ":" + std::to_string(static_cast<int>(acStop.Part * 100. + 0.5)));
}
template <class W>
bool TellRoute(W& aWar, uint8_t aSide, const std::string& acAccount, const std::vector<std::string>& acWords, std::string& aWhy)
{
    if constexpr (kHasRoutes<W>)
    {
        const auto cWord = [&](size_t aAt) { return aAt < acWords.size() ? acWords[aAt] : std::string{}; };
        typename W::Route route{};
        if (cWord(1) == "new")
        {
            const size_t cFrom = PlaceOf(cWord(2));
            if (cFrom == kNowhere || !Owns(aWar, aSide, cFrom))
                return aWhy = "the men have to come from one of your own places", false;
            if (!StopsOf<W>(cWord(6), route.Stops))
                return aWhy = "nobody finds that way", false;
            route.Side = aSide;
            route.By = acAccount;
            route.Commander = cWord(4) == "-" ? std::string{} : cWord(4);
            route.From = static_cast<decltype(route.From)>(cFrom);
            route.IsRound = cWord(5) == "loop";
            route.Men = route.Most = static_cast<uint32_t>(std::clamp(std::atoi(cWord(3).c_str()), 1, 50));
            return static_cast<bool>(aWar.SendRoute(route, acAccount, aWhy));
        }
        const auto cId = static_cast<uint32_t>(std::strtoul(cWord(2).c_str(), nullptr, 10));
        const auto cAll = aWar.RoutesOf(aSide);
        if (std::none_of(cAll.begin(), cAll.end(), [&](const auto& acOne) { return acOne.Id == cId; }))
            return aWhy = "they are not out there any more", false;
        if (cWord(1) == "end")
            return static_cast<bool>(aWar.EndRoute(cId, acAccount, aWhy));
        if (cWord(1) == "change" && StopsOf<W>(cWord(5), route.Stops))
            return static_cast<bool>(aWar.ChangeRoute(cId, route.Stops, cWord(4) == "loop", static_cast<uint32_t>(std::clamp(std::atoi(cWord(3).c_str()), 1, 50)), acAccount, aWhy));
        return aWhy = "nobody finds that way", false;
    }
    else
        return aWhy = "patrols can't follow a route yet", false;
}
template <class W>
std::string RoutesOf(W& aWar, uint8_t aSide)
{
    std::string out;
    if constexpr (kHasRoutes<W>)
    {
        static constexpr const char* s_states[] = {"walk", "fight", "rest", "home"};
        for (const auto& route : aWar.RoutesOf(aSide))
        {
            if (!KeyOf(route.From) || route.Stops.empty())
                continue;
            std::string stops;
            for (const auto& stop : route.Stops)
                stops += (stops.empty() ? "" : ",") + Json(StopKey(stop));
            out += std::string(out.empty() ? "" : ",") + "{\"id\":" + std::to_string(route.Id) + ",\"by\":" + Json(route.By) + ",\"from\":" + Json(KeyOf(route.From)) + ",\"men\":" + std::to_string(route.Men) + ",\"most\":" + std::to_string(route.Most) + ",\"lead\":" + Json(route.Leader) + ",\"stops\":[" + stops + "],\"loop\":" + (route.IsRound ? "true" : "false") +
                   ",\"x\":" + std::to_string(static_cast<long>(route.X)) + ",\"y\":" + std::to_string(static_cast<long>(route.Y)) + ",\"next\":" + Json(route.Next < route.Stops.size() ? StopKey(route.Stops[route.Next]) : std::string(KeyOf(route.From))) + ",\"eta\":" + std::to_string(static_cast<long>(std::max(0., static_cast<double>(route.Seconds)))) +
                   ",\"is\":\"" + s_states[static_cast<size_t>(route.Is) & 3] + "\",\"why\":" + Json(route.Why) + "}";
        }
        out = "\"patrols\":[" + out + "],\"pace\":" + std::to_string(static_cast<int>(March::Rules{}.Pace)) + ",";
    }
    return out;
}

// Everything that is told between the two goes with one courier to each who has to hear of it
struct Told
{
    size_t Place{kNowhere};
    uint32_t Rider{};
};
template <class W>
void Begin(W& aWar, uint8_t aSide, const std::string& acAccount)
{
    if constexpr (requires { aWar.BeginBatch(aSide, acAccount); aWar.EndBatch(); })
        aWar.BeginBatch(aSide, acAccount);
}
template <class W>
std::vector<Told> End(W& aWar, std::string& aText)
{
    std::vector<Told> all;
    if constexpr (requires { aWar.BeginBatch(uint8_t{}, aText); aWar.EndBatch(); })
    {
        for (const auto& sent : aWar.EndBatch())
        {
            all.push_back({static_cast<size_t>(sent.Place), sent.Rider});
            const int cIn = static_cast<int>(std::ceil(std::max(0., static_cast<double>(sent.Seconds))));
            aText += (aText.empty() ? "" : ", ") + sent.To + " in " + std::to_string(cIn / 60) + ":" + (cIn % 60 < 10 ? "0" : "") + std::to_string(cIn % 60);
        }
    }
    return all;
}
template <class W>
void SeatAtTable(W& aWar, uint8_t aSide, const std::set<uint8_t>& acAllies)
{
    if constexpr (requires { aWar.SetAtTable(aSide, std::vector<uint8_t>{}); })
        aWar.SetAtTable(aSide, std::vector<uint8_t>(acAllies.begin(), acAllies.end()));
}

// ---- Captives: what War can do with them since market54, and the block where the server has one --------------------------------
template <class W>
constexpr bool kHasMarket = requires(W& aWar, std::string& aWhy) { aWar.GetCaptiveGroups(uint8_t{}); aWar.GetOffers(uint8_t{}); aWar.BuyCaptives(uint8_t{}, uint32_t{}, uint32_t{}, size_t{}, aWhy, aWhy); aWar.SetAtMarket({}); aWar.SecondsOf(1.); };

// Who holds which of them, the market as this side sees it, and what a day of them is worth
template <class W> std::string HeldBy(W& aWar, uint8_t aSide)
{
    std::string out;
    if constexpr (kHasMarket<W>)
    {
        if (!aWar.GetRules().Prison.HasMarket)
            return out;
        const auto cPlace = [](size_t aPlace) { return KeyOf(aPlace) ? std::string(KeyOf(aPlace)) : std::string(); };
        std::string held, offers;
        for (const auto& group : aWar.GetCaptiveGroups(aSide))
        {
            static constexpr const char* s_is[] = {"new", "jail", "slave", "villager"};
            held += std::string(held.empty() ? "" : ",") + "{\"id\":" + std::to_string(group.Id) + ",\"at\":" + Json(cPlace(group.Place)) + ",\"of\":" + Json(SideKey(group.Of)) + ",\"soldiers\":" + std::to_string(group.Soldiers) + ",\"villagers\":" + std::to_string(group.People) +
                    ",\"is\":\"" + s_is[static_cast<size_t>(group.Is) % 4] + "\",\"left\":" + std::to_string(std::llround(aWar.SecondsOf(group.Left))) + "}";
        }
        for (const auto& offer : aWar.GetOffers(aSide))
            offers += std::string(offers.empty() ? "" : ",") + "{\"id\":" + std::to_string(offer.Id) + ",\"side\":" + Json(SideKey(offer.Side)) + ",\"at\":" + Json(cPlace(offer.Place)) + ",\"of\":" + Json(SideKey(offer.Of)) + ",\"soldiers\":" + std::to_string(offer.Soldiers) + ",\"villagers\":" + std::to_string(offer.People) +
                      ",\"each\":" + std::to_string(std::llround(offer.Each)) + "}";
        const auto& prison = aWar.GetRules().Prison;
        out = "\"captives\":[" + held + "],\"market\":[" + offers + "],\"slavery\":{\"villager\":" + std::to_string(std::llround(prison.PerHead)) + ",\"slave\":" + std::to_string(std::llround(prison.PerHead * prison.SlaveEarns)) + ",\"soldier\":" + std::to_string(std::llround(aWar.ArmsFor(aSide))) +
              ",\"price\":" + std::to_string(std::llround(prison.Price)) + ",\"most\":" + std::to_string(std::llround(prison.MostPrice)) + ",\"died\":" + std::to_string(aWar.CountDied(aSide)) + ",\"days\":7},";
    }
    return out;
}

// screen56. Tribute, gold and friendship between sides, thieves, and leaders who are held
template <class W> std::string TreatiesOf(W& aWar, uint8_t aSide)
{
    std::string out;
    const auto cWhole = [](double aValue) { return std::to_string(std::llround(aValue)); };
    const auto cBool = [](bool aIs) { return aIs ? "true" : "false"; };
    if constexpr (requires { aWar.TiesOf(aSide); aWar.DemandsOf(aSide); })
    {
        static constexpr const char* s_is[] = {"enemy", "neutral", "ally"};
        static constexpr const char* s_state[] = {"rides", "waits", "yes", "no", "lost"};
        std::string ties, demands;
        for (const auto& tie : aWar.TiesOf(aSide))
        {
            if (!*SideKey(tie.Other))
                continue;
            std::string why;
            for (const auto& deed : tie.Why)
                why += std::string(why.empty() ? "" : ",") + "[" + Json(deed.Why) + "," + cWhole(deed.By) + "," + cWhole(deed.Hours) + "]";
            const char* cpAgainst = tie.Against >= 0 ? SideKey(static_cast<uint8_t>(tie.Against)) : "";
            ties += std::string(ties.empty() ? "" : ",") + "{\"side\":" + Json(SideKey(tie.Other)) + ",\"points\":" + cWhole(tie.Points) + ",\"is\":\"" + s_is[std::min<size_t>(static_cast<size_t>(tie.Is), 2)] + "\",\"why\":[" + why + "],\"earns\":" + cWhole(tie.Earns) +
                    ",\"might\":" + cWhole(tie.Might * 100.) + ",\"theypay\":" + std::to_string(tie.TheyPay) + ",\"wepay\":" + std::to_string(tie.WePay) + ",\"theymust\":" + cBool(tie.TheyMust) + ",\"wemust\":" + cBool(tie.WeMust) + ",\"truce\":" + cWhole(tie.Truce) +
                    ",\"against\":" + Json(cpAgainst) + ",\"can\":" + cBool(tie.CanDemand) + ",\"whynot\":" + Json(tie.WhyNot);
            if constexpr (requires { aWar.Shares(aSide, tie.Other, false); })
            {
                const auto* cpWar = aWar.Shares(aSide, tie.Other, false); // the war in which the two stand against each other
                ties += std::string(",\"war\":") + (!cpWar ? "0" : cpWar->IsOn ? "2" : "1");
            }
            if constexpr (requires { aWar.TreatyWith(aSide, tie.Other); })
                ties += ",\"treaty\":" + cWhole(std::max(0., static_cast<double>(aWar.TreatyWith(aSide, tie.Other))));
            ties += "}";
        }
        for (const auto& demand : aWar.DemandsOf(aSide))
        {
            demands += std::string(demands.empty() ? "" : ",") + "{\"id\":" + std::to_string(demand.Id) + ",\"from\":" + Json(SideKey(demand.From)) + ",\"to\":" + Json(SideKey(demand.To)) + ",\"percent\":" + std::to_string(demand.Percent) + ",\"offer\":" + cBool(demand.IsOffer) +
                       ",\"leader\":" + cBool(demand.HasLeader) + ",\"is\":\"" + s_state[std::min<size_t>(static_cast<size_t>(demand.Is), 4)] + "\",\"left\":" + cWhole(std::max(0., demand.Seconds)) + ",\"answer\":" + Json(demand.Answer) + ",\"at\":" + Json(KeyOf(demand.Place) ? KeyOf(demand.Place) : "");
            if constexpr (requires { demand.IsCall; })
            {
                if (demand.IsCall) // a courier who asks to join a war
                    demands += std::string(",\"call\":true,\"defend\":") + cBool(demand.ToDefend) + ",\"against\":" + Json(SideKey(demand.Against)) + ",\"gold\":" + cWhole(demand.Gold);
            }
            demands += "}";
        }
        out = ",\"ties\":[" + ties + "],\"demands\":[" + demands + "]";
        if constexpr (requires { aWar.GetCampaigns(); aWar.QuietFor(); })
        {
            const auto cKeys = [](const auto& acSides) {
                std::string list;
                for (const uint8_t cOne : acSides)
                    list += std::string(list.empty() ? "" : ",") + Json(SideKey(cOne));
                return list;
            };
            std::string wars;
            for (const auto& war : aWar.GetCampaigns())
            {
                if (war.IsOver)
                    continue;
                wars += std::string(wars.empty() ? "" : ",") + "{\"lead\":[" + cKeys(war.Lead) + "],\"with\":[[" + cKeys(war.With[0]) + "],[" + cKeys(war.With[1]) + "]],\"asked\":[[" + cKeys(war.Asked[0]) + "],[" + cKeys(war.Asked[1]) + "]],\"on\":" + cBool(war.IsOn) + ",\"why\":" + Json(war.Why);
                if constexpr (requires { war.World; })
                {
                    if (war.World) // the wars of one world war have the same number
                        wars += ",\"world\":" + std::to_string(war.World);
                }
                wars += "}";
            }
            out += ",\"wars\":[" + wars + "],\"quiet\":" + cWhole(aWar.QuietFor());
        }
    }
    if constexpr (requires { aWar.PollsOf(aSide); aWar.WorldWarGold(); })
    {
        std::string polls, whyNot;
        for (const auto& poll : aWar.PollsOf(aSide))
        {
            std::string with, cast;
            for (const uint8_t cOne : poll.With)
                with += std::string(with.empty() ? "" : ",") + Json(SideKey(cOne));
            for (const auto& [cSide, cChoice] : poll.Cast)
                cast += std::string(cast.empty() ? "" : ",") + Json(SideKey(cSide)) + ":" + std::to_string(cChoice);
            polls += std::string(polls.empty() ? "" : ",") + "{\"id\":" + std::to_string(poll.Id) + ",\"world\":" + cBool(poll.IsWorld) + ",\"by\":" + Json(SideKey(poll.By)) + ",\"with\":[" + with + "],\"days\":" + std::to_string(poll.Days) + ",\"camps\":" + std::to_string(poll.Camps) +
                     ",\"cast\":{" + cast + "},\"left\":" + cWhole(std::max(0., poll.Seconds)) + ",\"over\":" + cBool(poll.IsOver) + ",\"passed\":" + cBool(poll.Passed);
            if constexpr (requires { poll.How; })
                polls += ",\"how\":" + Json(poll.How);
            polls += "}";
        }
        const bool cCan = aWar.MayCallWorldWar(aSide, whyNot);
        out += ",\"polls\":[" + polls + "],\"worldgold\":" + cWhole(aWar.WorldWarGold()) + ",\"worldcan\":" + cBool(cCan) + ",\"worldwhy\":" + Json(whyNot);
        if constexpr (requires { aWar.TroopsOf(aSide); })
        {
            std::string troops; // how many each side has men and gold for
            for (size_t i = 0; i < BattleSide::All().size(); ++i)
                troops += std::string(troops.empty() ? "" : ",") + Json(SideKey(static_cast<uint8_t>(i))) + ":" + cWhole(aWar.TroopsOf(static_cast<uint8_t>(i)));
            out += ",\"troops\":{" + troops + "}";
        }
    }
    if constexpr (requires { aWar.ThievesOf(aSide); aWar.HeldOf(aSide); aWar.JailedByUs(aSide); })
    {
        static constexpr const char* s_is[] = {"waits", "travels", "sneaks", "leaves", "dead"};
        std::string thieves;
        for (const auto& thief : aWar.ThievesOf(aSide))
            thieves += std::string(thieves.empty() ? "" : ",") + "{\"id\":" + std::to_string(thief.Id) + ",\"from\":" + Json(KeyOf(thief.From) ? KeyOf(thief.From) : "") + ",\"to\":" + Json(KeyOf(thief.Place) ? KeyOf(thief.Place) : "") + ",\"x\":" + cWhole(thief.X) + ",\"y\":" + cWhole(thief.Y) +
                       ",\"is\":\"" + s_is[std::min<size_t>(static_cast<size_t>(thief.Is), 4)] + "\",\"left\":" + cWhole(std::max(0., thief.Seconds)) + ",\"by\":" + Json(thief.By) + (thief.Hunts ? RoamOf(thief.Goes, "hunts") + ",\"kills\":" + std::to_string(thief.Kills) : std::string{}) + "}";
        const auto cList = [&](const auto& acAll) {
            std::string list;
            for (const auto& one : acAll)
                list += std::string(list.empty() ? "" : ",") + "{\"name\":" + Json(one.Name) + ",\"side\":" + Json(SideKey(one.Side)) + ",\"holder\":" + Json(SideKey(one.Holder)) + ",\"at\":" + Json(KeyOf(one.Place) ? KeyOf(one.Place) : "") +
                        ",\"leader\":" + cBool(one.IsLeader) + ",\"mine\":" + cBool(one.IsMine) + ",\"guest\":" + cBool(one.IsGuest) + (one.IsPlayer ? ",\"buy\":" + std::to_string(aWar.PlayerPrice(one.Key.substr(1))) : std::string{}) + "}";
            return list;
        };
        out += ",\"rescue\":" + std::string(aWar.IsRescueOn(aSide) ? "1" : "0");
        out += ",\"thieves\":[" + thieves + "],\"thiefgold\":" + cWhole(W::ThiefGold()) + ",\"oursheld\":[" + cList(aWar.HeldOf(aSide)) + "],\"wehold\":[" + cList(aWar.JailedByUs(aSide)) + "]";
        if constexpr (requires { aWar.RansomGold(aSide); })
            out += ",\"ransom\":" + cWhole(aWar.RansomGold(aSide));
    }
    return out;
}

// "tribute <side> <percent>", "answer <id> yes|no", "sendgold <side> <gold>", "paytax <side> <percent>", "relation <side> ally|peace|war",
// "thief buy <place>", "thief send <from> <to> <n>", "thief back <id>", "prisoner release|ransom <side>". Back: the tag and what the side is told
template <class W> std::pair<const char*, std::string> Treat(W& aWar, uint8_t aSide, const std::string& acAccount, const std::string& acWhat, const std::string& acOne, const std::string& acTwo, const std::string& acThree, const std::string& acFour)
{
    std::string why;
    const size_t cOther = BattleSide::Find(acWhat == "prisoner" ? acTwo : acOne);
    const bool cIsSide = cOther < BattleSide::All().size() && cOther != aSide;
    const auto cOtherName = [&] { return BattleSide::TheMen(cOther, true); };
    const auto cNumber = [](const std::string& acText) { return static_cast<uint32_t>(std::clamp(std::atoi(acText.c_str()), 0, 1000000)); };
    if constexpr (requires { aWar.TiesOf(aSide); aWar.DemandsOf(aSide); })
    {
        if (acWhat == "tribute" && cIsSide)
            return aWar.DemandTribute(aSide, static_cast<uint8_t>(cOther), static_cast<uint8_t>(std::clamp(cNumber(acTwo), 10u, 30u)), acAccount, why) ? std::pair{"Envoy", "Your envoy rides to them with the demand."} : std::pair{"Refused", "No demand: " + why + "."};
        if (acWhat == "answer")
            return aWar.AnswerDemand(cNumber(acOne), acTwo == "yes", acAccount, why) ? std::pair{"Envoy", std::string(acTwo == "yes" ? "Accepted." : "Refused them. The envoy rides back.")} : std::pair{"Refused", "The answer isn't taken: " + why + "."};
        if (acWhat == "sendgold" && cIsSide)
            return aWar.SendGold(aSide, static_cast<uint8_t>(cOther), static_cast<double>(cNumber(acTwo)), acAccount, why) ? std::pair{"Gold", std::to_string(cNumber(acTwo)) + " gold goes to them."} : std::pair{"Refused", "No gold goes: " + why + "."};
        if (acWhat == "paytax" && cIsSide)
            return aWar.PayTax(aSide, static_cast<uint8_t>(cOther), static_cast<uint8_t>(std::min(cNumber(acTwo), 30u)), acAccount, why) ? std::pair{"Envoy", cNumber(acTwo) ? std::to_string(cNumber(acTwo)) + " of every 100 gold you earn goes to them now." : std::string("You stop paying them.")} : std::pair{"Refused", "The tax stays as it is: " + why + "."};
        if constexpr (requires { aWar.AskToJoin(aSide, aSide, 0., acAccount, why); })
        {
            if (acWhat == "askjoin" && cIsSide)
                return aWar.AskToJoin(aSide, static_cast<uint8_t>(cOther), static_cast<double>(cNumber(acTwo)), acAccount, why) ? std::pair{"Envoy", std::string("Your courier rides to ask them.")} : std::pair{"Refused", "Your courier stays: " + why + "."};
        }
        if (acWhat == "relation" && cIsSide)
        {
            const auto cWanted = acTwo == "ally" ? War::Relation::kAlly : acTwo == "war" ? War::Relation::kEnemy : War::Relation::kNeutral;
            std::string answer;
            const bool cIs = aWar.AskFor(aSide, static_cast<uint8_t>(cOther), cWanted, acAccount, answer);
            return std::pair{cIs ? "Envoy" : "Refused", answer.empty() ? cOtherName() + (cIs ? " agree." : " say no.") : answer};
        }
    }
    if constexpr (requires { aWar.PollsOf(aSide); aWar.WorldWarGold(); })
    {
        if (acWhat == "treaty") // "treaty <days> <side,side>"
        {
            std::vector<uint8_t> with;
            std::istringstream list(acTwo);
            for (std::string key; std::getline(list, key, ',');)
            {
                if (const size_t cOne = BattleSide::Find(key); cOne < BattleSide::All().size() && cOne != aSide)
                    with.push_back(static_cast<uint8_t>(cOne));
            }
            return !with.empty() && aWar.ProposeTreaty(aSide, with, std::clamp(cNumber(acOne), 1u, 14u), acAccount, why) ? std::pair{"Council", std::string("Your treaty is put to the vote.")} : std::pair{"Refused", "No vote on a treaty: " + why + "."};
        }
        if (acWhat == "worldwar")
            return aWar.CallWorldWar(aSide, static_cast<uint8_t>(std::clamp(cNumber(acOne), 2u, 3u)), acAccount, why) ? std::pair{"Council", std::string("Every side is called to choose.")} : std::pair{"Refused", "No world war: " + why + "."};
        if (acWhat == "vote")
            return aWar.CastVote(cNumber(acOne), aSide, static_cast<uint8_t>(std::min(cNumber(acTwo), 3u)), acAccount, why) ? std::pair{"Council", std::string("Your vote is in.")} : std::pair{"Refused", "Your vote doesn't count: " + why + "."};
    }
    if constexpr (requires { aWar.ThievesOf(aSide); aWar.HeldOf(aSide); })
    {
        if (acWhat == "thief" && acOne == "buy")
            return aWar.BuyThief(PlaceOf(acTwo), acAccount, why) ? std::pair{"Thieves", std::string("A thief waits for you there now.")} : std::pair{"Refused", "No thief: " + why + "."};
        if (acWhat == "thief" && acOne == "send")
        {
            const size_t cFrom = PlaceOf(acTwo), cTo = PlaceOf(acThree);
            if (cFrom >= kNowhere || cTo >= kNowhere)
                return {"", ""};
            return aWar.SendThieves(aSide, cFrom, cTo, std::clamp(cNumber(acFour), 1u, 3u), acAccount, why) ? std::pair{"Thieves", std::string("Your thieves slip away towards ") + War::NameOf(cTo) + "."} : std::pair{"Refused", "Your thieves stay: " + why + "."};
        }
        if (acWhat == "thief" && acOne == "back")
            return aWar.CallThief(cNumber(acTwo), acAccount, why) ? std::pair{"Thieves", std::string("Your thief turns back.")} : std::pair{"Refused", "The thief goes on: " + why + "."};
        if (acWhat == "prisoner" && cIsSide && acOne == "release")
            return aWar.ReleaseLeader(static_cast<uint8_t>(cOther), acAccount, why) ? std::pair{"Captives", std::string("Their leader goes free.")} : std::pair{"Refused", "They stay: " + why + "."};
        if (acWhat == "prisoner" && acOne == "ransom")
            return aWar.RansomLeader(aSide, acAccount, why) ? std::pair{"Captives", std::string("The ransom is paid. Your leader comes home.")} : std::pair{"Refused", "No ransom: " + why + "."};
    }
    return {"Refused", "Nobody here can do that yet."};
}

// "captives jail|slave|soldiers|free <group> <count>", "market sell <group> <count> <gold>", "market back <offer>", "market buy <offer> <count> <place>"
template <class W> std::string OrderCaptives(W& aWar, uint8_t aSide, const std::string& acAccount, const std::string& acWhat, const std::string& acHow, uint32_t aId, uint32_t aCount, const std::string& acLast)
{
    std::string why;
    if constexpr (kHasMarket<W>)
    {
        using Use = typename W::CaptiveUse;
        if (acWhat == "captives")
        {
            const auto cUse = acHow == "jail" ? std::optional(Use::kJail) : acHow == "slave" ? std::optional(Use::kSlave) : acHow == "soldiers" ? std::optional(Use::kSoldier) : acHow == "free" ? std::optional(Use::kFree) : std::nullopt;
            if (cUse)
                aWar.Judge(aSide, aId, aCount, *cUse, acAccount, 0., why);
        }
        else if (acHow == "sell")
            aWar.Judge(aSide, aId, aCount, Use::kMarket, acAccount, std::strtod(acLast.c_str(), nullptr), why);
        else if (acHow == "back")
            aWar.Withdraw(aSide, aId, why);
        else if (acHow == "buy")
            aWar.BuyCaptives(aSide, aId, aCount, PlaceOf(acLast), acAccount, why);
    }
    else
        why = "nobody there can do that";
    return why;
}

// News of the market for one side
template <class W, class Say> void TellOfCaptives(W& aWar, std::set<uint8_t> aAtTable, const Say& acSay)
{
    if constexpr (kHasMarket<W>)
    {
        aWar.SetAtMarket(std::move(aAtTable));
        for (const auto& tiding : aWar.TakeTidings())
            acSay(tiding.Side, tiding.Tag, tiding.Text);
    }
}
} // namespace

// What waits for the courier on a player's screen, nothing else can be sent that way
constexpr const char* kBoard[] = {"mind", "wait", "march", "rally", "squad", "muster", "order", "reinforce", "support", "defend", "help", "plan", "route", "stance", "gates", "spy", "leader", "army", "meet"};

// coup
template <class W> static void GiveLead(W& aWar, uint8_t aSide, const std::string& acAccount) noexcept
{
    if constexpr (requires { aWar.GiveLead(aSide, acAccount); })
        aWar.GiveLead(aSide, acAccount);
}
template <class W> static bool JailLeader(W& aWar, uint8_t aSide, const std::string& acAccount, std::string& aWhyNot) noexcept
{
    if constexpr (requires { aWar.Depose(aSide, acAccount, aWhyNot); })
        return aWar.Depose(aSide, acAccount, aWhyNot);
    else
        return true;
}
template <class W> static bool IsJailed(W& aWar, uint8_t aSide, const std::string& acAccount) noexcept
{
    if constexpr (requires { aWar.IsDeposed(aSide, acAccount); })
        return aWar.IsDeposed(aSide, acAccount);
    else
        return false;
}
template <class W, class F> static void TakeFreed(W& aWar, const F& acTell) noexcept
{
    if constexpr (requires { aWar.TakeLoose(); })
    {
        for (const auto& loose : aWar.TakeLoose())
            acTell(loose.Side, loose.Account, loose.IsDead);
    }
}

WarSeats::Role WarTable::RoleOf(const std::string& acAccount) const noexcept
{
    const int cSide = SideOf(acAccount);
    return cSide < 0 ? WarSeats::Role::kCommander : m_seats.RoleOf(static_cast<uint8_t>(cSide), acAccount);
}

// The war council: who stands in the biggest places of a side, three to nine of them
std::vector<WarTable::Sits> WarTable::CouncilOf(War& aWar, uint8_t aSide) const noexcept
{
    std::vector<Sits> council;
    const auto cNamed = [&](auto& war) {
        if constexpr (requires { war.OfficersOf(aSide); })
        {
            for (const auto& officer : war.OfficersOf(aSide))
            {
                if (officer.IsCouncil && officer.Home < kNowhere && KeyOf(officer.Home))
                    council.push_back({"c" + std::to_string(officer.Id), officer.Home, officer.Title + " " + officer.Name});
            }
            return true;
        }
        else
            return false;
    };
    if (cNamed(aWar))
        return council;
    std::vector<std::pair<uint32_t, size_t>> held;
    for (size_t place = 0; place < kNowhere; ++place)
    {
        if (KeyOf(place) && Owns(aWar, aSide, place))
            held.emplace_back(aWar.MostMenAt(static_cast<uint8_t>(place)), place);
    }
    std::stable_sort(held.begin(), held.end(), [](const auto& acOne, const auto& acOther) { return acOne.first > acOther.first; });
    const size_t cBig = static_cast<size_t>(std::count_if(held.begin(), held.end(), [](const auto& acOne) { return acOne.first >= 100; }));
    held.resize(std::min(held.size(), std::clamp<size_t>(cBig, 3, 9)));
    for (const auto& [most, place] : held)
        council.push_back({std::string(SideKey(aSide)) + ":" + KeyOf(place), place, "the commander of " + std::string(War::NameOf(place))});
    return council;
}

std::vector<std::string> WarTable::CouncilKeys(War& aWar, uint8_t aSide) const noexcept
{
    std::vector<std::string> keys;
    for (const Sits& one : CouncilOf(aWar, aSide))
        keys.push_back(one.Key);
    return keys;
}

WarSeats::Talk WarTable::AskCommander(War& aWar, uint8_t aSide, const Sits& acWho, const std::string& acAccount, uint32_t aGold, const std::string& acPleas, int aBond) noexcept
{
    WarSeats::Talk talk{};
    if (IsJailed(aWar, aSide, acAccount))
        return talk.Why = "not while you are a prisoner", talk;
    if (aGold && (!m_purse || !m_purse(acAccount, aGold, false)))
        return talk.Why = "you can't pay what you named", talk;
    WarSeats::Plea plea{};
    plea.Gold = aGold;
    std::istringstream list(acPleas);
    for (std::string word; std::getline(list, word, ',');)
    {
        plea.Battles = plea.Battles || word == "battles";
        plea.Losses = plea.Losses || word == "losses";
        plea.Promise = plea.Promise || word == "promise";
    }
    // Whoever fought for their side stands higher than on the day they swore
    const auto it = aWar.GetStandings().find({aSide, acAccount});
    plea.Fought = it != aWar.GetStandings().end() && it->second > 80;
    plea.Day = static_cast<uint32_t>(aWar.GetHours() / 24.);
    const auto cLost = m_lostOn.find(aSide);
    plea.LostLately = cLost != m_lostOn.end() && cLost->second + 1 >= plea.Day;
    plea.Bond = aBond;
    plea.Roll = Dice();
    plea.Talks = Dice();
    talk = m_seats.Sway(aSide, acWho.Key, acAccount, plea);
    if (talk.What == WarSeats::Answer::kWon && aGold && !m_purse(acAccount, aGold, true))
    {
        m_seats.Council[{aSide, acWho.Key}].Leans.clear();
        talk.What = WarSeats::Answer::kNothing;
        talk.Why = "you can't pay what you named";
    }
    // A player who leads hears of it
    if (talk.IsTold && !m_seats.LeaderOf(aSide).empty())
        m_heard.emplace_back(m_seats.LeaderOf(aSide), "The commander of " + std::string(War::NameOf(acWho.Place)) + " says " + acAccount + " asked them to turn against you.");
    Save();
    return talk;
}

static const char* AnswerName(WarSeats::Answer aWhat) noexcept
{
    return aWhat == WarSeats::Answer::kWon ? "won" : aWhat == WarSeats::Answer::kRefused ? "refused" : "nothing";
}

std::string WarTable::Sway(War& aWar, uint32_t aNumber, const std::string& acKey, uint32_t aGold, const std::string& acPleas, int aBond, const std::string& acAccount) noexcept
{
    std::string what = "nothing", why = "I don't answer to you";
    if (const int cSide = SideOf(acAccount); cSide >= 0)
    {
        for (const Sits& one : CouncilOf(aWar, static_cast<uint8_t>(cSide)))
        {
            if (one.Key != acKey)
                continue;
            const auto cTalk = AskCommander(aWar, static_cast<uint8_t>(cSide), one, acAccount, aGold, acPleas, aBond);
            what = AnswerName(cTalk.What);
            why = cTalk.Why;
            break;
        }
    }
    return "swayed\t" + std::to_string(aNumber) + "\t" + acKey + "\t@" + acAccount + "\t" + what + "\t" + why;
}

std::string WarTable::KeepTalk(War& aWar, uint32_t aNumber, const std::string& acKey, int aBond, const std::string& acAccount) noexcept
{
    std::string what = "nothing", why = "I don't answer to you";
    if (const int cSide = SideOf(acAccount); cSide >= 0)
    {
        std::string no;
        const bool cDone = m_seats.Keep(static_cast<uint8_t>(cSide), acKey, acAccount, static_cast<uint32_t>(aWar.GetHours() / 24.), 0.7 + std::clamp(aBond, -100, 100) / 400., Dice(), no);
        what = cDone ? "won" : "refused";
        why = cDone ? "I am your commander, and nobody else's" : no;
        Save();
    }
    return "swayed\t" + std::to_string(aNumber) + "\t" + acKey + "\t@" + acAccount + "\t" + what + "\t" + why;
}

std::vector<std::string> WarTable::CouncilFacts(War& aWar) const noexcept
{
    std::vector<std::string> facts;
    const uint32_t cDay = static_cast<uint32_t>(aWar.GetHours() / 24.);
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        for (const Sits& one : CouncilOf(aWar, side))
        {
            const auto it = m_seats.Council.find({side, one.Key});
            const WarSeats::Backing cBacking = it == m_seats.Council.end() ? WarSeats::Backing{} : it->second;
            std::string tried;
            for (const auto& [account, day] : cBacking.Tried)
            {
                if (day == cDay)
                    tried += (tried.empty() ? "" : ",") + account;
            }
            facts.push_back("commander\t" + one.Key + "\t" + one.Name + "\t" + SideKey(side) + "\tcouncil\t" + (cBacking.Leans.empty() ? "-" : "@" + cBacking.Leans) + "\t" + (tried.empty() ? "-" : tried) + "\t" + (cBacking.Leans.empty() ? "holds with their leader" : "has had enough of the leader") + "\t");
            for (const std::string& account : cBacking.Told)
                facts.push_back("told\t" + one.Key + "\t@" + account);
        }
    }
    for (const auto& [account, side] : m_members)
    {
        if (const auto cRole = m_seats.RoleOf(side, account); cRole != WarSeats::Role::kCommander)
            facts.push_back("commander\t@" + account + "\t" + account + "\t" + SideKey(side) + "\t" + WarSeats::NameOf(cRole) + "\t-\t-\t-\t");
    }
    return facts;
}

// What the screen gets to know about the seats. Plots stay secret: one sees one's own, the leader those they were told of
std::string WarTable::SeatsOf(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept
{
    const auto it = m_seats.Seats.find(aSide);
    const std::string cLeader = m_seats.LeaderOf(aSide);
    std::string seconds, sworn, council;
    if (it != m_seats.Seats.end())
    {
        for (const std::string& account : it->second.Seconds)
            seconds += (seconds.empty() ? "" : ",") + Json(account);
    }
    for (const auto& [account, side] : m_members)
    {
        if (side == aSide)
            sworn += std::string(sworn.empty() ? "" : ",") + "{\"name\":" + Json(account) + ",\"role\":\"" + WarSeats::NameOf(m_seats.RoleOf(side, account)) + "\",\"online\":" + (m_online.contains(account) ? "true" : "false") + "}";
    }
    const bool cLeads = !cLeader.empty() && cLeader == acAccount;
    const uint32_t cDay = static_cast<uint32_t>(aWar.GetHours() / 24.);
    const size_t cHere = PlaceWhere(acAccount);
    const auto cSits = CouncilOf(aWar, aSide);
    for (const Sits& one : cSits)
    {
        const auto found = m_seats.Council.find({aSide, one.Key});
        std::string with, told;
        bool asked = false;
        if (found != m_seats.Council.end())
        {
            const WarSeats::Backing& backing = found->second;
            if (backing.Leans == acAccount || (cLeads && backing.Told.contains(backing.Leans)))
                with = backing.Leans;
            if (cLeads)
            {
                for (const std::string& account : backing.Told)
                    told += (told.empty() ? "" : ", ") + account;
            }
            const auto tried = backing.Tried.find(acAccount);
            asked = tried != backing.Tried.end() && tried->second == cDay;
        }
        council += std::string(council.empty() ? "" : ",") + "{\"at\":" + Json(KeyOf(one.Place)) + ",\"with\":" + Json(with) + ",\"told\":" + Json(told) + ",\"asked\":" + (asked ? "true" : "false") + ",\"here\":" + (cHere == one.Place ? "true" : "false") + "}";
    }
    std::vector<std::string> keys;
    for (const Sits& one : cSits)
        keys.push_back(one.Key);
    std::string played; // sides that a player leads: who one is up against
    for (const auto& [side, seat] : m_seats.Seats)
    {
        if (!seat.Leader.empty() && side < BattleSide::All().size())
            played += (played.empty() ? "" : ",") + Json(SideKey(side)) + ":" + Json(seat.Leader);
    }
    return WaysJson(aWar, aSide, acAccount) + RaidJson(aWar, aSide, acAccount) + OfficersJson(aWar, aSide, acAccount) + "\"played\":{" + played + "},\"seats\":{\"leader\":" + Json(cLeader) + ",\"seconds\":[" + seconds + "]},\"sworn\":[" + sworn + "],\"council\":[" + council + "],\"plot\":{\"with\":" + std::to_string(m_seats.Backers(aSide, acAccount, keys)) + ",\"of\":" + std::to_string(keys.size()) + ",\"can\":" + (m_seats.CanDepose(aSide, acAccount, keys) ? "true" : "false") + "},";
}

std::string WarTable::RaidJson(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept
{
    std::string out;
    const auto cTell = [&](auto& war) {
        if constexpr (requires { war.SlaveGoldADay(aSide); war.SlavePreview(aSide, size_t{}, uint32_t{}); })
        {
            const auto cGold = [](double aValue) { return std::to_string(static_cast<long long>(std::max(0., aValue) + 0.5)); };
            out = "\"slaves\":{\"day\":" + cGold(war.SlaveGoldADay(aSide)) + "},";
            const auto it = m_raidLook.find(acAccount);
            if (it == m_raidLook.end() || it->second.first >= kNowhere || !KeyOf(it->second.first))
                return;
            const auto cOdds = war.SlavePreview(aSide, it->second.first, it->second.second);
            out += "\"raid\":{\"at\":" + Json(KeyOf(it->second.first)) + ",\"why\":" + Json(cOdds.WhyNot) + ",\"from\":" + Json(cOdds.From < kNowhere && KeyOf(cOdds.From) ? KeyOf(cOdds.From) : "") + ",\"men\":" + std::to_string(cOdds.Men) + ",\"slaves\":" + std::to_string(cOdds.Slaves) + ",\"chance\":" + std::to_string(cOdds.Chance) + ",\"guards\":" + std::to_string(cOdds.Guards) + ",\"day\":" + cGold(cOdds.GoldADay) + ",\"minute\":" + cGold(cOdds.GoldAMinute) + "},";
        }
    };
    cTell(aWar);
    return out;
}

std::string WarTable::OfficersJson(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept
{
    std::string out;
    const auto cTell = [&](auto& war) {
        if constexpr (requires { war.OfficersOf(aSide); war.RuleOf(acAccount); })
        {
            const auto cList = [](const auto& acKinds) {
                std::string all;
                for (const auto count : acKinds)
                    all += (all.empty() ? "" : ",") + std::to_string(count);
                return "[" + all + "]";
            };
            std::string rows;
            for (const auto& officer : war.OfficersOf(aSide))
            {
                if (officer.Home >= kNowhere || !KeyOf(officer.Home))
                    continue;
                rows += std::string(rows.empty() ? "" : ",") + "[" + std::to_string(officer.Id) + "," + Json(officer.Name) + "," + Json(KeyOf(officer.Home)) + "," + std::to_string(officer.Men) + "," + (officer.Army ? "1" : "0") + "," + (officer.IsCouncil ? "1" : "0") + "," + std::to_string(officer.Rule.Most) + "," + std::to_string(officer.Rule.Accepts) + "]";
            }
            const auto cRule = war.RuleOf(acAccount);
            out = "\"officers\":[" + rows + "],\"myrule\":{\"most\":" + std::to_string(cRule.Most) + ",\"accepts\":" + std::to_string(cRule.Accepts) + ",\"join\":" + (cRule.Join ? "true" : "false") + ",\"want\":" + cList(cRule.Want);
            if (m_counts)
            {
                const auto cCounts = m_counts(acAccount);
                out += ",\"have\":" + cList(cCounts.first) + ",\"coming\":" + cList(cCounts.second);
            }
            out += "},";
        }
    };
    cTell(aWar);
    return out;
}

// "sway <place> <gold> <pleas>" in person, "keep <place>" in person, "depose", "name <account> 1|0",
// "rule <account or c12> <most> <accepts> <join> <want per kind or ->"
void WarTable::Coup(War& aWar, const std::string& acAccount, const std::vector<std::string>& acWords) noexcept
{
    const auto cWord = [&](size_t aAt) { return aAt < acWords.size() ? acWords[aAt] : std::string{}; };
    const std::string acWhat = cWord(0), acFirst = cWord(1), acSecond = cWord(2), acThird = cWord(3);
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const auto cTell = [&](const std::string& acText) { m_heard.emplace_back(acAccount, acText); };
    const std::string cMen = BattleSide::All()[cSide].cpMen;
    std::string why;
    if (acWhat == "ways") // "ways <from> <to> <men>": only a look, "ways" alone ends it
    {
        if (acFirst.empty())
            m_waysLook.erase(acAccount);
        else
        {
            WaysLook look{PlaceOf(acFirst), PlaceOf(acSecond), static_cast<uint32_t>(std::clamp(std::atoi(acThird.c_str()), 1, 250))};
            look.Army = std::isdigit(static_cast<unsigned char>(acFirst[0])) ? static_cast<uint32_t>(std::strtoul(acFirst.c_str(), nullptr, 10)) : 0u; // "ways <army> <to>": from where that commander is
            m_waysLook[acAccount] = look;
        }
        return;
    }
    if (acWhat == "raidlook") // "raidlook <place> <men>": only a look, "!war raid" sends them
    {
        m_raidLook[acAccount] = {PlaceOf(acFirst), static_cast<uint32_t>(std::clamp(std::atoi(acSecond.c_str()), 1, 50))};
        return;
    }
    if (acWhat == "rule")
    {
        const auto cSet = [&](auto& war) {
            if constexpr (requires { war.OfficersOf(cSide); war.RuleOf(acFirst); })
            {
                // One's own is one's own business, a commander's is for whoever gives the troop orders
                if (acFirst != acAccount)
                {
                    const auto cOurs = war.OfficersOf(cSide);
                    if (m_seats.RoleOf(cSide, acAccount) == WarSeats::Role::kCommander || std::none_of(cOurs.begin(), cOurs.end(), [&](const auto& acOne) { return "c" + std::to_string(acOne.Id) == acFirst; }))
                        return false;
                }
                auto rule = war.RuleOf(acFirst);
                rule.Most = static_cast<uint8_t>(std::clamp(std::atoi(acSecond.c_str()), 5, 50));
                rule.Accepts = static_cast<uint16_t>(std::atoi(acThird.c_str()) & 0x1FF);
                rule.Join = acFirst != acAccount || cWord(4) == "1"; // a commander of their own side always takes men
                std::istringstream list(cWord(5));
                std::string count;
                for (size_t i = 0; i < rule.Want.size(); ++i)
                    rule.Want[i] = static_cast<uint16_t>(std::getline(list, count, ',') ? std::clamp(std::atoi(count.c_str()), 0, 50) : 0);
                return static_cast<bool>(war.SetRule(acFirst, rule));
            }
            else
                return false;
        };
        if (!cSet(aWar))
            cTell("That commander takes no orders from you.");
        return;
    }
    if (acWhat == "name")
    {
        const auto it = m_members.find(acFirst);
        if (it == m_members.end() || it->second != cSide)
            why = "they haven't sworn to your side";
        else if (m_seats.Name(cSide, acAccount, acFirst, acSecond == "1", why))
        {
            Say(cSide, "Court", acFirst + (acSecond == "1" ? " is second in command now." : " is second in command no longer."));
            Save();
            return;
        }
        cTell("No: " + why + ".");
        return;
    }
    if (acWhat == "depose")
    {
        if (IsJailed(aWar, cSide, acAccount))
            why = "you are a prisoner";
        else if (!m_seats.CanDepose(cSide, acAccount, CouncilKeys(aWar, cSide)))
            why = "more than half of the war council has to be with you";
        else
        {
            const std::string cOld = m_seats.LeaderOf(cSide);
            if (JailLeader(aWar, cSide, cOld, why))
            {
                m_seats.Depose(cSide, acAccount);
                GiveLead(aWar, cSide, acAccount);
                Say(cSide, "Court", acAccount + " has had " + (cOld.empty() ? std::string("the old leader") : cOld) + " arrested and leads the " + cMen + " now.");
                Save();
                return;
            }
        }
        cTell("Nobody is arrested: " + why + ".");
        return;
    }
    for (const Sits& one : CouncilOf(aWar, cSide))
    {
        if (one.Place != PlaceOf(acFirst))
            continue;
        if (PlaceWhere(acAccount) != one.Place)
            cTell("Go to " + std::string(War::NameOf(one.Place)) + " and speak with them in person.");
        else if (acWhat == "keep")
        {
            const bool cDone = m_seats.Keep(cSide, one.Key, acAccount, static_cast<uint32_t>(aWar.GetHours() / 24.), 0.7, Dice(), why);
            cTell(cDone ? "The commander of " + std::string(War::NameOf(one.Place)) + " is yours again." : "No: " + why + ".");
            Save();
        }
        else
        {
            const auto cGold = static_cast<uint32_t>(std::clamp(std::atol(acSecond.c_str()), 0l, 100000l));
            const auto cTalk = AskCommander(aWar, cSide, one, acAccount, cGold, acThird, 0);
            cTell("The commander of " + std::string(War::NameOf(one.Place)) + (cTalk.What == WarSeats::Answer::kWon ? " is with you: " : " is not: ") + "\"" + cTalk.Why + ".\"");
        }
        return;
    }
    cTell("Nobody of the war council stands there.");
}

// Once a second: who lost a place today, what the lord hears, who got free, and War knows who leads
void WarTable::WatchSeats(War& aWar) noexcept
{
    const uint32_t cDay = static_cast<uint32_t>(aWar.GetHours() / 24.);
    for (size_t place = 0; place < kNowhere; ++place)
    {
        const auto cHolder = aWar.HolderOf(place);
        if (!cHolder)
            continue;
        const auto [it, isNew] = m_holders.try_emplace(place, *cHolder);
        if (!isNew && it->second != *cHolder)
        {
            m_lostOn[it->second] = cDay;
            it->second = *cHolder;
        }
    }
    for (const auto& [side, seat] : m_seats.Seats)
    {
        GiveLead(aWar, side, seat.Leader);
        if (cDay == m_day)
            continue;
        if (const std::string cKey = m_seats.LordHears(side, Dice()); !cKey.empty())
        {
            Say(side, "Court", "Word of a plot reached the old court, and a commander holds with the lord again.");
            Save();
        }
    }
    m_day = cDay;
    for (const auto& [side, place] : aWar.TakeRescuesSent())
        Say(side, "Thieves", std::string("Your thieves set out by themselves for ") + War::NameOf(place) + ", to get your people out.");
    TakeFreed(aWar, [&](uint8_t aSide, const std::string& acAccount, bool aIsDead) {
        Say(aSide, "Court", (acAccount.empty() ? std::string("The old leader") : acAccount) + (aIsDead ? " is dead." : " is free again."));
    });
}

int WarTable::SideOf(const std::string& acAccount) const noexcept
{
    const auto it = m_members.find(acAccount);
    return it == m_members.end() ? -1 : it->second;
}

void WarTable::Load(const std::filesystem::path& acFile) noexcept
{
    m_file = acFile;
    std::string text;
    if (!WorldFiles::Read(m_file, text))
        return;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        if (m_seats.Load(line, [](const std::string& acKey) { const size_t cSide = BattleSide::Find(acKey); return cSide < BattleSide::All().size() ? static_cast<int>(cSide) : -1; }))
            continue;
        std::istringstream fields(line);
        std::string word, first, second;
        fields >> word >> first >> second;
        if (word == "letter")
        {
            Letter letter{};
            std::string side, to, from, at;
            int is = 0;
            fields >> side >> to >> letter.Ask >> is >> letter.IsUrgent >> letter.IsOver >> from >> at >> letter.ThingNumber >> letter.IfNumber;
            for (std::string* pText : {&letter.Arg, &letter.Text, &letter.Answer, &letter.Why, &letter.Thing, &letter.ThingArg, &letter.If, &letter.IfArg})
                fields >> std::quoted(*pText);
            if (!fields || BattleSide::Find(side) >= BattleSide::All().size() || BattleSide::Find(to) >= BattleSide::All().size() || is < 0 || is > Letter::kKilled)
                continue;
            for (uint32_t number; fields >> number;)
                letter.Riders.push_back(number);
            letter.Id = static_cast<uint32_t>(std::strtoul(first.c_str(), nullptr, 10));
            letter.Account = second;
            letter.Side = static_cast<uint8_t>(BattleSide::Find(side));
            letter.To = static_cast<uint8_t>(BattleSide::Find(to));
            letter.Is = static_cast<Letter::State>(is);
            letter.From = PlaceOf(from);
            letter.At = PlaceOf(at);
            m_letter = std::max(m_letter, letter.Id);
            m_letters.push_back(std::move(letter));
            continue;
        }
        if (word == "debt")
        {
            Debt debt{};
            if (fields >> debt.Gold >> debt.Since && BattleSide::Find(first) < BattleSide::All().size() && BattleSide::Find(second) < BattleSide::All().size())
            {
                debt.Who = static_cast<uint8_t>(BattleSide::Find(first));
                debt.To = static_cast<uint8_t>(BattleSide::Find(second));
                m_debts.push_back(debt);
            }
            continue;
        }
        if (word == "broke" && BattleSide::Find(second) < BattleSide::All().size())
        {
            if (double hour = 0.; fields >> hour)
                m_broke[{first, static_cast<uint8_t>(BattleSide::Find(second))}] = hour;
            continue;
        }
        if (word == "member" && BattleSide::Find(second) < BattleSide::All().size())
            m_members[first] = static_cast<uint8_t>(BattleSide::Find(second));
        else if (word == "stance" && PlaceOf(first) != kNowhere)
            m_stances[PlaceOf(first)] = second;
    }
    for (const auto& [account, side] : m_members) // sworn before there were seats
        m_seats.Swear(side, account);
}

void WarTable::Save() const noexcept
{
    std::string text = "# who is sworn to which side, and what each place was told to do\n";
    for (const auto& [account, side] : m_members)
        text += "member " + account + " " + SideKey(side) + "\n";
    for (const auto& [who, hour] : m_broke)
        text += "broke " + who.first + " " + SideKey(who.second) + " " + std::to_string(hour) + "\n";
    for (const auto& [place, stance] : m_stances)
        text += std::string("stance ") + KeyOf(place) + " " + stance + "\n";
    std::ostringstream more;
    for (const Letter& letter : m_letters)
    {
        const auto cKey = [](size_t aPlace) { return std::string(aPlace < kNowhere && KeyOf(aPlace) ? KeyOf(aPlace) : "-"); };
        more << "letter " << letter.Id << ' ' << letter.Account << ' ' << SideKey(letter.Side) << ' ' << SideKey(letter.To) << ' ' << letter.Ask << ' ' << static_cast<int>(letter.Is) << ' ' << letter.IsUrgent << ' ' << letter.IsOver << ' ' << cKey(letter.From) << ' ' << cKey(letter.At) << ' ' << letter.ThingNumber << ' ' << letter.IfNumber;
        for (const std::string* pText : {&letter.Arg, &letter.Text, &letter.Answer, &letter.Why, &letter.Thing, &letter.ThingArg, &letter.If, &letter.IfArg})
            more << ' ' << std::quoted(*pText);
        for (const uint32_t cNumber : letter.Riders)
            more << ' ' << cNumber;
        more << "\n";
    }
    for (const Debt& debt : m_debts)
        more << "debt " << SideKey(debt.Who) << ' ' << SideKey(debt.To) << ' ' << debt.Gold << ' ' << debt.Since << "\n";
    text += more.str();
    text += m_seats.Save([](uint8_t aSide) { return std::string(SideKey(aSide)); });
    WorldFiles::Write(m_file, text);
}

void WarTable::Say(uint8_t aSide, const std::string& acTag, const std::string& acText) noexcept
{
    m_news.push_front({aSide, acTag, acText});
    if (m_said.size() < 20)
        m_said.push_back(acTag + ": " + acText);
    while (m_news.size() > 80)
        m_news.pop_back();
}

WarTable::Court WarTable::CourtOf(War& aWar, uint8_t aSide) const noexcept
{
    Court court;
    court.Place = kNowhere;
    court.Key = std::string(SideKey(aSide)) + ":leader";
    static const std::pair<const char*, const char*> cCalled[]{{"whiterun", "Balgruuf the Greater"}, {"orcs", "Burguk"}, {"vampires", "Harkon"}};
    court.Name = BattleLeader::All()[aSide].cpName;
    for (const auto& [side, name] : cCalled)
    {
        if (std::string_view(side) == SideKey(aSide))
            court.Name = name;
    }
    if (const std::string& player = m_seats.LeaderOf(aSide); !player.empty())
    {
        court.Is = "player";
        court.Place = PlaceWhere(player);
        court.Key = "@" + player;
        court.Name = player;
        return court;
    }
    const auto cSeat = aWar.LeaderAt(aSide);
    if (cSeat.Is == War::Seat::State::kDead || cSeat.Is == War::Seat::State::kHeld)
    {
        // Somebody takes oaths in their place, at their home
        court.Is = "standin";
        court.Place = aWar.SeatOf(aSide);
        static const std::pair<const char*, const char*> cStandIns[]{{"imperials", "Legate Rikke"}, {"stormcloaks", "Galmar Stone-Fist"}, {"whiterun", "Irileth"}, {"darkelves", "Captain Veleth"}};
        court.Name.clear();
        for (const auto& [side, name] : cStandIns)
        {
            if (std::string_view(side) == SideKey(aSide))
                court.Name = name;
        }
        if (court.Name.empty())
        {
            for (const Sits& one : CouncilOf(aWar, aSide))
            {
                if (court.Name.empty() || one.Place == court.Place)
                    court.Name = one.Name;
            }
        }
        return court;
    }
    // With an army or on the road nobody says where
    if (cSeat.Is == War::Seat::State::kSits)
    {
        court.Is = "sits";
        court.Place = cSeat.Place;
    }
    return court;
}

std::string WarTable::CourtJson(War& aWar, uint8_t aSide) const noexcept
{
    if (aSide >= BattleLeader::kCount || !BattleSide::All()[aSide].Decides)
        return {};
    const Court court = CourtOf(aWar, aSide);
    const char* cpAt = court.Place < kNowhere ? KeyOf(court.Place) : nullptr;
    return ",\"court\":{\"name\":" + Json(court.Name) + ",\"is\":\"" + court.Is + "\"" + (cpAt ? ",\"at\":" + Json(std::string(cpAt)) : std::string{}) + "}";
}

std::vector<std::pair<std::string, std::string>> WarTable::OathFacts(War& aWar) noexcept
{
    std::vector<std::pair<std::string, std::string>> facts;
    for (uint8_t side = 0; side < BattleLeader::kCount && side < BattleSide::All().size(); ++side)
    {
        if (!BattleSide::All()[side].Decides)
            continue;
        const Court court = CourtOf(aWar, side);
        if (court.Name.empty())
            continue;
        const std::string cPlace = court.Place < kNowhere ? std::string(War::NameOf(court.Place)) : std::string("-");
        facts.emplace_back("seat", std::string(SideKey(side)) + "\t" + court.Key + "\t" + court.Name + "\t-\t" + cPlace + "\t" + (std::string_view(court.Is) == "standin" ? "standin" : "leader"));
    }
    for (const auto& [account, side] : m_members)
        facts.emplace_back("sworn", "@" + account + "\t" + SideKey(side));
    for (const auto& [number, line] : m_oaths)
        facts.emplace_back("oathed", std::to_string(number) + line);
    for (auto& [times, line] : m_oathsE)
    {
        facts.emplace_back("oathed", line);
        --times;
    }
    std::erase_if(m_oathsE, [](const auto& acOne) { return acOne.first <= 0; });
    return facts;
}

std::string WarTable::OathBar(War& aWar, const std::string& acAccount, uint8_t aSide) const noexcept
{
    constexpr double kRemembers = 3. * 24.; // game hours
    if (const int cNow = SideOf(acAccount); cNow >= 0)
    {
        if (cNow == aSide)
            return "already";
        return m_seats.LeaderOf(static_cast<uint8_t>(cNow)) == acAccount ? std::string("leads") : std::string("sworn ") + SideKey(static_cast<uint8_t>(cNow));
    }
    if (const auto it = m_broke.find({acAccount, aSide}); it != m_broke.end())
    {
        if (const double cLeft = it->second + kRemembers - aWar.GetHours(); cLeft > 0.)
            return "broke " + std::to_string(static_cast<int>(std::ceil(cLeft / 24.)));
    }
    const auto& standings = aWar.GetStandings();
    if (const auto it = standings.find({aSide, acAccount}); it != standings.end() && it->second <= -50)
        return "enemy";
    return {};
}

void WarTable::Oath(War& aWar, uint32_t aNumber, size_t aSide, const std::string& acBody, const std::string& acAccount, bool aSwears) noexcept
{
    if (aNumber && m_oaths.contains(aNumber))
        return; // asked again: the same answer
    if (aSide >= BattleSide::All().size() || acAccount.empty())
        return;
    const auto cSide = static_cast<uint8_t>(aSide);
    const std::string why = OathBar(aWar, acAccount, cSide);
    const char* cpWhat = !why.empty() ? "refused" : aSwears ? "taken" : "may";
    if (why.empty() && aSwears)
    {
        Join(aWar, acAccount, cSide);
        m_kneels.emplace_back(acAccount, SideKey(cSide));
    }
    const std::string cLine = std::string("\t") + SideKey(cSide) + "\t@" + acAccount + "\t" + cpWhat + "\t" + why + "\t" + acBody;
    if (!aNumber)
        m_oathsE.emplace_back(8, "0" + cLine);
    else
    {
        m_oaths[aNumber] = cLine;
        while (m_oaths.size() > 40)
            m_oaths.erase(m_oaths.begin());
    }
}

void WarTable::Join(War& aWar, const std::string& acAccount, uint8_t aSide) noexcept
{
    if (const int cNow = SideOf(acAccount); cNow >= 0)
    {
        Say(static_cast<uint8_t>(cNow), "Oath", "You serve one side only. Break your oath first.");
        return;
    }
    m_members[acAccount] = aSide;
    m_seats.Swear(aSide, acAccount);
    // Its own people welcome them. Its enemies hold nothing against them but what they do
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (side == aSide)
        {
            const auto it = aWar.GetStandings().find({side, acAccount});
            aWar.SetStanding(side, acAccount, std::max<int8_t>(it == aWar.GetStandings().end() ? int8_t{0} : it->second, 80));
        }
        else if (BattleSide::All()[side].Decides && aWar.GetRelation(aSide, side) == War::Relation::kEnemy)
            aWar.SetStanding(side, acAccount, -60);
    }
    Say(aSide, "Oath", acAccount + " has sworn to " + BattleSide::TheMen(aSide) + ".");
    Save();
}

bool WarTable::Order(War& aWar, const std::string& acAccount, const std::string& acKind, size_t aFrom, size_t aTo, uint32_t aCount, const std::string& acLed, const War::BattlePlan* apPlan, const std::string& acEngines, uint32_t aRally, const std::vector<uint16_t>& acMen) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const std::string cPicked = std::exchange(m_picks, {}); // gone too when this order is refused
    War::Command command{};
    command.What = acKind == "attack" ? War::Command::Kind::kAttack : acKind == "defend" || acKind == "support" ? War::Command::Kind::kDefend : acKind == "patrol" ? War::Command::Kind::kPatrol : acKind == "hold" ? War::Command::Kind::kHold : War::Command::Kind::kReinforce;
    if (aFrom >= kNowhere)
        aFrom = command.What == War::Command::Kind::kPatrol || command.What == War::Command::Kind::kHold ? aTo : BestFrom(aWar, cSide, aTo);
    if (aTo >= kNowhere || aFrom >= kNowhere)
    {
        Say(cSide, "Refused", "Nobody has the men to spare.");
        return false;
    }
    const bool cIsAlly = IsAllied(aWar, cSide, aFrom);
    bool isRecruit = false;
    if (!cIsAlly && !Owns(aWar, cSide, aFrom))
    {
        Say(cSide, "Refused", std::string("The men at ") + War::NameOf(aFrom) + " don't answer to you.");
        return false;
    }
    // Of an ally only those are taken along who stand by or patrol, and nobody while he is attacked there
    if (cIsAlly)
    {
        std::string why = ReserveOf(aWar, aFrom).WhyNot;
        if (command.What == War::Command::Kind::kPatrol || command.What == War::Command::Kind::kHold)
            why = "your allies look after their own places";
        if (!why.empty())
        {
            Say(cSide, "Refused", std::string("Nobody can be recruited at ") + War::NameOf(aFrom) + ": " + why + ".");
            return false;
        }
        // To a place of your own they come for good, anywhere else they march as the ally's
        const bool cIsAttack = command.What == War::Command::Kind::kAttack;
        if (cIsAttack || Owns(aWar, cSide, aTo))
        {
            if (!cIsAttack)
                command.What = War::Command::Kind::kReinforce;
            isRecruit = MarkRecruit(command); // War doesn't take the ally for a player's side then
        }
    }
    command.Side = *aWar.HolderOf(aFrom); // an ally's men march as their own
    // An ally's commanders go on looking after themselves: asking them for men doesn't make their side a player's
    if (command.Side == cSide || (isRecruit && acLed.empty()))
        command.Player = acAccount;
    else if (!acLed.empty())
    {
        Say(cSide, "Refused", acLed + " leads the men of your own places only.");
        return false;
    }
    command.To = acLed; // empty: the commanders who are there
    const auto cPick = [&](auto& aCommand) {
        const std::string& cNames = cPicked;
        if constexpr (requires { aCommand.Officers; })
        {
            std::istringstream list(cNames);
            for (std::string one; std::getline(list, one, ',');)
            {
                if (const auto cId = static_cast<uint32_t>(std::strtoul(one.c_str(), nullptr, 10)))
                    aCommand.Officers.push_back(cId);
            }
        }
    };
    cPick(command);
    command.From = static_cast<uint8_t>(aFrom);
    command.Target = static_cast<uint8_t>(aTo);
    command.Count = static_cast<uint16_t>(std::clamp<uint32_t>(aCount ? aCount : static_cast<uint32_t>(aWar.ReadyAt(aFrom) / 2.), 1, 250));
    if (apPlan)
        command.Plan = *apPlan;
    TakeEngines(command, acEngines);
    command.Rally = aRally;
    for (size_t i = 0; i < acMen.size() && i < command.Men.size(); ++i)
        command.Men[i] = acMen[i];
    std::string why;
    const uint32_t cId = aWar.Issue(command, why);
    if (!cId)
    {
        Say(cSide, "Refused", std::string(War::NameOf(aFrom)) + (aFrom == aTo ? std::string{} : std::string(" to ") + War::NameOf(aTo)) + ": " + why);
        return false;
    }
    m_asked[cId] = acAccount;
    while (m_asked.size() > 200)
        m_asked.erase(m_asked.begin());
    return true;
}

std::string WarTable::WhyNot(War& aWar, uint8_t aSide, uint8_t aAlly, size_t aPlace) const noexcept
{
    constexpr double kSoon = 480.; // seconds until somebody is at their own door
    const auto cHolder = aWar.HolderOf(aPlace);
    if (cHolder && *cHolder != aSide && aWar.GetRelation(aSide, *cHolder) != War::Relation::kAlly)
    {
        const auto cHow = *cHolder == aAlly ? War::Relation::kAlly : aWar.GetRelation(aAlly, *cHolder);
        if (cHow == War::Relation::kAlly)
            return "they won't fight their friends";
        if (cHow == War::Relation::kNeutral && aWar.GetFeelings(aAlly, aSide) < 50.)
            return std::string("they have no quarrel with ") + BattleSide::TheMen(*cHolder);
    }
    for (const War::Army& army : aWar.GetArmies())
    {
        const auto cOwner = army.To < kNowhere && army.To != aPlace ? aWar.HolderOf(army.To) : std::nullopt;
        if (army.Why == War::Purpose::kAttack && army.Is <= War::State::kSiege && cOwner && *cOwner == aAlly && aWar.TimeOf(army) < kSoon)
            return std::string("they are attacked themselves, at ") + War::NameOf(army.To);
    }
    return {};
}

std::string WarTable::LastSent(War& aWar) const noexcept
{
    const auto& issued = aWar.GetIssued();
    const auto it = m_asked.empty() ? issued.end() : issued.find(m_asked.rbegin()->first);
    if (it == issued.end())
        return {};
    const War::Army* const pArmy = it->second.Army ? aWar.Find(it->second.Army) : nullptr;
    const uint32_t cMen = pArmy ? pArmy->Walk.GetAlive() : it->second.Cmd.Count;
    const int cSeconds = pArmy ? static_cast<int>(std::ceil(aWar.TimeOf(*pArmy))) : 0;
    std::string text = std::to_string(cMen) + (cMen == 1 ? " man leaves " : " men leave ") + War::NameOf(it->second.Cmd.From) + " for " + War::NameOf(it->second.Cmd.Target);
    if (cSeconds > 0)
        text += ", there in " + std::to_string(cSeconds / 60) + ":" + (cSeconds % 60 < 10 ? "0" : "") + std::to_string(cSeconds % 60);
    return text + ".";
}

void WarTable::Ask(War& aWar, Player* apPlayer, const std::string& acAccount, const std::string& acWhat, const std::string& acWho, const std::string& acPlace) noexcept
{
    const int cSide = SideOf(acAccount);
    const size_t cPlace = PlaceOf(acPlace);
    std::string text;
    if (cSide < 0)
        text = "You serve no side yet. Close the map and press K to swear to one.";
    else if ((acWhat == "help" || acWhat == "send" || acWhat == "slaves") && RoleOf(acAccount) == WarSeats::Role::kCommander)
        text = "Only your leader and their seconds give that order.";
    else if (acWhat == "slaves")
        text = SlaveWords(aWar, acAccount, acWho, acPlace);
    else if (cPlace != kNowhere)
    {
        std::deque<News> before;
        before.swap(m_news); // what is said from here on is the answer
        if (acWhat == "help")
            CallAllies(aWar, acAccount, cPlace, BattleSide::Find(acWho));
        else if (acWhat == "send")
        {
            const auto cHolder = aWar.HolderOf(cPlace);
            const bool cIsOurs = cHolder && (*cHolder == cSide || aWar.GetRelation(static_cast<uint8_t>(cSide), *cHolder) == War::Relation::kAlly);
            if (Order(aWar, acAccount, cIsOurs ? "reinforce" : "attack", kNowhere, cPlace, 0))
                Say(static_cast<uint8_t>(cSide), "Order", LastSent(aWar));
        }
        for (auto it = m_news.rbegin(); it != m_news.rend(); ++it)
        {
            if (it->Side == cSide)
                text += (text.empty() ? "" : "\n") + it->Text;
        }
        for (News& item : before)
            m_news.push_back(std::move(item));
        while (m_news.size() > 80)
            m_news.pop_back();
    }
    if (text.empty())
        return;
    TellOfMap(apPlayer, text);
}

// What the territory map says to "slaves ask" (what would come of it), or to "slaves <men>" (send them)
std::string WarTable::SlaveWords(War& aWar, const std::string& acAccount, const std::string& acHow, const std::string& acName) noexcept
{
    const auto cPlain = [](const std::string& acText) {
        std::string out;
        for (const char c : acText)
        {
            if (std::isalnum(static_cast<unsigned char>(c)))
                out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return out;
    };
    const std::string cWanted = cPlain(acName);
    size_t place = kNowhere;
    for (size_t i = 0; i < kNowhere && !cWanted.empty() && place == kNowhere; ++i)
    {
        if (const char* cpKey = KeyOf(i); cpKey && (cWanted == cPlain(cpKey) || cWanted == cPlain(War::NameOf(i))))
            place = i;
    }
    if (place == kNowhere)
        return "Nobody knows where that is.";
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    if (acHow != "ask")
    {
        const auto cMen = static_cast<uint32_t>(std::clamp(std::atoi(acHow.c_str()), 0, 100));
        const War::SlaveOdds cOdds = aWar.SlavePreview(cSide, place, cMen);
        std::string why;
        if (!aWar.SendRaid(cSide, place, cMen, acAccount, why))
            return "Nobody goes: " + why + ".";
        return "Order: " + std::to_string(cOdds.Men) + " men set out from " + War::NameOf(cOdds.From) + " to take slaves at " + War::NameOf(place) + ".";
    }
    std::string lines, why;
    for (const uint32_t cMen : {10u, 20u, 40u})
    {
        const War::SlaveOdds cOdds = aWar.SlavePreview(cSide, place, cMen);
        if (!cOdds.WhyNot.empty())
        {
            why = cOdds.WhyNot;
            continue;
        }
        const long cTenths = std::lround(cOdds.GoldAMinute * 10.);
        lines += "\n" + std::to_string(cOdds.Men) + " men: up to " + std::to_string(cOdds.Slaves) + " slaves, " + std::to_string(cOdds.Chance) + "% chance, +" +
                 std::to_string(std::lround(cOdds.GoldADay)) + " gold a day (" + std::to_string(cTenths / 10) + "." + std::to_string(cTenths % 10) + " a minute)";
    }
    if (lines.empty())
        return "Nobody can go: " + why + ".";
    return std::string("Capture slaves at ") + War::NameOf(place) + ":" + lines + "\nYour slaves bring " + std::to_string(std::lround(aWar.SlaveGoldADay(cSide))) + " gold a day now.";
}

void WarTable::TellOfMap(Player* apPlayer, const std::string& acText) noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = ChatMessageType::kSystemMessage;
    chat.PlayerName = "War map";
    chat.ChatMessage = acText.c_str();
    apPlayer->Send(chat);
}

void WarTable::CallAllies(War& aWar, const std::string& acAccount, size_t aPlace, size_t aOnly) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const auto cHolder = aWar.HolderOf(aPlace);
    std::string whom;
    for (uint8_t ally = 0; ally < BattleSide::All().size(); ++ally)
    {
        if (ally != cSide && aWar.GetRelation(cSide, ally) == War::Relation::kAlly && (aOnly >= BattleSide::All().size() || ally == aOnly))
            whom += (whom.empty() ? "" : ",") + std::string(SideKey(ally));
    }
    // An enemy's place is attacked together, any other is defended
    const bool cIsEnemy = cHolder && *cHolder != cSide && aWar.GetRelation(cSide, *cHolder) == War::Relation::kEnemy;
    if (!whom.empty())
        Write(aWar, acAccount, whom, cIsEnemy ? "attack" : "defend", KeyOf(aPlace) ? KeyOf(aPlace) : "", false, {});
    else
        Say(cSide, "Courier", aOnly < BattleSide::All().size() ? BattleSide::TheMen(aOnly, true) + " are not your allies." : std::string("You have no allies."));
}

void WarTable::Courier(War& aWar, const std::string& acAccount, const std::string& acWhat, uint8_t aOther) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const std::string cThem = BattleSide::All()[aOther].cpMen;
    if (aOther == cSide)
        return;
    if (acWhat == "ally" || acWhat == "peace")
        Write(aWar, acAccount, SideKey(aOther), acWhat, {}, false, {});
    else if (acWhat == "gold")
    {
        Say(cSide, "Gold", aWar.Give(cSide, aOther, kGift) ? "500 gold goes to the " + cThem + "." : std::string("Your war chest doesn't hold 500 gold."));
    }
    else if (acWhat == "trade")
        Trade(aWar, cSide, aOther);
}

// Gold for soldiers: they come from the seller's best place to the buyer's that needs them most
void WarTable::Trade(War& aWar, uint8_t aSide, uint8_t aOther) noexcept
{
    const std::string cThem = BattleSide::All()[aOther].cpMen;
    const double cPrice = std::round(kBought * aWar.GetTreasury().PriceOf(aOther)); // what training them cost
    const std::string cAsked = std::to_string(static_cast<long long>(cPrice));
    size_t to = kNowhere;
    double least = 1e30;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = aWar.HolderOf(place);
        if (cHolder && *cHolder == aSide && KeyOf(place) && Men(aWar, place) < least)
            least = Men(aWar, place), to = place;
    }
    const size_t cFrom = to < kNowhere ? BestFrom(aWar, aOther, to, true) : kNowhere;
    if (cFrom >= kNowhere || aWar.ReadyAt(cFrom) < kBought)
        Say(aSide, "Trade", "The " + cThem + " have no soldiers to sell now.");
    else if (!aWar.Give(aSide, aOther, cPrice))
        Say(aSide, "Trade", "They ask " + cAsked + " gold for 20 soldiers. Your war chest is short.");
    else
    {
        War::Command command{};
        command.What = War::Command::Kind::kReinforce;
        command.Side = aOther;
        command.From = static_cast<uint8_t>(cFrom);
        command.Target = static_cast<uint8_t>(to);
        command.Count = kBought;
        std::string why;
        if (aWar.Issue(command, why))
        {
            Say(aSide, "Trade", "20 soldiers of the " + cThem + " set out for " + War::NameOf(to) + ".");
            Say(aOther, "Trade", BattleSide::TheMen(aSide, true) + " paid " + cAsked + " gold for 20 of your soldiers. They march to " + War::NameOf(to) + ".");
        }
        else
        {
            aWar.Give(aOther, aSide, cPrice);
            Say(aSide, "Trade", "They can't send them: " + why);
        }
    }
}

// The leaders deal with each other too: gold to an ally who has run dry, soldiers bought when an army is coming.
// A side that a player is sworn to is left alone, so its war chest isn't spent behind their back.
void WarTable::Leaders(War& aWar) noexcept
{
    const auto cCount = static_cast<uint8_t>(BattleSide::All().size());
    for (uint8_t side = 0; side < cCount; ++side)
    {
        if (!m_seats.LeaderOf(side).empty()) // a player sits there: they deal themselves
            continue;
        const double cGold = aWar.GetTreasury().Of(side).Chest;
        if (cGold < kRich)
            continue;
        const bool cThreatened = std::any_of(aWar.GetArmies().begin(), aWar.GetArmies().end(), [&](const War::Army& acArmy) {
            const auto cOwner = acArmy.To < kNowhere ? aWar.HolderOf(acArmy.To) : std::nullopt;
            return acArmy.Why == War::Purpose::kAttack && acArmy.Is <= War::State::kSiege && cOwner && *cOwner == side;
        });
        for (uint8_t other = 0; other < cCount; ++other)
        {
            if (other == side || aWar.GetRelation(side, other) != War::Relation::kAlly)
                continue;
            if (cThreatened)
            {
                Trade(aWar, side, other);
                break;
            }
            bool holds = false;
            for (size_t place = 0; place < kNowhere && !holds; ++place)
                holds = aWar.HolderOf(place) == std::optional<uint8_t>(other);
            if (holds && aWar.GetTreasury().Of(other).Chest < kDry && aWar.Give(side, other, kGift))
            {
                Say(side, "Gold", std::string("Your leader sends 500 gold to ") + BattleSide::TheMen(other) + ".");
                Say(other, "Gold", BattleSide::TheMen(side, true) + " send you 500 gold.");
                break;
            }
        }
    }
}

void WarTable::Stance(War& aWar, const std::string& acAccount, size_t aPlace, const std::string& acStance) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    if (!Owns(aWar, cSide, aPlace) || (acStance != "hold" && acStance != "recruit" && acStance != "stage" && acStance != "patrol"))
        return;
    const uint8_t cHolder = *aWar.HolderOf(aPlace);
    if (acStance == "recruit")
    {
        aWar.SetPaused(cHolder, static_cast<uint8_t>(aPlace), false);
        m_paused.erase(aPlace);
    }
    if (acStance == "patrol")
    {
        if (!Order(aWar, acAccount, "patrol", aPlace, aPlace, static_cast<uint32_t>(aWar.ReadyAt(aPlace) / 2.)))
            return; // it was said why, the place keeps what it was told before
    }
    else
        Order(aWar, acAccount, "hold", aPlace, aPlace, static_cast<uint32_t>(std::max(1., aWar.ReadyAt(aPlace))));
    // Gather: half of the men of the two closest places come here
    if (acStance == "stage")
    {
        std::vector<std::pair<double, size_t>> closest;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cOwner = aWar.HolderOf(place);
            if (place != aPlace && cOwner && *cOwner == cHolder && KeyOf(place) && aWar.ReadyAt(place) >= 16.)
                closest.emplace_back(Apart(place, aPlace), place);
        }
        std::sort(closest.begin(), closest.end());
        for (size_t i = 0; i < closest.size() && i < 2; ++i)
            Order(aWar, acAccount, "reinforce", closest[i].second, aPlace, static_cast<uint32_t>(aWar.ReadyAt(closest[i].second) / 2.));
    }
    if (acStance == "hold")
        m_stances.erase(aPlace);
    else
        m_stances[aPlace] = acStance;
    Save();
}

namespace
{
constexpr uint32_t kFirstRider = 0xE0000000, kLastRider = 0xEFFFFFFF; // the numbers of the couriers sent from here
constexpr double kPatience = 60.;                                    // seconds a leader has for an answer of his own, then the rules answer
constexpr double kPayBack = 3600.;                                   // seconds of play before lent gold is asked back
constexpr size_t kLetters = 14;                                      // kept for everybody
constexpr const char* kHow[] = {"front", "sides", "wait", "lure"};
constexpr const char* kFirst[] = {"gate", "flags", "archers", "leader"};
constexpr const char* kFallBack[] = {"never", "third", "half"};
constexpr const char* kBirdAsks[] = {"here", "men", "retreat", "plan", "words", "carriage", "free"}; // War::Missive::Ask
constexpr const char* kAsks[] = {"defend", "attack", "send", "train", "mix", "lend", "ally", "peace", "words", "meet"};

template <size_t N>
int Which(const char* const (&acpNames)[N], const std::string& acName, int aElse = 0)
{
    for (size_t i = 0; i < N; ++i)
    {
        if (acName == acpNames[i])
            return static_cast<int>(i);
    }
    return aElse;
}

// What stands after the first words of a line, fit to be kept and shown
std::string Rest(const std::string& acLine, size_t aWords, size_t aMost)
{
    size_t at = 0;
    for (size_t i = 0; i < aWords; ++i)
    {
        at = acLine.find_first_not_of(' ', at);
        at = at == std::string::npos ? at : acLine.find(' ', at);
        if (at == std::string::npos)
            return {};
    }
    std::string text = acLine.substr(std::min(acLine.find_first_not_of(' ', at), acLine.size()));
    for (char& c : text)
    {
        if (static_cast<unsigned char>(c) < 32)
            c = ' ';
    }
    if (text.size() > aMost)
    {
        size_t end = aMost;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) // not in the middle of a letter
            --end;
        text.resize(end);
    }
    return text;
}

size_t ClosestTo(double aX, double aY)
{
    size_t best = kNowhere;
    double least = 1e30;
    for (size_t place = 0; place < kNowhere; ++place)
    {
        const BattleMuster* pPost = BattleMuster::At(place);
        const double cAway = pPost ? std::hypot(pPost->Middle.X - aX, pPost->Middle.Y - aY) : 1e30;
        if (cAway < least)
            least = cAway, best = place;
    }
    return best;
}

// A carriage for captives, and "free me" of a captive player: only since War knows them, as the sixth and seventh
template <class T>
constexpr bool KnowsBird(const T&, size_t aAsk)
{
    if (aAsk == 5)
        return requires { T::Ask::kCarriage; };
    if (aAsk == 6)
        return requires { T::Ask::kRescue; };
    return aAsk < 5;
}
bool IsRescue(const War::Missive& acReport)
{
    return static_cast<size_t>(acReport.What) == 6;
}

// Where a player is held captive
struct Prison
{
    size_t At{kNowhere};
    bool IsMine{};
};
Prison PrisonOf(War& aWar, const std::string& acAccount)
{
    return [&](auto& aAny) -> Prison {
        if constexpr (requires { aAny.HeldAt(acAccount)->Place; aAny.HeldAt(acAccount)->IsMine; })
        {
            if (const auto cHeld = aAny.HeldAt(acAccount))
                return {static_cast<size_t>(cHeld->Place), static_cast<bool>(cHeld->IsMine)};
        }
        return {};
    }(aWar);
}
// Captives a player has around him, tied up and not on a carriage yet
uint32_t BoundBy(War& aWar, const std::string& acAccount)
{
    return [&](auto& aAny) -> uint32_t {
        if constexpr (requires { static_cast<uint32_t>(aAny.BoundBy(acAccount)); })
            return static_cast<uint32_t>(aAny.BoundBy(acAccount));
        else
            return 0;
    }(aWar);
}

// A player by his account, one of their own by where he leads
std::string NameOfSender(const War::Missive& acReport)
{
    const size_t cAt = acReport.Target < kNowhere ? acReport.Target : acReport.Near;
    return !acReport.From.empty() ? acReport.From : std::string("The commander") + (cAt < kNowhere ? std::string(" for ") + War::NameOf(cAt) : std::string{});
}

// Who leads a side, at the start of a sentence: a player by name
std::string Lord(War& aWar, uint8_t aSide)
{
    std::string who = aWar.WhoLeads(aSide);
    if (who.empty())
        who = War::TitleOf(aSide), who[0] = 'T';
    return who;
}

std::string Clock(double aSeconds)
{
    const int cIn = static_cast<int>(std::ceil(std::max(0., aSeconds)));
    return std::to_string(cIn / 60) + ":" + (cIn % 60 < 10 ? "0" : "") + std::to_string(cIn % 60);
}

// screen56. Places by their keys, at most so many
std::vector<uint8_t> PlacesOf(const std::string& acList, char aBetween, size_t aMost)
{
    std::vector<uint8_t> all;
    std::istringstream list(acList);
    std::string item;
    size_t count = 0;
    while (std::getline(list, item, aBetween))
    {
        if (item.size() > 1 && item[0] == '@') // the gate they come in by, right before the end
        {
            if (const int cGate = std::atoi(item.c_str() + 1); cGate >= 0 && cGate <= 0xFF - BattleRoad::kInto && (all.empty() || all.back() < BattleRoad::kInto))
                all.push_back(static_cast<uint8_t>(BattleRoad::kInto + cGate));
        }
        else if (const size_t cPlace = PlaceOf(item); cPlace != kNowhere && count < aMost)
        {
            all.push_back(static_cast<uint8_t>(cPlace));
            ++count;
        }
    }
    return all;
}
// The gate at the end of a road, -1: the usual one
int GateIn(const std::vector<uint8_t>& acPlaces)
{
    return !acPlaces.empty() && acPlaces.back() >= BattleRoad::kInto ? acPlaces.back() - BattleRoad::kInto : -1;
}
std::string KeysOf(const std::vector<uint8_t>& acPlaces)
{
    std::string all;
    for (const uint8_t cPlace : acPlaces)
    {
        if (const char* cpKey = cPlace < BattleRoad::kPlaces ? KeyOf(cPlace) : nullptr) // GateIn tells the gate
            all += (all.empty() ? "" : ",") + Json(std::string(cpKey));
    }
    return "[" + all + "]";
}

constexpr const char* kGoes[] = {"own", "points", "kill", "take"};
constexpr const char* kMercy[] = {"own", "spare", "none"};
constexpr const char* kFolk[] = {"own", "spare", "take", "none"};
std::string MindJson(const War::Mind& acMind)
{
    return std::string("\"goes\":\"") + kGoes[static_cast<size_t>(acMind.Goes) & 3] + "\",\"mercy\":\"" + kMercy[std::min<size_t>(static_cast<size_t>(acMind.Mercy), 2)] + "\",\"folk\":\"" + kFolk[static_cast<size_t>(acMind.People) & 3] + "\",\"heads\":" + std::to_string(static_cast<unsigned>(acMind.Heads));
}
War::Mind MindOf(uint32_t aGoes, uint32_t aMercy, uint32_t aFolk, uint32_t aHeads = 0)
{
    War::Mind mind{};
    mind.Goes = static_cast<War::Mind::First>(std::min(aGoes, 3u));
    mind.Mercy = static_cast<War::Mind::Yield>(std::min(aMercy, 2u));
    mind.People = static_cast<War::Mind::Folk>(std::min(aFolk, 3u));
    mind.Heads = static_cast<War::Mind::Head>(std::min(aHeads, 2u));
    return mind;
}

// "goes:3,camp:6,via:angasmill.nightgateinn,ram:2": what a plan says beyond its words goes into it, the rest comes along
std::string PlanOptions(War::BattlePlan& aPlan, const std::string& acToken)
{
    std::string rest, item;
    std::istringstream list(acToken);
    while (std::getline(list, item, ','))
    {
        const size_t cAt = item.find(':');
        const std::string cKey = item.substr(0, cAt), cValue = cAt == std::string::npos ? std::string{} : item.substr(cAt + 1);
        const auto cNumber = static_cast<uint32_t>(std::clamp(std::atoi(cValue.c_str()), 0, 100));
        if (cKey == "goes")
            aPlan.Minds.Goes = MindOf(cNumber, 0, 0).Goes;
        else if (cKey == "mercy")
            aPlan.Minds.Mercy = MindOf(0, cNumber, 0).Mercy;
        else if (cKey == "folk")
            aPlan.Minds.People = MindOf(0, 0, cNumber).People;
        else if (cKey == "heads")
            aPlan.Minds.Heads = MindOf(0, 0, 0, cNumber).Heads;
        else if (cKey == "camp")
            aPlan.Hours = static_cast<uint8_t>(std::min(cNumber, 12u));
        else if (cKey == "via")
            aPlan.Via = PlacesOf(cValue, '.', War::kMostVia);
        else
            rest += (rest.empty() ? "" : ",") + item;
    }
    return rest;
}
// "... +march", "... +invade" or "... +usual" at the end of a line: what they do about the places on their way. It's taken off the line
bool TakesAtEnd(std::string& aLine, War::BattlePlan::On& aTakes)
{
    using On = War::BattlePlan::On;
    while (!aLine.empty() && std::isspace(static_cast<unsigned char>(aLine.back())))
        aLine.pop_back();
    for (const auto& [cpWord, takes] : {std::pair{" +march", On::kMarch}, std::pair{" +invade", On::kInvade}, std::pair{" +usual", On::kUsual}})
    {
        if (!aLine.ends_with(cpWord))
            continue;
        aLine.erase(aLine.size() - std::strlen(cpWord));
        aTakes = takes;
        return true;
    }
    return false;
}
bool HasOptions(const std::string& acRest)
{
    return acRest.starts_with("+") && acRest.substr(0, acRest.find(' ')).find(':') != std::string::npos;
}

War::BattlePlan PlanOf(const std::string& acHow, const std::string& acFirst, const std::string& acFallBack, std::string aText)
{
    War::BattlePlan plan{};
    plan.Way = static_cast<War::BattlePlan::How>(Which(kHow, acHow));
    plan.Aim = static_cast<War::BattlePlan::First>(Which(kFirst, acFirst));
    plan.Back = static_cast<War::BattlePlan::FallBack>(Which(kFallBack, acFallBack, 1));
    plan.Text = std::move(aText);
    return plan;
}

std::string Json(const War::BattlePlan& acPlan)
{
    return std::string("{\"way\":\"") + kHow[static_cast<size_t>(acPlan.Way) & 3] + "\",\"first\":\"" + kFirst[static_cast<size_t>(acPlan.Aim) & 3] + "\",\"until\":\"" + kFallBack[std::min<size_t>(static_cast<size_t>(acPlan.Back), 2)] + "\"," + MindJson(acPlan.Minds) + ",\"takes\":\"" + (acPlan.Takes == War::BattlePlan::On::kMarch ? "march" : acPlan.Takes == War::BattlePlan::On::kInvade ? "invade" : "") + "\",\"camp\":" + std::to_string(acPlan.Hours) + ",\"via\":" + KeysOf(acPlan.Via) + ",\"gate\":" + std::to_string(GateIn(acPlan.Via)) + "}";
}

// What a side's leader has his places train more of, below 0: as he likes. Only since War can be asked for it
bool CanTrainMore(War& aWar)
{
    return [](auto& aAny) {
        return requires(std::string& aWhy) { aAny.TrainMore(uint8_t{}, int{}, uint32_t{}, aWhy); };
    }(aWar);
}
bool TrainMore(War& aWar, uint8_t aSide, int aKind, uint32_t aCount, std::string& aWhyNot, size_t aAt = kNowhere)
{
    return [&](auto& aAny) -> bool {
        if constexpr (requires { aAny.TrainMore(aSide, aKind, aCount, aWhyNot, aAt); })
            return aAny.TrainMore(aSide, aKind, aCount, aWhyNot, aAt);
        else if constexpr (requires { aAny.TrainMore(aSide, aKind, aCount, aWhyNot); })
            return aAny.TrainMore(aSide, aKind, aCount, aWhyNot);
        else
            return aWhyNot = "their barracks go on as they are", false;
    }(aWar);
}

// Paid for by the leader and not out of the barracks yet
template <class W>
std::string TrainState(W& aWar, uint8_t aSide)
{
    if constexpr (requires { aWar.MoreDue(aSide); })
        return "\"train\":{\"due\":" + std::to_string(aWar.MoreDue(aSide)) + "},";
    else
        return {};
}

// Where a courier of a side sets out for a place: its nearest barracks, or its nearest place when it has none
size_t StableOf(War& aWar, uint8_t aSide, size_t aTo)
{
    size_t best = kNowhere;
    double least = 1e30;
    for (size_t place = 0; place < kNowhere; ++place)
    {
        const BattleMuster* pPost = BattleMuster::At(place);
        if (place == aTo || !pPost || !Owns(aWar, aSide, place))
            continue;
        const double cAway = Apart(place, aTo) + (aWar.BarracksOf(static_cast<size_t>(pPost - BattleMuster::All().data())) ? 0. : 1e9);
        if (cAway < least)
            least = cAway, best = place;
    }
    return best;
}

// A place by its key or by its name, however it's written
size_t PlaceNamed(const std::string& acName)
{
    const auto cPlain = [](const std::string& acText) {
        std::string out;
        for (const char c : acText)
        {
            if (std::isalnum(static_cast<unsigned char>(c)))
                out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return out;
    };
    const std::string cWanted = cPlain(acName);
    for (size_t place = 0; place < kNowhere && !cWanted.empty(); ++place)
    {
        if (const char* cpKey = KeyOf(place); cpKey && (cWanted == cPlain(cpKey) || cWanted == cPlain(War::NameOf(place))))
            return place;
    }
    return kNowhere;
}

// The number of a kind of soldier by its key or by what people call it, -1: none
int KindNamed(const std::string& acName)
{
    static const std::pair<const char*, int> s_names[] = {{"shield", 0}, {"sword", 0}, {"horse", 1}, {"mounted", 1}, {"two", 2}, {"great", 2}, {"bow", 3}, {"arch", 3}, {"mage", 4}, {"elite", 5}, {"heal", 6}, {"special", 7}, {"other", 8}};
    for (const auto& [cpStart, kind] : s_names)
    {
        if (acName.starts_with(cpStart))
            return kind;
    }
    return -1;
}

std::string TextOf(const std::string& acAsk, const std::string& acArg, const std::string& acText)
{
    const size_t cPlace = PlaceOf(acArg);
    const std::string cWhere = cPlace != kNowhere ? War::NameOf(cPlace) : "";
    static const std::map<std::string, std::string> s_kinds{{"shield", "shield-bearers"}, {"sword", "swordsmen"}, {"horse", "archers on horseback"}, {"two", "two-handed fighters"}, {"bow", "archers"}, {"mage", "mages"}, {"elite", "elites"}, {"healer", "healers"}, {"special", "special soldiers"}, {"other", "special soldiers"}};
    std::string out;
    if (acAsk == "defend")
        out = "Defend " + cWhere + " with me.";
    else if (acAsk == "attack")
        out = "Attack " + cWhere + " together with me.";
    else if (acAsk == "send")
        out = "Send men to " + cWhere + ".";
    else if (acAsk == "meet")
        out = "Meet me at the War Table in " + cWhere + ".";
    else if (acAsk == "train")
        out = "Train more soldiers.";
    else if (acAsk == "mix")
        out = "Train more " + (s_kinds.contains(acArg) ? s_kinds.at(acArg) : std::string("of them")) + ".";
    else if (acAsk == "lend")
        out = "Lend me " + acArg + " gold.";
    else if (acAsk == "ally")
        out = "Let us be allies.";
    else if (acAsk == "peace")
        out = "Let there be peace between us.";
    return out + (out.empty() || acText.empty() ? "" : " ") + acText;
}
} // namespace

uint32_t WarTable::NextRider() noexcept
{
    if (m_rider < kFirstRider || m_rider >= kLastRider) // another number after every start, the old ones may still ride
        m_rider = kFirstRider + static_cast<uint32_t>(std::time(nullptr)) % 0x08000000u;
    return ++m_rider;
}

// ---- Letters to other leaders

void WarTable::Write(War& aWar, const std::string& acAccount, const std::string& acTo, const std::string& acAsk, const std::string& acArg, bool aIsUrgent, const std::string& acText) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    if (Which(kAsks, acAsk, -1) < 0 || (acAsk == "words" && acText.empty()))
        return;
    const bool cNeedsPlace = acAsk == "defend" || acAsk == "attack" || acAsk == "send" || acAsk == "meet";
    if (cNeedsPlace && PlaceOf(acArg) == kNowhere)
        return;
    std::istringstream list(acTo);
    std::set<uint8_t> whom;
    for (std::string key; std::getline(list, key, ',');)
    {
        if (const size_t cOther = BattleSide::Find(key); cOther < BattleSide::All().size() && cOther != cSide)
            whom.insert(static_cast<uint8_t>(cOther));
    }
    for (const uint8_t other : whom)
    {
        const std::string cThem = BattleSide::TheMen(other);
        if (std::any_of(m_letters.begin(), m_letters.end(), [&](const Letter& acLetter) { return acLetter.Side == cSide && acLetter.To == other && acLetter.Ask == acAsk && acLetter.Arg == acArg && acLetter.Text == acText && acLetter.Is <= Letter::kReads; }))
        {
            Say(cSide, "Courier", "A courier is on his way to " + cThem + " with that already.");
            continue;
        }
        if (cNeedsPlace && aWar.GetRelation(cSide, other) != War::Relation::kAlly)
        {
            Say(cSide, "Courier", BattleSide::TheMen(other, true) + " are not your allies.");
            continue;
        }
        Letter letter{};
        letter.Id = ++m_letter;
        letter.Account = acAccount;
        letter.Side = cSide;
        letter.To = other;
        letter.Ask = acAsk;
        letter.Arg = acAsk == "lend" ? std::to_string(std::clamp(std::atoi(acArg.c_str()), 100, 5000)) : acArg;
        letter.Text = acText;
        letter.IsUrgent = aIsUrgent;
        Ride(aWar, letter);
        m_letters.push_front(std::move(letter));
    }
    // Everybody keeps their newest
    std::map<std::string, size_t> count;
    std::erase_if(m_letters, [&](const Letter& acLetter) { return ++count[acLetter.Account] > kLetters && acLetter.Is > Letter::kReads; });
    Save();
}

// "ways": the entrances of a place and how one gets to each of them, the best one first. "via" and "gate" go back as they are, "a.b.@3"
std::string WarTable::WaysJson(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept
{
    auto it = m_waysLook.find(acAccount);
    if (it != m_waysLook.end() && it->second.Army)
    {
        it->second.From = aWar.PlaceNearArmy(it->second.Army, it->second.To);
        const War::Army* pArmy = aWar.Find(it->second.Army);
        it->second.Men = pArmy ? std::clamp(pArmy->Walk.GetAlive(), 1u, 250u) : it->second.Men;
    }
    if (it == m_waysLook.end() || it->second.From >= BattleRoad::kPlaces || it->second.To >= BattleRoad::kPlaces || !KeyOf(it->second.From) || !KeyOf(it->second.To))
        return {};
    std::string all;
    for (const War::Approach& way : aWar.WaysTo(aSide, it->second.From, it->second.To, it->second.Men))
    {
        const auto cPart = [](double aValue) { return std::to_string(static_cast<int>(std::clamp(aValue, 0., 1.) * 100. + 0.5)); };
        all += std::string(all.empty() ? "" : ",") + "{\"via\":" + KeysOf(way.Via) + ",\"gate\":" + std::to_string(GateIn(way.Via)) + ",\"in\":" + Json(War::EntranceName(it->second.To, way.Gate)) + ",\"minutes\":" + std::to_string(static_cast<int>(way.Seconds / 60. + 0.5)) + ",\"danger\":" + cPart(way.Danger) + ",\"seen\":" + cPart(way.Seen) + ",\"held\":" + std::to_string(static_cast<int>(way.Held + 0.5)) +
               ",\"usual\":" + (way.IsUsual ? "true" : "false") + ",\"shut\":" + (way.IsShut ? "true" : "false") + ",\"broken\":" + (way.IsBroken ? "true" : "false") + "}";
    }
    return "\"ways\":{" + (it->second.Army ? "\"army\":" + std::to_string(it->second.Army) + "," : std::string()) + "\"from\":" + Json(KeyOf(it->second.From)) + ",\"to\":" + Json(KeyOf(it->second.To)) + ",\"men\":" + std::to_string(it->second.Men) + ",\"list\":[" + all + "]},";
}

void WarTable::Ride(War& aWar, Letter& aLetter) noexcept
{
    aLetter.Riders.clear();
    aLetter.Why.clear();
    aLetter.Answer.clear();
    aLetter.Waits = 0.;
    const std::string cThem = BattleSide::TheMen(aLetter.To);
    const size_t cSeat = aWar.SeatOf(aLetter.To);
    aLetter.At = cSeat;
    aLetter.From = cSeat < kNowhere ? StableOf(aWar, aLetter.Side, cSeat) : kNowhere;
    double seconds = -1.;
    for (int i = 0; m_riders.Send && aLetter.From < kNowhere && i < (aLetter.IsUrgent ? 2 : 1); ++i)
    {
        const uint32_t cNumber = NextRider();
        const double cIn = m_riders.Send(aLetter.Side, aLetter.From, cSeat, cNumber, i > 0);
        if (cIn < 0.)
            break;
        aLetter.Riders.push_back(cNumber);
        seconds = seconds < 0. ? cIn : std::min(seconds, cIn);
    }
    // Without a road he's simply there
    aLetter.Is = aLetter.Riders.empty() ? Letter::kReads : Letter::kRides;
    if (!aLetter.Riders.empty())
        Say(aLetter.Side, "Courier", std::string(aLetter.Riders.size() > 1 ? "Two couriers ride from " : "A courier rides from ") + War::NameOf(aLetter.From) + " to " + cThem + " in " + War::NameOf(cSeat) + ", there in " + Clock(seconds) + ".");
}

// aBy does it for aFor. aDone says what comes of it, or why nothing does
bool WarTable::Do(War& aWar, const std::string& acAccount, uint8_t aBy, uint8_t aFor, const std::string& acThing, const std::string& acArg, uint32_t aNumber, bool aIsAgreed, std::string& aDone) noexcept
{
    const bool cIsOwn = aBy == SideOf(acAccount); // the player's own side has to do something
    if (acThing == "defend" || acThing == "attack" || acThing == "send")
    {
        const size_t cPlace = PlaceNamed(acArg);
        if (cPlace == kNowhere)
            return aDone = "Nobody knows where that is.", false;
        if (aWar.GetRelation(aBy, aFor) != War::Relation::kAlly)
            return aDone = "They are not allies.", false;
        if (std::string why = WhyNot(aWar, aFor, aBy, cPlace); !cIsOwn && !why.empty())
            return aDone = why + ".", false;
        const size_t cFrom = BestFrom(aWar, aBy, cPlace, true);
        if (cFrom >= kNowhere)
            return aDone = "Nobody can be spared.", false;
        // It would be over long before they're there. (Own men go wherever they're sent)
        if (const BattleRoad* pWay = cIsOwn ? nullptr : BattleRoad::Of(cFrom, cPlace); pWay && pWay->GetLength() / std::max(aWar.GetRules().Road.Pace, 1.) > aWar.GetRules().Posts.PartnerWay)
            return aDone = std::string("It's too far. Their closest men are at ") + War::NameOf(cFrom) + ", more than an hour on foot.", false;
        const double cShare = aNumber ? std::clamp(aNumber / 100., 0.05, 0.6) : 0.33; // the number is so many of a hundred
        War::Command command{};
        command.What = acThing == "attack" ? War::Command::Kind::kAttack : acThing == "send" ? War::Command::Kind::kReinforce : War::Command::Kind::kDefend;
        command.Side = aBy;
        command.From = static_cast<uint8_t>(cFrom);
        command.Target = static_cast<uint8_t>(cPlace);
        command.Count = static_cast<uint16_t>(std::clamp(std::ceil(aWar.ReadyAt(cFrom) * cShare), 1., 250.));
        if (cIsOwn)
            command.Player = acAccount;
        else if ((acThing == "attack" || (acThing == "send" && Owns(aWar, aFor, cPlace))) && MarkRecruit(command))
            command.Player = acAccount;
        std::string why;
        const uint32_t cId = aWar.Issue(command, why);
        if (!cId)
            return aDone = why + ".", false;
        m_asked[cId] = acAccount;
        const std::string cSent = LastSent(aWar);
        aDone = cSent.empty() ? std::to_string(command.Count) + " men from " + War::NameOf(cFrom) + "." : cSent;
        return true;
    }
    if (acThing == "meet")
    {
        const size_t cPlace = PlaceNamed(acArg);
        if (cIsOwn || cPlace == kNowhere || !Owns(aWar, aFor, cPlace))
            return aDone = "That city isn't yours.", false;
        if (aWar.GetRelation(aBy, aFor) != War::Relation::kAlly)
            return aDone = "They are not allies.", false;
        const size_t cSeat = aWar.SeatOf(aBy);
        if (!aIsAgreed && cSeat < kNowhere && IsAttacked(aWar, cSeat))
            return aDone = std::string(War::NameOf(cSeat)) + " is under attack, " + War::TitleOf(aBy) + " can't leave now.", false;
        const double cIn = cSeat < kNowhere && cSeat != cPlace && m_riders.Time ? m_riders.Time(aBy, cSeat, cPlace) : -1.;
        std::erase_if(m_guests, [&](const Guest& acGuest) { return acGuest.Side == aBy && acGuest.For == aFor; });
        m_guests.push_back({aBy, aFor, cPlace, cIn < 0. ? 120. : cIn, kMeeting, acAccount});
        aDone = Lord(aWar, aBy) + (aWar.WhoLeads(aBy).empty() ? " rides to " : " comes to ") + War::NameOf(cPlace) + ", there in " + Clock(m_guests.back().Seconds) + ".";
        return true;
    }
    if (acThing == "train" || acThing == "mix")
    {
        const int cKind = KindNamed(acArg);
        const uint32_t cCount = std::clamp<uint32_t>(aNumber ? aNumber : 20, 1, 100);
        if (!TrainMore(aWar, aBy, cKind, cCount, aDone))
            return false;
        aDone = std::to_string(cCount) + " more are trained.";
        return true;
    }
    if (acThing == "lend")
    {
        const double cGold = std::clamp(aNumber ? static_cast<double>(aNumber) : std::atof(acArg.c_str()), 1., 5000.);
        if (!aWar.Give(aBy, aFor, cGold))
            return aDone = "The war chest doesn't hold that much.", false;
        const std::string cSum = std::to_string(static_cast<int>(cGold)) + " gold";
        if (cIsOwn) // that was his price, nobody gives it back
            return aDone = cSum + " went to them.", true;
        m_debts.push_back({aFor, aBy, cGold, 0.});
        aDone = cSum + ", to be paid back.";
        return true;
    }
    if (acThing == "ally" || acThing == "peace")
    {
        const War::Relation cWants = acThing == "ally" ? War::Relation::kAlly : War::Relation::kNeutral;
        const uint8_t cMine = cIsOwn ? aBy : aFor, cOther = cIsOwn ? aFor : aBy; // the player's side asks, whoever has to do it
        if (aWar.GetRelation(cMine, cOther) == cWants)
            return aDone = acThing == "ally" ? "You are allies." : "There is peace.", true;
        if (aIsAgreed) // the leader has made up his mind
        {
            aWar.SetRelation(cMine, cOther, cWants);
            if (cWants == War::Relation::kNeutral)
                aWar.MakeTruce(cMine, cOther);
            return aDone = acThing == "ally" ? "You are allies now." : "There is peace now.", true;
        }
        const auto& reply = aWar.Propose(++m_envoy, cMine, cOther, cWants);
        aDone = reply.Why.empty() ? std::string{} : reply.Why + ".";
        return reply.IsYes;
    }
    return aDone.clear(), false;
}

void WarTable::Answer(War& aWar, Letter& aLetter, const Reply& acReply) noexcept
{
    aLetter.Is = Letter::kAnswered;
    aLetter.Answer = acReply.Answer;
    aLetter.Why = acReply.Words;
    aLetter.Thing = acReply.Thing;
    aLetter.ThingArg = acReply.Arg;
    aLetter.ThingNumber = acReply.Number;
    aLetter.If = acReply.If;
    aLetter.IfArg = acReply.IfArg;
    aLetter.IfNumber = acReply.IfNumber;
    if (aLetter.Answer == "if" && Which(kAsks, aLetter.If, -1) < 0) // nothing anybody could agree to
        aLetter.Answer = "no";
    aLetter.IsOver = aLetter.Answer != "if";
    if (aLetter.Answer == "yes" && !aLetter.Thing.empty() && aLetter.Thing != "-")
    {
        std::string done;
        const bool cIsDone = Do(aWar, aLetter.Account, aLetter.To, aLetter.Side, aLetter.Thing, aLetter.ThingArg, aLetter.ThingNumber, acReply.IsSpoken, done);
        aLetter.Answer = cIsDone ? "yes" : "no";
        aLetter.Why = cIsDone ? aLetter.Why + (aLetter.Why.empty() || done.empty() ? "" : " ") + done : done; // the words were for a yes
    }
    m_heard.push_back({aLetter.Account, BattleSide::TheMen(aLetter.To, true) + (aLetter.Answer == "yes" ? " say yes" : aLetter.Answer == "no" ? " say no" : aLetter.Answer == "if" ? " have a condition" : " have read it") + (aLetter.Why.empty() ? "." : ": " + aLetter.Why) + (aLetter.Answer == "if" ? " Answer them at the War Table (K), under Messages." : "")});
    Say(aLetter.Side, "Courier", m_heard.back().second);
}

// When nobody speaks for the leader
void WarTable::Decide(War& aWar, Letter& aLetter) noexcept
{
    Reply reply{};
    const auto cHow = aWar.GetRelation(aLetter.Side, aLetter.To);
    const double cChest = aWar.GetTreasury().Of(aLetter.To).Chest;
    if (aLetter.Ask == "words")
        reply.Words = "No answer comes with the courier.";
    else if (aLetter.Ask == "lend")
    {
        const double cGold = std::atof(aLetter.Arg.c_str());
        reply.Thing = "lend", reply.Arg = aLetter.Arg;
        if (cHow == War::Relation::kEnemy)
            reply.Answer = "no", reply.Words = "They lend nothing to an enemy.";
        else if (std::any_of(m_debts.begin(), m_debts.end(), [&](const Debt& acDebt) { return acDebt.Who == aLetter.Side && acDebt.To == aLetter.To; }))
            reply.Answer = "no", reply.Words = "You still owe them.";
        else if (cGold > cChest / 4.)
            reply.Answer = "no", reply.Words = "Their own war chest holds too little.";
        else if (cHow != War::Relation::kAlly)
            reply.Answer = "if", reply.If = "ally", reply.Words = "They lend to allies only. Become one of them and it's yours.";
        else
            reply.Answer = "yes";
    }
    else
        reply.Answer = "yes", reply.Thing = aLetter.Ask, reply.Arg = aLetter.Arg; // what stands against it is found when it's done
    Answer(aWar, aLetter, reply);
}

void WarTable::Settle(War& aWar, const std::string& acAccount, uint32_t aId, const std::string& acWhat) noexcept
{
    const auto it = std::find_if(m_letters.begin(), m_letters.end(), [&](const Letter& acLetter) { return acLetter.Id == aId && acLetter.Account == acAccount; });
    if (it == m_letters.end())
        return;
    if (acWhat == "again" && it->Is == Letter::kKilled)
        Ride(aWar, *it);
    else if (it->Is == Letter::kAnswered && it->Answer == "if" && !it->IsOver)
    {
        if (acWhat == "decline")
            it->IsOver = true, it->Answer = "no", it->Why = "You refused: " + it->Why;
        else if (acWhat == "accept")
        {
            std::string mine, theirs;
            const bool cIsPact = it->Thing == "ally" || it->Thing == "peace"; // that comes first, or his men may not go there
            const auto cTheirs = [&]() { return it->Thing.empty() || Do(aWar, acAccount, it->To, it->Side, it->Thing, it->ThingArg, it->ThingNumber, true, theirs); };
            const auto cHow = aWar.GetRelation(it->Side, it->To);
            if (cIsPact)
                cTheirs();
            if (!Do(aWar, acAccount, it->Side, it->To, it->If, it->IfArg, it->IfNumber, cIsPact || it->If == "ally" || it->If == "peace", mine))
            {
                if (cIsPact)
                    aWar.SetRelation(it->Side, it->To, cHow);
                Say(it->Side, "Courier", "You can't do your part: " + mine);
            }
            else
            {
                const bool cIsDone = cIsPact || cTheirs();
                it->IsOver = true;
                it->Answer = cIsDone ? "yes" : "no";
                it->Why = "You agreed. " + theirs;
            }
        }
    }
    Save();
}

void WarTable::WatchLetters(War& aWar, const std::vector<Player*>& acPlayers) noexcept
{
    bool changed = false;
    for (Letter& letter : m_letters)
    {
        if (letter.Is == Letter::kRides)
        {
            bool isThere = false, rides = false;
            Riders::Where last{};
            for (const uint32_t cNumber : letter.Riders)
            {
                const Riders::Where cWhere = m_riders.Look ? m_riders.Look(cNumber) : Riders::Where{};
                isThere = isThere || cWhere.Is == 1;
                rides = rides || cWhere.Is == 0;
                if (cWhere.Is == 2)
                    last = cWhere;
            }
            if (!isThere && rides)
                continue;
            changed = true;
            if (isThere)
                letter.Is = Letter::kReads, letter.Waits = 0.;
            else
            {
                letter.Is = Letter::kKilled;
                const std::string cNear = last.Place < kNowhere ? std::string(" near ") + War::NameOf(last.Place) : std::string{};
                letter.Why = last.Killer < BattleSide::All().size() ? BattleSide::TheMen(last.Killer, true) + " caught him" + cNear + "." : "He was killed" + (cNear.empty() ? std::string(" on the road") : cNear) + ".";
                m_heard.push_back({letter.Account, std::string("Your courier to ") + BattleSide::TheMen(letter.To) + " is dead. " + letter.Why});
                Say(letter.Side, "Courier", m_heard.back().second);
            }
            for (const uint32_t cNumber : letter.Riders)
            {
                if (m_riders.Forget)
                    m_riders.Forget(cNumber);
            }
            letter.Riders.clear();
        }
        if (letter.Is == Letter::kReads)
        {
            letter.Waits += 1.;
            if (!m_isSpokenFor || letter.Waits > kPatience)
                Decide(aWar, letter), changed = true;
        }
    }
    // Whoever has it pays his debts
    for (Debt& debt : m_debts)
    {
        debt.Since += 1.;
        if (debt.Since < kPayBack || aWar.GetTreasury().Of(debt.Who).Chest < debt.Gold * 1.5 || !aWar.Give(debt.Who, debt.To, debt.Gold))
            continue;
        const std::string cGold = std::to_string(static_cast<int>(debt.Gold));
        Say(debt.Who, "Gold", cGold + " gold goes back to " + BattleSide::TheMen(debt.To) + ".");
        Say(debt.To, "Gold", BattleSide::TheMen(debt.Who, true) + " pay back " + cGold + " gold.");
        debt.Gold = 0.;
        changed = true;
    }
    std::erase_if(m_debts, [](const Debt& acDebt) { return acDebt.Gold <= 0.; });
    // In their chat too, the table may be shut
    for (const auto& [account, text] : m_heard)
    {
        for (Player* pPlayer : acPlayers)
        {
            if (Account(*pPlayer) == account)
                TellOfMap(pPlayer, text);
        }
    }
    m_heard.clear();
    for (const auto& [account, side] : m_kneels)
    {
        for (Player* pPlayer : acPlayers)
        {
            if (Account(*pPlayer) != account)
                continue;
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = ChatMessageType::kSystemMessage;
            chat.PlayerName = "War oath";
            chat.ChatMessage = ("taken " + side).c_str();
            pPlayer->Send(chat);
        }
    }
    m_kneels.clear();
    if (changed)
        Save();
}

// For whoever speaks for the leaders, a line for every letter that waits for an answer. Fields with a tab between them:
// id, @login, player's side, leader's side, seat, ally|neutral|enemy, what is asked or -, place, kind or gold or -, men, gold, attacker or -, text
std::vector<std::string> WarTable::OpenLetters(War& aWar) noexcept
{
    m_isSpokenFor = true;
    std::vector<std::string> out;
    for (const Letter& letter : m_letters)
    {
        if (letter.Is != Letter::kReads)
            continue;
        const auto cHow = aWar.GetRelation(letter.Side, letter.To);
        double men = 0.;
        for (size_t place = 0; place < kNowhere; ++place)
            men += Owns(aWar, letter.To, place) ? Men(aWar, place) : 0;
        std::string attacker = "-";
        for (const War::Army& army : aWar.GetArmies())
        {
            if (army.Why == War::Purpose::kAttack && army.Is <= War::State::kSiege && army.To < kNowhere && Owns(aWar, letter.To, army.To))
                attacker = SideKey(army.Side);
        }
        const char* cpSeat = letter.At < kNowhere ? KeyOf(letter.At) : nullptr;
        out.push_back(std::to_string(letter.Id) + "\t@" + letter.Account + "\t" + SideKey(letter.Side) + "\t" + SideKey(letter.To) + "\t" + (cpSeat ? cpSeat : "-") + "\t" +
                      (cHow == War::Relation::kAlly ? "ally" : cHow == War::Relation::kEnemy ? "enemy" : "neutral") + "\t" + (letter.Ask == "words" ? "-" : letter.Ask) + "\t" + (letter.Arg.empty() ? "-" : letter.Arg) + "\t" +
                      std::to_string(static_cast<int>(men)) + "\t" + std::to_string(static_cast<int>(aWar.GetTreasury().Of(letter.To).Chest)) + "\t" + attacker + "\t" + letter.Text);
    }
    return out;
}

// And what they say: id, yes|no|if, thing or -, place or kind or -, number or 0, condition or -, its place or kind or -, its number or 0, words
void WarTable::HearReply(War& aWar, const std::vector<std::string>& acFields) noexcept
{
    if (acFields.size() < 9)
        return;
    const auto cId = static_cast<uint32_t>(std::strtoul(acFields[0].c_str(), nullptr, 10));
    const auto it = std::find_if(m_letters.begin(), m_letters.end(), [&](const Letter& acLetter) { return acLetter.Id == cId && acLetter.Is == Letter::kReads; });
    if (it == m_letters.end() || (acFields[1] != "yes" && acFields[1] != "no" && acFields[1] != "if")) // they say it more than once
        return;
    const auto cNumber = [&](size_t aAt) { return static_cast<uint32_t>(std::clamp(std::strtol(acFields[aAt].c_str(), nullptr, 10), 0l, 5000l)); };
    const auto cWord = [&](size_t aAt) { return acFields[aAt] == "-" ? std::string{} : acFields[aAt]; };
    Reply reply{acFields[1], cWord(2), cWord(3), cNumber(4), cWord(5), cWord(6), cNumber(7), Rest(acFields[8], 0, 240), true};
    // A leader who says yes to what was asked doesn't have to say it all again
    if (reply.Thing.empty() && it->Ask != "words" && reply.Answer != "no")
        reply.Thing = it->Ask, reply.Arg = it->Arg;
    if (!reply.Thing.empty() && reply.Thing == it->Ask && reply.Arg.empty())
        reply.Arg = it->Arg;
    Answer(aWar, *it, reply);
    Save();
}

std::string WarTable::LettersOf(War& aWar, const std::string& acAccount) const noexcept
{
    std::string out;
    for (const Letter& letter : m_letters)
    {
        if (letter.Account != acAccount || !SideKey(letter.To)[0])
            continue;
        const char* cpFrom = letter.From < kNowhere ? KeyOf(letter.From) : nullptr;
        const char* cpAt = letter.At < kNowhere ? KeyOf(letter.At) : nullptr;
        out += std::string(out.empty() ? "" : ",") + "{\"id\":" + std::to_string(letter.Id) + ",\"to\":" + Json(SideKey(letter.To)) + ",\"text\":" + Json(TextOf(letter.Ask, letter.Arg, letter.Text)) + ",\"state\":\"" +
               (letter.Is == Letter::kRides ? "riding" : letter.Is == Letter::kReads ? "reads" : letter.Is == Letter::kKilled ? "killed" : "answered") + "\",\"answer\":" + Json(letter.Answer) + ",\"why\":" + Json(letter.Why) + ",\"over\":" + (letter.IsOver ? "true" : "false");
        if (cpFrom)
            out += ",\"from\":" + Json(cpFrom);
        if (cpAt)
            out += ",\"at\":" + Json(cpAt);
        if (letter.Is == Letter::kRides && m_riders.Look)
        {
            Riders::Where first{2, 0., 0., 1e30};
            for (const uint32_t cNumber : letter.Riders)
            {
                if (const auto cWhere = m_riders.Look(cNumber); cWhere.Is == 0 && cWhere.Seconds < first.Seconds)
                    first = cWhere;
            }
            if (first.Is == 0)
                out += ",\"left\":" + std::to_string(static_cast<long>(first.Seconds)) + ",\"x\":" + std::to_string(static_cast<long>(first.X)) + ",\"y\":" + std::to_string(static_cast<long>(first.Y));
        }
        out += "}";
    }
    return out;
}

// ---- Attacks and their plans

void WarTable::Plans(War& aWar, const std::string& acAccount, const std::string& acWhole) noexcept
{
    std::string acLine = acWhole;
    War::BattlePlan::On takes{};
    const bool cHasTakes = TakesAtEnd(acLine, takes);
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    std::istringstream line(acLine);
    std::string plan, what, first;
    line >> plan >> what >> first;
    if (what == "new")
    {
        std::string to, count, led, how, start, back;
        line >> to >> count >> led >> how >> start >> back;
        const std::string cRest = Rest(acLine, 9, 200);
        const bool cHasMore = HasOptions(cRest);
        War::BattlePlan cPlan = PlanOf(how, start, back, cHasMore ? Rest(acLine, 10, 200) : cRest);
        const std::string engines = cHasMore ? PlanOptions(cPlan, cRest.substr(1, cRest.find(' ') - 1)) : std::string{};
        cPlan.Takes = takes;
        Order(aWar, acAccount, "attack", PlaceOf(first), PlaceOf(to), static_cast<uint32_t>(std::clamp(std::atoi(count.c_str()), 0, 250)), led == "-" ? std::string{} : led, &cPlan, engines);
        return;
    }
    const auto cArmy = static_cast<uint32_t>(std::strtoul(first.c_str(), nullptr, 10));
    const auto cAttacks = aWar.PlansOf(cSide);
    const auto it = std::find_if(cAttacks.begin(), cAttacks.end(), [&](const War::Attack& acAttack) { return acAttack.Army == cArmy; });
    if (it == cAttacks.end())
        return;
    Sent sent{};
    if (what == "change")
    {
        std::string to, how, start, back;
        line >> to >> how >> start >> back;
        if (const size_t cTo = PlaceOf(to); cTo != kNowhere && cTo != it->Target)
            sent.Target = static_cast<uint8_t>(cTo);
        const std::string cRest = Rest(acLine, 7, 200);
        const bool cHasMore = HasOptions(cRest);
        sent.Plan = PlanOf(how, start, back, cHasMore ? Rest(acLine, 8, 200) : cRest);
        if (!cHasTakes || takes != War::BattlePlan::On::kMarch)
            sent.Plan.Via = it->Plan.Via; // the drawn way stays unless a new one is told, or to go straight there
        sent.Plan.Takes = cHasTakes ? takes : it->Plan.Takes;
        if (cHasMore)
            PlanOptions(sent.Plan, cRest.substr(1, cRest.find(' ') - 1));
    }
    else if (what == "back")
        sent.IsHome = true;
    else if (what == "again" && m_sent.contains(cArmy))
        sent = m_sent[cArmy];
    else
        return;
    std::string why;
    // A part the soldiers can't do yet is done their usual way, so that the rest of the new orders still reaches them
    if (!War::Knows(sent.Plan.Way))
        sent.Plan.Way = War::BattlePlan{}.Way;
    if (!War::Knows(sent.Plan.Aim))
        sent.Plan.Aim = War::BattlePlan{}.Aim;
    if (!War::Knows(sent.Plan.Back))
        sent.Plan.Back = War::BattlePlan{}.Back;
    sent.Order = sent.IsHome ? aWar.CallHome(cArmy, acAccount, why) : aWar.ChangePlan(cArmy, sent.Target, sent.Plan, acAccount, why);
    if (!sent.Order)
    {
        Say(cSide, "Refused", std::string("New orders for the men on ") + War::NameOf(it->Target) + ": " + why + ".");
        return;
    }
    m_asked[sent.Order] = acAccount;
    m_sent[cArmy] = sent;
}

// screen56. "rally spots <place>", "rally new <place> <x> <y> <from> <men> <leader or ->", "rally add <id> <from> <men> <leader>",
// "rally ally <id> <side>", "rally start <id>", "rally end <id>"
void WarTable::Rallying(War& aWar, const std::string& acAccount, const std::vector<std::string>& acWords) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const auto cWord = [&](size_t aAt) { return aAt < acWords.size() && acWords[aAt] != "-" ? acWords[aAt] : std::string{}; };
    const auto cNumber = [&](size_t aAt) { return static_cast<uint32_t>(std::min(std::strtoul(cWord(aAt).c_str(), nullptr, 10), 1000000000ul)); };
    const std::string cWhat = cWord(1);
    std::string why;
    if (cWhat == "spots")
    {
        if (const size_t cPlace = PlaceOf(cWord(2)); cPlace != kNowhere)
            m_spotsFor[acAccount] = cPlace;
        return;
    }
    if (cWhat == "new")
    {
        const size_t cTo = PlaceOf(cWord(2)), cFrom = PlaceOf(cWord(5));
        if (cTo == kNowhere || cFrom == kNowhere)
            return;
        const auto cSpots = aWar.RallySpotsOf(cTo);
        const double x = std::atof(cWord(3).c_str()), y = std::atof(cWord(4).c_str());
        const auto it = std::min_element(cSpots.begin(), cSpots.end(), [&](const auto& acOne, const auto& acOther) { return std::hypot(acOne.X - x, acOne.Y - y) < std::hypot(acOther.X - x, acOther.Y - y); });
        if (it == cSpots.end())
        {
            Say(cSide, "Refused", std::string("There is no place to meet outside ") + War::NameOf(cTo) + ".");
            return;
        }
        const uint32_t cRally = aWar.GatherAt(cSide, cTo, *it, acAccount, why);
        if (!cRally)
            Say(cSide, "Refused", std::string("Nobody gathers outside ") + War::NameOf(cTo) + ": " + why + ".");
        else if (m_picks = cWord(8); !Order(aWar, acAccount, "attack", cFrom, cTo, cNumber(6), cWord(7), nullptr, {}, cRally))
            aWar.EndRally(cRally, acAccount, why);
        return;
    }
    const uint32_t cRally = cNumber(2);
    const auto cAll = aWar.RalliesOf(cSide);
    const auto it = std::find_if(cAll.begin(), cAll.end(), [&](const War::Rally& acOne) { return acOne.Id == cRally && acOne.Side == cSide; });
    if (it == cAll.end())
    {
        Say(cSide, "Refused", "That gathering is over.");
        return;
    }
    if (cWhat == "add")
    {
        if (const size_t cFrom = PlaceOf(cWord(3)); cFrom != kNowhere)
        {
            m_picks = cWord(6);
            Order(aWar, acAccount, "attack", cFrom, it->Target, cNumber(4), cWord(5), nullptr, {}, cRally);
        }
    }
    else if (cWhat == "ally")
    {
        if (const size_t cAlly = BattleSide::Find(cWord(3)); cAlly < BattleSide::All().size() && aWar.GetRelation(cSide, static_cast<uint8_t>(cAlly)) == War::Relation::kAlly)
        {
            std::string answer;
            const bool cComes = aWar.CallAlly(cRally, static_cast<uint8_t>(cAlly), 40, answer);
            if (!answer.empty())
                Say(cSide, cComes ? "Courier" : "Refused", answer);
        }
    }
    else if (cWhat == "start")
    {
        if (const uint32_t cOrder = aWar.StartAssault(cRally, acAccount, why))
            m_asked[cOrder] = acAccount;
        else
            Say(cSide, "Refused", std::string("The assault on ") + War::NameOf(it->Target) + " waits: " + why + ".");
    }
    else if (cWhat == "end" && !aWar.EndRally(cRally, acAccount, why))
        Say(cSide, "Refused", "They stay where they are: " + why + ".");
}

// "whiterun.riverwood.@3": places, and the towers at the lookout places of these numbers
static std::vector<War::WorkSpot> SpotsOf(const std::string& acText) noexcept
{
    std::vector<War::WorkSpot> spots;
    std::istringstream list(acText);
    for (std::string item; std::getline(list, item, '.') && spots.size() < 40;)
    {
        if (item.starts_with('@'))
            spots.push_back({0xFF, static_cast<uint8_t>(std::min(std::strtoul(item.c_str() + 1, nullptr, 10), 254ul))});
        else if (const size_t cPlace = PlaceOf(item); cPlace != kNowhere)
            spots.push_back({static_cast<uint8_t>(cPlace)});
    }
    return spots;
}

// Where a commander waits, or is on the way to: a meeting point, or a spot of his own
static std::string MeetJson(const War& acWar, const War::Army& acArmy)
{
    const War::WorkSpot& spot = acArmy.Works.front();
    const War::Meeting* pMeeting = acWar.MeetingAt(spot);
    const Hideout* pCave = pMeeting ? Hideout::Get(pMeeting->Cave) : nullptr;
    const auto cAt = pCave ? std::optional(std::pair<double, double>(pCave->X, pCave->Y)) : acWar.SpotOf(spot);
    return ",\"meet\":" + std::to_string(spot.Meet) + (cAt ? ",\"goes\":[" + std::to_string(static_cast<long>(cAt->first)) + "," + std::to_string(static_cast<long>(cAt->second)) + "]" : std::string());
}

// "squad move <id> <x> <y>", "squad spots <place>", "squad back <id>", "squad new <place> <count of each kind> <job>", the job being "patrol",
// "wait <x> <y>", "check <x> <y>", "join <army>", "attack <place>" or "move <place>"
void WarTable::Squads(War& aWar, const std::string& acAccount, const std::vector<std::string>& acWords) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const auto cWord = [&](size_t aAt) { return aAt < acWords.size() ? acWords[aAt] : std::string{}; };
    const auto cNumber = [&](size_t aAt) { return static_cast<uint32_t>(std::min(std::strtoul(cWord(aAt).c_str(), nullptr, 10), 1000000000ul)); };
    const std::string cWhat = cWord(1);
    std::string why;
    if (cWhat == "spots")
    {
        if (const size_t cPlace = PlaceOf(cWord(2)); cPlace != kNowhere)
            m_checksFor[acAccount] = cPlace;
        return;
    }
    if (cWhat == "back" || cWhat == "garrison")
    {
        const auto cAll = aWar.SquadsOf(cSide);
        if (std::any_of(cAll.begin(), cAll.end(), [&](const War::Squad& acOne) { return acOne.Id == cNumber(2) && acOne.Side == cSide; }) && !aWar.EndSquad(cNumber(2), acAccount, why))
            Say(cSide, "Refused", "They stay out: " + why + ".");
        return;
    }
    if (cWhat == "join") // "squad join <group> <army|me>": they walk over to a commander, or to whoever says it
    {
        const auto cAll = aWar.SquadsOf(cSide);
        if (std::none_of(cAll.begin(), cAll.end(), [&](const War::Squad& acOne) { return acOne.Id == cNumber(2) && acOne.Side == cSide; }))
            return;
        if (!aWar.JoinUp(cNumber(2), cWord(3) == "me" ? 0u : cNumber(3), acAccount, why))
            Say(cSide, "Refused", "They stay where they are: " + why + ".");
        return;
    }
    if (cWhat == "post") // "squad post <id> guard|patrol <x> <y> [<x> <y>]": anywhere on the map, one of them takes the lead
    {
        const auto cAll = aWar.SquadsOf(cSide);
        War::Stand stand{cWord(3) == "patrol" ? War::Stand::Kind::kPatrol : War::Stand::Kind::kGuard, std::atof(cWord(4).c_str()), std::atof(cWord(5).c_str()), std::atof(cWord(6).c_str()), std::atof(cWord(7).c_str())};
        if (std::any_of(cAll.begin(), cAll.end(), [&](const War::Squad& acOne) { return acOne.Id == cNumber(2) && acOne.Side == cSide; }) && !aWar.LeadSquad(cNumber(2), stand))
            Say(cSide, "Refused", "They stay where they are: they haven't set out yet, or are on the way home.");
        return;
    }
    if (cWhat == "round") // "squad round <id> loop|back <x> <y> <x> <y> ..": a patrol along all of these, one of them takes the lead
    {
        std::vector<double> at;
        for (size_t i = 4; !cWord(i).empty() && at.size() < 2 * War::kMostRound; ++i)
            at.push_back(std::atof(cWord(i).c_str()));
        const auto cAll = aWar.SquadsOf(cSide);
        if (at.size() < 4 || std::none_of(cAll.begin(), cAll.end(), [&](const War::Squad& acOne) { return acOne.Id == cNumber(2) && acOne.Side == cSide; }))
            return;
        std::string line = "patrol";
        for (size_t i = 0; i + 1 < at.size(); i += 2)
            line += " " + std::to_string(std::lround(at[i])) + " " + std::to_string(std::lround(at[i + 1]));
        line += cWord(3) == "loop" ? " loop" : " back";
        if (!aWar.LeadSquad(cNumber(2), War::Stand{War::Stand::Kind::kPatrol, at[0], at[1], at[2], at[3]}, line))
            Say(cSide, "Refused", "They stay where they are: they haven't set out yet, or are on the way home.");
        return;
    }
    if (cWhat == "check") // "squad check <id> <x> <y>": they put up a checkpoint on the road of yours closest to there
    {
        const auto cAll = aWar.SquadsOf(cSide);
        const auto it = std::find_if(cAll.begin(), cAll.end(), [&](const War::Squad& acOne) { return acOne.Id == cNumber(2) && acOne.Side == cSide; });
        if (it == cAll.end())
            return;
        const double cX = std::atof(cWord(3).c_str()), cY = std::atof(cWord(4).c_str());
        std::optional<War::CheckSpot> best;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (!Owns(aWar, cSide, place))
                continue;
            for (const auto& spot : aWar.CheckSpotsOf(place))
            {
                if (!best || std::hypot(spot.X - cX, spot.Y - cY) < std::hypot(best->X - cX, best->Y - cY))
                    best = spot;
            }
        }
        if (!best)
        {
            Say(cSide, "Refused", "There is no road of yours to hold.");
            return;
        }
        War::SquadOrder order{};
        order.Does = War::Duty::kCheckpoint, order.Place = best->Place, order.Past = best->Past, order.X = best->X, order.Y = best->Y;
        if (!aWar.ChangeSquad(it->Id, order, acAccount, why))
            Say(cSide, "Refused", "They stay where they are: " + why + ".");
        return;
    }
    if (cWhat == "move" || cWhat == "amove" || cWhat == "stop" || cWhat == "guard" || cWhat == "help") // men without a commander: to that spot, and wait
    {
        const auto cAll = aWar.SquadsOf(cSide);
        const auto it = std::find_if(cAll.begin(), cAll.end(), [&](const War::Squad& acOne) { return acOne.Id == cNumber(2) && acOne.Side == cSide; });
        if (it == cAll.end())
            return;
        if (cWhat == "amove") // the right button on an enemy's town: they take it, not only stand there (1/1)
        {
            const double cX = std::atof(cWord(3).c_str()), cY = std::atof(cWord(4).c_str());
            for (const auto& spot : kScreenPlaces)
            {
                if (std::abs(spot.X - cX) > 2. || std::abs(spot.Y - cY) > 2.)
                    continue;
                const size_t cTo = PlaceOf(spot.Key);
                if (cTo == kNowhere || !aWar.TownAt(cTo) || aWar.TownAt(cTo)->Owner == cSide)
                    break;
                if (!aWar.StormWithSquad(it->Id, cTo, acAccount, why))
                    Say(cSide, "Refused", "They don't attack: " + why + ".");
                return;
            }
        }
        War::SquadOrder order{};
        order.Does = War::Duty::kWait;
        order.Place = it->Home;
        order.Past = static_cast<uint8_t>(kNowhere);
        order.X = std::atof(cWord(3).c_str()), order.Y = std::atof(cWord(4).c_str());
        if (cWhat == "stop")
            order.X = it->X, order.Y = it->Y;
        if (cWhat == "help") // in there while somebody attacks it, outside of it after that
        {
            if (const size_t cPlace = PlaceOf(cWord(3)); cPlace == kNowhere || !aWar.StormWithSquad(it->Id, cPlace, acAccount, why, true))
                Say(cSide, "Refused", "They stay where they are: " + (why.empty() ? std::string("nobody knows that place") : why) + ".");
            return;
        }
        if (cWhat == "guard") // a place's own rounds, or beside a tower
        {
            const size_t cGuards = cWord(3).starts_with('@') ? static_cast<size_t>(kNowhere) : PlaceOf(cWord(3));
            if (cGuards != kNowhere)
                order.Does = War::Duty::kPatrol, order.Place = static_cast<uint8_t>(cGuards), order.X = order.Y = 0.;
            else
            {
                const auto& cPosts = aWar.GetOutposts();
                const auto cPost = std::find_if(cPosts.begin(), cPosts.end(), [&](const War::Outpost& acOne) { return cWord(3) == "@" + std::to_string(acOne.Place); });
                if (cPost == cPosts.end())
                {
                    Say(cSide, "Refused", "There is nothing to guard.");
                    return;
                }
                order.X = cPost->X, order.Y = cPost->Y;
            }
        }
        if (!aWar.ChangeSquad(it->Id, order, acAccount, why))
            Say(cSide, "Refused", "They stay where they are: " + why + ".");
        return;
    }
    const size_t cFrom = PlaceOf(cWord(2));
    if (cWhat != "new" || cFrom == kNowhere)
        return;
    if (!Owns(aWar, cSide, cFrom))
    {
        Say(cSide, "Refused", std::string("The men at ") + War::NameOf(cFrom) + " don't answer to you.");
        return;
    }
    War::Kinds men{};
    uint32_t sum = 0;
    std::istringstream list(cWord(3));
    std::string item;
    for (size_t i = 0; i < men.size() && std::getline(list, item, ','); ++i)
        sum += men[i] = static_cast<uint16_t>(std::clamp(std::atoi(item.c_str()), 0, 250));
    if (!sum)
        return;
    const std::string cJob = cWord(4);
    if (cJob == "attack" || cJob == "move") // an army with a commander, of just these
    {
        if (const size_t cTo = PlaceOf(cWord(5)); cTo != kNowhere)
            Order(aWar, acAccount, cJob == "attack" ? "attack" : "reinforce", cFrom, cTo, sum, {}, nullptr, {}, 0, std::vector<uint16_t>(men.begin(), men.end()));
        return;
    }
    if (cJob == "repair") // with a commander, from one thing that is broken to the next
    {
        if (!aWar.SendWorkers(cSide, static_cast<uint8_t>(cFrom), men, SpotsOf(cWord(5)), acAccount, why))
            Say(cSide, "Refused", "Nobody goes to repair: " + why + ".");
        return;
    }
    War::SquadOrder order{};
    order.Place = static_cast<uint8_t>(cFrom);
    order.Past = static_cast<uint8_t>(kNowhere);
    const double x = std::atof(cWord(5).c_str()), y = std::atof(cWord(6).c_str());
    if (cJob == "patrol")
        order.Does = War::Duty::kPatrol;
    else if (cJob == "wait") // "wait <x> <y> [for]": for a place of ours or a friend's, they fight there while somebody attacks it
    {
        order.Does = War::Duty::kWait, order.X = x, order.Y = y;
        if (const size_t cFor = cWord(7).empty() ? kNowhere : PlaceOf(cWord(7)); cFor < kNowhere && cFor != cFrom && aWar.MayAid(cSide, cFor))
            order.Aids = static_cast<uint8_t>(cFor);
    }
    else if (cJob == "outpost") // they put one up there and keep watch in it, or go into one that stands there
    {
        order.Does = War::Duty::kWait, order.X = x, order.Y = y, order.Builds = true;
        const auto& cPosts = aWar.GetOutposts();
        const auto cStands = [&](const War::Outpost& acOne) { return acOne.Burns <= 0. && std::hypot(acOne.X - x, acOne.Y - y) < 3000.; };
        const auto cThere = std::find_if(cPosts.begin(), cPosts.end(), cStands);
        if (cThere != cPosts.end() && cThere->Side != cSide && (aWar.GetRelation(cSide, cThere->Side) != War::Relation::kEnemy || aWar.HasTruce(cSide, cThere->Side)))
        {
            Say(cSide, "Refused", aWar.OutpostName(*cThere) + " is " + BattleSide::All()[cThere->Side].cpName + "'s, and you are not at war with them.");
            return;
        }
        if (cThere == cPosts.end() && !aWar.MayBuildAt(cSide, static_cast<float>(x), static_cast<float>(y), why))
        {
            Say(cSide, "Refused", "No outpost there: " + why + ".");
            return;
        }
        if (sum < War::kLeastBuilders)
        {
            Say(cSide, "Refused", "It takes " + std::to_string(War::kLeastBuilders) + " men at least to put up an outpost.");
            return;
        }
    }
    else if (cJob == "raze") // they tear down one of an enemy
    {
        order.Does = War::Duty::kWait, order.X = x, order.Y = y, order.Razes = true;
        const auto& cPosts = aWar.GetOutposts();
        const auto cThere = std::find_if(cPosts.begin(), cPosts.end(), [&](const War::Outpost& acOne) { return acOne.Burns <= 0. && !acOne.IsWreck && std::hypot(acOne.X - x, acOne.Y - y) < 3000.; });
        if (cThere == cPosts.end() || cThere->Side == cSide || aWar.GetRelation(cSide, cThere->Side) != War::Relation::kEnemy || aWar.HasTruce(cSide, cThere->Side))
        {
            Say(cSide, "Refused", "No outpost of an enemy stands there.");
            return;
        }
    }
    else if (cJob == "check")
    {
        const auto cSpots = aWar.CheckSpotsOf(cFrom);
        const auto it = std::min_element(cSpots.begin(), cSpots.end(), [&](const auto& acOne, const auto& acOther) { return std::hypot(acOne.X - x, acOne.Y - y) < std::hypot(acOther.X - x, acOther.Y - y); });
        if (it == cSpots.end())
        {
            Say(cSide, "Refused", std::string("There is no road to hold by ") + War::NameOf(cFrom) + ".");
            return;
        }
        order.Does = War::Duty::kCheckpoint, order.Place = it->Place, order.Past = it->Past, order.X = it->X, order.Y = it->Y;
    }
    else if (cJob == "join")
    {
        const auto cOurs = aWar.CommandersOf(cSide);
        if (std::none_of(cOurs.begin(), cOurs.end(), [&](const War::Commander& acOne) { return acOne.Army == cNumber(5) && acOne.Side == cSide; }))
        {
            Say(cSide, "Refused", "That commander is not out there any more.");
            return;
        }
        order.Does = War::Duty::kJoin, order.With = cNumber(5);
    }
    else
        return;
    // Whoever sits in the barracks, and for the rest those who found themselves a post
    const auto cFree = aWar.MenAt(cSide, static_cast<uint8_t>(cFrom)).Free;
    uint32_t can = 0;
    for (size_t i = 0; i < men.size(); ++i)
        can += std::min<uint32_t>(men[i], cFree[i]);
    const bool cIsSent = aWar.SendSquad(cSide, static_cast<uint8_t>(cFrom), men, order, acAccount, why) != 0;
    const uint32_t cMore = order.Does == War::Duty::kJoin || (cIsSent && (order.Builds || can + 2 >= sum)) ? 0 : aWar.TakeOffPosts(cSide, static_cast<uint8_t>(cFrom), cIsSent ? sum - std::min(sum, can) : sum, order, acAccount);
    if (cMore)
        Say(cSide, "Order", std::to_string(cMore) + " men leave their posts for it" + (cIsSent ? ", the others come from " + std::string(War::NameOf(cFrom)) : "") + ".");
    else if (!cIsSent)
        Say(cSide, "Refused", std::string("Nobody leaves ") + War::NameOf(cFrom) + ": " + why + ".");
}

std::string WarTable::MoreOf(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept
{
    static constexpr const char* s_is[] = {"gathers", "storms", "off"};
    const auto cWhole = [](double aValue) { return std::to_string(static_cast<long>(aValue)); };
    std::string all;
    for (const War::Rally& rally : aWar.RalliesOf(aSide))
    {
        if (rally.Side != aSide || !KeyOf(rally.Target))
            continue;
        std::string parts;
        for (const auto& part : rally.Parts)
            parts += std::string(parts.empty() ? "" : ",") + "{\"side\":" + Json(SideKey(part.Side)) + ",\"from\":" + Json(std::string(KeyOf(part.From) ? KeyOf(part.From) : "")) + ",\"men\":" + std::to_string(part.Men) + (part.IsHere ? ",\"here\":true" : ",\"left\":" + cWhole(std::max(0., part.Seconds))) + "}";
        all += std::string(all.empty() ? "" : ",") + "{\"id\":" + std::to_string(rally.Id) + ",\"to\":" + Json(std::string(KeyOf(rally.Target))) + ",\"x\":" + cWhole(rally.Spot.X) + ",\"y\":" + cWhole(rally.Spot.Y) + ",\"by\":" + Json(rally.By) + ",\"is\":\"" + s_is[std::min<size_t>(static_cast<size_t>(rally.Is), 2)] + "\",\"here\":" + std::to_string(rally.Here) + ",\"coming\":" + std::to_string(rally.Coming) + ",\"parts\":[" + parts + "]" + (rally.ByThemselves ? ",\"self\":true,\"why\":" + Json(rally.Why) : std::string{}) + "}";
    }
    std::string out = "\"rallies\":[" + all + "],\"mind\":{" + MindJson(aWar.ToldMind(aSide)) + "},\"appoint\":" + std::to_string(aWar.AppointPrice(aSide));
    if (const auto it = m_spotsFor.find(acAccount); it != m_spotsFor.end() && KeyOf(it->second))
    {
        std::string list;
        for (const auto& spot : aWar.RallySpotsOf(it->second))
            list += std::string(list.empty() ? "" : ",") + "[" + cWhole(spot.X) + "," + cWhole(spot.Y) + "]";
        out += ",\"spots\":{\"to\":" + Json(std::string(KeyOf(it->second))) + ",\"list\":[" + list + "]}";
    }
    static constexpr const char* s_jobs[] = {"patrol", "wait", "check", "join", "raid"};
    std::string squads;
    for (const War::Squad& squad : aWar.SquadsOf(aSide))
    {
        if (squad.Side != aSide)
            continue;
        squads += std::string(squads.empty() ? "" : ",") + "{\"id\":" + std::to_string(squad.Id) + ",\"job\":\"" + s_jobs[std::min<size_t>(static_cast<size_t>(squad.Order.Does), 4)] + "\",\"from\":" + Json(std::string(KeyOf(squad.Home) ? KeyOf(squad.Home) : "")) + ",\"x\":" + cWhole(squad.X) + ",\"y\":" + cWhole(squad.Y) + ",\"men\":" + std::to_string(squad.Count) + (squad.IsThere ? ",\"there\":true" : "") + (squad.Order.IsAuto ? ",\"auto\":1" : "") + (squad.Order.Builds ? squad.Sent == 1 ? ",\"does\":\"lookout\"" : ",\"does\":\"outpost\"" : squad.Order.Mends ? ",\"does\":\"repair\"" : squad.Order.Razes ? ",\"does\":\"raze\"" : "") + ",\"by\":" + Json(squad.By) + "}";
    }
    out += ",\"squads\":[" + squads + "]";
    {
        std::string all;
        for (const size_t cPlace : aWar.JailbreaksOf(aSide))
        {
            if (KeyOf(cPlace))
                all += std::string(all.empty() ? "" : ",") + Json(std::string(KeyOf(cPlace)));
        }
        out += ",\"jailbreaks\":[" + all + "]";
    }
    { // who is free, who holds something, who walks the rounds and who is out to war (31/12: "who is actually available")
        const War::ByHand byHand(aWar); // as many as an order of theirs gets
        uint32_t reserve = 0, guard = 0, patrol = 0, marching = 0;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (const auto cHolder = aWar.HolderOf(place); !cHolder || *cHolder != aSide || !KeyOf(place))
                continue;
            const uint32_t cThere = aWar.CountDefenders(place);
            const auto cHere = aWar.MenAt(aSide, static_cast<uint8_t>(place));
            uint32_t free = 0;
            for (const auto cOf : cHere.Free)
                free += cOf;
            reserve += std::min(free, cThere);
            guard += cThere - std::min(free, cThere);
        }
        for (const War::Squad& squad : aWar.SquadsOf(aSide))
        {
            if (squad.Side != aSide)
                continue;
            if (squad.Order.Does == War::Duty::kPatrol)
                patrol += squad.Count;
            else if (squad.Order.Does == War::Duty::kRaid)
                marching += squad.Count;
            else if (squad.Order.Does == War::Duty::kCheckpoint || (squad.Order.Does == War::Duty::kWait && (squad.Order.IsAuto || squad.Order.Builds || squad.Order.Mends)))
                guard += squad.Count;
            else if (squad.Order.Does == War::Duty::kWait)
                reserve += squad.Count;
        }
        for (const War::Route& route : aWar.RoutesOf(aSide))
            patrol += route.Men;
        for (const War::Army& army : aWar.GetArmies())
        {
            if (army.Side == aSide)
                marching += army.Left.value_or(army.Walk.GetAlive());
        }
        out += ",\"soldiery\":[" + std::to_string(reserve) + "," + std::to_string(guard) + "," + std::to_string(patrol) + "," + std::to_string(marching) + "]";
    }
    std::string broken; // houses, walls and gates of theirs that wait for a hammer
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (KeyOf(place) && aWar.IsBroken(aSide, {static_cast<uint8_t>(place)}))
            broken += std::string(broken.empty() ? "" : ",") + Json(std::string(KeyOf(place))) + ":" + std::to_string(aWar.DamageAt(place));
    }
    out += ",\"broken\":{" + broken + "}";
    std::string meets; // where everybody comes together. "from" empty: all barracks
    for (const War::Meeting& meeting : aWar.MeetingsOf(aSide))
    {
        std::string armies;
        for (const uint32_t cArmy : meeting.Armies)
            armies += (armies.empty() ? "" : ",") + std::to_string(cArmy);
        meets += std::string(meets.empty() ? "" : ",") + "{\"id\":" + std::to_string(meeting.Id) + ",\"x\":" + std::to_string(static_cast<long>(meeting.X)) + ",\"y\":" + std::to_string(static_cast<long>(meeting.Y)) + ",\"from\":" + KeysOf(meeting.From) + ",\"here\":" + std::to_string(meeting.Here) + ",\"coming\":" + std::to_string(meeting.Coming) + ",\"armies\":[" + armies + "]}";
    }
    { // how many of each sort the side has, wherever they are, for the top left (1/1: "all different types of military")
        std::array<uint32_t, WarMix::kKinds> sorts{};
        std::array<uint32_t, 2> engines{};
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cHere = aWar.MenByKind(aSide, static_cast<uint8_t>(place));
            for (size_t i = 0; i < cHere.size() && i < sorts.size(); ++i)
                sorts[i] += cHere[i];
        }
        for (const War::Squad& squad : aWar.SquadsOf(aSide))
        {
            for (size_t i = 0; squad.Side == aSide && i < sorts.size(); ++i)
                sorts[i] += squad.Men[i];
        }
        for (const War::Army& army : aWar.GetArmies())
        {
            if (army.Side != aSide)
                continue;
            const uint32_t cMen = army.Left.value_or(army.Walk.GetAlive());
            for (size_t i = 0; i < army.Mix.size() && i < sorts.size(); ++i)
                sorts[i] += (cMen * army.Mix[i] + 50) / 100;
            engines[0] += army.Engines[0], engines[1] += army.Engines[1];
        }
        out += ",\"bytype\":[";
        for (size_t i = 0; i < sorts.size(); ++i)
            out += (i ? "," : "") + std::to_string(sorts[i]);
        out += "],\"engines2\":[" + std::to_string(engines[0]) + "," + std::to_string(engines[1]) + "],\"endless\":" + (aWar.IsEndless(aSide) ? "1" : "0");
    }
    out += ",\"meets\":[" + meets + "],\"moves\":1,\"cmds\":1,\"points\":1,\"cancel\":1,\"queue\":1,\"autoq\":1,\"aid\":1,\"caves\":1,\"stands\":1" + std::string(aWar.DoOrdersRide() ? ",\"rides\":1" : "") + "";
    const War::AutoState cAuto = aWar.AutoOf(aSide);
    out += std::string(",\"auto\":{\"on\":") + (cAuto.IsOn ? "1" : "0") + ",\"men\":" + std::to_string(cAuto.Men) + ",\"groups\":" + std::to_string(cAuto.Groups) + ",\"posts\":" + std::to_string(cAuto.Posts) + ",\"filled\":" + std::to_string(cAuto.Filled) + ",\"defend\":" + (aWar.Does(aSide, War::kDefends) ? "1" : "0") + ",\"return\":" + (aWar.Does(aSide, War::kReturns) ? "1" : "0") + ",\"join\":" + (aWar.Does(aSide, War::kJoins) ? "1" : "0") + ",\"ambush\":" + (aWar.Does(aSide, War::kAmbush) ? "1" : "0") + "}";
    std::string posts;
    for (const War::Outpost& post : aWar.GetOutposts())
    {
        // Only one's own and those of friends. Others' show with what a side has seen
        if (post.Side != aSide && aWar.GetRelation(aSide, post.Side) != War::Relation::kAlly)
            continue;
        posts += std::string(posts.empty() ? "" : ",") + "{\"id\":" + std::to_string(post.Id) + ",\"side\":" + Json(SideKey(post.Side)) + ",\"x\":" + cWhole(post.X) + ",\"y\":" + cWhole(post.Y) + ",\"built\":" + cWhole(post.Work * 100.) + ",\"men\":" + std::to_string(post.Men) + (post.IsUp ? ",\"up\":true" : "") + (post.IsWreck ? ",\"wreck\":true" : "") + (post.Health < 1. ? ",\"health\":" + cWhole(post.Health * 100.) : "") + (post.Burns > 0. ? ",\"burns\":true" : "") + ",\"near\":" + Json(std::string(KeyOf(post.Near) ? KeyOf(post.Near) : "")) + "}";
    }
    std::string warned;
    for (const War::Breach& breach : aWar.BreachesOf(aSide))
        warned += std::string(warned.empty() ? "" : ",") + "{\"army\":" + std::to_string(breach.Army) + ",\"by\":" + Json(SideKey(breach.By)) + ",\"men\":" + std::to_string(breach.Men) + ",\"x\":" + cWhole(breach.X) + ",\"y\":" + cWhole(breach.Y) + ",\"says\":" + Json(breach.Says) + "}";
    // Where one can stand at all, two in each territory
    std::string lookouts;
    for (const LookoutPlace& place : LookoutPlace::All())
        lookouts += std::string(lookouts.empty() ? "" : ",") + "{\"id\":" + std::to_string(place.Id) + ",\"x\":" + cWhole(place.X) + ",\"y\":" + cWhole(place.Y) + ",\"land\":" + Json(LookoutPlace::NameOf(place.Territory)) + "}";
    out += ",\"lookouts\":[" + lookouts + "],\"outposts\":[" + posts + "],\"outpostgold\":" + std::to_string(War::OutpostGold()) + ",\"outpostmen\":" + std::to_string(War::kLeastBuilders) + ",\"breaches\":[" + warned + "]";
    if (const auto it = m_checksFor.find(acAccount); it != m_checksFor.end() && KeyOf(it->second))
    {
        std::string list;
        for (const auto& spot : aWar.CheckSpotsOf(it->second))
            list += std::string(list.empty() ? "" : ",") + "[" + cWhole(spot.X) + "," + cWhole(spot.Y) + "," + (spot.IsHeld ? "1" : "0") + "]";
        out += ",\"checks\":{\"from\":" + Json(std::string(KeyOf(it->second))) + ",\"list\":[" + list + "]}";
    }
    return out + TreatiesOf(aWar, aSide);
}

std::string WarTable::PlansOf(War& aWar, uint8_t aSide) const noexcept
{
    const auto cRiders = aWar.RidersOf(aSide);
    const auto cPoint = [](const War::Rider& acRider) {
        const char* cpFrom = acRider.From < kNowhere ? KeyOf(acRider.From) : nullptr;
        return ",\"left\":" + std::to_string(static_cast<long>(std::max(0., acRider.Seconds))) + ",\"x\":" + std::to_string(static_cast<long>(acRider.X)) + ",\"y\":" + std::to_string(static_cast<long>(acRider.Y)) + (cpFrom ? ",\"from\":" + Json(cpFrom) : std::string{});
    };
    static constexpr const char* s_states[] = {"waits", "march", "fight", "back"};
    std::string plans, others;
    std::set<uint32_t> shown;
    for (const War::Attack& attack : aWar.PlansOf(aSide))
    {
        if (attack.From >= kNowhere || attack.Target >= kNowhere || !KeyOf(attack.From) || !KeyOf(attack.Target))
            continue;
        plans += std::string(plans.empty() ? "" : ",") + "{\"id\":" + std::to_string(attack.Army) + ",\"from\":" + Json(KeyOf(attack.From)) + ",\"to\":" + Json(KeyOf(attack.Target)) + ",\"men\":" + std::to_string(attack.Men) + ",\"lead\":" + Json(attack.Leader) + ",\"is\":\"" + s_states[attack.State & 3] + "\",\"eta\":" + std::to_string(static_cast<long>(std::max(0., attack.Seconds))) + ",\"plan\":" + Json(attack.Plan) + ",\"text\":" + Json(attack.Plan.Text) + ",\"said\":" + Json(attack.Word);
        const auto sent = m_sent.find(attack.Army);
        const uint32_t cOrder = attack.Courier ? attack.Courier : sent != m_sent.end() ? sent->second.Order : 0;
        const auto rider = std::find_if(cRiders.begin(), cRiders.end(), [&](const War::Rider& acRider) { return acRider.Order == cOrder; });
        const auto issued = aWar.GetIssued().find(cOrder);
        const bool cIsKilled = issued != aWar.GetIssued().end() && issued->second.Status == War::Status::kLost && !attack.Courier;
        if (cOrder && (attack.Courier || cIsKilled))
        {
            plans += std::string(",\"rider\":{\"state\":\"") + (cIsKilled ? "killed" : "riding") + "\"";
            if (rider != cRiders.end())
                plans += cPoint(*rider), shown.insert(cOrder);
            if (sent != m_sent.end() && sent->second.Order == cOrder)
            {
                if (sent->second.IsHome)
                    plans += ",\"text\":\"Come home\"";
                else
                    plans += ",\"plan\":" + Json(sent->second.Plan) + ",\"text\":" + Json(sent->second.Plan.Text) + (sent->second.Target ? ",\"to\":" + Json(KeyOf(*sent->second.Target)) : std::string{});
            }
            plans += "}";
        }
        plans += "}";
    }
    for (const War::Rider& rider : cRiders) // with other orders, for the map
    {
        if (!shown.contains(rider.Order) && rider.To < kNowhere && KeyOf(rider.To))
            others += std::string(others.empty() ? "" : ",") + "{\"to\":" + Json(KeyOf(rider.To)) + cPoint(rider) + "}";
    }
    std::string how, first, back, asks;
    for (size_t i = 0; i < std::size(kHow); ++i)
        how += War::Knows(static_cast<War::BattlePlan::How>(i)) ? (how.empty() ? "" : ",") + Json(std::string(kHow[i])) : std::string{};
    for (size_t i = 0; i < std::size(kFirst); ++i)
        first += War::Knows(static_cast<War::BattlePlan::First>(i)) ? (first.empty() ? "" : ",") + Json(std::string(kFirst[i])) : std::string{};
    for (size_t i = 0; i < std::size(kFallBack); ++i)
        back += War::Knows(static_cast<War::BattlePlan::FallBack>(i)) ? (back.empty() ? "" : ",") + Json(std::string(kFallBack[i])) : std::string{};
    std::string birds;
    for (size_t i = 0; i < std::size(kBirdAsks); ++i)
        birds += KnowsBird(War::Missive{}, i) ? (birds.empty() ? "" : ",") + Json(std::string(kBirdAsks[i])) : std::string{};
    for (const char* cpAsk : kAsks)
    {
        const std::string cAsk = cpAsk;
        if ((cAsk != "train" && cAsk != "mix") || CanTrainMore(aWar))
            asks += (asks.empty() ? "" : ",") + Json(cAsk);
    }
    return "\"plans\":[" + plans + "],\"riders\":[" + others + "],\"knows\":{\"way\":[" + how + "],\"first\":[" + first + "],\"until\":[" + back + "],\"asks\":[" + asks + "],\"birds\":[" + birds + "]}";
}

std::string WarTable::ReportsOf(War& aWar, uint8_t aSide, const std::string& acAccount, bool aIsCommander) const noexcept
{
    static constexpr const char* s_states[] = {"flying", "new", "granted", "refused", "killed"};
    static constexpr const char* s_birds[] = {"ready", "away", "dead"};
    const auto cWhole = [](double aValue) { return std::to_string(static_cast<long>(aValue)); };
    std::string all;
    auto reports = aWar.ReportsOf(aSide);
    for (size_t side = 0; side < BattleSide::All().size(); ++side) // friends hear of it when somebody is to be freed
    {
        if (side == aSide || aWar.GetRelation(aSide, static_cast<uint8_t>(side)) != War::Relation::kAlly)
            continue;
        for (const War::Missive& report : aWar.ReportsOf(static_cast<uint8_t>(side)))
        {
            if (IsRescue(report) && report.Is != War::Missive::State::kFlying)
                reports.push_back(report);
        }
    }
    std::sort(reports.begin(), reports.end(), [](const War::Missive& acOne, const War::Missive& acOther) { return acOne.Id > acOther.Id; }); // the newest first
    reports.erase(std::unique(reports.begin(), reports.end(), [](const War::Missive& acOne, const War::Missive& acOther) { return acOne.Id == acOther.Id; }), reports.end()); // War tells those of friends too
    for (const War::Missive& report : reports)
    {
        const char* cpNear = report.Near < kNowhere ? KeyOf(report.Near) : nullptr;
        const char* cpTo = report.Target < kNowhere ? KeyOf(report.Target) : nullptr;
        if (!cpNear)
            cpNear = cpTo;
        if (!cpNear)
            continue;
        const bool cIsFlying = report.Is == War::Missive::State::kFlying;
        all += std::string(all.empty() ? "" : ",") + "{\"id\":" + std::to_string(report.Id) + ",\"from\":" + Json(NameOfSender(report)) + ",\"x\":" + cWhole(report.X) + ",\"y\":" + cWhole(report.Y) + ",\"near\":" + Json(cpNear) + (cpTo ? ",\"to\":" + Json(cpTo) : std::string{}) +
               ",\"men\":" + std::to_string(report.Men) + ",\"lost\":" + std::to_string(report.Lost) + ",\"taken\":" + std::to_string(report.Taken) + (*SideKey(report.Foe) ? ",\"foe\":" + Json(SideKey(report.Foe)) : std::string{}) + ",\"foes\":" + std::to_string(report.Foes) +
               ",\"ask\":\"" + kBirdAsks[std::min<size_t>(static_cast<size_t>(report.What), std::size(kBirdAsks) - 1)] + "\"" + (report.Side != aSide ? ",\"side\":" + Json(SideKey(report.Side)) : std::string{}) + (IsRescue(report) && PrisonOf(aWar, report.From).IsMine ? ",\"mine\":1" : "") + (report.Kind >= 0 && static_cast<size_t>(report.Kind) < kKindCount ? std::string(",\"kind\":\"") + kKinds[report.Kind] + "\"" : std::string{}) + ",\"n\":" + std::to_string(report.Count) + ",\"text\":" + Json(report.Text) +
               ",\"state\":\"" + s_states[std::min<size_t>(static_cast<size_t>(report.Is), 4)] + "\",\"" + (cIsFlying ? "left" : "ago") + "\":" + cWhole(std::max(0., report.Seconds)) + ",\"answer\":" + Json(report.Answer) + "}";
    }
    std::string out = "\"reports\":[" + all + "]";
    const Prison cPrison = PrisonOf(aWar, acAccount);
    const bool cIsHeld = cPrison.At < kNowhere && KeyOf(cPrison.At);
    if (aIsCommander || cIsHeld)
    {
        const War::Bird cBird = aWar.BirdOf(aSide, acAccount);
        out += std::string(",\"bird\":{\"state\":\"") + s_birds[std::min<size_t>(cBird.State, 2)] + "\",\"left\":" + cWhole(std::max(0., cBird.Seconds)) + (cIsHeld ? ",\"held\":" + Json(KeyOf(cPrison.At)) : std::string{}) + ",\"bound\":" + std::to_string(BoundBy(aWar, acAccount)) + "}";
    }
    return out;
}

std::vector<WarTable::Captain> WarTable::CaptainsOf(uint8_t aSide) const noexcept
{
    std::vector<Captain> all;
    std::copy_if(m_captains.begin(), m_captains.end(), std::back_inserter(all), [&](const Captain& acOne) { return acOne.Side == aSide; });
    return all;
}

uint32_t WarTable::PlatoonOf(const std::string& acAccount) const noexcept
{
    const auto it = m_platoons.find(acAccount);
    return it == m_platoons.end() ? 0 : it->second;
}

std::string WarTable::LeadersOf(War& aWar, uint8_t aSide) const noexcept
{
    static constexpr const char* s_states[] = {"march", "fight", "patrol", "lead"};
    std::string all;
    const auto cCommanders = aWar.CommandersOf(aSide);
    for (const Captain& captain : CaptainsOf(aSide))
    {
        // Whoever a player leads goes by the player's name
        std::string leads;
        for (const auto& [id, issued] : aWar.GetIssued())
        {
            if (captain.Army && issued.Army == captain.Army && !issued.Cmd.To.empty())
                leads = issued.Cmd.To;
        }
        const size_t cNear = ClosestTo(captain.X, captain.Y);
        const char* cpNear = cNear < kNowhere ? KeyOf(cNear) : nullptr;
        const char* cpTo = captain.To < kNowhere ? KeyOf(captain.To) : nullptr;
        all += std::string(all.empty() ? "" : ",") + "{\"name\":" + Json(captain.Account) + ",\"rank\":" + Json(WarRanks::Of(aSide, WarRanks::Leads(captain.Men))) + ",\"for\":" + Json(leads) + ",\"x\":" + std::to_string(static_cast<long>(captain.X)) + ",\"y\":" + std::to_string(static_cast<long>(captain.Y)) + ",\"men\":" + std::to_string(captain.Men) + ",\"is\":\"" + s_states[captain.Is & 3] + "\",\"army\":" + std::to_string(captain.Army) +
               (cpNear ? ",\"near\":" + Json(cpNear) : std::string{}) + (cpTo ? ",\"to\":" + Json(cpTo) : std::string{});
        const auto cOne = std::find_if(cCommanders.begin(), cCommanders.end(), [&](const War::Commander& acOne) { return captain.Army && acOne.Army == captain.Army; });
        if (cOne != cCommanders.end())
        {
            std::string feeds;
            for (const War::Feed& feed : aWar.FeedsOf(captain.Army))
                feeds += std::string(feeds.empty() ? "" : ",") + "{\"id\":" + std::to_string(feed.Id) + ",\"men\":" + std::to_string(feed.Men) + ",\"from\":" + Json(std::string(feed.From < kNowhere && KeyOf(feed.From) ? KeyOf(feed.From) : "")) + ",\"x\":" + std::to_string(static_cast<long>(feed.X)) + ",\"y\":" + std::to_string(static_cast<long>(feed.Y)) + ",\"left\":" + std::to_string(static_cast<long>(feed.Seconds)) + "}";
            all += ",\"feeds\":[" + feeds + "],\"feedmost\":" + std::to_string(cOne->Side == aSide ? aWar.FeedRoom(captain.Army) : 0u);
            all += ",\"wants\":" + std::to_string(cOne->Side == aSide ? aWar.WantsOf(captain.Army) : 0u);
        }
        if (cOne != cCommanders.end())
            if (const War::Army* pWorks = aWar.Find(captain.Army); pWorks && pWorks->Side == aSide && !pWorks->Works.empty())
            {
                std::string spots;
                for (const War::WorkSpot& spot : pWorks->Works)
                    spots += spot.Meet ? std::string() : std::string(spots.empty() ? "" : ",") + Json(spot.IsTower() ? "@" + std::to_string(spot.Tower) : std::string(KeyOf(spot.Place) ? KeyOf(spot.Place) : ""));
                all += pWorks->Works.front().Meet ? MeetJson(aWar, *pWorks) + (pWorks->IsWorking ? ",\"waits\":true" : "") : ",\"repairs\":[" + spots + "]" + (pWorks->IsWorking ? ",\"mending\":true" : "");
            }
        if (const War::Army* pTold = cOne != cCommanders.end() ? aWar.Find(captain.Army) : nullptr)
        {
            if (pTold->Was) // they were in the fight for a place, by that number
                all += ",\"was\":" + std::to_string(pTold->Was);
            std::string spots;
            for (const auto& [x, y] : aWar.NextSpots(*pTold))
                spots += std::string(spots.empty() ? "[" : ",[") + std::to_string(static_cast<long>(x)) + "," + std::to_string(static_cast<long>(y)) + "]";
            if (const double cRides = aWar.OrderRides(captain.Army); cRides >= 0.) // a courier is on the way to him
                all += ",\"rider\":" + std::to_string(std::lround(cRides));
            all += ",\"next\":" + std::to_string(pTold->Own.Next.size()) + ",\"nexts\":[" + spots + "]";
            if (pTold->Own.Returns && KeyOf(pTold->Own.Place)) // whom they help, and how long they still wait there
                all += ",\"aim\":" + Json(KeyOf(pTold->Own.Place)) + (pTold->Own.Quiet > 0. ? ",\"back\":" + std::to_string(std::lround(std::max(War::kQuietFor - pTold->Own.Quiet, 0.))) : std::string{});
            if (const Hideout* pCave = aWar.HidesIn(*pTold))
                all += ",\"cave\":" + std::to_string(pCave - Hideout::All().data());
            if (const auto cStand = aWar.StandOf(*pTold)) // the icon that stands on the map for him
                all += std::string(",\"stand\":[\"") + War::NameOfStand(cStand->Is) + "\"," + std::to_string(std::lround(cStand->X)) + "," + std::to_string(std::lround(cStand->Y)) + "," + (cStand->IsThere ? "1" : "0") +
                       (cStand->Is == War::Stand::Kind::kPatrol ? "," + std::to_string(std::lround(cStand->OtherX)) + "," + std::to_string(std::lround(cStand->OtherY)) : std::string{}) + "]";
            all += std::string(",\"stance\":\"") + pTold->Own.MoodName() + "\",\"form\":\"" + pTold->Own.FormName() + "\",\"does\":\"" + pTold->Own.DoesName() + "\",\"own\":" + (pTold->Own.IsOwnIdea || pTold->Own.Chases ? "1" : "0") + ",\"forced\":" + (pTold->Own.IsForced ? "1" : "0");
            if (pTold->Own.Now == War::Drill::Does::kRounds && pTold->Own.Round.size() >= 2) // the route he patrols
            {
                std::string round;
                for (const auto& [x, y] : pTold->Own.Round)
                    round += (round.empty() ? "" : ",") + std::to_string(x) + "," + std::to_string(y);
                all += ",\"round\":[" + round + "],\"loop\":" + (pTold->Own.Loops ? "1" : "0");
            }
        }
        if (cOne != cCommanders.end())
            all += ",\"total\":" + std::to_string(cOne->Men) + ",\"captains\":" + std::to_string(cOne->Captains) + ",\"rests\":" + std::to_string(cOne->Rests) + ",\"via\":" + KeysOf(cOne->Via) + ",\"gate\":" + std::to_string(GateIn(cOne->Via));
        all += "}";
    }
    std::string turned; // armies of theirs that changed their goal, the newest first
    size_t cTold = 0;
    for (auto it = aWar.GetTurned().rbegin(); it != aWar.GetTurned().rend() && cTold < 6; ++it)
    {
        const char* cpWas = it->Was < BattleRoad::kPlaces ? KeyOf(it->Was) : nullptr;
        if (it->Side != aSide || !cpWas)
            continue;
        const char* cpNow = it->Now < BattleRoad::kPlaces ? KeyOf(it->Now) : nullptr;
        turned += std::string(turned.empty() ? "" : ",") + "{\"n\":" + std::to_string(it->Number) + ",\"was\":" + Json(cpWas) + (cpNow ? ",\"now\":" + Json(cpNow) : std::string{}) + ",\"men\":" + std::to_string(it->Men) + ",\"ago\":" + std::to_string(std::llround(it->Seconds)) + ",\"why\":" + Json(it->Why) + "}";
        ++cTold;
    }
    return "\"leaders\":[" + all + "],\"turned\":[" + turned + "]";
}

void WarTable::WatchReports(War& aWar) noexcept
{
    std::set<uint32_t> alive;
    for (size_t side = 0; side < BattleSide::All().size(); ++side)
    {
        const auto cSide = static_cast<uint8_t>(side);
        for (const War::Missive& report : aWar.ReportsOf(cSide))
        {
            alive.insert(report.Id);
            const int cState = static_cast<int>(report.Is);
            const auto cTold = m_reported.find(report.Id);
            if (cTold != m_reported.end() && cTold->second == cState)
                continue;
            m_reported[report.Id] = cState;
            const size_t cAt = report.Near < kNowhere ? report.Near : report.Target;
            if (report.Is == War::Missive::State::kWaits)
            {
                static constexpr const char* s_wishes[] = {"He tells you where he is.", "He asks for more men.", "He asks to fall back.", "He asks for another plan.", "", "He has captives there and asks for a carriage.", "A captive there asks to be freed."};
                std::string text = "A bird from " + (report.From.empty() ? "the" + NameOfSender(report).substr(3) : NameOfSender(report)) + (cAt < kNowhere && (!report.From.empty() || cAt != report.Target) ? std::string(" near ") + War::NameOf(cAt) : std::string{}) + ". ";
                text += report.Text.empty() ? std::string(s_wishes[std::min(static_cast<size_t>(report.What), std::size(s_wishes) - 1)]) : IsRescue(report) ? "A captive there asks to be freed: " + report.Text : report.Text;
                for (const auto& [account, theirs] : m_members)
                {
                    const bool cIsFriend = IsRescue(report) && aWar.GetRelation(theirs, report.Side) == War::Relation::kAlly;
                    if ((theirs == report.Side || cIsFriend) && account != report.From)
                        m_heard.emplace_back(account, text + " Answer at your War Table.");
                }
            }
            else if (!report.From.empty() && report.Is == War::Missive::State::kGranted)
                m_heard.emplace_back(report.From, "Your leader says yes" + (report.Answer.empty() ? std::string{} : ": " + report.Answer) + ".");
            else if (!report.From.empty() && report.Is == War::Missive::State::kRefused)
                m_heard.emplace_back(report.From, report.What == War::Missive::Ask::kNothing || report.What == War::Missive::Ask::kWords ? "Your leader has read what your bird brought." : "Your leader says no" + (report.Answer.empty() || report.Answer == "no" ? std::string{} : ": " + report.Answer) + ".");
        }
    }
    std::erase_if(m_reported, [&](const auto& acEntry) { return !alive.contains(acEntry.first); });
}

// ---- The battle plan, the table and who stands at it

size_t WarTable::PlaceWhere(const std::string& acAccount) const noexcept
{
    const auto it = m_seen.find(acAccount);
    if (it == m_seen.end())
        return kNowhere;
    const size_t cPlace = ClosestTo(it->second.first, it->second.second);
    const BattleMuster* pPost = cPlace < kNowhere ? BattleMuster::At(cPlace) : nullptr;
    return pPost && std::hypot(pPost->Middle.X - it->second.first, pPost->Middle.Y - it->second.second) < (cPlace < BattleGround::All().size() ? 9000. : 5000.) ? cPlace : kNowhere;
}

// Allied sides that have somebody where the player is: another player, or a leader who was called there
std::set<uint8_t> WarTable::AtTable(War& aWar, const std::string& acAccount) const noexcept
{
    std::set<uint8_t> all;
    const int cSide = SideOf(acAccount);
    const size_t cPlace = PlaceWhere(acAccount);
    if (cSide < 0 || cPlace == kNowhere || !Owns(aWar, static_cast<uint8_t>(cSide), cPlace))
        return all;
    for (const auto& [account, side] : m_members)
    {
        if (side != cSide && m_online.contains(account) && PlaceWhere(account) == cPlace && aWar.GetRelation(static_cast<uint8_t>(cSide), side) == War::Relation::kAlly)
            all.insert(side);
    }
    for (const Guest& guest : m_guests)
    {
        if (guest.For == cSide && guest.Place == cPlace && guest.Seconds <= 0.)
            all.insert(guest.Side);
    }
    return all;
}

void WarTable::WatchGuests(War& aWar) noexcept
{
    const auto cTell = [&](const Guest& acGuest, const std::string& acText) {
        Say(acGuest.For, "Table", acText);
        for (const auto& [account, side] : m_members)
        {
            if (side == acGuest.For)
                m_heard.emplace_back(account, acText);
        }
    };
    for (Guest& guest : m_guests)
    {
        const std::string cThem = std::string("The leader of ") + BattleSide::TheMen(guest.Side);
        if (guest.Seconds > 0.)
        {
            guest.Seconds -= 1.;
            if (guest.Seconds <= 0.)
                cTell(guest, cThem + " stands at the War Table in " + War::NameOf(guest.Place) + " and stays for a quarter of an hour. Say there what you want, no courier needed.");
        }
        else
            guest.Stays -= 1.;
    }
    std::erase_if(m_guests, [&](const Guest& acGuest) { return acGuest.Stays <= 0. || !Owns(aWar, acGuest.For, acGuest.Place) || aWar.GetRelation(acGuest.For, acGuest.Side) != War::Relation::kAlly; });
    // War sends nobody to those who stand there
    std::map<uint8_t, std::set<uint8_t>> seats;
    for (const auto& [account, side] : m_members)
    {
        if (m_online.contains(account))
            seats[side].merge(AtTable(aWar, account));
    }
    for (size_t side = 0; side < BattleSide::All().size(); ++side)
        SeatAtTable(aWar, static_cast<uint8_t>(side), seats[static_cast<uint8_t>(side)]);
}

void WarTable::Board(War& aWar, Player* apPlayer, const std::string& acAccount) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const std::vector<std::string> cLines = std::exchange(m_boards[acAccount], {});
    m_boards.erase(acAccount);
    const size_t cHeld = m_held.size();
    m_isBoard = true;
    Begin(aWar, cSide, acAccount);
    for (const std::string& line : cLines)
        Hear(aWar, apPlayer, acAccount, line);
    std::string text;
    const auto cTold = End(aWar, text);
    m_isBoard = false;
    if (!text.empty())
        Say(cSide, "Courier", std::string(cTold.size() == 1 ? "A courier rides: " : "Couriers ride: ") + text + ".");
    // How a place is to be held goes with whoever rides there anyway, or with somebody of its own
    for (size_t i = cHeld; i < m_held.size(); ++i)
    {
        Held& held = m_held[i];
        const auto it = std::find_if(cTold.begin(), cTold.end(), [&](const Told& acTold) { return acTold.Place == held.Place && acTold.Rider; });
        if (it != cTold.end())
            held.Rider = it->Rider;
        else if (const size_t cFrom = StableOf(aWar, cSide, held.Place); m_riders.Send && cFrom < kNowhere)
        {
            const uint32_t cNumber = NextRider();
            if (const double cIn = m_riders.Send(cSide, cFrom, held.Place, cNumber, false); cIn >= 0.)
            {
                held.Rider = cNumber, held.IsOwn = true;
                Say(cSide, "Courier", std::string("A courier rides to ") + War::NameOf(held.Place) + ", there in " + Clock(cIn) + ".");
            }
        }
    }
}

void WarTable::WatchHeld(War& aWar) noexcept
{
    std::vector<Held> done;
    std::erase_if(m_held, [&](const Held& acHeld) {
        bool isDead = false;
        if (acHeld.Rider && acHeld.IsOwn)
        {
            const Riders::Where cWhere = m_riders.Look ? m_riders.Look(acHeld.Rider) : Riders::Where{1};
            if (cWhere.Is == 0)
                return false;
            isDead = cWhere.Is == 2;
            if (m_riders.Forget)
                m_riders.Forget(acHeld.Rider);
        }
        else if (acHeld.Rider)
        {
            const auto cRiders = aWar.RidersOf(acHeld.Side);
            if (std::any_of(cRiders.begin(), cRiders.end(), [&](const War::Rider& acRider) { return acRider.Order == acHeld.Rider; }))
                return false;
            const auto issued = aWar.GetIssued().find(acHeld.Rider);
            isDead = issued != aWar.GetIssued().end() && issued->second.Status == War::Status::kLost;
        }
        if (isDead)
        {
            m_heard.emplace_back(acHeld.Account, std::string("Your courier to ") + War::NameOf(acHeld.Place) + " is dead. They go on as before.");
            Say(acHeld.Side, "Courier", m_heard.back().second);
        }
        else
            done.push_back(acHeld);
        return true;
    });
    for (const Held& held : done)
    {
        if (SideOf(held.Account) == held.Side && Owns(aWar, held.Side, held.Place))
            Stance(aWar, held.Account, held.Place, held.Stance);
    }
}

// In the city the leader is in it's done at once, a courier brings it to any other
void WarTable::Gates(War& aWar, const std::string& acAccount, size_t aPlace, const std::string& acWhat) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const int cWhat = Which(kGateWords, acWhat, -1);
    if (cWhat < 0)
        return;
    std::string why;
    const auto cAtOnce = [&](auto& aAny) {
        if constexpr (kHasGates<std::decay_t<decltype(aAny)>>)
            return cWhat == 2 ? static_cast<bool>(aAny.RingRetreat(aPlace, acAccount, why)) : static_cast<bool>(aAny.SetGates(aPlace, cWhat == 0, acAccount, why));
        else
            return why = "nobody there can do that", false;
    };
    bool isDone = false;
    if (const auto cKind = GateOrder<War::Command::Kind>(static_cast<size_t>(cWhat)); cKind && PlaceWhere(acAccount) != aPlace)
    {
        War::Command command{};
        command.What = *cKind;
        command.Side = cSide;
        command.Player = acAccount;
        command.From = command.Target = static_cast<uint8_t>(aPlace);
        const uint32_t cId = aWar.Issue(command, why);
        if (cId)
            m_asked[cId] = acAccount;
        isDone = cId != 0;
    }
    else
        isDone = cAtOnce(aWar);
    if (!isDone)
        Say(cSide, "Refused", std::string(War::NameOf(aPlace)) + ": " + why + ".");
}

void WarTable::Route(War& aWar, const std::string& acAccount, const std::string& acLine) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    std::istringstream line(acLine);
    std::vector<std::string> words;
    for (std::string word; words.size() < 8 && line >> word;)
        words.push_back(word.substr(0, 500)); // the stops are one long word
    std::string why;
    if (!TellRoute(aWar, cSide, acAccount, words, why))
        Say(cSide, "Refused", "Patrol: " + why + ".");
}

// ---- What a side knows of the others

bool WarTable::Sees(War& aWar, uint8_t aSide, size_t aPlace) const noexcept
{
    return !m_isHidden || Owns(aWar, aSide, aPlace) || IsAllied(aWar, aSide, aPlace) || Watched(aWar, aSide).contains(aPlace) || (aWar.HolderOf(aPlace) && m_sight.IsOpen(aSide, *aWar.HolderOf(aPlace))) || (BattleMuster::At(aPlace) && m_sight.Sees(aSide, BattleMuster::At(aPlace)->Middle.X, BattleMuster::At(aPlace)->Middle.Y));
}

// An army: a friend's, and what somebody of them sees where it is. Whoever comes for them is no secret either once he's close: they watch their land
bool WarTable::Sees(War& aWar, uint8_t aSide, const War::Army& acArmy) const noexcept
{
    if (!m_isHidden || acArmy.Side == aSide || aWar.GetRelation(aSide, acArmy.Side) == War::Relation::kAlly || m_sight.IsOpen(aSide, acArmy.Side))
        return true;
    if (aWar.HidesIn(acArmy)) // in a cave nobody finds them
        return false;
    const auto cAt = aWar.SpotOf(acArmy);
    return cAt && m_sight.Sees(aSide, cAt->X, cAt->Y);
}

// Their spies, and everybody but the armies on the roads to where those watch
std::string WarTable::SpiesOf(War& aWar, uint8_t aSide) const noexcept
{
    std::string out = SpyList(aWar, aSide) + LeaderList(aWar, aSide);
    static constexpr const char* s_kinds[] = {"patrol", "courier", "wagon"};
    std::string seen;
    size_t count = 0;
    for (const Walker& walker : m_walkers)
    {
        if (walker.Side == aSide || aWar.GetRelation(aSide, walker.Side) == War::Relation::kAlly || !walker.Men || count >= 60)
            continue;
        const bool cIsSeen = !m_isHidden || m_sight.IsOpen(aSide, walker.Side) || m_sight.Sees(aSide, walker.X, walker.Y);
        if (!cIsSeen)
            continue;
        ++count;
        const char* cpTo = walker.To < kNowhere ? KeyOf(walker.To) : nullptr;
        seen += std::string(seen.empty() ? "" : ",") + "{\"side\":" + Json(SideKey(walker.Side)) + ",\"n\":" + std::to_string(walker.Men) + ",\"x\":" + std::to_string(static_cast<long>(walker.X)) + ",\"y\":" + std::to_string(static_cast<long>(walker.Y)) + ",\"is\":\"" + s_kinds[walker.Is % 3] + "\"" + (cpTo ? ",\"to\":" + Json(cpTo) : std::string{}) + "}";
    }
    return out + "\"seen\":[" + seen + "],";
}

void WarTable::Spies(War& aWar, const std::string& acAccount, const std::string& acWhat, const std::string& acFirst, const std::string& acTo, uint32_t aCount) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    std::string why;
    if (!TellSpies(aWar, cSide, acAccount, acWhat, acFirst, acTo, aCount, why))
        Say(cSide, "Refused", "Spy: " + why + ".");
}

// Where the player is, who stands at the table there, who is on the way
std::string WarTable::TableOf(War& aWar, const std::string& acAccount) const noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const size_t cPlace = PlaceWhere(acAccount);
    std::string with, coming;
    for (const uint8_t side : AtTable(aWar, acAccount))
        with += (with.empty() ? "" : ",") + Json(SideKey(side));
    std::set<uint8_t> shown;
    const auto cAdd = [&](uint8_t aSide, size_t aPlace, const char* acpState, double aLeft, const std::string& acWhy) {
        if (shown.insert(aSide).second && aPlace < kNowhere && KeyOf(aPlace))
            coming += std::string(coming.empty() ? "" : ",") + "{\"side\":" + Json(SideKey(aSide)) + ",\"at\":" + Json(KeyOf(aPlace)) + ",\"state\":\"" + acpState + "\",\"left\":" + std::to_string(static_cast<long>(std::max(0., aLeft))) + ",\"why\":" + Json(acWhy) + "}";
    };
    for (const Guest& guest : m_guests)
    {
        if (guest.For == cSide)
            cAdd(guest.Side, guest.Place, "riding", guest.Seconds, {});
    }
    for (const Letter& letter : m_letters) // the newest first
    {
        if (letter.Side != cSide || letter.Ask != "meet")
            continue;
        double left = 0.;
        for (const uint32_t cNumber : letter.Riders)
        {
            if (const auto cWhere = m_riders.Look ? m_riders.Look(cNumber) : Riders::Where{}; cWhere.Is == 0)
                left = cWhere.Seconds;
        }
        if (letter.Is <= Letter::kReads)
            cAdd(letter.To, PlaceOf(letter.Arg), "asked", left, {});
        else if (letter.Is == Letter::kKilled || letter.Answer == "no")
            cAdd(letter.To, PlaceOf(letter.Arg), "no", 0., letter.Why);
        else
            shown.insert(letter.To); // he was there and has left
    }
    return "\"board\":true,\"folk\":1,\"folkgo\":1,\"table\":{\"at\":" + Json(cPlace < kNowhere && Owns(aWar, cSide, cPlace) && KeyOf(cPlace) ? KeyOf(cPlace) : "") + ",\"with\":[" + with + "],\"coming\":[" + coming + "]}";
}

bool WarTable::Enthrone(War& aWar, uint8_t aSide, const std::string& acAccount) noexcept
{
    if (SideOf(acAccount) != static_cast<int>(aSide))
        return false;
    m_seats.Depose(aSide, acAccount);
    ::GiveLead(aWar, aSide, acAccount);
    Say(aSide, "Court", acAccount + " leads now.");
    Save();
    return true;
}

void WarTable::Hear(War& aWar, Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept
{
    const War::ByHand cHand(aWar);
    std::istringstream line(acLine);
    std::vector<std::string> words;
    for (std::string word; words.size() < 8 && line >> word;)
        words.push_back(word.substr(0, 64));
    if (words.empty())
        return;
    const auto cWord = [&](size_t aAt) { return aAt < words.size() ? words[aAt] : std::string{}; };
    const auto cNumber = [&](size_t aAt) { return static_cast<uint32_t>(std::clamp(std::strtol(cWord(aAt).c_str(), nullptr, 10), 0l, 1000000l)); };
    const std::string cWhat = words[0];
    if (cWhat == "shut")
    {
        m_viewers.erase(apPlayer->GetId());
        return;
    }
    if (cWhat == "rally") // "rally <x> <y>": their platoon sets out for that spot
    {
        if (m_rally && SideOf(acAccount) >= 0)
            m_rally(acAccount, std::atof(cWord(1).c_str()), std::atof(cWord(2).c_str()));
        return;
    }
    if (cWhat == "platoon") // their game says how many follow them now
    {
        const uint32_t cMen = std::min(cNumber(1), 60u);
        if (cMen)
            m_platoons[acAccount] = cMen;
        else
            m_platoons.erase(acAccount);
        return;
    }
    if (cWhat == "map")
    {
        // A place's name can be several words
        Ask(aWar, apPlayer, acAccount, cWord(1), cWord(2), cWord(1) == "slaves" ? Rest(acLine, 3, 60) : cWord(3));
        return;
    }
    if (cWhat == "oath") // "oath <side> asks|swears <body>": the line with E in front of who leads them
    {
        Oath(aWar, 0, BattleSide::Find(cWord(1)), cWord(3).empty() ? std::string("-") : cWord(3), acAccount, cWord(2) == "swears");
        return;
    }
    const int cSide = SideOf(acAccount);
    if (cWhat == "board")
    {
        if (cSide < 0 || m_isBoard)
            return;
        auto& board = m_boards[acAccount];
        if (cWord(1) == "add")
        {
            if (const std::string cLine = Rest(acLine, 2, 900); board.size() < 80 && Which(kBoard, cLine.substr(0, cLine.find(' ')), -1) >= 0)
                board.push_back(cLine);
            return;
        }
        if (cWord(1) == "send")
            Board(aWar, apPlayer, acAccount);
    }
    else if (cWhat == "join")
    {
        if (const size_t cWanted = BattleSide::Find(cWord(1)); cWanted < BattleSide::All().size())
            Join(aWar, acAccount, static_cast<uint8_t>(cWanted));
    }
    else if (cWhat != "open" && cSide >= 0)
    {
        const auto cNeeds = WarSeats::Needs(cWhat, cWhat == "message" && cWord(1) == "send" ? cWord(3) : cWord(1));
        if (m_seats.RoleOf(static_cast<uint8_t>(cSide), acAccount) < cNeeds)
            m_heard.emplace_back(acAccount, cNeeds == WarSeats::Role::kLeader ? "Only your leader decides that." : "Only your leader and their seconds give that order.");
        else if (cWhat == "sway" || cWhat == "keep" || cWhat == "depose" || cWhat == "name" || cWhat == "rule" || cWhat == "raidlook" || cWhat == "ways")
            Coup(aWar, acAccount, words);
        else if (Which(kBoard, cWhat, -1) >= 0 && (aWar.Ordered(acAccount, static_cast<uint8_t>(cSide)), false)) // from now on their enemies want them
            return;
        else if (cWhat == "leader" && !m_seats.LeaderOf(static_cast<uint8_t>(cSide)).empty())
            m_heard.emplace_back(acAccount, "A player leads your side: the old leader takes no orders from this table.");
        else if (cWhat == "raid") // "raid <place> <men>": to take slaves there
        {
            const size_t cPlace = PlaceOf(cWord(1));
            std::string why;
            if (cPlace == kNowhere || !aWar.SendRaid(static_cast<uint8_t>(cSide), cPlace, cNumber(2), acAccount, why))
                Say(static_cast<uint8_t>(cSide), "Refused", "Nobody goes to take slaves: " + (why.empty() ? std::string("nobody knows that place") : why) + ".");
            else
                Say(static_cast<uint8_t>(cSide), "Order", std::string("Your men set out to take slaves at ") + War::NameOf(cPlace) + ".");
        }
        else if (cWhat == "leave")
        {
            const auto cHad = aWar.GetStandings().find({static_cast<uint8_t>(cSide), acAccount});
            aWar.SetStanding(static_cast<uint8_t>(cSide), acAccount, std::min<int8_t>(cHad == aWar.GetStandings().end() ? int8_t{0} : cHad->second, -20));
            Say(static_cast<uint8_t>(cSide), "Oath", acAccount + " has broken their oath.");
            aWar.SetCommander(static_cast<uint8_t>(cSide), acAccount, false);
            m_members.erase(acAccount);
            m_broke[{acAccount, static_cast<uint8_t>(cSide)}] = aWar.GetHours();
            m_seats.Leave(static_cast<uint8_t>(cSide), acAccount);
            GiveLead(aWar, static_cast<uint8_t>(cSide), m_seats.LeaderOf(static_cast<uint8_t>(cSide)));
            Save();
        }
        else if (cWhat == "sign") // up as a commander, or 0: no longer
        {
            const bool cIsOn = cWord(1) == "1";
            aWar.SetCommander(static_cast<uint8_t>(cSide), acAccount, cIsOn);
            Say(static_cast<uint8_t>(cSide), "Command", acAccount + (cIsOn ? " takes command and waits for orders." : " has laid down their command."));
        }
        else if (cWhat == "order" && cWord(1) == "arrest") // "order arrest <from> <side or @login> <men> <led or -> <ids or ->": where he was seen last
        {
            std::string why;
            const auto cWhere = aWar.WhereToSeek(static_cast<uint8_t>(cSide), cWord(3), why);
            if (!cWhere)
                Say(static_cast<uint8_t>(cSide), "Refused", "Nobody is sent to arrest him: " + why + ".");
            else
            {
                m_picks = cWord(6);
                War::BattlePlan plan{};
                plan.Minds.Heads = War::Mind::Head::kArrest;
                if (Order(aWar, acAccount, "attack", PlaceOf(cWord(2)), *cWhere, cNumber(4), cWord(5) == "-" ? std::string{} : cWord(5), &plan))
                    Say(static_cast<uint8_t>(cSide), "Order", std::string("Your men look for him at ") + War::NameOf(*cWhere) + " and bring him in alive.");
            }
        }
        else if (cWhat == "order")
        {
            m_picks = cWord(6);
            // "+via:whiterun.@3" behind it: that way, and in at that gate
            War::BattlePlan plan{};
            std::string whole = acLine;
            const bool cHasTakes = cWord(1) == "attack" && TakesAtEnd(whole, plan.Takes);
            const bool cHasWay = cWord(1) == "attack" && cWord(7).starts_with("+via:");
            if (cHasWay)
                PlanOptions(plan, cWord(7).substr(1));
            Order(aWar, acAccount, cWord(1), PlaceOf(cWord(2)), PlaceOf(cWord(3)), cNumber(4), cWord(5) == "-" ? std::string{} : cWord(5), cHasWay || cHasTakes ? &plan : nullptr);
        }
        else if (cWhat == "reinforce" || cWhat == "support" || cWhat == "defend")
        {
            const size_t cPlace = PlaceOf(cWord(1));
            const auto cOwner = cPlace < kNowhere ? aWar.HolderOf(cPlace) : std::nullopt;
            const bool cIsOurs = cOwner && (*cOwner == cSide || aWar.GetRelation(static_cast<uint8_t>(cSide), *cOwner) == War::Relation::kAlly);
            Order(aWar, acAccount, cWhat == "support" && !cIsOurs ? "attack" : cWhat, kNowhere, cPlace, 0);
        }
        else if (cWhat == "help" && PlaceOf(cWord(2)) != kNowhere)
            CallAllies(aWar, acAccount, PlaceOf(cWord(2)), BattleSide::Find(cWord(1))); // "all", or one side
        else if (cWhat == "plan")
            Plans(aWar, acAccount, acLine);
        else if (cWhat == "army" && cWord(1) == "pass") // "army pass <army> <a.b.goal>": over these to the last one, and only that one is taken
        {
            const auto cArmy = static_cast<uint32_t>(std::strtoul(cWord(2).c_str(), nullptr, 10));
            const auto cOurs = aWar.CommandersOf(static_cast<uint8_t>(cSide));
            std::string why = "nobody of yours is out there by that name any more";
            const uint32_t cOrder = std::none_of(cOurs.begin(), cOurs.end(), [&](const War::Commander& acOne) { return acOne.Army == cArmy && acOne.Side == cSide; }) ? 0u : aWar.MoveTo(cArmy, PlacesOf(cWord(3), '.', War::kMostVia + 1), acAccount, why, War::BattlePlan::On::kMarch);
            if (cOrder)
                m_asked[cOrder] = acAccount;
            else
                Say(static_cast<uint8_t>(cSide), "Refused", "Your commander can't do that: " + why + ".");
        }
        else if (cWhat == "army" && cWord(1) != "repair") // "army amove <army> <x> <y>" and the others, see WarCommands.cpp
        {
            std::string why;
            const std::vector<std::string> cMore(words.begin() + std::min<size_t>(3, words.size()), words.end());
            if (!aWar.SendOrder(static_cast<uint8_t>(cSide), static_cast<uint32_t>(std::strtoul(cWord(2).c_str(), nullptr, 10)), cWord(1), cMore, [](const std::string& acWord) { const size_t cPlace = PlaceOf(acWord); return cPlace < kNowhere ? cPlace : BattleRoad::kPlaces; }, acAccount, why))
                Say(static_cast<uint8_t>(cSide), "Refused", "Your commander can't do that: " + why + ".");
        }
        else if (cWhat == "place") // "place check|guard|patrol|ambush <men> <from|-> <x> <y> [<x> <y>]": that icon on the map, with nobody picked
        {
            War::Stand stand{};
            for (const auto cKind : {War::Stand::Kind::kGuard, War::Stand::Kind::kPatrol, War::Stand::Kind::kAmbush})
                stand.Is = cWord(1) == War::NameOfStand(cKind) ? cKind : stand.Is;
            stand.X = std::atof(cWord(4).c_str()), stand.Y = std::atof(cWord(5).c_str()), stand.OtherX = std::atof(cWord(6).c_str()), stand.OtherY = std::atof(cWord(7).c_str());
            const size_t cOnly = cWord(3) == "-" ? kNowhere : PlaceOf(cWord(3));
            std::vector<uint8_t> from;
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
            {
                if ((cOnly == kNowhere || cOnly == place) && Owns(aWar, static_cast<uint8_t>(cSide), place))
                    from.push_back(static_cast<uint8_t>(place));
            }
            std::string why;
            if (!aWar.PlaceStand(static_cast<uint8_t>(cSide), stand, std::clamp<uint32_t>(cNumber(2), 1u, 100u), from, acAccount, why))
                Say(static_cast<uint8_t>(cSide), "Refused", "Nobody goes there: " + why + ".");
        }
        else if (cWhat == "meet") // "meet <x> <y> [a.b.c]": everybody of all barracks, or of these. "meet end <id>"
        {
            std::string why;
            if (cWord(1) == "end")
            {
                if (!aWar.EndMeeting(static_cast<uint8_t>(cSide), cNumber(2), why))
                    Say(static_cast<uint8_t>(cSide), "Refused", "Nothing changed: " + why + ".");
            }
            else
            {
                std::vector<uint8_t> from = cWord(3).empty() || cWord(3) == "all" ? std::vector<uint8_t>{} : PlacesOf(cWord(3), '.', BattleRoad::kPlaces);
                std::erase_if(from, [&](uint8_t aPlace) { return aPlace >= BattleRoad::kPlaces || !Owns(aWar, static_cast<uint8_t>(cSide), aPlace); });
                if (from.empty() && !cWord(3).empty() && cWord(3) != "all")
                    Say(static_cast<uint8_t>(cSide), "Refused", "None of these places is yours.");
                else if (!aWar.CallMeeting(static_cast<uint8_t>(cSide), std::atof(cWord(1).c_str()), std::atof(cWord(2).c_str()), from, acAccount, why))
                    Say(static_cast<uint8_t>(cSide), "Refused", "Nobody can meet there: " + why + ".");
            }
        }
        else if (cWhat == "army" && cWord(1) == "repair") // "army repair <army> <spot.spot..>", or "-": he stops
        {
            const auto cArmy = static_cast<uint32_t>(std::strtoul(cWord(2).c_str(), nullptr, 10));
            const auto cOurs = aWar.CommandersOf(static_cast<uint8_t>(cSide));
            const std::string cSpots = Rest(acLine, 3, 700);
            std::string why = "nobody of yours is out there by that name any more";
            const uint32_t cOrder = std::none_of(cOurs.begin(), cOurs.end(), [&](const War::Commander& acOne) { return acOne.Army == cArmy && acOne.Side == cSide; }) ? 0u : aWar.RepairWith(cArmy, cSpots == "-" ? std::vector<War::WorkSpot>{} : SpotsOf(cSpots), acAccount, why);
            if (cOrder)
                m_asked[cOrder] = acAccount;
            else
                Say(static_cast<uint8_t>(cSide), "Refused", "Your commander can't repair there: " + why + ".");
        }
        else if (cWhat == "rescue" && cWord(1) == "buy") // "rescue buy <login>": the side pays for a player of theirs
        {
            std::string who = cWord(2), why;
            for (size_t i = 3; !cWord(i).empty(); ++i)
                who += " " + std::string(cWord(i));
            const bool cDone = aWar.RansomPlayer(static_cast<uint8_t>(cSide), who, acAccount, why);
            Say(static_cast<uint8_t>(cSide), cDone ? "Ransom" : "Refused", cDone ? who + " is bought back." : "No ransom: " + why + ".");
        }
        else if (cWhat == "rescue") // "rescue on|off": thieves set out by themselves for captured members
        {
            const bool cIsOn = cWord(1) == "on" || cWord(1) == "1";
            aWar.SetRescue(static_cast<uint8_t>(cSide), cIsOn, acAccount);
            Say(static_cast<uint8_t>(cSide), "Thieves", cIsOn ? "Your thieves set out by themselves for whoever of yours is held." : "Rescue parties are off: your thieves wait for your word.");
        }
        else if (cWhat == "auto") // "auto patrol on|off": whoever is idle fills every post, without a commander. "auto defend|return|join|ambush|all on|off"
        {
            const bool cIsOn = cWord(2) == "on" || cWord(2) == "1";
            const uint8_t cHabits = cWord(1) == "defend" ? War::kDefends : cWord(1) == "return" ? War::kReturns : cWord(1) == "join" ? War::kJoins : cWord(1) == "ambush" ? War::kAmbush : cWord(1) == "all" ? 0xFF : 0;
            if (cHabits)
                aWar.SetHabit(static_cast<uint8_t>(cSide), cHabits, cIsOn, acAccount);
            if (!cHabits || cHabits == 0xFF)
            {
                aWar.SetAuto(static_cast<uint8_t>(cSide), cIsOn, acAccount);
                Say(static_cast<uint8_t>(cSide), "Order", cIsOn ? "Your idle soldiers fill every patrol, checkpoint and outpost by themselves." : "Auto patrol is off: those groups come home, the ones you sent stay out.");
            }
        }
        else if (cWhat == "spy" && cWord(1) == "auto") // "spy auto on|off [e][a][n]": they find their own work, and keep out of whose land
        {
            const std::string cOut = cWord(3);
            const auto cAvoids = cOut.empty() ? aWar.SpyAvoids(static_cast<uint8_t>(cSide)) : static_cast<uint8_t>((cOut.find('e') != std::string::npos ? War::kOfEnemies : 0) | (cOut.find('a') != std::string::npos ? War::kOfAllies : 0) | (cOut.find('n') != std::string::npos ? War::kOfNeutrals : 0));
            aWar.SetSpyAuto(static_cast<uint8_t>(cSide), cWord(2) != "off" && cWord(2) != "0", cAvoids);
        }
        else if (cWhat == "leader" || (cWhat == "spy" && cWord(1) == "seek"))
        {
            std::string why;
            const bool cDone = cWhat == "spy" ? TellHunt(aWar, static_cast<uint8_t>(cSide), acAccount, cWord(2), cWord(3), cWord(4), cNumber(5), why) : TellLeader(aWar, static_cast<uint8_t>(cSide), acAccount, cWord(1), cWord(2), why);
            if (!cDone || !why.empty())
                Say(static_cast<uint8_t>(cSide), cDone ? "Spies" : "Refused", (cWhat == "spy" ? "Spies: " : "Your leader: ") + why + ".");
        }
        else if ((cWhat == "spy" && cWord(1) == "scout") || (cWhat == "thief" && cWord(1) == "hunt"))
        {
            std::string why;
            const bool cIsSpy = cWhat == "spy";
            const size_t cFrom = PlaceOf(cWord(2));
            const auto cListed = PlacesOf(cWord(3), '.', 9);
            const std::vector<size_t> cPlaces(cListed.begin(), cListed.end());
            const std::string cOut = cWord(5);
            const auto cAvoids = static_cast<uint8_t>((cOut.find('e') != std::string::npos ? War::kOfEnemies : 0) | (cOut.find('a') != std::string::npos ? War::kOfAllies : 0) | (cOut.find('n') != std::string::npos ? War::kOfNeutrals : 0));
            const uint32_t cCount = std::clamp<uint32_t>(cNumber(4), 1, 6);
            const bool cDone = cFrom != kNowhere && !cPlaces.empty() && Owns(aWar, static_cast<uint8_t>(cSide), cFrom) &&
                               (cIsSpy ? aWar.SendScouts(static_cast<uint8_t>(cSide), cFrom, cPlaces, cCount, cAvoids, acAccount, why) : aWar.SendHunters(static_cast<uint8_t>(cSide), cFrom, cPlaces, cCount, cAvoids, acAccount, why));
            Say(static_cast<uint8_t>(cSide), !cDone ? "Refused" : cIsSpy ? "Spies" : "Thieves", (cIsSpy ? "Spies: " : "Thieves: ") + (why.empty() ? std::string(cDone ? "on their way" : "they have to come from one of your own places") : why) + ".");
        }
        else if (cWhat == "spy" && cWord(1) == "tour") // "spy tour <from> <place> <how many>": round everything its holder has around there
        {
            std::string why;
            const size_t cFrom = PlaceOf(cWord(2)), cTo = PlaceOf(cWord(3));
            const bool cDone = cFrom != kNowhere && cTo != kNowhere && aWar.SendTour(static_cast<uint8_t>(cSide), cFrom, cTo, std::clamp<uint32_t>(cNumber(4), 1, 6), acAccount, why);
            Say(static_cast<uint8_t>(cSide), cDone ? "Spies" : "Refused", "Spies: " + (why.empty() ? std::string("nobody knows that place") : why) + ".");
        }
        else if (cWhat == "path") // "path a.b.c": he goes there himself, without an army. "path -": he doesn't any more
        {
            std::string why;
            const auto cPlaces = PlacesOf(cWord(1), '.', War::kMostVia + 1);
            if (!aWar.SetPath(static_cast<uint8_t>(cSide), acAccount, cPlaces, why) && !why.empty())
                Say(static_cast<uint8_t>(cSide), "Refused", "Your own path: " + why + ".");
        }
        else if (cWhat == "spy")
            Spies(aWar, acAccount, cWord(1), cWord(2), cWord(3), cNumber(4));
        else if (cWhat == "route")
            Route(aWar, acAccount, acLine);
        else if (cWhat == "meet" && PlaceOf(cWord(2)) != kNowhere)
        {
            if (Owns(aWar, static_cast<uint8_t>(cSide), PlaceOf(cWord(2))))
                Write(aWar, acAccount, cWord(1), "meet", cWord(2), false, {});
        }
        else if (cWhat == "report")
        {
            std::string why;
            const size_t cFrom = PlaceOf(cWord(4));
            const auto cReports = aWar.ReportsOf(static_cast<uint8_t>(cSide)); // nobody answers another side's commanders
            if (std::none_of(cReports.begin(), cReports.end(), [&](const War::Missive& acReport) { return acReport.Id == cNumber(2) && acReport.Side == cSide; }))
                Say(static_cast<uint8_t>(cSide), "Refused", "That one is answered already.");
            else if (cWord(1) == "refuse")
                aWar.Refuse(cNumber(2), acAccount);
            else if (cWord(1) == "grant" && cFrom != kNowhere && !Owns(aWar, static_cast<uint8_t>(cSide), cFrom))
                Say(static_cast<uint8_t>(cSide), "Refused", std::string("No men from ") + War::NameOf(cFrom) + ": it isn't yours.");
            else if (cWord(1) == "grant" && !aWar.Grant(cNumber(2), cNumber(3), cFrom == kNowhere ? std::nullopt : std::optional<size_t>(cFrom), acAccount, why))
                Say(static_cast<uint8_t>(cSide), "Refused", "Your commander can't have that: " + why + ".");
        }
        else if (cWhat == "home") // "home <city>": where the leaders this side takes are kept
        {
            std::string why = "nobody knows that place";
            const size_t cCity = PlaceOf(cWord(1));
            if (cCity == kNowhere || !aWar.SetHomeCity(static_cast<uint8_t>(cSide), cCity, acAccount, why))
                Say(static_cast<uint8_t>(cSide), "Refused", "The home city stays as it is: " + why + ".");
            else
                Say(static_cast<uint8_t>(cSide), "Order", std::string(War::NameOf(cCity)) + " is the home city now. Leaders you take are brought there.");
        }
        else if (cWhat == "carriage") // "carriage <x> <y>": one drives there. "carriage make <city>": one is made and waits there. "carriage go <c3|number> <city>"
        {
            std::string why = "that place isn't yours";
            bool cIsDone = false;
            if (cWord(1) == "make")
            {
                const size_t cCity = PlaceOf(cWord(2));
                cIsDone = cCity < kNowhere && Owns(aWar, static_cast<uint8_t>(cSide), cCity) && aWar.MakeCarriage(cCity, acAccount, why);
            }
            else if (cWord(1) == "go")
            {
                const std::string cRef = cWord(2);
                const bool cWaits = cRef.starts_with("c");
                const auto cNumberOf = static_cast<uint32_t>(std::strtoul(cRef.c_str() + (cWaits ? 1 : 0), nullptr, 10));
                why = "it can't be sent there";
                cIsDone = !cRef.empty() && aWar.SendCarriageTo(static_cast<uint8_t>(cSide), cWaits ? cNumberOf : kNowhere, cWaits ? 0 : cNumberOf, PlaceOf(cWord(3)), why);
            }
            else if (!cWord(2).empty())
            {
                War::CarriageCall call{static_cast<uint8_t>(cSide), std::atof(cWord(1).c_str()), std::atof(cWord(2).c_str())};
                call.For = acAccount;
                cIsDone = aWar.OrderCarriage(call, acAccount, why);
            }
            if (!cIsDone)
                Say(static_cast<uint8_t>(cSide), "Refused", "No prison carriage: " + why + ".");
        }
        else if (cWhat == "point") // "point <place> <x> <y> [for]": who is trained there from now on goes there, for that place. "point <place> off"
        {
            const size_t cPlace = PlaceOf(cWord(1));
            std::string why = "that place isn't yours";
            if (cPlace < kNowhere && Owns(aWar, static_cast<uint8_t>(cSide), cPlace) && cWord(2) == "off")
                aWar.DropPoint(static_cast<uint8_t>(cSide), cPlace);
            else if (cPlace < kNowhere && Owns(aWar, static_cast<uint8_t>(cSide), cPlace) && cWord(2) == "then") // "point <place> then <x> <y> [for]"
            {
                if (!aWar.AddToPoint(static_cast<uint8_t>(cSide), cPlace, std::atof(cWord(3).c_str()), std::atof(cWord(4).c_str()), why, cWord(5).empty() ? BattleRoad::kPlaces : PlaceOf(cWord(5))))
                    Say(static_cast<uint8_t>(cSide), "Refused", "They can't go on there: " + why + ".");
            }
            else if (cPlace >= kNowhere || !Owns(aWar, static_cast<uint8_t>(cSide), cPlace) || !aWar.SetPoint(static_cast<uint8_t>(cSide), cPlace, std::atof(cWord(2).c_str()), std::atof(cWord(3).c_str()), acAccount, why, cWord(4).empty() ? BattleRoad::kPlaces : PlaceOf(cWord(4))))
                Say(static_cast<uint8_t>(cSide), "Refused", "Nobody can gather there: " + why + ".");
        }
        else if (cWhat == "train" && cWord(1) == "cancel") // "train cancel <place> [count]": who isn't trained yet, for all of their gold
        {
            const size_t cPlace = PlaceOf(cWord(2));
            std::string why = "that place isn't yours";
            const uint32_t cBack = cPlace < kNowhere && Owns(aWar, static_cast<uint8_t>(cSide), cPlace) ? aWar.CancelTraining(static_cast<uint8_t>(cSide), cPlace, cWord(3).empty() ? 1000u : cNumber(3), why) : 0u;
            if (!cBack)
                Say(static_cast<uint8_t>(cSide), "Refused", "Nothing to take back: " + why + ".");
        }
        else if (cWhat == "autoq") // "autoq <place.place..|all> <so many of each kind, one round>|off|usual": they are trained over and over
        {
            std::vector<size_t> places;
            if (cWord(1) == "all")
            {
                for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
                {
                    if (Owns(aWar, static_cast<uint8_t>(cSide), i))
                        places.push_back(i);
                }
            }
            else
            {
                std::istringstream names(cWord(1));
                for (std::string name; places.size() < BattleRoad::kPlaces && std::getline(names, name, '.');)
                {
                    if (const size_t cPlace = PlaceOf(name); cPlace != kNowhere && Owns(aWar, static_cast<uint8_t>(cSide), cPlace))
                        places.push_back(cPlace);
                }
            }
            War::Kinds men{};
            std::istringstream list(cWord(2));
            std::string item;
            for (size_t i = 0; i < men.size() && std::getline(list, item, ','); ++i)
                men[i] = static_cast<uint16_t>(std::clamp(std::atoi(item.c_str()), 0, 50));
            std::string why;
            if (!aWar.SetQueue(static_cast<uint8_t>(cSide), places, men, cWord(2) == "usual", acAccount, why))
                Say(static_cast<uint8_t>(cSide), "Refused", "Nothing to train there: " + why + ".");
            for (const size_t cPlace : places)
                m_paused[cPlace] = aWar.IsPaused(cPlace);
        }
        else if (cWhat == "endless") // "endless on|off": random soldiers without end while the side is in a raid
            aWar.SetEndless(static_cast<uint8_t>(cSide), cWord(1) == "on", acAccount);
        else if (cWhat == "save") // "save <gold>": so much stays in the chest whatever the barracks would train. 0 = no more
            aWar.SaveUp(static_cast<uint8_t>(cSide), std::atof(cWord(1).c_str()));
        else if (cWhat == "train") // "train <kind or -> <count>": paid from the side's gold on top of what trains by itself
        {
            std::string done;
            const bool cDone = TrainMore(aWar, static_cast<uint8_t>(cSide), cWord(1) == "-" ? -1 : KindNamed(cWord(1)), std::clamp<uint32_t>(cNumber(2), 1, 50), done, Owns(aWar, static_cast<uint8_t>(cSide), PlaceOf(cWord(3))) ? PlaceOf(cWord(3)) : kNowhere);
            if (!cDone || !done.empty())
                Say(static_cast<uint8_t>(cSide), cDone ? "Train" : "Refused", cDone ? done : "No more soldiers: " + done + ".");
        }
        else if (cWhat == "mind") // "mind <goes> <mercy> <folk> <heads>": for everybody of the side. Without the last one it stays as it was
            aWar.SetMind(static_cast<uint8_t>(cSide), MindOf(cNumber(1), cNumber(2), cNumber(3), cWord(4).empty() ? static_cast<uint32_t>(aWar.ToldMind(static_cast<uint8_t>(cSide)).Heads) : cNumber(4)), acAccount);
        else if (cWhat == "feed") // "feed <army> <count> <place or ->": men out of the barracks who run after him and are his then
        {
            std::string why;
            std::vector<uint32_t> orders;
            const uint32_t cMen = aWar.FeedMen(static_cast<uint8_t>(cSide), static_cast<uint32_t>(std::strtoul(cWord(1).c_str(), nullptr, 10)), std::min<uint32_t>(cNumber(2), 250), cWord(3).empty() || cWord(3) == "-" ? BattleRoad::kPlaces : PlaceOf(cWord(3)), acAccount, orders, why);
            for (const uint32_t cOrder : orders)
                m_asked[cOrder] = acAccount;
            if (!cMen)
                Say(static_cast<uint8_t>(cSide), "Refused", "No more men for him: " + why + ".");
            else if (cMen < cNumber(2))
                Say(static_cast<uint8_t>(cSide), "Train", std::to_string(cMen) + " men go to him, more can't leave their barracks or be led by him.");
        }
        else if (cWhat == "wait" || cWhat == "march") // "wait <army> <hours>", "march <army> <place,place,..>": to a commander who is out
        {
            const auto cArmy = static_cast<uint32_t>(std::strtoul(cWord(1).c_str(), nullptr, 10));
            const auto cOurs = aWar.CommandersOf(static_cast<uint8_t>(cSide));
            if (std::none_of(cOurs.begin(), cOurs.end(), [&](const War::Commander& acOne) { return acOne.Army == cArmy && acOne.Side == cSide; }))
                Say(static_cast<uint8_t>(cSide), "Refused", "Nobody of yours is out there by that name any more.");
            else
            {
                std::string why, line = acLine;
                // One place: straight there. More of them: each of them is taken. Unless it's said otherwise at the end of the line
                War::BattlePlan::On takes{};
                const bool cIsTold = TakesAtEnd(line, takes);
                const auto path = PlacesOf(Rest(line, 2, 300), ',', War::kMostVia);
                if (!cIsTold)
                    takes = path.size() - (path.size() > 1 && path[path.size() - 2] >= BattleRoad::kInto) > 1 ? War::BattlePlan::On::kInvade : War::BattlePlan::On::kMarch;
                const uint32_t cOrder = cWhat == "wait" ? aWar.WaitHere(cArmy, std::clamp<uint32_t>(cNumber(2), 1, 12), acAccount, why) : aWar.MoveTo(cArmy, path, acAccount, why, takes);
                if (cOrder)
                    m_asked[cOrder] = acAccount;
                else
                    Say(static_cast<uint8_t>(cSide), "Refused", "Your commander can't do that: " + why + ".");
            }
        }
        else if (cWhat == "folk" && cWord(1) == "men") // "folk men 12.40.41 go|stay <x> <y> <z>", "... house <door:plugin>", "... follow <number or me>", "... work"
        {
            std::istringstream said(acLine);
            std::string word, list, does, why;
            said >> word >> word >> list >> does;
            std::vector<uint32_t> numbers;
            std::istringstream parts(list);
            for (std::string part; numbers.size() < 60 && std::getline(parts, part, '.');)
            {
                if (!part.empty() && part.size() < 6 && part.find_first_not_of("0123456789") == std::string::npos)
                    numbers.push_back(static_cast<uint32_t>(std::stoul(part)));
            }
            std::optional<War::FolkMan> order = War::FolkMan{};
            bool isRight = !numbers.empty();
            if (does == "work")
                order.reset();
            else if (does == "go" || does == "stay")
            {
                order->Does = does == "go" ? 0 : 1;
                isRight = isRight && said >> order->X >> order->Y >> order->Z && std::abs(order->X) < 1e6f && std::abs(order->Y) < 1e6f && std::abs(order->Z) < 1e6f;
            }
            else if (does == "house")
            {
                order->Does = 2;
                order->Door = Rest(acLine, 4, 100);
                isRight = isRight && order->Door.find(':') != std::string::npos && order->Door.find('|') == std::string::npos;
            }
            else if (does == "follow" && said >> word)
            {
                order->Does = 3;
                order->After = word == "me" ? 0x10000 + apPlayer->GetId() : static_cast<uint32_t>(std::strtoul(word.c_str(), nullptr, 10)) & 0xFFFF;
            }
            else
                isRight = false;
            const size_t cTold = isRight ? aWar.TellMen(static_cast<uint8_t>(cSide), numbers, order, why) : 0;
            if (!cTold)
                Say(static_cast<uint8_t>(cSide), "Refused", "Villagers: " + (why.empty() ? std::string("nobody understands that order") : why) + ".");
        }
        else if (cWhat == "folk") // "folk <place> house", "folk <place> work", "folk <place> go <other place>": the villagers, never guards or soldiers
        {
            const size_t cPlace = PlaceOf(cWord(1)), cTo = PlaceOf(cWord(3));
            const std::string cDoes = cWord(2);
            std::string why;
            if (cPlace == kNowhere || (cDoes == "go" && cTo == kNowhere) || (cDoes != "house" && cDoes != "work" && cDoes != "go"))
                why = "nobody knows that place";
            else
                aWar.TellFolk(static_cast<uint8_t>(cSide), cPlace, cDoes == "house" ? War::kFolkIn : cDoes == "work" ? War::kFolkBack : static_cast<uint8_t>(cTo), why);
            if (!why.empty())
                Say(static_cast<uint8_t>(cSide), "Refused", "Villagers: " + why + ".");
            else
                Say(static_cast<uint8_t>(cSide), "Villagers", std::string("The villagers of ") + War::NameOf(cPlace) + (cDoes == "house" ? " go into their houses and stay there." : cDoes == "work" ? " go back to their day." : std::string(" go to ") + War::NameOf(cTo) + "."));
        }
        else if (cWhat == "rally")
            Rallying(aWar, acAccount, words);
        else if (cWhat == "squad")
            Squads(aWar, acAccount, words);
        else if (cWhat == "muster") // "muster <place> <road guards too> <place,place,..>": everybody of a place to war, along that way
        {
            const size_t cFrom = PlaceOf(cWord(1));
            std::string why;
            if (cFrom == kNowhere || !Owns(aWar, static_cast<uint8_t>(cSide), cFrom))
                Say(static_cast<uint8_t>(cSide), "Refused", "That place isn't yours.");
            else if (!aWar.Muster(static_cast<uint8_t>(cSide), static_cast<uint8_t>(cFrom), cWord(2) != "0", PlacesOf(Rest(acLine, 3, 300), ',', War::kMostVia), acAccount, why))
                Say(static_cast<uint8_t>(cSide), "Refused", std::string(War::NameOf(cFrom)) + " isn't called to war: " + why + ".");
        }
        else if (cWhat == "tribute" || cWhat == "answer" || cWhat == "sendgold" || cWhat == "paytax" || cWhat == "relation" || cWhat == "askjoin" || cWhat == "treaty" || cWhat == "worldwar" || cWhat == "vote" || cWhat == "thief" || cWhat == "prisoner")
        {
            const auto cDone = Treat(aWar, static_cast<uint8_t>(cSide), acAccount, cWhat, cWord(1), cWord(2), cWord(3), cWord(4));
            if (*cDone.first)
                Say(static_cast<uint8_t>(cSide), cDone.first, cDone.second);
        }
        else if (cWhat == "jailbreak") // "jailbreak <place> on|off": an attack on it goes for the prisoners
        {
            if (const size_t cPlace = PlaceOf(cWord(1)); cPlace != kNowhere)
                aWar.GoForPrisoners(static_cast<uint8_t>(cSide), cPlace, cWord(2) != "off", acAccount);
        }
        else if (cWhat == "captives" || cWhat == "market")
            Captive(aWar, acAccount, acLine);
        else if (cWhat == "bird")
        {
            std::string why;
            if (!KnowsBird(War::Missive{}, static_cast<size_t>(Which(kBirdAsks, cWord(1)))))
                return;
            if (!aWar.SendBird(static_cast<uint8_t>(cSide), acAccount, static_cast<War::Missive::Ask>(Which(kBirdAsks, cWord(1))), cWord(2) == "-" ? -1 : KindNamed(cWord(2)), std::min(cNumber(3), 250u), Rest(acLine, 4, 200), why))
                m_heard.emplace_back(acAccount, "Your bird stays: " + why + ".");
        }
        else if (cWhat == "message" && cWord(1) == "send")
            Write(aWar, acAccount, Rest(acLine, 2, 400).substr(0, Rest(acLine, 2, 400).find(' ')), cWord(3), cWord(4) == "-" ? std::string{} : cWord(4), cWord(5) == "2", Rest(acLine, 6, 240));
        else if (cWhat == "message")
            Settle(aWar, acAccount, cNumber(2), cWord(1));
        else if (cWhat == "courier")
        {
            const size_t cOther = BattleSide::Find(cWord(2));
            if (cOther >= BattleSide::All().size())
                return;
            if (cWord(1) == "help")
            {
                // The place of yours that an army is closest to
                size_t threatened = kNowhere;
                double soonest = 1e30;
                for (const War::Army& army : aWar.GetArmies())
                {
                    const auto cOwner = army.To < kNowhere ? aWar.HolderOf(army.To) : std::nullopt;
                    if (army.Why == War::Purpose::kAttack && cOwner && *cOwner == cSide && aWar.TimeOf(army) < soonest)
                        soonest = aWar.TimeOf(army), threatened = army.To;
                }
                if (threatened >= kNowhere)
                    Say(static_cast<uint8_t>(cSide), "Courier", "Nobody is marching on you now.");
                else
                    Write(aWar, acAccount, cWord(2), "defend", KeyOf(threatened) ? KeyOf(threatened) : "", false, {});
            }
            else
                Courier(aWar, acAccount, cWord(1), static_cast<uint8_t>(cOther));
        }
        else if (const size_t cPlace = PlaceOf(cWord(1)); cPlace != kNowhere && Owns(aWar, static_cast<uint8_t>(cSide), cPlace)) // what an ally trains is his own business
        {
            const uint8_t cHolder = *aWar.HolderOf(cPlace);
            const auto cAt = static_cast<uint8_t>(cPlace);
            if (cWhat == "stance" && m_isBoard && PlaceWhere(acAccount) != cPlace)
            {
                std::erase_if(m_held, [&](const Held& acHeld) { return acHeld.Place == cPlace && !acHeld.Rider; });
                m_held.push_back({static_cast<uint8_t>(cSide), cPlace, acAccount, cWord(2)});
            }
            else if (cWhat == "stance")
                Stance(aWar, acAccount, cPlace, cWord(2));
            else if (cWhat == "gates")
                Gates(aWar, acAccount, cPlace, cWord(2));
            else if (cWhat == "siege")
            {
                std::string why;
                if (!BuildEngine(aWar, cPlace, cWord(2), acAccount, why))
                    Say(static_cast<uint8_t>(cSide), "Refused", std::string("Siege camp of ") + War::NameOf(cPlace) + ": " + why + ".");
            }
            else if (cWhat == "pause")
            {
                m_paused[cPlace] = cWord(2) == "1";
                aWar.SetPaused(cHolder, cAt, cWord(2) == "1");
            }
            else if (cWhat == "want")
            {
                auto mix = aWar.MixAt(cHolder, cAt);
                std::vector<int> wants(mix.size(), 0);
                std::istringstream list(cWord(2));
                std::string item;
                for (size_t i = 0; i < mix.size() && std::getline(list, item, ','); ++i)
                    wants[i] = item == "1";
                // What is wanted comes three times as often, the others still come
                for (size_t i = 0; i < mix.size(); ++i)
                    mix[i] = static_cast<uint8_t>((i >= 4 || i == WarMix::kHorse ? 1 : 4) * (wants[i] ? 3 : 1)); // mages and whoever is dearer come seldom
                if (aWar.SetMix(cHolder, cAt, mix))
                    m_wants[cPlace] = wants;
            }
            else if (cWhat == "commander")
            {
                std::string why;
                if (!aWar.Appoint(cHolder, cAt, why))
                    Say(static_cast<uint8_t>(cSide), "Refused", std::string("No commander for ") + War::NameOf(cPlace) + ": " + why);
            }
        }
    }
    if (m_isBoard) // once, when all of it is told
        return;
    // Every word from the screen is answered at once
    m_viewers[apPlayer->GetId()] = {acAccount, 2};
    Send(aWar, apPlayer, acAccount);
}

std::string WarTable::WagonsOf(uint8_t aSide) const noexcept
{
    std::string list;
    for (const Wagon& wagon : m_wagons)
    {
        if (wagon.Side != aSide)
            continue;
        const std::string cPlace = wagon.Place < BattleRoad::kPlaces && KeyOf(wagon.Place) ? std::string(KeyOf(wagon.Place)) : std::string();
        list += std::string(list.empty() ? "" : ",") + "[" + Json(wagon.Ref) + "," + std::to_string(std::llround(wagon.X)) + "," + std::to_string(std::llround(wagon.Y)) + "," + Json(cPlace) + "," + std::to_string(wagon.Men) + "," + (wagon.IsBroken ? "1" : "0") + "]";
    }
    return "\"wagons\":[" + list + "],";
}

std::string WarTable::MarketOf(War& aWar, uint8_t aSide) const noexcept
{
    std::string out = HeldBy(aWar, aSide);
    if (out.empty())
        return out;
    const auto cPlace = [](size_t aPlace) { return KeyOf(aPlace) ? std::string(KeyOf(aPlace)) : std::string(); };
    std::string rides;
    for (const Carriage& carriage : m_carriages)
    {
        if (carriage.Side != aSide && carriage.Of != aSide)
            continue;
        rides += std::string(rides.empty() ? "" : ",") + "{\"from\":" + Json(cPlace(carriage.From)) + ",\"to\":" + Json(cPlace(carriage.To)) + ",\"side\":" + Json(SideKey(carriage.Side)) + ",\"of\":" + Json(SideKey(carriage.Of)) + ",\"n\":" + std::to_string(carriage.Men) + ",\"left\":" + std::to_string(std::llround(std::max(0., carriage.Seconds))) + "}";
    }
    out += "\"carriages\":[" + rides + "],";
    if (!m_blocks.List)
        return out;
    std::string blocks;
    for (const Blocks::Row& row : m_blocks.List())
    {
        if (row.Side != aSide && row.Of != aSide)
            continue;
        static constexpr const char* s_is[] = {"waits", "brought", "now"};
        blocks += std::string(blocks.empty() ? "" : ",") + "{\"id\":" + std::to_string(row.Id) + ",\"at\":" + Json(cPlace(row.City)) + ",\"of\":" + Json(SideKey(row.Of)) + ",\"n\":" + std::to_string(row.Count) + ",\"hour\":" + std::to_string(row.Hour) + ",\"left\":" + std::to_string(row.Left) + ",\"crowd\":" + std::to_string(row.Crowd) +
                  ",\"is\":\"" + s_is[std::min<size_t>(row.Is, 2)] + "\"" + (row.Side == aSide ? "" : ",\"theirs\":1") + "}";
    }
    return out + "\"executions\":[" + blocks + "],";
}

void WarTable::Captive(War& aWar, const std::string& acAccount, const std::string& acLine) noexcept
{
    std::istringstream line(acLine);
    std::string what, how, fourth, fifth;
    uint32_t id = 0;
    line >> what >> how >> id >> fourth >> fifth;
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const auto cCount = static_cast<uint32_t>(std::clamp(std::strtol(fourth.c_str(), nullptr, 10), 0l, 1000l));
    std::string why;
    if (what == "captives" && how == "spare")
    {
        if (!m_blocks.Spare || !m_blocks.Spare(id, cSide, acAccount))
            why = "that's too late, or they aren't yours";
    }
    else if (what == "captives" && how == "execute")
    {
        // <group> <count> <city> <hour or now>
        std::string hour;
        line >> hour;
        const size_t cCity = PlaceOf(fifth);
        std::optional<uint8_t> of;
        size_t at = kNowhere;
        [&](auto& aAny) {
            if constexpr (kHasMarket<std::decay_t<decltype(aAny)>>)
            {
                for (const auto& group : aAny.GetCaptiveGroups(cSide))
                {
                    if (group.Id == id && group.Soldiers)
                        of = group.Of, at = group.Place;
                }
            }
        }(aWar);
        if (!m_blocks.Plan)
            why = "there's no block in any city yet";
        else if (!of)
            why = "they aren't there any more";
        else if (cCity != at)
            why = std::string("they have to be held in the city where it happens, these are in ") + War::NameOf(at);
        else
            why = m_blocks.Plan(cSide, cCity, *of, std::clamp(cCount, 1u, 6u), hour == "now" ? -1 : static_cast<int>(std::clamp(std::strtol(hour.c_str(), nullptr, 10), 0l, 23l)), acAccount);
    }
    else
        why = OrderCaptives(aWar, cSide, acAccount, what, how, id, cCount, fifth);
    if (!why.empty())
        Say(cSide, "Refused", why + ".");
}

void WarTable::Tick(War& aWar, const std::vector<Player*>& acPlayers) noexcept
{
    if (++m_leaders >= kLeadersEvery)
    {
        m_leaders = 0;
        Leaders(aWar);
    }
    Tell(aWar, acPlayers);
    WatchSeats(aWar);
    std::set<uint8_t> atTable; // leaders don't trade over the head of a player of theirs who is here
    for (const auto& [account, side] : m_members)
    {
        if (m_online.contains(account))
            atTable.insert(side);
    }
    TellOfCaptives(aWar, std::move(atTable), [&](uint8_t aSide, const std::string& acTag, const std::string& acText) { Say(aSide, acTag, acText); });
    std::erase_if(m_platoons, [&](const auto& acEntry) { return !m_online.contains(acEntry.first); });
    WatchReports(aWar);
    WatchHeld(aWar);
    WatchGuests(aWar);
    WatchLetters(aWar, acPlayers);
    std::erase_if(m_seen, [&](const auto& acEntry) { return !m_online.contains(acEntry.first); });
    std::erase_if(m_boards, [&](const auto& acEntry) { return !m_online.contains(acEntry.first); });
    std::erase_if(m_sent, [&](const auto& acEntry) { return std::none_of(aWar.GetArmies().begin(), aWar.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.Id == acEntry.first; }); });
    std::erase_if(m_viewers, [&](const auto& acEntry) { return std::none_of(acPlayers.begin(), acPlayers.end(), [&](const Player* apPlayer) { return apPlayer->GetId() == acEntry.first; }); });
    for (Player* pPlayer : acPlayers)
    {
        const auto it = m_viewers.find(pPlayer->GetId());
        if (it == m_viewers.end() || --it->second.Wait > 0)
            continue;
        it->second.Wait = 1; // they lead their men on it as it happens (31/12 14:48)
        Send(aWar, pPlayer, it->second.Account);
    }
}

void WarTable::Tell(War& aWar, const std::vector<Player*>& acPlayers) noexcept
{
    m_online.clear();
    std::map<std::string, Player*> players;
    for (Player* pPlayer : acPlayers)
        players[Account(*pPlayer)] = pPlayer;
    for (const auto& [account, pPlayer] : players)
        m_online.insert(account);

    const auto& issued = aWar.GetIssued();
    std::erase_if(m_told, [&](const auto& acEntry) { return !issued.contains(acEntry.first); });
    for (const auto& [id, order] : issued)
    {
        const War::Command& command = order.Cmd;
        const auto it = command.To.empty() ? players.end() : players.find(command.To);
        if (it == players.end() || command.From >= kNowhere || command.Target >= kNowhere)
            continue;
        const int cState = static_cast<int>(order.Status);
        const auto cTold = m_told.find(id);
        if (cTold != m_told.end() && cTold->second == cState)
            continue;
        const bool cIsNew = cTold == m_told.end();
        m_told[id] = cState;
        const std::string cWhere = War::NameOf(command.Target), cBy = command.Player.empty() ? std::string("Your leader") : command.Player == command.To ? std::string("You") : command.Player;
        std::string text;
        if (order.Status == War::Status::kDone)
            text = "Your order is carried out: " + cWhere + ".";
        else if (order.Status == War::Status::kLost)
            text = "Your order for " + cWhere + " has failed" + (order.Why.empty() ? std::string{} : ": " + order.Why) + ".";
        else if (cIsNew)
            text = cBy + (cBy == "You" ? " take " : " orders you: take ") + std::to_string(command.Count) + " men from " + War::NameOf(command.From) + " and " + Words(command.What) + " " + cWhere + ". They wait for you there, 15 minutes at most.";
        else
            text = "Your order for " + cWhere + " has changed" + (order.Why.empty() ? std::string{} : ": " + order.Why) + ".";
        NotifyChatMessageBroadcast chat{};
        chat.MessageType = ChatMessageType::kSystemMessage;
        chat.PlayerName = "War";
        chat.ChatMessage = text.c_str();
        it->second->Send(chat);
    }
}

static std::string Fits(std::string aText) noexcept
{
    for (const std::string_view cList : {"\"log\":[", "\"reports\":[", "\"letters\":[", "\"leaders\":[", "\"officers\":["})
    {
        if (aText.size() <= 65000)
            break;
        const size_t cAt = aText.find(cList);
        if (cAt == std::string::npos)
            continue;
        const size_t cFrom = cAt + cList.size();
        size_t i = cFrom;
        for (int depth = 1, inText = 0; i < aText.size(); ++i)
        {
            const char c = aText[i];
            if (inText)
            {
                if (c == '\\')
                    ++i;
                else if (c == '"')
                    inText = 0;
            }
            else if (c == '"')
                inText = 1;
            else if (c == '[' || c == '{')
                ++depth;
            else if ((c == ']' || c == '}') && --depth == 0)
                break;
        }
        if (i < aText.size())
            aText.erase(cFrom, i - cFrom);
    }
    return aText;
}

void WarTable::Send(War& aWar, Player* apPlayer, const std::string& acAccount) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = ChatMessageType::kSystemMessage;
    chat.PlayerName = "WarTable";
    chat.ChatMessage = Fits(State(aWar, acAccount)).c_str();
    apPlayer->Send(chat);
}

// Which kinds a side can train at all, once there is a table that says so
static std::string TrainsOf([[maybe_unused]] uint8_t aSide) noexcept
{
#if __has_include(<Structs/WarBalance.h>)
    std::string all;
    for (size_t i = 0; i < kKindCount; ++i)
    {
        if (WarBalance::CanTrain(aSide, static_cast<int>(i)))
            all += (all.empty() ? "" : ",") + Json(std::string(kKinds[i]));
    }
    return ",\"trains\":[" + all + "]";
#else
    return {};
#endif
}

// What this side calls whom: the kinds of soldiers that have a name of their own, and who leads how many
static std::string RanksOf(uint8_t aSide) noexcept
{
    using namespace WarRanks;
    const std::pair<const char*, const char*> cNames[] = {{"recruit", Of(aSide, kRecruit)}, {"soldier", Of(aSide, kSoldier)}, {"elite", Of(aSide, kElite)}, {"captain", Of(aSide, kCommander)}, {"general", Of(aSide, kGeneral)}, {"second", Of(aSide, kSecond)}, {"leader", Of(aSide, kLeader)}, {"special", WarBalance::kSpecialName[aSide][0]}, {"other", WarBalance::kSpecialName[aSide][1]}};
    std::string all;
    for (const auto& name : cNames)
        all += std::string(all.empty() ? "{" : ",") + "\"" + name.first + "\":" + Json(name.second);
    return all + "}";
}

std::string WarTable::State(War& aWar, const std::string& acAccount) const noexcept
{
    const War::ByHand cHand(aWar); // so many can go as he can send
    const auto& sides = BattleSide::All();
    const int cMine = SideOf(acAccount);
    const auto cWhole = [](double aValue) { return std::to_string(static_cast<long long>(std::max(0., std::floor(aValue)))); };
    const auto cIsMine = [&](size_t aPlace) { return cMine >= 0 && Owns(aWar, static_cast<uint8_t>(cMine), aPlace); };
    const auto cIsAllied = [&](size_t aPlace) { return cMine >= 0 && IsAllied(aWar, static_cast<uint8_t>(cMine), aPlace); };

    std::string captains; // players of this side who signed up as commanders
    bool isCaptain = false;
    if (cMine >= 0)
    {
        for (const std::string& account : aWar.PlayerCommanders(static_cast<uint8_t>(cMine)))
        {
            isCaptain = isCaptain || account == acAccount;
            captains += std::string(captains.empty() ? "" : ",") + "{\"name\":" + Json(account) + ",\"online\":" + (m_online.contains(account) ? "true" : "false") + "}";
        }
    }

    std::string out = "{\"me\":{\"name\":" + Json(acAccount) + ",\"side\":" + (cMine < 0 ? std::string("null") : Json(SideKey(static_cast<uint8_t>(cMine)))) + ",\"commander\":" + (isCaptain ? "true" : "false") + ",\"role\":\"" + WarSeats::NameOf(RoleOf(acAccount)) + "\"" + (cMine < 0 || aWar.HomeCityOf(static_cast<uint8_t>(cMine)) >= BattleRoad::kPlaces ? std::string() : ",\"home\":" + Json(KeyOf(aWar.HomeCityOf(static_cast<uint8_t>(cMine))))) + "},\"captains\":[" + captains + "],";
    if (cMine >= 0)
        out += SeatsOf(aWar, static_cast<uint8_t>(cMine), acAccount);

    // Everybody's men: at home in their places and on the road
    std::vector<double> soldiers(sides.size(), 0.);
    for (size_t place = 0; place < kNowhere; ++place)
    {
        if (const auto cHolder = aWar.HolderOf(place); cHolder && KeyOf(place) && *cHolder < sides.size())
            soldiers[*cHolder] += Men(aWar, place);
    }
    for (const War::Army& army : aWar.GetArmies())
    {
        if (army.Side < sides.size())
            soldiers[army.Side] += army.Left.value_or(army.Walk.GetAlive());
    }

    // How long a courier needs to each leader
    const auto cRide = [&](uint8_t aSide) -> std::string {
        const size_t cSeat = cMine >= 0 && aSide != cMine ? aWar.SeatOf(aSide) : kNowhere;
        const size_t cFrom = cSeat < kNowhere ? StableOf(aWar, static_cast<uint8_t>(cMine), cSeat) : kNowhere;
        const double cSeconds = cFrom < kNowhere && m_riders.Time ? m_riders.Time(static_cast<uint8_t>(cMine), cFrom, cSeat) : -1.;
        return cSeconds < 0. ? std::string{} : ",\"ride\":" + cWhole(cSeconds);
    };
    out += "\"sides\":{";
    for (uint8_t side = 0; side < sides.size(); ++side)
    {
        std::string allies, enemies;
        for (uint8_t other = 0; other < sides.size(); ++other)
        {
            if (other == side)
                continue;
            const auto cHow = aWar.GetRelation(side, other);
            if (cHow == War::Relation::kAlly)
                allies += (allies.empty() ? "" : ",") + Json(SideKey(other));
            else if (cHow == War::Relation::kEnemy)
                enemies += (enemies.empty() ? "" : ",") + Json(SideKey(other));
        }
        const char* cpHow = cMine < 0 ? "neutral" : side == cMine ? "own" : aWar.GetRelation(static_cast<uint8_t>(cMine), side) == War::Relation::kAlly ? "ally" : aWar.GetRelation(static_cast<uint8_t>(cMine), side) == War::Relation::kEnemy ? "enemy" : "neutral";
        const bool cIsOpen = !m_isHidden || (cMine >= 0 && (side == cMine || aWar.GetRelation(static_cast<uint8_t>(cMine), side) == War::Relation::kAlly || m_sight.IsOpen(static_cast<uint8_t>(cMine), side)));
        out += (side ? "," : "") + Json(SideKey(side)) + ":{" + (side == cMine ? "\"saves\":" + cWhole(aWar.SavesOf(side)) + "," : std::string{}) + (cIsOpen ? "\"gold\":" + cWhole(aWar.GetTreasury().Of(side).Chest) + ",\"soldiers\":" + cWhole(soldiers[side]) + "," : std::string{}) + "\"relation\":\"" + cpHow + "\",\"ranks\":" + RanksOf(side) + TrainsOf(side) + (cIsOpen && !aWar.HasAnyRange(side) ? ",\"lacks\":[\"bow\",\"horse\"]" : "") + cRide(side) + CourtJson(aWar, side) + ",\"allies\":[" + allies + "],\"enemies\":[" + enemies + "]}";
    }

    // Who is alive, as the map says it too
    const auto cMost = [&](size_t aPlace) -> uint32_t {
        return [&](auto& aAny) -> uint32_t {
            if constexpr (requires { aAny.PeopleMost(size_t{}); })
                return static_cast<uint32_t>(aAny.PeopleMost(aPlace));
            else
                return aAny.PeopleOf(aPlace);
        }(aWar);
    };
    const auto cWarned = [&](const War::Army& acArmy) { return cMine >= 0 && std::any_of(acArmy.Told.begin(), acArmy.Told.end(), [&](const std::string& acName) { return std::equal(acName.begin(), acName.end(), acAccount.begin(), acAccount.end(), [](unsigned char aOne, unsigned char aOther) { return std::tolower(aOne) == std::tolower(aOther); }); }) && acArmy.To < kNowhere && (Owns(aWar, static_cast<uint8_t>(cMine), acArmy.To) || IsAllied(aWar, static_cast<uint8_t>(cMine), acArmy.To)); };
    const auto cSpied = cMine >= 0 ? Watched(aWar, static_cast<uint8_t>(cMine)) : std::set<size_t>{};
    std::map<size_t, bool> warns; // what the side knows to be attacked: true now, false soon
    for (const War::Army& army : aWar.GetArmies())
    {
        if (army.Is > War::State::kSiege || army.Why != War::Purpose::kAttack || (m_isHidden && (cMine < 0 || !(cWarned(army) || Sees(aWar, static_cast<uint8_t>(cMine), army)))))
            continue;
        const auto cWarn = [&](size_t aPlace, bool aIsNow) {
            if (aPlace < kNowhere && aWar.HolderOf(aPlace) != army.Side)
                warns[aPlace] = warns[aPlace] || aIsNow;
        };
        cWarn(army.To, army.Is == War::State::kSiege);
        // What comes after that only their own side can know, and whoever has a spy with their leader
        if (cMine >= 0 && (army.Side == cMine || aWar.GetRelation(static_cast<uint8_t>(cMine), army.Side) == War::Relation::kAlly || m_sight.IsOpen(static_cast<uint8_t>(cMine), army.Side)))
        {
            cWarn(army.Then, false);
            for (const uint8_t cPlace : army.Via)
                cWarn(cPlace, false);
        }
    }
    if (cMine >= 0)
    {
        for (const auto& [account, path] : aWar.GetPaths())
        {
            for (const uint8_t cPlace : path.Places)
            {
                if (path.Side == cMine && aWar.HolderOf(cPlace) != path.Side)
                    warns.try_emplace(cPlace, false);
            }
        }
    }
    out += "},\"places\":{";
    bool first = true;
    for (size_t place = 0; place < kNowhere; ++place)
    {
        const char* cpKey = KeyOf(place);
        const auto cHolder = aWar.HolderOf(place);
        if (!cpKey || !cHolder || *cHolder >= sides.size())
            continue;
        const BattleMuster* pPost = BattleMuster::At(place);
        const auto cAt = static_cast<uint8_t>(place);
        const bool cIsVillage = pPost->Is == BattleMuster::Kind::kVillage, cIsTown = place < BattleGround::All().size() || cIsVillage;
        const bool cIsSeen = !m_isHidden || (cMine >= 0 && Sees(aWar, static_cast<uint8_t>(cMine), place));
        const bool cIsSpied = !cIsMine(place) && !cIsAllied(place) && cSpied.contains(place);
        const uint32_t cThere = Men(aWar, place);
        out += (first ? "" : ",") + Json(cpKey) + ":{\"owner\":" + Json(SideKey(*cHolder)) ;
        // What stands there now, or what somebody of theirs saw the last time, or nothing (31/12: that's what spies are for)
        if (const auto cLast = cIsSeen || cMine < 0 ? std::nullopt : aWar.LastSeen(static_cast<uint8_t>(cMine), place); cIsSeen)
            out += ",\"men\":" + std::to_string(cThere) + ",\"seen\":0";
        else if (cLast)
            out += ",\"men\":" + std::to_string(cLast->Men) + ",\"seen\":" + cWhole(cLast->Seconds);
        if (const auto it = warns.find(place); it != warns.end())
            out += std::string(",\"warn\":\"") + (it->second ? "attacked\"" : "soon\"");
        first = false;
        out += ",\"cap\":" + std::to_string(MostAt(aWar, place)); out += ",\"size\":" + std::to_string(static_cast<int>(SizeOfPlace(place)));
        // Who is there now, slaves too, and how many belong there. Of every place, unlike the soldiers (31/12/2026)
        if (cIsTown && aWar.TownAt(place))
            out += ",\"folk\":" + std::to_string(aWar.PeopleOf(place) + aWar.GetCaptives().CountSettled(place) + aWar.GetCaptives().CountSlaves(place)) + ",\"folkMost\":" + std::to_string(cMost(place) + aWar.GetCaptives().CountSettled(place));
        if (const auto it = aWar.GetFolkOrders().find(cAt); it != aWar.GetFolkOrders().end() && (cIsMine(place) || cIsAllied(place)))
        {
            if (it->second.Where == War::kFolkIn)
                out += ",\"indoors\":1";
            else if (it->second.Where < War::kFolkBack && KeyOf(it->second.Where))
                out += ",\"folkat\":" + Json(KeyOf(it->second.Where));
        }
        if (cIsMine(place) && SpyGold(aWar))
            out += ",\"spies\":" + std::to_string(SpiesAt(aWar, static_cast<uint8_t>(cMine), place));
        if (const War::Meeting* pPoint = cIsMine(place) ? aWar.PointOf(static_cast<uint8_t>(cMine), place) : nullptr)
        {
            const Hideout* pCave = Hideout::Get(pPoint->Cave); // the mark stands there, they leave the road for it
            out += ",\"point\":[" + std::to_string(static_cast<long>(pCave ? pCave->X : pPoint->X)) + "," + std::to_string(static_cast<long>(pCave ? pCave->Y : pPoint->Y)) + "]";
            if (pPoint->Aim < kNowhere && KeyOf(pPoint->Aim))
                out += ",\"aim\":" + Json(KeyOf(pPoint->Aim));
            std::string then;
            for (const auto& [x, y] : aWar.ThenSpots(*pPoint))
                then += std::string(then.empty() ? "[" : ",[") + std::to_string(static_cast<long>(x)) + "," + std::to_string(static_cast<long>(y)) + "]";
            if (!then.empty())
                out += ",\"then\":[" + then + "]";
        }
        if (cIsSeen) // what stands there and what it earns is theirs to know
        {
            out += ",\"barracks\":" + std::to_string(aWar.BarracksOf(static_cast<size_t>(pPost - BattleMuster::All().data())));
            if (aWar.HasRange(place))
                out += ",\"range\":1";
            out += ",\"income\":" + cWhole(cIsTown ? aWar.TaxOf(place) * 24. : 0.);
            if (cIsTown && aWar.TownAt(place))
                out += ",\"gpm\":" + std::to_string(std::lround(10. * aWar.GoldPerMinute(place)) / 10.);
        }
        if (cIsSeen)
            out += WorksOf(aWar, place, cIsMine(place));
        if (cIsSpied) // whom he sees there
        {
            const auto cKinds = aWar.MenByKind(*cHolder, cAt);
            out += ",\"kinds\":[";
            for (size_t i = 0; i < cKinds.size(); ++i)
                out += (i ? "," : "") + std::to_string(cKinds[i]);
            out += "],\"commanders\":" + std::to_string(aWar.CommandersAt(*cHolder, cAt));
        }
        if (cIsMine(place) || cIsAllied(place))
        {
            const Reserve cReserve = ReserveOf(aWar, place);
            out += ",\"ready\":" + std::to_string(cReserve.Idle) + ",\"patrol\":" + std::to_string(cReserve.Patrol);
            if (cIsAllied(place) && !cReserve.WhyNot.empty())
                out += ",\"no\":" + Json(cReserve.WhyNot);
            const auto cKinds = aWar.MenByKind(*cHolder, cAt);
            const auto cNext = aWar.NextOf(*cHolder, cAt);
            out += ",\"kinds\":[";
            for (size_t i = 0; i < cKinds.size(); ++i)
                out += (i ? "," : "") + std::to_string(cKinds[i]);
            out += "],\"commanders\":" + std::to_string(aWar.CommandersAt(*cHolder, cAt)) + ",\"need\":" + std::to_string(aWar.CommandersNeeded(*cHolder, cAt)) + (cIsMine(place) ? ",\"loose\":" + std::to_string(aWar.LooseMenAt(*cHolder, cAt)) : std::string{});
            if (cIsMine(place))
            {
                const auto cMen = aWar.MenAt(*cHolder, cAt);
                out += ",\"home\":" + std::to_string(cMen.InBarracks) + ",\"onpatrol\":" + std::to_string(cMen.OnPatrol) + ",\"atcheck\":" + std::to_string(cMen.AtCheckpoints) + ",\"free\":[";
                for (size_t i = 0; i < cMen.Free.size(); ++i)
                    out += (i ? "," : "") + std::to_string(cMen.Free[i]);
                out += "]";
            }
            if (!cIsMine(place))
            {
                out += "}";
                continue;
            }
            if (const War::Coming cComing = aWar.ComingAt(*cHolder, cAt); cComing.Men)
                out += ",\"more\":" + std::to_string(cComing.Men) + ",\"morekind\":\"" + kKinds[cComing.Kind] + "\",\"morenext\":" + cWhole(std::ceil(cComing.Seconds)) + ",\"moredone\":" + cWhole(std::floor(cComing.Done * 100.));
            if (const uint32_t cMade = aWar.MadeAt(place))
                out += ",\"made\":" + std::to_string(cMade);
            if (cNext.seconds >= 0.)
                out += ",\"next\":" + cWhole(std::ceil(cNext.seconds)) + ",\"done\":" + cWhole(std::floor(cNext.done * 100.)) + (cNext.broke ? ",\"broke\":1" : "") + ",\"queue\":[\"" + (cNext.kind >= 0x10 && cNext.kind <= 0x12 ? kKinds[cNext.kind - 0x10 + 6] : kQueued[cNext.kind & 7]) + "\"]";
            if (const auto it = m_paused.find(place); it != m_paused.end() && it->second)
                out += ",\"paused\":true";
            if (const War::AutoQueue* pQueue = cIsMine(place) ? aWar.QueueOf(static_cast<uint8_t>(cMine), place) : nullptr)
            {
                std::string men;
                for (const uint16_t cCount : pQueue->Men)
                    men += (men.empty() ? "" : ",") + std::to_string(cCount);
                out += ",\"autoq\":[" + men + "]";
            }
            else if (cIsMine(place) && aWar.IsPaused(place))
                out += ",\"autoq\":\"off\"";
            if (const auto it = m_stances.find(place); it != m_stances.end())
                out += ",\"stance\":" + Json(it->second);
            if (const auto it = m_wants.find(place); it != m_wants.end())
            {
                out += ",\"want\":[";
                for (size_t i = 0; i < it->second.size(); ++i)
                    out += (i ? "," : "") + std::to_string(it->second[i]);
                out += "]";
            }
        }
        out += "}";
    }

    // Armies on their way, and what is under attack
    std::string armies, attacks;
    std::map<std::pair<size_t, uint8_t>, std::pair<double, uint32_t>> comes; // place and side: how soon, how many
    for (const War::Army& army : aWar.GetArmies())
    {
        if (army.Is > War::State::kSiege || army.To >= kNowhere || !KeyOf(army.To))
            continue;
        const uint32_t cMen = army.Left.value_or(army.Walk.GetAlive());
        const bool cIsSeen = !m_isHidden || (cMine >= 0 && Sees(aWar, static_cast<uint8_t>(cMine), army));
        if (!cMen || !(cIsSeen || cWarned(army)))
            continue;
        if (army.Why == War::Purpose::kAttack)
        {
            const double cIn = army.Is == War::State::kSiege ? 0. : aWar.TimeOf(army);
            auto [it, isNew] = comes.try_emplace({army.To, army.Side}, cIn, 0u);
            it->second.first = std::min(it->second.first, cIn);
            it->second.second += cIsSeen ? cMen : (cMen + 5) / 10 * 10;
        }
        if (!cIsSeen)
            continue; // that they come is known, not where they are
        const auto cHead = army.Walk.IsOn() ? army.Walk.Head() : std::nullopt;
        std::string trail, ahead = Json(KeyOf(army.To));
        for (const size_t cPlace : army.Trail)
        {
            if (const char* cpKey = KeyOf(cPlace))
                trail += (trail.empty() ? "" : ",") + Json(cpKey);
        }
        if (const char* cpKey = army.From < kNowhere ? KeyOf(army.From) : nullptr)
            trail += (trail.empty() ? "" : ",") + Json(cpKey);
        // Where the others go after that is their secret
        const bool cIsOpen = !m_isHidden || (cMine >= 0 && (army.Side == cMine || aWar.GetRelation(static_cast<uint8_t>(cMine), army.Side) == War::Relation::kAlly || m_sight.IsOpen(static_cast<uint8_t>(cMine), army.Side)));
        if (const char* cpKey = cIsOpen && army.Then < kNowhere ? KeyOf(army.Then) : nullptr)
            ahead += "," + Json(cpKey);
        armies += std::string(armies.empty() ? "" : ",") + "{\"id\":" + std::to_string(army.Id) + ",\"side\":" + Json(SideKey(army.Side)) + ",\"n\":" + std::to_string(cMen) + ",\"trail\":[" + trail + "],\"ahead\":[" + ahead + "]";
        // A checkpoint is where they go, not the end of that road
        const War::Meeting* const pPoint = cIsOpen && army.Is == War::State::kMarch && !army.Works.empty() ? aWar.MeetingAt(army.Works.front()) : nullptr;
        const Hideout* const pCave = pPoint ? Hideout::Get(pPoint->Cave) : nullptr;
        if (pPoint)
            armies += ",\"goal\":[" + std::to_string(static_cast<long>(pCave ? pCave->X : pPoint->X)) + "," + std::to_string(static_cast<long>(pCave ? pCave->Y : pPoint->Y)) + "]" + (army.IsWorking ? ",\"stays\":1" : "");
        if (const Hideout* const pIn = cIsOpen ? aWar.HidesIn(army) : nullptr)
            armies += ",\"x\":" + std::to_string(static_cast<long>(pIn->X)) + ",\"y\":" + std::to_string(static_cast<long>(pIn->Y));
        else if (cHead)
            armies += ",\"x\":" + std::to_string(static_cast<long>(cHead->X)) + ",\"y\":" + std::to_string(static_cast<long>(cHead->Y));
        if (cIsOpen) // what they are, shown under their banner (Max: "showing all unit types")
        {
            const auto cSorts = WarMix::Of(WarMix::IsEmpty(army.Mix) ? WarMix::Usual(army.Side) : army.Mix, cMen);
            std::string sorts;
            for (const double cOne : cSorts)
                sorts += (sorts.empty() ? "" : ",") + std::to_string(std::lround(cOne));
            armies += ",\"mix\":[" + sorts + "]";
        }
        // Their rams and trebuchets, drawn beside the banner (Max: "Siege rams don't seem to spawn out on the map like other units")
        if constexpr (requires { army.Engines[1]; })
        {
            if (cIsOpen && (army.Engines[0] || army.Engines[1]))
                armies += ",\"engines\":[" + std::to_string(army.Engines[0]) + "," + std::to_string(army.Engines[1]) + "]";
        }
        armies += "}";
    }
    for (const auto& [at, what] : comes)
        attacks += std::string(attacks.empty() ? "" : ",") + "{\"at\":" + Json(KeyOf(at.first)) + ",\"by\":" + Json(SideKey(at.second)) + ",\"eta\":" + cWhole(what.first) + ",\"att\":" + std::to_string(what.second) + ",\"def\":" + std::to_string(!m_isHidden || (cMine >= 0 && Sees(aWar, static_cast<uint8_t>(cMine), at.first)) ? Men(aWar, at.first) : (Men(aWar, at.first) + 5) / 10 * 10) + "}";

    std::string paths; // of players who go themselves, from the own side and its allies
    for (const auto& [account, path] : aWar.GetPaths())
    {
        if (cMine < 0 || (path.Side != cMine && aWar.GetRelation(static_cast<uint8_t>(cMine), path.Side) != War::Relation::kAlly))
            continue;
        std::string places;
        for (const uint8_t cPlace : path.Places)
            places += (places.empty() ? "" : ",") + Json(KeyOf(cPlace) ? KeyOf(cPlace) : "");
        paths += std::string(paths.empty() ? "" : ",") + "{\"who\":" + Json(account) + ",\"side\":" + Json(SideKey(path.Side)) + (account == acAccount ? ",\"mine\":true" : "") + ",\"places\":[" + places + "]}";
    }

    // Orders: the player's own side and, from their leader, what he does himself
    std::string orders, news, duty;
    if (cMine >= 0)
    {
        std::vector<std::string> mine, leader;
        for (const auto& [id, issued] : aWar.GetIssued())
        {
            const War::Command& command = issued.Cmd;
            const auto cAsker = m_asked.find(id);
            const bool cIsMine = command.Player == acAccount || (cAsker != m_asked.end() && cAsker->second == acAccount);
            const bool cIsOurs = command.Side == cMine || cIsMine;
            if (!cIsOurs || command.From >= kNowhere || command.Target >= kNowhere || !KeyOf(command.From) || !KeyOf(command.Target))
                continue;
            const int cGate = GateWord(command.What);
            static constexpr const char* s_gates[] = {": shut the gates", ": open the gates", ": everybody comes in"};
            const std::string cText = cGate >= 0 ? War::NameOf(command.Target) + std::string(s_gates[cGate]) : std::to_string(command.Count) + " men, " + (command.From == command.Target ? std::string{} : std::string(War::NameOf(command.From)) + " → ") + War::NameOf(command.Target) + ", " + Words(command.What) + (command.To.empty() ? std::string{} : ", led by " + command.To);
            const char* cpState = issued.Status == War::Status::kChanged ? "changed" : issued.Status == War::Status::kDone ? "done" : issued.Status == War::Status::kLost ? "lost" : "accepted";
            // What this player was told to do themselves
            if (command.To == acAccount && (issued.Status == War::Status::kAccepted || issued.Status == War::Status::kChanged))
                duty += std::string(duty.empty() ? "" : ",") + "{\"at\":" + Json(KeyOf(command.Target)) + ",\"from\":" + Json(KeyOf(command.From)) + ",\"what\":\"" + Words(command.What) + "\",\"men\":" + std::to_string(command.Count) + ",\"by\":" + Json(command.Player) + ",\"why\":" + Json(issued.Why) + "}";
            if (command.Player.empty() && !cIsMine)
                leader.push_back("{\"tag\":\"Leader\",\"text\":" + Json(cText + (issued.Why.empty() ? std::string{} : ". " + issued.Why)) + "}");
            else
                mine.push_back(std::string("{\"state\":\"") + cpState + "\",\"text\":" + Json(cText) + ",\"why\":" + Json(issued.Why) + "}");
        }
        for (size_t i = 0; i < mine.size() && i < 12; ++i)
            orders += (i ? "," : "") + mine[mine.size() - 1 - i];
        int count = 0;
        for (const News& item : m_news)
        {
            if (item.Side == cMine && count++ < 10)
                news += std::string(news.empty() ? "" : ",") + "{\"tag\":" + Json(item.Tag) + ",\"text\":" + Json(item.Text) + "}";
        }
        for (size_t i = 0; i < leader.size() && i < 8; ++i)
            news += std::string(news.empty() ? "" : ",") + leader[leader.size() - 1 - i];
    }

    std::string prices;
    const std::string cPrice = cWhole(cMine >= 0 ? aWar.GetTreasury().PriceOf(static_cast<uint8_t>(cMine)) : 0.);
    for (const char* cpKind : std::span(kKinds).first(kKindCount))
        prices += std::string(prices.empty() ? "" : ",") + "\"" + cpKind + "\":" + cPrice;
    if (const uint32_t cSpy = SpyGold(aWar))
        prices += ",\"spy\":" + std::to_string(cSpy);

    out = out + "}," + (cMine < 0 ? std::string{} : EnginesOf(aWar) + SpiesOf(aWar, static_cast<uint8_t>(cMine)) + HeldList(aWar, static_cast<uint8_t>(cMine)) + TrainState(aWar, static_cast<uint8_t>(cMine)) + RoutesOf(aWar, static_cast<uint8_t>(cMine)) + MarketOf(aWar, static_cast<uint8_t>(cMine)) + WagonsOf(static_cast<uint8_t>(cMine)) + TableOf(aWar, acAccount) + ",") + std::string(m_isHidden ? "\"hidden\":true," : "") + "\"paths\":[" + paths + "],\"armies\":[" + armies + "],\"attacks\":[" + attacks + "],\"orders\":[" + orders + "],\"duty\":[" + duty + "],\"log\":[" + news + "],\"prices\":{" + prices + "}" + (cMine < 0 ? std::string{} : ",\"letters\":[" + LettersOf(aWar, acAccount) + "]," + PlansOf(aWar, static_cast<uint8_t>(cMine)) + "," + ReportsOf(aWar, static_cast<uint8_t>(cMine), acAccount, isCaptain) + "," + LeadersOf(aWar, static_cast<uint8_t>(cMine)) + "," + MoreOf(aWar, static_cast<uint8_t>(cMine), acAccount));
    // The message can't be longer than 65000. What is seen on the map takes the room that is left
    if (m_sightText && out.size() < 62000)
        out += ",\"sight\":" + m_sightText(acAccount, 64000 - out.size());
    return out + "}";
}
