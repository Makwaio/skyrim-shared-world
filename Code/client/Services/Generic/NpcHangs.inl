// Part of NpcTalkService.cpp, for its helpers: people who hang on something and walk on the spot get on again (28/12 20:06).
//
// Only in the game that runs them. In steps, each only when the one before didn't help: a door ahead is opened and the game plans their
// way anew, a step back or to the side, around the thing to a place behind it, and only when no player can see it they're put on
// free ground there. Whoever is steered by something else already is left to that, NextCorner looks for other ways itself. So are the
// soldiers of a battle.

namespace
{
constexpr auto kHangLook = 100ms;
constexpr auto kHangsFor = 5s;           // walking on the spot
constexpr int32_t kHangSteps = 6;        // with their feet
constexpr auto kHangPause = 4s;          // to see whether it helped
constexpr auto kHangSteer = 7s;          // at most, to get to that place
constexpr auto kHangRest = 60s;
constexpr uint32_t kHangRounds = 3;
constexpr float kHangFree = 150.f;       // further away than this they're free
constexpr float kHangSeen = 1500.f, kHangSeesFar = 6000.f; // that close to a player nobody is moved, further away not in their sight

struct Feet
{
    float X{}, Y{};
    std::chrono::steady_clock::time_point Stood{}, Step{}, Seen{};
    int32_t Foot{}, Steps{};
};
struct Hang
{
    std::chrono::steady_clock::time_point Since{}, Next{}, Until{}, Told{};
    NiPoint3 From{};
    NavPath::Point To{};
    float Heading{};
    uint32_t Step{}, Rounds{};
    bool IsSteered{};
};
std::unordered_map<uint32_t, Feet> s_feet;  // by form id
std::unordered_map<uint32_t, Hang> s_hangs; // by form id
std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_hangRests;
struct HangPast
{
    float X{}, Y{};
    std::chrono::steady_clock::time_point Last{};
    uint32_t Times{};
};
std::unordered_map<uint32_t, HangPast> s_hangPasts; // by form id
constexpr auto kHangForgets = 10min;
constexpr uint32_t kHangGoesHome = 3; // times on the same spot
bool s_freesHangs = false;

const char* const s_hangSteps[] = {"", "a new way", "a step aside", "around it", "put on free ground", "sent home"};

NiPoint3 PlaceOf(const NavPath::Point& acPoint, const float aUp = 0.f) noexcept
{
    NiPoint3 place{};
    place.x = acPoint.X;
    place.y = acPoint.Y;
    place.z = acPoint.Z + aUp;
    return place;
}

// By any player, also one of another game who is here
bool IsSeenByPlayers(Actor* apActor, const NiPoint3& acAt) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    const auto cSees = [&](Actor* apPlayer)
    {
        const auto cFrom = [&](const NiPoint3& acPlace) { return std::hypot(apPlayer->position.x - acPlace.x, apPlayer->position.y - acPlace.y); };
        const float cAway = std::min(cFrom(apActor->position), cFrom(acAt));
        return cAway < kHangSeen || (cAway < kHangSeesFar && Native<bool>("HasLOS", true, apPlayer, static_cast<TESObjectREFR*>(apActor)));
    };
    if (cSees(PlayerCharacter::Get()))
        return true;
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != PlayerCharacter::Get() && pActor->GetExtension() && pActor->GetExtension()->IsRemotePlayer() && cSees(pActor))
            return true;
    }
    return false;
}

