// The villagers of a place go into their houses and stay there, or to another place, for as long as its leader wants it: orders of the
// War Table (31/12/2026 15:02). The server says which places (NotifyGates::Folk), TogetherFolk.esp has the ways. Every game puts
// the villagers into their roles, only the one that runs somebody makes them set out. Guards and soldiers aren't in the list at all
#include <Structs/GridCellCoords.h>
namespace
{
constexpr const char* kFolkPlugin = "TogetherFolk.esp";
constexpr uint32_t kFolkQuests = 0x800, kFolkSpots = 0x810; // the first quest is for those who stay at home, the others have a place each
constexpr size_t kFolkAways = 3;
constexpr size_t kWalks = 8, kFirstWalk = 4, kInside = 12; // quests for single villagers: on the way to a spot, and in the house behind it

struct Villager
{
    uint8_t Place{};
    const char* cpPlugin{};
    uint32_t Id{};
    bool IsChild{};
};
const Villager s_villagers[] = {
#include "../../../server/Services/FolkList.inl"
};

struct FolkRole
{
    uint8_t Place{}, Where{};
    size_t Quest{}, Alias{};
    uint32_t Home{}; // the cell they were put into
    float X{}, Y{};
    std::chrono::steady_clock::time_point Since{}, Moved{}, Next{};
    int Tries{}, Stood{};
    bool IsTold{}; // on their way in this game
};
std::unordered_map<uint32_t, FolkRole> s_folk; // by form id
std::array<int, kFolkAways> s_folkGoes{-1, -1, -1};

// One of them alone, picked on the map
struct FolkSingle
{
    NotifyGates::Man Is{};
    int Walk{-1};
    std::optional<std::pair<size_t, size_t>> Role; // quest, alias
    float X{}, Y{};
    std::chrono::steady_clock::time_point Since{}, Moved{}, Next{}, There{};
    int Tries{}, Stood{};
    bool IsDone{}, IsTold{};
};
std::unordered_map<uint32_t, FolkSingle> s_singles; // by form id
struct FolkWalk
{
    float X{}, Y{}, Z{};
    std::string Door;
};
std::array<std::optional<FolkWalk>, kWalks> s_walks;
struct FolkFollower
{
    uint32_t Id{}, After{};
    float Right{}, Ahead{};
};
struct Hiding // on the way into the town hall, at the bell (NpcHall.inl)
{
    uint8_t Place{};
    float X{}, Y{};
    std::chrono::steady_clock::time_point Moved{}, Next{};
    int Stood{};
};
std::unordered_map<uint32_t, Hiding> s_hiding; // by form id
std::vector<FolkFollower> s_followers; // steered several times a second: the steering forgets whoever it wasn't told about for 0.4 s

// Behind a counter, on a bench, leaning somewhere: the game lets them finish that first, which took Olfrid 40 s and Belethor for ever (31/12)
constexpr uint32_t kHeldStill = 9; // what SetDontMove makes of the life state
void GetFolkGoing(Actor* apActor, int aStood) noexcept
{
    // Held in a gathering or on a visit ("SetDontMove", life state 9) and never let go: Belethor stood in front of his shop like that for days (31/12)
    if (const uint32_t cLife = (apActor->actorState.flags1 & ActorState::kLifeState) >> 21; cLife == kHeldStill)
    {
        NativeVoid<bool>("SetDontMove", apActor, false);
        spdlog::info("Villagers: {:X} was held still, let go", apActor->formID);
    }
    const bool cSleeps = Native<int32_t>("GetSleepState", 0, apActor) == 3, cSits = Native<int32_t>("GetSitState", 0, apActor) == 3;
    if (aStood >= 3 && !cSleeps)
        apActor->MoveTo(apActor->parentCell, apActor->position); // the game sets them on their feet anew
    else
    {
        if (cSleeps)
            GetsUp(apActor);
        BSFixedString name(cSleeps ? "IdleBedExitStart" : cSits && aStood < 2 ? "IdleChairExitStart" : "IdleForceDefaultState");
        apActor->SendAnimationEvent(&name);
    }
    NativeVoid("EvaluatePackage", apActor);
    spdlog::info("Villagers: {:X} should walk and stands at {:.0f} {:.0f}, {}. time, sits {}, sleeps {}", apActor->formID, apActor->position.x, apActor->position.y, aStood, cSits, cSleeps);
}

void SteerFolk() noexcept
{
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (s_followers.empty() || cNow < s_next)
        return;
    s_next = cNow + 150ms;
    for (const FolkFollower& cIs : s_followers)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(cIs.Id));
        Actor* pTarget = Cast<Actor>(TESForm::GetById(cIs.After));
        if (pActor && pTarget && pActor->GetNiNode() && pTarget->GetNiNode() && !pActor->IsDead() && !pActor->IsInCombat())
            KeepNextTo(pActor, pTarget, cIs.Right, cIs.Ahead, 0.f, 0.f, 0.f, 0.f, s_catchUp, 90.f);
    }
}

