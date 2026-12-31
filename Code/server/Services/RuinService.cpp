#include <Services/RuinService.h>

#include <Components.h>
#include <GameServer.h>
#include <Services/BattleService.h>
#include <Services/Settlements.h>
#include <Services/NpcTalkService.h>
#include <Services/WorldMemoryService.h>
#include <Services/WorldPeople.h>
#include <Services/WorldStoreService.h>
#include <World.h>

#include <Events/PlayerEnterWorldEvent.h>
#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/WallEvent.h>
#include <Messages/NotifyRuins.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/RequestRuinHit.h>
#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>

#include <Setting.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>

namespace
{
Console::Setting bRuins{"Battles:bRuins", "Houses and walls can burn and be destroyed, and the people of the place build them again", true};
Console::Setting fRebuildSpeed{"Battles:fRebuildSpeed", "How fast houses and walls are built again. 1 is about 10 minutes for a house with eight people and gold", 1.f};
Console::Setting fRuinHealth{"Battles:fRuinHealth", "How much houses and walls hold, 1 is a house of 3000 and a wall of 4800", 1.f};
Console::Setting bTorches{"Battles:bTorches", "Attackers set houses on fire", true};
Console::Setting bFlee{"Battles:bRuinsFlee", "People get to safety while houses burn or their town is stormed", true};

constexpr const char* kSkyrim = "Skyrim.esm";
constexpr float kSees = 7000.f;        // from here on somebody really stands at a scaffold
constexpr float kFromAround = 6000.f;  // of the middle of the place, who can be fetched to work
constexpr float kAtWork = 160.f;
constexpr float kTorch = 420.f;
constexpr float kDanger = 2500.f;      // so near a burning house nobody stays who has nothing to do there
constexpr size_t kMostFled = 16;       // of one place, so it stays playable
constexpr double kMostDamage = 400.;   // a player in ten seconds
constexpr float kFarthest = 9000.f;    // from a building somebody hits
constexpr auto kWorksFor = 18s;

float Flat(const glm::vec3& acA, float aX, float aY) noexcept
{
    return std::hypot(acA.x - aX, acA.y - aY);
}

bool IsGrownUp(uint32_t aId) noexcept
{
    return std::find(std::begin(kPeople_Skyrim), std::end(kPeople_Skyrim), aId) != std::end(kPeople_Skyrim);
}

// Who lives there now, where the war already counts that
template <class T> double Living(const T& acWar, size_t aPlace) noexcept
{
    if constexpr (requires { acWar.FolkAt(aPlace); })
        return static_cast<double>(acWar.FolkAt(aPlace));
    else
        return static_cast<double>(acWar.PeopleOf(aPlace));
}

// Where the war keeps barracks that lie in ruins (the army's War::SetBarracks), it's told how the real house stands
template <class T> void TellBarracks(T& aWar, size_t aPlace, double aShare) noexcept
{
    if constexpr (requires { aWar.SetBarracks(aPlace, aShare); })
        aWar.SetBarracks(aPlace, aShare);
}
} // namespace

RuinService::RuinService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_ruin(static_cast<uint32_t>(std::chrono::system_clock::now().time_since_epoch().count()))
{
    for (const auto& building : Building::All())
        if (m_places.empty() || m_places.back() != building.Place)
            m_places.push_back(building.Place);
    for (const auto& post : BattleMuster::All())
        for (const auto& door : post.Doors)
            if (const size_t cHouse = Ruin::DoorAt(post.Hold, static_cast<float>(door.At.X), static_cast<float>(door.At.Y)); cHouse < Building::All().size())
            {
                m_ruin.SetBarracks(cHouse);
                m_barracks[post.Hold].push_back(cHouse);
            }
    // A home a player can own burns only on the outside: it never comes down, so nothing of theirs is ever out of reach
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&RuinService::OnUpdate>(this);
    m_enterConnection = aDispatcher.sink<PlayerEnterWorldEvent>().connect<&RuinService::OnEnter>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&RuinService::OnLeave>(this);
    m_hitConnection = aDispatcher.sink<PacketEvent<RequestRuinHit>>().connect<&RuinService::OnHit>(this);
}

std::string RuinService::KeyOf(const GameId& acId) const noexcept
{
    std::string mod;
    return acId && WorldFiles::ModIdToName(m_world, acId.ModId, mod) ? fmt::format("{}_{:x}", mod, acId.BaseId) : std::string();
}

