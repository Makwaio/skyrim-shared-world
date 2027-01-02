// Part of BattleService.cpp. Whoever attacks a player gets to do with the men and guards around, and a blow that went astray
// in such a fight makes nobody angry. The server decides who comes, see WarHelp there

namespace
{
constexpr float kHearsFight = 4000.f, kSeesFight = 5000.f;
constexpr size_t kMostHelpers = 12;
constexpr auto kFightLasts = 10s, kCriesAgain = 5s, kStrayFor = 8s, kStrayForgiven = 2s, kBumpedAgain = 60s;
constexpr int kStrayBlows = 2; // the next one was meant
constexpr uint8_t kOfNoSide = 0xFF;

// Those the game itself brings, on the roads above all: they are nobody's soldiers in the war, but everybody knows whose they are
uint8_t SideInGame(Actor* apActor) noexcept
{
    static constexpr std::pair<uint32_t, uint8_t> s_sides[] = {{0x39F26, 5}, {0xB80F7, 5}, {0x2BF9A, 0}, {0x2BF9B, 2}, {0x43599, 4}, {0x27242, 9}, {0xB3292, 11}};
    static constexpr std::pair<uint32_t, uint8_t> s_dawnguard[] = {{0x14217, 10}, {0x3376, 9}};
    const auto cIsIn = [&](uint32_t aFaction) {
        auto* pFaction = aFaction ? Cast<TESFaction>(TESForm::GetById(aFaction)) : nullptr;
        return pFaction && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pFaction);
    };
    for (const auto& [faction, side] : s_sides)
    {
        if (cIsIn(faction))
            return side;
    }
    for (const auto& [faction, side] : s_dawnguard)
    {
        if (cIsIn(IdOf("Dawnguard.esm", faction)))
            return side;
    }
    return kOfNoSide;
}

bool IsTheirGuard(Actor* apActor) noexcept
{
    auto* pTown = Cast<TESFaction>(TESForm::GetById(TownGuards()));
    return Ask<bool, Actor>("Actor", "IsGuard", false, apActor) || (pTown && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pTown));
}

bool IsTheDragonborn(const Actor* apActor) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName("TogetherDragonborn.esp");
    return pMod && pMod->IsLoaded() && apActor->formID == pMod->GetFormId(0x801);
}

int32_t OwedTo(TESFaction* apLaw) noexcept
{
    return apLaw ? Ask<int32_t, TESFaction>("Faction", "GetCrimeGold", 0, apLaw) : 0;
}

TESFaction* LawOf(Actor* apActor) noexcept
{
    return Ask<TESFaction*, Actor>("Actor", "GetCrimeFaction", nullptr, apActor);
}
} // namespace

// Whose this one is: a soldier's side, the owner of the place for its guards
std::string BattleService::WhoseSoldier(Actor* apActor) noexcept
{
    const uint8_t cSide = IsSoldier(apActor) ? SideOfAny(apActor) : kOfNoSide;
    const auto cSides = BattleSide::All();
    return cSide < cSides.size() && cSides[cSide].cpName ? cSides[cSide].cpName : "";
}

uint8_t BattleService::SideOfAny(Actor* apActor) noexcept
{
    if (IsSoldier(apActor))
    {
        const auto it = m_roles.find(apActor->formID);
        return it == m_roles.end() ? kOfNoSide : it->second.Side;
    }
    if (auto* pTown = Cast<TESFaction>(TESForm::GetById(TownGuards())); pTown && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pTown))
        return Covenant();
    if (IsTheirGuard(apActor))
    {
        const size_t cPlace = PlaceAt(apActor->position);
        return cPlace == BattleRoad::kTown ? Covenant() : cPlace < BattleRoad::kPlaces ? OwnerOf(m_battle, cPlace) : kOfNoSide;
    }
    return SideInGame(apActor);
}

