#include <Services/ShackleService.h>

#include <Services/PrisonService.h>
#include <ChatMessageTypes.h>
#include <Components.h>
#include <GameServer.h>
#include <Services/BattleService.h>
#include <Services/CalendarService.h>
#include <Services/CaptiveGround.h>
#include <Services/PrisonService.h>
#include <Services/WorldStoreService.h>
#include <World.h>

#include <Events/BondEndedEvent.h>
#include <Events/CartArrivedEvent.h>
#include <Events/CartStoppedEvent.h>
#include <Events/JailedEvent.h>
#include <Events/CharacterRemoveEvent.h>
#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyShackles.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/RequestShackle.h>
#include <Structs/BattleRoad.h>

#include <Setting.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace
{
Console::Setting bShackles{"Gameplay:bShackles", "Players can tie somebody's hands from behind and lead them around", true};
Console::Setting uPlayerBound{"Gameplay:uPlayerBoundSeconds", "A bound player works the rope loose after so many seconds. 10 to 3600", 300u};

constexpr const char* kSkyrim = "Skyrim.esm";
constexpr const char* kPlugin = "TogetherBattles.esp";
constexpr uint32_t kTamriel = 0x3C;
constexpr uint32_t kHorse = 0x23AB2;  // saddled, brown. The riders have it as well
constexpr uint32_t kDriver = 0x47CBA; // filled in by find_ids.py, without it nobody sits in front
constexpr float kReach = 200.f;       // for hands. The player's game asks for less, this is for what is late
constexpr float kOrderReach = 3000.f; // for words
constexpr float kCartReach = 900.f;
constexpr float kSees = 12000.f;      // a cart
constexpr float kBrings = 7000.f;     // its driver and horse are there from here on
constexpr auto kAskAgain = 20s;
constexpr auto kGivesUpFor = 60s;
constexpr float kWeak = 0.3f;            // Max: under 30% they may be spared, over it it's a definite no
constexpr uint32_t kOwnTrips = 1u << 20; // the war counts its own carts from 1
constexpr double kWaitsForCart = 300., kNoCart = 45.; // seconds. After that they're led off without one

// Where one comes out of each city's jail, under the sky: captives/pinbind/jaildoors.py, from the game's own doors with the mods
struct JailDoor
{
    size_t City;
    float X, Y, Z;
};
constexpr JailDoor kJailDoors[] = {
    {0, 27065.f, 599.f, -1753.f},      {0, 30080.f, 1824.f, -1444.f},     {1, 135325.f, 40699.f, -11921.f},  {2, -61800.f, 108562.f, -7936.f},
    {2, -64012.f, 106969.f, -8158.f},  {3, -174222.f, 486.f, -3708.f},    {3, -174520.f, 1557.f, -3612.f},   {4, 172879.f, -100843.f, 11424.f},
    {4, 172880.f, -100534.f, 11496.f}, {5, -29493.f, -87831.f, -2980.f},  {6, -36905.f, 63138.f, -13802.f},  {7, 33024.f, 102838.f, -13136.f},
    {8, 109353.f, 101493.f, -9017.f},
    // The four new cities: the door of the hall
    {BattleRoad::kNewCities + 0, -14392.f, 42557.f, -7051.f}, {BattleRoad::kNewCities + 1, 110078.f, 86076.f, -5100.f},
    {BattleRoad::kNewCities + 2, -845.f, -53491.f, 1486.f},   {BattleRoad::kNewCities + 3, -56689.f, -32110.f, -3600.f},
};
constexpr float kDrivesEmpty = 300.f;                   // a second, a carriage with nobody in it
constexpr double kMarchWalks = 85.;                      // how far a guard gets in a second, for how long the march may take
constexpr double kMarchLeast = 90., kMarchMost = 480.;   // seconds. A player's rope lasts 900
constexpr double kMarchHidden = 60.;                     // the guard is indoors: nobody can walk that, they're brought
constexpr double kLooseFor = 600., kShownOut = 30.;
constexpr float kAtDoor = 350.f;
constexpr float kLeadsFrom = 1000.f;  // whoever a guard arrests stands in front of them
constexpr double kLeadsTo = 30000.;   // further than that nobody walks a prisoner, the game brings them as before

float Flat(const glm::vec3& acA, const PrisonerCart::Pose& acB) noexcept
{
    return std::hypot(acA.x - acB.X, acA.y - acB.Y);
}
} // namespace

ShackleService::ShackleService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&ShackleService::OnUpdate>(this);
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestShackle>>().connect<&ShackleService::OnRequest>(this);
    m_removeConnection = aDispatcher.sink<CharacterRemoveEvent>().connect<&ShackleService::OnRemove>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&ShackleService::OnLeave>(this);
}

GameId ShackleService::IdOf(const char* acpPlugin, uint32_t aId) const noexcept
{
    uint32_t modId = 0;
    return WorldFiles::ModNameToId(m_world, acpPlugin, modId) ? GameId(modId, aId) : GameId{};
}

void ShackleService::Say(Player& aPlayer, const char* acpText) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.ChatMessage = acpText;
    aPlayer.Send(chat);
}

std::vector<std::pair<GameId, size_t>> ShackleService::JailedPeople() const noexcept
{
    std::vector<std::pair<GameId, size_t>> people;
    for (const auto& [who, jailed] : m_jailed)
    {
        const auto cEntity = static_cast<entt::entity>(who);
        if (const auto* pForm = jailed.Out <= 0. && m_world.valid(cEntity) ? m_world.try_get<FormIdComponent>(cEntity) : nullptr)
            people.emplace_back(pForm->Id, jailed.City);
    }
    return people;
}

// ---- People ----------------------------------------------------------------------------------------------------------------

std::optional<ShackleService::Holder> ShackleService::HolderOf(entt::entity aWho) const noexcept
{
    const auto* pBond = m_shackles.Find(World::ToInteger(aWho));
    if (!pBond)
        return std::nullopt;
    return Holder{pBond->By ? static_cast<entt::entity>(pBond->By) : entt::entity{entt::null}, pBond->Side};
}

bool ShackleService::Bind(entt::entity aWho, entt::entity aBy, uint8_t aSide) noexcept
{
    const auto* pCharacter = m_world.valid(aWho) ? m_world.try_get<CharacterComponent>(aWho) : nullptr;
    if (!pCharacter || pCharacter->IsDead() || pCharacter->IsDragon() || pCharacter->IsMount())
        return false;
    return m_shackles.Bind(World::ToInteger(aWho), m_world.valid(aBy) ? World::ToInteger(aBy) : 0, aSide, pCharacter->IsPlayer());
}

bool ShackleService::Untie(entt::entity aWho, entt::entity aBy) noexcept
{
    return m_shackles.Untie(World::ToInteger(aWho), m_world.valid(aBy) ? World::ToInteger(aBy) : 0);
}

bool ShackleService::Follow(entt::entity aWho, entt::entity aHolder) noexcept
{
    return m_shackles.Tell(World::ToInteger(aWho), World::ToInteger(aHolder), Shackles::How::kFollows);
}

bool ShackleService::Kneel(entt::entity aWho) noexcept
{
    return m_shackles.Tell(World::ToInteger(aWho), 0, Shackles::How::kKneels);
}

glm::vec3 ShackleService::DoorOf(size_t aCity, const glm::vec3& aNear) noexcept
{
    glm::vec3 at = aNear;
    double best = 1e18;
    for (const JailDoor& door : kJailDoors)
    {
        const double cFar = std::hypot(door.X - aNear.x, door.Y - aNear.y);
        if (door.City == aCity && cFar < best)
        {
            best = cFar;
            at = {door.X, door.Y, door.Z};
        }
    }
    return at;
}

bool ShackleService::Escort(entt::entity aWho, entt::entity aGuard, uint8_t aSide, const glm::vec3& aTo) noexcept
{
    if (!bShackles || !m_world.valid(aWho) || !m_world.valid(aGuard))
        return false;
    const uint32_t cWho = World::ToInteger(aWho), cGuard = World::ToInteger(aGuard);
    if (const auto* pBond = m_shackles.Find(cWho); pBond && pBond->By != cGuard)
        Untie(aWho);
    if (!m_shackles.Find(cWho) && !Bind(aWho, aGuard, aSide))
        return false;
    March march{};
    march.Guard = cGuard;
    march.Most = 600.;
    march.Door = aTo;
    march.IsEscort = true;
    m_arrests.erase(cWho);
    m_loose.erase(cWho);
    m_shackles.Tell(cWho, cGuard, Shackles::How::kFollows);
    m_marches[cWho] = march;
    return true;
}

