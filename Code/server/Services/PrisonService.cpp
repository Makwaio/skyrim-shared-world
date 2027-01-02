#include <Services/PrisonService.h>

#include <ChatMessageTypes.h>
#include <Components.h>
#include <GameServer.h>
#include <Services/BattleService.h>
#include <Services/CaptiveGround.h>
#include <Services/CalendarService.h>
#include <Services/NpcTalkService.h>
#include <Services/ShackleService.h>
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>
#include <Messages/RequestQuestRewards.h>
#include <World.h>

#include <Events/UpdateEvent.h>
#include <Messages/NotifyCaptivity.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/NotifyTeleport.h>
#include <Messages/RequestCaptivity.h>
#include <Structs/BattleGround.h>
#include <Structs/BattleRoad.h>
#include <Structs/BattleSide.h>

#include <Setting.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace
{
Console::Setting uJailSeconds{"Gameplay:uJailSeconds", "Real seconds a player sits in an enemy's jail at most, also while they're out of the game. 60 to 7200", 900u};
Console::Setting uMineSeconds{"Gameplay:uMineSeconds", "The same for an enemy's mine", 1200u};
Console::Setting uMineOre{"Gameplay:uMineOre", "Pieces of ore after which they let a player go from there. 1 to 100", 9u};
Console::Setting uRansom{"Gameplay:uPlayerRansom", "Gold for which they let a player go", 1000u};

constexpr const char* kSkyrim = "Skyrim.esm";
constexpr const char* kPlugin = "TogetherBattles.esp";
constexpr uint32_t kGuards = 1u << 29; // of tags with kCartTag, no cart has such a number
constexpr float kWayOut = 450.f;       // from the guard's place by the door
constexpr float kReach = 2500.f;       // of the guards
constexpr uint32_t kEscort = 1u << 28; // of the guards' tags: the one who walks them
constexpr double kWalksAtMost = 600.;  // then their game just puts them there
constexpr auto kGuardAgain = 120s;

// The Covenant holds no city: whoever it arrests sits in the Dragonborn's own jail, the room in his town
bool IsCovenants(uint8_t aSide) noexcept
{
    return aSide == BattleSide::Find("dragonborn");
}
constexpr const char* kHisHome = "TogetherDragonbornHome.esp";
constexpr uint32_t kHisJail = 0x5001;
const glm::vec3 kHisBed{690.f, -380.f, 10.f};

std::string Lower(std::string aText) noexcept
{
    std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return aText;
}

// What the war's own planning has decided. In a template, so that it's left out where the war can't do that yet
template <class TWar, class TFree, class TSend> void HearFromWar(TWar& aWar, const TFree& acFree, const TSend& acSend) noexcept
{
    if constexpr (requires { aWar.TakeFreed(); })
    {
        for (const auto& freed : aWar.TakeFreed())
            acFree(freed.Account, freed.IsRansomed);
    }
    if constexpr (requires { aWar.TakeCarriageCalls(); })
    {
        for (const auto& call : aWar.TakeCarriageCalls())
            acSend(call);
    }
}
} // namespace

PrisonService::PrisonService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&PrisonService::OnUpdate>(this);
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestCaptivity>>().connect<&PrisonService::OnRequest>(this);
}

GameId PrisonService::IdOf(const char* acpPlugin, uint32_t aId) const noexcept
{
    uint32_t modId = 0;
    return WorldFiles::ModNameToId(m_world, acpPlugin, modId) ? GameId(modId, aId) : GameId{};
}

void PrisonService::Say(Player& aPlayer, const std::string& acText) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.ChatMessage = acText.c_str();
    aPlayer.Send(chat);
}

void PrisonService::SayAll(const std::string& acText) const noexcept
{
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (m_world.GetWorldStoreService().IsInWorld(pPlayer))
            Say(*pPlayer, acText);
    }
}

// The account they logged in with, as the war and the War Table know them. Their name in the game may be another one
std::string PrisonService::LoginOf(const Player& acPlayer) const noexcept
{
    const std::string cAccount = m_world.GetWorldStoreService().AccountOf(&acPlayer);
    return cAccount.empty() ? Lower(std::string(acPlayer.GetUsername().c_str(), acPlayer.GetUsername().size())) : Lower(cAccount);
}

Player* PrisonService::PlayerOf(const std::string& acLogin) const noexcept
{
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (LoginOf(*pPlayer) == acLogin && m_world.GetWorldStoreService().IsInWorld(pPlayer))
            return pPlayer;
    }
    return nullptr;
}

bool PrisonService::LockUp(entt::entity aPlayer, uint8_t aSide, size_t aPlace, bool aIsJail) noexcept
{
    Player* pPlayer = nullptr;
    for (Player* pOne : m_world.GetPlayerManager())
    {
        if (pOne->GetCharacter() == aPlayer)
            pPlayer = pOne;
    }
    const auto& sides = BattleSide::All();
    if (!pPlayer || !m_isLoaded || aSide >= sides.size())
        return false;
    const War& war = m_world.ctx().at<BattleService>().GetWar();
    const auto* pMovement = m_world.try_get<MovementComponent>(aPlayer);
    glm::vec3 at = pMovement ? pMovement->Position : glm::vec3{};
    for (size_t to = 0; aPlace < BattleRoad::kPlaces && to < BattleRoad::kPlaces; ++to)
    {
        if (const BattleRoad* pRoad = to == aPlace ? nullptr : BattleRoad::Of(aPlace, to))
        {
            const auto cStart = pRoad->At(0.);
            at = glm::vec3(cStart.X, cStart.Y, cStart.Z);
            break;
        }
    }
    // The closest city they have, or just the closest one: whoever has none hides people in a mine there
    size_t city = 0;
    double best = 1e18;
    for (size_t i = 0; i < CaptiveGround::All().size(); ++i)
    {
        const auto& middle = BattleGround::All()[i].Middle;
        const double cFar = std::hypot(middle.X - at.x, middle.Y - at.y) + (war.HolderOf(i) == aSide ? 0. : 1e9);
        if (cFar < best)
        {
            best = cFar;
            city = i;
        }
    }
    if (aIsJail && CaptiveGround::Has(aPlace))
        city = aPlace;
    else if (const size_t cSeat = war.SeatOf(aSide); war.SoughtAs(LoginOf(*pPlayer)) && cSeat < CaptiveGround::All().size())
        city = cSeat;
    const auto cKind = m_kinds.find(aSide);
    const bool cHasCity = war.HolderOf(city) == aSide;
    const bool cIsMine = !IsCovenants(aSide) && !aIsJail && (!cHasCity || (cKind != m_kinds.end() ? cKind->second == Prison::Kind::kMine : (sides[aSide].Holds & BattleSide::kBuys) != 0));
    const std::string cLogin = LoginOf(*pPlayer);
    std::optional<uint8_t> own;
    if (const int cSworn = m_world.ctx().at<BattleService>().SwornTo(cLogin); cSworn >= 0) // at the War Table
        own = static_cast<uint8_t>(cSworn);
    for (const auto& [account, side] : war.GetCommanders())
    {
        if (!own && m_world.GetWorldStoreService().IsOnList(pPlayer, account.c_str()))
            own = side;
    }
    if (!m_prison.Take(cLogin, cIsMine ? Prison::Kind::kMine : Prison::Kind::kJail, aSide, own.value_or(0xFF), city))
        return false;
    m_world.ctx().at<ShackleService>().Untie(aPlayer);
    m_died.erase(cLogin);
    m_nextTell = m_nextSave = {};
    SayAll(fmt::format("{} was taken prisoner by {} and is held in {}. Break in and free them, or type !ransom {} to pay {} gold.", pPlayer->GetUsername().c_str(), sides[aSide].cpName, IsCovenants(aSide) ? "the Dragonborn's jail" : cIsMine ? Prison::MineOf(city).cpName : CaptiveGround::Of(city)->cpJail, pPlayer->GetUsername().c_str(), uRansom.value_as<uint32_t>()));
    spdlog::info("Prison: {} is held by side {} in {}, mine {}", cLogin, aSide, War::NameOf(city), cIsMine);
    return true;
}

