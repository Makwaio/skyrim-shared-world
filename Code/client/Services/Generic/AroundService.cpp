#include <TiltedOnlinePCH.h>

#include <Services/AroundService.h>
#include <Services/CharacterService.h>
#include <Services/NpcTalkService.h>
#include <Services/WorldMarksService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedWorldService.h>
#include <Services/TransportService.h>

#include <Components.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyAround.h>
#include <Messages/RequestAround.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <Forms/TESWeather.h>
#include <Services/WeatherService.h>
#include <Interface/Menus/SleepWaitMenu.h>
#include <PlayerCharacter.h>
#include <Sky/Sky.h>
#include <TimeManager.h>
#include <Utils.h>
#include <World.h>

namespace
{
using namespace std::chrono_literals;

constexpr auto kEvery = 1s;
constexpr size_t kMany = 120; // every two seconds is enough then
constexpr auto kSettles = 4s; // after a loading screen people are still being put in their places
constexpr auto kSettlesPause = 2s;
constexpr auto kClothesEvery = 3s;

using Seen = RequestAround::Seen;

// Like Around::Odd on the server
uint8_t OddNumber(const char* acpWhat) noexcept
{
    static constexpr const char* s_names[] = {"", "standsdead", "twice", "spins", "lies", "wall", "naked", "floats", "sunk"};
    for (uint8_t i = 1; acpWhat && i < std::size(s_names); ++i)
    {
        if (!std::strcmp(acpWhat, s_names[i]))
            return i;
    }
    return 0;
}
} // namespace

AroundService::AroundService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&AroundService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&AroundService::OnDisconnected>(this);
    m_aroundConnection = aDispatcher.sink<NotifyAround>().connect<&AroundService::OnNotifyAround>(this);
}

void AroundService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_clothes.clear();
    m_world.ctx().at<NpcTalkService>().FreeHangs(false);
}

uint16_t AroundService::ClothesOf(const Actor* apActor, const Clock::time_point aNow) noexcept
{
    Clothes& clothes = m_clothes[apActor->formID];
    if (clothes.At != Clock::time_point{} && aNow - clothes.At < kClothesEvery)
        return clothes.Number;
    clothes.At = aNow;
    uint32_t sum = 1; // naked is something too
    const auto cWorn = apActor->GetWornArmor();
    for (const auto& cEntry : cWorn.Entries)
        sum += (cEntry.BaseId.BaseId ^ cEntry.BaseId.ModId << 24) * 2654435761u; // the order doesn't count
    clothes.Number = static_cast<uint16_t>(sum >> 16 ^ sum);
    clothes.Number += clothes.Number == 0;
    return clothes.Number;
}