// A townsman or a guard on the land of the side the player is sworn to (no soldier: those have their own rules)
bool BattleService::IsOwnPeople(Actor* apActor) noexcept
{
    const uint8_t cSworn = m_world.ctx().at<TerritoryService>().GetSworn();
    if (cSworn == kOfNoSide || !apActor || !apActor->GetExtension() || apActor->GetExtension()->IsPlayer() || IsSoldier(apActor))
        return false;
    TESFaction* const pLaw = LawOf(apActor);
    if (cSworn == BattleSide::Find("orcs") && pLaw && pLaw->formID == 0x28713) // CrimeFactionOrcs: the strongholds are theirs
        return true;
    const size_t cPlace = PlaceAt(apActor->position);
    if (cPlace != BattleRoad::kTown && cPlace >= BattleRoad::kPlaces)
        return false;
    if ((cPlace == BattleRoad::kTown ? Covenant() : OwnerOf(m_battle, cPlace)) != cSworn)
        return false;
    return IsTheirGuard(apActor) || (SideInGame(apActor) == kOfNoSide && pLaw);
}

bool BattleService::TakesAsStray(uint32_t aFormId, bool aIsBareHanded) noexcept
{
    // Every blow counts for his side, but the kick that wasn't meant
    struct Counts
    {
        std::function<void()> Do;
        ~Counts()
        {
            if (Do)
                Do();
        }
    } counts{[&] {
        if (m_transport.IsOnline())
            CountBlow(Cast<Actor>(TESForm::GetById(aFormId)));
    }};
    static Clock::time_point s_bumpedAt{};
    if (m_isOn || !m_transport.IsOnline())
        return false;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    Actor* pHit = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pHit || pHit->IsDead() || !pHit->GetExtension() || pHit->GetExtension()->IsPlayer())
        return false;
    const auto cNow = Clock::now();
    // Their own townsfolk and guards take no blow of theirs amiss
    if (IsOwnPeople(pHit) && !m_world.ctx().at<NpcTalkService>().IsFistfight(aFormId))
    {
        counts.Do = nullptr;
        Stray& own = m_strays[aFormId];
        if (cNow >= own.Until)
        {
            const auto cOwed = m_owed.find(LawOf(pHit));
            own.Owed = cOwed == m_owed.end() ? 0 : cOwed->second;
        }
        own.Since = cNow;
        own.Until = cNow + kStrayForgiven;
        m_quarrels.erase(aFormId);
        spdlog::info("Battle: {:X} is one of this player's own people and lets the blow go", aFormId);
        return true;
    }
    // One of their own side, or of their own platoon: that was meant for somebody else, as long as it isn't a beating
    const uint8_t cWhose = SideOfAny(pHit), cOurs = m_world.ctx().at<TerritoryService>().GetSworn();
    const auto cParty = m_party.find(aFormId);
    const bool cIsMine = cParty != m_party.end() && cParty->second == SaidName(pMe);
    if (cIsMine || (cOurs != kOfNoSide && cWhose == cOurs))
    {
        counts.Do();
        counts.Do = nullptr;
        if (cIsMine || !IsFoe(cWhose, pMe))
        {
            Stray& own = m_strays[aFormId];
            const bool cIsFirst = own.Since == Clock::time_point{} || cNow - own.Since > kBumpedAgain;
            if (cIsFirst)
                own = {0, cNow, {}, 0};
            if (cNow >= own.Until)
            {
                const auto cOwed = m_owed.find(LawOf(pHit));
                own.Owed = cOwed == m_owed.end() ? 0 : cOwed->second;
            }
            ++own.Blows;
            own.Until = cNow + kStrayForgiven;
            own.IsBump = cIsFirst && !m_wasFighting && m_quarrels.empty();
            m_quarrels.erase(aFormId);
            spdlog::info("Battle: {:X} is of this player's own {} and lets blow {} go, {} owed before", aFormId, cIsMine ? "platoon" : "side", own.Blows, own.Owed);
            return true;
        }
    }
    if (const auto it = m_quarrels.find(aFormId); it != m_quarrels.end())
    {
        it->second.SeenAt = cNow;
        return false;
    }
    const bool cIsAttacked = std::any_of(m_quarrels.begin(), m_quarrels.end(), [&](const auto& acOne) { return acOne.second.Began && !acOne.second.IsLaw && cNow - acOne.second.SeenAt < kFightLasts; });
    // By now the blow itself has put them into a fight, so what counts is how it was before
    const auto cWas = m_before.find(aFormId);
    const Before cBefore = cWas == m_before.end() ? Before{} : cWas->second;
    const bool cHadNoPart = !cBefore.IsAfterMe;
    const bool cHasLaw = IsSoldier(pHit) || LawOf(pHit);
    const auto cForgive = [&](Stray& aStray) {
        const auto cOwed = m_owed.find(LawOf(pHit));
        aStray.Owed = cOwed == m_owed.end() ? 0 : cOwed->second;
        aStray.Until = cNow + kStrayForgiven;
    };
    Stray& stray = m_strays[aFormId];
    // In the middle of a fight with others, somebody who had no part in it
    if (cIsAttacked && cHadNoPart && cHasLaw)
    {
        if (cNow - stray.Since > kStrayFor)
            stray = {0, cNow, {}, 0};
        if (++stray.Blows <= kStrayBlows)
        {
            if (stray.Blows == 1)
                cForgive(stray);
            stray.Until = cNow + kStrayForgiven;
            spdlog::info("Battle: a blow of this player on {:X} went astray, {} owed before", aFormId, stray.Owed);
            return true;
        }
    }
    // A kick that wasn't meant, while nobody fights: once a minute they let it go
    else if (aIsBareHanded && cHasLaw && !m_wasFighting && !cBefore.IsFighting && !cBefore.IsEnemy && m_quarrels.empty() && cNow - stray.Since > kBumpedAgain &&
             !IsFoe(SideOfAny(pHit), pMe) && (cNow - s_bumpedAt < 1s || cNow - s_bumpedAt > 10s)) // one sweep can touch two, but the next one after that was meant
    {
        counts.Do = nullptr;
        if (cNow - s_bumpedAt > 1s)
            s_bumpedAt = cNow;
        stray = {1, cNow, {}, 0};
        cForgive(stray);
        stray.IsBump = true;
        spdlog::info("Battle: this player bumped into {:X}, {} owed before", aFormId, stray.Owed);
        return true;
    }
    stray.Until = {};
    Quarrel& quarrel = m_quarrels[aFormId];
    // Somebody who's an enemy anyway doesn't have to swing first
    quarrel.Began = cBefore.IsEnemy || cBefore.IsAfterMe;
    quarrel.SeenAt = cNow;
    quarrel.Whom = 0x14;
    return false;
}

