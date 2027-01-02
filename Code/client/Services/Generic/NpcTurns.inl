// A fight with room in it, for every fight in the game (1/1/2027). Nobody stands inside anybody else: bodies that are too close are
// pushed apart, the way a hard blow pushes somebody, which walls stop (the test of 50 against 50 showed that the game's own "keep this
// far away" does nothing once they're fighting). And everybody fights: whoever has no enemy is given one they can get at, and one who is
// the ninth on somebody, or held up, takes another. The rules: encoding/Structs/MeleeTurns.h. Each game moves only the NPCs it runs.
// Nothing of this touches damage, health or how anybody swings

namespace
{
constexpr auto kApartAgain = std::chrono::milliseconds(100);
constexpr auto kTargetsAgain = std::chrono::milliseconds(500);
constexpr auto kSwitchesAgain = std::chrono::seconds(10); // the same one isn't sent back and forth
constexpr auto kEngagesAgain = std::chrono::seconds(3);   // one who was given an enemy and has none again
constexpr auto kLeavesAgain = std::chrono::seconds(2);    // one too many on somebody, whom the game turned to him again
constexpr auto kHeldUp = std::chrono::milliseconds(2500); // not a step closer in this time
constexpr float kPushLasts = 0.09f;                       // seconds, over before the next one
constexpr uint32_t kIsDragon = 0x35D59;                   // keyword ActorTypeDragon
constexpr float kReaches = 260.f;                         // of somebody another game runs: this close and facing somebody, they're on them
constexpr uint32_t kIsHeldStill = 9;                      // the life state SetDontMove makes

bool IsDragonKind(const Actor* apActor) noexcept
{
    static const void* s_pAddress = FindNative({"Form", "ObjectReference", "Actor"}, "HasKeyword");
    static const PapyrusFunction<bool, TESForm, TESForm*> s_hasKeyword(s_pAddress);
    TESForm* pKeyword = TESForm::GetById(kIsDragon);
    return s_pAddress && pKeyword && s_hasKeyword(apActor, pKeyword);
}

// With a blade, a club or bare teeth: not bows, crossbows, staffs or spells
bool FightsClose(Actor* apActor) noexcept
{
    const int32_t cRight = Native<int32_t, int32_t>("GetEquippedItemType", 0, apActor, 1);
    return cRight <= 6 && (cRight != 0 || Native<int32_t, int32_t>("GetEquippedItemType", 0, apActor, 0) != 9);
}

// Asked of the game once in a while, not ten times a second for a hundred people
struct WhatKind
{
    std::chrono::steady_clock::time_point At{};
    bool IsClose{}, IsDragon{};
};
const WhatKind& KindOf(Actor* apActor) noexcept
{
    static std::map<uint32_t, WhatKind> s_kinds;
    if (s_kinds.size() > 2000)
        s_kinds.clear();
    WhatKind& kind = s_kinds[apActor->formID];
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - kind.At > std::chrono::seconds(2))
        kind = {cNow, FightsClose(apActor), IsDragonKind(apActor)};
    return kind;
}

bool IsOnTheirFeet(Actor* apActor) noexcept
{
    return !apActor->IsDead() && !apActor->actorState.IsBleedingOut() && !apActor->actorState.IsKnockedDown() && !apActor->actorState.IsInFurniture();
}

void PushBody(Actor* apActor, float aX, float aY) noexcept
{
    using TPush = void(bhkCharacterController*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TPush, s_push, 78282);
    bhkCharacterController* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    if (!pController)
        return;
    NiPoint3 way{}; // it starts at this speed and dies away evenly
    way.x = 2.f * aX / kPushLasts;
    way.y = 2.f * aY / kPushLasts;
    s_push.Get()(pController, &way, kPushLasts);
}

// Only what's still our own hold is taken back. Death, bleeding out and the like write their own state over it, and writing "on their
// feet" onto a corpse leaves the game with a dead man it takes for living (suspected in the crashes of the locked gate fights, 1/1)
void LetStand(uint32_t aFormId) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (pActor && (pActor->actorState.flags1 & ActorState::kLifeState) >> 21 == kIsHeldStill)
        NativeVoid<bool>("SetDontMove", pActor, false);
}

