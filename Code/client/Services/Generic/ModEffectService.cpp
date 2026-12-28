#include <TiltedOnlinePCH.h>

#include <Services/ModEffectService.h>
#include <Services/NpcTalkService.h>
#include <Services/TransportService.h>
#include <Games/ActorExtension.h>
#include <Games/TES.h>
#include <Messages/NotifyModEffect.h>
#include <Misc/GameVM.h>
#include <Actor.h>
#include <PlayerCharacter.h>
#include <Events/UpdateEvent.h>
#include <Utils.h>
#include <World.h>

#include <ModPack.h>

namespace
{
using Kind = RequestModEffect::Kind;

constexpr auto kSameOne = 5s;
constexpr auto kPuttingAway = 3s; // at most

// Papyrus natives of 1.7.104: virtual machine, stack, the object, its arguments
using TSendAnimationEvent = void(void*, uint32_t, void*, TESObjectREFR*, const BSFixedString*);
using TPlayVisual = void(void*, uint32_t, TESForm*, TESObjectREFR*, float, TESObjectREFR*);
using TPlayShader = void(void*, uint32_t, TESForm*, TESObjectREFR*, float);
using TStop = void(void*, uint32_t, TESForm*, TESObjectREFR*);
TSendAnimationEvent* RealSendAnimationEvent = nullptr;
TPlayVisual* RealPlayVisual = nullptr;
TPlayShader* RealPlayShader = nullptr;
TStop* RealStopVisual = nullptr;
TStop* RealStopShader = nullptr;

bool Tell(TESObjectREFR* apReference, uint8_t aWhat, const TESForm* apForm, const char* apEvent, float aTime) noexcept
{
    if (!apReference || apReference->formType != Actor::Type)
        return true;
    return World::Get().ctx().at<ModEffectService>().OnPlayed(apReference->formID, aWhat, apForm ? apForm->formID : 0, apEvent ? apEvent : "", aTime);
}

void HookSendAnimationEvent(void* apVm, uint32_t aStack, void* apStatic, TESObjectREFR* apReference, const BSFixedString* apEvent)
{
    if (apReference && apEvent && apEvent->data && World::Get().ctx().at<ModEffectService>().PutWeaponAwayFirst(apReference, apEvent->data))
        return;
    if (Tell(apReference, Kind::kAnimation, nullptr, apEvent ? apEvent->data : nullptr, 0.f))
        RealSendAnimationEvent(apVm, aStack, apStatic, apReference, apEvent);
}

void HookPlayVisual(void* apVm, uint32_t aStack, TESForm* apEffect, TESObjectREFR* apReference, float aTime, TESObjectREFR* apFacing)
{
    if (Tell(apReference, Kind::kVisualPlay, apEffect, nullptr, aTime))
        RealPlayVisual(apVm, aStack, apEffect, apReference, aTime, apFacing);
}

void HookPlayShader(void* apVm, uint32_t aStack, TESForm* apEffect, TESObjectREFR* apReference, float aTime)
{
    if (Tell(apReference, Kind::kShaderPlay, apEffect, nullptr, aTime))
        RealPlayShader(apVm, aStack, apEffect, apReference, aTime);
}

void HookStopVisual(void* apVm, uint32_t aStack, TESForm* apEffect, TESObjectREFR* apReference)
{
    if (Tell(apReference, Kind::kVisualStop, apEffect, nullptr, 0.f))
        RealStopVisual(apVm, aStack, apEffect, apReference);
}

void HookStopShader(void* apVm, uint32_t aStack, TESForm* apEffect, TESObjectREFR* apReference)
{
    if (Tell(apReference, Kind::kShaderStop, apEffect, nullptr, 0.f))
        RealStopShader(apVm, aStack, apEffect, apReference);
}

TiltedPhoques::Initializer s_modEffectHooks(
    []()
    {
        POINTER_SKYRIMSE(TSendAnimationEvent, s_sendAnimationEvent, 55380);
        POINTER_SKYRIMSE(TPlayVisual, s_playVisual, 55308);
        POINTER_SKYRIMSE(TStop, s_stopVisual, 55309);
        POINTER_SKYRIMSE(TPlayShader, s_playShader, 55778);
        POINTER_SKYRIMSE(TStop, s_stopShader, 55779);
        RealSendAnimationEvent = s_sendAnimationEvent.Get();
        RealPlayVisual = s_playVisual.Get();
        RealStopVisual = s_stopVisual.Get();
        RealPlayShader = s_playShader.Get();
        RealStopShader = s_stopShader.Get();
        TP_HOOK(&RealSendAnimationEvent, HookSendAnimationEvent);
        TP_HOOK(&RealPlayVisual, HookPlayVisual);
        TP_HOOK(&RealStopVisual, HookStopVisual);
        TP_HOOK(&RealPlayShader, HookPlayShader);
        TP_HOOK(&RealStopShader, HookStopShader);
    });

std::string Lower(std::string aText)
{
    std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return aText;
}
} // namespace

