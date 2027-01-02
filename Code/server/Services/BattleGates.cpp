#include <Services/BattleService.h>

#include <Services/WorldStoreService.h>

#include <GameServer.h>
#include <ChatMessageTypes.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyGates.h>
#include <Messages/RequestGate.h>
#include <World.h>
#if __has_include(<Services/RuinService.h>)
#include <Services/RuinService.h>
#include <Structs/Building.h>
#define TOGETHER_STONES_BREAK 1
#endif

#include <algorithm>
#include <cmath>
#include <sstream>

// The gates of War in the world: who stands in front of one, who pushes a ram, what the players' blows do, and what every player's game
// shows. Gates has the rules, WarGates.cpp the war's part
namespace
{
constexpr const char* kSkyrim = "Skyrim.esm";
constexpr uint32_t kTamriel = 0x3C;
constexpr float kAtGate = 480.f;      // from the spot in front of it, whoever hacks at it
constexpr float kAtRam = 450.f;       // from its middle, whoever pushes it
constexpr float kReaches = 380.f;     // whoever hacks at a ram
constexpr float kShoots = 2600.f;     // and shoots at it from the wall
constexpr double kHacksRam = 1., kShootsRam = 0.2;  // a second, each of them: two minutes of everybody at it wreck a ram
constexpr uint32_t kHackers = 8, kShooters = 20;
constexpr float kKnows = 16000.f;     // from a gate, a player is told how it stands
constexpr float kSwings = 1200.f;     // a player's sword doesn't, an arrow goes further
constexpr float kArrows = 9000.f;
constexpr float kOfThePlace = 12000.f; // this close to its middle, a soldier belongs to the place (the bell)
constexpr double kTellsAgain = 5.;
constexpr double kStoneFlies = 4.;    // seconds, the games show it for so long
constexpr float kStoneOnBarracks = 200.f, kStoneOnHouse = 600.f;
constexpr float kRamOnHouse = 300.f;
// what stands in the lane of a rolling ram, once the house code has this
template <class T> [[maybe_unused]] void TrampleAt(T& aRuin, size_t aPlace, float aX, float aY, float aZ, uint8_t aSide)
{
    if constexpr (requires { aRuin.Trample(aPlace, aX, aY, aZ, aSide); })
        aRuin.Trample(aPlace, aX, aY, aZ, aSide);
}
constexpr uint32_t kAtTrebuchet = 3;  // men who are seen at one
constexpr float kAtBell = 800.f;      // from the bell, whoever pulls it

Console::Setting bGates{"Battles:bGates", "The gates of cities can be shut and have to be broken, with rams too", true};
Console::Setting bRams{"Battles:bRams", "Siege camps outside the cities build battering rams that armies bring to shut gates", false}; // off until a ram has been seen at work on a gate
Console::Setting uGateHolds{"Battles:uGateHolds", "What a city's gate holds, a settlement's half of it. One soldier does 1 a second", 3600u};
Console::Setting uRamHolds{"Battles:uRamHolds", "What a battering ram holds", 1500u};
Console::Setting uRamBlow{"Battles:uRamBlow", "What a battering ram does to a gate every 4 seconds", 240u};
Console::Setting uGateMends{"Battles:uGateMends", "Minutes until a broken gate stands again", 10u};

float Flat(const Battle::Spot& acA, const CityGate::Point& acB) noexcept
{
    return std::hypot(acA.X - static_cast<float>(acB.X), acA.Y - static_cast<float>(acB.Y));
}

} // namespace

