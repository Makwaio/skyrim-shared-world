#include <TiltedOnlinePCH.h>

#include <Services/WorldMarksService.h>
#include <Services/PapyrusService.h>
#include <Services/OverlayService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedWorldService.h>
#include <Services/TransportService.h>

#include <Services/GateService.h>
#include <Events/ActivateEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/LockChangeEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyWorldMarks.h>
#include <Messages/RequestWorldMarks.h>

#include <Forms/BGSEncounterZone.h>
#include <Components/TESFullName.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <Misc/GameVM.h>
#include <Misc/ScriptObjects.h>
#include <PlayerCharacter.h>
#include <World.h>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

namespace
{
constexpr auto kCheckInterval = 500ms;
constexpr auto kSettle = 1500ms; // a door swings, a plant is picked
constexpr uint32_t kHarvestedFlag = 1 << 13;
constexpr uint32_t kHarvestedChange = 1 << 21;
constexpr uint32_t kBaseChange = 1 << 7;
constexpr uint32_t kNoRespawnFlag = 1 << 30;
constexpr uint32_t kNeverResets = 0xF90B1; // encounter zone of player homes
// Numbers about one player, not about the world: vampire and werewolf, perks and their timers, followers, survival mode.
// And the clock, which the server keeps already.
constexpr uint32_t kOwnValues[] = {
    0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x10C1CB, 0xAEFFA, 0x424EA, 0x424E1, 0x4B6ED, 0xCDA4A, 0xF69CF, 0xED06D, 0xED06C, 0x2BA19, 0x21CDB, 0xE0CDC,
    0xE0C32, 0xAFB80, 0xBCC98, 0x5C84A, 0xE6806, 0x70786, 0x100F19, 0xB8EC1, 0x25D04, 0x100314A, 0x1002EE0, 0x1002EDF, 0x1002EDE, 0x1002EDD,
    0x2014CBC, 0x201462B, 0x2014629, 0x2014628, 0x2014627, 0x200E8F7, 0x200E8D9, 0x2017E91, 0x2017E90, 0x2015FC8, 0x2014199, 0x2014198, 0x20071D5,
    0x200693D, 0x200693C, 0x200693B, 0x200693A, 0x2006939, 0x2006938, 0x2004244, 0x20169DD, 0x20250EA, 0x20250EB, 0x20250EC, 0x203D12B, 0x203D129};
constexpr uint32_t kConstantFlag = 1 << 6;
constexpr auto kLeverDelay = 3s;
constexpr auto kSpringBack = 8s;
constexpr auto kNpcDoorRest = 3s;
constexpr auto kNpcDoorWatch = 60s;
constexpr auto kActivator = static_cast<FormType>(24);
constexpr auto kBook = static_cast<FormType>(27);
constexpr auto kTree = static_cast<FormType>(38);
constexpr auto kFlora = static_cast<FormType>(39);

void SetOpen(TESObjectREFR* apDoor, bool aOpen) noexcept
{
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(void, ObjectReference, SetOpen, bool);
    s_pSetOpen(apDoor, aOpen);
}

// Things that go into a bag when used
bool IsItem(const TESForm* apBase) noexcept
{
    switch (static_cast<int>(apBase->formType))
    {
    case 23: // scroll
    case 26: // armor
    case 27: // book
    case 30: // ingredient
    case 31: // torch
    case 32: // misc
    case 41: // weapon
    case 42: // ammo
    case 45: // key
    case 46: // potion, food
    case 52: // soul gem
        return true;
    default: return false;
    }
}

bool IsOpen(TESObjectREFR* apDoor) noexcept
{
    const auto cState = apDoor->GetOpenState();
    return cState == TESObjectREFR::kOpen || cState == TESObjectREFR::kOpening;
}

bool IsPillar(const TESForm* apBase) noexcept
{
    switch (apBase->formID)
    {
    case 0x1717B: // RuinsPuzzlePillar01 and the others like it
    case 0x6D38A:
    case 0xAA8CE:
    case 0xAB239:
    case 0xAB23E:
    case 0xF13AE: return true;
    default: return false;
    }
}

bool IsMoving(TESObjectREFR* apDoor) noexcept
{
    const auto cState = apDoor->GetOpenState();
    return cState == TESObjectREFR::kOpening || cState == TESObjectREFR::kClosing;
}

// Veins of ore are damaged by their script once they're empty
int32_t GetDamage(TESObjectREFR* apObject) noexcept
{
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(int32_t, ObjectReference, GetCurrentDestructionStage);
    return s_pGetCurrentDestructionStage(apObject);
}

// What to look at: the variable that counts how often it went off, or says it's open
struct KnownScript
{
    const char* Name;
    int32_t Variable; // -1: only its state. In a script's memory they are sorted by name
    BSScript::Variable::Type Type;
    bool Gate;
};
constexpr KnownScript kScripts[] = {
    {"TrapLever", -2, BSScript::Variable::kEmpty, false}, // a lever, those are handled as such
    {"TrapTriggerBase", 3, BSScript::Variable::kInteger, false}, // plates, wires, triggers of all kinds
    {"TrapBear", -1, BSScript::Variable::kEmpty, false},
    {"PhysicsTrap", -1, BSScript::Variable::kEmpty, false},
    {"TrapFallingOilLampColLayer", -1, BSScript::Variable::kEmpty, false},
    {"TrapRockfallEffects", -1, BSScript::Variable::kEmpty, false},
    {"TrapRiggedRockfall", -1, BSScript::Variable::kEmpty, false},
    {"TrapExplosiveGas", -1, BSScript::Variable::kEmpty, false},
    {"NorSarcophagusTopAnim01SCRIPT", 0, BSScript::Variable::kBoolean, false}, // the lid of a coffin
    {"default2StateActivator", -1, BSScript::Variable::kEmpty, true},
    {"NorPortcullisSCRIPT", -1, BSScript::Variable::kEmpty, true},
};

const KnownScript* FindKnownScript(const ScriptType* apType) noexcept
{
    static const auto s_names = []()
    {
        std::array<BSFixedString, std::size(kScripts)> names;
        for (size_t i = 0; i < names.size(); ++i)
            names[i].Set(kScripts[i].Name);
        return names;
    }();
    static TiltedPhoques::Map<const char*, const KnownScript*> s_known;
    if (!apType || !apType->Name)
        return nullptr;
    if (const auto it = s_known.find(apType->Name); it != s_known.end())
        return it->second;
    const KnownScript* pFound = nullptr;
    int depth = 0;
    for (const ScriptType* pType = apType; pType && !pFound && depth < 12; pType = pType->pParent, ++depth)
    {
        for (size_t i = 0; i < s_names.size(); ++i)
        {
            if (pType->Name == s_names[i].data)
            {
                pFound = &kScripts[i];
                break;
            }
        }
    }
    if (pFound && pFound->Variable == -2)
        pFound = nullptr;
    s_known[apType->Name] = pFound;
    return pFound;
}

// Between two frames only. The scripts' own threads wait at the lock meanwhile, a few milliseconds.
void ForEachScript(const std::function<void(uint32_t, const KnownScript&, ScriptObject&)>& acVisit) noexcept
{
    auto* pVM = GameVM::Get() ? reinterpret_cast<uint8_t*>(GameVM::Get()->virtualMachine) : nullptr;
    auto* pPolicy = BSScript::IObjectHandlePolicy::Get();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pVM || !pPolicy || !pPlayer)
        return;
    const uint64_t cHigh = pPolicy->GetHandleForObject(61, pPlayer) >> 32;
    BSSpinLockGuard guard(*reinterpret_cast<BSSpinLock*>(pVM + kScriptTableLock));
    const auto* pTable = reinterpret_cast<const ScriptTable*>(pVM + kScriptTable);
    for (uint32_t i = 0; pTable->pEntries && i < pTable->Capacity; ++i)
    {
        const ScriptEntry& entry = pTable->pEntries[i];
        if (!entry.pNext || entry.Handle >> 32 != cHigh || entry.Count > 64)
            continue;
        for (uint32_t j = 0; j < entry.Count; ++j)
        {
            auto* pObject = reinterpret_cast<ScriptObject*>((entry.Count > 1 ? entry.pMany[j] : entry.Single) & ~1ull);
            if (!pObject || (pObject->Handle & 0xFFFFFFFF) != (entry.Handle & 0xFFFFFFFF))
                continue;
            if (const KnownScript* pKnown = FindKnownScript(pObject->pType))
            {
                acVisit(static_cast<uint32_t>(entry.Handle), *pKnown, *pObject);
                break;
            }
        }
    }
}

