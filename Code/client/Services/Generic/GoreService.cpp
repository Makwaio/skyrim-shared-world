#include <TiltedOnlinePCH.h>

#include <Services/DragonbornService.h>
#include <Services/GoreService.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Messages/NotifyCut.h>
#include <Messages/RequestCut.h>

#include <Forms/ActorValueInfo.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectWEAP.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>
#include <Components.h>

#include <atomic>
#include <cmath>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr auto kDiesWithin = 1500ms;  // of the blow, or it wasn't a deadly one
constexpr auto kWaitsForBody = 60s;   // until they are drawn here
constexpr auto kWaitsForDeath = 10s;
constexpr float kPi = 3.14159265f;
constexpr uint32_t kIsPerson = 0x13794;     // keywords
constexpr uint32_t kIsWarhammer = 0x6D930, kIsMace = 0x1E714;
constexpr std::pair<uint32_t, uint8_t> kBlades[]{{0x1E711, GoreCut::kSword}, {0x1E712, GoreCut::kAxe}, {0x1E713, GoreCut::kDagger}, {0x6D931, GoreCut::kGreatsword}, {0x6D932, GoreCut::kBattleaxe}};
constexpr float kTall = 128.f;

// 1.7.104: what a blow is made of, as far as it's needed here
struct HitData
{
    float Where[3];
    float Way[3];
    uint32_t hBy, hWhom, hSource;
    uint32_t pad24;
    void* pAttack;
    const TESForm* pWeapon;
    uint8_t pad38[0x50 - 0x38];
    float Total;
    uint8_t pad54[0x80 - 0x54];
    uint32_t Flags;
};
static_assert(offsetof(HitData, hBy) == 0x18 && offsetof(HitData, pWeapon) == 0x30 && offsetof(HitData, Total) == 0x50 && offsetof(HitData, Flags) == 0x80);
constexpr uint32_t kPowerAttack = 1 << 16, kBash = 1 << 14 | 1 << 15; // the second one is a bash at the right moment
constexpr size_t kWeaponKind = 0x195; // of a TESObjectWEAP: 0 fists, 1 sword, 2 dagger, 3 axe, 4 mace, 5 greatsword, 6 battleaxe and warhammer, 7 and up from afar

struct Blow
{
    uint32_t Victim, By, Weapon, Flags;
    glm::vec3 Where, From;
    float Total;
    Clock::time_point At;
};
std::mutex s_lock; // blows come from any thread
std::vector<Blow> s_blows;
std::atomic<bool> s_isOn{false};

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

bool Is(const TESForm* apForm, uint32_t aKeyword) noexcept
{
    TESForm* pKeyword = TESForm::GetById(aKeyword);
    return pKeyword && Ask<bool, TESForm>("Form", "HasKeyword", false, apForm, pKeyword);
}

bool IsDown(const Actor* apActor) noexcept
{
    return apActor->IsDead() || (const_cast<Actor*>(apActor)->GetExtension()->IsPlayer() && apActor->actorState.IsBleedingOut());
}

// The relics of TogetherRelics.esp: godswords and the dragon two-hander go right through, the two mauls cut nothing
constexpr const char* kRelics = "TogetherRelics.esp";
constexpr uint32_t kFirstCleaver = 0x810, kLastCleaver = 0x815, kFirstMaul = 0x816, kLastMaul = 0x817;

uint8_t KindOf(const TESForm* apWeapon) noexcept
{
    const Mod* pRelics = apWeapon ? ModManager::Get()->GetByName(kRelics) : nullptr;
    if (pRelics && pRelics->IsLoaded())
    {
        const uint32_t cId = apWeapon->formID;
        if (cId >= pRelics->GetFormId(kFirstCleaver) && cId <= pRelics->GetFormId(kLastCleaver))
            return GoreCut::kCleaver;
        if (cId >= pRelics->GetFormId(kFirstMaul) && cId <= pRelics->GetFormId(kLastMaul))
            return GoreCut::kNoBlade;
    }
    // Nearly all weapons say what they are, those of mods too
    if (!apWeapon || Is(apWeapon, kIsWarhammer) || Is(apWeapon, kIsMace))
        return GoreCut::kNoBlade;
    for (const auto& [cKeyword, cKind] : kBlades)
        if (Is(apWeapon, cKeyword))
            return cKind;
    switch (*(reinterpret_cast<const uint8_t*>(apWeapon) + kWeaponKind))
    {
    case 1: return GoreCut::kSword;
    case 2: return GoreCut::kDagger;
    case 3: return GoreCut::kAxe;
    case 5: return GoreCut::kGreatsword;
    case 6: return GoreCut::kBattleaxe;
    default: return GoreCut::kNoBlade;
    }
}