bool PrisonService::IsDigging(size_t aCity) const noexcept
{
    return Chains::PatchOf(aCity).IsSet() && Chains::IsWorkHour(m_world.GetCalendarService().GetHour());
}

std::optional<entt::entity> PrisonService::GuardOf(size_t aCity, uint32_t aWhich, bool aIsDead) const noexcept
{
    const GameId cTag(NotifySpawnEnemies::kCartTag, kGuards | static_cast<uint32_t>(aCity) << 1 | aWhich);
    for (const auto entity : m_world.view<CharacterComponent, MovementComponent>())
    {
        const auto& character = m_world.get<CharacterComponent>(entity);
        if (character.SpawnTag == cTag && character.IsDead() == aIsDead)
            return entity;
    }
    return std::nullopt;
}

bool PrisonService::IsChained(uint32_t aBody) const noexcept
{
    for (const Player* pOne : m_world.GetPlayerManager())
    {
        const auto cBody = pOne->GetCharacter();
        if (cBody && World::ToInteger(*cBody) == aBody)
        {
            const auto* pHeld = m_prison.Find(LoginOf(*pOne));
            return pHeld && pHeld->Now == Prison::Stage::kIn && pHeld->Is == Prison::Kind::kMine && !pHeld->IsUnchained;
        }
    }
    auto& battle = m_world.ctx().at<BattleService>();
    const std::string cKey = battle.KeyOfBody(aBody);
    const auto* pSlave = cKey.empty() ? nullptr : battle.GetWar().GetCaptives().Find(cKey);
    return pSlave && pSlave->As == Captives::Fate::kSlave && pSlave->How == Captives::State::kHeld;
}

void PrisonService::Unlock(Player& aPlayer, uint32_t aTarget, uint32_t aSkill) noexcept
{
    const auto cMine = aPlayer.GetCharacter();
    const auto* pMine = cMine && m_world.valid(*cMine) ? m_world.try_get<MovementComponent>(*cMine) : nullptr;
    if (!pMine)
        return;
    const std::string cLogin = LoginOf(aPlayer);
    const auto& place = aPlayer.GetCellComponent();
    const auto cIsClose = [&](entt::entity aWho, float aReach)
    {
        const auto* pHis = m_world.valid(aWho) ? m_world.try_get<MovementComponent>(aWho) : nullptr;
        const auto* pCell = pHis ? m_world.try_get<CellIdComponent>(aWho) : nullptr;
        return pCell && pCell->WorldSpaceId == place.WorldSpaceId && (pCell->WorldSpaceId || pCell->Cell == place.Cell) && glm::distance(pHis->Position, pMine->Position) < aReach;
    };
    const Prison::Held* pMyself = m_prison.Find(cLogin);
    const bool cAmChained = pMyself && pMyself->Now == Prison::Stage::kIn && pMyself->Is == Prison::Kind::kMine && !pMyself->IsUnchained;

    // Whose chains
    uint32_t target = aTarget && IsChained(aTarget) ? aTarget : 0;
    if (!target && cAmChained)
        target = World::ToInteger(*cMine);
    if (!target && !pMyself)
    {
        for (size_t city = 0; city < CaptiveGround::All().size(); ++city)
        {
            // A dead guard with the key on their belt
            for (uint32_t i = 0; i < 2; ++i)
            {
                if (const auto guard = GuardOf(city, i, true); guard && cIsClose(*guard, 200.f))
                {
                    if (i || !Chains::GuardHasKey(city, static_cast<uint32_t>(m_world.GetCalendarService().GetDaysPassed()))) // the first one carries it
                        return Say(aPlayer, "No key on this one. There's one in the city's jailhouse.");
                    m_chains.GiveKey(cLogin, city);
                    return Say(aPlayer, fmt::format("You take the shackle key of {} from the guard's belt.", War::NameOf(city)));
                }
            }
            // The one that hangs in the jailhouse
            const auto& bed = CaptiveGround::All()[city].Beds.front();
            if (!place.WorldSpaceId && place.Cell == IdOf(kSkyrim, bed.CellId) && !m_chains.HasKey(cLogin, city))
            {
                m_chains.GiveKey(cLogin, city);
                return Say(aPlayer, fmt::format("You take the shackle key of {} from its hook.", War::NameOf(city)));
            }
        }
    }
    if (!target) // whoever is next to them in chains
    {
        for (const Player* pOne : m_world.GetPlayerManager())
        {
            const auto cBody = pOne->GetCharacter();
            if (pOne != &aPlayer && cBody && cIsClose(*cBody, 200.f) && IsChained(World::ToInteger(*cBody)))
                target = World::ToInteger(*cBody);
        }
        for (const auto entity : m_world.view<CharacterComponent, MovementComponent>())
        {
            if (!target && entity != *cMine && cIsClose(entity, 200.f) && IsChained(World::ToInteger(entity)))
                target = World::ToInteger(entity);
        }
    }
    const bool cIsMe = target == World::ToInteger(*cMine);
    if (!target || (!cIsMe && !cIsClose(static_cast<entt::entity>(target), 220.f)) || !IsChained(target))
        return;

    // Which city's lock it is
    Player* pHim = nullptr;
    for (Player* pOne : m_world.GetPlayerManager())
    {
        if (const auto cBody = pOne->GetCharacter(); cBody && World::ToInteger(*cBody) == target)
            pHim = pOne;
    }
    auto& battle = m_world.ctx().at<BattleService>();
    const std::string cHis = pHim ? LoginOf(*pHim) : std::string();
    const std::string cSlave = pHim ? std::string() : battle.KeyOfBody(target);
    const Prison::Held* pHeld = pHim ? m_prison.Find(cHis) : nullptr;
    const auto* pSlave = pHim ? nullptr : battle.GetWar().GetCaptives().Find(cSlave);
    if (!pHeld && !pSlave)
        return;
    const size_t cCity = pHeld ? pHeld->City : pSlave->City;

    if (!m_chains.HasKey(cLogin, cCity))
    {
        const GameId cPick = IdOf(kSkyrim, 0xA);
        const auto* pBag = m_world.try_get<InventoryComponent>(*cMine);
        int64_t picks = 0;
        for (const auto& entry : pBag ? pBag->Content.Entries : decltype(pBag->Content.Entries){})
            picks += entry.BaseId == cPick ? entry.Count : 0;
        if (!cPick || picks < 1)
            return Say(aPlayer, "You need the shackle key or a lockpick.");
        if (!m_chains.MayPick(cLogin))
            return;
        if (std::uniform_real_distribution<double>(0., 1.)(m_random) >= Chains::PickChance(aSkill))
        {
            m_world.GetWorldStoreService().GiveOne(&aPlayer, cPick, "Broken lockpick", 1, QuestReward::kTakeBack);
            // A guard who is near hears it snap
            for (uint32_t i = 0; i < 2; ++i)
            {
                const auto guard = GuardOf(cCity, i, false);
                if (!guard || !cIsClose(*guard, 800.f))
                    continue;
                NotifyNpcTalk fight{};
                fight.ServerId = World::ToInteger(*guard);
                fight.PlayerServerId = World::ToInteger(*cMine);
                fight.Text = "Hands off those irons!";
                fight.Action = "fight";
                GameServer::Get()->SendToPlayersInRange(fight, *guard);
                break;
            }
            return Say(aPlayer, "The pick snaps.");
        }
    }
    if (pHim)
    {
        if (m_prison.Unchain(cHis))
        {
            Say(*pHim, "Your shackles fall open. Get well away from here.");
            if (!cIsMe)
                Say(aPlayer, "Their shackles fall open.");
        }
    }
    else
    {
        battle.Reprieve(cSlave, true);
        Say(aPlayer, "The shackles fall open, and they're off.");
    }
    m_nextTell = {};
}