// Levers, chains, valves, bars across a door, keyholes for claws. Skyrim itself is no help: whatever is used is "open" after it
// and "closed" after the next time, a shrine, a weapon rack, a fishing spot. Doing that again in the name of the player there
// took their weapon, showed them a message or made them fish.
bool IsLever(const TESObjectREFR* apObject) noexcept
{
    static const std::array<BSFixedString, 12> s_levers{
        BSFixedString("TrapLever"), BSFixedString("NorLever01SCRIPT"), BSFixedString("NorPullBar01SCRIPT"), BSFixedString("doorBar"),
        BSFixedString("HallofStoriesKeyholeScript"), BSFixedString("DLC2SV01HalfClawKeyHoleScript"), BSFixedString("dunFolgunthurDragonKeyholeActivator"),
        BSFixedString("defaultPillarPuzzleLever"), BSFixedString("defaultPillarPuzzleLeverNoFurn"), BSFixedString("dunVolskyggePuzzleButton"),
        BSFixedString("dunSkuldafnPuzzleControlScript"), BSFixedString("soljundMasterScript")};
    // Levers as well, but one makes things out of what lies there, and the other shuts whoever pulls it in for a scene
    static const std::array<BSFixedString, 2> s_never{BSFixedString("DLC2ExpSpiderCraftingScript"), BSFixedString("dunDustmansCairnLever")};

    auto* pVM = GameVM::Get() ? reinterpret_cast<uint8_t*>(GameVM::Get()->virtualMachine) : nullptr;
    auto* pPolicy = BSScript::IObjectHandlePolicy::Get();
    if (!pVM || !pPolicy || !apObject)
        return false;
    const uint64_t cHandle = pPolicy->GetHandleForObject(61, apObject);
    bool lever = false;
    BSSpinLockGuard guard(*reinterpret_cast<BSSpinLock*>(pVM + kScriptTableLock));
    const auto* pTable = reinterpret_cast<const ScriptTable*>(pVM + kScriptTable);
    for (uint32_t i = 0; pTable->pEntries && i < pTable->Capacity; ++i)
    {
        const ScriptEntry& entry = pTable->pEntries[i];
        if (!entry.pNext || entry.Handle != cHandle || entry.Count > 64)
            continue;
        for (uint32_t j = 0; j < entry.Count; ++j)
        {
            const auto* pObject = reinterpret_cast<const ScriptObject*>((entry.Count > 1 ? entry.pMany[j] : entry.Single) & ~1ull);
            if (!pObject || (pObject->Handle & 0xFFFFFFFF) != (entry.Handle & 0xFFFFFFFF))
                continue;
            int depth = 0;
            for (const ScriptType* pType = pObject->pType; pType && depth < 12; pType = pType->pParent, ++depth)
            {
                const auto cIsThis = [pType](const BSFixedString& acName) { return pType->Name && pType->Name == acName.data; };
                if (std::any_of(s_never.begin(), s_never.end(), cIsThis))
                    return false;
                lever |= std::any_of(s_levers.begin(), s_levers.end(), cIsThis);
            }
        }
        break;
    }
    return lever;
}

// The lid of a coffin, as it looks: 0 on it, 1 moved away, -1 not a lid. What its script knows and what it looks like can
// differ: the game may forget the pose when the place unloads, and a lid opened in another game never moved here.
int GetLidPose(TESObjectREFR* apObject) noexcept
{
    struct Lid
    {
        BSFixedString Node;
        float Closed[3]; // where the part that moves lies, from the models
    };
    static Lid s_lids[] = {
        {BSFixedString("Sarcophagus_Top"), {0.21f, 0.f, 56.04f}},        // NorSarcophagusTopAnim01, ends 158 away
        {BSFixedString("Sarcophagus_TopVert01"), {0.f, 0.f, -0.09f}},    // the standing ones, end 47 away
    };
    constexpr uint32_t kLocalPosition = 0x6C;
    constexpr float kMoved = 20.f;
    NiNode* pRoot = apObject->GetNiNode();
    if (!pRoot)
        return -1;
    for (Lid& lid : s_lids)
    {
        const auto* pNode = reinterpret_cast<const uint8_t*>(pRoot->GetByName(lid.Node));
        if (!pNode || pNode == reinterpret_cast<const uint8_t*>(pRoot))
            continue;
        const auto& position = *reinterpret_cast<const NiPoint3*>(pNode + kLocalPosition);
        const float cX = position.x - lid.Closed[0], cY = position.y - lid.Closed[1], cZ = position.z - lid.Closed[2];
        return cX * cX + cY * cY + cZ * cZ > kMoved * kMoved ? 1 : 0;
    }
    return -1;
}

thread_local bool s_applying = false;

// Those that lead somewhere else only play their animation
constexpr auto kOffFor = std::chrono::seconds(3); // something is different from what it is for everybody
constexpr auto kDoorOffFor = std::chrono::seconds(7); // the game of an NPC only tells after they rested behind the door (kNpcDoorRest)
constexpr uint8_t kOffTries = 3;