void BattleService::WatchGates() noexcept
{
    Gates& gates = m_war.GetGates();
    Gates::Rules rules = gates.GetRules();
    rules.IsOn = bGates;
    rules.HasRams = bRams;
    rules.City = std::clamp(uGateHolds.value_as<uint32_t>(), 100u, 1000000u);
    rules.Town = rules.City / 2.;
    rules.Ram = std::clamp(uRamHolds.value_as<uint32_t>(), 50u, 1000000u);
    rules.Blow = std::min(uRamBlow.value_as<uint32_t>(), 100000u);
    rules.Rebuilds = std::clamp(uGateMends.value_as<uint32_t>(), 1u, 1000u) * 60.;
    gates.SetRules(rules);
    const auto cGates = CityGate::All();
    for (size_t i = 0; i < cGates.size(); ++i)
    {
        // A city that is a world of its own has its loading door there, that can't be shut
        const bool cIsOpen = cGates[i].Place >= BattleGround::All().size() || WorldOf(cGates[i].Place) == IdOf(kSkyrim, kTamriel);
        // A settlement the war doesn't know yet has no gates, and hidden ones don't count until they're raised
        const bool cIsKnown = cGates[i].Place < BattleRoad::kPlaces && (!cGates[i].Hides || gates.IsRaised(cGates[i].Place));
        gates.SetThere(i, cIsKnown && cIsOpen && IdOf(cGates[i].cpPlugin, cGates[i].FormId));
    }

    // The bell: the gates shut once most of the place's soldiers are behind the walls (1/1/2027), and stay shut while it is in force
    for (const size_t cPlace : gates.Waiting())
    {
        const auto cHolder = m_war.HolderOf(cPlace);
        if (!cHolder || !BattleGround::Has(cPlace))
            continue;
        const auto& cMiddle = BattleGround::Of(cPlace).Middle;
        uint32_t all = 0, in = 0;
        for (const Someone& one : m_everybody)
        {
            // Those a player leads stay with their player
            if (!one.IsSoldier || one.IsDead || one.IsPlayer || one.IsConjured || one.IsLed || one.IsOfPlatoon || one.Side != *cHolder || one.World != IdOf(kSkyrim, kTamriel) ||
                std::hypot(one.At.X - cMiddle.X, one.At.Y - cMiddle.Y) > kOfThePlace)
                continue;
            ++all;
            in += CityGate::IsWalledIn(cPlace, one.At.X, one.At.Y);
        }
        if (all && in >= static_cast<uint32_t>(std::ceil(all * gates.GetRules().ShutsWhenIn - 1e-9)))
        {
            spdlog::info("Gates: {} of {} soldiers are in at place {}, the gates shut", in, all, cPlace);
            gates.ShutNow(cPlace);
        }
    }
    for (const size_t cPlace : gates.Manned())
    {
        if (m_war.IsRung(cPlace))
            gates.Keep(cPlace);
    }

    std::set<size_t> watched;
    for (const auto& [city, clash] : m_clashes)
    {
        if (clash.Fight.IsOn())
            watched.insert(city);
    }
    m_war.SetWatched(watched);

    for (const size_t cPlace : watched)
    {
        m_war.BringRams(cPlace);
        const auto cHolder = m_war.HolderOf(cPlace);
        std::set<uint8_t> attackers;
        for (const Share& share : m_clashes.at(static_cast<uint8_t>(cPlace)).Attackers)
            attackers.insert(share.Side);
        // Everybody around, once: which side of the fight they're on
        struct One
        {
            Battle::Spot At;
            bool IsAttacker{}, IsPlayer{};
        };
        std::vector<One> around;
        for (const Someone& one : m_everybody)
        {
            if (one.IsDead || !one.IsSoldier || CityOf(one) != cPlace)
                continue;
            around.push_back({one.At, !IsDefender(one.Tag), false});
        }
        for (const Watcher& player : m_players)
        {
            const int cSide = m_table.SideOf(player.Account);
            const bool cIsTheirs = cHolder && cSide >= 0 && (cSide == *cHolder || m_war.GetRelation(static_cast<uint8_t>(cSide), *cHolder) == War::Relation::kAlly);
            if (player.World == IdOf(kSkyrim, kTamriel) && !cIsTheirs)
                around.push_back({player.At, true, true}); // whoever isn't theirs can lend a hand
        }
        for (const CityGate& acGate : CityGate::Of(cPlace))
        {
            const size_t cIndex = acGate.GetIndex();
            if (gates.Of(cIndex).Is != Gates::State::kShut)
                continue;
            // The players' own blows count by themselves
            const auto cMen = std::count_if(around.begin(), around.end(), [&](const One& acOne) { return acOne.IsAttacker && !acOne.IsPlayer && acGate.IsOutside(acOne.At.X, acOne.At.Y) && Flat(acOne.At, acGate.Outside) < kAtGate; });
            gates.Hack(cIndex, static_cast<uint32_t>(cMen), 1.);
        }
        struct Pushed
        {
            uint32_t Id{}, Hands{};
            double Hurts{};
        };
        std::vector<Pushed> rams;
        for (const Gates::Ram& ram : gates.GetRams())
        {
            const CityGate& cGate = cGates[ram.Gate];
            if (cGate.Place != cPlace || ram.Is >= Gates::Ram::Doing::kDone)
                continue;
            const CityGate::Point cAt = cGate.Along(ram.Way);
            uint32_t hands = 0, hackers = 0, shooters = 0;
            for (const One& one : around)
            {
                const float cFar = Flat(one.At, cAt);
                hands += one.IsAttacker && cFar < kAtRam;
                hackers += !one.IsAttacker && cFar < kReaches;
                shooters += !one.IsAttacker && cFar >= kReaches && cFar < kShoots;
            }
            rams.push_back({ram.Id, hands, std::min(hackers, kHackers) * kHacksRam + std::min(shooters, kShooters) * kShootsRam});
        }
        for (const Pushed& ram : rams)
        {
            gates.SetHands(ram.Id, ram.Hands);
            gates.TakeRam(ram.Id, ram.Hurts);
        }
    }
}

