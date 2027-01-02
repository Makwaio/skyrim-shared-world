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
// 1/1/2027: "My soldiers arrest my attackers instead of killing them". Who has gone for a player around here (form id, when),
// who of them a soldier struck down and with whose blow
constexpr auto kAttacked = 60s, kSubduedFor = 12s;
std::map<uint32_t, std::chrono::steady_clock::time_point> s_attackers, s_subdued;
std::map<uint32_t, uint32_t> s_struckBy;
std::set<uint32_t> s_people; // of those, who has a body like a player's: no animal is tied up
std::mutex s_subdueLock;
// Leaders who lost their city, 1/1/2027: "they retreat home with up to 10 troops, high health, kneel and surrender at 15%"
constexpr float kGivesUpUnder = 0.15f, kLeaderTough = 3.f, kLeaderAtLeast = 900.f;
constexpr auto kShoutsEvery = 20s, kKneelsAgain = 3s, kStaysDown = 300s;
std::map<uint32_t, uint8_t> s_flees;                                          // by form id: whose leader
std::map<uint32_t, std::chrono::steady_clock::time_point> s_gaveUp, s_shouted, s_knelt;
std::set<uint32_t> s_toughened;
std::mutex s_fleeLock;
} // namespace

bool BattleService::OnlyGoesDown(Actor* apWho, Actor* apHitter) noexcept
{
    if (!apWho || IsAPlayer(apHitter))
        return false;
    if (apWho != PlayerCharacter::Get() && apHitter && !s_heads.count(apWho->formID) && !IsAPlayer(apWho))
    {
        std::scoped_lock _(s_subdueLock);
        const auto cNow = Clock::now();
        if (const auto it = s_subdued.find(apWho->formID); it != s_subdued.end() && (cNow - it->second < kSubduedFor || ShackleService::IsBound(apWho->formID)))
            return true; // tied up, or about to be: nobody of the soldiers finishes him off
        const auto cAttacked = s_attackers.find(apWho->formID);
        if (cAttacked == s_attackers.end() || cNow - cAttacked->second > kAttacked || !s_people.count(apWho->formID) || !World::Get().ctx().at<BattleService>().IsFriendSoldier(apHitter))
            return false;
        s_subdued[apWho->formID] = cNow;
        s_struckBy[apWho->formID] = apHitter->formID;
        return true;
    }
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
        uint32_t by = 0;
        {
            std::scoped_lock _(s_subdueLock);
            if (const auto it = s_struckBy.find(formId); it != s_struckBy.end())
                by = it->second, s_struckBy.erase(it);
        }
        if (const auto cBy = by ? World::Get().ctx().at<BattleService>().ServerIdOf(by) : std::nullopt)
        {
            request.What = RequestShackle::kSubdue;
            request.CartId = *cBy;
        }
        World::Get().GetTransport().Send(request);
        spdlog::info("Battle: {:X} is down, a soldier's blow would have killed them", formId);
    });
}

void BattleService::ClearFleeing() noexcept
{
    std::scoped_lock _(s_fleeLock);
    s_flees.clear();
}

void BattleService::SetFleeing(uint32_t aFormId, uint8_t aSide) noexcept
{
    std::scoped_lock _(s_fleeLock);
    s_flees[aFormId] = aSide;
}

bool BattleService::HasGivenUp(uint32_t aFormId) noexcept
{
    std::scoped_lock _(s_fleeLock);
    return s_gaveUp.count(aFormId) != 0;
}

// Down they go, and the server hears of it
void BattleService::Yields(uint32_t aFormId, uint8_t aSide) noexcept
{
    World::Get().GetRunner().Queue([aFormId, aSide]() {
        Actor* const pWho = Cast<Actor>(TESForm::GetById(aFormId));
        const auto cBody = pWho && !pWho->IsDead() ? World::Get().ctx().at<BattleService>().ServerIdOf(aFormId) : std::nullopt;
        if (!cBody)
            return;
        pWho->StopCombat();
        BSFixedString kneel("IdleBoundKneesStart");
        pWho->SendAnimationEvent(&kneel);
        RequestShackle request{};
        request.What = RequestShackle::kYield;
        request.TargetId = *cBody;
        World::Get().GetTransport().Send(request);
        if (aSide < LeaderWords::kCount)
            World::Get().ctx().at<BattleService>().LeaderSays(pWho, aSide, LeaderWords::kTaken + aFormId % LeaderWords::kYields);
        spdlog::info("Battle: the leader {:X} gives up", aFormId);
    });
}

