// Part of BattleService.cpp. Spies, couriers and thieves on the roads (31/12/2026 10:51): the server says once a second what each of them
// does (NotifyShadows), and whoever runs somebody of them has them do it. A spy is a traveller to everybody who looks at him

namespace
{
constexpr auto kShadowStep = 200ms;
constexpr auto kShadowOld = 4s;

// Runs, and no fight of the game's own takes him anywhere. Only what he does at the moment gets it, so this is for calling again and again
// (the same as BattleService::PushOn)
void RunOn(Actor* apActor, bool aDoes) noexcept
{
    using TUpdateIgnoring = void(AIProcess*, Actor*, void*);
    POINTER_SKYRIMSE(TUpdateIgnoring, s_updateIgnoring, 39181);
    constexpr uint32_t kOwnPace = 0x2000, kIgnoresCombat = 0x100000;
    AIProcess* pProcess = apActor->currentProcess;
    if (!pProcess || !pProcess->package)
        return;
    if (aDoes)
    {
        pProcess->packageFlags |= kOwnPace | kIgnoresCombat;
        pProcess->packageInterrupts = 0;
        pProcess->packagePace = 2;
    }
    else
        pProcess->packageFlags &= ~kIgnoresCombat;
    s_updateIgnoring.Get()(pProcess, apActor, nullptr);
}

// Only the gait: whether they fight back stays as it was
void PacedAsRunner(Actor* apActor) noexcept
{
    using TUpdateIgnoring = void(AIProcess*, Actor*, void*);
    POINTER_SKYRIMSE(TUpdateIgnoring, s_updateIgnoring, 39181);
    constexpr uint32_t kOwnPace = 0x2000;
    AIProcess* pProcess = apActor->currentProcess;
    if (!pProcess || !pProcess->package || ((pProcess->packageFlags & kOwnPace) && pProcess->packagePace == 2))
        return;
    pProcess->packageFlags |= kOwnPace;
    pProcess->packagePace = 2;
    s_updateIgnoring.Get()(pProcess, apActor, nullptr);
}
} // namespace

void BattleService::UpdateRunners(Clock::time_point aNow) noexcept
{
    if (aNow < m_nextRunners)
        return;
    m_nextRunners = aNow + 500ms;
    for (const auto& [formId, column] : m_onPatrol)
    {
        if (column >= std::size(m_columns) || !m_columns[column].Runs)
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
        if (pActor && !pActor->IsDead() && pActor->GetNiNode() && IsOwn(formId) && !pActor->IsInCombat())
            PacedAsRunner(pActor);
    }
}

void BattleService::OnShadows(const NotifyShadows& acMessage) noexcept
{
    m_shadowsAt = Clock::now();
    std::map<uint32_t, ShadowDoes> now;
    for (const NotifyShadows::One& one : acMessage.All)
    {
        ShadowDoes& does = now[one.Who];
        if (const auto it = m_shadows.find(one.Who); it != m_shadows.end())
            does = it->second;
        does.Is = one;
    }
    // Whoever isn't mentioned any more goes on as before
    for (const auto& [who, does] : m_shadows)
    {
        if (!now.count(who))
            LetShadowGo(Utils::GetByServerId<Actor>(who), does);
    }
    m_shadows = std::move(now);
}

void BattleService::LetShadowGo(Actor* apActor, const ShadowDoes& acDoes) noexcept
{
    if (!apActor || apActor->IsDead() || !apActor->GetNiNode() || !IsOwn(apActor->formID))
        return;
    if (acDoes.Runs)
        RunOn(apActor, false);
    if (acDoes.IsSteered)
        NpcTalkService::WalkAlone(apActor);
}

void BattleService::UpdateShadows(Clock::time_point aNow) noexcept
{
    if (m_shadows.empty() || aNow < m_nextShadow)
        return;
    m_nextShadow = aNow + kShadowStep;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!pMe || !pMe->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;
    if (aNow - m_shadowsAt > kShadowOld)
    {
        for (const auto& [who, does] : m_shadows)
            LetShadowGo(Utils::GetByServerId<Actor>(who), does);
        m_shadows.clear();
        return;
    }
    using One = NotifyShadows::One;
    for (auto& [who, does] : m_shadows)
    {
        Actor* pActor = Utils::GetByServerId<Actor>(who);
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode())
            continue;
        if (does.Is.Name == 1 && !pActor->extraData.Contains(ExtraDataType::TextDisplayData))
            pActor->extraData.Add(ExtraDataType::TextDisplayData, ExtraTextDisplayData::Create("Traveller"));
        if (!IsOwn(pActor->formID) || TakedownService::IsBusy(pActor))
            continue;
        const auto cSteer = [&](float aX, float aY, float aZ) {
            NpcTalkService::SendWalking(pActor, pMe, aX, aY, aZ, does.Is.Does == One::kWalks || does.Is.Does == One::kRuns);
            does.IsSteered = true;
        };
        if (does.Is.Does != One::kRuns && std::exchange(does.Runs, false))
            RunOn(pActor, false);
        Actor* pWhom = does.Is.Whom ? Utils::GetByServerId<Actor>(does.Is.Whom) : nullptr;
        const bool cHasPlace = does.Is.X || does.Is.Y || does.Is.Z;
        const auto cX = static_cast<float>(does.Is.X), cY = static_cast<float>(does.Is.Y), cZ = static_cast<float>(does.Is.Z);
        if (std::exchange(does.Was, does.Is.Does) != does.Is.Does)
            spdlog::info("Shadow: {:X} {} {:X}", pActor->formID, does.Is.Does == One::kWalks ? "walks on" : does.Is.Does == One::kHides ? "watches" : does.Is.Does == One::kCreeps ? "creeps up to" : does.Is.Does == One::kRuns ? "runs from" : "fights", pWhom ? pWhom->formID : 0);
        switch (does.Is.Does)
        {
        case One::kRuns:
            does.Runs = true;
            RunOn(pActor, true);
            if (cHasPlace)
                cSteer(cX, cY, cZ);
            break;
        case One::kFights:
            if (std::exchange(does.IsSteered, false))
                NpcTalkService::WalkAlone(pActor);
            if (pWhom && !pWhom->IsDead() && pWhom->GetNiNode() && (!pActor->IsInCombat() || pActor->GetCombatTarget() != pWhom) && aNow >= does.Next)
            {
                does.Next = aNow + 1500ms;
                pActor->StartCombat(pWhom);
            }
            break;
        case One::kCreeps:
        {
            if (!pWhom || pWhom->IsDead())
                break;
            auto& takedowns = m_world.ctx().at<TakedownService>();
            if (takedowns.CanTakeDown(pActor, pWhom) && takedowns.Start(pActor, pWhom))
            {
                does.IsSteered = false;
                break;
            }
            NpcTalkService::Creep(pActor);
            // Round to their back, from the front they see who is coming
            cSteer(pWhom->position.x - std::sin(pWhom->rotation.z) * 90.f, pWhom->position.y - std::cos(pWhom->rotation.z) * 90.f, pWhom->position.z);
            break;
        }
        case One::kHides:
        case One::kWalks:
            if (pActor->IsInCombat())
                break; // somebody has started on him
            if (does.Is.Does == One::kHides)
                NpcTalkService::Creep(pActor);
            if (cHasPlace)
                cSteer(cX, cY, cZ);
            break;
        default: break;
        }
    }
}
