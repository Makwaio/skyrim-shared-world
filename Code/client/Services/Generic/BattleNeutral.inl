// Part of BattleService.cpp. A soldier only cares about a player who serves an enemy of his side, or who has struck his people and meant it.
// Nobody else is anybody's enemy, not on the road and not in the middle of a battle (30/12/2026 22:46)

namespace
{
constexpr auto kHeldAgainst = 45s, kToldAgain = 5s;
constexpr int kTriesLettingBe = 8;

bool IsAPlayer(Actor* apActor) noexcept
{
    return apActor && (apActor == PlayerCharacter::Get() || (apActor->GetExtension() && apActor->GetExtension()->IsPlayer()));
}
} // namespace

// From the words of this player, see NpcTalkService::FindListener
void HeardSorry() noexcept
{
    s_saidSorry = Clock::now();
}

// A guest of that side or of a friend of it (BattleGuest.inl on the server)
bool BattleService::IsGuestOf(uint8_t aSide, const Actor* apPlayer) const noexcept
{
    const auto it = apPlayer ? m_guests.find(apPlayer->formID) : m_guests.end();
    return it != m_guests.end() && aSide < BattleSide::All().size() && RelationOf(aSide, it->second) == kAlly;
}

bool BattleService::IsFoe(uint8_t aSide, const Actor* apPlayer) const noexcept
{
    if (!apPlayer || aSide >= BattleSide::All().size() || IsGuestOf(aSide, apPlayer))
        return false;
    if (const auto it = m_against.find({apPlayer->formID, aSide}); it != m_against.end() && Clock::now() < it->second)
        return true;
    if (std::any_of(m_hunted.begin(), m_hunted.end(), [&](const auto& acOne) { return acOne.first == apPlayer && acOne.second == aSide; }))
        return true; // found out at a checkpoint
    return m_isOn && ServesEnemyOf(aSide, apPlayer); // outside of a battle the server says when they see a threat in somebody: it comes as a hunt
}

std::vector<BattleService::Minds> BattleService::WhoMinds(Actor* apMe, const std::map<uint8_t, int>& acWears, int aLeast, float aReach) noexcept
{
    std::vector<Minds> men;
    if (m_isOn) // in a battle everybody has other worries
        return men;
    std::vector<std::pair<uint8_t, uint8_t>> clothes; // whose, and what the list says
    for (const auto& [cloth, covers] : acWears)
    {
        const uint8_t cWhose = cloth < 0x80 ? cloth : OwnerOf(m_battle, cloth & 0x7F);
        if (covers >= aLeast && cWhose < BattleSide::All().size())
            clothes.emplace_back(cWhose, cloth);
    }
    if (clothes.empty())
        return men;
    const auto cServes = m_serves.find(apMe->formID);
    auto* pPrisoners = Find<TESFaction>(kPrisoners);
    ForEachNear([&](Actor* apActor) {
        if (apActor->IsDead() || !apActor->GetNiNode() || !apActor->GetExtension() || apActor->GetExtension()->IsPlayer() || Flat(apActor->position, apMe->position) > aReach || std::abs(apActor->position.z - apMe->position.z) > 700.f ||
            m_party.count(apActor->formID) || m_captives.count(apActor->formID) || ShackleService::IsBound(apActor->formID) || NpcTalkService::FolkNumber(apActor->formID) >= 0 || IsTheDragonborn(apActor))
            return;
        const uint8_t cSide = SideOfAny(apActor);
        if (cSide >= BattleSide::All().size() || IsGuestOf(cSide, apMe) || (cServes != m_serves.end() && RelationOf(cSide, cServes->second) == kAlly))
            return;
        for (const auto& [whose, cloth] : clothes)
        {
            if (whose == cSide || RelationOf(cSide, whose) != kEnemy)
                continue;
            if (!pPrisoners || !Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pPrisoners))
                men.push_back({apActor, cSide, whose, cloth});
            break;
        }
    });
    std::sort(men.begin(), men.end(), [&](const Minds& acOne, const Minds& acOther) { return Flat(acOne.pMan->position, apMe->position) < Flat(acOther.pMan->position, apMe->position); });
    return men;
}

bool BattleService::ServesEnemyOf(uint8_t aSide, const Actor* apPlayer) const noexcept
{
    const auto it = m_serves.find(apPlayer->formID);
    return aSide < BattleSide::All().size() && it != m_serves.end() && RelationOf(aSide, it->second) == kEnemy;
}

