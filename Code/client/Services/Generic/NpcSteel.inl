// Patrols and drawn weapons (30/12 22:45). Whoever isn't their enemy can walk through their land and nobody cares. With a weapon out, raised fists
// or a spell ready one of them says to put it away, twice, with ten seconds each. After that he keeps the player talking while another one goes behind and
// binds the hands. Then there's a last word, and the officer lets them go or takes them to jail. Each game does this for its own player, the server knows
// whose land and whose man it is and ties and unties, the helper has the words and the verdict (npcsteel.py). Included by NpcTalkService.cpp.
namespace
{
constexpr float kSteelSeen = 900.f, kSteelHelps = 2500.f, kSteelLeft = 1500.f, kSteelTrouble = 3500.f;
constexpr auto kSteelOut = 1500ms;
constexpr auto kSteelCalm = 12s, kSteelTime = 10s, kSteelRope = 40s, kSteelWord = 22s, kSteelTalks = 80s, kSteelLongest = 120s, kSteelAnswers = 8s;
std::set<uint32_t> s_steel;  // both of them, their round waits
std::chrono::steady_clock::time_point s_ropeSince{}, s_ropeAt{}; // since when the one behind is on the way, and when they last got on
NiPoint3 s_ropeSpot{};
uint32_t s_steelHears{};     // who waits for a last word

// 8 a staff, 9 a spell, 10 a shield, 11 a torch. A torch alone is light, and an axe for wood or a pickaxe is work
bool IsSteelOut(Actor* apMe) noexcept
{
    if (!apMe->actorState.IsWeaponDrawn())
        return false;
    bool hasTorch = false, hasTool = false;
    for (int32_t hand = 0; hand < 2; ++hand)
    {
        const auto cKind = Native<int32_t, int32_t>("GetEquippedItemType", 0, apMe, hand);
        const TESForm* pHeld = apMe->GetEquippedWeapon(hand);
        const bool cIsTool = pHeld && (pHeld->formID == 0x2F2F4 || pHeld->formID == 0xE3C16);
        if (cIsTool)
            hasTool = true;
        else if (cKind == 11)
            hasTorch = true;
        else if (cKind && cKind != 10)
            return true;
    }
    return !hasTorch && !hasTool; // nothing in either hand: raised fists
}
} // namespace

bool NpcTalkService::IsWithSteel(uint32_t aFormId) noexcept
{
    return s_steel.count(aFormId) != 0;
}

bool NpcTalkService::HearsLastWord(uint32_t aFormId) noexcept
{
    return aFormId && aFormId == s_steelHears;
}

// With E instead of the microphone or the keyboard
void NpcTalkService::OnLastWord(uint32_t aFormId) noexcept
{
    static constexpr const char* s_words[] = {"I'm sorry. It won't happen again.", "I meant no harm. I forgot that I had it in my hand.", "You're right, I should have put it away. I'm sorry."};
    static size_t s_next = 0;
    Actor* pFront = HearsLastWord(aFormId) ? GetNpc(aFormId) : nullptr;
    if (!pFront || Clock::now() - m_steel.LastWord < 3s)
        return;
    const char* cpWords = s_words[s_next++ % std::size(s_words)];
    if (Tell(pFront, cpWords, false))
        Utils::ShowHudMessage(cpWords);
}

void NpcTalkService::EndSteel(const char* acpWhy, std::chrono::seconds aQuiet) noexcept
{
    for (const uint32_t cId : {m_steel.Front, m_steel.Second})
    {
        Actor* pMan = cId ? GetNpc(cId) : nullptr;
        if (!pMan || !s_steel.count(cId) || !pMan->GetNiNode() || !pMan->GetExtension())
            continue;
        LookAt(pMan, nullptr);
        if (!pMan->GetExtension()->IsRemote())
            LetGo(pMan); // BattleService sends them back to their road
    }
    s_steel.clear();
    s_steelHears = 0;
    if (m_steel.Front)
        spdlog::info("Weapon out: {:X} and {:X} are done with this player, {}", m_steel.Front, m_steel.Second, acpWhy);
    m_nextSteel = Clock::now() + aQuiet;
    m_steel = {};
}

// What the helper decided, after the words for it
void NpcTalkService::OnSteel(Actor* apFront, const std::string& acWhat) noexcept
{
    if (apFront->formID != m_steel.Front)
        return;
    const auto cNow = Clock::now();
    if (acWhat == "warn" && m_steel.Now == Steel::kAsks)
    {
        s_steel = {m_steel.Front};
        if (m_steel.Second)
            s_steel.insert(m_steel.Second);
        m_steel.Now = Steel::kWarned;
        m_steel.Since = cNow;
    }
    else if (acWhat == "free" && m_steel.Now == Steel::kBound)
    {
        s_steelHears = 0;
        m_steel.Now = Steel::kFree;
        m_steel.Since = cNow;
        m_steel.NextTry = cNow + 3500ms;
    }
    else if (acWhat == "jail" && m_steel.Now == Steel::kBound)
        EndSteel("off to jail", 60s); // from here ShackleService leads them
}