void PrisonService::Links(NotifyShackles& aNotify) noexcept
{
    aNotify.Irons = IdOf("TogetherChains.esp", 0x801);
    aNotify.Piece = IdOf("TogetherChains.esp", 0x802);
    // Those who dig at a patch are chained in a line: the first to the stake, each further one to the one before
    const auto cAdd = [&](uint32_t aWho, size_t aCity, std::map<size_t, uint32_t>& aLine)
    {
        NotifyShackles::Link link{};
        link.Who = aWho;
        if (IsDigging(aCity))
        {
            const Chains::Patch& patch = Chains::PatchOf(aCity);
            link.World = IdOf(kSkyrim, 0x3C);
            if (const auto it = aLine.find(aCity); it != aLine.end())
                link.Partner = it->second;
            else
                link.Post = glm::vec3(static_cast<float>(patch.X), static_cast<float>(patch.Y), static_cast<float>(patch.Z));
            aLine[aCity] = aWho;
        }
        else
            m_stakes.erase(aWho); // in for the night
        aNotify.Links.push_back(link);
    };
    std::map<size_t, uint32_t> players, slaves;
    for (const Prison::Held& held : m_prison.All())
    {
        if (held.Now != Prison::Stage::kIn || held.Is != Prison::Kind::kMine || held.IsUnchained)
            continue;
        const Player* pOne = PlayerOf(held.Login);
        if (const auto cBody = pOne ? pOne->GetCharacter() : std::nullopt)
            cAdd(World::ToInteger(*cBody), held.City, players);
    }
    auto& battle = m_world.ctx().at<BattleService>();
    for (const Captives::Captive& captive : battle.GetWar().GetCaptives().All())
    {
        if (captive.As != Captives::Fate::kSlave || captive.How != Captives::State::kHeld)
            continue;
        const auto cBody = battle.FindBody(captive.Key);
        const auto* pCharacter = cBody ? m_world.try_get<CharacterComponent>(static_cast<entt::entity>(*cBody)) : nullptr;
        if (pCharacter && !pCharacter->IsDead())
            cAdd(*cBody, captive.City, slaves);
    }

    // Chains somebody has in their hand. Who dies, leaves, is chained or loses them by far has let go
    const auto cWhere = [&](uint32_t aBody) -> const MovementComponent*
    {
        const auto entity = static_cast<entt::entity>(aBody);
        return m_world.valid(entity) ? m_world.try_get<MovementComponent>(entity) : nullptr;
    };
    for (auto it = m_leads.begin(); it != m_leads.end();)
    {
        const uint32_t cWho = it->first, cBy = it->second.By;
        const auto* pHis = cWhere(cWho);
        const auto* pBy = cWhere(cBy);
        const auto* pCharacter = pBy ? m_world.try_get<CharacterComponent>(static_cast<entt::entity>(cBy)) : nullptr;
        const bool cIsChained = std::any_of(aNotify.Links.begin(), aNotify.Links.end(), [cWho](const auto& acLink) { return acLink.Who == cWho; });
        const bool cIsHeld = pHis && pCharacter && !pCharacter->IsDead() && cIsChained && !IsChained(cBy) && glm::distance(pHis->Position, pBy->Position) < 3000.f;
        if (cIsHeld)
        {
            ++it;
            continue;
        }
        if (pHis)
            m_stakes[cWho] = {pHis->Position, it->second.Length};
        it = m_leads.erase(it);
    }
    m_led.clear();
    std::map<uint32_t, uint32_t> lengths; // of the lines that are dragged
    for (auto& link : aNotify.Links)      // the front of a line comes first, so those behind follow
    {
        if (const auto it = m_leads.find(link.Who); it != m_leads.end())
        {
            link.Holder = link.Partner = it->second.By;
            link.Length = it->second.Length;
            link.Post = glm::vec3{};
            if (const auto* pCell = m_world.try_get<CellIdComponent>(static_cast<entt::entity>(it->second.By)))
                link.World = pCell->WorldSpaceId;
        }
        else if (link.Partner && m_led.count(link.Partner))
        {
            link.Holder = link.Partner;
            link.Length = lengths[link.Partner];
        }
        if (link.Holder)
        {
            m_led.insert(link.Who);
            lengths[link.Who] = link.Length;
            m_stakes.erase(link.Who);
        }
        else if (const auto it = m_stakes.find(link.Who); it != m_stakes.end() && link.World)
        {
            link.Partner = 0; // tied off: that's what holds them now
            link.Post = it->second.At;
            link.Length = it->second.Length;
        }
    }
}