bool ShackleService::IsEscorted(entt::entity aWho) const noexcept
{
    const auto it = m_marches.find(World::ToInteger(aWho));
    return it != m_marches.end() && it->second.IsEscort;
}

bool ShackleService::MarchToJail(entt::entity aWho, size_t aCity, uint32_t aDays) noexcept
{
    const uint32_t cWho = World::ToInteger(aWho);
    const auto* pBond = m_shackles.Find(cWho);
    if (!pBond || !pBond->By || pBond->Cart || !CaptiveGround::Has(aCity))
        return false;
    March march{};
    march.Guard = pBond->By;
    march.City = aCity;
    march.Days = std::clamp(aDays, 1u, 30u);
    const glm::vec3 cFrom = GetPlace(march.Guard);
    double best = 1e18;
    for (const JailDoor& door : kJailDoors)
    {
        const double cFar = std::hypot(door.X - cFrom.x, door.Y - cFrom.y);
        if (door.City == aCity && cFar < best)
        {
            best = cFar;
            march.Door = {door.X, door.Y, door.Z};
        }
    }
    march.Most = IsUnderTheSky(march.Guard) ? std::clamp(best / kMarchWalks + 60., kMarchLeast, kMarchMost) : kMarchHidden;
    m_arrests.erase(cWho); // no cart for these
    m_loose.erase(cWho);
    m_shackles.Tell(cWho, march.Guard, Shackles::How::kFollows);
    m_marches[cWho] = march;
    spdlog::info("Shackles: {:X} walks {:X} to the jail of {}, {:.0f} away", march.Guard, cWho, War::NameOf(aCity), best);
    return true;
}

bool ShackleService::LeadOff(entt::entity aWho, entt::entity aGuard, uint32_t aDays) noexcept
{
    const auto* pHim = m_world.valid(aWho) ? m_world.try_get<CharacterComponent>(aWho) : nullptr;
    const auto* pGuard = m_world.valid(aGuard) ? m_world.try_get<CharacterComponent>(aGuard) : nullptr;
    const auto* pHis = pHim ? m_world.try_get<MovementComponent>(aWho) : nullptr;
    const auto* pTheirs = pGuard ? m_world.try_get<MovementComponent>(aGuard) : nullptr;
    const uint32_t cGuard = World::ToInteger(aGuard);
    if (!bShackles || !pHis || !pTheirs || pHim->IsDead() || pGuard->IsDead() || pGuard->IsPlayer() || m_shackles.Find(World::ToInteger(aWho)) || m_shackles.Find(cGuard) || !IsUnderTheSky(cGuard) ||
        !IsUnderTheSky(World::ToInteger(aWho)) || glm::distance(pHis->Position, pTheirs->Position) > kLeadsFrom)
        return false;
    const JailDoor* pBest = nullptr;
    double best = kLeadsTo;
    for (const JailDoor& door : kJailDoors)
    {
        if (const double cFar = std::hypot(door.X - pTheirs->Position.x, door.Y - pTheirs->Position.y); cFar < best)
        {
            best = cFar;
            pBest = &door;
        }
    }
    const auto cSide = pBest ? m_world.ctx().at<BattleService>().GetWar().HolderOf(pBest->City) : std::nullopt;
    if (!cSide || !Bind(aWho, aGuard, *cSide))
        return false;
    if (!MarchToJail(aWho, pBest->City, aDays))
    {
        Untie(aWho);
        return false;
    }
    m_gaveUp.erase(World::ToInteger(aWho));
    return true;
}

void ShackleService::Jail(uint32_t aWho, size_t aCity, uint32_t aDays) noexcept
{
    const auto cWho = static_cast<entt::entity>(aWho);
    const auto* pCharacter = m_world.valid(cWho) ? m_world.try_get<CharacterComponent>(cWho) : nullptr;
    const auto* pBond = m_shackles.Find(aWho);
    if (!pCharacter || !pBond)
        return;
    if (pCharacter->IsPlayer())
    {
        const uint32_t cGuard = pBond->By;
        const bool cIsIn = m_world.ctx().at<PrisonService>().LockUp(cWho, pBond->Side, aCity, true);
        if (!cIsIn)
            Untie(cWho); // held already, or nobody to hold them: not left on a rope
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (cGuard && pPlayer->GetCharacter() == cWho) // the bounty that waited is served, or the game's own jail has to do
            {
                NotifyNpcTalk tell{};
                tell.ServerId = cGuard;
                tell.PlayerServerId = aWho;
                tell.Action = cIsIn ? "law in" : "law cell";
                pPlayer->Send(tell);
            }
        }
    }
    else
    {
        m_shackles.Pass(aWho, 0, pBond->Side); // the guard is done with them
        m_shackles.Tell(aWho, 0, Shackles::How::kSits);
        Jailed jailed{};
        jailed.City = aCity;
        jailed.Bed = m_beds++;
        jailed.Until = m_world.GetCalendarService().GetDaysPassed() + aDays;
        m_jailed[aWho] = jailed;
    }
    m_world.GetDispatcher().trigger(JailedEvent{cWho, aCity});
}

void ShackleService::WatchMarches(double aSeconds) noexcept
{
    std::vector<std::pair<uint32_t, March>> arrived;
    for (auto it = m_marches.begin(); it != m_marches.end();)
    {
        auto& [who, march] = *it;
        const auto* pBond = m_shackles.Find(who);
        if (!pBond || pBond->By != march.Guard) // cut loose, the guard is dead, or somebody else has them now
        {
            if (pBond && !pBond->By && !pBond->IsPlayer)
                m_loose[who] = 0.;
            it = m_marches.erase(it);
            continue;
        }
        march.Since += aSeconds;
        m_shackles.Keep(who);
        const glm::vec3 cGuard = GetPlace(march.Guard);
        const bool cIsThere = IsUnderTheSky(march.Guard) && std::hypot(cGuard.x - march.Door.x, cGuard.y - march.Door.y) < kAtDoor && std::abs(cGuard.z - march.Door.z) < 500.f;
        if (cIsThere || march.Since > march.Most)
        {
            arrived.emplace_back(who, march);
            it = m_marches.erase(it);
            continue;
        }
        m_walks[march.Guard] = march.Door;
        ++it;
    }
    for (const auto& [who, march] : arrived)
    {
        if (march.IsEscort)
            m_shackles.Untie(who, 0);
        else
            Jail(who, march.City, march.Days);
    }

    for (auto it = m_jailed.begin(); it != m_jailed.end();)
    {
        auto& [who, jailed] = *it;
        if (jailed.Out > 0.)
        {
            jailed.Out += aSeconds;
            it = jailed.Out > kShownOut ? m_jailed.erase(it) : std::next(it);
            continue;
        }
        const auto* pBond = m_shackles.Find(who);
        if (!pBond || pBond->By) // freed, or taken out by somebody
        {
            it = m_jailed.erase(it);
            continue;
        }
        if (m_world.GetCalendarService().GetDaysPassed() >= jailed.Until)
        {
            m_shackles.Untie(who, 0);
            jailed.Out = 1.;
            const glm::vec3 cAt = GetPlace(who);
            double best = 1e18;
            for (const JailDoor& door : kJailDoors)
            {
                const double cFar = std::hypot(door.X - cAt.x, door.Y - cAt.y);
                if (door.City == jailed.City && cFar < best)
                {
                    best = cFar;
                    jailed.Door = {door.X, door.Y, door.Z};
                }
            }
        }
        ++it;
    }
    for (auto it = m_loose.begin(); it != m_loose.end();)
    {
        const auto* pBond = m_shackles.Find(it->first);
        if (!pBond || pBond->By || (it->second += aSeconds) > kLooseFor)
        {
            if (pBond && !pBond->By)
                m_shackles.Untie(it->first, 0);
            it = m_loose.erase(it);
            continue;
        }
        ++it;
    }
}

bool ShackleService::Pass(entt::entity aWho, entt::entity aBy, uint8_t aSide) noexcept
{
    return m_shackles.Pass(World::ToInteger(aWho), m_world.valid(aBy) ? World::ToInteger(aBy) : 0, aSide);
}

bool ShackleService::Hand(entt::entity aWho, bool aIsYours) noexcept
{
    return m_shackles.Lend(World::ToInteger(aWho), aIsYours);
}