void NpcTalkService::UpdateSteel() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextSteelLook)
        return;
    m_nextSteelLook = cNow + 250ms;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kReports) || !m_transport.IsOnline() || !pMe || !pMe->parentCell || SharedCharacter::IsLoadingScreenUp())
    {
        if (m_steel.Front && !m_transport.IsOnline())
            EndSteel("offline", 5s);
        return;
    }
    const bool cIsOut = IsSteelOut(pMe), cIsBound = ShackleService::IsBound(0x14);
    if (!cIsOut)
        m_steelOut = {};
    else if (m_steelOut == Clock::time_point{})
        m_steelOut = cNow;
    if (!cIsOut && !m_steel.Front)
        return;
    if (cNow >= m_nextTrouble) // a good reason to have it out
    {
        m_nextTrouble = cNow + 1s;
        bool isTrouble = pMe->IsInCombat() || m_world.ctx().at<GateService>().RingsNear();
        ForEachNear(
            [&](Actor* apActor)
            {
                if (!isTrouble && Distance(apActor, pMe) < kSteelTrouble)
                    isTrouble = apActor->IsInCombat() || IsWildBeast(apActor, pMe);
            });
        if (isTrouble)
            m_steelTrouble = cNow;
    }
    const bool cIsTrouble = m_steelTrouble != Clock::time_point{} && cNow - m_steelTrouble < (m_steel.Front ? 2s : kSteelCalm);

    if (!m_steel.Front)
    {
        if (cNow - m_steelOut < kSteelOut || cNow < m_nextSteel || cIsTrouble || cIsBound || m_question.FormId || pMe->IsDead() || IsMenuOpen())
            return;
        m_nextSteel = cNow + 1s;
        const auto cCan = [&](Actor* apMan)
        {
            const auto it = m_speakers.find(apMan->formID);
            const bool cHasOther = it != m_speakers.end() && it->second.To && Utils::GetByServerId<Actor>(it->second.To) != pMe && cNow - it->second.Until < 15s; // busy with a friend of this player
            return !cHasOther && !apMan->IsInCombat() && !IsKid(apMan) && !IsAsleep(apMan) && apMan->formID != SharedCharacter::GetFollower(0) && !Native<bool, Actor*>("IsHostileToActor", false, apMan, pMe);
        };
        const auto cMen = m_world.ctx().at<BattleService>().PatrolNear(pMe, kSteelHelps);
        Actor* pFront = nullptr;
        for (const auto& [pMan, side] : cMen) // the closest first
        {
            if (!cCan(pMan))
                continue;
            if (!pFront)
            {
                if (Distance(pMan, pMe) > kSteelSeen)
                    return;
                if (!Native<bool>("HasLOS", false, pMan, static_cast<TESObjectREFR*>(pMe)))
                    continue;
                pFront = pMan;
                m_steel.Side = side;
            }
            else if (side == m_steel.Side)
            {
                m_steel.Second = pMan->formID;
                break;
            }
        }
        if (!pFront || !Tell(pFront, "steel:warn 1", true))
        {
            m_steel = {};
            return;
        }
        m_steel.Front = pFront->formID;
        m_steel.Now = Steel::kAsks; // the server doesn't mind its own men, then nothing comes back
        m_steel.Since = m_steel.SeenAt = cNow;
        spdlog::info("Weapon out: {:X} and {:X} of side {} notice this player", m_steel.Front, m_steel.Second, m_steel.Side);
        return;
    }

    const auto cTakes = cNow - m_steel.Since;
    Actor* pFront = GetNpc(m_steel.Front);
    Actor* pSecond = m_steel.Second ? GetNpc(m_steel.Second) : nullptr;
    const auto cIsThere = [](Actor* apMan) { return apMan && apMan->GetNiNode() && apMan->GetExtension() && !apMan->IsDead(); };
    if (cIsThere(pFront))
        m_steel.SeenAt = cNow;
    if (pMe->IsDead() || cNow - m_steel.SeenAt > 5s || (pFront && (pFront->IsDead() || pFront->IsInCombat())) || cIsTrouble)
        return EndSteel(cIsTrouble ? "there's trouble" : "somebody is gone", 20s); // still bound: the server unties them
    if (m_steel.Now == Steel::kAsks)
    {
        if (cTakes > kSteelAnswers)
            EndSteel("nobody minds", 30s);
        return;
    }
    if (!cIsThere(pFront))
        return;
    if (!cIsThere(pSecond))
        pSecond = nullptr;
    auto& crimes = m_world.ctx().at<OwnCrimesService>();
    crimes.OnHired(pFront->formID); // so this game gets them
    if (pSecond)
        crimes.OnHired(pSecond->formID);
    const bool cIsMine = !pFront->GetExtension()->IsRemote();
    const float cDistance = Distance(pFront, pMe);

    if (m_steel.Now == Steel::kWarned || m_steel.Now == Steel::kAgain)
    {
        LookAt(pFront, pMe);
        if (pSecond)
            LookAt(pSecond, pMe);
        if (!cIsOut)
        {
            Tell(pFront, "steel:good", true);
            return EndSteel("it's put away", 20s);
        }
        if (cDistance > kSteelLeft)
        {
            Tell(pFront, "steel:left", true);
            return EndSteel("this player left", 10s);
        }
        if (cIsMine)
            WalkTo(pFront, pMe, 170.f, 450.f);
        if (pSecond && !pSecond->GetExtension()->IsRemote()) // comes closer already, or the way behind them takes too long
            WalkTo(pSecond, pMe, 330.f, 450.f);
        if (cTakes < kSteelTime || cNow < m_steel.NextTry || IsMenuOpen())
            return;
        m_steel.NextTry = cNow + 2s;
        const bool cWasAsked = m_steel.Now == Steel::kAgain;
        if (!Tell(pFront, cWasAsked ? "steel:hold" : "steel:warn 2", true))
            return;
        m_steel.Now = cWasAsked ? Steel::kRope : Steel::kAgain;
        m_steel.Since = cNow;
        m_steel.NextTry = cNow + 2s;
        return;
    }

    Actor* pBinder = pSecond ? pSecond : pFront;
    const bool cIsBinderMine = !pBinder->GetExtension()->IsRemote();
    if (m_steel.Now == Steel::kRope)
    {
        if (cIsBound)
        {
            m_steel.Now = Steel::kBound;
            m_steel.Since = m_steel.LastWord = m_lastTalk = cNow;
            m_steel.NextTry = {};
            m_lastListener = s_steelHears = m_steel.Front; // the player can just answer
            Tell(pFront, "steel:plea", true);
            Utils::ShowHudMessage("Your hands are bound. Speak, or press E on them to say sorry.");
            return;
        }
        if (!cIsOut)
        {
            Tell(pFront, "steel:good", true);
            return EndSteel("it's put away in the last moment", 20s);
        }
        if (cDistance > kStepsAway) // whoever runs resists
        {
            NativeVoid("SetPlayerResistingArrest", pFront);
            crimes.OnProvoked(pFront->formID, pMe->formID);
            EndSteel("this player runs", 60s);
            if (cIsMine)
                pFront->StartCombat(pMe);
            return;
        }
        if (cTakes > kSteelRope)
            return EndSteel("nobody got behind this player", 30s);
        LookAt(pFront, pMe);
        const float cBinderAway = Distance(pBinder, pMe);
        if (s_ropeSince != m_steel.Since || std::hypot(pBinder->position.x - s_ropeSpot.x, pBinder->position.y - s_ropeSpot.y) > 80.f)
        {
            s_ropeSince = m_steel.Since;
            s_ropeAt = cNow;
            s_ropeSpot = pBinder->position;
        }
        if (pSecond && cBinderAway > 170.f && cNow - s_ropeAt > 5s) // on a wall, behind a fence: the one in front does it alone
        {
            spdlog::info("Weapon out: {:X} doesn't get here, {:.0f} away, {:X} does it alone", m_steel.Second, cBinderAway, m_steel.Front);
            LookAt(pSecond, nullptr);
            if (cIsBinderMine)
                LetGo(pSecond);
            s_steel.erase(m_steel.Second);
            m_steel.Second = 0;
            m_steel.Since = cNow;
            return;
        }
        if (cIsMine && pBinder != pFront)
            WalkTo(pFront, pMe, 150.f, 450.f);
        if (cIsBinderMine)
            KeepNextTo(pBinder, pMe, 0.f, -75.f, 0.f, 0.f, 0.f, 0.f, kOwnSpeed, 40.f); // behind them, looking at their back
        if (cNow >= m_steel.NextTry && Distance(pBinder, pMe) < 170.f && !IsMenuOpen())
        {
            m_steel.NextTry = cNow + 2s;
            BSFixedString hands("IdleGive");
            if (cIsBinderMine)
                pBinder->SendAnimationEvent(&hands);
            RequestShackle request{}; // they stand still for it. The server only takes it while somebody holds them
            request.What = RequestShackle::kGiveUp;
            m_transport.Send(request);
        }
        return;
    }

    if (m_steel.Now == Steel::kFree)
    {
        if (pSecond && m_steel.NextTry != Clock::time_point{} && cNow >= m_steel.NextTry)
        {
            m_steel.NextTry = {};
            LookAt(pSecond, pFront);
            Tell(pSecond, "steel:laugh", true);
        }
        if (cTakes > 7s)
            EndSteel("this player can go", 45s);
        return;
    }

    // Bound, and there's a last word
    if (!cIsBound)
        return EndSteel("somebody untied this player", 45s);
    if (cTakes > kSteelLongest)
        return EndSteel("it took too long", 45s);
    LookAt(pFront, pMe);
    if (cIsMine)
        WalkTo(pFront, pMe, 140.f, 450.f);
    if (pSecond && cIsBinderMine)
        KeepNextTo(pSecond, pMe, 40.f, -110.f, 0.f, 0.f, 0.f, 0.f, kOwnSpeed, 60.f);
    if ((cNow - m_steel.LastWord > kSteelWord || cTakes > kSteelTalks) && cNow >= m_steel.NextTry && !IsMenuOpen())
    {
        m_steel.NextTry = cNow + 10s;
        Tell(pFront, "steel:silent", true);
    }
}