std::optional<CityGate::Point> BattleService::GateInTheWay(size_t aPlace) const noexcept
{
    const auto cGates = CityGate::Of(aPlace);
    return m_war.GetGates().IsShut(aPlace) ? std::optional(cGates.front().Outside) : std::nullopt;
}

void BattleService::OnGate(const PacketEvent<RequestGate>& acMessage) noexcept
{
    const RequestGate& cPacket = acMessage.Packet;
    const auto cWho = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == acMessage.pPlayer; });
    if (cWho == m_players.end() || cWho->World != IdOf(kSkyrim, kTamriel))
        return;
    if (cPacket.With == RequestGate::kRing)
    {
        const CityGate::Bell* pBell = CityGate::BellOf(cPacket.Gate);
        if (!bGates || !pBell || Flat(cWho->Here, pBell->At) > kAtBell)
            return;
        const size_t cPlace = pBell->Place;
        const auto cSay = [&](std::string aText) {
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = kSystemMessage;
            chat.PlayerName = "Bell";
            chat.ChatMessage = aText.c_str();
            cWho->pPlayer->Send(chat);
        };
        const int cSide = m_table.SideOf(cWho->Account);
        const auto cHolder = m_war.HolderOf(cPlace);
        if (cHolder && cSide != *cHolder && !(cSide >= 0 && m_war.GetRelation(static_cast<uint8_t>(cSide), *cHolder) == War::Relation::kAlly))
            return cSay("This bell answers to those who hold " + std::string(War::NameOf(cPlace)) + ".");
        if (m_war.GetGates().At(cPlace).Rings > 0.)
            return;
        std::string whyNot;
        if (cHolder)
            m_war.RingRetreat(cPlace, cWho->Name, whyNot);
        else
            m_war.GetGates().Ring(cPlace);
        if (!whyNot.empty())
            return cSay("The bell stays silent: " + whyNot + ".");
        cSay("The bell of " + std::string(War::NameOf(cPlace)) + " rings.");
        return;
    }
    if (cPacket.With >= static_cast<uint8_t>(Gates::Hit::kCount))
        return;
    Gates& gates = m_war.GetGates();
    const auto cWith = static_cast<Gates::Hit>(cPacket.With);
    const float cReach = cWith == Gates::Hit::kArrow || cWith == Gates::Hit::kSpell || cWith == Gates::Hit::kFire ? kArrows : kSwings;
    const double cDamage = std::min(cPacket.Damage, 10000u);
    if (cPacket.Ram >= NotifyGates::kTrebIds && cPacket.Ram < NotifyGates::kCampIds)
    {
        const uint32_t cArmy = cPacket.Ram - NotifyGates::kTrebIds;
        const auto it = m_war.GetTrebuchets().find(cArmy);
        const CityGate::StoneSpot* pSpot = it == m_war.GetTrebuchets().end() ? nullptr : CityGate::StoneSpotOf(it->second.Place);
        if (pSpot && Flat(cWho->Here, pSpot->At) < cReach)
            m_war.StrikeTrebuchet(cArmy, cDamage * (cWith == Gates::Hit::kFire ? 2. : 1.));
        return;
    }
    if (cPacket.Ram >= NotifyGates::kPostIds)
        return OnTowerHit(*cWho, cPacket.Ram - NotifyGates::kPostIds, cWith, cDamage, cReach);
    if (cPacket.Ram)
    {
        const Gates::Ram* pRam = gates.FindRam(cPacket.Ram);
        if (pRam && Flat(cWho->Here, CityGate::All()[pRam->Gate].Along(pRam->Way)) < cReach)
            gates.StrikeRam(cPacket.Ram, cWith, cDamage);
        return;
    }
    if (cPacket.Gate < CityGate::All().size() && Flat(cWho->Here, CityGate::All()[cPacket.Gate].At) < cReach)
    {
        if (gates.Strike(cPacket.Gate, cWho->Account, cWith, cDamage) <= 0. || gates.Bites(cPacket.Gate) >= 1.)
            return;
        // Told once a minute at most
        static std::map<std::string, double> s_told;
        const auto [it, isNew] = s_told.try_emplace(cWho->Account, Now());
        if (!isNew && Now() - it->second < 60.)
            return;
        it->second = Now();
        NotifyChatMessageBroadcast chat{};
        chat.MessageType = kSystemMessage;
        chat.PlayerName = "Gate";
        chat.ChatMessage = CityGate::All()[cPacket.Gate].IsWall ? "This wall is too strong for swords and spells: a battering ram or the stones of a trebuchet bring it down." : "These gates are too strong for swords and spells: only a battering ram gets through in good time.";
        cWho->pPlayer->Send(chat);
    }
}