bool IsPlainDoor(const TESObjectREFR* apObject) noexcept
{
    return apObject->baseForm && apObject->baseForm->formType == FormType::Door && !apObject->extraData.Contains(ExtraDataType::Teleport);
}
} // namespace

void WorldMarksService::RunScript(const TESObjectREFR* apObject, const char* apFunction) noexcept
{
    struct NoArguments
    {
        virtual ~NoArguments() {}
        virtual bool Prepare(void*) { return true; }
    };
    static NoArguments s_none;
    constexpr uint32_t kReference = 61;

    auto* pVM = GameVM::Get() ? GameVM::Get()->virtualMachine : nullptr;
    auto* pPolicy = BSScript::IObjectHandlePolicy::Get();
    if (!pVM || !pPolicy || !apObject)
        return;
    const uint64_t cHandle = pPolicy->GetHandleForObject(kReference, apObject);
    pVM->SendEvent(cHandle, BSFixedString(apFunction), reinterpret_cast<BSScript::IFunctionArguments*>(&s_none));
}

bool WorldMarksService::IsApplying() noexcept
{
    return s_applying;
}

WorldMarksService::WorldMarksService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WorldMarksService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&WorldMarksService::OnDisconnected>(this);
    m_activateConnection = aDispatcher.sink<ActivateEvent>().connect<&WorldMarksService::OnActivate>(this);
    m_lockConnection = aDispatcher.sink<LockChangeEvent>().connect<&WorldMarksService::OnLockChange>(this);
    m_marksConnection = aDispatcher.sink<NotifyWorldMarks>().connect<&WorldMarksService::OnMarks>(this);
}

void WorldMarksService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_marks.clear();
    m_look.clear();
    m_levers.clear();
    m_npcDoors.clear();
    m_before.clear();
    m_rolled.clear();
    m_values.clear();
    m_valuesFromServer.clear();
    m_scripts.clear();
    m_scriptsFromServer.clear();
    m_followers[0] = m_followers[1] = 0;
}

void WorldMarksService::Report(const TESObjectREFR* apObject, uint8_t aKind, bool aMoved) noexcept
{
    if (!apObject || apObject->IsTemporary() || !m_transport.IsOnline() || GateService::IsGate(apObject->formID))
        return;
    auto& known = m_marks[apObject->formID];
    const bool cNew = known.Kind != aKind || !known.Applied;
    known = {aKind, true, {}, aMoved};
    if (!cNew)
        return;

    // What went into the bag isn't in a cell any more, but it was next to the player
    const TESObjectCELL* pCell = apObject->parentCell ? apObject->parentCell : PlayerCharacter::Get()->parentCell;
    WorldMark mark{};
    if (!m_world.GetModSystem().GetServerModId(apObject->formID, mark.Id))
        return;
    mark.Kind = aKind;
    mark.Turns = aMoved ? 1 : 0;
    mark.Interior = pCell && !pCell->worldspace;
    mark.Keep = (apObject->flags & kNoRespawnFlag) != 0 || (pCell && pCell->loadedCellData && pCell->loadedCellData->encounterZone && pCell->loadedCellData->encounterZone->formID == kNeverResets);
    RequestWorldMarks request{};
    request.Marks.push_back(mark);
    m_transport.Send(request);
    spdlog::info("Shared world: thing {:X} is now {}", apObject->formID, aKind);
}

void WorldMarksService::OnBookOpened(uint32_t aFormId) noexcept
{
    if (m_transport.IsOnline())
        m_look[aFormId] = std::chrono::steady_clock::now();
}

void WorldMarksService::OnActivate(const ActivateEvent& acEvent) noexcept
{
    if (!m_transport.IsOnline() || !acEvent.pObject || !acEvent.pObject->baseForm || acEvent.pObject->IsTemporary())
        return;
    const auto cType = acEvent.pObject->baseForm->formType;
    const auto cNow = std::chrono::steady_clock::now();
    const uint32_t cFormId = acEvent.pObject->formID;
    if (cType == kActivator && IsPillar(acEvent.pObject->baseForm))
    {
        auto& pillar = m_pillars[cFormId];
        if (!pillar.Known)
        {
            pillar.Known = true;
            pillar.Open = acEvent.PreActivationOpenState == TESObjectREFR::kOpen || acEvent.PreActivationOpenState == TESObjectREFR::kOpening;
        }
        if (acEvent.pActivator == PlayerCharacter::Get())
            pillar.Used = cNow;
        return;
    }
    if (acEvent.pActivator == PlayerCharacter::Get())
    {
        m_lastActivated = cFormId;
        m_lastActivatedAt = cNow;
        // Things are in the bag right away. Seen soon, or it's forgotten when the player goes through a door next.
        if (IsItem(acEvent.pObject->baseForm))
            m_look[cFormId] = cNow - kSettle + 200ms;
        // A door says where it's going right away, the player may be out of here before it's there
        else if (IsPlainDoor(acEvent.pObject))
            m_look[cFormId] = cNow - kSettle + 400ms;
        else if (cType == kTree || cType == kFlora)
            m_look[cFormId] = cNow;
        else if (cType == kActivator)
        {
            const TESObjectCELL* pCell = acEvent.pObject->parentCell;
            const bool cInterior = pCell && !pCell->worldspace;
            if (acEvent.PreActivationOpenState != TESObjectREFR::kNone)
                m_levers.emplace(cFormId, Used{acEvent.PreActivationOpenState == TESObjectREFR::kOpen || acEvent.PreActivationOpenState == TESObjectREFR::kOpening, IsLever(acEvent.pObject)});
            else if (!cInterior)
                return;
            m_look[cFormId] = cNow;
            // A button jumps back, and nothing about it says it was used. What it moved does.
            if (cInterior && !m_before.count(cFormId))
            {
                auto& before = m_before[cFormId];
                Vector<FormType> types;
                types.push_back(FormType::Door);
                types.push_back(kActivator);
                for (TESObjectREFR* pRef : acEvent.pObject->parentCell->GetRefsByFormTypes(types))
                {
                    if (pRef == acEvent.pObject || pRef->IsTemporary() || pRef->IsDisabled() || pRef->IsDeleted() || !pRef->GetNiNode() || IsPillar(pRef->baseForm) || IsMoving(pRef))
                        continue;
                    if (pRef->baseForm->formType == FormType::Door ? IsPlainDoor(pRef) : pRef->GetOpenState() != TESObjectREFR::kNone)
                        before.push_back({pRef->formID, IsOpen(pRef)});
                }
            }
        }
    }
    // One of the people this game moves, going through a door. The others may have it the other way round, or come later.
    else if (IsPlainDoor(acEvent.pObject) && acEvent.pActivator && acEvent.pActivator->GetExtension() && !acEvent.pActivator->GetExtension()->IsRemote())
        m_npcDoors[cFormId].Used = cNow; // this runs in the main loop already, out of the queue
}