ModEffectService::ModEffectService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_notifyConnection = aDispatcher.sink<NotifyModEffect>().connect<&ModEffectService::OnNotify>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&ModEffectService::OnUpdate>(this);
}

bool ModEffectService::IsFromPack(uint32_t aFormId, const char* apEvent) noexcept
{
    std::call_once(m_isRead,
        [this]()
        {
            const ModPack::List cList = ModPack::Installed();
            m_plugins = cList.Plugins;
            for (const auto& name : cList.Events)
                m_events.push_back(Lower(name));
        });
    if (!aFormId)
        return !m_events.empty() && std::find(m_events.begin(), m_events.end(), Lower(apEvent)) != m_events.end();
    const uint32_t cMask = aFormId >> 24 == 0xFE ? 0xFFFFF000 : 0xFF000000;
    return std::any_of(m_plugins.begin(), m_plugins.end(),
        [&](const std::string& acName)
        {
            const Mod* pMod = ModManager::Get()->GetByName(acName.c_str());
            return pMod && pMod->GetFormId(0) == (aFormId & cMask);
        });
}

void ModEffectService::PlayHere(TESForm* apVisualEffect, TESObjectREFR* apActor, bool aStart) noexcept
{
    if (!Cast<BGSReferenceEffect>(apVisualEffect) || !apActor || !apActor->GetNiNode())
        return;
    void* pVm = GameVM::Get()->virtualMachine;
    if (aStart)
        RealPlayVisual(pVm, 0, apVisualEffect, apActor, -1.f, nullptr);
    else
        RealStopVisual(pVm, 0, apVisualEffect, apActor);
}

void ModEffectService::PlayOnMe(const char* apEvent) noexcept
{
    if (!IsFromPack(0, apEvent))
        return;
    std::scoped_lock lock(m_lock);
    m_waiting.push_back({apEvent, std::chrono::steady_clock::now() + kPuttingAway});
}

bool ModEffectService::PutWeaponAwayFirst(const TESObjectREFR* apReference, const char* apEvent) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (apReference != pPlayer || !IsFromPack(0, apEvent))
        return false;
    std::scoped_lock lock(m_lock);
    if (m_waiting.empty() && !pPlayer->actorState.GetWeaponState())
        return false;
    m_waiting.push_back({apEvent, std::chrono::steady_clock::now() + kPuttingAway});
    return true;
}

void ModEffectService::OnUpdate(const UpdateEvent&) noexcept
{
    Vector<Waiting> ready;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    {
        std::scoped_lock lock(m_lock);
        if (m_waiting.empty() || !pPlayer)
            return;
        const uint32_t cState = pPlayer->actorState.GetWeaponState();
        if (cState && std::chrono::steady_clock::now() < m_waiting.front().Until)
        {
            if (pPlayer->actorState.IsWeaponFullyDrawn())
                pPlayer->SetWeaponDrawn(false);
            return;
        }
        if (cState)
            pPlayer->actorState.ClearWeaponState();
        ready = std::move(m_waiting);
        m_waiting.clear();
    }
    for (const Waiting& waiting : ready)
    {
        OnPlayed(pPlayer->formID, Kind::kAnimation, 0, waiting.Event.c_str(), 0.f);
        BSFixedString name(waiting.Event.c_str());
        pPlayer->SendAnimationEvent(&name);
    }
}