void PrisonService::Drag(Player& aPlayer, uint32_t aTarget) noexcept
{
    const auto cMine = aPlayer.GetCharacter();
    const auto* pMine = cMine && m_world.valid(*cMine) ? m_world.try_get<MovementComponent>(*cMine) : nullptr;
    if (!pMine)
        return;
    const uint32_t cMe = World::ToInteger(*cMine);
    const auto& place = aPlayer.GetCellComponent();
    const auto cPlaceOf = [&](uint32_t aBody, float aReach) -> const MovementComponent*
    {
        const auto entity = static_cast<entt::entity>(aBody);
        const auto* pHis = aBody && m_world.valid(entity) ? m_world.try_get<MovementComponent>(entity) : nullptr;
        const auto* pCell = pHis ? m_world.try_get<CellIdComponent>(entity) : nullptr;
        const bool cIsThere = pCell && pCell->WorldSpaceId == place.WorldSpaceId && (pCell->WorldSpaceId || pCell->Cell == place.Cell) && glm::distance(pHis->Position, pMine->Position) < aReach;
        return cIsThere ? pHis : nullptr;
    };

    // With a chain in the hand: onto the horse, or tied off right here
    if (std::any_of(m_leads.begin(), m_leads.end(), [&](const auto& acOne) { return acOne.second.By == cMe; }))
    {
        const bool cToHorse = cPlaceOf(aTarget, 400.f) && !IsChained(aTarget);
        for (auto it = m_leads.begin(); it != m_leads.end();)
        {
            if (it->second.By != cMe)
                ++it;
            else if (cToHorse)
                (it++)->second.By = aTarget;
            else
            {
                const auto entity = static_cast<entt::entity>(it->first);
                if (const auto* pHis = m_world.valid(entity) ? m_world.try_get<MovementComponent>(entity) : nullptr)
                    m_stakes[it->first] = {pHis->Position, it->second.Length};
                it = m_leads.erase(it);
            }
        }
        return Say(aPlayer, cToHorse ? "You tie the chain to the horse." : "You tie the chain off here. E on it takes it up again.");
    }

    if (IsChained(cMe) || !aTarget || !IsChained(aTarget) || !cPlaceOf(aTarget, 700.f)) // somebody may look at it half way along
        return;
    // The one at the front of that line: the others come along behind
    NotifyShackles lines{};
    Links(lines);
    uint32_t front = aTarget;
    for (size_t i = 0; i < lines.Links.size(); ++i)
    {
        const auto it = std::find_if(lines.Links.begin(), lines.Links.end(), [front](const auto& acLink) { return acLink.Who == front; });
        if (it == lines.Links.end() || !it->Partner || m_leads.count(front))
            break;
        front = it->Partner;
    }
    // Out of another player's hand it can't be taken, off a horse it can
    if (const auto it = m_leads.find(front); it != m_leads.end())
    {
        for (const Player* pOne : m_world.GetPlayerManager())
        {
            const auto cBody = pOne->GetCharacter();
            if (cBody && World::ToInteger(*cBody) == it->second.By)
                return Say(aPlayer, "Somebody else has that chain.");
        }
    }
    const auto cTied = m_stakes.find(front);
    m_leads[front] = {cMe, cTied != m_stakes.end() ? cTied->second.Length : 250};
    Say(aPlayer, "You take up the chain. F ties it: to a horse, or off where you stand. Hold L and scroll to let it out or take it in.");
    for (Player* pOne : m_world.GetPlayerManager())
    {
        const auto cBody = pOne->GetCharacter();
        if (cBody && World::ToInteger(*cBody) == aTarget)
            Say(*pOne, "Somebody has taken up your chain.");
    }
}

void PrisonService::LetOut(Player& aPlayer, uint32_t aLength) noexcept
{
    const auto cMine = aPlayer.GetCharacter();
    if (!cMine)
        return;
    for (auto& [who, lead] : m_leads)
    {
        if (lead.By == World::ToInteger(*cMine))
            lead.Length = std::clamp(aLength, 100u, 600u);
    }
}
bool PrisonService::Release(const std::string& acLogin, Prison::Ending aWhy) noexcept
{
    return m_prison.End(acLogin, aWhy);
}

void PrisonService::Ransom(Player* apPlayer, const std::string& acName) noexcept
{
    std::string name = Lower(acName);
    for (const Player* pOne : m_world.GetPlayerManager()) // people know each other by the name in the game
    {
        if (!m_prison.Find(name) && Lower(std::string(pOne->GetUsername().c_str(), pOne->GetUsername().size())) == name)
            name = LoginOf(*pOne);
    }
    const std::string cName = name;
    const auto* pHeld = m_prison.Find(cName);
    if (!pHeld || pHeld->Now != Prison::Stage::kIn)
        return Say(*apPlayer, "Nobody of that name is locked up.");
    if (m_prison.Find(LoginOf(*apPlayer)))
        return Say(*apPlayer, "You're locked up yourself.");
    const uint32_t cPrice = uRansom.value_as<uint32_t>();
    const GameId cGold = IdOf(kSkyrim, 0xF);
    const auto cBody = apPlayer->GetCharacter();
    const auto* pBag = cBody && m_world.valid(*cBody) ? m_world.try_get<InventoryComponent>(*cBody) : nullptr;
    int64_t has = 0;
    for (const auto& entry : pBag ? pBag->Content.Entries : decltype(pBag->Content.Entries){})
        has += entry.BaseId == cGold ? entry.Count : 0;
    if (!cGold || has < cPrice)
        return Say(*apPlayer, fmt::format("They want {} gold for that, and you have {}.", cPrice, has));
    m_world.GetWorldStoreService().GiveOne(apPlayer, cGold, "Payment", static_cast<int32_t>(cPrice), QuestReward::kTakeBack);
    m_prison.End(cName, Prison::Ending::kRansomed);
}

void PrisonService::OnRequest(const PacketEvent<RequestCaptivity>& acMessage) noexcept
{
    const RequestCaptivity& cMessage = acMessage.Packet;
    const std::string cLogin = LoginOf(*acMessage.pPlayer);
    const auto* pHeld = m_prison.Find(cLogin);
    if (!pHeld)
        return;
    switch (cMessage.What)
    {
    case RequestCaptivity::kGear:
        if (pHeld->Now != Prison::Stage::kAsks)
            break;
        m_prison.SetGear(cLogin, m_world.ctx().at<WorldMemoryService>().WriteItems(cMessage.Gear));
        // Nothing is taken from anybody before it's on the disk
        if (!WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "prison.txt", m_prison.Write()))
        {
            spdlog::error("Prison: what {} carries couldn't be saved, so they go free", cLogin);
            m_prison.End(cLogin, Prison::Ending::kLet);
        }
        break;
    case RequestCaptivity::kOre: m_prison.Work(cLogin, std::min(cMessage.Count, 20u)); break;
    case RequestCaptivity::kServed:
        if (pHeld->Is == Prison::Kind::kJail && !pHeld->IsKept())
            m_prison.End(cLogin, Prison::Ending::kServed);
        break;
    case RequestCaptivity::kIsBack:
        if (m_prison.IsBack(cLogin))
            spdlog::info("Prison: {} has everything back", cLogin);
        break;
    default: break;
    }
}