void WorldMarksService::UpdateNpcDoors() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = m_npcDoors.begin(); it != m_npcDoors.end();)
    {
        auto& [formId, door] = *it;
        auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(formId));
        if (cNow - door.Used > kNpcDoorWatch || !pObject || !pObject->baseForm || !pObject->parentCell || !pObject->parentCell->IsAttached() || !pObject->GetNiNode())
        {
            it = m_npcDoors.erase(it);
            continue;
        }
        const bool cOpen = IsOpen(pObject);
        const auto mark = m_marks.find(formId);
        if (door.Since == TimePoint{} || cOpen != door.Open || IsMoving(pObject))
        {
            door.Open = cOpen;
            door.Since = cNow;
        }
        // "Open" and "closed" both mean "not locked" to the others. Whether a door is locked isn't up to people with a key.
        else if (cNow - door.Since >= kNpcDoorRest && !m_look.count(formId) && (mark != m_marks.end() ? mark->second.Applied : !pObject->GetLock()))
            Report(pObject, cOpen ? WorldMark::kOpen : WorldMark::kClosed);
        ++it;
    }
}

// Unlocked by the player, with a key or a pick. Not by the time of day or an NPC's routine.
void WorldMarksService::OnLockChange(const LockChangeEvent& acEvent) noexcept
{
    const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(acEvent.FormId));
    if (acEvent.IsLocked || !pObject || !pObject->baseForm || pObject->baseForm->formType != FormType::Door || m_lastActivated != acEvent.FormId)
        return;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - m_lastActivatedAt < 1s || cNow - m_lastLockpicking < 2s)
        Report(pObject, WorldMark::kUnlocked);
}

void WorldMarksService::OnMarks(const NotifyWorldMarks& acMessage) noexcept
{
    for (const auto& mark : acMessage.Marks)
    {
        const uint32_t cFormId = m_world.GetModSystem().GetGameId(mark.Id);
        if (cFormId && mark.Kind == WorldMark::kDismissed)
            LetGo(cFormId);
        else if (cFormId && mark.Kind == WorldMark::kScript)
            m_scriptsFromServer[cFormId] = {mark.State.c_str(), mark.Value};
        else if (cFormId && mark.Kind == WorldMark::kValue)
            m_valuesFromServer[cFormId] = mark.Value;
        else if (cFormId && (mark.Kind == WorldMark::kTurned || mark.Kind == WorldMark::kTurnedBefore))
        {
            const bool cNew = !m_pillars.count(cFormId);
            auto& pillar = m_pillars[cFormId];
            pillar.Wanted = mark.Turns;
            pillar.WantedAt = std::chrono::steady_clock::now();
            if (cNew && mark.Kind == WorldMark::kTurnedBefore)
                pillar.Turns = mark.Turns;
        }
        else if (cFormId && mark.Kind == WorldMark::kRolled)
        {
            const uint32_t cBase = mark.Base ? m_world.GetModSystem().GetGameId(mark.Base) : 0;
            if (cBase)
                m_rolled[cFormId] = cBase;
            else
                m_rolled.erase(cFormId);
        }
        else if (cFormId)
            m_marks[cFormId] = {mark.Kind, false, {}, mark.Turns == 1};
    }
    spdlog::info("Shared world: {} things changed by others", acMessage.Marks.size());
}