// The form of everybody in the list, 0 for those whose plugin isn't there. Plugins don't change while the game runs
const std::vector<uint32_t>& FolkForms() noexcept
{
    static const std::vector<uint32_t> s_forms = [] {
        std::vector<uint32_t> forms;
        std::map<std::string, const Mod*> mods;
        for (const Villager& villager : s_villagers)
        {
            const auto [it, isNew] = mods.try_emplace(villager.cpPlugin, nullptr);
            if (isNew)
                it->second = ModManager::Get()->GetByName(villager.cpPlugin);
            forms.push_back(it->second && it->second->IsLoaded() ? it->second->GetFormId(villager.Id) : 0);
        }
        return forms;
    }();
    return s_forms;
}

// "1a6f4:Skyrim.esm"
TESObjectREFR* FolkDoor(const std::string& acDoor) noexcept
{
    const size_t cAt = acDoor.find(':');
    const Mod* pMod = cAt == std::string::npos ? nullptr : ModManager::Get()->GetByName(acDoor.substr(cAt + 1).c_str());
    const uint32_t cId = std::strtoul(acDoor.c_str(), nullptr, 16) & 0xFFFFFF;
    auto* pDoor = pMod && pMod->IsLoaded() && cId ? Cast<TESObjectREFR>(TESForm::GetById(pMod->GetFormId(cId))) : nullptr;
    return pDoor && pDoor->extraData.Contains(ExtraDataType::Teleport) ? pDoor : nullptr;
}

NiPoint3 FolkPoint(float aX, float aY, float aZ) noexcept
{
    NiPoint3 at{};
    at.x = aX, at.y = aY, at.z = aZ;
    return at;
}

TESQuest* FolkQuest(size_t aQuest) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(kFolkPlugin);
    return pMod && pMod->IsLoaded() ? Cast<TESQuest>(TESForm::GetById(pMod->GetFormId(kFolkQuests + static_cast<uint32_t>(aQuest)))) : nullptr;
}

template <class TReturn, class... TArgs> TReturn OfAlias(const char* acpName, const BGSBaseAlias* apAlias, TArgs... aArgs) noexcept
{
    const void* pFunction = apAlias ? FindNative({"ReferenceAlias"}, acpName) : nullptr;
    if constexpr (std::is_void_v<TReturn>)
    {
        if (pFunction)
        {
            const PapyrusFunction<void, BGSBaseAlias, TArgs...> cFunction(pFunction);
            cFunction(apAlias, std::move(aArgs)...);
        }
    }
    else
        return pFunction ? PapyrusFunction<TReturn, BGSBaseAlias, TArgs...>(pFunction)(apAlias, std::move(aArgs)...) : TReturn{};
}

// What the saved game has in the roles, set right: it may be from another day
void SetFolkRight() noexcept
{
    std::map<std::pair<size_t, size_t>, uint32_t> wanted;
    for (const auto& [formId, role] : s_folk)
        wanted[{role.Quest, role.Alias}] = formId;
    for (const auto& [formId, single] : s_singles)
    {
        if (single.Role)
            wanted[*single.Role] = formId;
    }
    int changed = 0;
    for (size_t quest = 0; quest <= kInside; ++quest)
    {
        TESQuest* pQuest = FolkQuest(quest);
        for (size_t i = 0; pQuest && i < pQuest->aliases.length; ++i)
        {
            const auto* pAlias = static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]);
            const auto* pIs = OfAlias<TESObjectREFR*>("GetReference", pAlias);
            const auto it = wanted.find({quest, i});
            if ((pIs ? pIs->formID : 0) == (it == wanted.end() ? 0 : it->second))
                continue;
            ++changed;
            if (it == wanted.end())
                OfAlias<void>("Clear", pAlias);
            else if (auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(it->second)))
                OfAlias<void>("ForceRefTo", pAlias, pRef);
        }
    }
    if (changed)
        spdlog::info("Villagers: {} roles of the saved game set right", changed);
}
} // namespace

bool NpcTalkService::HasFolkOrder(uint32_t aFormId) noexcept
{
    return s_folk.count(aFormId) != 0 || s_singles.count(aFormId) != 0 || s_hiding.count(aFormId) != 0;
}