double RuinService::GetBarracksShare(size_t aPlace) const noexcept
{
    const auto it = m_barracks.find(aPlace);
    if (it == m_barracks.end() || it->second.empty())
        return 1.;
    return static_cast<double>(std::count_if(it->second.begin(), it->second.end(), [&](size_t aHouse) { return m_ruin.IsUsable(aHouse); })) / static_cast<double>(it->second.size());
}

const char* RuinService::HitAt(size_t aPlace, float aX, float aY, float aZ, double aDamage, bool aIsFire, uint8_t aSide) noexcept
{
    const size_t cHit = m_ruin.HitAt(aPlace, aX, aY, aZ, aDamage, aIsFire, aSide);
    return cHit < Building::All().size() ? Building::All()[cHit].cpName : nullptr;
}

bool RuinService::IsAnyoneNear(float aX, float aY, float aReach) const noexcept
{
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cCharacter = pPlayer->GetCharacter();
        const auto* pMovement = cCharacter ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
        const auto* pCell = cCharacter ? m_world.try_get<CellIdComponent>(*cCharacter) : nullptr;
        if (pMovement && pCell && pCell->WorldSpaceId && Flat(pMovement->Position, aX, aY) < aReach)
            return true;
    }
    return false;
}

Ruin::Here RuinService::LookAt(size_t aPlace) noexcept
{
    const auto& war = m_world.ctx().at<BattleService>().GetWar();
    Ruin::Here here;
    // Only an attack on this place stops the work. An army that marches past, or one that is stuck on a road
    // nearby, kept a village from ever being built again (30/12)
    here.IsFight = war.IsStormed(aPlace);
    // A quarter of the people have time for it, and every second soldier who stands around there
    here.Hands = std::min(Living(war, aPlace) * .25 + (war.CountDefenders(aPlace) + war.MendersAt(aPlace)) * .5, 24.);
    if (const auto cHolder = war.HolderOf(aPlace); cHolder && war.GetTreasury().IsOn())
        here.HasGold = war.GetTreasury().Of(*cHolder).Chest > 100.;
    else
        here.HasGold = true;
    if (const auto it = m_rain.find(aPlace); it != m_rain.end() && Clock::now() < it->second.second)
        here.Rain = it->second.first;
    return here;
}

void RuinService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_next)
        return;
    m_next = cNow + 1s;
    if (!m_isLoaded)
        Load();
    auto rules = m_ruin.GetRules();
    rules.IsOn = bRuins;
    const double cSpeed = std::clamp(static_cast<double>(fRebuildSpeed.as_float()), .05, 100.), cHealth = std::clamp(static_cast<double>(fRuinHealth.as_float()), .05, 100.);
    const Ruin::Rules cFirst;
    rules.Work = cFirst.Work / cSpeed;
    rules.WallWork = cFirst.WallWork / cSpeed;
    rules.House = cFirst.House * cHealth;
    rules.Mill = cFirst.Mill * cHealth;
    rules.Wall = cFirst.Wall * cHealth;
    m_ruin.SetRules(rules);

    if (!m_sendHome.empty())
    {
        for (const std::string& key : m_sendHome)
            m_world.ctx().at<NpcTalkService>().EndVisit(key);
        m_sendHome.clear();
    }
    for (auto it = m_spent.begin(); it != m_spent.end();)
        it = (it->second -= kMostDamage / 10.) <= 0. ? m_spent.erase(it) : std::next(it);

    WatchOwners();
    ThrowTorches();
    m_ruin.Tick(m_faster, [this](size_t aPlace) { return LookAt(aPlace); });
    Pay();
    for (const auto& [cPlace, cHouses] : m_barracks)
        TellBarracks(m_world.ctx().at<BattleService>().GetWar(), cPlace, GetBarracksShare(cPlace));
    DriveOut();
    PutToWork();
    Flee(); // after those who are wanted for the fire
    Tell();
    if (cNow >= m_saveAt)
        Save();
}

// A place that somebody took while nobody was there to see it doesn't look as if nothing had happened
void RuinService::WatchOwners() noexcept
{
    const auto& war = m_world.ctx().at<BattleService>().GetWar();
    for (const size_t cPlace : m_places)
    {
        const auto cHolder = war.HolderOf(cPlace);
        if (!cHolder)
            continue;
        const auto [it, cIsNew] = m_owners.try_emplace(cPlace, *cHolder);
        if (cIsNew || it->second == *cHolder)
            continue;
        it->second = *cHolder;
        const auto cAt = Building::Of(cPlace).front().At;
        if (!IsAnyoneNear(static_cast<float>(cAt.X), static_cast<float>(cAt.Y), 12000.f))
        {
            m_ruin.Storm(cPlace, .4, *cHolder);
            spdlog::info("Ruins: {} was taken, some of its houses are damaged", War::NameOf(cPlace));
        }
    }
}