void ShackleService::Tie(Player& aPlayer, uint32_t aMe, const RequestShackle& acMessage) noexcept
{
    const auto cWho = static_cast<entt::entity>(acMessage.TargetId);
    const auto* pHim = m_world.try_get<CharacterComponent>(cWho);
    const auto* pHis = m_world.try_get<MovementComponent>(cWho);
    const auto* pMine = m_world.try_get<MovementComponent>(static_cast<entt::entity>(aMe));
    if (!bShackles || !pHim || !pHis || !pMine)
        return;
    if (acMessage.Facts & (RequestShackle::kIsChild | RequestShackle::kIsNobody))
        return Say(aPlayer, "Not them.");
    // A leader who gave up holds their hands out, from any side
    if (m_world.ctx().at<BattleService>().TakeSurrender(acMessage.TargetId, aPlayer))
        return;
    if (!(acMessage.Facts & RequestShackle::kIsPinned) && !Shackles::IsBehind(pMine->Position.x, pMine->Position.y, pMine->Position.z, pHis->Position.x, pHis->Position.y, pHis->Position.z, pHis->Rotation.z, kReach))
        return Say(aPlayer, "You have to stand behind them to tie their hands.");
    if (pHim->IsPlayer())
    {
        // Between players the words are enough, however well they are
        if (!Pleads(cWho))
            return Say(aPlayer, "They haven't given up. They have to say \"I surrender\", \"mercy\" or something like it first.");
    }
    else if (pHim->IsWeaponDrawn() && !(acMessage.Facts & RequestShackle::kIsWilling))
        return Say(aPlayer, "Not while they have a weapon in their hands.");
    if (Bind(cWho, static_cast<entt::entity>(aMe), Shackles::kNoSide))
        spdlog::info("Shackles: {:X} ties the hands of {:X}", aMe, acMessage.TargetId);
}

void ShackleService::OnRequest(const PacketEvent<RequestShackle>& acMessage) noexcept
{
    const RequestShackle& cMessage = acMessage.Packet;
    Player& player = *acMessage.pPlayer;
    const auto cBody = player.GetCharacter();
    if (!cBody || !m_world.valid(*cBody) || cMessage.What >= RequestShackle::kMax)
        return;
    const uint32_t cMe = World::ToInteger(*cBody);
    const auto cCart = m_carts.find(cMessage.CartId);
    const auto cIsClose = [&](uint32_t aWho, float aReach)
    {
        const auto cWho = static_cast<entt::entity>(aWho);
        const auto* pHis = m_world.valid(cWho) ? m_world.try_get<MovementComponent>(cWho) : nullptr;
        const auto* pHisCell = pHis ? m_world.try_get<CellIdComponent>(cWho) : nullptr;
        const auto* pMine = m_world.try_get<MovementComponent>(*cBody);
        return pHisCell && pMine && pHisCell->WorldSpaceId == player.GetCellComponent().WorldSpaceId && (pHisCell->WorldSpaceId || pHisCell->Cell == player.GetCellComponent().Cell) && glm::distance(pHis->Position, pMine->Position) < aReach;
    };

    switch (cMessage.What)
    {
    case RequestShackle::kChains: m_world.ctx().at<PrisonService>().Unlock(player, cMessage.TargetId, cMessage.How); break;
    case RequestShackle::kDrag:
        m_world.ctx().at<PrisonService>().Drag(player, cMessage.TargetId);
        m_nextAll = {}; // everybody hears of it at once
        break;
    case RequestShackle::kLength:
        m_world.ctx().at<PrisonService>().LetOut(player, cMessage.How * 10u);
        m_nextAll = {};
        break;
    case RequestShackle::kBind:
        if (cIsClose(cMessage.TargetId, kReach) && !m_world.ctx().at<PrisonService>().IsChained(cMessage.TargetId))
            Tie(player, cMe, cMessage);
        break;
    case RequestShackle::kUntie:
        if (cIsClose(cMessage.TargetId, kReach) && m_shackles.Untie(cMessage.TargetId, cMe))
        {
            if (m_cutBy.size() > 200)
                m_cutBy.clear();
            m_cutBy[cMessage.TargetId] = cMe;
            spdlog::info("Shackles: {:X} cuts {:X} loose", cMe, cMessage.TargetId);
        }
        break;
    case RequestShackle::kTell:
        if (cMessage.How < static_cast<uint8_t>(Shackles::How::kGetsIn) && cIsClose(cMessage.TargetId, kOrderReach))
            m_shackles.Tell(cMessage.TargetId, cMe, static_cast<Shackles::How>(cMessage.How));
        break;
    case RequestShackle::kGetIn:
        if (cCart == m_carts.end() || cCart->second.What.Speed > 0.f || AwayFrom(cMessage.TargetId, cCart->second.What) > kCartReach)
            Say(player, "The cart has to stand, and they have to be close to it.");
        else if (!m_shackles.GetIn(cMessage.TargetId, cMe, cMessage.CartId, TakenIn(cCart->second)))
            Say(player, "The cart is full.");
        break;
    case RequestShackle::kIsIn:
    {
        const auto cWho = static_cast<entt::entity>(cMessage.TargetId);
        const auto* pOwner = m_world.valid(cWho) ? m_world.try_get<OwnerComponent>(cWho) : nullptr;
        if (pOwner && pOwner->GetOwner() == &player)
            m_shackles.IsIn(cMessage.TargetId);
        break;
    }
    case RequestShackle::kSubdue: // only the game that runs the attacker knows it
    {
        const auto cWho = static_cast<entt::entity>(cMessage.TargetId);
        const auto* pOwner = m_world.valid(cWho) ? m_world.try_get<OwnerComponent>(cWho) : nullptr;
        if (pOwner && pOwner->GetOwner() == &player)
            m_world.ctx().at<BattleService>().Subdue(cMessage.TargetId, cMessage.CartId);
        break;
    }
    case RequestShackle::kYield:
    {
        const auto cWho = static_cast<entt::entity>(cMessage.TargetId);
        const auto* pOwner = m_world.valid(cWho) ? m_world.try_get<OwnerComponent>(cWho) : nullptr;
        if (pOwner && pOwner->GetOwner() == &player)
            m_world.ctx().at<BattleService>().HeadYields(cMessage.TargetId);
        break;
    }
    case RequestShackle::kDown: // only the game that runs somebody knows it
    {
        const auto cWho = static_cast<entt::entity>(cMessage.TargetId);
        const auto* pOwner = m_world.valid(cWho) ? m_world.try_get<OwnerComponent>(cWho) : nullptr;
        if (cMessage.TargetId == cMe || (pOwner && pOwner->GetOwner() == &player))
            m_world.ctx().at<BattleService>().HeadDown(cMessage.TargetId);
        break;
    }
    case RequestShackle::kRide:
    {
        if (cCart == m_carts.end() || m_shackles.Find(cMe) || AwayFrom(cMe, cCart->second.What) > kCartReach)
            break;
        auto taken = TakenIn(cCart->second);
        const bool cWantsReins = cMessage.How == 1 && cCart->second.What.IsForPlayers;
        uint8_t seat = PrisonerCart::kNoSeat;
        if (cWantsReins && !taken[PrisonerCart::kDriver])
            seat = PrisonerCart::kDriver;
        for (uint8_t i = 0; seat == PrisonerCart::kNoSeat && i < PrisonerCart::kPrisoners; ++i)
        {
            if (!taken[i])
                seat = i;
        }
        if (seat == PrisonerCart::kNoSeat)
        {
            Say(player, "The cart is full.");
            break;
        }
        for (auto& [id, shown] : m_carts)
            std::replace(shown.Guests.begin(), shown.Guests.end(), cMe, 0u);
        cCart->second.Guests[seat] = cMe;
        m_nextSecond = {};
        break;
    }
    case RequestShackle::kGetOff:
        for (auto& [id, shown] : m_carts)
        {
            if (shown.Guests[PrisonerCart::kDriver] == cMe && shown.What.IsForPlayers)
                shown.What.Speed = 0.f;
            std::replace(shown.Guests.begin(), shown.Guests.end(), cMe, 0u);
        }
        m_nextSecond = {};
        break;
    case RequestShackle::kDrive:
        for (auto& [id, shown] : m_carts)
        {
            if (shown.Guests[PrisonerCart::kDriver] == cMe && shown.What.IsForPlayers && !shown.HasStopped)
                shown.What.Speed = cMessage.How ? PrisonerCart::kWalks : 0.f;
        }
        m_nextSecond = {};
        break;
    case RequestShackle::kGiveUp:
        m_gaveUp[cMe] = Clock::now();
        if (cMessage.How == 2) // to that guard, and to jail
        {
            NotifyNpcTalk tell{};
            tell.ServerId = cMessage.TargetId;
            tell.PlayerServerId = cMe;
            tell.Action = LeadOff(*cBody, static_cast<entt::entity>(cMessage.TargetId)) ? "law led" : "law cell";
            spdlog::info("Shackles: {:X} goes to jail with {:X}: {}", cMe, cMessage.TargetId, tell.Action.c_str());
            player.Send(tell);
        }
        break;
    default: break;
    }
}