// stand-still.txt next to the program with "off" in it: nobody is held, to tell whether holding is what crashes
bool IsHoldingOff() noexcept
{
    static bool s_isOff = false;
    static std::chrono::steady_clock::time_point s_next{};
    if (const auto cNow = std::chrono::steady_clock::now(); cNow >= s_next)
    {
        s_next = cNow + std::chrono::seconds(1);
        std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "stand-still.txt");
        std::string word;
        s_isOff = (file >> word) && word == "off";
    }
    return s_isOff;
}
} // namespace

bool NpcTalkService::IsStandingStill(uint32_t aFormId) const noexcept
{
    return m_held.count(aFormId) != 0;
}

void NpcTalkService::ReleaseStanding() noexcept
{
    for (const uint32_t cId : m_held)
        LetStand(cId);
    m_held.clear();
    m_stands.clear();
}

void NpcTalkService::TakeTurns() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextApart)
        return;
    m_nextApart = cNow + kApartAgain;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!(s_moreParts & NotifyNpcsAway::kMeleeTurns) || !pPlayer || !pPlayer->parentCell)
    {
        ReleaseStanding();
        return;
    }
    const BattleService& battle = World::Get().ctx().at<BattleService>();

    struct Here
    {
        Actor* pActor{};
        Actor* pTarget{};
        bool IsMine{}, IsPlayer{}, IsClose{}, IsInFight{};
        uint8_t Duty{};
        bool IsOnlyFoe{}; // somebody is out for them, that's all that's counted about them
    };
    std::map<uint32_t, Here> here;
    const auto cAdd = [&](Actor* apActor, bool aIsPlayer)
    {
        const auto* pExtension = apActor->GetExtension();
        if (!pExtension || !apActor->GetNiNode() || !IsOnTheirFeet(apActor))
            return;
        Here one{apActor};
        one.IsPlayer = aIsPlayer || pExtension->IsPlayer();
        one.IsMine = !one.IsPlayer && !pExtension->IsRemote();
        one.IsInFight = apActor->IsInCombat() || apActor->actorState.IsWeaponDrawn();
        one.Duty = one.IsPlayer ? uint8_t{0} : battle.FightDuty(apActor->formID);
        if (!one.IsPlayer && !one.IsInFight && one.Duty != 2)
            return;
        if (!one.IsPlayer)
        {
            const WhatKind& kind = KindOf(apActor);
            if (kind.IsDragon)
                return;
            one.IsClose = kind.IsClose;
        }
        if (one.IsMine && apActor->IsInCombat())
        {
            if (Actor* pTarget = apActor->GetCombatTarget(); pTarget && !pTarget->IsDead())
                one.pTarget = pTarget;
        }
        here.emplace(apActor->formID, one);
    };
    cAdd(pPlayer, true);
    ForEachNear([&](Actor* apActor) { cAdd(apActor, false); });
    // Whom they're out for counts too, weapon out or not, on their feet or not: only so many at one (test of 1/1 21:53: 15 at once on
    // somebody nobody counted)
    std::vector<Actor*> wanted;
    for (const auto& [_, one] : here)
    {
        if (one.pTarget && !here.count(one.pTarget->formID))
            wanted.push_back(one.pTarget);
    }
    for (Actor* pActor : wanted)
    {
        if (!pActor->GetNiNode())
            continue;
        Here one{pActor};
        one.IsOnlyFoe = true;
        here.emplace(pActor->formID, one);
    }

    std::map<std::pair<uint32_t, uint32_t>, bool> hostile; // asked once a turn for each two
    const auto cAreFoes = [&](uint32_t aOne, uint32_t aOther)
    {
        const auto cOne = here.find(aOne), cTwo = here.find(aOther);
        if (cOne == here.end() || cTwo == here.end())
            return false;
        const auto [it, isNew] = hostile.try_emplace(std::minmax(aOne, aOther), false);
        if (isNew)
            it->second = Native<bool, Actor*>("IsHostileToActor", false, cOne->second.pActor, cTwo->second.pActor);
        return it->second;
    };

    // Whoever can't get at anyone stands still, facing their enemy: the guards behind a wall
    std::set<uint32_t> held;
    std::map<uint32_t, MeleeTurns::Stand> stands;
    const double cSeconds = std::chrono::duration<double>(cNow.time_since_epoch()).count();
    const bool cNobodyHeld = IsHoldingOff();
    for (const auto& [id, one] : here)
    {
        Actor* pActor = one.pActor;
        if (cNobodyHeld || !one.IsMine || !one.IsClose || !pActor->IsInCombat() || IsSteered(id) || !battle.MayBeHeld(id) || (one.Duty != 2 && !Native<bool>("IsGuard", false, pActor)) ||
            ShackleService::IsBound(id) || Native<bool>("IsOnMount", false, pActor) || Native<bool>("IsPlayerTeammate", false, pActor))
            continue;
        MeleeTurns::Stand& stand = stands[id];
        if (const auto it = m_stands.find(id); it != m_stands.end())
            stand = it->second;
        bool isFoeClose = false;
        for (const auto& [other, them] : here)
        {
            const NiPoint3& cAt = them.pActor->position;
            if (other != id && std::abs(cAt.z - pActor->position.z) < 150.f && std::hypot(cAt.x - pActor->position.x, cAt.y - pActor->position.y) < MeleeTurns::kOutOfReach && cAreFoes(id, other))
            {
                isFoeClose = true;
                break;
            }
        }
        // Without an enemy for the moment: whoever stands goes on standing
        const float cAway = one.pTarget ? Distance(pActor, one.pTarget) : stand.IsStill ? stand.Away : MeleeTurns::kNobody;
        if (!MeleeTurns::IsHeld(stand, cSeconds, pActor->position.x, pActor->position.y, cAway, isFoeClose))
            continue;
        if (!m_held.count(id))
        {
            if ((pActor->actorState.flags1 & ActorState::kLifeState) >> 21 != 0)
                continue; // only the living and free: not somebody else holds, and not the dying or the downed
            NativeVoid<bool>("SetDontMove", pActor, true);
            m_held.insert(id);
            spdlog::info("Melee: {:X} can't get at anyone and stands", id);
        }
        held.insert(id);
        if (one.pTarget && pActor->actorState.GetAttackState() == 0)
        {
            const float cTurn = std::atan2(one.pTarget->position.x - pActor->position.x, one.pTarget->position.y - pActor->position.y);
            if (std::abs(std::remainder(cTurn - pActor->rotation.z, 6.2831853f)) > 0.3f)
                pActor->SetRotation(0.f, 0.f, cTurn);
        }
    }
    m_stands = std::move(stands);
    for (auto it = m_held.begin(); it != m_held.end();)
    {
        if (held.count(*it))
        {
            ++it;
            continue;
        }
        LetStand(*it);
        it = m_held.erase(it);
    }

    // Room
    std::vector<MeleeTurns::Body> bodies;
    bodies.reserve(here.size());
    for (const auto& [id, one] : here)
    {
        MeleeTurns::Body body{id, one.pActor->position.x, one.pActor->position.y, one.pActor->position.z};
        // Archers and mages stand where they stand: a push could take one off a wall
        body.IsMoved = one.IsMine && one.IsClose && !held.count(id);
        if (one.pTarget)
        {
            body.HasTarget = true;
            body.ToX = one.pTarget->position.x, body.ToY = one.pTarget->position.y;
            body.Target = one.pTarget->formID;
        }
        bodies.push_back(body);
    }
    for (const MeleeTurns::Push& push : MeleeTurns::Apart(bodies, [&](uint32_t aOne, uint32_t aOther) { return !cAreFoes(aOne, aOther); }))
    {
        Actor* pActor = here[push.Id].pActor;
        // Whoever is walked by a talk, is tied, sits on a cart or a horse is left where that puts them
        if (!IsSteered(push.Id) && !ShackleService::IsBound(push.Id) && !ShackleService::IsSeated(pActor) && !Native<bool>("IsOnMount", false, pActor))
            PushBody(pActor, push.X, push.Y);
    }

    // Who goes for whom
    if (cNow < m_nextTurns)
        return;
    m_nextTurns = cNow + kTargetsAgain;
    std::vector<MeleeTurns::Fighter> fighters;
    std::vector<MeleeTurns::Foe> foes;
    for (const auto& [id, one] : here)
    {
        Actor* pActor = one.pActor;
        foes.push_back({id, pActor->position.x, pActor->position.y, pActor->position.z});
        if (one.IsPlayer || one.IsOnlyFoe)
            continue;
        MeleeTurns::Fighter who{id, pActor->position.x, pActor->position.y, pActor->position.z};
        const auto cSent = m_switched.find(id);
        const auto cSince = cSent == m_switched.end() ? Clock::duration(std::chrono::hours(1)) : cNow - cSent->second;
        if (one.IsMine)
        {
            who.IsMine = !IsSteered(id) && !ShackleService::IsBound(id) && !Native<bool>("IsOnMount", false, pActor) && !held.count(id);
            who.Stays = battle.HoldsGround(id);
            who.MaySwitch = cSince > kSwitchesAgain;
            who.MayLeave = cSince > kLeavesAgain;
            if (one.pTarget && one.IsClose)
            {
                who.Target = one.pTarget->formID;
                const float cAway = Distance(pActor, one.pTarget);
                Progress& way = m_progress[id];
                if (way.Target != who.Target || cAway < way.Best - 30.f)
                    way = {who.Target, cAway, cNow};
                who.IsBlocked = cAway > MeleeTurns::kAtHim && cNow - way.Since > kHeldUp;
            }
            else if (!one.pTarget)
            {
                who.MayEngage = cSince > kEngagesAgain && (one.Duty == 2 || pActor->IsInCombat());
                // Sent a moment ago and the game hasn't got there yet: they count for that one, or the next six are sent to him too
                if (const auto it = m_sentTo.find(id); it != m_sentTo.end() && cSince <= kEngagesAgain)
                    who.Target = it->second;
            }
            else
                continue; // shoots at somebody
        }
        else if (one.IsClose)
        {
            // Run by another game: whom they're out for has to be guessed, it counts for how many are on somebody
            float least = kReaches;
            for (const auto& [other, them] : here)
            {
                const float cIs = Distance(pActor, them.pActor);
                if (other == id || cIs >= least)
                    continue;
                const float cTurned = std::remainder(std::atan2(them.pActor->position.x - pActor->position.x, them.pActor->position.y - pActor->position.y) - pActor->rotation.z, 6.2831853f);
                if (std::abs(cTurned) < 0.8f && cAreFoes(id, other))
                    least = cIs, who.Target = other;
            }
        }
        else
            continue;
        fighters.push_back(who);
    }
    // Nobody goes for somebody who is tied or has given up, or for a player who is sneaking past
    const auto cMayBeHad = [&](uint32_t, uint32_t aWhom)
    {
        const Here& foe = here[aWhom];
        return !foe.IsOnlyFoe && !ShackleService::IsBound(aWhom) && !BattleService::HasGivenUp(aWhom) && !(foe.IsPlayer && Native<bool>("IsSneaking", false, foe.pActor));
    };
    const auto cInSight = [&](uint32_t aWho, uint32_t aWhom) { return Native<bool, TESObjectREFR*>("HasLOS", false, here[aWho].pActor, static_cast<TESObjectREFR*>(here[aWhom].pActor)); };
    for (const MeleeTurns::Order& order : MeleeTurns::Targets(fighters, foes, cAreFoes, cMayBeHad, cInSight))
    {
        m_switched[order.Id] = cNow;
        m_sentTo[order.Id] = order.Target;
        m_progress.erase(order.Id);
        spdlog::info("Melee: {:X} goes for {:X}", order.Id, order.Target);
        here[order.Id].pActor->StartCombatEx(here[order.Target].pActor);
    }
    if (m_switched.size() > 300)
    {
        std::erase_if(m_switched, [&](const auto& acOne) { return cNow - acOne.second > kSwitchesAgain; });
        std::erase_if(m_sentTo, [&](const auto& acOne) { return !m_switched.count(acOne.first); });
    }
    if (m_progress.size() > 300)
        std::erase_if(m_progress, [&](const auto& acOne) { return cNow - acOne.second.Since > std::chrono::seconds(30); });
}