// A plate that was stepped on, a trap that fell, a coffin somebody climbed out of: only their scripts know. Whoever comes
// later found them all untouched. The same for gates that a trigger or a fight opens and closes.
void WorldMarksService::UpdateScripts() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - m_lastScripts < 2s || !m_world.ctx().at<SharedWorldService>().IsPlaying())
        return;
    m_lastScripts = cNow;
    QueueMainLoopTask([this, cNow]() {
        if (!m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
            return;
        std::vector<std::pair<uint32_t, bool>> gates;
        std::vector<std::pair<uint32_t, const char*>> animations;
        RequestWorldMarks request{};
        ForEachScript([&](uint32_t aFormId, const KnownScript& acKnown, ScriptObject& aObject) {
            if (aFormId >= 0xFF000000)
                return;
            auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
            if (!pObject || !pObject->baseForm || !pObject->parentCell || !pObject->parentCell->IsAttached() || pObject->IsDisabled() || pObject->IsDeleted())
                return;
            if (acKnown.Gate)
            {
                if (!pObject->parentCell->worldspace && pObject->GetNiNode() && !IsMoving(pObject))
                    gates.push_back({aFormId, IsOpen(pObject)});
                return;
            }
            m_marks.erase(aFormId); // plates were taken for levers before version -map13
            BSScript::Variable* pVariable = acKnown.Variable >= 0 && aObject.Variables[acKnown.Variable].type == acKnown.Type ? &aObject.Variables[acKnown.Variable] : nullptr;
            const std::string cState = aObject.State.data ? aObject.State.data : "";
            const float cCount = !pVariable ? 0.f : acKnown.Type == BSScript::Variable::kBoolean ? (pVariable->data.b ? 1.f : 0.f) : static_cast<float>(pVariable->data.i);
            const auto [it, cNew] = m_scripts.try_emplace(aFormId);
            auto& script = it->second;
            if (cNew || cNow - script.Seen > 5s) // its place just loaded
                script = {cState, cState, cCount, cCount, cNow, cNow};
            script.Seen = cNow;
            if (script.State != cState || script.Count != cCount)
            {
                script.State = cState;
                script.Count = cCount;
                script.Since = cNow;
                script.Moved = true;
                return;
            }
            const bool cLid = pVariable && acKnown.Type == BSScript::Variable::kBoolean;
            // A lid somebody else opened is put aside right away, not when the player stands in front of it already
            const bool cJustLoaded = cLid && !script.Moved && (cCount != 0.f || m_scriptsFromServer.count(aFormId));
            if (cNow - script.Since < 5s && !cJustLoaded)
                return;
            if (const auto wanted = m_scriptsFromServer.find(aFormId); wanted != m_scriptsFromServer.end())
            {
                const auto [state, count] = wanted->second;
                m_scriptsFromServer.erase(wanted);
                const bool cSame = _stricmp(state.c_str(), cState.c_str()) == 0 && count == cCount;
                // Unless something happened to it here in the meantime, that's newer
                if (cSame || (script.Known == script.State && script.KnownCount == script.Count))
                {
                    if (!cSame)
                    {
                        aObject.State.Set(state.c_str());
                        if (pVariable && acKnown.Type == BSScript::Variable::kBoolean)
                            pVariable->data.b = count != 0.f;
                        else if (pVariable)
                            pVariable->data.i = static_cast<int32_t>(count);
                        if (_stricmp(aObject.pType->Name, "TrapBear") == 0)
                            animations.push_back({aFormId, _stricmp(state.c_str(), "Open") == 0 ? "StartOpen" : "Trigger01"});
                        else if (_stricmp(aObject.pType->Name, "Tripwire") == 0 && _stricmp(state.c_str(), "DoNothing") == 0)
                            animations.push_back({aFormId, "Trigger"});
                        else if (acKnown.Type == BSScript::Variable::kBoolean)
                            animations.push_back({aFormId, count != 0.f ? "OpenStart" : "SnapClosed"});
                        spdlog::info("Shared world: {} {:X} goes from '{}' {} to '{}' {}", aObject.pType->Name, aFormId, cState, cCount, state, count);
                    }
                    script.Known = script.State = state;
                    script.KnownCount = script.Count = count;
                    if (!cSame)
                    {
                        script.Since = cNow;
                        script.Moved = true;
                    }
                    return;
                }
            }
            // Six seconds until it's all the way down. A lid that's open since before can be looked at right away.
            if (cLid && script.PoseTries < 3 && cNow - script.PoseAt >= 10s && (cNow - script.Since >= 8s || (!script.Moved && cCount != 0.f)))
            {
                const int cPose = GetLidPose(pObject);
                if (cPose >= 0 && (cPose != 0) != (cCount != 0.f))
                {
                    script.PoseAt = cNow;
                    ++script.PoseTries;
                    // It may be in the middle of something that doesn't listen to "open"
                    if (cCount != 0.f && script.PoseTries > 1)
                        animations.push_back({aFormId, "SnapClosed"});
                    animations.push_back({aFormId, cCount != 0.f ? "OpenStart" : "SnapClosed"});
                    spdlog::info("Shared world: the lid {:X} is {} but looks {}, putting it right (try {})", aFormId, cCount != 0.f ? "open" : "closed", cPose ? "open" : "closed", script.PoseTries);
                }
                else if (cPose >= 0)
                    script.PoseTries = 0;
            }
            if (script.Known == script.State && script.KnownCount == script.Count)
                return;
            script.Known = script.State;
            script.KnownCount = script.Count;
            WorldMark mark{};
            if (!m_world.GetModSystem().GetServerModId(aFormId, mark.Id))
                return;
            mark.Kind = WorldMark::kScript;
            mark.State = script.State.c_str();
            mark.Value = script.Count;
            mark.Interior = !pObject->parentCell->worldspace;
            mark.Keep = (pObject->flags & kNoRespawnFlag) != 0;
            request.Marks.push_back(mark);
            spdlog::info("Shared world: {} {:X} is now '{}' {}", aObject.pType->Name, aFormId, script.State, script.Count);
        });
        if (!request.Marks.empty())
            m_transport.Send(request);
        for (const auto& [formId, pName] : animations)
        {
            auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(formId));
            if (pObject && pObject->GetNiNode())
            {
                BSFixedString name(pName);
                pObject->PlayAnimation(&name);
            }
        }
        for (const auto& [formId, isOpen] : gates)
        {
            const auto [it, cNew] = m_scripts.try_emplace(formId);
            auto& gate = it->second;
            const float cOpen = isOpen ? 1.f : 0.f;
            if (cNew || cNow - gate.Seen > 5s)
                gate = {"", "", cOpen, cOpen, cNow, cNow, true};
            gate.Seen = cNow;
            if (gate.Count != cOpen)
            {
                gate.Count = cOpen;
                gate.Since = cNow;
            }
            // Long enough for the player's own levers and buttons to be dealt with first
            else if (gate.Count != gate.KnownCount && cNow - gate.Since >= kSpringBack + 4s)
            {
                const auto mark = m_marks.find(formId);
                if (mark != m_marks.end() && !mark->second.Applied)
                    continue;
                gate.KnownCount = gate.Count;
                Report(Cast<TESObjectREFR>(TESForm::GetById(formId)), isOpen ? WorldMark::kOpen : WorldMark::kClosed, true);
            }
        }
    });
}

bool WorldMarksService::IsScripted(uint32_t aFormId) const noexcept
{
    const auto it = m_scripts.find(aFormId);
    return it != m_scripts.end() && !it->second.Gate;
}

std::string WorldMarksService::DescribeScripts() noexcept
{
    std::string text;
    ForEachScript([&](uint32_t aFormId, const KnownScript& acKnown, ScriptObject& aObject) {
        const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
        const auto& variable = aObject.Variables[std::max(acKnown.Variable, 0)];
        text += fmt::format("{:08X} {} '{}' type {} value {} {}\n", aFormId, aObject.pType->Name, aObject.State.data ? aObject.State.data : "", static_cast<uint64_t>(variable.type), variable.data.i, pObject && pObject->parentCell && pObject->parentCell->IsAttached() ? "here" : "");
    });
    return text;
}

// Quests count with global variables: tusks brought, favors done in a town. The scripts run in every game, but a game that
// missed one, or counted twice, would be off for good. The server keeps them all and the last change counts for everyone.
void WorldMarksService::UpdateValues() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - m_lastValues < 1s || !m_world.ctx().at<SharedWorldService>().IsPlaying())
        return;
    m_lastValues = cNow;
    RequestWorldMarks request{};
    const Mod* pSurvival = ModManager::Get()->GetByName("ccqdrsse001-survivalmode.esl");
    for (TESGlobal* pGlobal : ModManager::Get()->globals)
    {
        if (!pGlobal || (pGlobal->flags & kConstantFlag) || pGlobal->IsTemporary() || std::find(std::begin(kOwnValues), std::end(kOwnValues), pGlobal->formID) != std::end(kOwnValues))
            continue;
        if (pSurvival && pSurvival->IsLoaded() && (pGlobal->formID & (pSurvival->IsLite() ? 0xFFFFF000 : 0xFF000000)) == pSurvival->GetFormId(0))
            continue;
        const auto [it, cNew] = m_values.try_emplace(pGlobal->formID, Value{pGlobal->f, pGlobal->f, cNow});
        auto& value = it->second;
        if (const auto wanted = m_valuesFromServer.find(pGlobal->formID); wanted != m_valuesFromServer.end())
        {
            if (pGlobal->f != wanted->second)
            {
                spdlog::info("Shared world: number {:X} goes from {} to {}", pGlobal->formID, pGlobal->f, wanted->second);
                pGlobal->f = wanted->second;
                pGlobal->MarkChanged(2);
            }
            value = {wanted->second, wanted->second, cNow};
            m_valuesFromServer.erase(wanted);
        }
        if (pGlobal->f != value.Changed)
        {
            value.Changed = pGlobal->f;
            value.Since = cNow;
        }
        else if (value.Changed != value.Known && cNow - value.Since >= 3s)
        {
            value.Known = value.Changed;
            WorldMark mark{};
            mark.Kind = WorldMark::kValue;
            mark.Value = value.Known;
            if (m_world.GetModSystem().GetServerModId(pGlobal->formID, mark.Id))
                request.Marks.push_back(mark);
            spdlog::info("Shared world: number {:X} is now {}", pGlobal->formID, value.Known);
        }
    }
    m_valuesFromServer.clear();
    if (!request.Marks.empty())
        m_transport.Send(request);
}