void PrisonService::Send(Player& aPlayer, const Prison::Held& acHeld) const noexcept
{
    NotifyCaptivity notify{};
    notify.Now = static_cast<uint8_t>(acHeld.Now);
    notify.IsMine = acHeld.Is == Prison::Kind::kMine;
    notify.Why = static_cast<uint8_t>(acHeld.Why);
    notify.Law = IdOf(kSkyrim, Prison::LawOf(acHeld.City));
    if (notify.IsMine)
    {
        const auto& mine = Prison::MineOf(acHeld.City);
        notify.Cell = IdOf(kSkyrim, mine.CellId);
        notify.At = glm::vec3(static_cast<float>(mine.X), static_cast<float>(mine.Y), static_cast<float>(mine.Z) + 10.f);
    }
    else
    {
        const CaptiveGround& jail = *CaptiveGround::Of(acHeld.City);
        const auto& bed = jail.Beds.front();
        notify.Cell = IdOf(jail.Plugin(), bed.CellId);
        notify.At = glm::vec3(static_cast<float>(bed.At.X), static_cast<float>(bed.At.Y), static_cast<float>(bed.At.Z) + 10.f);
        if (jail.cpMod) // a hall of a new city: the hold's law would carry them off to its own jail
        {
            notify.IsHall = true;
            notify.Law = GameId{};
        }
    }
    const Chains::Patch& patch = Chains::PatchOf(acHeld.City);
    notify.IsChained = notify.IsMine && !acHeld.IsUnchained;
    const auto cWalk = m_walking.find(acHeld.Login);
    if (notify.IsMine && (cWalk != m_walking.end() ? !cWalk->second.ToWork : IsDigging(acHeld.City))) // on the way it's still as it was
    {
        notify.World = IdOf(kSkyrim, 0x3C);
        notify.Cell = GameId{};
        notify.Post = notify.At = glm::vec3(static_cast<float>(patch.X), static_cast<float>(patch.Y), static_cast<float>(patch.Z) + 10.f);
        notify.Reach = static_cast<uint32_t>(Chains::kPost);
        for (const Prison::Held& other : m_prison.All()) // chained to the next one who digs here
        {
            const Player* pOther = other.Login != acHeld.Login && other.City == acHeld.City && other.Is == Prison::Kind::kMine && other.Now == Prison::Stage::kIn && !other.IsUnchained ? PlayerOf(other.Login) : nullptr;
            if (const auto cBody = pOther ? pOther->GetCharacter() : std::nullopt; notify.IsChained && cBody)
            {
                notify.Partner = World::ToInteger(*cBody);
                break;
            }
        }
    }
    else if (notify.IsMine && patch.IsSet()) // in for the night, in the city's jail
    {
        const auto& bed = CaptiveGround::All()[acHeld.City].Beds.front();
        notify.Cell = IdOf(kSkyrim, bed.CellId);
        notify.At = glm::vec3(static_cast<float>(bed.At.X), static_cast<float>(bed.At.Y), static_cast<float>(bed.At.Z) + 10.f);
    }
    if (IsCovenants(acHeld.Holder)) // no crime faction: their game only puts them into the room
    {
        notify.IsMine = notify.IsChained = notify.IsHall = false;
        notify.Law = GameId{};
        notify.World = GameId{};
        notify.Cell = IdOf(kHisHome, kHisJail);
        notify.At = kHisBed;
    }
    notify.Seconds = static_cast<uint32_t>(acHeld.Left);
    notify.OreLeft = acHeld.Ore;
    notify.Ransom = uRansom.value_as<uint32_t>();
    if (acHeld.IsKept()) // no price to read off: days, not seconds
    {
        notify.Ransom = 0;
        const double cDays = acHeld.Until > 0. ? acHeld.Until - m_world.GetCalendarService().GetDaysPassed() : 30.;
        notify.Seconds = static_cast<uint32_t>(std::ceil(std::max(0., cDays)));
    }
    if (cWalk != m_walking.end()) // the guard has the chain, no stake holds them
    {
        notify.Reach = 1000000;
        notify.Partner = 0;
    }
    if (acHeld.Now == Prison::Stage::kOut)
        notify.Gear = m_world.ctx().at<WorldMemoryService>().ReadItems(acHeld.Gear, true);
    aPlayer.Send(notify);
}

// Two men of the side stand by the way out of the mine. They do nothing until a prisoner comes too close to it, then they fight.
// Whoever kills them has some time until others come
void PrisonService::WatchGuards(size_t aCity, uint8_t aSide, Player& aPlayer, const Prison::Held& acHeld, bool aIsGang, double aSeconds) noexcept
{
    const auto& mine = Prison::MineOf(aCity);
    const auto& patch = Chains::PatchOf(aCity);
    const auto cBody = aPlayer.GetCharacter();
    const auto* pMine = cBody ? m_world.try_get<MovementComponent>(*cBody) : nullptr;
    if (!pMine)
        return;
    const glm::vec3 cDoor = aIsGang ? glm::vec3(static_cast<float>(patch.GuardX), static_cast<float>(patch.GuardY), static_cast<float>(patch.GuardZ))
                                    : glm::vec3(static_cast<float>(mine.GuardX), static_cast<float>(mine.GuardY), static_cast<float>(mine.GuardZ));
    const auto cNow = Clock::now();
    for (uint32_t i = 0; i < 2; ++i)
    {
        const uint32_t cNumber = kGuards | static_cast<uint32_t>(aCity) << 1 | i;
        const GameId cTag(NotifySpawnEnemies::kCartTag, cNumber);
        std::optional<entt::entity> guard;
        for (const auto entity : m_world.view<CharacterComponent, MovementComponent>())
        {
            const auto& character = m_world.get<CharacterComponent>(entity);
            if (character.SpawnTag == cTag && !character.IsDead())
                guard = entity;
        }
        auto& asked = m_asked[cNumber];
        if (!guard)
        {
            const float cFar = glm::distance(pMine->Position, cDoor);
            if (cNow - asked < kGuardAgain || cFar < 400.f)
                continue;
            asked = cNow;
            NotifySpawnEnemies notify{};
            notify.Tag = cTag;
            notify.WorldSpaceId = IdOf(kSkyrim, aIsGang ? 0x3C : mine.CellId);
            notify.Position = cDoor + glm::vec3(i ? 70.f : -70.f, 0.f, 20.f);
            notify.Members.push_back({IdOf(kPlugin, BattleSide::IdOf(aSide, BattleSide::kHolder, i ? BattleSide::kBow : BattleSide::kShield)), 1, false});
            aPlayer.Send(notify);
            continue;
        }
        const auto cId = World::ToInteger(*guard);
        const float cNext = glm::distance(m_world.get<MovementComponent>(*guard).Position, pMine->Position);
        // Out of their chains and within a guard's reach: back into them
        const bool cIsNear = acHeld.IsUnchained && cNext < Chains::kCatches;
        if ((i == 0 || cIsNear) && m_chains.Catches(acHeld.Login, cIsNear, aSeconds) && m_prison.Chain(acHeld.Login))
            Say(aPlayer, "A guard has you back in your irons.");
        // At the patch: whoever gets out of their chains and walks off. In the mine: whoever comes close to the way out
        const bool cGoes = aIsGang ? acHeld.IsUnchained && std::hypot(pMine->Position.x - patch.X, pMine->Position.y - patch.Y) > Chains::kPost : glm::distance(pMine->Position, cDoor) <= kWayOut;
        if (!cGoes || glm::distance(m_world.get<MovementComponent>(*guard).Position, pMine->Position) > kReach || cNow - m_attacks[cId] < 20s)
            continue;
        m_attacks[cId] = cNow;
        NotifyNpcTalk fight{};
        fight.ServerId = cId;
        fight.PlayerServerId = World::ToInteger(*cBody);
        fight.Text = "Back to work, or you'll regret it!";
        fight.Action = "fight";
        GameServer::Get()->SendToPlayersInRange(fight, *guard);
    }
}