// Attackers who stand at a house and have nobody in front of them set it on fire
void RuinService::ThrowTorches() noexcept
{
    const auto cNow = Clock::now();
    if (!bTorches || !bRuins || cNow < m_nextTorch)
        return;
    m_nextTorch = cNow + 5s;
    auto& battles = m_world.ctx().at<BattleService>();
    const auto cView = m_world.view<CharacterComponent, MovementComponent, CellIdComponent>();
    std::set<size_t> done;
    for (const auto cEntity : cView)
    {
        const auto& character = cView.get<CharacterComponent>(cEntity);
        if (character.IsPlayer() || character.IsDead() || character.IsMount() || !NotifySpawnEnemies::IsOurs(character.SpawnTag) || BattleService::IsDefender(character.SpawnTag) || !cView.get<CellIdComponent>(cEntity).WorldSpaceId)
            continue;
        const auto& at = cView.get<MovementComponent>(cEntity).Position;
        for (const size_t cPlace : m_places)
        {
            if (done.contains(cPlace) || !battles.GetWar().IsStormed(cPlace))
                continue;
            for (const auto& building : Building::Of(cPlace))
            {
                const size_t cIndex = building.GetIndex();
                if (building.Is == Building::kWall || building.Is == Building::kProp || m_ruin.Of(cIndex).Fire > 0. || m_ruin.Of(cIndex).Is != Building::kWhole || building.DistanceTo(at.x, at.y) > kTorch)
                    continue;
                done.insert(cPlace); // one at a time, whether it works or not
                if (std::rand() % 8 == 0)
                {
                    m_world.ctx().at<NpcTalkService>().Gesture(cEntity, "play far", 0);
                    m_ruin.Kindle(cIndex, .1);
                    spdlog::info("Ruins: an attacker sets {} on fire", building.cpName);
                }
                break;
            }
        }
    }
}

std::vector<RuinService::Site> RuinService::SitesAt(size_t aPlace) const noexcept
{
    std::vector<Site> sites;
    uint32_t count = 0;
    for (const size_t cIndex : bRuins ? m_ruin.NextAt(aPlace) : std::vector<size_t>{})
    {
        const auto& building = Building::All()[cIndex];
        const auto& state = m_ruin.Of(cIndex);
        if (count >= m_ruin.GetRules().Sites || (state.Fire <= 0. && (state.Is == Building::kWhole || state.Since < m_ruin.GetRules().Quiet)))
            continue;
        ++count;
        for (size_t i = 0; i < building.Hands.size(); ++i)
            sites.push_back({cIndex, i, building.Hands[i].At, building.Hands[i].Turn, state.Fire > 0.});
    }
    return sites;
}

uint32_t RuinService::DamageAt(size_t aPlace) const noexcept
{
    if (!bRuins)
        return 0;
    const auto cAll = m_ruin.NextAt(aPlace);
    return static_cast<uint32_t>(std::count_if(cAll.begin(), cAll.end(), [&](size_t aBuilding) { return m_ruin.Of(aBuilding).Is != Building::kWhole; }));
}