void BattleService::UpdateHelp(Clock::time_point aNow) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    // Their own people never stay after them, whatever set them off
    if (m_transport.IsOnline() && pMe && pMe->parentCell && !pMe->IsDead() && !SharedCharacter::IsLoadingScreenUp())
    {
        auto& calm = m_world.ctx().at<NpcTalkService>();
        ForEachNear([&](Actor* apActor) {
            if (apActor == pMe || apActor->IsDead() || !apActor->IsInCombat() || apActor->GetCombatTarget() != pMe || !IsOwnPeople(apActor) || calm.IsFistfight(apActor->formID))
                return;
            const auto cOwed = m_owed.find(LawOf(apActor));
            calm.ForgiveStray(apActor, cOwed == m_owed.end() ? 0 : cOwed->second, false);
            m_quarrels.erase(apActor->formID);
        });
    }
    if (m_isOn || !m_transport.IsOnline() || !pMe || !pMe->parentCell || pMe->IsDead() || SharedCharacter::IsLoadingScreenUp())
    {
        m_quarrels.clear();
        m_strays.clear();
        m_owed.clear();
        m_called.clear();
        return;
    }
    auto& talk = m_world.ctx().at<NpcTalkService>();
    // Not while a blow is being forgiven: until then they are angry because of it
    if (std::none_of(m_strays.begin(), m_strays.end(), [&](const auto& acOne) { return aNow < acOne.second.Until; }))
    {
        m_before.clear();
        m_wasFighting = pMe->IsInCombat();
        ForEachNear([&](Actor* apActor) {
            if (apActor == pMe || apActor->IsDead() || Flat(apActor->position, pMe->position) > 1500.f)
                return;
            const bool cFights = apActor->IsInCombat();
            m_before[apActor->formID] = {cFights, cFights && apActor->GetCombatTarget() == pMe, Ask<int32_t, Actor, Actor*>("Actor", "GetFactionReaction", 0, apActor, pMe) == 1};
        });
    }
    const auto cIsPlayer = [](Actor* apActor) { return apActor->GetExtension() && apActor->GetExtension()->IsPlayer(); };
    ForEachNear([&](Actor* apActor) {
        if (apActor->IsDead() || !apActor->GetExtension() || cIsPlayer(apActor))
            return;
        Actor* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
        // A friend's enemies are often run by this game
        if (!pTarget || !(pTarget == pMe || (cIsPlayer(pTarget) && !apActor->GetExtension()->IsRemote())) || Flat(apActor->position, pTarget->position) > kSeesFight)
            return;
        if (IsOwnPeople(apActor))
            return;
        const auto [it, isNew] = m_quarrels.try_emplace(apActor->formID);
        Quarrel& quarrel = it->second;
        quarrel.SeenAt = aNow;
        if (!quarrel.IsKnown || pTarget == pMe)
            quarrel.Whom = pTarget->formID;
        if (isNew)
            quarrel.Began = true;
        if (!quarrel.IsKnown)
        {
            quarrel.IsKnown = true;
            const size_t cPlace = PlaceAt(apActor->position);
            quarrel.Side = SideOfAny(apActor);
            if (isNew && quarrel.Side != kOfNoSide)
                quarrel.Began = std::none_of(m_quarrels.begin(), m_quarrels.end(), [&](const auto& acOne) { return acOne.first != apActor->formID && !acOne.second.Began && acOne.second.Side == quarrel.Side; });
            const bool cIsCitizen = quarrel.Side == kOfNoSide && LawOf(apActor);
            quarrel.IsLaw = cIsCitizen || IsTheirGuard(apActor) || (quarrel.Side != kOfNoSide && cPlace < BattleRoad::kPlaces && quarrel.Side == (cPlace == BattleRoad::kTown ? Covenant() : OwnerOf(m_battle, cPlace)));
            quarrel.IsOurs = IsTheDragonborn(apActor) || talk.IsFistfight(apActor->formID) || Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, apActor);
        }
    });
    std::erase_if(m_quarrels, [&](const auto& acOne) { return aNow - acOne.second.SeenAt > kFightLasts; });
    const uint8_t cSworn = m_world.ctx().at<TerritoryService>().GetSworn();
    const auto cNumberOf = [&](uint32_t aFormId) -> std::optional<uint32_t> {
        for (const auto entity : m_world.view<FormIdComponent>())
        {
            if (m_world.get<FormIdComponent>(entity).Id != aFormId)
                continue;
            if (const auto* pLocal = m_world.try_get<LocalComponent>(entity))
                return pLocal->Id;
            if (const auto* pRemote = m_world.try_get<RemoteComponent>(entity))
                return pRemote->Id;
        }
        return std::nullopt;
    };
    for (auto& [formId, quarrel] : m_quarrels)
    {
        Actor* pFoe = Cast<Actor>(TESForm::GetById(formId));
        if (!pFoe || pFoe->IsDead())
            continue;
        if (!quarrel.IsKnown) // struck, and hasn't answered yet
            quarrel.Side = SideOfAny(pFoe);
        const bool cIsLaw = quarrel.IsLaw || (!quarrel.IsKnown && IsTheirGuard(pFoe));
        if (aNow < quarrel.NextCry || cIsLaw || quarrel.IsOurs || (!quarrel.Began && (cSworn == kOfNoSide || quarrel.Side == kOfNoSide)) || ShackleService::IsBound(formId))
            continue;
        quarrel.NextCry = aNow + kCriesAgain;
        const auto cFoe = cNumberOf(formId), cWhom = cNumberOf(quarrel.Whom);
        if (!cFoe || !cWhom)
            continue;
        SendChatMessageRequest request{};
        request.MessageType = ChatMessageType::kGlobalChat; // "!war" is for the server, nobody reads it in the chat
        request.ChatMessage = fmt::format("!war aid {} {} {} {}", *cFoe, quarrel.Began ? 1 : 0, quarrel.Side, *cWhom).c_str();
        m_transport.Send(request);
    }

    // What this player owed before anything went astray
    const bool cIsForgiving = std::any_of(m_strays.begin(), m_strays.end(), [&](const auto& acOne) { return aNow < acOne.second.Until; });
    if (!cIsForgiving && aNow >= m_nextOwed)
    {
        m_nextOwed = aNow + 1s;
        m_owed.clear();
        ForEachNear([&](Actor* apActor) {
            if (apActor->IsDead() || Flat(apActor->position, pMe->position) > kHearsFight || cIsPlayer(apActor))
                return;
            if (TESFaction* pLaw = LawOf(apActor); pLaw && !m_owed.count(pLaw))
                m_owed.emplace(pLaw, OwedTo(pLaw));
        });
    }
    for (auto& [formId, stray] : m_strays)
    {
        Actor* pHit = aNow < stray.Until ? Cast<Actor>(TESForm::GetById(formId)) : nullptr;
        if (!pHit || pHit->IsDead())
            continue;
        talk.ForgiveStray(pHit, stray.Owed, std::exchange(stray.IsBump, false));
        ForEachNear([&](Actor* apActor) {
            if (!apActor->IsDead() && apActor->IsInCombat() && apActor->GetCombatTarget() == pHit && Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, apActor))
                apActor->StopCombat();
        });
        m_quarrels.erase(formId);
    }
    std::erase_if(m_strays, [&](const auto& acOne) { return aNow - acOne.second.Since > kBumpedAgain; });

    // Whoever is close and has nobody to fight yet. The others stay at their posts
    const auto cCalledBefore = std::exchange(m_called, {});
    for (const auto& [pFoe, side] : m_helped)
    {
        std::vector<std::pair<float, Actor*>> men;
        size_t busy = 0;
        ForEachNear([&](Actor* apActor) {
            const float cAway = Flat(apActor->position, pFoe->position);
            if (apActor == pFoe || apActor->IsDead() || cIsPlayer(apActor) || cAway > kHearsFight || ShackleService::IsBound(apActor->formID))
                return;
            const bool cIsSoldier = IsSoldier(apActor);
            if ((!cIsSoldier && !IsTheirGuard(apActor)) || SideOfAny(apActor) != side)
                return;
            if (apActor->IsInCombat())
                busy += apActor->GetCombatTarget() == pFoe;
            else
                men.emplace_back(cAway, apActor);
        });
        const size_t cWanted = std::min(men.size(), kMostHelpers - std::min(kMostHelpers, busy));
        std::partial_sort(men.begin(), men.begin() + static_cast<std::ptrdiff_t>(cWanted), men.end());
        for (size_t i = 0; i < cWanted; ++i)
        {
            Actor* pActor = men[i].second;
            const bool cIsSent = IsSoldier(pActor) && AreMarching(); // UpdateFighters does it, with their ways and their idling
            m_called.insert({pFoe->formID, pActor->formID});
            if (!pActor->GetExtension() || pActor->GetExtension()->IsRemote() || m_orders.count(pActor->formID))
                continue;
            if (!cCalledBefore.count({pFoe->formID, pActor->formID}))
                spdlog::info("Battle: {:X} helps against {:X}, {:.0f} away", pActor->formID, pFoe->formID, men[i].first);
            if (!cIsSent)
                pActor->StartCombat(pFoe);
        }
    }
}