void BattleService::TellGates() noexcept
{
    const Gates& cAll = m_war.GetGates();
    std::erase_if(m_gatesTold, [&](const auto& acTold) { return std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Id == acTold.first; }); });
    for (const Watcher& player : m_players)
    {
        NotifyGates notify{};
        const int cSide = m_table.SideOf(player.Account);
        for (size_t i = 0; i < CityGate::All().size(); ++i)
        {
            const CityGate& cGate = CityGate::All()[i];
            const Gates::Gate& cIs = cAll.Of(i);
            if (!cAll.GetRules().IsOn || !cIs.IsThere || Flat(player.At, cGate.At) > kKnows)
                continue;
            const auto cHolder = m_war.HolderOf(cGate.Place);
            const bool cIsEnemy = cHolder && cSide >= 0 && cSide != *cHolder && m_war.GetRelation(static_cast<uint8_t>(cSide), *cHolder) == War::Relation::kEnemy;
            uint8_t flags = cAll.At(cGate.Place).Rings > 0. ? NotifyGates::kRings : 0;
            if (cAll.MayPass(i, player.Account, false, cIsEnemy))
                flags |= NotifyGates::kLetsIn;
            notify.Gates.push_back({static_cast<uint8_t>(i), static_cast<uint8_t>(cIs.Is), flags, static_cast<uint32_t>(std::ceil(std::clamp(cIs.Health, 0., 1.) * 1000.)), static_cast<uint32_t>(cAll.HoldsOf(i))});
        }
        for (const Gates::Ram& ram : cAll.GetRams())
        {
            const size_t cPlace = CityGate::All()[ram.Gate].Place;
            const auto cHouse = cAll.At(cPlace).HasHouse && !CityGate::All()[ram.Gate].On.empty() ? m_war.BarracksAt(cPlace) : std::nullopt;
            const auto cStands = static_cast<uint32_t>(cHouse ? std::ceil(std::clamp(cHouse->Health / std::max(cHouse->Most, 1.), 0., 1.) * 1000.) : 0.);
            if (Flat(player.At, CityGate::All()[ram.Gate].Along(ram.Way)) < kKnows)
                notify.Rams.push_back({ram.Id, static_cast<uint8_t>(ram.Gate), ram.Side, static_cast<uint8_t>(ram.Is), static_cast<uint32_t>(std::ceil(ram.Health * 1000.)), static_cast<uint32_t>(ram.Way), static_cast<uint32_t>(std::abs(ram.Speed)), ram.Speed < 0., ram.Hands, ram.Blows, cStands});
        }
        // A finished one stands in its camp. Its Gate is the place then
        for (const CityGate::Camp& acCamp : CityGate::Camps())
        {
            if (!cAll.GetRules().HasRams)
                break;
            const size_t place = acCamp.Place;
            const auto cCamp = m_war.SiegeCampAt(place);
            if (cCamp && cCamp->Ready[0] && Flat(player.At, cCamp->At) < kKnows)
                notify.Rams.push_back({NotifyGates::kCampIds + static_cast<uint32_t>(place), static_cast<uint8_t>(place), m_war.HolderOf(place).value_or(0), NotifyGates::kInCamp, 1000, 0, 0, false, 0, 0, 0});
        }
        for (const size_t cPlace : cAll.GetRaised())
            notify.Raised.push_back(static_cast<uint8_t>(cPlace));
        for (const auto& [army, one] : m_war.GetTrebuchets())
        {
            const CityGate::StoneSpot* pSpot = CityGate::StoneSpotOf(one.Place);
            if (!pSpot || Flat(player.At, pSpot->At) > kKnows)
                continue;
            const auto it = m_stoneAims.find(army);
            const CityGate::Point cAim = it == m_stoneAims.end() ? pSpot->At : it->second;
            notify.Rams.push_back({NotifyGates::kTrebIds + army, static_cast<uint8_t>(one.Place), one.Side, NotifyGates::kTrebuchet, static_cast<uint32_t>(std::ceil(std::clamp(one.Health, 0., 1.) * 1000.)), static_cast<uint32_t>(cAim.X), static_cast<uint32_t>(cAim.Y), false, kAtTrebuchet, one.Stones, static_cast<uint32_t>(cAim.Z)});
        }
        // In the camps: one that's ready, or being made (IsBack, its health is how far they are)
        for (const CityGate::Camp& acCamp : CityGate::Camps())
        {
            const size_t place = acCamp.Place;
            const CityGate::StoneSpot* pSpot = CityGate::StoneSpotOf(place);
            const auto cCamp = m_war.SiegeCampAt(place);
            const bool cIsBuilt = cCamp && cCamp->Ready[1], cIsBuilding = cCamp && cCamp->Builds == War::Engine::kTrebuchet;
            if (!pSpot || !pSpot->HasYard() || !(cIsBuilt || cIsBuilding) || Flat(player.At, pSpot->Yard) > kKnows)
                continue;
            const auto cDone = static_cast<uint32_t>(cIsBuilt ? 1000 : std::clamp(1000. - cCamp->Seconds / 600. * 1000., 1., 999.));
            notify.Rams.push_back({NotifyGates::kYardIds + static_cast<uint32_t>(place), static_cast<uint8_t>(place), m_war.HolderOf(place).value_or(0), NotifyGates::kTrebuchet, cDone, 0, 0, !cIsBuilt, kAtTrebuchet, 0, 0});
        }
        for (const CityGate::Bell& acBell : CityGate::Bells())
        {
            const auto cChime = m_chimes.find(acBell.Place);
            const bool cIsChimed = cChime != m_chimes.end() && cChime->second > Now();
            if (Flat(player.At, acBell.At) < kKnows && (cIsChimed || (cAll.GetRules().IsOn && cAll.At(acBell.Place).Rings > 0.)))
                notify.Rung.push_back(acBell.Place);
        }
        // A bell: the villagers into the town hall and the soldiers behind the walls, until the danger is over. Where the War Table
        // has sent the villagers to another place, that stands
        std::set<size_t> called;
        for (size_t place = 0; place < BattleRoad::kPlaces && notify.Folk.size() < 180; ++place)
        {
            const auto cHolder = m_war.IsRung(place) ? m_war.HolderOf(place) : std::nullopt;
            if (!cHolder)
                continue;
            notify.Folk.push_back(static_cast<uint8_t>(place)), notify.Folk.push_back(static_cast<uint8_t>(NotifyGates::kGarrison + (*cHolder & 0x1F)));
            const auto cOrder = m_war.GetFolkOrders().find(static_cast<uint8_t>(place));
            if (!m_war.IsCalledIn(place) || (cOrder != m_war.GetFolkOrders().end() && cOrder->second.Where < War::kFolkBack))
                continue;
            notify.Folk.push_back(static_cast<uint8_t>(place)), notify.Folk.push_back(NotifyGates::kFolkHall);
            called.insert(place);
        }
        for (const auto& [place, order] : m_war.GetFolkOrders())
        {
            if (!called.count(place) && notify.Folk.size() < 200)
                notify.Folk.push_back(place), notify.Folk.push_back(order.Where);
        }
        for (const auto& [number, man] : m_war.GetFolkMen())
        {
            // Only those who live around there
            const auto& cHome = BattleGround::Of(Census::Souls()[number].Place).Middle;
            if (std::hypot(player.At.X - cHome.X, player.At.Y - cHome.Y) > 60000.f || notify.Men.size() >= 250)
                continue;
            NotifyGates::Man one{};
            one.Number = number, one.Does = man.Does, one.X = man.X, one.Y = man.Y, one.Z = man.Z, one.After = man.After, one.Door = man.Door.c_str();
            notify.Men.push_back(std::move(one));
        }
        auto& told = m_gatesTold[player.Id];
        if (notify == told.Last && (Now() - told.At < kTellsAgain || (notify.Gates.empty() && notify.Rams.empty() && notify.Raised.empty() && notify.Rung.empty() && notify.Folk.empty() && notify.Men.empty())))
            continue;
        told.Last = notify;
        told.At = Now();
        player.pPlayer->Send(notify);
    }
}