// Whoever lives there comes and works where somebody can see it. Soldiers who stand there anyway help
void RuinService::PutToWork() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextWork)
        return;
    m_nextWork = cNow + 3s;
    auto& talk = m_world.ctx().at<NpcTalkService>();
    auto& battles = m_world.ctx().at<BattleService>();
    // Which places at the houses have to be filled
    std::vector<std::pair<size_t, size_t>> open;
    std::set<size_t> places;
    for (const size_t cPlace : m_places)
    {
        if (LookAt(cPlace).IsFight)
            continue;
        uint32_t sites = 0;
        for (const size_t cIndex : m_ruin.NextAt(cPlace))
        {
            const auto& building = Building::All()[cIndex];
            const auto& state = m_ruin.Of(cIndex);
            if (sites >= m_ruin.GetRules().Sites || (state.Fire <= 0. && (state.Is == Building::kWhole || state.Since < m_ruin.GetRules().Quiet)))
                continue;
            ++sites;
            if (!IsAnyoneNear(static_cast<float>(building.At.X), static_cast<float>(building.At.Y), kSees))
                continue;
            places.insert(cPlace);
            for (size_t i = 0; i < building.Hands.size(); ++i)
                open.emplace_back(cIndex, i);
        }
    }
    // Its soldiers have a part of it (BattleRepairs.inl)
    std::erase_if(open, [&](const auto& acOne) { return battles.IsRepairing(acOne.first, acOne.second); });
    std::map<std::string, Worker> still;
    for (auto& [key, worker] : m_workers)
    {
        const auto it = std::find(open.begin(), open.end(), std::pair{worker.Building, worker.Hand});
        if (it == open.end())
            continue;
        open.erase(it);
        still.emplace(key, worker);
    }
    for (const auto& [key, worker] : m_workers)
        if (!still.contains(key))
        {
            talk.EndVisit(key);
            spdlog::info("Ruins: {} goes back to what they do", worker.Name);
            m_saveAt = std::min(m_saveAt, cNow + 2s);
        }
    m_workers = std::move(still);
    if (places.empty())
        return;

    const auto cView = m_world.view<CharacterComponent, MovementComponent, FormIdComponent, CellIdComponent>();
    uint32_t skyrim = 0;
    WorldFiles::ModNameToId(m_world, kSkyrim, skyrim);
    for (const auto cEntity : cView)
    {
        const auto& character = cView.get<CharacterComponent>(cEntity);
        const auto& form = cView.get<FormIdComponent>(cEntity).Id;
        const auto& at = cView.get<MovementComponent>(cEntity).Position;
        if (character.IsPlayer() || character.IsDead() || character.IsMount() || character.IsDragon())
            continue;
        const std::string cKey = form.ModId == skyrim && IsGrownUp(form.BaseId) ? KeyOf(form) : std::string();
        if (m_fled.contains(cKey) || m_driven.contains(cKey))
            continue;
        if (const auto it = cKey.empty() ? m_workers.end() : m_workers.find(cKey); it != m_workers.end())
        {
            const auto& hand = Building::All()[it->second.Building].Hands[it->second.Hand];
            if (cNow < it->second.Next || Flat(at, static_cast<float>(hand.At.X), static_cast<float>(hand.At.Y)) > kAtWork)
                continue;
            it->second.Next = cNow + kWorksFor;
            talk.Gesture(cEntity, m_ruin.Of(it->second.Building).Fire > 0. ? "play throw 5" : it->second.Hand % 3 == 2 ? "play pick" : "play hammer 16", 0);
            continue;
        }
        const bool cIsSoldier = NotifySpawnEnemies::IsOurs(character.SpawnTag);
        if (cIsSoldier)
        {
            // Those who stand next to it lend a hand, they don't leave their post for it
            for (const auto& [building, hand] : open)
                if (const auto& spot = Building::All()[building].Hands[hand].At; !character.IsWeaponDrawn() && Flat(at, static_cast<float>(spot.X), static_cast<float>(spot.Y)) < kAtWork && std::rand() % 6 == 0)
                {
                    talk.Gesture(cEntity, "play hammer 16", 0);
                    break;
                }
            continue;
        }
        if (cKey.empty() || open.empty() || character.IsWeaponDrawn() || battles.IsBusy(cEntity))
            continue;
        // Who is around, also in one of the rooms there
        const auto cMine = std::find_if(open.begin(), open.end(), [&](const auto& acOpen) {
            const auto& spot = Building::All()[acOpen.first].Hands[acOpen.second].At;
            return Flat(at, static_cast<float>(spot.X), static_cast<float>(spot.Y)) < kFromAround;
        });
        if (cMine == open.end())
            continue;
        const auto [building, hand] = *cMine;
        const auto& spot = Building::All()[building].Hands[hand];
        const std::string cName = fmt::format("{:x}", form.BaseId);
        if (!talk.Visit(cKey, cName, "", fmt::format("{}|3c", kSkyrim), {static_cast<float>(spot.At.X), static_cast<float>(spot.At.Y), static_cast<float>(spot.At.Z)}, static_cast<float>(spot.Turn)))
            continue;
        m_workers[cKey] = Worker{building, hand, cName, cNow};
        open.erase(cMine);
        m_saveAt = std::min(m_saveAt, cNow + 2s);
        spdlog::info("Ruins: {} helps at {}", cName, Building::All()[building].cpName);
    }
}