// A potion on a shelf that's "some potion" to the game becomes another one in every game. The first player to see it
// decides which one it is.
void WorldMarksService::UpdateRolled() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - m_lastRolled < 500ms || !m_world.ctx().at<SharedWorldService>().IsPlaying())
        return;
    m_lastRolled = cNow;
    QueueMainLoopTask([this, cTurn = m_nextCell++]() {
        TES* pTES = TES::Get();
        PlayerCharacter* pPlayer = PlayerCharacter::Get();
        if (!pTES || !pPlayer || !pPlayer->parentCell)
            return;
        TESObjectCELL* pCell = pPlayer->parentCell;
        const bool cInterior = !pCell->worldspace;
        // Outdoors one of the cells around at a time, and the own one every other time
        if (!cInterior && (cTurn & 1) && pTES->cells && pTES->cells->arr && pTES->cells->dimension)
            pCell = pTES->cells->arr[(cTurn / 2) % (pTES->cells->dimension * pTES->cells->dimension)];
        if (!pCell || !pCell->IsAttached())
            return;
        Vector<std::pair<uint32_t, uint32_t>> loaded;
        Vector<FormType> types;
        for (const int cType : {23, 26, 27, 30, 32, 41, 42, 46, 52})
            types.push_back(static_cast<FormType>(cType));
        for (const TESObjectREFR* pRef : pCell->GetRefsByFormTypes(types))
        {
            if (!pRef->IsTemporary() && !pRef->baseForm->IsTemporary() && !pRef->IsDisabled() && !pRef->IsDeleted() && pRef->extraData.Contains(ExtraDataType::LeveledItemBase) && !pRef->extraData.Contains(ExtraDataType::AliasInstanceArray))
                loaded.push_back({pRef->formID, pRef->baseForm->formID});
        }
        Vector<uint32_t> empty;
        Vector<FormType> activators;
        activators.push_back(kActivator);
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(activators))
        {
            if (!pRef->IsTemporary() && !pRef->IsDisabled() && !pRef->IsDeleted() && GetDamage(pRef) > 0)
                empty.push_back(pRef->formID);
        }
        if (!empty.empty())
            World::Get().GetRunner().Queue([this, empty]() {
                for (const uint32_t cFormId : empty)
                {
                    // Not while it's about to be filled up again
                    const auto it = m_marks.find(cFormId);
                    if (it != m_marks.end() && (it->second.Kind == WorldMark::kMined || !it->second.Applied || std::chrono::steady_clock::now() - it->second.Due < 10s))
                        continue;
                    Report(Cast<TESObjectREFR>(TESForm::GetById(cFormId)), WorldMark::kMined);
                }
            });
        if (!loaded.empty())
            World::Get().GetRunner().Queue([this, loaded, cInterior]() { CompareRolled(loaded, cInterior); });
    });
}

void WorldMarksService::CompareRolled(const Vector<std::pair<uint32_t, uint32_t>>& acLoaded, bool aInterior) noexcept
{
    if (!m_transport.IsOnline())
        return;
    const auto& modSystem = m_world.GetModSystem();
    RequestWorldMarks request{};
    for (const auto& [formId, baseId] : acLoaded)
    {
        const auto it = m_rolled.find(formId);
        if (it != m_rolled.end() && it->second == baseId)
            continue;
        if (const auto markIt = m_marks.find(formId); markIt != m_marks.end() && markIt->second.Kind == WorldMark::kTaken)
            continue; // about to be gone here too
        if (it == m_rolled.end())
        {
            m_rolled[formId] = baseId;
            WorldMark mark{};
            mark.Kind = WorldMark::kRolled;
            mark.Interior = aInterior;
            if (const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(formId)))
                mark.Keep = (pObject->flags & kNoRespawnFlag) != 0;
            if (modSystem.GetServerModId(formId, mark.Id) && modSystem.GetServerModId(baseId, mark.Base))
                request.Marks.push_back(mark);
            continue;
        }
        QueueMainLoopTask([cFormId = formId, cBase = it->second]() {
            auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
            auto* pBase = Cast<TESBoundObject>(TESForm::GetById(cBase));
            if (!pObject || !pBase || !pObject->parentCell || pObject->IsDisabled() || pObject->IsDeleted())
                return;
            spdlog::info("Shared world: {:X} is {:X} here and {:X} for the others, changing it", cFormId, pObject->baseForm ? pObject->baseForm->formID : 0, cBase);
            pObject->SetObjectReference(pBase);
            pObject->MarkChanged(kBaseChange);
            pObject->DisableImpl();
            pObject->EnableImpl();
        });
    }
    if (!request.Marks.empty())
        m_transport.Send(request);
}

void WorldMarksService::UpdatePillars() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto& [formId, pillar] : m_pillars)
    {
        auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(formId));
        if (!pObject || !pObject->baseForm || !pObject->parentCell || !pObject->parentCell->IsAttached() || !pObject->GetNiNode())
        {
            pillar.Known = false;
            pillar.Loaded = {};
            continue;
        }
        if (pillar.Loaded == TimePoint{})
            pillar.Loaded = cNow;
        const bool cOpen = IsOpen(pObject);
        if (!pillar.Known)
        {
            pillar.Known = true;
            pillar.Open = cOpen;
        }
        if (cOpen != pillar.Open)
        {
            pillar.Open = cOpen;
            pillar.Turns = (pillar.Turns + 1) % 3;
            pillar.LastTurn = cNow;
            if (cNow - pillar.Used < 3s)
            {
                pillar.Used = {};
                pillar.Wanted = pillar.Turns;
                pillar.WantedAt = cNow;
                WorldMark mark{};
                mark.Kind = WorldMark::kTurned;
                mark.Interior = !pObject->parentCell->worldspace;
                RequestWorldMarks request{};
                if (m_world.GetModSystem().GetServerModId(formId, mark.Id))
                {
                    request.Marks.push_back(mark);
                    m_transport.Send(request);
                }
                spdlog::info("Shared world: pillar {:X} turned, {} now", formId, pillar.Turns);
            }
            continue;
        }
        if (pillar.Turns == pillar.Wanted || cNow - pillar.LastTurn < 5s || cNow - pillar.WantedAt < 5s || cNow - pillar.Loaded < kLeverDelay)
            continue;
        pillar.LastTurn = cNow; // it says so itself once it moves, above
        spdlog::info("Shared world: pillar {:X} is on {} here and on {} for the others, turning it", formId, pillar.Turns, pillar.Wanted);
        QueueMainLoopTask([cFormId = formId]() {
            auto* pLoaded = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
            if (!pLoaded || !pLoaded->baseForm || !pLoaded->parentCell)
                return;
            s_applying = true;
            pLoaded->Activate(PlayerCharacter::Get(), 0, nullptr, 1, 0);
            s_applying = false;
        });
    }
}