void AroundService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_next)
        return;
    m_next = cNow + 100ms; // as soon as it can again

    PlayerCharacter* const pMe = PlayerCharacter::Get();
    const UI* pUI = UI::Get();
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || SharedCharacter::IsLoadingScreenUp() || !m_world.ctx().at<SharedWorldService>().IsPlaying())
    {
        m_from = cNow + kSettles;
        return;
    }
    if (pUI && pUI->IsGamePaused())
        m_from = std::max(m_from, cNow + kSettlesPause);
    if (cNow < m_from)
        return;

    RequestAround request{};
    const TESWorldSpace* const cpMyWorld = pMe->GetWorldSpace();
    const TESObjectCELL* const cpMyCell = pMe->GetParentCellEx();
    auto& mods = m_world.GetModSystem();
    if (cpMyWorld)
    {
        const TES* const cpTes = TES::Get();
        if (!cpTes || !mods.GetServerModId(cpMyWorld->formID, request.WorldSpaceId))
            return;
        request.Center = GridCellCoords(cpTes->centerGridX, cpTes->centerGridY);
    }
    else if (!cpMyCell || !mods.GetServerModId(cpMyCell->formID, request.CellId))
        return;
    request.IsInFight = pMe->IsInCombat();
    // The clock runs by itself while somebody sleeps, and looking at the map has a weather of its own
    if (const auto* pTime = TimeData::Get(); pTime && pTime->GameHour && !pMe->IsSleepingOrWaiting() && !SleepWaitMenu::IsOpen() && !SleepWaitMenu::IsConfirmPending())
        request.Minutes = static_cast<uint16_t>(std::clamp(pTime->GameHour->f * 60.f, 0.f, 1439.f));
    if (cpMyWorld)
    {
        const Sky* pSky = Sky::Get();
        const TESWeather* pWeather = pSky ? pSky->GetWeather() : nullptr;
        if (pWeather && pWeather->formID != 0xA6858) // without the Dragonborn's own sky over his land: that one is right where it is
            mods.GetServerModId(m_world.ctx().at<WeatherService>().GetRealWeather(), request.Weather);
    }
    request.IsAll = true;

    auto& talk = m_world.ctx().at<NpcTalkService>();
    const auto cAdd = [&](const entt::entity aEntity, const uint32_t aServerId, const uint32_t aEpoch, const bool aIsMine)
    {
        if (request.People.size() >= RequestAround::kMost)
        {
            request.IsAll = false;
            return;
        }
        Seen& seen = request.People.emplace_back();
        seen.Id = aServerId;
        seen.Epoch = aEpoch;
        seen.Flags = aIsMine ? Seen::kMine : 0;
        const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
        Actor* const pActor = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
        if (!pActor || pActor->IsDeleted() || m_world.all_of<WaitingFor3D>(aEntity))
        {
            seen.Flags |= m_world.all_of<WaitingFor3D>(aEntity) ? Seen::kBuilding : 0;
            return;
        }
        const bool cHasBody = pActor->GetNiNode() != nullptr;
        const TESWorldSpace* const cpWorld = pActor->GetWorldSpace();
        const TESObjectCELL* const cpCell = pActor->GetParentCellEx();
        const auto& cState = pActor->actorState;
        seen.Position = glm::vec3(pActor->position.x, pActor->position.y, pActor->position.z);
        seen.Flags |= pActor->IsDead() ? Seen::kDead : 0;
        seen.Flags |= pActor->IsDead() && !pActor->IsTemporary() && pActor->flags & 0x200 ? Seen::kStartsDead : 0;
        seen.Flags |= cHasBody ? Seen::kBody : 0;
        seen.Flags |= pActor->IsDisabled() ? Seen::kOff : 0;
        seen.Flags |= pActor->IsInCombat() ? Seen::kFights : 0;
        seen.Flags |= cState.IsInFurniture() ? Seen::kSits : 0;
        seen.Flags |= cState.IsWeaponDrawn() ? Seen::kDrawn : 0;
        seen.Flags |= !pActor->IsDead() && (cState.IsKnockedDown() || cState.IsBleedingOut()) ? Seen::kBusy : 0;
        if (cpMyWorld ? cpWorld != cpMyWorld && (cpWorld || cpCell) : cpCell && cpCell != cpMyCell)
            seen.Flags |= Seen::kElsewhere;
        if (!cHasBody || pActor->IsDead() || pActor->GetExtension()->IsPlayer())
            return;
        seen.Wears = ClothesOf(pActor, cNow);
        seen.Odd = OddNumber(talk.OddOf(pActor->formID));
        static BSFixedString s_head("NPC Head [Head]"), s_hips("NPC Pelvis [Pelv]");
        const auto cHeight = [pActor](BSFixedString& aBone) -> uint8_t
        {
            constexpr size_t kWorldHeight = 0xA8; // of a node
            const auto* pBone = reinterpret_cast<const uint8_t*>(pActor->GetNiNode()->GetByName(aBone));
            return pBone ? static_cast<uint8_t>(std::clamp(*reinterpret_cast<const float*>(pBone + kWorldHeight) - pActor->position.z, 1.f, 255.f)) : 0;
        };
        seen.Head = cHeight(s_head);
        seen.Hips = cHeight(s_hips);
    };
    const auto cOwn = m_world.view<LocalComponent>();
    for (const auto entity : cOwn)
        cAdd(entity, cOwn.get<LocalComponent>(entity).Id, cOwn.get<LocalComponent>(entity).OwnershipEpoch, true);
    const auto cOthers = m_world.view<RemoteComponent>(entt::exclude<LocalComponent>);
    for (const auto entity : cOthers)
        cAdd(entity, cOthers.get<RemoteComponent>(entity).Id, cOthers.get<RemoteComponent>(entity).OwnershipEpoch, false);

    for (const auto& cHang : talk.TakeHangs())
    {
        auto& hang = request.Hangs.emplace_back();
        mods.GetServerModId(cHang.FormId, hang.FormId); // none for those who were made here
        hang.Position = glm::vec3(cHang.At.x, cHang.At.y, cHang.At.z);
        hang.Step = cHang.Step;
        hang.End = cHang.End;
        hang.Took = static_cast<uint16_t>(std::min(cHang.Took * 10.f, 65000.f));
    }
    for (const auto& cThing : m_world.ctx().at<WorldMarksService>().TakeMended())
    {
        auto& thing = request.Things.emplace_back();
        mods.GetServerModId(cThing.FormId, thing.FormId);
        thing.Kind = cThing.Kind;
        thing.Tries = cThing.Tries;
        thing.Took = static_cast<uint16_t>(std::min(cThing.Took * 10.f, 65000.f));
    }

    m_next = cNow + (request.People.size() > kMany ? 2 * kEvery : kEvery);
    m_transport.Send(request);
    if (m_clothes.size() > 2048)
        m_clothes.clear();
}