void BattleService::LeaderSays(Actor* apLeader, uint8_t aSide, size_t aLine) noexcept
{
    const LeaderWords& words = LeaderWords::Of(aSide);
    const char* const cpText = aLine < LeaderWords::kTaken ? words.Taken[aLine] : words.Yields[(aLine - LeaderWords::kTaken) % LeaderWords::kYields];
    std::ifstream file(fmt::format("Data\\Sound\\together\\leader\\{}_{}.tgv", BattleSide::All()[aSide].cpKey, aLine), std::ios::binary);
    std::string voice{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    m_world.ctx().at<NpcTalkService>().CallOut(apLeader, cpText, std::move(voice));
}

float BattleService::LeaderHolds(Actor* apWho, float aHealth, float aDamage) noexcept
{
    if (!apWho || IsAPlayer(apWho))
        return aDamage;
    const uint32_t cId = apWho->formID;
    std::scoped_lock _(s_fleeLock);
    if (s_gaveUp.count(cId))
        return 0.f; // nobody strikes one who gave up
    if (!s_flees.count(cId))
        return aDamage;
    const float cKeeps = apWho->GetActorPermanentValue(ActorValueInfo::kHealth) * kGivesUpUnder;
    if (aHealth - aDamage > cKeeps)
        return aDamage;
    s_gaveUp[cId] = Clock::now();
    Yields(cId, s_flees[cId]);
    return std::max(aHealth - cKeeps, 0.f);
}

void BattleService::RunsHome(Actor* apLeader, uint8_t aSide) noexcept
{
    const uint32_t cId = apLeader->formID;
    const auto cNow = Clock::now();
    const bool cIsMine = apLeader->GetExtension() && !apLeader->GetExtension()->IsRemote();
    const bool cIsBound = ShackleService::IsBound(cId);
    bool isDown = false, shouts = false, kneels = false;
    {
        std::scoped_lock _(s_fleeLock);
        if (cIsMine && s_toughened.insert(cId).second)
        {
            const float cMost = apLeader->GetActorPermanentValue(ActorValueInfo::kHealth);
            apLeader->SetActorValue(ActorValueInfo::kHealth, std::max(cMost * kLeaderTough, kLeaderAtLeast));
        }
        const auto it = s_gaveUp.find(cId);
        isDown = it != s_gaveUp.end();
        if (isDown && !cIsBound && cNow - it->second > kStaysDown)
        {
            s_gaveUp.erase(it); // nobody came: up again
            return;
        }
        if (isDown && !cIsBound && cNow - s_knelt[cId] > kKneelsAgain)
            s_knelt[cId] = cNow, kneels = true;
        const PlayerCharacter* pPlayer = PlayerCharacter::Get();
        if (!isDown && pPlayer && Flat(apLeader->position, pPlayer->position) < 3500.f && cNow - s_shouted[cId] > kShoutsEvery)
            s_shouted[cId] = cNow, shouts = true;
        // The blow may have come by another game: then the health says it
        if (!isDown && cIsMine && apLeader->GetActorValue(ActorValueInfo::kHealth) <= apLeader->GetActorPermanentValue(ActorValueInfo::kHealth) * kGivesUpUnder)
        {
            s_gaveUp[cId] = cNow;
            Yields(cId, aSide);
        }
    }
    if (kneels && cIsMine)
    {
        apLeader->SetWeaponDrawnEx(false);
        apLeader->StopCombat();
        BSFixedString kneel("IdleBoundKneesStart");
        apLeader->SendAnimationEvent(&kneel);
    }
    if (shouts && aSide < LeaderWords::kCount && aSide < BattleSide::All().size())
    {
        LeaderSays(apLeader, aSide, static_cast<size_t>(cNow.time_since_epoch() / kShoutsEvery) % LeaderWords::kTaken);
    }
}

void BattleService::SetSought(bool aIsSought) noexcept
{
    s_amSought = aIsSought;
}

// A soldier on this player's side: theirs by what he is, not by whom he hits
bool BattleService::IsFriendSoldier(const Actor* apSoldier) const noexcept
{
    const auto it = m_roles.find(apSoldier->formID);
    return s_amSought && it != m_roles.end() && (it->second.Is == Role::kRaider || it->second.Is == Role::kDefender) && !IsFoeOf(apSoldier, PlayerCharacter::Get());
}

void BattleService::WasAttacked(const Actor* apBy) noexcept
{
    if (!apBy || IsAPlayer(const_cast<Actor*>(apBy)))
        return;
    std::scoped_lock _(s_subdueLock);
    const auto cNow = Clock::now();
    s_attackers[apBy->formID] = cNow;
    if (s_attackers.size() > 200)
        std::erase_if(s_attackers, [&](const auto& acOne) { return cNow - acOne.second > kAttacked; });
}

void BattleService::HitByPlayer(const Actor* apBy, bool aKills) noexcept
{
    static std::map<uint32_t, Clock::time_point> s_told; // by form id
    {
        std::scoped_lock _(s_subdueLock);
        const auto cNow = Clock::now();
        auto& told = s_told[apBy->formID];
        if (!aKills && cNow - told < 1s) // the blow that kills is always told
            return;
        told = cNow;
    }
    World::Get().GetRunner().Queue([formId = apBy->formID, aKills]() {
        const auto cBy = World::Get().ctx().at<BattleService>().ServerIdOf(formId);
        if (!cBy)
            return;
        SendChatMessageRequest request{};
        request.MessageType = ChatMessageType::kGlobalChat; // "!war" is for the server, nobody reads it in the chat
        request.ChatMessage = fmt::format("!war hitby {}{}", *cBy, aKills ? " killed" : "").c_str();
        World::Get().GetTransport().Send(request);
    });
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
        if (s_amSought && apActor != PlayerCharacter::Get())
        {
            if (apActor->GetCombatTarget() == PlayerCharacter::Get())
                WasAttacked(apActor);
            bool isAttacker = false;
            {
                std::scoped_lock _(s_subdueLock);
                isAttacker = s_attackers.count(apActor->formID) != 0;
            }
            if (isAttacker) // only somebody with a body like a player's is tied up, no wolf
            {
                const void* pHas = m_world.ctx().at<PapyrusService>().Get("Form", "HasKeyword");
                TESForm* pPerson = TESForm::GetById(0x13794); // ActorTypeNPC
                const bool cIsPerson = !pHas || !pPerson || PapyrusFunction<bool, TESForm, TESForm*>(pHas)(apActor, pPerson);
                std::scoped_lock _(s_subdueLock);
                if (cIsPerson)
                    s_people.insert(apActor->formID);
            }
        }
        std::optional<uint8_t> flees;
        {
            std::scoped_lock _(s_fleeLock);
            if (const auto it = s_flees.find(apActor->formID); it != s_flees.end())
                flees = it->second;
        }
        if (flees)
            RunsHome(apActor, *flees);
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
