#include <TiltedOnlinePCH.h>

#include <Services/TrainingPartner.h>

#include <Services/BrawlService.h>
#include <Services/BrawlTools.h>
#include <Services/CharacterService.h>
#include <Services/ModKeys.h>
#include <Services/TransportService.h>
#include <Services/VoiceService.h>

#include <Messages/NotifySpawnEnemies.h>

#include <AI/AIProcess.h>
#include <Forms/TESFaction.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Interface/UI.h>

#include <unordered_set>

namespace TrainingPartner
{
namespace
{
using namespace BrawlTools;

constexpr uint32_t kBase = 0xAF38A;   // Jolf, a Nord who is in Skyrim.esm and nowhere in the world: nothing there points to him
constexpr uint32_t kEnemies = 0x1DD0F; // WEPlayerEnemy: the player's enemies and nobody else's, so a blow is no crime and no guard minds
constexpr const char* kName = "Training Partner";
constexpr float kHealth = 300.f, kWeak = 0.05f; // what they can take before they are as good as beaten, and what their blows are worth
constexpr float kAhead = 150.f, kNear = 1800.f, kAstray = 200.f;
constexpr std::chrono::milliseconds kComesWithin = 7s, kCatchesBreath = 8s, kLook = 100ms, kSettles = 2s;

struct Mine // in this player's game
{
    uint32_t Id{};
    float Health{};
    Clock::time_point HurtAt{};
    bool IsDressed{};
    Clock::time_point CameAt{};
    int Moves{};
} s_mine;
std::unordered_set<uint32_t> s_known; // who has their side already
Clock::time_point s_calledAt{}, s_nextLook{};
NiPoint3 s_place{}; // where they were asked to stand
bool s_isDown = false, s_isWanted = false;

void Say(const std::string& acWhat) noexcept
{
    static std::string s_line;
    s_line = acWhat;
    Utils::ShowHudMessage(s_line.c_str());
}

template <class... TArgs> void Call(const char* acpName, const Actor* apThis, TArgs... aArgs) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", acpName))
    {
        const PapyrusFunction<void, Actor, TArgs...> cFunction(pFunction);
        cFunction(apThis, std::move(aArgs)...);
    }
}

bool IsAnyMenuOpen() noexcept
{
    static const BSFixedString s_menus[] = {"InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "FavoritesMenu", "MapMenu", "Journal Menu", "TweenMenu", "Lockpicking Menu", "StatsMenu", "LevelUp Menu", "Book Menu",
                                            "Sleep/Wait Menu", "MessageBoxMenu", "Training Menu", "Dialogue Menu"};
    auto* pUi = UI::Get();
    return !pUi || pUi->IsGamePaused() || std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acName) { return pUi->GetMenuOpen(acName); });
}

// The same in every player's game, so nobody has to be told
void Name() noexcept
{
    auto* pBase = Cast<TESNPC>(TESForm::GetById(kBase));
    const char* cpNow = pBase ? pBase->fullName.value.AsAscii() : nullptr;
    if (pBase && (!cpNow || std::strcmp(cpNow, kName)))
        pBase->fullName.value.Set(kName);
}

template <class T> void ForAll(T&& aDo) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (IsOne(pActor) && !pActor->IsDeleted() && !pActor->IsDisabled() && pActor->GetNiNode())
            aDo(pActor);
    }
}

// Nobody's friend and only the players' enemy. They wait until somebody lays hands on them, and never run
void TakeSide(Actor* apActor) noexcept
{
    auto* pEnemies = Cast<TESFaction>(TESForm::GetById(kEnemies));
    if (!pEnemies || Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pEnemies))
        return;
    apActor->SetFactionRank(pEnemies, 0);
    s_known.insert(apActor->formID);
}

void Dress(Actor* apActor) noexcept
{
    apActor->SetActorValue(ActorValueInfo::kAggression, 0.f);
    apActor->SetActorValue(ActorValueInfo::kConfidence, 4.f);
    apActor->SetActorValue(ActorValueInfo::kAttackDamageMult, kWeak);
    apActor->SetActorValue(ActorValueInfo::kHealth, kHealth);
    apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, kHealth);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    apActor->SetRotation(0.f, 0.f, std::atan2(pPlayer->position.x - apActor->position.x, pPlayer->position.y - apActor->position.y));
    Call("EvaluatePackage", apActor);
}

void SendAway(Actor* apActor) noexcept
{
    spdlog::info("Training partner: {:X} leaves", apActor->formID);
    CharacterService::DeleteTempActor(apActor->formID);
    s_mine = {};
}

void Invite(World& aWorld) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const TESWorldSpace* pWorldSpace = pPlayer->GetWorldSpace();
    const TESForm* pPlace = pWorldSpace ? static_cast<const TESForm*>(pWorldSpace) : pPlayer->parentCell;
    // Not into a wall or over an edge: as far ahead as a step of the fists would go is always free, so that is where they stand
    const NiPoint3 cAt = Ahead(pPlayer, kAhead);
    NotifySpawnEnemies message{};
    message.Tag = GameId(NotifySpawnEnemies::kPartnerTag, 1);
    message.Position = glm::vec3(cAt.x, cAt.y, cAt.z);
    NotifySpawnEnemies::Member member{};
    member.Count = 1;
    if (!pPlace || !aWorld.GetModSystem().GetServerModId(pPlace->formID, message.WorldSpaceId) || !aWorld.GetModSystem().GetServerModId(kBase, member.BaseId))
        return;
    message.Members.push_back(member);
    s_calledAt = Clock::now();
    s_place = cAt;
    s_isWanted = true;
    aWorld.GetDispatcher().trigger(message);
}