// The guards also stand at a patch where only slaves of the war dig, for whoever comes by. The first of the two has the key
void PrisonService::WatchGangs() noexcept
{
    const War& war = m_world.ctx().at<BattleService>().GetWar();
    const auto cNow = Clock::now();
    for (const War::Gang& gang : war.Gangs())
    {
        if (!IsDigging(gang.Place))
            continue;
        const Chains::Patch& patch = Chains::PatchOf(gang.Place);
        const glm::vec3 cPost(static_cast<float>(patch.GuardX), static_cast<float>(patch.GuardY), static_cast<float>(patch.GuardZ));
        Player* pNear = nullptr;
        for (Player* pOne : m_world.GetPlayerManager())
        {
            const auto cBody = pOne->GetCharacter();
            const auto* pWhere = cBody && m_world.valid(*cBody) ? m_world.try_get<MovementComponent>(*cBody) : nullptr;
            if (!pWhere || pOne->GetCellComponent().WorldSpaceId != IdOf(kSkyrim, 0x3C))
                continue;
            if (const float cFar = glm::distance(pWhere->Position, cPost); cFar > 400.f && cFar < 7000.f)
                pNear = pOne;
        }
        if (!pNear)
            continue;
        for (uint32_t i = 0; i < 2; ++i)
        {
            const uint32_t cNumber = Chains::GuardNumber(gang.Place, i);
            auto& asked = m_asked[cNumber];
            if (GuardOf(gang.Place, i, false) || cNow - asked < kGuardAgain)
                continue;
            asked = cNow;
            NotifySpawnEnemies notify{};
            notify.Tag = GameId(NotifySpawnEnemies::kCartTag, cNumber);
            notify.WorldSpaceId = IdOf(kSkyrim, 0x3C);
            notify.Position = cPost + glm::vec3(i ? 70.f : -70.f, 0.f, 20.f);
            notify.Members.push_back({IdOf(kPlugin, BattleSide::IdOf(gang.Holder, BattleSide::kHolder, i ? BattleSide::kBow : BattleSide::kShield)), 1, false});
            pNear->Send(notify);
        }
    }
}

bool PrisonService::Walks(const Prison::Held& acHeld, Player& aPlayer, entt::entity aBody, bool aToWork, double aSeconds, bool aIsTime) noexcept
{
    ShackleService& shackles = m_world.ctx().at<ShackleService>();
    const Chains::Patch& patch = Chains::PatchOf(acHeld.City);
    const glm::vec3 cPatch(static_cast<float>(patch.X), static_cast<float>(patch.Y), static_cast<float>(patch.Z));
    const glm::vec3 cDoor = ShackleService::DoorOf(acHeld.City, cPatch);
    const auto* pWhere = m_world.try_get<MovementComponent>(aBody);
    if (!pWhere)
        return false;
    const auto [it, cIsNew] = m_walking.try_emplace(acHeld.Login);
    Walk& walk = it->second;
    const bool cIsOutside = static_cast<bool>(aPlayer.GetCellComponent().WorldSpaceId);
    if (cIsNew)
    {
        walk.ToWork = aToWork;
        Send(aPlayer, acHeld); // their game has to know before it moves that no stake holds them on the way
        if (aToWork) // out of the cell first: the walk starts at the jail's door
        {
            NotifyTeleport out{};
            out.WorldSpaceId = IdOf(kSkyrim, 0x3C);
            out.Position = cDoor + glm::vec3(0.f, 0.f, 20.f);
            aPlayer.Send(out);
        }
        Say(aPlayer, aToWork ? "A guard takes your chain and walks you out to the diggings." : "A guard takes your chain and walks you back to the jail.");
    }
    walk.Since += aSeconds;
    const bool cIsOver = walk.IsGoing ? !shackles.IsEscorted(aBody) : walk.Since > 45.;
    if (!cIsOver && walk.Since < kWalksAtMost)
    {
        if (!walk.IsGoing && cIsOutside && walk.Since > 4.)
        {
            const uint32_t cNumber = kGuards | kEscort | m_escorts[acHeld.City] << 8 | static_cast<uint32_t>(acHeld.City);
            const GameId cTag(NotifySpawnEnemies::kCartTag, cNumber);
            std::optional<entt::entity> guard;
            for (const auto entity : m_world.view<CharacterComponent, MovementComponent>())
            {
                const auto& character = m_world.get<CharacterComponent>(entity);
                if (character.SpawnTag == cTag && !character.IsDead())
                    guard = entity;
            }
            if (guard && glm::distance(glm::vec3(m_world.get<MovementComponent>(*guard).Position), glm::vec3(pWhere->Position)) < 1500.f)
                walk.IsGoing = shackles.Escort(aBody, *guard, acHeld.Holder, aToWork ? cPatch : cDoor);
            else if (guard)
                ++m_escorts[acHeld.City]; // that one stands somewhere else
            else if (Clock::now() - walk.Asked > std::chrono::seconds(15))
            {
                walk.Asked = Clock::now();
                NotifySpawnEnemies notify{};
                notify.Tag = cTag;
                notify.WorldSpaceId = IdOf(kSkyrim, 0x3C);
                notify.Position = glm::vec3(pWhere->Position) + glm::vec3(90.f, 0.f, 20.f);
                notify.Members.push_back({IdOf(kPlugin, BattleSide::IdOf(acHeld.Holder, BattleSide::kHolder, BattleSide::kShield)), 1, false});
                aPlayer.Send(notify);
            }
        }
        if (aIsTime)
            Send(aPlayer, acHeld);
        return true;
    }
    shackles.Untie(aBody);
    m_walking.erase(it);
    return false;
}