std::optional<uint32_t> ServerIdOf(uint32_t aFormId) noexcept
{
    const auto view = World::Get().view<FormIdComponent>(entt::exclude<ObjectComponent>);
    const auto cIt = std::find_if(view.begin(), view.end(), [&](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == aFormId; });
    return cIt != view.end() ? Utils::GetServerId(*cIt) : std::nullopt;
}

glm::vec3 PushOf(uint8_t aWay, uint8_t aForce) noexcept
{
    const float cAngle = static_cast<float>(aWay) * 2.f * kPi / 256.f, cForce = static_cast<float>(aForce) / 255.f;
    return {std::sin(cAngle) * 330.f * cForce, std::cos(cAngle) * 330.f * cForce, 90.f + 230.f * cForce};
}
} // namespace

GoreService::GoreService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&GoreService::OnUpdate>(this);
    m_cutConnection = aDispatcher.sink<NotifyCut>().connect<&GoreService::OnCut>(this);
    m_spawnConnection = aDispatcher.sink<CharacterSpawnRequest>().connect<&GoreService::OnSpawn>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&GoreService::OnDisconnected>(this);
}

void GoreService::OnBlow(Actor* apVictim, const void* apHit) noexcept
{
    if (!s_isOn || !apVictim || !apHit)
        return;
    const auto& cHit = *static_cast<const HitData*>(apHit);
    static std::atomic<int> s_told{0};
    if (s_told < 30 && IsDown(apVictim) && ++s_told)
        spdlog::info("Gore: deadly blow on {:X}, weapon {:X}, by {:X}, from {:X}, flags {:X}", apVictim->formID, cHit.pWeapon ? cHit.pWeapon->formID : 0, cHit.hBy, cHit.hSource, cHit.Flags);
    if (!cHit.pWeapon || cHit.hSource || (cHit.Flags & kBash))
        return;
    Actor* pBy = Cast<Actor>(TESObjectREFR::GetByHandle(cHit.hBy));
    if (!pBy || pBy == apVictim)
        return;
    // The one game where this blow counts, as HookDamageActor has it
    const ActorExtension *pVictimIs = apVictim->GetExtension(), *pByIs = pBy->GetExtension();
    const bool cCounts = pVictimIs->IsLocalPlayer() || (pByIs->IsLocalPlayer() && !pVictimIs->IsRemotePlayer()) || (pVictimIs->IsLocal() && !pByIs->IsRemotePlayer());
    if (!cCounts)
        return;
    std::scoped_lock _(s_lock);
    std::erase_if(s_blows, [&](const Blow& acBlow) { return acBlow.Victim == apVictim->formID; });
    s_blows.push_back({apVictim->formID, pBy->formID, cHit.pWeapon->formID, cHit.Flags, {cHit.Where[0], cHit.Where[1], cHit.Where[2]}, {pBy->position.x, pBy->position.y, pBy->position.z}, cHit.Total, Clock::now()});
}

static std::pair<uint32_t, std::chrono::steady_clock::time_point> s_throat{}; // only the game's own thread
void GoreService::Behead(uint32_t aFormId) noexcept
{
    s_throat = {aFormId, Clock::now() + std::chrono::milliseconds(900)};
}

void GoreService::OnUpdate(const UpdateEvent&) noexcept
{
    s_isOn = m_transport.IsOnline() && m_world.GetServerSettings().GoreEnabled;
    if (s_isOn)
        WatchFinisher();
    TellDeaths();
    Follow();
    Stains();
}