void RuinService::Flee() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextFlee)
        return;
    m_nextFlee = cNow + 3s;
    auto& talk = m_world.ctx().at<NpcTalkService>();
    auto& battles = m_world.ctx().at<BattleService>();
    const auto& war = battles.GetWar();
    std::map<size_t, std::pair<const Settlement*, BattleGround::Point>> unsafe;
    if (bRuins && bFlee)
        for (const size_t cPlace : m_places)
        {
            const Settlement* pPlace = Settlement::At(cPlace);
            const auto cHouses = Building::Of(cPlace);
            if (!pPlace)
                continue;
            const bool cBurns = std::any_of(cHouses.begin(), cHouses.end(), [this](const Building& acHouse) { return m_ruin.Of(acHouse.GetIndex()).Fire > 0.; });
            if (!cBurns && !war.IsStormed(cPlace))
                continue;
            const BattleGround::Point* pSafe = pPlace->pShelter;
            // A village has no such spot: the guards' post or flag farthest from the burning houses will do (the walls stand out there
            // with the posts, so they don't count)
            if (!pSafe && cBurns)
            {
                float best = 300.f;
                const auto cTry = [&](const BattleGround::Point& acSpot) {
                    float nearest = 1e9f;
                    for (const auto& house : cHouses)
                        if (house.Is != Building::kWall && m_ruin.Of(house.GetIndex()).Fire > 0.)
                            nearest = std::min(nearest, house.DistanceTo(static_cast<float>(acSpot.X), static_cast<float>(acSpot.Y)));
                    // only walls alight: any spot will do
                    if (nearest > best)
                    {
                        best = nearest;
                        pSafe = &acSpot;
                    }
                };
                for (const auto& post : pPlace->Posts)
                    cTry(post);
                for (const auto& flag : pPlace->Flags)
                    cTry(flag);
            }
            if (pSafe)
                unsafe.emplace(cPlace, std::make_pair(pPlace, *pSafe));
        }
    // Who got away comes home when it's over
    std::map<size_t, size_t> gone;
    for (auto it = m_fled.begin(); it != m_fled.end();)
    {
        if (unsafe.contains(it->second))
        {
            ++gone[it->second];
            ++it;
            continue;
        }
        talk.EndVisit(it->first);
        it = m_fled.erase(it);
        m_saveAt = std::min(m_saveAt, cNow + 2s);
    }
    if (unsafe.empty())
        return;
    const auto cView = m_world.view<CharacterComponent, MovementComponent, FormIdComponent, CellIdComponent>();
    uint32_t skyrim = 0;
    WorldFiles::ModNameToId(m_world, kSkyrim, skyrim);
    for (const auto cEntity : cView)
    {
        const auto& character = cView.get<CharacterComponent>(cEntity);
        const auto& form = cView.get<FormIdComponent>(cEntity).Id;
        const auto& at = cView.get<MovementComponent>(cEntity).Position;
        if (character.IsPlayer() || character.IsDead() || character.IsMount() || character.IsDragon() || character.IsWeaponDrawn() || NotifySpawnEnemies::IsOurs(character.SpawnTag))
            continue;
        if (form.ModId != skyrim || !IsGrownUp(form.BaseId))
            continue;
        if (!cView.get<CellIdComponent>(cEntity).WorldSpaceId)
            continue;
        const std::string cKey = KeyOf(form);
        if (cKey.empty() || m_workers.contains(cKey) || m_fled.contains(cKey) || m_driven.contains(cKey) || battles.IsBusy(cEntity))
            continue;
        for (const auto& [cPlace, cSpot] : unsafe)
        {
            const auto* pPlace = cSpot.first;
            const auto cHouses = Building::Of(cPlace);
            // Near a burning house, or where an army comes in. (A city's spot of the war lies before its gate, far from its houses)
            const bool cIsThreatened = std::any_of(cHouses.begin(), cHouses.end(), [&](const Building& acHouse) { return m_ruin.Of(acHouse.GetIndex()).Fire > 0. && acHouse.DistanceTo(at.x, at.y) < kDanger; }) ||
                                       (war.IsStormed(cPlace) && Flat(at, static_cast<float>(pPlace->Middle.X), static_cast<float>(pPlace->Middle.Y)) < kFromAround);
            if (!cIsThreatened || gone[cPlace] >= kMostFled)
                continue;
            // Not all on one spot
            const float cRound = static_cast<float>(form.BaseId % 16) * .3927f, cOut = 50.f + static_cast<float>(form.BaseId / 16 % 4) * 40.f;
            const auto& safe = cSpot.second;
            const std::string cName = fmt::format("{:x}", form.BaseId);
            if (!talk.Visit(cKey, cName, "", fmt::format("{}|3c", kSkyrim), {static_cast<float>(safe.X) + std::sin(cRound) * cOut, static_cast<float>(safe.Y) + std::cos(cRound) * cOut, static_cast<float>(safe.Z)}, cRound * 57.3f))
                break;
            m_fled.emplace(cKey, cPlace);
            ++gone[cPlace];
            m_saveAt = std::min(m_saveAt, cNow + 2s);
            spdlog::info("Ruins: {} gets to safety from {}", cName, War::NameOf(cPlace));
            break;
        }
    }
}

