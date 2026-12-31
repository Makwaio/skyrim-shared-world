// Part of BattleService.cpp. A soldier's blow never kills a leader, nor a player who commands for an enemy of his: it leaves them their last
// health, and the server is told that they're down. Then they are tied up there (server: BattleHeads.inl). A player can still kill a leader

namespace
{
constexpr auto kSaysDown = 1500ms;     // not more often
constexpr auto kPlayerLasts = 8s;      // so long nobody can kill them once they're down. Then they weren't taken, and fall like anybody
constexpr auto kPlayerRecovers = 60s;
std::set<uint32_t> s_heads;            // leaders around here, by form id
bool s_amSought = false;               // this player commands for somebody
std::map<uint32_t, std::chrono::steady_clock::time_point> s_downTold;
std::chrono::steady_clock::time_point s_meDown{};
} // namespace

bool BattleService::OnlyGoesDown(Actor* apWho, Actor* apHitter) noexcept
{
    if (!apWho || IsAPlayer(apHitter))
        return false;
    if (apWho != PlayerCharacter::Get())
        return s_heads.count(apWho->formID) != 0;
    if (!s_amSought || !apHitter || ShackleService::IsBound(0x14) || !World::Get().ctx().at<BattleService>().IsFoeSoldier(apHitter))
        return false;
    const auto cNow = Clock::now();
    if (s_meDown == Clock::time_point{} || cNow - s_meDown > kPlayerRecovers)
        s_meDown = cNow;
    return cNow - s_meDown < kPlayerLasts;
}

void BattleService::WentDown(Actor* apWho) noexcept
{
    const auto cNow = Clock::now();
    auto& told = s_downTold[apWho->formID];
    if (cNow - told < kSaysDown)
        return;
    told = cNow;
    World::Get().GetRunner().Queue([formId = apWho->formID]() {
        Actor* const pWho = Cast<Actor>(TESForm::GetById(formId));
        const auto cBody = pWho ? World::Get().ctx().at<BattleService>().ServerIdOf(formId) : std::nullopt;
        if (!cBody)
            return;
        RequestShackle request{};
        request.What = RequestShackle::kDown;
        request.TargetId = *cBody;
        World::Get().GetTransport().Send(request);
        spdlog::info("Battle: {:X} is down, a soldier's blow would have killed them", formId);
    });
}

void BattleService::SetSought(bool aIsSought) noexcept
{
    s_amSought = aIsSought;
}

bool BattleService::IsHead(const Actor* apWho) noexcept
{
    return apWho && s_heads.count(apWho->formID) != 0;
}

bool BattleService::IsFoeSoldier(const Actor* apSoldier) const noexcept
{
    const auto it = m_roles.find(apSoldier->formID);
    return it != m_roles.end() && (it->second.Is == Role::kRaider || it->second.Is == Role::kDefender) && IsFoeOf(apSoldier, PlayerCharacter::Get());
}

std::optional<uint32_t> BattleService::ServerIdOf(uint32_t aFormId) const noexcept
{
    for (const auto entity : m_world.view<FormIdComponent>())
    {
        if (m_world.get<FormIdComponent>(entity).Id == aFormId)
            return Utils::GetServerId(entity);
    }
    return std::nullopt;
}

// Every half second, with UpdateChecks
void BattleService::UpdateHeads() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextHeads)
        return;
    m_nextHeads = cNow + 1s;
    static const uint32_t s_ours = IdOf("TogetherBattles.esp", 0x800);
    std::set<uint32_t> named;
    for (const BattleLeader& leader : BattleLeader::All())
        named.insert(IdOf(leader.cpPlugin, leader.Id));
    std::set<uint32_t> heads;
    ForEachNear([&](Actor* apActor) {
        if (apActor->IsDead() || !apActor->baseForm)
            return;
        const uint32_t cBase = apActor->baseForm->formID;
        const auto cWho = s_ours && cBase >> 24 == s_ours >> 24 ? BattleSide::WhoIs(cBase & 0xFFFFFF) : std::nullopt;
        if (named.count(apActor->formID) || (cWho && cWho->Is < BattleSide::kRuler && cWho->Kind == BattleSide::kLord && !BattleSide::All()[cWho->Side].IsNocturnal))
            heads.insert(apActor->formID);
    });
    for (const auto& [pActor, side] : m_hunted) // the one of those who have a lord with every army
    {
        if (!IsAPlayer(pActor))
            heads.insert(pActor->formID);
    }
    s_heads = std::move(heads);
}