// In a finishing move of the game nobody is hit, the other one only dies at some point of it
void GoreService::WatchFinisher() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!Ask<bool>("Actor", "IsInKillMove", false, static_cast<Actor*>(pPlayer)))
        return;
    const TESForm* pWeapon = Ask<TESForm*, Actor, bool>("Actor", "GetEquippedWeapon", nullptr, pPlayer, false);
    if (!pWeapon)
        return;
    const auto view = World::Get().view<FormIdComponent>(entt::exclude<ObjectComponent>);
    for (const auto cEntity : view)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
        if (!pActor || pActor == pPlayer || pActor->GetExtension()->IsRemotePlayer())
            continue;
        const float cX = pActor->position.x - pPlayer->position.x, cY = pActor->position.y - pPlayer->position.y;
        if (cX * cX + cY * cY > 300.f * 300.f || IsDown(pActor) || !Ask<bool>("Actor", "IsInKillMove", false, pActor))
            continue;
        const auto cNow = Clock::now();
        const float cHigh = kTall * (0.35f + 0.06f * static_cast<float>(cNow.time_since_epoch().count() / 1000 % 11));
        std::scoped_lock _(s_lock);
        std::erase_if(s_blows, [&](const Blow& acBlow) { return acBlow.Victim == pActor->formID; });
        s_blows.push_back({pActor->formID, pPlayer->formID, pWeapon->formID, kPowerAttack, {pActor->position.x, pActor->position.y, pActor->position.z + cHigh}, {pPlayer->position.x, pPlayer->position.y, pPlayer->position.z}, 0.f, cNow});
        return;
    }
}

void GoreService::TellDeaths() noexcept
{
    const auto cNow = Clock::now();
    std::vector<Blow> deadly;
    {
        std::scoped_lock _(s_lock);
        if (s_blows.empty())
            return;
        std::erase_if(s_blows, [&](const Blow& acBlow) {
            const Actor* pVictim = Cast<Actor>(TESForm::GetById(acBlow.Victim));
            if (pVictim && IsDown(pVictim))
            {
                deadly.push_back(acBlow);
                return true;
            }
            return !pVictim || cNow - acBlow.At > kDiesWithin;
        });
    }
    for (const Blow& blow : deadly)
    {
        Actor* pVictim = Cast<Actor>(TESForm::GetById(blow.Victim));
        const TESForm* pWeapon = TESForm::GetById(blow.Weapon);
        const auto cServerId = pVictim ? ServerIdOf(pVictim->formID) : std::nullopt;
        const bool cIsThroat = s_throat.first == blow.Victim && cNow < s_throat.second;
        const uint8_t cKind = cIsThroat ? std::max<uint8_t>(KindOf(pWeapon), GoreCut::kDagger) : KindOf(pWeapon);
        if (!cServerId || !cKind || Ask<bool>("Actor", "IsChild", true, pVictim) || DragonbornService::IsHim(pVictim))
        {
            spdlog::info("Gore: {:X} killed by {:X} with {:X}, nothing for that: known {}, kind {} ({}), flags {:X}", blow.Victim, blow.By, blow.Weapon, cServerId.has_value(), cKind, pWeapon ? *(reinterpret_cast<const uint8_t*>(pWeapon) + kWeaponKind) : 0, blow.Flags);
            continue;
        }
        RequestCut request{};
        request.ActorId = *cServerId;
        request.ById = ServerIdOf(blow.By).value_or(0);
        request.Weapon = cKind;
        request.IsPower = blow.Flags & kPowerAttack;
        request.Parts = GorePieces::PartsOf(pVictim);
        request.Armor = static_cast<uint16_t>(std::clamp(pVictim->GetActorValue(ActorValueInfo::kDamageResist), 0.f, 5000.f));
        request.Height = static_cast<uint8_t>(std::clamp((blow.Where.z - pVictim->position.z) / kTall * 100.f, 0.f, 100.f));
        if (cIsThroat)
            request.Height = GoreCut::kThroat;
        const float cSide = (blow.Where.x - pVictim->position.x) * std::cos(pVictim->rotation.z) - (blow.Where.y - pVictim->position.y) * std::sin(pVictim->rotation.z);
        request.Side = cSide < -4.f ? 1 : cSide > 4.f ? 2 : 0;
        const float cWay = std::atan2(pVictim->position.x - blow.From.x, pVictim->position.y - blow.From.y);
        request.Way = static_cast<uint8_t>(static_cast<int>(std::lround(cWay / (2.f * kPi) * 256.f)) & 0xFF);
        spdlog::info("Gore: {:X} killed by {:X} with {:X}, kind {}, flags {:X}, height {}, side {}, armor {}, parts {:X}", blow.Victim, blow.By, blow.Weapon, cKind, blow.Flags, request.Height, request.Side, request.Armor, request.Parts);
        if (request.Parts)
            m_transport.Send(request);
    }
}