int NpcTalkService::FolkNumber(uint32_t aFormId) noexcept
{
    static const std::unordered_map<uint32_t, int> s_numbers = [] {
        std::unordered_map<uint32_t, int> numbers;
        const auto& cForms = FolkForms();
        for (size_t i = 0; i < cForms.size(); ++i)
        {
            if (cForms[i])
                numbers.emplace(cForms[i], static_cast<int>(i));
        }
        return numbers;
    }();
    const auto it = s_numbers.find(aFormId);
    return it == s_numbers.end() ? -1 : it->second;
}

int NpcTalkService::FolkPlace(int aNumber) noexcept
{
    return aNumber >= 0 && static_cast<size_t>(aNumber) < std::size(s_villagers) ? s_villagers[aNumber].Place : -1;
}

// Single villagers: to a spot, into a house, behind somebody. Those of a whole place are in UpdateFolk
void NpcTalkService::UpdateFolkSingles() noexcept
{
    const Speaks cWhoSays(WalkRules::kFolk);
    using Man = NotifyGates::Man;
    const auto cNow = Clock::now();
    s_followers.clear();
    const auto& cOrders = m_world.ctx().at<GateService>().FolkSingles();
    if (cOrders.empty() && s_singles.empty())
        return;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const auto cFlat = [](const NiPoint3& acA, const NiPoint3& acB) { return std::hypot(acA.x - acB.x, acA.y - acB.y); };
    auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(0x3C));
    const auto cCellAt = [&](const NiPoint3& acAt) -> TESObjectCELL* {
        const auto cCoords = GridCellCoords::CalculateGridCellCoords(acAt.x, acAt.y);
        return pWorld ? pWorld->GetCellForMove(cCoords.X, cCoords.Y) : nullptr;
    };
    std::set<uint32_t> elsewhere;
    for (auto view = m_world.view<FormIdComponent, RemoteComponent>(); const auto cEntity : view)
        elsewhere.insert(view.get<FormIdComponent>(cEntity).Id);
    const auto cIsMine = [](Actor* apActor) { return apActor->GetNiNode() && apActor->GetExtension() && !apActor->GetExtension()->IsRemote(); };
    const auto cLeave = [](FolkSingle& aSingle) {
        if (!aSingle.Role)
            return;
        if (TESQuest* pQuest = FolkQuest(aSingle.Role->first); pQuest && aSingle.Role->second < pQuest->aliases.length)
            OfAlias<void>("Clear", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[aSingle.Role->second]));
        aSingle.Role.reset();
    };
    const auto cEnter = [&](FolkSingle& aSingle, Actor* apActor, size_t aQuest) {
        if (aSingle.Role && aSingle.Role->first == aQuest)
            return false;
        cLeave(aSingle);
        TESQuest* pQuest = FolkQuest(aQuest);
        for (size_t i = 0; pQuest && i < pQuest->aliases.length; ++i)
        {
            if (std::any_of(s_singles.begin(), s_singles.end(), [&](const auto& acOne) { return acOne.second.Role && *acOne.second.Role == std::pair{aQuest, i}; }))
                continue;
            aSingle.Role = {aQuest, i};
            OfAlias<void>("ForceRefTo", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]), static_cast<TESObjectREFR*>(apActor));
            if (cIsMine(apActor))
                NativeVoid("EvaluatePackage", apActor);
            return true;
        }
        return false;
    };

    const auto& cForms = FolkForms();
    const auto cHasOtherPlans = [&](uint32_t aFormId) { return m_leading.count(aFormId) || m_plans.count(aFormId) || m_outing.FormId == aFormId || m_question.FormId == aFormId || SharedCharacter::GetFollower(0) == aFormId || ShackleService::IsBound(aFormId); };
    for (auto it = s_singles.begin(); it != s_singles.end();)
    {
        const auto cOrder = cOrders.find(it->second.Is.Number);
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (cOrder != cOrders.end() && cOrder->second == it->second.Is && pActor && !pActor->IsDead() && !pActor->IsDisabled() && !cHasOtherPlans(it->first))
        {
            ++it;
            continue;
        }
        cLeave(it->second);
        if (pActor && !pActor->IsDead() && cIsMine(pActor))
        {
            if (it->second.Is.Does == Man::kFollows)
                LetGo(pActor);
            if (!pActor->IsInCombat())
                NativeVoid("EvaluatePackage", pActor);
        }
        spdlog::info("Villagers: {:X} is done with what they were told", it->first);
        it = s_singles.erase(it);
    }
    for (size_t i = 0; i < kWalks; ++i)
    {
        if (s_walks[i] && std::none_of(s_singles.begin(), s_singles.end(), [&](const auto& acOne) { return acOne.second.Walk == static_cast<int>(i); }))
            s_walks[i].reset();
    }
    for (const auto& [number, order] : cOrders)
    {
        const uint32_t cFormId = number < cForms.size() ? cForms[number] : 0;
        Actor* pActor = cFormId && !s_singles.count(cFormId) ? Cast<Actor>(TESForm::GetById(cFormId)) : nullptr;
        if (!pActor || pActor->IsDead() || pActor->IsDisabled() || cHasOtherPlans(cFormId))
            continue;
        FolkSingle single{};
        single.Is = order;
        single.X = pActor->position.x, single.Y = pActor->position.y;
        single.Since = single.Moved = cNow;
        if (order.Does != Man::kFollows)
        {
            FolkWalk walk{order.X, order.Y, order.Z, order.Door.c_str()};
            if (order.Does == Man::kHouse)
            {
                const TESObjectREFR* pDoor = FolkDoor(order.Door.c_str());
                if (!pDoor)
                    continue; // not around here
                walk.X = pDoor->position.x, walk.Y = pDoor->position.y, walk.Z = pDoor->position.z;
            }
            auto at = std::find_if(s_walks.begin(), s_walks.end(), [&](const auto& acWalk) { return acWalk && acWalk->Door == walk.Door && std::hypot(acWalk->X - walk.X, acWalk->Y - walk.Y) < 1.f; });
            if (at == s_walks.end())
            {
                at = std::find_if(s_walks.begin(), s_walks.end(), [](const auto& acWalk) { return !acWalk; });
                const Mod* pMod = ModManager::Get()->GetByName(kFolkPlugin);
                const NiPoint3 cTo = FolkPoint(walk.X, walk.Y, walk.Z);
                const auto* pSpot = at != s_walks.end() && pMod && pMod->IsLoaded() ? Cast<TESObjectREFR>(TESForm::GetById(pMod->GetFormId(kFolkSpots + static_cast<uint32_t>(kFolkAways + (at - s_walks.begin()))))) : nullptr;
                TESObjectCELL* pCell = cCellAt(cTo);
                if (!pSpot || !pCell)
                    continue; // eight ways at once, the next one when one of them is free
                pSpot->MoveTo(pCell, cTo);
                *at = walk;
            }
            single.Walk = static_cast<int>(at - s_walks.begin());
        }
        s_singles.emplace(cFormId, std::move(single));
        spdlog::info("Villagers: {:X} was told {}", cFormId, order.Does == Man::kFollows ? "to follow somebody" : order.Does == Man::kHouse ? "to go into a house" : order.Does == Man::kStays ? "to go somewhere and stay" : "to go somewhere");
    }

    int behind = 0;
    for (auto& [formId, single] : s_singles)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
        if (!pActor || single.IsDone || pActor->IsInCombat())
            continue;
        const bool cIsHere = pActor->GetNiNode() != nullptr, cRunsHere = cIsHere ? cIsMine(pActor) : !elsewhere.count(formId);
        if (single.Is.Does == Man::kFollows)
        {
            Actor* pTarget = nullptr;
            if (single.Is.After >= Man::kPlayers)
            {
                const uint32_t cPlayer = single.Is.After - Man::kPlayers;
                if (cPlayer == m_transport.GetLocalPlayerId())
                    pTarget = pMe;
                else
                {
                    for (auto view = m_world.view<FormIdComponent, PlayerComponent>(); const auto cEntity : view)
                    {
                        if (view.get<PlayerComponent>(cEntity).Id == cPlayer)
                            pTarget = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
                    }
                }
            }
            else if (single.Is.After < cForms.size() && cForms[single.Is.After])
                pTarget = Cast<Actor>(TESForm::GetById(cForms[single.Is.After]));
            const int cAt = behind++;
            if (!cIsHere || !cRunsHere || !pTarget || pTarget == pActor || !pTarget->GetNiNode() || m_speakers.count(formId))
                continue;
            EndShelter(formId, false);
            s_followers.push_back({formId, pTarget->formID, static_cast<float>(cAt % 4) * 90.f - 135.f, -160.f - static_cast<float>(cAt / 4) * 100.f});
            continue;
        }
        const auto& cWalk = s_walks[static_cast<size_t>(single.Walk)];
        const NiPoint3 cTo = FolkPoint(cWalk->X, cWalk->Y, cWalk->Z);
        if (single.Is.Does == Man::kHouse && !IsOutside(pActor))
        {
            // Only once they were at the door: somebody else's house isn't the one that was meant. After a restart they're inside already
            if (single.Tries || cNow - single.Since < 5s)
                cEnter(single, pActor, kInside);
            else
                cEnter(single, pActor, kFirstWalk + static_cast<size_t>(single.Walk));
            continue;
        }
        cEnter(single, pActor, kFirstWalk + static_cast<size_t>(single.Walk));
        const float cLeft = IsOutside(pActor) ? cFlat(pActor->position, cTo) : 1e6f;
        if (single.Is.Does != Man::kHouse && cLeft < 450.f)
        {
            if (single.There == Clock::time_point{})
            {
                single.There = cNow;
                spdlog::info("Villagers: {:X} is where they were told to go", formId);
            }
            if (single.Is.Does == Man::kGoes && cNow - single.There > 60s)
            {
                cLeave(single);
                single.IsDone = true;
                if (cIsHere && cRunsHere)
                    NativeVoid("EvaluatePackage", pActor);
            }
            continue;
        }
        if (!cRunsHere)
        {
            single.IsTold = false;
            continue;
        }
        if (cIsHere && !std::exchange(single.IsTold, true))
        {
            EndShelter(formId, true);
            NativeVoid("EvaluatePackage", pActor);
        }
        if (std::hypot(pActor->position.x - single.X, pActor->position.y - single.Y) > 60.f)
        {
            single.X = pActor->position.x, single.Y = pActor->position.y;
            single.Moved = cNow;
            single.Stood = 0;
        }
        if (cNow < single.Next)
            continue;
        if (single.Is.Does == Man::kHouse && cLeft < 400.f)
        {
            single.Next = cNow + 4s;
            TESObjectREFR* pDoor = FolkDoor(single.Is.Door.c_str());
            if (!pDoor)
                continue;
            ++single.Tries;
            if (const void* pFunction = FindNative({"ObjectReference"}, "Activate"); pFunction && single.Tries <= 3)
            {
                const PapyrusFunction<bool, TESObjectREFR, TESObjectREFR*, bool> cActivate(pFunction);
                const bool cDone = cActivate(pDoor, static_cast<TESObjectREFR*>(pActor), false);
                spdlog::info("Villagers: {:X} opens the door {:X}, {}", formId, pDoor->formID, cDone);
                continue;
            }
            // The door doesn't take them: to where it leads
            struct Teleport : BSExtraData
            {
                struct Data
                {
                    uint32_t Door;
                    NiPoint3 At;
                }* pTo;
            };
            const auto* pTeleport = static_cast<const Teleport*>(pDoor->extraData.GetByType(ExtraDataType::Teleport));
            const TESObjectREFR* pOther = pTeleport && pTeleport->pTo ? TESObjectREFR::GetByHandle(pTeleport->pTo->Door) : nullptr;
            if (pOther && pOther->parentCell)
                pActor->MoveTo(pOther->parentCell, pTeleport->pTo->At);
            spdlog::info("Villagers: {:X} is put behind the door {:X}, {}", formId, pDoor->formID, pOther && pOther->parentCell);
            single.Next = cNow + 20s;
        }
        else if (!cIsHere && single.Is.Does != Man::kHouse && single.Tries < 3 && cFlat(pMe->position, cTo) > 3000.f)
        {
            ++single.Tries;
            single.Next = cNow + 30s;
            if (TESObjectCELL* pCell = cCellAt(cTo))
                pActor->MoveTo(pCell, cTo); // nobody walks while no player is there to see it
        }
        else if (cIsHere && cNow - single.Moved > 4s && single.Stood < 6 && !m_speakers.count(formId))
        {
            single.Next = cNow + 5s;
            GetFolkGoing(pActor, ++single.Stood);
        }
    }
}