void RuinService::Pay() noexcept
{
    auto& war = m_world.ctx().at<BattleService>().GetWar();
    for (const size_t cPlace : m_places)
        if (const double cBill = m_ruin.TakeBill(cPlace); cBill > 0.)
            if (const auto cHolder = war.HolderOf(cPlace); cHolder && war.GetTreasury().IsOn())
            {
                auto& chest = war.GetTreasury().Of(*cHolder).Chest;
                chest = std::max(0., chest - cBill);
            }
}

void RuinService::Tell() noexcept
{
    const auto cEvents = m_ruin.TakeEvents();
    for (const auto& event : cEvents)
    {
        static constexpr const char* s_what[] = {"burns", "doesn't burn any more", "is badly damaged", "is a ruin", "has its frame again", "is built again"};
        const auto& building = Building::All()[event.Building];
        spdlog::info("Ruins: {} in {} {}", building.cpName, War::NameOf(building.Place), s_what[static_cast<size_t>(event.Is)]);
        if (building.Is == Building::kWall && (event.Is == Ruin::What::kFell || event.Is == Ruin::What::kRises))
        {
            const auto cAt = building.GetMiddle();
            m_world.GetDispatcher().trigger(WallEvent{building.Place, static_cast<uint16_t>(event.Building), static_cast<float>(cAt.X), static_cast<float>(cAt.Y), event.Is == Ruin::What::kFell});
        }
    }
    const auto cAdd = [&](NotifyRuins& aMessage, size_t aBuilding) {
        const auto& state = m_ruin.Of(aBuilding);
        aMessage.Entries.push_back({static_cast<uint16_t>(aBuilding), state.Is, state.GetFire(), state.Smoke > 0., state.IsWorkedOn(), static_cast<uint8_t>(state.Health * 100.)});
    };
    const auto cChanged = m_ruin.TakeChanged();
    if (!cChanged.empty())
        m_saveAt = std::min(m_saveAt, Clock::now() + 3s);
    NotifyRuins changes{};
    for (const size_t cBuilding : cChanged)
        cAdd(changes, cBuilding);
    for (auto& [player, knows] : m_knows)
    {
        Player* pPlayer = m_world.GetPlayerManager().GetById(player);
        if (!pPlayer)
            continue;
        if (!knows)
        {
            NotifyRuins all{};
            all.IsAll = true;
            for (const auto& entry : m_ruin.GetAll())
                cAdd(all, entry.first);
            pPlayer->Send(all);
            knows = true;
        }
        else if (!changes.Entries.empty())
            pPlayer->Send(changes);
    }
}

void RuinService::OnEnter(const PlayerEnterWorldEvent& acEvent) noexcept
{
    m_knows[acEvent.pPlayer->GetId()] = false;
}

void RuinService::OnLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    m_knows.erase(acEvent.pPlayer->GetId());
    m_spent.erase(acEvent.pPlayer->GetId());
}

void RuinService::OnHit(const PacketEvent<RequestRuinHit>& acMessage) noexcept
{
    const auto& message = acMessage.Packet;
    if (message.Building >= Building::All().size() || message.What >= RequestRuinHit::kCount || !std::isfinite(message.Damage) || message.Damage <= 0.f)
        return;
    const auto& building = Building::All()[message.Building];
    const auto cCharacter = acMessage.pPlayer->GetCharacter();
    const auto* pMovement = cCharacter ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
    if (!pMovement || building.DistanceTo(pMovement->Position.x, pMovement->Position.y) > kFarthest)
        return;
    if (message.What == RequestRuinHit::kRain)
    {
        m_rain[building.Place] = {std::clamp(static_cast<double>(message.Damage), 0., 1.), Clock::now() + 45s};
        return;
    }
    double& spent = m_spent[acMessage.pPlayer->GetId()];
    const double cDamage = std::min(static_cast<double>(message.Damage), kMostDamage - spent);
    if (cDamage <= 0.)
        return;
    spent += cDamage;
    // Only something heavy moves rocks and breaks a forge in the street, not a sword
    if (building.Is == Building::kProp)
        return;
    if (message.What == RequestRuinHit::kCold)
        m_ruin.Douse(message.Building, cDamage);
    else
        m_ruin.Hit(message.Building, cDamage, message.What == RequestRuinHit::kFire);
    m_ruin.Touch(message.Building);
}