// A place in that direction that can be walked to, the first one of these that is good. aTurns from where they were going
bool FindHangPlace(const NavPath::Finder& acFinder, const Actor* apActor, float aHeading, std::initializer_list<float> aTurns, std::initializer_list<float> aReaches, float aLongest, NavPath::Point& aOut) noexcept
{
    const NavPath::Point cHere{apActor->position.x, apActor->position.y, apActor->position.z};
    const std::vector<NavPath::BadSpot> cThing{{{cHere.X + std::sin(aHeading) * 45.f, cHere.Y + std::cos(aHeading) * 45.f, cHere.Z}, 70.f}};
    for (const float cReach : aReaches)
    {
        for (const float cTurn : aTurns)
        {
            const NavPath::Point cTo{cHere.X + std::sin(aHeading + cTurn) * cReach, cHere.Y + std::cos(aHeading + cTurn) * cReach, cHere.Z};
            NavPath::Point on;
            if (!acFinder.Nearest(cTo, on) || NavPath::Flat(cTo, on) > 60.f || std::abs(on.Z - cHere.Z) > 200.f)
                continue;
            const auto cWay = acFinder.Find(cHere, on, cThing);
            if (cWay.empty())
                continue;
            float length = 0.f;
            NavPath::Point last = cHere;
            for (const NavPath::Point& cCorner : cWay)
            {
                length += NavPath::Flat(last, cCorner);
                last = cCorner;
            }
            if (length > aLongest || NavPath::Flat(last, on) > 60.f)
                continue;
            aOut = on;
            return true;
        }
    }
    return false;
}
} // namespace

void NpcTalkService::FreeHangs(const bool aIsOn) noexcept
{
    if (std::exchange(s_freesHangs, aIsOn) != aIsOn)
        spdlog::info("Hanging: people who walk on the spot {}", aIsOn ? "get freed" : "are left alone");
}

std::vector<NpcTalkService::HangTold> NpcTalkService::TakeHangs() noexcept
{
    return std::exchange(m_hangsTold, {});
}