// Hired, or let go: the server knows who is whose, so no two players have the same one behind them
void WorldMarksService::UpdateFollowers() noexcept
{
    if (!m_world.ctx().at<SharedWorldService>().IsPlaying())
        return;
    SharedCharacter::TakeBackGifts();
    RequestWorldMarks request{};
    for (uint32_t slot = 0; slot < 2; ++slot)
    {
        const uint32_t cFollower = SharedCharacter::GetFollower(slot);
        if (cFollower == m_followers[slot])
            continue;
        WorldMark mark{};
        if (m_followers[slot] && m_world.GetModSystem().GetServerModId(m_followers[slot], mark.Id))
        {
            mark.Kind = WorldMark::kDismissed;
            request.Marks.push_back(mark);
        }
        if (cFollower && m_world.GetModSystem().GetServerModId(cFollower, mark.Id))
        {
            mark.Kind = WorldMark::kHired;
            request.Marks.push_back(mark);
        }
        m_followers[slot] = cFollower;
    }
    if (!request.Marks.empty())
        m_transport.Send(request);
}

void WorldMarksService::LetGo(uint32_t aFormId) noexcept
{
    SharedCharacter::Data keep{};
    bool mine = false;
    for (uint32_t slot = 0; slot < 2; ++slot)
    {
        const uint32_t cFollower = SharedCharacter::GetFollower(slot);
        mine |= cFollower == aFormId;
        keep.Followers[slot] = m_followers[slot] = cFollower == aFormId ? 0 : cFollower;
    }
    if (!mine)
        return;
    SharedCharacter::ApplyFollowers(keep);
    const auto* pActor = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
    const auto* pName = pActor ? Cast<TESFullName>(pActor->baseForm) : nullptr;
    m_world.GetOverlayService().SendSystemMessage(fmt::format("{} already follows another player.", pName && pName->value.AsAscii() ? pName->value.AsAscii() : "This follower"));
}

void WorldMarksService::ReportMoved(uint32_t aButton, bool aSprangBack, bool aDoorsOnly) noexcept
{
    const auto it = m_before.find(aButton);
    if (it == m_before.end())
        return;
    for (const auto& [formId, wasOpen] : it->second)
    {
        auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(formId));
        if (!pObject || !pObject->baseForm || !pObject->parentCell || !pObject->GetNiNode() || IsMoving(pObject) || IsOpen(pObject) == wasOpen || m_look.count(formId))
            continue;
        // A lever that stays moves it in the other games as well, once it's pulled there. What isn't a lever is not used again
        // there, so a door that it opened has to be told.
        if (aDoorsOnly ? pObject->baseForm->formType == FormType::Door : aSprangBack || m_marks.count(formId))
            Report(pObject, IsOpen(pObject) ? WorldMark::kOpen : WorldMark::kClosed, true);
    }
    m_before.erase(it);
}

// What became of something this player just used
void WorldMarksService::Look(uint32_t aFormId) noexcept
{
    auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
    if (!pObject || !pObject->baseForm)
        return;
    if (pObject->baseForm->formType == FormType::Door)
    {
        // Left behind already. A door that isn't there says it's closed.
        if (pObject->parentCell && pObject->parentCell->IsAttached())
            Report(pObject, IsOpen(pObject) ? WorldMark::kOpen : WorldMark::kClosed);
    }
    else if (pObject->baseForm->formType == kActivator)
    {
        // Only those that stay the way they were put. A button jumps back.
        const auto cBefore = m_levers.find(aFormId);
        const bool cStayed = !IsScripted(aFormId) && cBefore != m_levers.end() && cBefore->second.Open != IsOpen(pObject);
        const bool cLever = cBefore != m_levers.end() && cBefore->second.Lever;
        if (cStayed && cLever)
            Report(pObject, IsOpen(pObject) ? WorldMark::kOpen : WorldMark::kClosed);
        m_levers.erase(aFormId);
        ReportMoved(aFormId, !cStayed, cStayed && !cLever);
    }
    else if (IsItem(pObject->baseForm))
    {
        // Books are read first, and put back or taken later
        if (pObject->IsDeleted() || pObject->IsDisabled() || !pObject->parentCell)
            Report(pObject, WorldMark::kTaken);
    }
    else if (pObject->flags & kHarvestedFlag)
        Report(pObject, WorldMark::kHarvested);
}

void WorldMarksService::Apply(TESObjectREFR* apObject, uint8_t aKind, bool aAgain, bool aMoved) noexcept
{
    if (GateService::IsGate(apObject->formID)) // the server has more to say about those
        return;
    const auto cType = apObject->baseForm->formType;
    const auto cSetHarvested = [apObject](bool aHarvested)
    {
        if (((apObject->flags & kHarvestedFlag) != 0) == aHarvested)
            return;
        if (aHarvested)
            apObject->flags |= kHarvestedFlag;
        else
            apObject->flags &= ~kHarvestedFlag;
        apObject->MarkChanged(kHarvestedChange);
        if (!apObject->IsDisabled()) // the model is picked when it's built
        {
            apObject->DisableImpl();
            apObject->EnableImpl();
        }
    };
    switch (aKind)
    {
    case WorldMark::kTaken:
        // Not deleted: the game may still want to know it, for a quest
        if (!apObject->IsDisabled() && !apObject->IsDeleted())
            aAgain ? apObject->DisableImpl() : apObject->Disable();
        break;
    case WorldMark::kHarvested:
        cSetHarvested(true);
        break;
    case WorldMark::kMined:
        // What the vein's own script does when nothing is left. It also remembers how much there was, so it has to do it itself.
        if (cType == kActivator && GetDamage(apObject) <= 0)
        {
            RunScript(apObject, "depleteOreDueToFailure");
            spdlog::info("Shared world: vein {:X} was mined empty by someone else", apObject->formID);
        }
        break;
    case WorldMark::kBack:
        if (cType == kTree || cType == kFlora)
            cSetHarvested(false);
        else if (cType == kActivator)
        {
            if (GetDamage(apObject) > 0)
                RunScript(apObject, "onReset");
        }
        else if (cType != FormType::Door && apObject->IsDisabled() && !apObject->IsDeleted())
        {
            apObject->EnableImpl();
        }
        break;
    case WorldMark::kUnlocked:
    case WorldMark::kOpen:
    case WorldMark::kClosed:
        if (cType == kActivator && IsOpen(apObject) != (aKind == WorldMark::kOpen))
        {
            // The server still has shrines, racks and fishing spots from before, all of them once taken for levers
            if (!aMoved && !IsLever(apObject))
                break;
            // Pulling it also moves what hangs on it: a bridge, a gate
            s_applying = true;
            // Many gates don't listen to a player
            apObject->Activate(aMoved ? apObject : PlayerCharacter::Get(), 0, nullptr, 1, 0);
            s_applying = false;
            spdlog::info("Shared world: lever {:X} was used by someone else, doing it here too", apObject->formID);
        }
        if (cType != FormType::Door)
            break;
        if (Lock* pLock = apObject->GetLock(); pLock && pLock->IsLocked())
        {
            pLock->SetLock(false);
            apObject->LockChange();
        }
        if (aKind != WorldMark::kUnlocked && IsPlainDoor(apObject) && IsOpen(apObject) != (aKind == WorldMark::kOpen))
            SetOpen(apObject, aKind == WorldMark::kOpen);
        break;
    default: break;
    }
}

