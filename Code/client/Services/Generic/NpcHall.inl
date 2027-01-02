// The garrison bell (1/1/2027): while it is in force everybody of the place who has no sword goes into the town hall, or, where there
// is none, into the house furthest from the gates. They walk there and go through the door like anybody: nobody is put anywhere. The server
// says which places (NotifyGates::kFolkHall), every game walks the ones it runs
#include <Structs/BattleGround.h>
#include <Structs/CityGate.h>

namespace
{
struct Refuge
{
    uint32_t Door{};
    float Safe{}; // how far from the gates. The hall counts as further than any house
    std::chrono::steady_clock::time_point Looked{};
};
std::map<uint8_t, Refuge> s_refuges;

// The room of the town hall: Dragonsreach and its like. 0 where a place has none
uint32_t HallOf(uint8_t aPlace) noexcept
{
    const auto& cRoom = BattleGround::Of(aPlace).Inside;
    if (!cRoom.CellId || !cRoom.cpMod)
        return cRoom.CellId;
    const Mod* pMod = ModManager::Get()->GetByName(cRoom.cpMod);
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(cRoom.CellId) : 0;
}

// The cell behind a load door
const TESObjectCELL* BehindOf(TESObjectREFR* apDoor) noexcept
{
    struct Teleport : BSExtraData
    {
        const uint32_t* pLinked; // the handle of the door on the other side comes first
    };
    static_assert(offsetof(Teleport, pLinked) == 0x10);
    auto* pExtra = apDoor->GetExtraDataList();
    const auto* pTeleport = pExtra && pExtra->Contains(ExtraDataType::Teleport) ? reinterpret_cast<const Teleport*>(pExtra->GetByType(ExtraDataType::Teleport)) : nullptr;
    TESObjectREFR* pOther = pTeleport && pTeleport->pLinked && *pTeleport->pLinked ? TESObjectREFR::GetByHandle(*pTeleport->pLinked) : nullptr;
    return pOther ? pOther->GetParentCellEx() : nullptr;
}

// The door they go to, among those that are loaded. Looked for again now and then, as more of the town comes into view
TESObjectREFR* RefugeOf(uint8_t aPlace) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    Refuge& refuge = s_refuges[aPlace];
    auto* pDoor = refuge.Door ? Cast<TESObjectREFR>(TESForm::GetById(refuge.Door)) : nullptr;
    // Looking through the town costs something, also when there is no door to be found
    if (cNow - refuge.Looked < (pDoor ? 10s : 2s))
        return pDoor;
    refuge.Looked = cNow;
    const auto& cGround = BattleGround::Of(aPlace);
    const auto cGates = CityGate::Of(aPlace);
    const uint32_t cHall = HallOf(aPlace);
    TESObjectREFR* pBest = nullptr;
    float safest = pDoor ? refuge.Safe + 500.f : -1.f; // another house only when it is much better
    const Vector<FormType> cDoorTypes{FormType::Door};
    for (TESObjectCELL* pCell : CellsAround())
    {
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(cDoorTypes))
        {
            if (!pRef || pRef->IsDisabled() || !pRef->extraData.Contains(ExtraDataType::Teleport))
                continue;
            const TESObjectCELL* pBehind = BehindOf(pRef);
            if (!pBehind || pBehind->worldspace) // it leads outside
                continue;
            const float cFromMiddle = std::hypot(pRef->position.x - cGround.Middle.X, pRef->position.y - cGround.Middle.Y);
            float safe = -1.f;
            if (cHall && pBehind->formID == cHall)
                safe = 1e9f;
            else if (cFromMiddle < 6000.f && (cGates.empty() || CityGate::IsWalledIn(aPlace, pRef->position.x, pRef->position.y)))
            {
                // Without gates: away from where attackers come
                safe = 1e8f;
                for (const CityGate& acGate : cGates)
                    safe = std::min(safe, std::hypot(pRef->position.x - static_cast<float>(acGate.At.X), pRef->position.y - static_cast<float>(acGate.At.Y)));
                if (cGates.empty())
                    safe = cGround.Yard.empty() ? 6000.f - cFromMiddle : std::hypot(pRef->position.x - static_cast<float>(cGround.Yard.front().X), pRef->position.y - static_cast<float>(cGround.Yard.front().Y));
            }
            if (safe > safest)
            {
                safest = safe;
                pBest = pRef;
            }
        }
    }
    if (pBest && pBest->formID != refuge.Door)
    {
        spdlog::info("Villagers: at the bell of place {} they go to the door {:X}{}", static_cast<int>(aPlace), pBest->formID, safest >= 1e9f ? ", the town hall" : "");
        refuge.Door = pBest->formID;
        refuge.Safe = safest;
        return pBest;
    }
    return pDoor;
}
} // namespace