void NpcTalkService::UpdateHangs() noexcept
{
    static Clock::time_point s_next{};
    const auto cNow = Clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + kHangLook;
    PlayerCharacter* const pMe = PlayerCharacter::Get();
    if (!s_freesHangs || !m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || SharedCharacter::IsLoadingScreenUp() || UI::Get()->IsGamePaused())
    {
        for (const auto& [formId, hang] : s_hangs)
        {
            if (hang.IsSteered)
                LetGo(GetNpc(formId));
        }
        s_hangs.clear();
        s_feet.clear();
        return;
    }

    // Their feet go, and they don't get anywhere
    const auto cHangs = [&](const uint32_t aFormId, const Clock::duration aFor)
    {
        const auto it = s_feet.find(aFormId);
        return it != s_feet.end() && it->second.Steps >= kHangSteps && cNow - it->second.Step < 1500ms && cNow - it->second.Stood > aFor;
    };
    const auto cTell = [&](const uint32_t aFormId, const Hang& acHang, const uint8_t aEnd)
    {
        static constexpr const char* s_ends[] = {"free again", "stands there now", "still hangs"};
        const double cTook = std::chrono::duration<double>(cNow - acHang.Since).count();
        spdlog::info("Hanging: {:X} at {:.0f} {:.0f} {:.0f} {} after {:.1f} s, last step {}", aFormId, acHang.From.x, acHang.From.y, acHang.From.z, s_ends[aEnd], cTook, s_hangSteps[acHang.Step]);
        if (m_hangsTold.size() < 32)
            m_hangsTold.push_back({aFormId, acHang.From, static_cast<uint8_t>(acHang.Step), aEnd, static_cast<float>(cTook)});
    };

    // Who hangs on a spot again and again, or doesn't get off it at all, goes home once no player can see it. At the foot of a city's wall,
    // for instance, the way back in leads around half the city, and they only walk against the wall (Severio, 29/12)
    const auto cGoesHome = [&](Actor* apActor, Hang& aHang, const bool aIsStuck)
    {
        const uint32_t cFormId = apActor->formID;
        HangPast& past = s_hangPasts[cFormId];
        if (cNow - past.Last > kHangForgets || std::hypot(past.X - aHang.From.x, past.Y - aHang.From.y) > 400.f)
            past = {aHang.From.x, aHang.From.y, cNow, 0};
        past.Last = cNow;
        past.Times += aIsStuck ? kHangGoesHome : 1;
        if (past.Times < kHangGoesHome || cFormId >= 0xFF000000 || apActor->IsInCombat() || SharedCharacter::GetFollower(0) == cFormId || SharedCharacter::GetFollower(1) == cFormId ||
            Native<bool>("IsPlayerTeammate", false, apActor) || IsSeenByPlayers(apActor, apActor->position))
            return false;
        s_hangPasts.erase(cFormId);
        aHang.Step = 5;
        apActor->MoveHome();
        return true;
    };

    for (auto it = s_hangs.begin(); it != s_hangs.end();)
    {
        const uint32_t cFormId = it->first;
        Hang& hang = it->second;
        Actor* pActor = GetNpc(cFormId);
        if (!pActor || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsRemote() || m_working.count(cFormId) || m_gestures.count(cFormId))
        {
            if (hang.IsSteered)
                LetGo(pActor);
            it = s_hangs.erase(it);
            continue;
        }
        const float cAway = std::hypot(pActor->position.x - hang.From.x, pActor->position.y - hang.From.y);
        if (hang.IsSteered)
        {
            const float cLeft = NavPath::Flat({pActor->position.x, pActor->position.y, 0.f}, hang.To);
            if (cLeft < 45.f || cNow > hang.Until)
            {
                hang.IsSteered = false;
                hang.Next = cNow + kHangPause;
                LetGo(pActor);
                NativeVoid("EvaluatePackage", pActor);
            }
            else if (cNow - hang.Told > 200ms) // SteerAgain lets go of them after 400
            {
                hang.Told = cNow;
                GoTo(pActor, PlaceOf(hang.To), 30.f);
            }
            ++it;
            continue;
        }
        if (cNow < hang.Next)
        {
            ++it;
            continue;
        }
        if (cAway > kHangFree)
        {
            cTell(cFormId, hang, 0);
            it = s_hangs.erase(it);
            continue;
        }
        if (!cHangs(cFormId, 2s))
        {
            // Still walking on, or no longer wants to go anywhere
            if (cNow - hang.Next > 8s)
            {
                const bool cIsHome = cGoesHome(pActor, hang, false);
                cTell(cFormId, hang, cIsHome ? 0 : 1);
                it = s_hangs.erase(it);
            }
            else
                ++it;
            continue;
        }

        if (hang.Step >= 4)
        {
            if (++hang.Rounds >= kHangRounds)
            {
                const bool cIsHome = cGoesHome(pActor, hang, true);
                cTell(cFormId, hang, cIsHome ? 0 : 2);
                s_hangRests[cFormId] = cNow + kHangRest;
                it = s_hangs.erase(it);
                continue;
            }
            hang.Step = 1; // once more to the side and around
        }
        hang.Heading = pActor->rotation.z;
        ++hang.Step;
        hang.Next = cNow + kHangPause;
        bool isDone = false;
        if (hang.Step == 1)
        {
            OpenDoor(pActor, {pActor->position.x + std::sin(hang.Heading) * 150.f, pActor->position.y + std::cos(hang.Heading) * 150.f, pActor->position.z});
            NativeVoid("EvaluatePackage", pActor);
            isDone = true;
        }
        else
        {
            const NavPath::Finder cFinder(MeshesAround());
            const float cSide = hang.Rounds % 2 ? -1.f : 1.f; // the other side the next time
            NavPath::Point to;
            if (hang.Step == 2)
                isDone = FindHangPlace(cFinder, pActor, hang.Heading, {2.4f * cSide, -2.4f * cSide, 3.14f, 1.6f * cSide, -1.6f * cSide}, {130.f, 80.f}, 400.f, to);
            else
                isDone = FindHangPlace(cFinder, pActor, hang.Heading, {0.f, 0.5f * cSide, -0.5f * cSide, 1.1f * cSide, -1.1f * cSide}, {350.f, 500.f, 250.f}, 1500.f, to);
            if (isDone && hang.Step < 4)
            {
                hang.To = to;
                hang.IsSteered = true;
                hang.Told = {};
                hang.Until = cNow + (hang.Step == 2 ? kHangSteer / 2 : kHangSteer);
            }
            else if (isDone)
            {
                const NiPoint3 cPlace = PlaceOf(to, 8.f);
                isDone = !IsSeenByPlayers(pActor, cPlace);
                if (isDone)
                {
                    pActor->ForcePosition(cPlace);
                    NativeVoid("EvaluatePackage", pActor);
                }
            }
        }
        spdlog::info("Hanging: {:X} {} at {:.0f} {:.0f} {:.0f}, step {}: {}{}", cFormId, NameOf(pActor->baseForm), pActor->position.x, pActor->position.y, pActor->position.z, hang.Step, s_hangSteps[hang.Step], isDone ? "" : ", not possible");
        if (!isDone && hang.Step < 4)
            hang.Next = cNow + 500ms;

        // The feet start from the beginning, so that only a new hanging counts
        if (isDone)
            s_feet.erase(cFormId);
        ++it;
    }

    std::erase_if(s_feet, [&](const auto& acEntry) { return cNow - acEntry.second.Seen > 2s; });
    ForEachNear(
        [&](Actor* apActor)
        {
            auto* pExtension = apActor->GetExtension();
            const uint32_t cId = apActor->formID;
            const uint32_t cFlags = apActor->actorState.flags1;
            if (!pExtension || pExtension->IsPlayer() || pExtension->IsRemote() || !apActor->GetNiNode())
                return;
            Feet& feet = s_feet[cId];
            feet.Seen = cNow;
            if (feet.Stood == Clock::time_point{} || std::hypot(apActor->position.x - feet.X, apActor->position.y - feet.Y) > 60.f)
            {
                feet.X = apActor->position.x;
                feet.Y = apActor->position.y;
                feet.Stood = cNow;
                feet.Foot = feet.Steps = 0;
                return;
            }
            // "Is walking" also stays on for people who wait or just stand there, so their left foot has to go to the front and to the back
            float footX = 0.f, footY = 0.f;
            if (!(cFlags & 0xF) || !(cFlags & (7 << 6)) || cNow - feet.Stood < 1s || !FootOf(apActor, footX, footY))
                return;
            const float cFront = footX * std::sin(apActor->rotation.z) + footY * std::cos(apActor->rotation.z);
            const int32_t cFoot = cFront > kStep ? 1 : cFront < -kStep ? -1 : feet.Foot;
            if (cFoot == feet.Foot)
                return;
            feet.Steps = cNow - feet.Step > 1500ms ? 1 : feet.Steps + 1;
            feet.Step = cNow;
            feet.Foot = cFoot;
        });
    for (const auto& [formId, feet] : s_feet)
    {
        if (!cHangs(formId, kHangsFor) || s_hangs.count(formId) || s_steered.count(formId) || m_working.count(formId) || m_smoking.count(formId) || m_gestures.count(formId) || m_bodyWays.count(formId) || m_plans.count(formId) || CityFloorService::IsWaiting(formId) ||
            BattleService::IsFighting(formId) || BattleService::IsLedOut(formId) ||
            m_held.count(formId))
            continue;
        const auto cRest = s_hangRests.find(formId);
        if (cRest != s_hangRests.end() && cNow < cRest->second)
            continue;
        Actor* pActor = GetNpc(formId);
        if (!pActor || !IsPerson(pActor) || pActor->IsMount() || RiderService::StaysUp(pActor) || NameOf(pActor->baseForm) == "Dragonborn" || pActor->actorState.IsInFurniture() || pActor->actorState.IsKnockedDown() ||
            pActor->actorState.IsBleedingOut() || pActor->actorState.flags1 & (1 << 10 | 7 << 18) || IsAsleep(pActor) || Native<void*>("GetCurrentScene", nullptr, pActor))
            continue;
        // In a crowd around somebody they push against each other
        if (const Actor* pFoe = pActor->IsInCombat() ? Native<Actor*>("GetCombatTarget", nullptr, pActor) : nullptr; pFoe && Distance(pActor, pFoe) < 400.f)
            continue;
        Hang hang{};
        hang.Since = feet.Stood;
        hang.Next = cNow;
        hang.From = pActor->position;
        s_hangs[formId] = hang;
        spdlog::info("Hanging: {:X} {} walks on the spot at {:.0f} {:.0f} {:.0f} for {:.1f} s, in a fight {}", formId, NameOf(pActor->baseForm), hang.From.x, hang.From.y, hang.From.z, std::chrono::duration<double>(cNow - feet.Stood).count(), pActor->IsInCombat());
    }
}