void BattleService::LoadGates() noexcept
{
    std::string text;
    if (WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / "gates.txt", text))
        m_war.ReadGates(text);
}

void BattleService::SaveGates() noexcept
{
    WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "gates.txt", "# Gates, siege camps and rams, see docs/Gates.md\n" + m_war.WriteGates());
}

bool BattleService::RaisesWalls() noexcept
{
    return bGates;
}

// Stones: the server picks what each is for and hurts it when it comes down, the games only show it
void BattleService::ThrowStones() noexcept
{
    const double cNow = Now();
    for ([[maybe_unused]] const Gates::HouseBlow& acBlow : m_war.TakeRammed())
    {
#ifdef TOGETHER_STONES_BREAK
        m_world.ctx().at<RuinService>().HitAt(acBlow.Place, static_cast<float>(acBlow.Head.X), static_cast<float>(acBlow.Head.Y), static_cast<float>(acBlow.Head.Z + 60), kRamOnHouse, false, acBlow.Side);
#endif
    }
    for ([[maybe_unused]] const Gates::HouseBlow& acAt : m_war.TakeRolled())
    {
#ifdef TOGETHER_STONES_BREAK
        TrampleAt(m_world.ctx().at<RuinService>(), acAt.Place, static_cast<float>(acAt.Head.X), static_cast<float>(acAt.Head.Y), static_cast<float>(acAt.Head.Z), acAt.Side);
#endif
    }
    std::erase_if(m_flying, [&](const Flying& acStone) {
        if (cNow < acStone.Lands)
            return false;
        if (acStone.Wall < CityGate::All().size())
        {
            constexpr double kStonesForWall = 3.;
            m_war.GetGates().Take(acStone.Wall, m_war.GetGates().HoldsOf(acStone.Wall) / kStonesForWall + 1.);
            return true;
        }
        if (acStone.IsAtBarracks)
            m_war.HitBarracks(acStone.Place, kStoneOnBarracks, acStone.Side);
#ifdef TOGETHER_STONES_BREAK
        if (acStone.House < Building::All().size())
        {
            const CityGate::Point cAt = Building::All()[acStone.House].At;
            m_world.ctx().at<RuinService>().HitAt(acStone.Place, static_cast<float>(cAt.X), static_cast<float>(cAt.Y), static_cast<float>(cAt.Z), kStoneOnHouse, false, acStone.Side);
        }
#endif
        return true;
    });
    for (const War::Stone& acStone : m_war.TakeStones())
    {
        if (const auto cWalls = CityGate::WallsOf(acStone.Place); m_war.GetGates().IsShut(acStone.Place) && m_random() % 3)
        {
            const auto cWall = std::min_element(cWalls.begin(), cWalls.end(), [&](const CityGate& acA, const CityGate& acB) { return m_war.GetGates().Of(acA.GetIndex()).Health < m_war.GetGates().Of(acB.GetIndex()).Health; });
            if (cWall != cWalls.end() && m_war.GetGates().Of(cWall->GetIndex()).IsThere)
            {
                m_stoneAims[acStone.Army] = cWall->At;
                m_flying.push_back({cNow + kStoneFlies, acStone.Place, acStone.Side, SIZE_MAX, false, cWall->GetIndex()});
                continue;
            }
        }
        const auto cBarracks = m_war.BarracksAt(acStone.Place);
        const bool cHasBarracks = cBarracks && !cBarracks->IsRuined;
        CityGate::Point aim = War::MiddleOf(acStone.Place).value_or(CityGate::Point{});
        size_t house = SIZE_MAX;
        std::vector<size_t> standing;
#ifdef TOGETHER_STONES_BREAK
        const Ruin& cRuin = m_world.ctx().at<RuinService>().Get();
        for (const Building& acHouse : Building::Of(acStone.Place))
        {
            if (cRuin.Of(acHouse.GetIndex()).Is != Building::kRuin)
                standing.push_back(acHouse.GetIndex());
        }
#endif
        // The barracks first, then whatever else stands
        const bool cAtBarracks = cHasBarracks && (standing.empty() || m_random() % 5 < 3);
        if (cAtBarracks)
            aim = cBarracks->At;
#ifdef TOGETHER_STONES_BREAK
        if (!standing.empty())
        {
            house = standing[m_random() % standing.size()];
            if (cAtBarracks) // the house of the barracks, if it is one of these
            {
                house = SIZE_MAX;
                for (const size_t cOne : standing)
                {
                    const CityGate::Point cAt = Building::All()[cOne].At;
                    if (std::hypot(static_cast<double>(cAt.X - aim.X), static_cast<double>(cAt.Y - aim.Y)) < std::max(cBarracks->Wide, 500.))
                        house = cOne;
                }
            }
            if (house != SIZE_MAX)
                aim = Building::All()[house].At;
        }
#endif
        aim.X += static_cast<int32_t>(m_random() % 301) - 150;
        aim.Y += static_cast<int32_t>(m_random() % 301) - 150;
        m_stoneAims[acStone.Army] = aim;
        m_flying.push_back({cNow + kStoneFlies, acStone.Place, acStone.Side, house, cAtBarracks});
    }
    std::erase_if(m_stoneAims, [&](const auto& acAim) { return !m_war.GetTrebuchets().count(acAim.first); });
}