void ShackleService::OnRemove(const CharacterRemoveEvent& acEvent) noexcept
{
    m_shackles.Gone(acEvent.ServerId);
    m_gaveUp.erase(acEvent.ServerId);
    for (auto& [id, shown] : m_carts)
    {
        std::replace(shown.Guests.begin(), shown.Guests.end(), acEvent.ServerId, 0u);
        if (shown.DriverId == acEvent.ServerId)
            shown.DriverId = 0;
        if (shown.HorseId == acEvent.ServerId)
            shown.HorseId = 0;
    }
}

void ShackleService::OnLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const auto cBody = acEvent.pPlayer ? acEvent.pPlayer->GetCharacter() : std::nullopt;
    if (!cBody)
        return;
    // Leaving the game is no way out of an arrest: they are locked up when they come back, and the time runs already
    if (const auto it = m_arrests.find(World::ToInteger(*cBody)); it != m_arrests.end() && m_shackles.Find(it->first))
    {
        const uint8_t cSide = it->second.Side;
        m_arrests.erase(it);
        m_world.ctx().at<PrisonService>().LockUp(*cBody, cSide, BattleRoad::kPlaces);
    }
    // Nor is it one out of a guard's walk to jail
    if (const auto it = m_marches.find(World::ToInteger(*cBody)); it != m_marches.end() && m_shackles.Find(it->first))
    {
        const size_t cCity = it->second.City;
        const uint8_t cSide = m_shackles.Find(it->first)->Side;
        m_marches.erase(it);
        m_world.ctx().at<PrisonService>().LockUp(*cBody, cSide, cCity, true);
    }
    OnRemove(CharacterRemoveEvent(World::ToInteger(*cBody)));
}

void ShackleService::WatchDead() noexcept
{
    std::vector<uint32_t> gone;
    const auto cIsGone = [&](uint32_t aWho)
    {
        const auto cWho = static_cast<entt::entity>(aWho);
        const auto* pCharacter = m_world.valid(cWho) ? m_world.try_get<CharacterComponent>(cWho) : nullptr;
        return !pCharacter || pCharacter->IsDead();
    };
    for (const auto& bond : m_shackles.All())
    {
        if (cIsGone(bond.Who))
            gone.push_back(bond.Who);
        else if (bond.By && cIsGone(bond.By))
            gone.push_back(bond.By);
    }
    for (const uint32_t cWho : gone)
        m_shackles.Gone(cWho);
}

void ShackleService::Finish() noexcept
{
    for (const auto& end : m_shackles.TakeEnded())
        m_world.GetDispatcher().trigger(BondEndedEvent{static_cast<entt::entity>(end.Who), end.By ? static_cast<entt::entity>(end.By) : entt::entity{entt::null}});
}

// ---- Carts -----------------------------------------------------------------------------------------------------------------

std::optional<PrisonerCart::Pose> ShackleService::PoseOf(const Cart& acCart) const noexcept
{
    const BattleRoad* pRoad = BattleRoad::Of(acCart.From, acCart.To, acCart.IsAround);
    return pRoad ? std::optional(PrisonerCart::On(*pRoad, acCart.Way)) : std::nullopt;
}

float ShackleService::AwayFrom(uint32_t aWho, const Cart& acCart) const noexcept
{
    const auto cWho = static_cast<entt::entity>(aWho);
    const auto* pMovement = m_world.valid(cWho) ? m_world.try_get<MovementComponent>(cWho) : nullptr;
    const auto* pCell = pMovement ? m_world.try_get<CellIdComponent>(cWho) : nullptr;
    const auto cPose = PoseOf(acCart);
    return pCell && cPose && pCell->WorldSpaceId == IdOf(kSkyrim, kTamriel) ? Flat(pMovement->Position, *cPose) : 1e9f;
}

std::array<bool, PrisonerCart::kSeats> ShackleService::TakenIn(const Shown& acShown) const noexcept
{
    std::array<bool, PrisonerCart::kSeats> taken{};
    for (size_t i = 0; i < taken.size(); ++i)
        taken[i] = acShown.Guests[i] != 0;
    taken[PrisonerCart::kDriver] = taken[PrisonerCart::kDriver] || !acShown.What.IsForPlayers;
    for (const auto& bond : m_shackles.All())
    {
        if (bond.Cart == acShown.What.Id && bond.Seat < taken.size())
            taken[bond.Seat] = true;
    }
    return taken;
}

void ShackleService::ShowCart(const Cart& acCart) noexcept
{
    if (!acCart.Id || !BattleRoad::Of(acCart.From, acCart.To, acCart.IsAround))
        return;
    auto [it, isNew] = m_carts.try_emplace(acCart.Id);
    const Cart cBefore = it->second.What;
    it->second.What = acCart;
    if (!isNew && acCart.IsForPlayers) // whoever has the reins decides
    {
        it->second.What.Way = cBefore.Way;
        it->second.What.Speed = cBefore.Speed;
    }
    if (it->second.HasStopped)
    {
        it->second.What.Way = cBefore.Way;
        it->second.What.Speed = 0.f;
    }
    if (isNew)
        m_nextSecond = {};
}

void ShackleService::RemoveCart(uint32_t aId) noexcept
{
    const auto it = m_carts.find(aId);
    if (it == m_carts.end())
        return;
    m_shackles.Empty(aId);
    const uint32_t cDriver = it->second.DriverId, cHorse = it->second.HorseId;
    m_carts.erase(it);
    for (const uint32_t cId : {cDriver, cHorse})
    {
        if (cId && m_world.valid(static_cast<entt::entity>(cId)))
            m_world.GetDispatcher().trigger(CharacterRemoveEvent(cId));
    }
    m_nextAll = {};
}

std::optional<uint8_t> ShackleService::PutIn(entt::entity aWho, uint32_t aCart, float aReach) noexcept
{
    const uint32_t cWho = World::ToInteger(aWho);
    const auto* pBond = m_shackles.Find(cWho);
    const auto it = m_carts.find(aCart);
    if (!pBond || it == m_carts.end() || AwayFrom(cWho, it->second.What) > std::max(aReach, kCartReach))
        return std::nullopt;
    return m_shackles.GetIn(cWho, pBond->By, aCart, TakenIn(it->second));
}

void ShackleService::EmptyCart(uint32_t aId) noexcept
{
    m_shackles.Empty(aId);
}

std::vector<entt::entity> ShackleService::InCart(uint32_t aId) const noexcept
{
    std::vector<entt::entity> people;
    for (const auto& bond : m_shackles.All())
    {
        if (aId && bond.Cart == aId && bond.Now == Shackles::How::kRides)
            people.push_back(static_cast<entt::entity>(bond.Who));
    }
    return people;
}

std::optional<double> ShackleService::WayOf(uint32_t aId) const noexcept
{
    const auto it = m_carts.find(aId);
    return it == m_carts.end() ? std::nullopt : std::optional(it->second.What.Way);
}