void PrisonService::Watch(double aSeconds) noexcept
{
    const War& war = m_world.ctx().at<BattleService>().GetWar();
    const auto cNow = Clock::now();
    const bool cIsTime = m_prison.TakeChanged() || cNow >= m_nextTell;
    if (cIsTime)
        m_nextTell = cNow + 5s;
    WatchGangs();
    const auto cAll = m_prison.All(); // whatever is done here may let somebody go
    for (const Prison::Held& held : cAll)
    {
        // The city has somebody else now, and they have no reason to keep them
        const auto cHolder = war.HolderOf(held.City);
        if (held.Now == Prison::Stage::kIn && held.Is == Prison::Kind::kJail && !IsCovenants(held.Holder) && cHolder && *cHolder != held.Holder)
            m_prison.End(held.Login, Prison::Ending::kLet);
        Player* pPlayer = PlayerOf(held.Login);
        const auto cBody = pPlayer ? pPlayer->GetCharacter() : std::nullopt;
        if (!cBody || !m_world.valid(*cBody))
            continue;
        const auto& place = pPlayer->GetCellComponent();
        const Chains::Patch& patch = Chains::PatchOf(held.City);
        const bool cIsGang = held.Is == Prison::Kind::kMine && patch.IsSet(); // else the mine is indoors, as it was
        const bool cAtWork = cIsGang && IsDigging(held.City);
        const bool cIsLed = cIsGang && m_led.count(World::ToInteger(*cBody));
        if (cIsGang && held.Now == Prison::Stage::kIn && !cIsLed)
        {
            const auto [it, cIsNew] = m_atWork.try_emplace(held.Login, cAtWork);
            if (!cIsNew && it->second != cAtWork)
            {
                if (Walks(held, *pPlayer, *cBody, cAtWork, aSeconds, cIsTime))
                    continue;
                it->second = cAtWork;
                m_prison.Moved(held.Login);
                continue; // their game takes them there, what's here now says nothing
            }
        }
        const GameId cCell = IdOf(kSkyrim, Prison::MineOf(held.City).CellId);
        const bool cIsOutside = static_cast<bool>(place.WorldSpaceId);
        const auto* pWhere = m_world.try_get<MovementComponent>(*cBody);
        const float cFromPatch = pWhere && cIsOutside ? std::hypot(pWhere->Position.x - patch.X, pWhere->Position.y - patch.Y) : 1e9f;
        const bool cIsThere = cIsLed || (cAtWork ? cFromPatch < Chains::kPost * 2.f : !cIsOutside && (cIsGang || held.Is == Prison::Kind::kJail || place.Cell == cCell));
        if (const auto* pCharacter = m_world.try_get<CharacterComponent>(*cBody); held.Now == Prison::Stage::kIn && held.HasArrived && pCharacter && pCharacter->IsDead())
            m_died.insert(held.Login);
        else if (held.Now == Prison::Stage::kIn && m_died.count(held.Login))
        {
            // Whoever dies in there comes round in the nearest town. The guards have thought of that
            m_died.erase(held.Login);
            if (cIsOutside && !cAtWork && !cIsLed) // at the patch their chains take them back
            {
                NotifyTeleport back{};
                const auto& mine = Prison::MineOf(held.City);
                const CaptiveGround& jail = *CaptiveGround::Of(held.City);
                const auto& bed = jail.Beds.front();
                const bool cIsMine = held.Is == Prison::Kind::kMine && !cIsGang;
                back.CellId = cIsMine ? cCell : IdOf(jail.Plugin(), bed.CellId);
                back.Position = cIsMine ? glm::vec3(static_cast<float>(mine.X), static_cast<float>(mine.Y), static_cast<float>(mine.Z) + 10.f) : glm::vec3(static_cast<float>(bed.At.X), static_cast<float>(bed.At.Y), static_cast<float>(bed.At.Z) + 10.f);
                if (IsCovenants(held.Holder))
                    back.CellId = IdOf(kHisHome, kHisJail), back.Position = kHisBed;
                pPlayer->Send(back);
                continue;
            }
        }
        // In chains nobody gets away. Out of them: far from the patch, or under the sky at night
        const bool cIsChained = held.Is == Prison::Kind::kMine && !held.IsUnchained;
        const bool cIsAway = cAtWork ? cFromPatch > Chains::kGone : cIsOutside;
        m_prison.See(held.Login, aSeconds, cIsThere, cIsAway && !(cIsGang && cIsChained));
        if (held.Now == Prison::Stage::kIn && held.Is == Prison::Kind::kMine && cIsThere && (cAtWork || !cIsGang))
            WatchGuards(held.City, held.Holder, *pPlayer, held, cIsGang, aSeconds);
        const Prison::Held* pNow = m_prison.Find(held.Login);
        if (!pNow)
            continue;
        if (cIsTime || pNow->Now != held.Now)
            Send(*pPlayer, *pNow);
    }

    std::erase_if(m_atWork, [&](const auto& acOne) { return !m_prison.Find(acOne.first); });
    // Freed on the way, or the hours turned back: off the guard's rope
    std::erase_if(m_walking, [&](const auto& acOne)
    {
        const Prison::Held* pHeld = m_prison.Find(acOne.first);
        const auto cAtWork = m_atWork.find(acOne.first);
        if (pHeld && pHeld->Now == Prison::Stage::kIn && cAtWork != m_atWork.end() && cAtWork->second != acOne.second.ToWork)
            return false;
        if (Player* pOne = PlayerOf(acOne.first); pOne && pOne->GetCharacter())
            m_world.ctx().at<ShackleService>().Untie(*pOne->GetCharacter());
        return true;
    });
    m_chains.Tick(aSeconds);

    std::map<std::string, Prison::Stage> stages;
    for (const Prison::Held& held : m_prison.All())
    {
        stages[held.Login] = held.Now;
        const auto cBefore = m_told.find(held.Login);
        if (held.Now != Prison::Stage::kOut || cBefore == m_told.end() || cBefore->second == Prison::Stage::kOut)
            continue;
        static constexpr const char* s_endings[] = {"has served their time", "has brought them enough ore", "was bought free", "got away", "was let go"};
        SayAll(fmt::format("{} {} and is free.", held.Login, s_endings[static_cast<size_t>(held.Why)]));
        // Slept off or waited out: nothing of the arrest is left on them, no rope and no march
        if (Player* pOne = PlayerOf(held.Login); pOne && pOne->GetCharacter())
            m_world.ctx().at<ShackleService>().Loose(*pOne->GetCharacter());
        // A hall of a new city has no jail of the game's own to put them out of its door: the server does
        const CaptiveGround* pJail = CaptiveGround::Of(held.City);
        if (Player* pFree = !IsCovenants(held.Holder) && held.Is == Prison::Kind::kJail && static_cast<int>(held.Why) != 3 && pJail && pJail->cpMod ? PlayerOf(held.Login) : nullptr;
            pFree && !pFree->GetCellComponent().WorldSpaceId)
        {
            NotifyTeleport outside{};
            outside.WorldSpaceId = IdOf(kSkyrim, 0x3C);
            outside.Position = ShackleService::DoorOf(held.City, {}) + glm::vec3(0.f, 0.f, 20.f);
            pFree->Send(outside);
        }
        if (Player* pFree = IsCovenants(held.Holder) && static_cast<int>(held.Why) != 3 ? PlayerOf(held.Login) : nullptr) // 3: they broke out by themselves
        {
            NotifyTeleport outside{};
            outside.WorldSpaceId = IdOf(kSkyrim, 0x3C);
            outside.Position = glm::vec3(17724.f, 9204.f, -4412.f);
            pFree->Send(outside);
        }
    }
    m_told = std::move(stages);
}