void AroundService::OnNotifyAround(const NotifyAround& acMessage) noexcept
{
    if (acMessage.What == NotifyAround::kHangs)
    {
        m_world.ctx().at<NpcTalkService>().FreeHangs(acMessage.ServerId != 0);
        return;
    }

    const auto cEntity = Utils::FindEntityByServerId(acMessage.ServerId);
    const auto* pForm = cEntity ? m_world.try_get<FormIdComponent>(*cEntity) : nullptr;
    Actor* const pActor = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
    if (!pActor || pActor == PlayerCharacter::Get() || pActor->GetExtension()->IsPlayer() || pActor->GetExtension()->IsRemotePlayer() || pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsMount())
        return;

    const bool cIsMine = m_world.all_of<LocalComponent>(*cEntity);
    const NiPoint3 cFrom = pActor->position;
    const auto& cCharacters = m_world.ctx().at<const CharacterService>();
    bool isDone = false;
    switch (acMessage.What)
    {
    case NotifyAround::kPlace:
        isDone = !cIsMine && cCharacters.PutThere(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);
        break;
    case NotifyAround::kAnew:
        if (pActor->IsInCombat() || pActor->actorState.IsBleedingOut())
            break;
        // Where they stand here, unless they're nowhere
        isDone = pActor->parentCell ? cCharacters.BuildAnew(pActor) : cCharacters.PutThere(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);
        break;
    case NotifyAround::kStandUp:
        isDone = !cIsMine && !pActor->IsDead() && !pActor->IsInCombat() && pActor->GetNiNode();
        if (isDone)
            cCharacters.StandUp(pActor);
        break;
    case NotifyAround::kSayPose: isDone = cIsMine && !pActor->IsDead() && cCharacters.SayPose(pActor); break;
    case NotifyAround::kFloor: isDone = cIsMine && !pActor->IsInCombat() && m_world.ctx().at<NpcTalkService>().PutOnFloor(pActor); break;
    default: break;
    }
    static constexpr const char* s_names[] = {"goes to where the server has them", "gets built anew", "goes onto the floor", "", "gets up", "is asked how they sit"};
    spdlog::info(
        "Around: {:X} (server id {:X}) at {:.0f} {:.0f} {:.0f} {}, {}", pActor->formID, acMessage.ServerId, cFrom.x, cFrom.y, cFrom.z, s_names[std::min<size_t>(acMessage.What, 5)],
        isDone ? "done" : "NOT done");
}