bool BattleService::IsFoeOf(const Actor* apSoldier, const Actor* apPlayer) const noexcept
{
    const auto it = m_roles.find(apSoldier->formID);
    if (it == m_roles.end())
        return false;
    if (const auto cParty = m_party.find(apSoldier->formID); cParty != m_party.end() && cParty->second == SaidName(apPlayer))
        return false; // their own man
    if (IsGuestOf(it->second.Side, apPlayer))
        return false; // marching with them
    if (IsFoe(it->second.Side, apPlayer))
        return true;
    if (!m_isOn)
        return false;
    // Those who fight side by side have the same enemies, and whoever serves the others is one of them
    const uint8_t cHolds = OwnerOf(m_battle, m_battle.City), cHis = it->second.Side;
    const auto cServes = m_serves.find(apPlayer->formID);
    // Guards of a city next door are here too and belong to neither end of this battle. Men of the player's own side are never enemies through it
    if (cServes != m_serves.end() && cServes->second == cHis)
        return false;
    const bool cAttacks = cHis != cHolds && (cHis == m_battle.Side || (it->second.Is == Role::kDefender) == m_battle.AreWeAttacking);
    const uint8_t cOwn = cAttacks ? m_battle.Side : cHolds, cOther = cAttacks ? cHolds : m_battle.Side;
    return IsFoe(cOwn, apPlayer) || (cServes != m_serves.end() && cServes->second == cOther && cOther != cOwn);
}

// This player has struck somebody. One or two blows in the middle of a fight can be meant for another
void BattleService::CountBlow(Actor* apHit) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const uint8_t cSide = apHit && pMe ? SideOfAny(apHit) : kOfNoSide;
    if (cSide >= BattleSide::All().size())
        return;
    if (m_world.ctx().at<NpcTalkService>().IsFistfight(apHit->formID))
        return; // the two agreed on it
    const auto cNow = Clock::now();
    m_rivalBlows[apHit->formID] = cNow;
    bool isMeant = false;
    const auto cParty = m_party.find(apHit->formID);
    const bool cIsWithUs = cSide == m_world.ctx().at<TerritoryService>().GetSworn() || (cParty != m_party.end() && cParty->second == SaidName(pMe));
    if (cIsWithUs && !IsFoe(cSide, pMe))
    {
        Beaten& beaten = s_ownBeaten[apHit->formID];
        if (cNow - beaten.Last > 12s)
            beaten = {};
        beaten.Last = cNow;
        bool isEnemyNear = m_isOn;
        ForEachNear([&](Actor* apActor) {
            if (isEnemyNear || apActor == pMe || apActor == apHit || apActor->IsDead() || !apActor->IsInCombat() || Flat(apActor->position, pMe->position) > 4000.f || SideOfAny(apActor) == cSide)
                return;
            const Actor* pTarget = apActor->GetCombatTarget();
            const auto it = pTarget ? m_roles.find(pTarget->formID) : m_roles.end();
            isEnemyNear = pTarget == pMe || (it != m_roles.end() && it->second.Side == cSide);
        });
        if (isEnemyNear)
            beaten.Count = 0;
        else if (++beaten.Count >= (apHit->IsDead() ? 3 : 8))
            isMeant = true;
        if (!isMeant)
            return;
    }
    Blows& blows = m_blows[cSide];
    if (cNow - blows.Since > kStrayFor)
        blows.Count = 0, blows.Since = cNow;
    ++blows.Count;
    // A fight with others, that is: if only this side's men are after this player, no blow at them goes astray
    bool isAFight = m_isOn || (apHit->IsInCombat() && apHit->GetCombatTarget() && apHit->GetCombatTarget() != pMe);
    if (!isAFight && pMe->IsInCombat())
        ForEachNear([&](Actor* apActor) { isAFight = isAFight || (apActor != apHit && !apActor->IsDead() && apActor->IsInCombat() && apActor->GetCombatTarget() == pMe && SideOfAny(apActor) != cSide); });
    const bool cIsAFight = isAFight && !isMeant;
    if (!isMeant && !cIsAFight && blows.Count == 1 && pMe->IsInCombat() && !apHit->IsDead() && !IsFoe(cSide, pMe))
        return; // the weapon is still out from something else: the first one can be a mistake
    if (cIsAFight && blows.Count <= kStrayBlows && !apHit->IsDead() && !IsFoe(cSide, pMe))
        return;
    const bool cIsNew = !IsFoe(cSide, pMe);
    m_against[{pMe->formID, cSide}] = cNow + kHeldAgainst;
    s_struckAt[cSide] = cNow;
    s_beatenAt.erase(pMe->formID); // begins again
    if (cIsNew)
        spdlog::info("Battle: this player strikes the men of {} and means it", Side(cSide).cpName);
    if (cNow < blows.NextWord)
        return;
    blows.NextWord = cNow + kToldAgain;
    SendChatMessageRequest request{};
    request.MessageType = ChatMessageType::kGlobalChat; // "!war" is for the server, nobody reads it in the chat
    request.ChatMessage = fmt::format("!war struck {}", cSide).c_str();
    m_transport.Send(request);
}