// The driver and the horse are people like all others: one game brings them in, everybody sees them. They come with the cart's
// number on them
void ShackleService::WatchCrew(Shown& aShown) noexcept
{
    const auto cPose = PoseOf(aShown.What);
    if (!cPose)
        return;
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    const auto cNow = Clock::now();
    Player* pNearest = nullptr;
    float nearest = kBrings;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cBody = pPlayer->GetCharacter();
        const auto* pMovement = cBody && m_world.valid(*cBody) ? m_world.try_get<MovementComponent>(*cBody) : nullptr;
        if (!pMovement || pPlayer->GetCellComponent().WorldSpaceId != cTamriel || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
            continue;
        if (const float cFar = Flat(pMovement->Position, *cPose); cFar < nearest)
        {
            nearest = cFar;
            pNearest = pPlayer;
        }
    }
    const auto cWatch = [&](uint32_t& aId, Clock::time_point& aAsked, uint32_t aPart, const GameId& acBase)
    {
        const GameId cTag(NotifySpawnEnemies::kCartTag, aShown.What.Id << 1 | aPart);
        if (aId && !m_world.valid(static_cast<entt::entity>(aId)))
            aId = 0;
        for (const auto entity : m_world.view<CharacterComponent>())
        {
            if (aId)
                break;
            const auto& character = m_world.get<CharacterComponent>(entity);
            if (character.SpawnTag == cTag && !character.IsDead())
                aId = World::ToInteger(entity);
        }
        if (aId || !pNearest || !acBase || cNow - aAsked < kAskAgain)
            return;
        aAsked = cNow;
        NotifySpawnEnemies notify{};
        notify.Tag = cTag;
        notify.WorldSpaceId = cTamriel;
        notify.Position = glm::vec3(cPose->X, cPose->Y, cPose->Z + 20.f);
        notify.Members.push_back({acBase, 1, false});
        pNearest->Send(notify);
    };
    cWatch(aShown.HorseId, aShown.AskedHorse, 0, IdOf(kSkyrim, kHorse));
    if (!aShown.What.IsForPlayers && !aShown.HasStopped)
        cWatch(aShown.DriverId, aShown.AskedDriver, 1, aShown.What.DriverBase ? IdOf(kPlugin, aShown.What.DriverBase) : kDriver ? IdOf(kSkyrim, kDriver) : GameId{});

    // Nobody holds the reins any more
    const auto* pDriver = aShown.DriverId ? m_world.try_get<CharacterComponent>(static_cast<entt::entity>(aShown.DriverId)) : nullptr;
    if (pDriver && pDriver->IsDead() && !std::exchange(aShown.HasStopped, true))
    {
        aShown.What.Speed = 0.f;
        spdlog::info("Shackles: the driver of cart {} was killed", aShown.What.Id);
        const auto cBy = pNearest ? pNearest->GetCharacter() : std::nullopt;
        m_world.GetDispatcher().trigger(CartStoppedEvent{aShown.What.Id, cBy ? *cBy : entt::entity{entt::null}});
    }
}

// ---- Arrested by people of the game, and carts that are called ---------------------------------------------------------------

std::optional<bool> ShackleService::Pleads(entt::entity aPlayer) const noexcept
{
    const auto it = m_gaveUp.find(World::ToInteger(aPlayer));
    if (it == m_gaveUp.end() || Clock::now() - it->second > kGivesUpFor || !m_world.valid(aPlayer))
        return std::nullopt;
    const auto* pValues = m_world.try_get<ActorValuesComponent>(aPlayer);
    constexpr uint32_t cHealth = 24;
    const auto cValue = [&](const auto& acList) { const auto cAt = acList.find(cHealth); return cAt == acList.end() ? 0.f : cAt->second; };
    const float cMost = pValues ? cValue(pValues->CurrentActorValues.ActorMaxValuesList) : 0.f;
    return cMost > 0.f && cValue(pValues->CurrentActorValues.ActorValuesList) < cMost * kWeak;
}

bool ShackleService::IsOn() noexcept
{
    return bShackles;
}

// aHasToPlead false: see IsAskedAgain in the client's NpcTalkService
const char* ShackleService::Arrest(entt::entity aPlayer, entt::entity aBy, uint8_t aSide, bool aHasToPlead) noexcept
{
    const auto* pHim = m_world.valid(aPlayer) ? m_world.try_get<CharacterComponent>(aPlayer) : nullptr;
    const auto* pBy = m_world.valid(aBy) ? m_world.try_get<CharacterComponent>(aBy) : nullptr;
    if (!bShackles || !pHim || !pHim->IsPlayer() || !pBy || pBy->IsDead() || aSide == Shackles::kNoSide)
        return "nobody is there to do it";
    // The helper may have asked a while ago, so the words count here but their health is looked at again
    const auto cPleads = Pleads(aPlayer);
    if (aHasToPlead && !cPleads)
        return "they haven't given up";
    if (aHasToPlead && !*cPleads)
        return "they are still too strong";
    const uint32_t cWho = World::ToInteger(aPlayer), cBy = World::ToInteger(aBy);
    const auto* pBond = m_shackles.Find(cWho); // a patrol binds them first and decides then (Steel in NpcTalkService)
    if (!(pBond && pBond->By == cBy) && !Bind(aPlayer, aBy, aSide))
        return "their hands are bound already";
    m_shackles.Tell(cWho, cBy, Shackles::How::kFollows);
    m_gaveUp.erase(cWho);
    m_arrests[cWho] = {cBy, aSide};
    spdlog::info("Shackles: {:X} is arrested by {:X} of side {}", cWho, cBy, aSide);
    return nullptr;
}

uint32_t ShackleService::BoundBy(entt::entity aHolder) const noexcept
{
    const auto& all = m_shackles.All();
    return static_cast<uint32_t>(std::count_if(all.begin(), all.end(), [&](const Shackles::Bond& acBond) { return acBond.By == World::ToInteger(aHolder) && !acBond.Cart; }));
}

std::optional<uint32_t> ShackleService::SendCarriage(uint8_t aSide, size_t aCity, float aX, float aY) noexcept
{
    CartCall::Rules rules;
    auto cSpot = CartCall::FindFrom(aCity, aX, aY, 3.f * rules.MostOff);
    if (!cSpot) // no road of that city goes by there: one from wherever the side has a place
        return SendCart(aSide, aX, aY);
    rules.ComesWithin = 1e7; // it sets out in the city
    rules.Waits = 420.;
    Trip trip;
    trip.IsWagon = true;
    trip.Id = kOwnTrips + ++m_lastTrip;
    trip.Side = aSide;
    trip.Is = CartCall(*cSpot, rules);
    spdlog::info("Shackles: carriage {} of side {} leaves {} for {:.0f} {:.0f}, {:.0f} up the road", trip.Id, aSide, War::NameOf(aCity), cSpot->X, cSpot->Y, cSpot->Way);
    m_trips[trip.Id] = trip;
    return trip.Id;
}

std::optional<glm::vec3> ShackleService::TripAt(uint32_t aId) const noexcept
{
    const auto it = m_carts.find(aId);
    const auto cPose = it != m_carts.end() ? PoseOf(it->second.What) : std::nullopt;
    return cPose ? std::optional(glm::vec3(cPose->X, cPose->Y, cPose->Z)) : std::nullopt;
}

bool ShackleService::Damage(uint32_t aId, double aPart) noexcept
{
    const auto cTrip = m_trips.find(aId);
    const auto cShown = m_carts.find(aId);
    if (cTrip == m_trips.end() || cShown == m_carts.end() || cTrip->second.IsBroken || aPart <= 0.)
        return false;
    cTrip->second.Health -= aPart;
    if (cTrip->second.Health > 0.)
        return false;
    cTrip->second.IsBroken = true;
    cShown->second.HasStopped = true;
    cShown->second.What.Speed = 0.f;
    // Whoever rode along free gets down
    for (size_t seat = 0; seat < PrisonerCart::kPrisoners; ++seat)
        cShown->second.Guests[seat] = 0;
    m_nextSecond = {};
    m_nextAll = {};
    spdlog::info("Shackles: carriage {} is broken", aId);
    return true;
}

std::optional<uint32_t> ShackleService::SendCarriageTo(uint8_t aSide, size_t aFrom, size_t aTo) noexcept
{
    const BattleRoad* pRoad = aFrom != aTo ? BattleRoad::Of(aFrom, aTo) : nullptr;
    if (!pRoad)
        return std::nullopt;
    const auto cAt = pRoad->At(0.);
    Trip trip;
    trip.Id = kOwnTrips + ++m_lastTrip;
    trip.Side = aSide;
    trip.IsWagon = true;
    trip.Dest = aTo;
    trip.Is = CartCall(CartCall::Spot{aFrom, aTo, 0., 0.f, cAt.X, cAt.Y, cAt.Z}, CartCall::Rules{});
    trip.Is.Turn(aFrom, aTo, 0., kDrivesEmpty);
    spdlog::info("Shackles: carriage {} of side {} drives from {} to {}, {:.0f} units", trip.Id, aSide, War::NameOf(aFrom), War::NameOf(aTo), pRoad->GetLength());
    m_trips[trip.Id] = trip;
    return trip.Id;
}