void GoreService::OnCut(const NotifyCut& acMessage) noexcept
{
    std::erase_if(m_orders, [&](const Order& acOrder) { return acOrder.ServerId == acMessage.ActorId; });
    m_orders.push_back({acMessage.ActorId, acMessage.Parts, acMessage.IsOld, acMessage.Way, acMessage.Force, acMessage.Seed, Clock::now() + (acMessage.IsOld ? Clock::duration(kWaitsForBody) : Clock::duration(kWaitsForDeath))});
}

void GoreService::OnSpawn(const CharacterSpawnRequest& acMessage) noexcept
{
    if (acMessage.Cuts)
        m_orders.push_back({acMessage.ServerId, acMessage.Cuts, true, 0, 0, 0, Clock::now() + kWaitsForBody});
}

void GoreService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_orders.clear();
    m_stains.clear();
    m_pieces.Clear();
    m_dead.clear();
    m_players.clear();
    std::scoped_lock _(s_lock);
    s_blows.clear();
}

bool GoreService::Show(Actor* apActor, uint16_t aParts, bool aIsOld, const glm::vec3& acPush, uint32_t aSeed) noexcept
{
    bool isDone = false;
    for (uint8_t part = 0; part < GoreCut::kPartMax; ++part)
        if (aParts & GoreCut::Bit(part))
            isDone |= m_pieces.Cut(apActor, part, acPush, aSeed + part, !aIsOld);
    return isDone;
}

void GoreService::Follow() noexcept
{
    const auto cNow = Clock::now();
    if (!m_orders.empty() && !SharedCharacter::IsLoadingScreenUp())
        std::erase_if(m_orders, [&](const Order& acOrder) {
            Actor* pActor = Utils::GetByServerId<Actor>(acOrder.ServerId);
            if (!pActor)
                return cNow > acOrder.Until;
            if (!acOrder.Parts)
            {
                m_pieces.Mend(pActor->formID);
                m_players.erase(pActor->formID);
                return true;
            }
            const bool cIsPlayer = pActor->GetExtension()->IsPlayer();
            if (!pActor->GetNiNode() || (!cIsPlayer && !pActor->IsDead()))
                return cNow > acOrder.Until;
            if (Ask<bool>("Actor", "IsChild", true, pActor))
                return true;
            if (!Show(pActor, acOrder.Parts, acOrder.IsOld, PushOf(acOrder.Way, acOrder.Force), acOrder.Seed))
                return cNow > acOrder.Until;
            Remember(pActor);
            if (!acOrder.IsOld)
                Gush(pActor, acOrder.Parts);
            return true;
        });

    if (cNow < m_nextLook)
        return;
    m_nextLook = cNow + 1s;
    // Somebody lives again and nobody said so
    std::erase_if(m_dead, [&](uint32_t aFormId) {
        Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
        if (pActor && (pActor->IsDead() || !pActor->GetNiNode()))
            return false;
        m_pieces.Mend(aFormId);
        return true;
    });
    // Players too: they went down with it, and stand again. Or they never went down, in a test
    std::erase_if(m_players, [&](auto& aEntry) {
        Actor* pActor = Cast<Actor>(TESForm::GetById(aEntry.first));
        if (pActor && !pActor->GetNiNode())
            return false;
        Loser& loser = aEntry.second;
        const bool cIsDown = pActor && (pActor->IsDead() || pActor->actorState.IsBleedingOut() || pActor->GetActorValue(ActorValueInfo::kHealth) <= 0.f);
        loser.WasDown = loser.WasDown || cIsDown;
        if (pActor && (cIsDown || (!loser.WasDown && cNow - loser.Since < 20s)))
            return false;
        m_pieces.Mend(aEntry.first);
        return true;
    });
}