// Doors without a loading screen, and plants. Not locks, people lock their shops in the evening. And nothing somebody is just using
bool WorldMarksService::IsOff(TESObjectREFR* apObject, const Mark& acMark) const noexcept
{
    if (GateService::IsGate(apObject->formID))
        return false;
    if (!apObject->baseForm || !apObject->GetNiNode() || m_look.count(apObject->formID) || m_npcDoors.count(apObject->formID))
        return false;
    const auto cType = apObject->baseForm->formType;
    if (acMark.Kind == WorldMark::kOpen || acMark.Kind == WorldMark::kClosed)
    {
        const Lock* pLock = apObject->GetLock();
        return IsPlainDoor(apObject) && !IsMoving(apObject) && !(pLock && pLock->IsLocked()) && !m_scripts.count(apObject->formID) && IsOpen(apObject) != (acMark.Kind == WorldMark::kOpen);
    }
    return acMark.Kind == WorldMark::kHarvested && (cType == kTree || cType == kFlora) && !(apObject->flags & kHarvestedFlag);
}

void WorldMarksService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - m_lastCheck < kCheckInterval)
        return;
    m_lastCheck = cNow;
    if (UI::Get() && UI::Get()->GetMenuOpen(BSFixedString("Lockpicking Menu")))
        m_lastLockpicking = cNow;
    if (!m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    UpdateFollowers();
    UpdatePillars();
    UpdateRolled();
    UpdateValues();
    UpdateScripts();
    UpdateNpcDoors();
    // Still reading: whether the book is taken is decided at the end
    if (UI::Get() && UI::Get()->GetMenuOpen(BSFixedString("Book Menu")))
    {
        for (auto& [formId, at] : m_look)
        {
            const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(formId));
            if (pObject && pObject->baseForm && pObject->baseForm->formType == kBook && !pObject->IsDeleted())
                at = cNow;
        }
    }

    for (auto it = m_look.begin(); it != m_look.end();)
    {
        if (cNow - it->second < kSettle)
        {
            ++it;
            continue;
        }
        auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(it->first));
        if (pObject && pObject->baseForm && (pObject->baseForm->formType == kActivator || pObject->baseForm->formType == FormType::Door) && IsMoving(pObject) && cNow - it->second < 10s)
        {
            if (pObject->baseForm->formType == FormType::Door)
                Look(it->first);
            ++it;
            continue;
        }
        // Turning pillars and levers that spring back say they're open for as long as they move. Taken for a lever that
        // stays, the later player's pillar turned once more each time the place loaded.
        if (pObject && pObject->baseForm && pObject->baseForm->formType == kActivator && cNow - it->second < kSpringBack)
        {
            ++it;
            continue;
        }
        Look(it->first);
        it = m_look.erase(it);
    }

    for (auto& [formId, mark] : m_marks)
    {
        auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(formId));
        const bool cLoaded = pObject && pObject->parentCell && pObject->parentCell->IsAttached();
        if (!cLoaded)
        {
            mark.Applied = false; // again when it loads the next time
            mark.Due = {};
            mark.Off = {};
            mark.Tries = 0;
        }
        // Something brought it back, like the change to what it is for the others. Or it never went: the script way of
        // disabling refuses things that come and go together with another one.
        else if (mark.Applied && mark.Kind == WorldMark::kTaken && !m_look.count(formId) && !pObject->IsDisabled() && !pObject->IsDeleted() && cNow - mark.Due > 2s)
        {
            mark.Due = cNow;
            QueueMainLoopTask([cFormId = formId]() {
                auto* pLoaded = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
                if (pLoaded && pLoaded->baseForm && pLoaded->parentCell)
                    Apply(pLoaded, WorldMark::kTaken, true);
            });
        }
        // Put right once already, or this player did it, and now it's different: the word of somebody going through the door got lost
        else if (mark.Applied && IsOff(pObject, mark))
        {
            if (mark.Off == TimePoint{})
                mark.Off = cNow;
            const auto cFor = mark.Kind == WorldMark::kHarvested ? kOffFor : kDoorOffFor;
            if (cNow - mark.Off < cFor || cNow - mark.Due < cFor || mark.Tries > kOffTries)
                continue;
            ++mark.Tries;
            if (m_mended.size() < 32)
                m_mended.push_back({formId, mark.Kind, mark.Tries, std::chrono::duration<float>(cNow - mark.Off).count()});
            mark.Due = cNow;
            mark.Off = {};
            if (mark.Tries > kOffTries) // something here wants it otherwise, a script most likely
                continue;
            spdlog::info("Shared world: {:X} wasn't {} any more, put right", formId, mark.Kind);
            QueueMainLoopTask([cFormId = formId, cKind = mark.Kind]() {
                auto* pLoaded = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
                if (pLoaded && pLoaded->baseForm && pLoaded->parentCell)
                    Apply(pLoaded, cKind);
            });
        }
        else if (mark.Applied)
            mark.Off = {};
        else if (!mark.Applied && !m_look.count(formId) && pObject->baseForm && ((pObject->baseForm->formType != FormType::Door && pObject->baseForm->formType != kActivator) || pObject->GetNiNode()))
        {
            if (IsPillar(pObject->baseForm))
            {
                mark.Applied = true; // from version -map6, which took them for levers
                continue;
            }
            if (pObject->baseForm->formType == kActivator)
            {
                if (mark.Due == TimePoint{})
                    mark.Due = cNow + kLeverDelay + (mark.Moved ? kSpringBack + 2s : 0s);
                if (cNow < mark.Due)
                    continue;
                // First the pillars, then the lever that checks them
                if (std::any_of(m_pillars.begin(), m_pillars.end(), [](const auto& acPillar) { return acPillar.second.Loaded != TimePoint{} && acPillar.second.Turns != acPillar.second.Wanted; }))
                {
                    mark.Due = cNow + kLeverDelay;
                    continue;
                }
            }
            mark.Applied = true;
            mark.Due = cNow;
            // Between two frames: this runs on another thread, while the game may be drawing
            QueueMainLoopTask([cFormId = formId, cKind = mark.Kind, cMoved = mark.Moved]() {
                auto* pLoaded = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
                if (pLoaded && pLoaded->baseForm && pLoaded->parentCell)
                    Apply(pLoaded, cKind, false, cMoved);
            });
        }
    }
}