bool ShackleService::Redirect(uint32_t aId, uint8_t aSide, size_t aTo) noexcept
{
    const auto it = m_trips.find(aId);
    if (it == m_trips.end() || it->second.Side != aSide || it->second.IsBroken || !CaptiveGround::Has(aTo))
        return false;
    it->second.Dest = aTo;
    // Still on its way to where it was called: first that, then the new city
    return it->second.Is.Now == CartCall::Stage::kComes || TurnFor(it->second);
}

// Of all the roads that end in that city the one that goes by closest to where it is now, and of those the shortest way
bool ShackleService::TurnFor(Trip& aTrip) noexcept
{
    const BattleRoad* pNow = BattleRoad::Of(aTrip.Is.GetFrom(), aTrip.Is.GetTo());
    const auto cShown = m_carts.find(aTrip.Id);
    if (!pNow || !CaptiveGround::Has(aTrip.Dest))
        return false;
    const auto cHere = pNow->At(cShown != m_carts.end() ? cShown->second.What.Way : aTrip.Is.Way);
    // With people in it, at the pace the guards keep up with. A player who sits in it doesn't have to sit through an hour of that
    const auto cAboard = InCart(aTrip.Id);
    const bool cHasPlayer = std::any_of(cAboard.begin(), cAboard.end(), [&](entt::entity aWho) {
        const auto* pCharacter = m_world.valid(aWho) ? m_world.try_get<CharacterComponent>(aWho) : nullptr;
        return pCharacter && pCharacter->IsPlayer();
    });
    if (!aTrip.Is.Head(cHere.X, cHere.Y, aTrip.Dest, cAboard.empty() ? kDrivesEmpty : PrisonerCart::kWalks, cHasPlayer ? 600. : 1e9))
        return false;
    if (cShown != m_carts.end())
    {
        cShown->second.What.From = aTrip.Is.GetFrom();
        cShown->second.What.To = aTrip.Is.GetTo();
        cShown->second.What.Way = aTrip.Is.Way;
    }
    m_nextSecond = {};
    m_nextAll = {};
    return true;
}

void ShackleService::Seat(uint32_t aTrip, uint32_t aGuard, uint32_t aWho) noexcept
{
    const auto it = m_carts.find(aTrip);
    const auto cGuard = static_cast<entt::entity>(aGuard);
    const auto* pGuard = m_world.valid(cGuard) ? m_world.try_get<CharacterComponent>(cGuard) : nullptr;
    if (it == m_carts.end() || !pGuard || pGuard->IsPlayer() || pGuard->IsDead())
        return;
    auto taken = TakenIn(it->second);
    auto& guests = it->second.Guests;
    if (std::find(guests.begin(), guests.end(), aGuard) == guests.end())
    {
        // The seat beside the prisoners. None left: he walks, and the march is from the cart as for a called guard
        size_t seat = PrisonerCart::kPrisoners;
        while (seat-- > 0 && taken[seat])
            ;
        if (seat >= PrisonerCart::kPrisoners)
            return;
        guests[seat] = aGuard;
    }
    std::erase_if(m_escorting, [&](const auto& acOne) { return acOne.second.Who == aWho; });
    m_escorting.push_back({aTrip, {aGuard, aWho}});
    m_nextSecond = {};
}

void ShackleService::SendToJail(entt::entity aWho, size_t aCity, uint32_t aDays) noexcept
{
    const uint32_t cWho = World::ToInteger(aWho);
    if (!CaptiveGround::Has(aCity) || !m_shackles.Find(cWho))
        return;
    m_marches.erase(cWho);
    m_arrests.erase(cWho);
    m_loose.erase(cWho);
    if (const uint32_t cCart = m_shackles.Find(cWho)->Cart)
        m_shackles.Empty(cCart);
    Jail(cWho, aCity, aDays);
}

void ShackleService::Loose(entt::entity aWho) noexcept
{
    const uint32_t cWho = World::ToInteger(aWho);
    m_arrests.erase(cWho);
    m_marches.erase(cWho);
    m_gaveUp.erase(cWho);
    std::erase_if(m_escorting, [&](const auto& acOne) { return acOne.second.Who == cWho; });
    if (m_shackles.Find(cWho))
        m_shackles.Untie(cWho, 0);
}

std::optional<uint32_t> ShackleService::SendCart(uint8_t aSide, float aX, float aY, double aDelay) noexcept
{
    const War& war = m_world.ctx().at<BattleService>().GetWar();
    std::vector<size_t> own;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (war.HolderOf(place) == aSide)
            own.push_back(place);
    }
    CartCall::Rules rules;
    auto cSpot = CartCall::Find(aX, aY, own, rules.MostOff);
    if (!cSpot)
        return std::nullopt;
    // Not into one another: a cart that is called where one stands already waits a length behind it
    if (const BattleRoad* pRoad = BattleRoad::Of(cSpot->From, cSpot->To))
    {
        for (int tries = 0; tries < 8; ++tries)
        {
            const bool cIsTaken = std::any_of(m_trips.begin(), m_trips.end(), [&](const auto& acTrip) {
                const auto& other = acTrip.second.Is;
                return other.Now < CartCall::Stage::kGoesHome && std::hypot(other.Where.X - cSpot->X, other.Where.Y - cSpot->Y) < 600.f;
            });
            if (!cIsTaken || cSpot->Way <= 400.)
                break;
            cSpot->Way = std::max(cSpot->Way - 700., 400.);
            const auto cAt = pRoad->At(cSpot->Way);
            cSpot->X = cAt.X;
            cSpot->Y = cAt.Y;
            cSpot->Z = cAt.Z;
        }
    }
    rules.ComesWithin += std::clamp(aDelay, 0., 600.);
    Trip trip;
    trip.Id = kOwnTrips + ++m_lastTrip;
    trip.Side = aSide;
    trip.Is = CartCall(*cSpot, rules);
    spdlog::info("Shackles: cart {} of side {} comes from {} to {:.0f} {:.0f}, {:.0f} away from where it was called", trip.Id, aSide, War::NameOf(cSpot->From), cSpot->X, cSpot->Y, cSpot->Off);
    m_trips[trip.Id] = trip;
    return trip.Id;
}

void ShackleService::SendHome(uint32_t aId) noexcept
{
    if (const auto it = m_trips.find(aId); it != m_trips.end())
        it->second.Is.Go();
}