// Where the game knows no way to walk it puts whoever is new on the nearest one it knows, and that was 15 m off (31/12)
void Bring(Actor* apActor) noexcept
{
    const float cX = apActor->position.x - s_place.x, cY = apActor->position.y - s_place.y;
    if (s_mine.Moves >= 5 || Clock::now() - s_mine.CameAt > kSettles || cX * cX + cY * cY < kAstray * kAstray || BrawlService::IsInHands(apActor) || apActor->actorState.IsKnockedDown())
        return;
    ++s_mine.Moves;
    spdlog::info("Training partner: stood at {:.0f} {:.0f} {:.0f}, brought over", apActor->position.x, apActor->position.y, apActor->position.z);
    apActor->ForcePosition(s_place);
}

void Keep(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    const float cHealth = apActor->GetActorValue(ActorValueInfo::kHealth), cMost = apActor->GetActorPermanentValue(ActorValueInfo::kHealth);
    if (cHealth < s_mine.Health - 0.5f || BrawlService::IsInHands(apActor) || apActor->actorState.IsKnockedDown())
        s_mine.HurtAt = cNow;
    s_mine.Health = cHealth;
    if (cHealth < 1.f || (cHealth < cMost && cNow - s_mine.HurtAt > kCatchesBreath))
    {
        const float cTo = cHealth < 1.f ? 1.f : cMost;
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, cTo);
        s_mine.Health = cTo;
        if (cTo > 1.f)
            spdlog::info("Training partner: fresh again, {:.0f} of {:.0f}", cHealth, cMost);
    }
}
} // namespace

bool IsOne(const Actor* apActor) noexcept
{
    return apActor && apActor->IsTemporary() && apActor->baseForm && apActor->baseForm->formID == kBase;
}

const char* Report() noexcept
{
    static std::string s_line;
    const Actor* pMine = s_mine.Id ? Cast<Actor>(TESForm::GetById(s_mine.Id)) : nullptr;
    s_line = pMine ? fmt::format("{:X} at {:.0f} {:.0f} {:.0f}, health {:.0f}, dead {}, essential {}", pMine->formID, pMine->position.x, pMine->position.y, pMine->position.z, pMine->GetActorValue(ActorValueInfo::kHealth), pMine->IsDead(), pMine->IsEssential())
                   : "nobody";
    return s_line.c_str();
}

void Press() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || pPlayer->IsDead() || (s_isWanted && Clock::now() - s_calledAt < kComesWithin))
        return;
    Actor* pMine = s_mine.Id ? Cast<Actor>(TESForm::GetById(s_mine.Id)) : nullptr;
    if (!IsOne(pMine))
        pMine = nullptr;
    if (pMine && BrawlService::IsInHands(pMine))
        return Say("Let go of your training partner first.");
    const bool cIsNear = pMine && pMine->GetNiNode() && Far(pMine->position, pPlayer->position) < kNear;
    if (pMine)
        SendAway(pMine);
    if (cIsNear)
        return Say("Your training partner leaves.");
    Invite(World::Get());
}

void Update(World& aWorld, TransportService& aTransport) noexcept
{
    const auto cNow = Clock::now();
    if (!aTransport.IsOnline())
    {
        s_mine = {};
        s_isWanted = s_isDown = false;
        s_known.clear();
        return;
    }
    const bool cIsDown = VoiceService::IsKeyDown(ModKeys::Code(ModKeys::kPartner));
    if (cIsDown && !s_isDown && !IsAnyMenuOpen())
        Press();
    s_isDown = cIsDown;
    if (cNow < s_nextLook)
        return;
    s_nextLook = cNow + kLook;
    Name();
    Actor* pFound = nullptr;
    ForAll(
        [&](Actor* apActor)
        {
            // Our own doors to death know them (Actor.cpp). This is for the game's own: no finishing move, and at worst down on a knee
            apActor->flags2 |= Actor::ActorFlags::IS_ESSENTIAL;
            TakeSide(apActor);
            if (!apActor->GetExtension()->IsRemote())
                pFound = apActor;
        });
    if (!pFound)
    {
        if (s_isWanted && cNow - s_calledAt > kComesWithin)
        {
            s_isWanted = false;
            Say("There is no room for a training partner here.");
            spdlog::info("Training partner: nobody came");
        }
        return;
    }
    if (pFound->IsDead())
        return SendAway(pFound);
    if (s_mine.Id != pFound->formID)
        s_mine = {pFound->formID, pFound->GetActorValue(ActorValueInfo::kHealth), cNow};
    if (!s_mine.IsDressed && pFound->currentProcess)
    {
        s_mine.IsDressed = true;
        s_mine.CameAt = cNow;
        Dress(pFound);
        s_mine.Health = pFound->GetActorValue(ActorValueInfo::kHealth);
        spdlog::info("Training partner: {}", Report());
        if (std::exchange(s_isWanted, false))
            Say("Your training partner is ready. " + ModKeys::NameOf(ModKeys::Code(ModKeys::kPartner)) + " sends them away.");
    }
    if (s_mine.IsDressed)
        Bring(pFound);
    Keep(pFound);
}
} // namespace TrainingPartner