void PrisonService::TellWar() noexcept
{
    War& war = m_world.ctx().at<BattleService>().GetWar();
    // A coup at the War Table: whoever lost the seat is taken by their own side, also when they aren't in the game just now
    for (const War::LockUpCall& call : war.TakeLockUps())
    {
        if (!CaptiveGround::Has(call.Place) || !m_prison.Take(call.Account, Prison::Kind::kJail, call.Side, call.Side, call.Place))
            continue;
        if (Player* pPlayer = PlayerOf(call.Account))
        {
            if (const auto cBody = pPlayer->GetCharacter())
                m_world.ctx().at<ShackleService>().Untie(*cBody);
            Say(*pPlayer, "Your own men arrest you. You're locked up in " + std::string(CaptiveGround::Of(call.Place)->cpJail) + ".");
        }
        m_died.erase(call.Account);
        m_nextTell = m_nextSave = {};
    }
    std::vector<War::HeldPlayer> held;
    for (const Prison::Held& one : m_prison.All())
    {
        if (one.Now == Prison::Stage::kIn)
            held.push_back({one.Login, one.City, one.Is == Prison::Kind::kMine, one.Holder, one.Side, one.Left});
    }
    war.SetHeld(std::move(held));
    std::map<std::string, uint32_t> bound;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cBody = pPlayer->GetCharacter();
        const uint32_t cCount = cBody && m_world.valid(*cBody) ? m_world.ctx().at<ShackleService>().BoundBy(*cBody) : 0;
        if (cCount)
            bound[LoginOf(*pPlayer)] = cCount;
    }
    war.SetBound(std::move(bound));
    HearFromWar(war, [&](const std::string& acAccount, bool aIsRansomed) { m_prison.End(Lower(acAccount), aIsRansomed ? Prison::Ending::kRansomed : Prison::Ending::kEscaped); },
        [&](const auto& acCall)
        {
            auto& shackles = m_world.ctx().at<ShackleService>();
            const float cX = static_cast<float>(acCall.X), cY = static_cast<float>(acCall.Y);
            const bool cIsSent = acCall.Trip ? shackles.Redirect(acCall.Trip, acCall.Side, acCall.To)
                                 : acCall.To < BattleRoad::kPlaces ? shackles.SendCarriageTo(acCall.Side, acCall.City, acCall.To).has_value()
                                                                   : shackles.SendCarriage(acCall.Side, acCall.City, cX, cY).has_value();
            if (!cIsSent)
            {
                spdlog::warn("Prison: no cart of side {} can get to {:.0f} {:.0f} or city {}, from city {}, trip {}", acCall.Side, cX, cY, acCall.To, acCall.City, acCall.Trip);
                war.CarriageStays(acCall); // it was taken from its city, and would be gone for nothing
            }
        });
}

void PrisonService::Load() noexcept
{
    m_isLoaded = true;
    std::string text;
    if (WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / "prison.txt", text))
        m_prison.Read(text);
}

void PrisonService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (m_last != Clock::time_point{} && cNow - m_last < 1s)
        return;
    if (!m_world.GetWorldStoreService().IsEnabled())
        return;
    if (!m_isLoaded)
        Load();
    const double cSeconds = m_last == Clock::time_point{} ? 0. : std::min(std::chrono::duration<double>(cNow - m_last).count(), 60.);
    m_last = cNow;
    Prison::Rules rules;
    rules.JailSeconds = std::clamp(uJailSeconds.value_as<uint32_t>(), 60u, 7200u);
    rules.MineSeconds = std::clamp(uMineSeconds.value_as<uint32_t>(), 60u, 7200u);
    rules.Quota = std::clamp(uMineOre.value_as<uint32_t>(), 1u, 100u);
    m_prison.SetRules(rules);
    m_prison.Tick(cSeconds, m_world.GetCalendarService().GetDaysPassed(), m_world.GetCalendarService().GetTimeScale());
    Watch(cSeconds);
    TellWar();
    static std::string s_saved;
    if (cNow < m_nextSave)
        return;
    m_nextSave = cNow + 15s;
    std::string text = m_prison.Write();
    if (text != s_saved && WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "prison.txt", text))
        s_saved = std::move(text);
}

void PrisonService::Command(const std::string& acLine) noexcept
{
    auto out = spdlog::get("ConOut");
    std::istringstream words(acLine);
    std::string what, name, side, kind;
    words >> what >> name;
    name = Lower(name);
    if (what == "take") // take <player> <side> [mine|jail]
    {
        words >> side >> kind;
        const size_t cSide = BattleSide::Find(side);
        const Player* pPlayer = PlayerOf(name);
        if (cSide < BattleSide::All().size() && (kind == "mine" || kind == "jail"))
            SetKind(static_cast<uint8_t>(cSide), kind == "mine" ? Prison::Kind::kMine : Prison::Kind::kJail);
        const auto cBody = pPlayer ? pPlayer->GetCharacter() : std::nullopt;
        out->info("{}", cBody && cSide < BattleSide::All().size() && LockUp(*cBody, static_cast<uint8_t>(cSide), BattleRoad::kPlaces) ? "Done" : "Not possible");
    }
    else if (what == "free")
        out->info("{}", Release(name, Prison::Ending::kLet) ? "Done" : "Nobody of that name is locked up");
    else
    {
        for (const Prison::Held& held : m_prison.All())
            out->info("{}: {} in {}, stage {}, {:.0f} s left, ore {}, arrived {}, {} lines of gear", held.Login, held.Is == Prison::Kind::kMine ? "mine" : "jail", War::NameOf(held.City), static_cast<int>(held.Now), held.Left, held.Ore, held.HasArrived, std::count(held.Gear.begin(), held.Gear.end(), '\n'));
        out->info("/prison take <player> <side> [mine|jail], free <player>");
    }
}