// Whoever was held still for something that is long over: their game was closed in the middle of it, and the world kept them that way
void NpcTalkService::FreeForgotten() noexcept
{
    static std::map<uint32_t, int> s_seen;
    static Clock::time_point s_next{};
    const auto cNow = Clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 5s;
    for (const uint32_t cFormId : FolkForms())
    {
        Actor* pActor = cFormId ? Cast<Actor>(TESForm::GetById(cFormId)) : nullptr;
        const auto cHidden = m_hidden.find(cFormId);
        const auto cWork = m_working.find(cFormId);
        const bool cIsForgotten = pActor && pActor->GetNiNode() && pActor->GetExtension() && !pActor->GetExtension()->IsRemote() && !pActor->IsDead() && (pActor->actorState.flags1 & ActorState::kLifeState) >> 21 == kHeldStill &&
                                  !(cHidden != m_hidden.end() && (cHidden->second.IsHeld || cHidden->second.IsStill || cHidden->second.Lies)) && !(cWork != m_working.end() && cWork->second.IsSeat) && !m_smoking.count(cFormId) &&
                                  !m_trailing.count(cFormId) && !(pActor->flags & kNothingPushes) && !ShackleService::IsBound(cFormId);
        if (!cIsForgotten)
            s_seen.erase(cFormId);
        else if (++s_seen[cFormId] >= 5) // 20 seconds: a floor that loads and a blow hold them too, but only for a moment
        {
            s_seen.erase(cFormId);
            NativeVoid<bool>("SetDontMove", pActor, false);
            NativeVoid("EvaluatePackage", pActor);
            spdlog::info("Villagers: {:X} was held still and forgotten, let go", cFormId);
        }
    }
}