void RuinService::Load() noexcept
{
    auto& store = m_world.GetWorldStoreService();
    if (!store.IsEnabled())
        return;
    m_isLoaded = true;
    std::string text;
    if (!WorldFiles::Read(store.WorldDir() / "ruins.txt", text))
        return;
    m_ruin.Read(text);
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
        if (line.rfind("worker ", 0) == 0)
            m_sendHome.push_back(line.substr(7, line.find_last_not_of("\r\n ") - 6));
    spdlog::info("Ruins: {} houses and walls aren't whole", m_ruin.GetAll().size());
}

void RuinService::Save() noexcept
{
    auto& store = m_world.GetWorldStoreService();
    if (!store.IsEnabled() || !m_isLoaded)
        return;
    std::string text = m_ruin.Write();
    for (const auto& entry : m_workers)
        text += "worker " + entry.first + "\n";
    for (const auto& entry : m_fled)
        text += "worker " + entry.first + "\n"; // sent home the same way after a restart
    for (const auto& entry : m_driven)
        text += "worker " + entry.first + "\n";
    // Blocked by a program that reads it: again a little later. While something burns, now and then as well
    const bool cIsWritten = WorldFiles::Write(store.WorldDir() / "ruins.txt", text);
    m_saveAt = !cIsWritten ? Clock::now() + 5s : m_ruin.GetAll().empty() ? Clock::time_point::max() : Clock::now() + 60s;
}

// /ruin                            what isn't whole
// /ruin list <place>               all of them with their numbers
// /ruin <place> <number|all> burn|hit <damage>|fall|open|whole
// /ruin faster <times>             for tests
void RuinService::Command(const std::string& acLine) noexcept
{
    std::istringstream words(acLine);
    std::string first, second, what;
    words >> first >> second >> what;
    if (first.empty())
    {
        for (const auto& [index, state] : m_ruin.GetAll())
        {
            const auto& building = Building::All()[index];
            spdlog::info("Ruins: {} {} {}: look {}, health {:.2f}, fire {:.2f}, fuel {:.2f}, smoke {:.0f}, hurt {:.0f} s ago, worked on {:.0f} s ago", War::NameOf(building.Place), building.Number, building.cpName, static_cast<int>(state.Is), state.Health, state.Fire, state.Fuel, state.Smoke, state.Since, state.Worked);
        }
        spdlog::info("Ruins: {} aren't whole, {} people work where players see it, {} got to safety", m_ruin.GetAll().size(), m_workers.size(), m_fled.size());
        return;
    }
    if (first == "smash")
    {
        const size_t cWhere = War::FindPlace(second);
        if (cWhere >= BattleRoad::kPlaces || Building::Of(cWhere).empty())
            return spdlog::warn("Ruins: nothing is known about {}", second);
        if (!m_smashing.erase(cWhere))
            m_smashing.insert(cWhere);
        spdlog::info("Ruins: soldiers at {} {}", War::NameOf(cWhere), m_smashing.contains(cWhere) ? "smash what they can reach" : "stop smashing");
        return;
    }
    if (first == "faster")
    {
        m_faster = std::clamp(std::atof(second.c_str()), 1., 100.);
        spdlog::info("Ruins: {} times as fast", m_faster);
        return;
    }
    const bool cIsList = first == "list";
    const size_t cPlace = War::FindPlace(cIsList ? second : first);
    if (cPlace >= BattleRoad::kPlaces || Building::Of(cPlace).empty())
    {
        spdlog::warn("Ruins: nothing is known about {}", cIsList ? second : first);
        return;
    }
    double damage = 0.;
    words >> damage;
    for (const auto& building : Building::Of(cPlace))
    {
        const size_t cIndex = building.GetIndex();
        if (cIsList)
        {
            spdlog::info("Ruins: {} {} at {} {} {}, look {}", building.Number, building.cpName, building.At.X, building.At.Y, building.At.Z, static_cast<int>(m_ruin.Of(cIndex).Is));
            continue;
        }
        if (second != "all" && std::strtoul(second.c_str(), nullptr, 10) != building.Number)
            continue;
        if (what == "burn")
            m_ruin.Kindle(cIndex, damage > 0. ? damage : .3);
        else if (what == "hit")
            m_ruin.Hit(cIndex, damage, false);
        else if (what == "fall" || what == "open" || what == "frame" || what == "whole")
            m_ruin.Set(cIndex, what == "fall" ? Building::kRuin : what == "open" ? Building::kHole : what == "frame" ? Building::kFrame : Building::kWhole);
    }
}