void NpcTalkService::UpdateHall() noexcept
{
    const Speaks cWhoSays(WalkRules::kFolk);
    static Clock::time_point s_next{}, s_nextNew{};
    const auto cNow = Clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 200ms; // the steering forgets whoever it wasn't told about for 0.4 s
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || SharedCharacter::IsLoadingScreenUp())
    {
        s_hiding.clear();
        s_refuges.clear();
        return;
    }
    const std::set<uint8_t>& cPlaces = m_world.ctx().at<GateService>().HallPlaces();
    const auto cHasOtherPlans = [&](uint32_t aFormId) { // whoever goes with a player, or somewhere for them, does that first
        return s_folk.count(aFormId) || s_singles.count(aFormId) || m_leading.count(aFormId) || m_plans.count(aFormId) || m_outing.FormId == aFormId || m_question.FormId == aFormId || SharedCharacter::GetFollower(0) == aFormId ||
               ShackleService::IsBound(aFormId) || m_world.ctx().at<BattleService>().IsSoldier(Cast<Actor>(TESForm::GetById(aFormId)));
    };
    const auto cIsMine = [](Actor* apActor) { return apActor && apActor->GetNiNode() && apActor->GetExtension() && !apActor->GetExtension()->IsRemote() && !apActor->IsDead() && !apActor->IsDisabled(); };

    // Who walks: on to the door, and through it
    for (auto it = s_hiding.begin(); it != s_hiding.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        Hiding& hiding = it->second;
        TESObjectREFR* pDoor = cPlaces.count(hiding.Place) ? RefugeOf(hiding.Place) : nullptr;
        if (!pDoor || !cIsMine(pActor) || cHasOtherPlans(it->first) || !IsOutside(pActor) || !IsOutside(pMe) || pActor->GetWorldSpace() != pMe->GetWorldSpace())
        {
            if (cIsMine(pActor))
            {
                LetGo(pActor);
                if (!pActor->IsInCombat())
                    NativeVoid("EvaluatePackage", pActor);
                if (!IsOutside(pActor))
                    spdlog::info("Villagers: {:X} is indoors", it->first);
            }
            it = s_hiding.erase(it);
            continue;
        }
        ++it;
        if (pActor->IsInCombat())
            continue;
        const float cLeft = std::hypot(pActor->position.x - pDoor->position.x, pActor->position.y - pDoor->position.y);
        if (cLeft < 180.f && std::abs(pActor->position.z - pDoor->position.z) < 250.f && cNow >= hiding.Next)
        {
            hiding.Next = cNow + 3s;
            if (const void* pFunction = FindNative({"ObjectReference"}, "Activate"))
            {
                LetGo(pActor);
                const PapyrusFunction<bool, TESObjectREFR, TESObjectREFR*, bool> cActivate(pFunction);
                cActivate(pDoor, static_cast<TESObjectREFR*>(pActor), false);
            }
            continue;
        }
        if (cNow < hiding.Next) // at the door, about to go through
            continue;
        if (std::hypot(pActor->position.x - hiding.X, pActor->position.y - hiding.Y) > 60.f)
        {
            hiding.X = pActor->position.x, hiding.Y = pActor->position.y;
            hiding.Moved = cNow;
        }
        else if (cNow - hiding.Moved > 8s) // sitting, leaning, or held by something they were doing
        {
            hiding.Moved = cNow;
            GetFolkGoing(pActor, ++hiding.Stood);
        }
        const float cX = pDoor->position.x - pMe->position.x, cY = pDoor->position.y - pMe->position.y;
        const float cSin = std::sin(pMe->rotation.z), cCos = std::cos(pMe->rotation.z);
        KeepNextTo(pActor, pMe, cX * cCos - cY * cSin, cX * cSin + cY * cCos, pDoor->position.z - pMe->position.z, 0.f, 0.f, 0.f, s_catchUp, 60.f);
    }

    // New ones, a few every second
    if (cPlaces.empty() || cNow < s_nextNew || !IsOutside(pMe))
        return;
    s_nextNew = cNow + 1s;
    const auto& cForms = FolkForms();
    int added = 0;
    for (size_t i = 0; i < cForms.size() && added < 6; ++i)
    {
        const uint8_t cPlace = s_villagers[i].Place;
        if (!cForms[i] || !cPlaces.count(cPlace) || s_hiding.count(cForms[i]))
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cForms[i]));
        if (!cIsMine(pActor) || !IsOutside(pActor) || pActor->GetWorldSpace() != pMe->GetWorldSpace() || pActor->IsInCombat() || cHasOtherPlans(cForms[i]))
            continue;
        TESObjectREFR* pDoor = RefugeOf(cPlace);
        if (!pDoor || std::hypot(pActor->position.x - pDoor->position.x, pActor->position.y - pDoor->position.y) > 14000.f)
            continue;
        Hiding hiding{};
        hiding.Place = cPlace;
        hiding.X = pActor->position.x, hiding.Y = pActor->position.y;
        hiding.Moved = cNow;
        s_hiding.emplace(cForms[i], hiding);
        ++added;
    }
    if (added)
        spdlog::info("Villagers: {} more go to their refuge, {} on the way", added, s_hiding.size());
}