// The Dragonborn snapped his fingers there (or the server window says so): the walls, gates and bell of the place stand
void BattleService::Chime(size_t aPlace) noexcept
{
    if (CityGate::BellOf(aPlace))
        m_chimes[static_cast<uint8_t>(aPlace)] = Now() + 5.;
}

void BattleService::RaiseWalls(size_t aPlace) noexcept
{
    if (!bGates || !m_war.GetGates().Raise(aPlace))
        return;
    const auto cGates = CityGate::Of(aPlace);
    const auto cSwitches = CityGate::Switches();
    const bool cHas = std::any_of(cSwitches.begin(), cSwitches.end(), [&](const CityGate::Switch& acSwitch) { return acSwitch.Place == aPlace; });
    spdlog::info("Gates: the walls of place {} ({}) are raised{}", aPlace, War::NameOf(std::min<size_t>(aPlace, BattleRoad::kPlaces - 1)), cHas ? "" : ", nothing is built there yet");
    SaveIn(1.);
    if (m_isLoaded || !m_world.GetWorldStoreService().IsEnabled())
        return;
    const auto cFile = m_world.GetWorldStoreService().WorldDir() / "gates.txt";
    const std::string cSaid = "raised " + std::to_string(aPlace) + "\n";
    std::string text;
    if (WorldFiles::Read(cFile, text) && ("\n" + text).find("\n" + cSaid) == std::string::npos)
        WorldFiles::Write(cFile, text + (text.empty() || text.ends_with('\n') ? "" : "\n") + cSaid);
}