bool RuinService::IsSmashing(size_t aPlace) const noexcept
{
    return bRuins && m_smashing.contains(aPlace);
}

bool RuinService::IsSmashable(size_t aBuilding) const noexcept
{
    return bRuins && aBuilding < Building::All().size() && Building::All()[aBuilding].Is != Building::kProp && m_ruin.Of(aBuilding).Is != Building::kRuin;
}

void RuinService::Batter(size_t aPlace, double aDamage, uint8_t aSide) noexcept
{
    std::vector<size_t> up;
    for (const auto& building : Building::Of(aPlace))
        if (IsSmashable(building.GetIndex()))
            up.push_back(building.GetIndex());
    // What was begun comes down first
    std::stable_sort(up.begin(), up.end(), [&](size_t aOne, size_t aOther) { return m_ruin.Of(aOne).Health < m_ruin.Of(aOther).Health; });
    for (size_t i = 0; i < up.size() && i < 8; ++i)
        m_ruin.Hit(up[i], aDamage / static_cast<double>(std::min<size_t>(up.size(), 8)), false, aSide);
}

// 31/12 14:45: at 30 % of its health whoever lives in a house gets out, and comes home when it's built again
void RuinService::DriveOut() noexcept
{
    auto& talk = m_world.ctx().at<NpcTalkService>();
    for (auto it = m_driven.begin(); it != m_driven.end();)
    {
        if (bRuins && m_ruin.Of(it->second).Is != Building::kWhole)
        {
            ++it;
            continue;
        }
        talk.EndVisit(it->first);
        it = m_driven.erase(it);
        m_saveAt = std::min(m_saveAt, Clock::now() + 2s);
    }
    if (!bRuins || !bFlee)
        return;
    uint32_t left = 6; // a few at a time
    for (const auto& [cIndex, state] : m_ruin.GetAll())
    {
        if (cIndex >= Building::All().size() || (state.Health > .3 && state.Is != Building::kRuin))
            continue;
        const auto& house = Building::All()[cIndex];
        size_t number = 0;
        for (const Building::Gone& who : house.Folk)
        {
            ++number;
            const std::string cPlugin = Building::kFiles[who.File];
            const std::string cKey = fmt::format("{}_{:x}", cPlugin, who.FormId);
            if (!left || m_driven.contains(cKey) || (cPlugin == kSkyrim && !IsGrownUp(who.FormId)) || m_world.GetWorldMemoryService().IsKilled(cPlugin, who.FormId))
                continue;
            const auto cMiddle = house.GetMiddle();
            Building::Point at = house.Hands.empty() ? house.GetWayOut(static_cast<float>(cMiddle.X) + 1.f, static_cast<float>(cMiddle.Y), 200.f) : house.Hands[number % house.Hands.size()].At;
            // A few steps away from it, each of them elsewhere
            const float cX = static_cast<float>(at.X - cMiddle.X), cY = static_cast<float>(at.Y - cMiddle.Y), cLong = std::max(std::hypot(cX, cY), 1.f);
            const float cBeside = (static_cast<float>(number % 5) - 2.f) * 60.f, cOut = 160.f;
            if (!talk.Visit(cKey, fmt::format("{:x}", who.FormId), "", fmt::format("{}|3c", kSkyrim),
                    {static_cast<float>(at.X) + cX / cLong * cOut - cY / cLong * cBeside, static_cast<float>(at.Y) + cY / cLong * cOut + cX / cLong * cBeside, static_cast<float>(at.Z)}, std::atan2(-cX, -cY) * 57.29578f))
                continue;
            --left;
            m_driven.emplace(cKey, cIndex);
            m_workers.erase(cKey);
            m_fled.erase(cKey);
            m_saveAt = std::min(m_saveAt, Clock::now() + 2s);
            spdlog::info("Ruins: {:x} gets out of {} in {}", who.FormId, house.cpName, War::NameOf(house.Place));
        }
    }
}