// Skyrim's own: the wet hit of a big axe, and the marks blood leaves on whatever it falls on
void GoreService::Gush(Actor* apActor, uint16_t aParts) noexcept
{
    if (!m_pieces.Bleeds(apActor->formID))
        return;
    constexpr uint32_t kWetHit = 0x36A5A; // WPNImpactAxeLargeVsFlesh
    if (TESForm* pSound = TESForm::GetById(kWetHit))
        Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pSound, apActor);
    // Whoever stands right beside it gets some of it in their eyes
    if (const PlayerCharacter* pPlayer = PlayerCharacter::Get(); pPlayer && apActor != pPlayer && std::hypot(apActor->position.x - pPlayer->position.x, apActor->position.y - pPlayer->position.y) < 180.f)
    {
        if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Game", "TriggerScreenBlood"))
        {
            const PapyrusFunction<void, TESForm, int32_t> cBlood(pFunction);
            cBlood(nullptr, static_cast<int32_t>(aParts & (GoreCut::Bit(GoreCut::kHead) | GoreCut::Bit(GoreCut::kHalf)) ? 4 : 2));
        }
    }
    for (uint8_t part = 0; part < GoreCut::kPartMax; ++part)
        if (aParts & GoreCut::Bit(part))
            m_stains.push_back({apActor->formID, part, static_cast<uint8_t>(part == GoreCut::kHead || part == GoreCut::kHalf ? 12 : 7), Clock::now()});
    if (m_stains.size() > 24)
        m_stains.erase(m_stains.begin(), m_stains.end() - 24);
}

void GoreService::Stains() noexcept
{
    const auto cNow = Clock::now();
    std::erase_if(m_stains, [&](Stain& aStain) {
        if (cNow < aStain.Next)
            return false;
        Actor* pActor = Cast<Actor>(TESForm::GetById(aStain.ActorId));
        TESForm* pBlood = TESForm::GetById(0x1F82A); // BloodSprayImpactSetRed
        const char* pNode = GorePieces::WoundOn(aStain.Part);
        if (!pActor || !pActor->GetNiNode() || !pBlood || !pNode)
            return true;
        // Downwards, a little to one side or the other each time
        const float cAngle = static_cast<float>((aStain.ActorId + aStain.Left * 7u) % 16u) / 16.f * 2.f * kPi;
        const float cOut = 0.15f + 0.1f * static_cast<float>(aStain.Left % 5);
        BSFixedString node(pNode);
        Ask<bool, TESObjectREFR, TESForm*, BSFixedString*, float, float, float, float, bool, bool>("ObjectReference", "PlayImpactEffect", false, static_cast<TESObjectREFR*>(pActor), pBlood, &node, std::sin(cAngle) * cOut, std::cos(cAngle) * cOut, -1.f, 300.f, false, false);
        aStain.Next = cNow + std::chrono::milliseconds(120 + 40 * (12 - std::min<int>(aStain.Left, 12)));
        return --aStain.Left == 0;
    });
}

void GoreService::Remember(Actor* apActor) noexcept
{
    if (apActor->GetExtension() && apActor->GetExtension()->IsPlayer())
        m_players.try_emplace(apActor->formID, Loser{Clock::now(), false});
    else if (apActor->IsDead())
        m_dead.insert(apActor->formID);
}

void GoreService::CutHead(Actor* apActor, uint8_t aWay, uint8_t aForce) noexcept
{
    if (!s_isOn || !apActor || !apActor->GetNiNode() || Ask<bool>("Actor", "IsChild", true, apActor))
        return;
    if (Show(apActor, GoreCut::Bit(GoreCut::kHead), false, PushOf(aWay, aForce), apActor->formID * 31u))
    {
        Remember(apActor);
        Gush(apActor, GoreCut::Bit(GoreCut::kHead));
    }
}

void GoreService::Draw() noexcept
{
    m_pieces.Draw();
}

void GoreService::TestCut(uint32_t aFormId, uint16_t aParts, float aForce) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor || Ask<bool>("Actor", "IsChild", true, pActor))
        return;
    if (!aParts)
        return m_pieces.Mend(aFormId);
    const Actor* pPlayer = PlayerCharacter::Get();
    const float cWay = std::atan2(pActor->position.x - pPlayer->position.x, pActor->position.y - pPlayer->position.y);
    const bool cIsDone = Show(pActor, aParts, false, PushOf(static_cast<uint8_t>(static_cast<int>(std::lround(cWay / (2.f * kPi) * 256.f)) & 0xFF), static_cast<uint8_t>(std::clamp(aForce, 0.f, 1.f) * 255.f)), aFormId * 31u);
    if (cIsDone)
        Remember(pActor);
    spdlog::info("Gore: test cut of {:X} on {:X}: {}, it has {:X}", aParts, aFormId, cIsDone, GorePieces::PartsOf(pActor));
}

void GoreService::TestReport() const noexcept
{
    m_pieces.Report();
    spdlog::info("Gore: {}, {} orders wait", s_isOn ? "on" : "off", m_orders.size());
}