// /gate                          how everything stands
// /gate <place> shut|open|bell|break|mend, hit <amount>
// /gate <place> ram              one starts at the end of the road
// /gate <place> raise            its hidden walls stand, as if the Dragonborn had been there
// /gate <place> camp             a ram is ready there, for nothing
// /gate <place> stones           every army on its way there has a trebuchet
// /gate push <hands>             all rams have so many for a moment, hurt <amount> all of them
void BattleService::GateCommand(const std::string& acLine) noexcept
{
    const auto out = spdlog::get("ConOut");
    std::istringstream line(acLine);
    std::vector<std::string> words;
    for (std::string word; line >> word;)
        words.push_back(word);
    Gates& gates = m_war.GetGates();
    static constexpr const char* s_states[] = {"open", "shut", "broken"};
    static constexpr const char* s_does[] = {"rolls", "strikes", "is done", "is a wreck"};
    if (words.empty() || words[0] == "list")
    {
        for (size_t i = 0; i < CityGate::All().size(); ++i)
        {
            const CityGate& cGate = CityGate::All()[i];
            const Gates::Gate& cIs = gates.Of(i);
            out->info("{}: {}, {} of {}{}", cGate.cpName, !cIs.IsThere ? (cGate.Hides && !gates.IsRaised(cGate.Place) ? "not raised yet" : "not in this world") : s_states[static_cast<size_t>(cIs.Is)], std::lround(cIs.Health * gates.HoldsOf(i)), std::lround(gates.HoldsOf(i)), gates.At(cGate.Place).Rings > 0. ? ", the bell rings" : "");
        }
        for (const Gates::Ram& ram : gates.GetRams())
            out->info("ram {} of {} at {}: {}, {:.0f}%, {:.0f} of {:.0f}, {} push it, {} blows", ram.Id, BattleSide::All()[ram.Side].cpName, std::string(CityGate::All()[ram.Gate].cpName) + (ram.IsIn ? ", inside" : ""), s_does[static_cast<size_t>(ram.Is)], ram.Health * 100., ram.Way, CityGate::All()[ram.Gate].Length(), ram.Hands, ram.Blows);
        for (const auto& [army, one] : m_war.GetTrebuchets())
            out->info("trebuchet of {} outside {}: {:.0f}%, {} stones thrown", BattleSide::All()[one.Side].cpName, War::NameOf(one.Place), one.Health * 100., one.Stones);
        for (const CityGate::Camp& acCamp : CityGate::Camps())
        {
            const size_t place = acCamp.Place;
            if (const auto cCamp = m_war.SiegeCampAt(place); cCamp && (cCamp->Ready[0] || cCamp->Builds))
                out->info("siege camp of {}: {} rams ready{}", War::NameOf(place), cCamp->Ready[0], cCamp->Builds ? fmt::format(", one is done in {:.0f} s", cCamp->Seconds) : "");
        }
        return;
    }
    const double cAmount = words.size() > 1 ? std::strtod(words.back().c_str(), nullptr) : 0.;
    if (words[0] == "push" || words[0] == "hurt" || words[0] == "roll") // "roll 9000": for trying things out
    {
        std::vector<uint32_t> ids;
        for (const Gates::Ram& ram : gates.GetRams())
            ids.push_back(ram.Id);
        for (const uint32_t cId : ids)
        {
            if (words[0] == "push")
                gates.SetHands(cId, static_cast<uint32_t>(std::clamp(cAmount, 0., 100.)));
            else if (words[0] == "roll")
                gates.Roll(cId, cAmount);
            else
                gates.TakeRam(cId, cAmount);
        }
        return;
    }
    // A place's name can be several words, "the Farm on the Open Grass": everything before the word that says what to do
    static constexpr const char* s_verbs[] = {"shut", "open", "bell", "break", "hit", "mend", "ram", "raise", "camp", "stones"};
    for (size_t i = 1; i < words.size(); ++i)
    {
        if (std::none_of(std::begin(s_verbs), std::end(s_verbs), [&](const char* acpVerb) { return words[i] == acpVerb; }))
            continue;
        for (size_t j = 1; j < i; ++j)
            words[0] += " " + words[j];
        words.erase(words.begin() + 1, words.begin() + static_cast<std::ptrdiff_t>(i));
        break;
    }
    size_t place = War::FindPlace(words[0]);
    if (words[0] == "town" && CityGate::Of(place).empty()) // "town" is also a camp, which has no gate
        place = BattleRoad::kSeat;
    const size_t cPlace = place;
    const auto cGates = CityGate::Of(cPlace);
    if (cGates.empty() || words.size() < 2)
    {
        out->warn("No gate there");
        return;
    }
    std::string whyNot;
    const std::string& cWish = words[1];
    if (cWish == "shut" || cWish == "open")
        m_war.SetGates(cPlace, cWish == "shut", "the server window", whyNot);
    else if (cWish == "bell")
        m_war.RingRetreat(cPlace, "the server window", whyNot);
    else if (cWish == "break" || cWish == "hit")
        gates.Take(cGates[cWish == "break" ? std::min(static_cast<size_t>(std::max(cAmount, 0.)), cGates.size() - 1) : 0].GetIndex(), cWish == "hit" ? cAmount : 1e9); /* push61 */ // break <n>
    else if (cWish == "mend")
    {
        for (const CityGate& acGate : cGates)
            gates.Mend(acGate.GetIndex(), 1.);
    }
    else if (cWish == "ram" && !gates.Bring(cPlace, words.size() > 2 ? static_cast<uint8_t>(std::min<size_t>(static_cast<size_t>(cAmount), BattleSide::All().size() - 1)) : uint8_t{1}))
        whyNot = "no way for a ram";
    else if (cWish == "camp")
        m_war.GiveEngine(cPlace);
    else if (cWish == "stones") // for trying things out: every army on its way there has a trebuchet
    {
        whyNot = "no army goes there";
        for (War::Army& army : m_war.GetArmies())
        {
            if (army.To != cPlace || (army.Is != War::State::kMarch && army.Is != War::State::kSiege))
                continue;
            army.Engines[1] = std::max<uint8_t>(army.Engines[1], 1);
            whyNot.clear();
        }
    }
    else if (cWish == "raise")
        RaiseWalls(cPlace);
    if (!whyNot.empty())
        out->warn("{}", whyNot);
    SaveIn(1.);
}