void NpcTalkService::UpdateFolk() noexcept
{
    const Speaks cWhoSays(WalkRules::kFolk);
    static Clock::time_point s_next{};
    static bool s_isRight = false; // the roles are what this game thinks they are
    const auto cNow = Clock::now();
    if (cNow < s_next)
    {
        SteerFolk();
        return;
    }
    s_next = cNow + 1s;
    s_followers.clear();
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!m_transport.IsOnline())
    {
        s_isRight = false;
        s_folk.clear();
        s_folkGoes.fill(-1);
        s_singles.clear();
        s_walks.fill(std::nullopt);
        return;
    }
    if (!pMe || !pMe->parentCell || !pMe->GetNiNode() || SharedCharacter::IsLoadingScreenUp())
    {
        s_isRight = false; // a saved game may have been loaded
        return;
    }
    if (!std::exchange(s_isRight, true))
        SetFolkRight();
    FreeForgotten();
    UpdateFolkSingles();
    const std::map<uint8_t, uint8_t>& cOrders = m_world.ctx().at<GateService>().FolkOrders();
    if (cOrders.empty() && s_folk.empty())
        return;

    constexpr uint8_t kIn = NotifyGates::kFolkIn, kBack = NotifyGates::kFolkBack;
    const auto cMiddle = [](uint8_t aPlace) { const auto& cAt = BattleGround::Of(aPlace).Middle; return FolkPoint(cAt.X, cAt.Y, cAt.Z); };
    const auto cFlat = [](const NiPoint3& acA, const NiPoint3& acB) { return std::hypot(acA.x - acB.x, acA.y - acB.y); };
    auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(0x3C));
    const auto cCellAt = [&](const NiPoint3& acAt) -> TESObjectCELL* {
        const auto cCoords = GridCellCoords::CalculateGridCellCoords(acAt.x, acAt.y);
        return pWorld ? pWorld->GetCellForMove(cCoords.X, cCoords.Y) : nullptr;
    };
    std::set<uint32_t> elsewhere; // another game runs them
    for (auto view = m_world.view<FormIdComponent, RemoteComponent>(); const auto cEntity : view)
        elsewhere.insert(view.get<FormIdComponent>(cEntity).Id);
    const auto cHasOtherPlans = [&](uint32_t aFormId) { // whoever goes with a player, or somewhere for them, does that first
        return s_singles.count(aFormId) || m_leading.count(aFormId) || m_plans.count(aFormId) || m_outing.FormId == aFormId || m_question.FormId == aFormId || SharedCharacter::GetFollower(0) == aFormId || ShackleService::IsBound(aFormId);
    };
    const auto cIsMine = [](Actor* apActor) { return apActor->GetNiNode() && apActor->GetExtension() && !apActor->GetExtension()->IsRemote(); };
    const auto cSees = [&](Actor* apActor) { return apActor->GetNiNode() && cFlat(apActor->position, pMe->position) < 2500.f; };

    // The other places that somebody goes to, three at once
    for (int& to : s_folkGoes)
    {
        if (to >= 0 && std::none_of(cOrders.begin(), cOrders.end(), [&](const auto& acOrder) { return acOrder.second == to; }))
            to = -1;
    }
    for (const auto& [place, where] : cOrders)
    {
        if (where >= kBack || std::find(s_folkGoes.begin(), s_folkGoes.end(), static_cast<int>(where)) != s_folkGoes.end())
            continue;
        const auto it = std::find(s_folkGoes.begin(), s_folkGoes.end(), -1);
        const Mod* pMod = ModManager::Get()->GetByName(kFolkPlugin);
        if (it == s_folkGoes.end() || !pMod || !pMod->IsLoaded())
            continue;
        const auto* pSpot = Cast<TESObjectREFR>(TESForm::GetById(pMod->GetFormId(kFolkSpots + static_cast<uint32_t>(it - s_folkGoes.begin()))));
        TESObjectCELL* pCell = cCellAt(cMiddle(where));
        if (!pSpot || !pCell)
            continue;
        pSpot->MoveTo(pCell, cMiddle(where));
        *it = where;
    }

    // Whoever is done with it goes back to their own day
    for (auto it = s_folk.begin(); it != s_folk.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        const auto cOrder = cOrders.find(it->second.Place);
        if (cOrder != cOrders.end() && cOrder->second == it->second.Where && pActor && !pActor->IsDead() && !pActor->IsDisabled() && !cHasOtherPlans(it->first))
        {
            ++it;
            continue;
        }
        if (TESQuest* pQuest = FolkQuest(it->second.Quest); pQuest && it->second.Alias < pQuest->aliases.length)
            OfAlias<void>("Clear", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[it->second.Alias]));
        if (pActor && !pActor->IsDead() && cIsMine(pActor) && !pActor->IsInCombat())
            NativeVoid("EvaluatePackage", pActor);
        spdlog::info("Villagers: {:X} of place {} goes on with their day", it->first, it->second.Place);
        it = s_folk.erase(it);
    }

    // New ones, those who are here before the others
    static std::array<std::vector<uint32_t>, 256> s_byPlace;
    static bool s_isRead = false;
    if (!std::exchange(s_isRead, true))
    {
        for (size_t i = 0; i < FolkForms().size(); ++i)
        {
            if (FolkForms()[i])
                s_byPlace[s_villagers[i].Place].push_back(FolkForms()[i]);
        }
    }
    std::array<std::vector<bool>, kFolkAways + 1> taken;
    for (size_t quest = 0; quest <= kFolkAways; ++quest)
    {
        if (const TESQuest* pQuest = FolkQuest(quest))
            taken[quest].resize(pQuest->aliases.length);
    }
    for (const auto& [formId, role] : s_folk)
    {
        if (role.Alias < taken[role.Quest].size())
            taken[role.Quest][role.Alias] = true;
    }
    int added = 0, moved = 0;
    for (const bool cIsHere : {true, false})
    {
        for (const auto& [place, where] : cOrders)
        {
            const auto cGoes = std::find(s_folkGoes.begin(), s_folkGoes.end(), static_cast<int>(where));
            if (where == kBack || (where != kIn && cGoes == s_folkGoes.end()))
                continue;
            const size_t cQuest = where == kIn ? 0 : 1 + static_cast<size_t>(cGoes - s_folkGoes.begin());
            TESQuest* pQuest = FolkQuest(cQuest);
            for (const uint32_t cFormId : s_byPlace[place])
            {
                Actor* pActor = pQuest && added < 24 && !s_folk.count(cFormId) ? Cast<Actor>(TESForm::GetById(cFormId)) : nullptr;
                if (!pActor || pActor->IsDead() || pActor->IsDisabled() || (pActor->GetNiNode() != nullptr) != cIsHere || cHasOtherPlans(cFormId))
                    continue;
                auto& roles = taken[cQuest];
                auto free = std::find(roles.begin(), roles.end(), false);
                if (free == roles.end() && cIsHere) // somebody who is far away can do without
                {
                    const auto cFar = std::find_if(s_folk.begin(), s_folk.end(), [&](const auto& acOne) {
                        Actor* pOther = acOne.second.Quest == cQuest ? Cast<Actor>(TESForm::GetById(acOne.first)) : nullptr;
                        return pOther && !pOther->GetNiNode();
                    });
                    if (cFar != s_folk.end())
                    {
                        free = roles.begin() + static_cast<ptrdiff_t>(cFar->second.Alias);
                        s_folk.erase(cFar);
                    }
                }
                if (free == roles.end())
                    continue;
                *free = true;
                FolkRole role{};
                role.Place = place, role.Where = where, role.Quest = cQuest, role.Alias = static_cast<size_t>(free - roles.begin());
                role.X = pActor->position.x, role.Y = pActor->position.y;
                role.Since = role.Moved = cNow;
                OfAlias<void>("ForceRefTo", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[role.Alias]), static_cast<TESObjectREFR*>(pActor));
                s_folk.emplace(cFormId, role);
                ++added;
            }
        }
    }
    if (added)
        spdlog::info("Villagers: {} more have an order, {} in all", added, s_folk.size());

    int here = 0, there = 0;
    for (auto& [formId, role] : s_folk)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
        if (!pActor)
            continue;
        const bool cIsHere = pActor->GetNiNode() != nullptr, cRunsHere = cIsHere ? cIsMine(pActor) : !elsewhere.count(formId);
        const bool cIsIn = role.Where == kIn;
        const NiPoint3 cTo = cIsIn ? pActor->position : cMiddle(role.Where);
        const bool cIsThere = cIsIn ? !IsOutside(pActor) && (!role.Home || (pActor->parentCell && pActor->parentCell->formID == role.Home)) : IsOutside(pActor) && cFlat(pActor->position, cTo) < 5000.f;
        here += cIsHere;
        there += cIsThere;
        if (pActor->IsInCombat() || m_speakers.count(formId))
            continue;
        if (!cRunsHere)
        {
            role.IsTold = false;
            continue;
        }
        if (cIsHere && !std::exchange(role.IsTold, true))
        {
            EndShelter(formId, true);
            NativeVoid("EvaluatePackage", pActor);
            role.Moved = cNow;
        }
        if (cIsHere)
        {
            if (std::hypot(pActor->position.x - role.X, pActor->position.y - role.Y) > 60.f)
            {
                role.X = pActor->position.x, role.Y = pActor->position.y;
                role.Moved = cNow;
                role.Stood = 0;
            }
            if (cIsThere)
                continue;
            // They walk. Whoever stands around for long is told once more, or put there when nobody sees it
            const bool cStands = cNow - role.Moved > 20s;
            if (!cStands && (cNow - role.Since < 180s || !cIsIn))
                continue;
            if (cSees(pActor))
            {
                if (cNow - role.Moved > 5s && role.Stood < 6)
                {
                    role.Moved = cNow;
                    GetFolkGoing(pActor, ++role.Stood);
                }
                continue;
            }
        }
        else if (cIsThere && role.Tries)
            continue;
        if (cNow < role.Next || role.Tries >= 5 || moved >= 6)
            continue;
        // Not out of thin air in front of somebody
        if (!cIsIn && cFlat(pMe->position, cTo) < 3000.f && IsOutside(pMe) && cNow - role.Since < 90s)
            continue;
        ++moved;
        role.Next = cNow + 10s * (1 << role.Tries++);
        if (cIsIn)
        {
            NativeVoid("MoveToMyEditorLocation", pActor); // where they were put when the world was made: at home, for nearly all of them
            role.Home = pActor->parentCell ? pActor->parentCell->formID : 0;
        }
        else
        {
            const uint32_t cMixed = formId * 2654435761u >> 16;
            const float cTurn = static_cast<float>(cMixed % 360) * 0.0174533f, cAway = 80.f + static_cast<float>(cMixed / 360 % 5) * 60.f;
            const NiPoint3 cAt = FolkPoint(cTo.x + std::cos(cTurn) * cAway, cTo.y + std::sin(cTurn) * cAway, cTo.z + 10.f);
            if (TESObjectCELL* pCell = cCellAt(cAt))
                pActor->MoveTo(pCell, cAt);
        }
        spdlog::info("Villagers: {:X} of place {} is put {}, {}. time, here {}, now at {:.0f} {:.0f} {:.0f}", formId, role.Place, cIsIn ? "home" : "where they should be", role.Tries, cIsHere, pActor->position.x, pActor->position.y, pActor->position.z);
    }
    static std::tuple<size_t, int, int> s_told{};
    static Clock::time_point s_nextTold{};
    if (const std::tuple cIs{s_folk.size(), here, there}; cIs != s_told && cNow > s_nextTold)
    {
        s_told = cIs;
        s_nextTold = cNow + 15s;
        spdlog::info("Villagers: {} have an order, {} of them around here, {} where they should be", s_folk.size(), here, there);
    }

    // Back from another place. Nobody walks that far while no player is there to see it
    static std::set<uint32_t> s_back;
    for (const auto& [place, where] : cOrders)
    {
        for (const uint32_t cFormId : s_byPlace[place])
        {
            if (where != kBack)
            {
                s_back.erase(cFormId);
                continue;
            }
            Actor* pActor = moved < 6 && !s_back.count(cFormId) && !elsewhere.count(cFormId) && !cHasOtherPlans(cFormId) ? Cast<Actor>(TESForm::GetById(cFormId)) : nullptr;
            if (!pActor || pActor->IsDead() || pActor->IsDisabled() || cSees(pActor) || (pActor->GetNiNode() && !cIsMine(pActor)))
                continue;
            s_back.insert(cFormId);
            if (!IsOutside(pActor) || cFlat(pActor->position, cMiddle(place)) < 12000.f)
                continue;
            NativeVoid("MoveToMyEditorLocation", pActor);
            ++moved;
            spdlog::info("Villagers: {:X} is back home in place {}", cFormId, place);
        }
    }
}