void BattleService::UpdateNeutral(Clock::time_point aNow) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    m_areFoes = false;
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell || SharedCharacter::IsLoadingScreenUp())
    {
        m_letBe.clear();
        return;
    }
    // Their own side has had enough of it as soon as the weapon is away or they said sorry
    const uint8_t cOurs = m_world.ctx().at<TerritoryService>().GetSworn();
    if (const auto it = m_against.find({pMe->formID, cOurs}); cOurs != kOfNoSide && it != m_against.end() && (!pMe->actorState.IsWeaponDrawn() || aNow - s_saidSorry < 3s))
    {
        spdlog::info("Battle: the men of {} let it go, {}", Side(cOurs).cpName, pMe->actorState.IsWeaponDrawn() ? "this player said sorry" : "the weapon is away");
        m_against.erase(it);
        s_ownBeaten.clear();
        auto& talk = m_world.ctx().at<NpcTalkService>();
        ForEachNear([&](Actor* apActor) {
            if (apActor != pMe && !apActor->IsDead() && apActor->IsInCombat() && apActor->GetCombatTarget() == pMe && SideOfAny(apActor) == cOurs)
                talk.ForgiveStray(apActor, OwedTo(LawOf(apActor)), false);
        });
    }
    // The own platoon never goes for its player
    const std::string cMyName = SaidName(pMe);
    const auto cIsMyMan = [&](const Actor* apActor) { const auto it = m_party.find(apActor->formID); return it != m_party.end() && it->second == cMyName; };
    ForEachNear([&](Actor* apActor) {
        if (apActor != pMe && !apActor->IsDead() && apActor->IsInCombat() && apActor->GetCombatTarget() == pMe && cIsMyMan(apActor))
        {
            apActor->StopCombat();
            spdlog::info("Battle: {:X} is of this player's platoon and stops", apActor->formID);
        }
    });
    if (pMe->IsDead())
    {
        std::erase_if(m_against, [&](const auto& acOne) { return acOne.first.first == pMe->formID; });
        s_beatenAt[pMe->formID] = aNow;
    }
    // As long as they fight it isn't over, also when the last blow was a while ago
    for (auto& [key, until] : m_against)
    {
        const uint8_t cWhose = key.second;
        const auto cStruck = s_struckAt.find(cWhose);
        if (key.first != pMe->formID || until > aNow + 10s || cStruck == s_struckAt.end() || aNow - cStruck->second > 3min)
            continue;
        bool isFighting = false;
        ForEachNear([&](Actor* apActor) {
            const auto it = isFighting ? m_roles.end() : m_roles.find(apActor->formID);
            isFighting = isFighting || (it != m_roles.end() && it->second.Side == cWhose && !apActor->IsDead() && apActor->IsInCombat() && apActor->GetCombatTarget() == pMe && Flat(apActor->position, pMe->position) < 1500.f);
        });
        if (isFighting)
            until = aNow + 12s;
    }
    std::erase_if(m_against, [&](const auto& acOne) { return aNow >= acOne.second; });
    ForEachNear([&](Actor* apActor) {
        if (apActor->IsDead() || !apActor->GetExtension() || apActor->GetExtension()->IsPlayer())
            return;
        if (const auto it = m_roles.find(apActor->formID); it != m_roles.end())
        {
            m_areFoes = m_areFoes || (it->second.Is == Role::kRaider && IsFoeOf(apActor, pMe));
            return;
        }
        // Those the game itself sends along the roads, with the look of a side. Bandits, vampires and the Forsworn in their camps stay as they are
        if (apActor->formID < 0xFF000000 || apActor->GetExtension()->IsRemote() || !apActor->IsInCombat())
            return;
        Actor* pTarget = apActor->GetCombatTarget();
        if (!IsAPlayer(pTarget))
            return;
        const uint8_t cSide = IsSoldier(apActor) ? kOfNoSide : SideInGame(apActor);
        if ((cSide != BattleSide::Find("thalmor") && cSide != BattleSide::Find("imperials") && cSide != BattleSide::Find("stormcloaks")) || IsFoe(cSide, pTarget))
            return;
        if (apActor->GetActorValue(ActorValueInfo::kHealth) < apActor->GetActorPermanentValue(ActorValueInfo::kHealth) * 0.98f)
            return; // somebody has struck them
        LetBe& one = m_letBe[apActor->formID];
        if (one.Times >= kTriesLettingBe || aNow < one.Next)
            return;
        if (!one.Times++)
            spdlog::info("Battle: {:X} of {} has nothing against {:X} and lets them be", apActor->formID, Side(cSide).cpName, pTarget->formID);
        one.Next = aNow + 1s;
        Soothe(apActor, 0.f);
        apActor->StopCombat();
    });
    if (m_letBe.size() > 200)
        m_letBe.clear();

    // The guards of a place go for whoever their side hunts there, the soldiers do it in UpdateFighters
    static Clock::time_point s_nextLook{};
    static std::map<uint32_t, uint32_t> s_guardsOut; // guard, player
    if (aNow < s_nextLook)
        return;
    s_nextLook = aNow + 1s;
    std::vector<std::pair<Actor*, Actor*>> go;
    std::vector<Actor*> back;
    ForEachNear([&](Actor* apActor) {
        if (apActor->IsDead() || !apActor->GetExtension() || apActor->GetExtension()->IsPlayer() || apActor->GetExtension()->IsRemote() || IsSoldier(apActor) || !IsTheirGuard(apActor) || m_captives.count(apActor->formID) || m_orders.count(apActor->formID))
            return;
        const uint8_t cSide = m_hunted.empty() ? kOfNoSide : SideOfAny(apActor);
        Actor* pPrey = nullptr;
        for (const auto& one : m_hunted)
        {
            Actor* pWho = one.first;
            if (cSide != kOfNoSide && one.second == cSide && pWho && !IsGuestOf(cSide, pWho) && !pWho->IsDead() && std::find(m_helped.begin(), m_helped.end(), one) == m_helped.end() && !ShackleService::IsBound(pWho->formID) &&
                pWho->GetWorldSpace() == apActor->GetWorldSpace() && Flat(pWho->position, apActor->position) < 2000.f && std::abs(pWho->position.z - apActor->position.z) < 600.f &&
                (!pPrey || Flat(pWho->position, apActor->position) < Flat(pPrey->position, apActor->position)))
                pPrey = pWho;
        }
        const auto cOut = s_guardsOut.find(apActor->formID);
        if (pPrey && !apActor->IsInCombat())
            go.emplace_back(apActor, pPrey);
        else if (!pPrey && cOut != s_guardsOut.end())
        {
            const Actor* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
            const bool cIsStillFoe = std::any_of(m_hunted.begin(), m_hunted.end(), [&](const auto& acOne) { return acOne.second == cSide && acOne.first == pTarget; });
            if (cIsStillFoe)
                return;
            if (pTarget && pTarget->formID == cOut->second && !IsFoe(SideOfAny(apActor), pTarget))
                back.push_back(apActor);
            s_guardsOut.erase(cOut);
        }
    });
    for (const auto& [pGuard, pPrey] : go)
    {
        if (s_guardsOut.emplace(pGuard->formID, pPrey->formID).second)
            spdlog::info("Battle: the guard {:X} goes for {:X}, {:.0f} away", pGuard->formID, pPrey->formID, Flat(pPrey->position, pGuard->position));
        pGuard->StartCombat(pPrey);
    }
    for (Actor* pGuard : back)
    {
        pGuard->StopCombat();
        spdlog::info("Battle: the guard {:X} lets it be", pGuard->formID);
    }
}