void ShackleService::WatchTrips(double aSeconds) noexcept
{
    std::vector<uint32_t> gone;
    std::vector<CartArrivedEvent> arrived;
    for (auto& [id, trip] : m_trips)
    {
        const auto cShown = m_carts.find(id);
        const bool cIsStopped = cShown != m_carts.end() && cShown->second.HasStopped;
        // Ready when somebody is in it, and nobody bound stands next to it who still has to get in
        bool hasSomebody = false, isWaiting = false;
        for (const auto& bond : m_shackles.All())
        {
            if (bond.Cart == id)
                (bond.Now == Shackles::How::kRides ? hasSomebody : isWaiting) = true;
            else if (!bond.Cart && cShown != m_carts.end() && AwayFrom(bond.Who, cShown->second.What) < kCartReach)
                isWaiting = isWaiting || InCart(id).size() < trip.Seats;
        }
        const auto cBefore = trip.Is.Now;
        const double cStopped = trip.Is.In;
        trip.Is.Tick(aSeconds, hasSomebody && !isWaiting, cIsStopped);
        if (trip.Is.Now == CartCall::Stage::kGoesHome && cBefore != CartCall::Stage::kGoesHome && trip.Dest < BattleRoad::kPlaces && trip.Is.GetTo() != trip.Dest)
            TurnFor(trip);
        if (cIsStopped) // it stands there with nobody at the reins. In a while somebody has taken it away
            trip.Is.In = cStopped + aSeconds;
        if (trip.Is.IsGone() || (cIsStopped && trip.Is.In > 300.))
        {
            gone.push_back(id);
            continue;
        }
        Cart cart{};
        cart.Id = id;
        cart.From = trip.Is.GetFrom();
        cart.To = trip.Is.GetTo();
        cart.Way = trip.Is.Way;
        cart.Speed = trip.Is.Speed;
        cart.Side = trip.Side;
        ShowCart(cart);
        if (trip.Is.Now == cBefore || trip.Is.Now != CartCall::Stage::kIsHome)
            continue;
        // At the end of a road on the way to the city somebody chose: on from there
        if (trip.Dest < BattleRoad::kPlaces && trip.Is.GetTo() != trip.Dest && TurnFor(trip))
            continue;
        CartArrivedEvent event{id, trip.Is.GetTo(), trip.Side, {}};
        for (const auto cWho : InCart(id))
            event.People.push_back(cWho);
        arrived.push_back(std::move(event));
    }
    for (const uint32_t cId : gone)
    {
        const auto cTrip = m_trips.find(cId);
        const size_t cHome = cTrip == m_trips.end() ? BattleRoad::kPlaces : cTrip->second.Is.Where.From;
        if (cTrip != m_trips.end() && cTrip->second.IsWagon && !cTrip->second.IsBroken && cTrip->second.Is.Now == CartCall::Stage::kIsHome)
            m_world.ctx().at<BattleService>().GetWar().CarriageHome(cTrip->second.Side, cTrip->second.Is.GetTo());
        m_trips.erase(cId);
        RemoveCart(cId);
        for (const auto& [trip, escort] : m_escorting)
        {
            const auto cWho = static_cast<entt::entity>(escort.Who);
            if (trip == cId && m_shackles.Find(escort.Who) && m_shackles.Find(escort.Who)->By == escort.Guard && MarchToJail(cWho, cHome))
                spdlog::info("Shackles: {:X} goes on on foot, their carriage stays behind", escort.Who);
        }
        std::erase_if(m_escorting, [&](const auto& acOne) { return acOne.first == cId; });
    }
    for (CartArrivedEvent& event : arrived)
    {
        std::vector<entt::entity> people;
        for (const auto cWho : event.People)
        {
            const auto* pCharacter = m_world.valid(cWho) ? m_world.try_get<CharacterComponent>(cWho) : nullptr;
            if (!pCharacter || !pCharacter->IsPlayer())
            {
                people.push_back(cWho);
                continue;
            }
            const uint32_t cPlayer = World::ToInteger(cWho);
            m_arrests.erase(cPlayer);
            uint32_t guard = 0;
            for (const auto& [trip, escort] : m_escorting)
            {
                if (trip == event.Id && escort.Who == cPlayer)
                    guard = escort.Guard;
            }
            // Whoever arrested them rode along: both get off, and he walks them into the jail of that city
            const auto* pBond = m_shackles.Find(cPlayer);
            if (guard && pBond && pBond->By == guard && CaptiveGround::Has(event.Place))
            {
                if (const auto it = m_carts.find(event.Id); it != m_carts.end())
                    std::replace(it->second.Guests.begin(), it->second.Guests.end(), guard, 0u);
                m_shackles.Empty(event.Id);
                if (MarchToJail(cWho, event.Place))
                    continue;
            }
            m_world.ctx().at<PrisonService>().LockUp(cWho, event.Side, event.Place, CaptiveGround::Has(event.Place)); // that city's own jail house
        }
        std::erase_if(m_escorting, [&](const auto& acOne) { return acOne.first == event.Id; });
        const size_t cPlayers = event.People.size() - people.size();
        event.People = std::move(people);
        spdlog::info("Shackles: cart {} is home in {}, with {} people and {} players", event.Id, War::NameOf(event.Place), event.People.size(), cPlayers);
        m_world.GetDispatcher().trigger(event);
        m_world.ctx().at<BattleService>().Delivered(event.People, event.Side, event.Place);
    }
}

void ShackleService::WatchArrests(double aSeconds) noexcept
{
    m_walks.clear();
    std::vector<std::pair<uint32_t, uint8_t>> ledOff;
    for (auto it = m_arrests.begin(); it != m_arrests.end();)
    {
        auto& [who, arrest] = *it;
        const auto* pBond = m_shackles.Find(who);
        if (!pBond || pBond->Side != arrest.Side) // loose, or whoever arrested them is dead
        {
            it = m_arrests.erase(it);
            continue;
        }
        arrest.Since += aSeconds;
        m_shackles.Keep(who); // an arrest is not a rope one works loose
        if (!pBond->Cart)
        {
            const Trip* pTrip = nullptr;
            float nearest = 3.f * CartCall::Rules{}.MostOff;
            for (const auto& [id, trip] : m_trips)
            {
                const auto cShown = m_carts.find(id);
                const float cFar = cShown != m_carts.end() && trip.Side == arrest.Side && trip.Is.Now <= CartCall::Stage::kWaits && !cShown->second.HasStopped ? AwayFrom(who, cShown->second.What) : 1e9f;
                const float cWillBe = cFar < 1e8f ? std::hypot(trip.Is.Where.X - GetPlace(who).x, trip.Is.Where.Y - GetPlace(who).y) : 1e9f;
                if (cWillBe >= nearest || InCart(id).size() >= trip.Seats)
                    continue;
                nearest = cWillBe;
                pTrip = &trip;
            }
            if (!pTrip && !std::exchange(arrest.HasCalled, true))
            {
                const glm::vec3 cAt = GetPlace(who);
                arrest.HasNoRoad = !IsUnderTheSky(who) || !m_world.ctx().at<BattleService>().CallCarriage(arrest.Side, cAt.x, cAt.y);
            }
            else if (pTrip && pTrip->Is.Now == CartCall::Stage::kWaits && nearest < kCartReach)
            {
                if (PutIn(static_cast<entt::entity>(who), pTrip->Id))
                    Seat(pTrip->Id, arrest.By, who);
            }
            else if (pTrip)
                m_walks[arrest.By] = glm::vec3(pTrip->Is.Where.X, pTrip->Is.Where.Y, pTrip->Is.Where.Z);
            if (pTrip && pTrip->Is.Now == CartCall::Stage::kComes) // it is coming: they wait for it, however long the road
                arrest.Since -= aSeconds;
            // No road goes there, or something is in the way: they get there without anybody having to watch it
            if (arrest.Since > (arrest.HasNoRoad ? kNoCart : kWaitsForCart))
            {
                ledOff.emplace_back(who, arrest.Side);
                it = m_arrests.erase(it);
                continue;
            }
        }
        ++it;
    }
    for (const auto& [who, side] : ledOff)
        m_world.ctx().at<PrisonService>().LockUp(static_cast<entt::entity>(who), side, BattleRoad::kPlaces);
}

glm::vec3 ShackleService::GetPlace(uint32_t aWho) const noexcept
{
    const auto cWho = static_cast<entt::entity>(aWho);
    const auto* pMovement = m_world.valid(cWho) ? m_world.try_get<MovementComponent>(cWho) : nullptr;
    return pMovement ? pMovement->Position : glm::vec3{};
}

bool ShackleService::IsUnderTheSky(uint32_t aWho) const noexcept
{
    const auto cWho = static_cast<entt::entity>(aWho);
    const auto* pCell = m_world.valid(cWho) ? m_world.try_get<CellIdComponent>(cWho) : nullptr;
    return pCell && pCell->WorldSpaceId == IdOf(kSkyrim, kTamriel);
}

// ---- All the time ----------------------------------------------------------------------------------------------------------

void ShackleService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextSecond && !(m_last != Clock::time_point{} && cNow - m_last > 200ms))
        return;
    const double cSeconds = m_last == Clock::time_point{} ? 0. : std::min(std::chrono::duration<double>(cNow - m_last).count(), 5.);
    m_last = cNow;
    Shackles::Rules rules;
    rules.PlayerFreeAfter = std::clamp(uPlayerBound.value_as<uint32_t>(), 10u, 3600u);
    m_shackles.SetRules(rules);
    m_shackles.Tick(cSeconds);
    WatchDead();
    for (auto& [id, shown] : m_carts)
    {
        const BattleRoad* pRoad = BattleRoad::Of(shown.What.From, shown.What.To, shown.What.IsAround);
        if (pRoad && (shown.What.IsForPlayers || shown.IsTest) && shown.What.Speed > 0.f)
        {
            shown.What.Way = PrisonerCart::WayAfter(shown.What.Way, shown.What.Speed, cSeconds, pRoad->GetLength());
            if (shown.What.Way >= pRoad->GetLength())
                shown.What.Speed = 0.f;
        }
    }
    Finish();
    const bool cHasChanged = m_shackles.TakeChanged();
    if (cNow >= m_nextSecond)
    {
        m_nextSecond = cNow + 1s;
        const double cSince = m_lastSecond == Clock::time_point{} ? 0. : std::min(std::chrono::duration<double>(cNow - m_lastSecond).count(), 5.);
        m_lastSecond = cNow;
        WatchTrips(cSince);
        WatchArrests(cSince);
        WatchMarches(cSince);
        std::vector<uint32_t> ids; // a listener may take a cart away
        for (const auto& [id, shown] : m_carts)
            ids.push_back(id);
        for (const uint32_t cId : ids)
        {
            if (const auto it = m_carts.find(cId); it != m_carts.end())
                WatchCrew(it->second);
        }
        const bool cIsAll = cHasChanged || cNow >= m_nextAll;
        if (cIsAll)
            m_nextAll = cNow + 5s;
        Tell(cIsAll);
    }
    else if (cHasChanged)
        Tell(true);
}