bool ModEffectService::WasPlayed(Played aPlayed) noexcept
{
    std::scoped_lock lock(m_lock);
    const auto cIsOld = [&](const Played& acPlayed) { return aPlayed.At - acPlayed.At > kSameOne; };
    m_played.erase(std::remove_if(m_played.begin(), m_played.end(), cIsOld), m_played.end());
    const auto it = std::find_if(m_played.begin(), m_played.end(),
        [&](const Played& acPlayed)
        {
            return acPlayed.ActorId == aPlayed.ActorId && acPlayed.What == aPlayed.What && acPlayed.FormId == aPlayed.FormId && acPlayed.Event == aPlayed.Event &&
                   acPlayed.IsFromNetwork != aPlayed.IsFromNetwork;
        });
    if (it != m_played.end())
    {
        m_played.erase(it);
        return true;
    }
    m_played.push_back(std::move(aPlayed));
    return false;
}

bool ModEffectService::OnPlayed(const uint32_t aActorId, const uint8_t aWhat, const uint32_t aFormId, const char* apEvent, const float aTime) noexcept
{
    if (!m_transport.IsOnline() || !IsFromPack(aFormId, apEvent))
        return true;
    Actor* pActor = Cast<Actor>(TESForm::GetById(aActorId));
    if (!pActor)
        return true;
    // An NPC's script can run in every game
    if (pActor->GetExtension()->IsRemote())
        return !WasPlayed({aActorId, aWhat, aFormId, apEvent, std::chrono::steady_clock::now(), false});

    if (aActorId == 0x14 && aWhat == Kind::kAnimation) // NPCs may have something to say about it
        m_world.GetRunner().Queue([event = std::string(apEvent)]() { World::Get().ctx().at<NpcTalkService>().OnSmoked(event); });

    RequestModEffect request{};
    request.What = aWhat;
    request.Event = apEvent;
    request.Time = aTime;
    m_world.GetRunner().Queue(
        [this, aActorId, aFormId, request]() mutable
        {
            const auto cView = m_world.view<FormIdComponent, LocalComponent>();
            const auto it = std::find_if(cView.begin(), cView.end(), [&](const entt::entity aEntity) { return cView.get<FormIdComponent>(aEntity).Id == aActorId; });
            if (it == cView.end() || (aFormId && !m_world.GetModSystem().GetServerModId(aFormId, request.Form)))
                return;
            request.ActorId = cView.get<LocalComponent>(*it).Id;
            spdlog::info("Mods: telling the others {} {:X} {} on {:X}", request.What, aFormId, request.Event.c_str(), aActorId);
            m_transport.Send(request);
        });
    return true;
}

void ModEffectService::OnNotify(const NotifyModEffect& acMessage) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ActorId);
    if (!pActor || !pActor->GetNiNode())
        return;
    TESForm* pForm = nullptr;
    if (acMessage.What != Kind::kAnimation)
    {
        pForm = TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.Form));
        if (!pForm)
            return;
        const bool cIsVisual = acMessage.What == Kind::kVisualPlay || acMessage.What == Kind::kVisualStop;
        if (cIsVisual ? !Cast<BGSReferenceEffect>(pForm) : !Cast<TESEffectShader>(pForm))
            return;
    }
    if (!IsFromPack(pForm ? pForm->formID : 0, acMessage.Event.c_str()))
        return;
    if (WasPlayed({pActor->formID, acMessage.What, pForm ? pForm->formID : 0, acMessage.Event, std::chrono::steady_clock::now(), true}))
        return;

    spdlog::info("Mods: {} {:X} {} on {:X} from its own game", acMessage.What, pForm ? pForm->formID : 0, acMessage.Event.c_str(), pActor->formID);
    void* pVm = GameVM::Get()->virtualMachine;
    switch (acMessage.What)
    {
    case Kind::kAnimation:
    {
        BSFixedString name(acMessage.Event.c_str());
        pActor->SendAnimationEvent(&name);
        break;
    }
    case Kind::kVisualPlay: RealPlayVisual(pVm, 0, pForm, pActor, acMessage.Time, nullptr); break;
    case Kind::kVisualStop: RealStopVisual(pVm, 0, pForm, pActor); break;
    case Kind::kShaderPlay: RealPlayShader(pVm, 0, pForm, pActor, acMessage.Time); break;
    case Kind::kShaderStop: RealStopShader(pVm, 0, pForm, pActor); break;
    }
}