std::vector<CompassService::Mark> BattleService::ListForCompass() noexcept
{
    std::vector<CompassService::Mark> marks;
    PlayerCharacter* const pMe = PlayerCharacter::Get();
    if (!pMe || !pMe->parentCell)
        return marks;
    const std::string cMyName = SaidName(pMe);
    ForEachNear([&](Actor* apActor) {
        if (apActor->IsDead())
            return;
        if (IsAPlayer(apActor))
        {
            marks.push_back({apActor->formID, CompassService::Is::kPlayer, kOfNoSide, apActor->position});
            return;
        }
        if (!IsSoldier(apActor) || m_captives.count(apActor->formID))
            return;
        const auto cKnown = m_roles.find(apActor->formID);
        const uint8_t cSide = cKnown == m_roles.end() ? kOfNoSide : cKnown->second.Side;
        const auto cParty = m_party.find(apActor->formID);
        if (cParty != m_party.end() && cParty->second == cMyName)
            marks.push_back({apActor->formID, CompassService::Is::kMine, cSide, apActor->position});
        else if (cSide < BattleSide::All().size() && (IsFoeOf(apActor, pMe) || ServesEnemyOf(cSide, pMe) || (apActor->IsInCombat() && apActor->GetCombatTarget() == pMe)))
            marks.push_back({apActor->formID, CompassService::Is::kFoe, cSide, apActor->position});
    });
    return marks;
}