void ShackleService::Tell(bool aIsAll) noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    NotifyShackles bonds{};
    m_world.ctx().at<PrisonService>().Links(bonds);
    for (const auto& bond : m_shackles.All())
        bonds.Bonds.push_back({bond.Who, bond.By, static_cast<uint8_t>(bond.Now), bond.Seat, bond.Cart, bond.IsLent});
    for (const auto& [who, at] : m_thiefWalks)
    {
        NotifyShackles::Walk walk{};
        walk.Who = who;
        walk.At = at;
        if (const auto it = m_thiefMarks.find(who); it != m_thiefMarks.end())
            walk.Victim = it->second;
        bonds.Walks.push_back(walk);
    }
    for (const auto& [guard, victim] : m_hunts)
    {
        NotifyShackles::Walk walk{};
        walk.Who = guard;
        walk.Victim = victim;
        walk.At = GetPlace(victim);
        bonds.Walks.push_back(walk);
    }
    for (const auto& [who, at] : m_walks)
    {
        NotifyShackles::Walk walk{};
        walk.Who = who;
        walk.At = at;
        bonds.Walks.push_back(walk);
    }
    for (const auto& [who, jailed] : m_jailed)
    {
        NotifyShackles::Place place{};
        place.Who = who;
        const CaptiveGround* pJail = CaptiveGround::Of(jailed.City);
        const auto cBeds = pJail ? pJail->Beds : std::span<const CaptiveGround::Spot>{};
        if (jailed.Out > 0.)
        {
            place.Where = cTamriel;
            place.At = jailed.Door;
        }
        else if (!cBeds.empty())
        {
            const auto& spot = cBeds[jailed.Bed % cBeds.size()];
            place.Where = IdOf(pJail->Plugin(), spot.CellId);
            place.At = glm::vec3(static_cast<float>(spot.At.X), static_cast<float>(spot.At.Y), static_cast<float>(spot.At.Z));
        }
        bonds.Places.push_back(place);
    }
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cBody = pPlayer->GetCharacter();
        const auto* pMovement = cBody && m_world.valid(*cBody) ? m_world.try_get<MovementComponent>(*cBody) : nullptr;
        if (!pMovement || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
            continue;
        NotifyShackles notify = bonds;
        for (const auto& [id, shown] : m_carts)
        {
            const Cart& cCart = shown.What;
            const auto cPose = PoseOf(cCart);
            if (!cPose || pPlayer->GetCellComponent().WorldSpaceId != cTamriel || Flat(pMovement->Position, *cPose) > kSees)
                continue;
            NotifyShackles::Cart cart{};
            cart.Id = id;
            cart.World = cTamriel;
            cart.From = static_cast<uint32_t>(cCart.From);
            cart.To = static_cast<uint32_t>(cCart.To);
            cart.IsAround = cCart.IsAround;
            cart.Way = static_cast<uint32_t>(std::max(cCart.Way, 0.) * 10.);
            cart.Speed = static_cast<uint32_t>(std::max(cCart.Speed, 0.f) * 10.f);
            cart.Side = cCart.Side;
            cart.HorseId = shown.HorseId;
            cart.DriverId = shown.DriverId;
            cart.Guests.assign(shown.Guests.begin(), shown.Guests.end());
            notify.Carts.push_back(std::move(cart));
        }
        if (aIsAll || !notify.Carts.empty())
            pPlayer->Send(notify);
    }
}

void ShackleService::Command(const std::string& acLine) noexcept
{
    auto out = spdlog::get("ConOut");
    std::istringstream words(acLine);
    std::string what;
    words >> what;
    if (what == "bind" || what == "free" || what == "tell" || what == "in") // ids as the server has them, in hex
    {
        uint32_t who{}, by{}, more{};
        words >> std::hex >> who >> by >> more;
        const auto cWho = static_cast<entt::entity>(who), cBy = by ? static_cast<entt::entity>(by) : entt::entity{entt::null};
        const bool cIsDone = what == "bind" ? Bind(cWho, cBy, Shackles::kNoSide) : what == "free" ? Untie(cWho, cBy) : what == "tell" ? more < 4 && m_shackles.Tell(who, by, static_cast<Shackles::How>(more)) : PutIn(cWho, by).has_value();
        out->info("{} {:X}: {}", what, who, cIsDone);
    }
    else if (what == "cart") // cart <id> <from> <to> <percent of the way> [player]: one for tests that drives by itself, or waits for a player
    {
        Cart cart{};
        double part = 0.;
        std::string whose;
        words >> cart.Id >> cart.From >> cart.To >> part >> whose;
        const BattleRoad* pRoad = BattleRoad::Of(cart.From, cart.To);
        if (!cart.Id || !pRoad)
            return out->info("There's no such road");
        cart.Way = std::clamp(part, 0., 100.) / 100. * pRoad->GetLength();
        cart.IsForPlayers = whose == "player";
        RemoveCart(cart.Id);
        ShowCart(cart);
        m_carts[cart.Id].IsTest = true;
        const auto cPose = PrisonerCart::On(*pRoad, cart.Way);
        out->info("Cart {} stands at {:.0f} {:.0f} {:.0f}", cart.Id, cPose.X, cPose.Y, cPose.Z);
    }
    else if (what == "call") // call <side> <x> <y>
    {
        std::string side;
        float x{}, y{};
        words >> side >> x >> y;
        const size_t cSide = BattleSide::Find(side);
        const auto cId = cSide < BattleSide::All().size() ? SendCart(static_cast<uint8_t>(cSide), x, y) : std::nullopt;
        out->info("{}", cId ? fmt::format("Cart {} is on its way", *cId) : std::string("No cart can get there"));
    }
    else if (what == "arrest") // arrest <player> <by> <side>: without having given up
    {
        uint32_t who{}, by{};
        std::string side;
        words >> std::hex >> who >> by >> side;
        const size_t cSide = BattleSide::Find(side);
        if (cSide >= BattleSide::All().size() || !Bind(static_cast<entt::entity>(who), static_cast<entt::entity>(by), static_cast<uint8_t>(cSide)))
            return out->info("Not possible");
        m_shackles.Tell(who, by, Shackles::How::kFollows);
        m_arrests[who] = {by, static_cast<uint8_t>(cSide)};
    }
    else if (what == "march") // march <who> <city 0..8> [days]: somebody a guard holds, to jail
    {
        uint32_t who{}, days = 1;
        size_t city{};
        words >> std::hex >> who >> std::dec >> city >> days;
        out->info("march {:X}: {}", who, MarchToJail(static_cast<entt::entity>(who), city, days));
    }
    else if (what == "drive") // drive <id> <speed>
    {
        uint32_t id{};
        float speed{};
        words >> id >> speed;
        if (const auto it = m_carts.find(id); it != m_carts.end())
            it->second.What.Speed = std::clamp(speed, 0.f, 600.f);
    }
    else if (what == "away")
    {
        uint32_t id{};
        words >> id;
        RemoveCart(id);
    }
    else
    {
        for (const auto& bond : m_shackles.All())
            out->info("{:X}, held by {:X} (side {}), does {}, cart {} seat {}{}, {:.0f} s", bond.Who, bond.By, bond.Side, static_cast<int>(bond.Now), bond.Cart, bond.Seat, bond.IsLent ? ", lent" : "", bond.Since);
        for (const auto& [id, shown] : m_carts)
            out->info("Cart {} from {} to {}, way {:.0f}, speed {:.0f}, driver {:X}, horse {:X}{}", id, shown.What.From, shown.What.To, shown.What.Way, shown.What.Speed, shown.DriverId, shown.HorseId, shown.HasStopped ? ", stopped" : "");
        out->info("/shackle bind <who> [by], free <who>, tell <who> <by> <0 stay, 1 follow, 2 sit, 3 kneel>, in <who> <cart>, cart <id> <from> <to> <percent> [player], drive <id> <speed>, away <id>, call <side> <x> <y>, arrest <player> <by> <side>");
    }
}
