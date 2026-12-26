#include <TiltedOnlinePCH.h>

#include <Services/ImguiService.h>
#include <Services/ModEffectService.h>
#include <Services/NpcTalkService.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifyNpcVoice.h>
#include <Messages/RequestNpcTalk.h>

#include <Components/TESFullName.h>
#include <Forms/TESClass.h>
#include <Forms/TESFaction.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESRace.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>
#include <Structs/VoiceCodec.h>

#include <imgui.h>
#include <map>

// What NPCs can smoke, all from the server's mod pack
struct SmokeKind
{
    const char* cpName;
    const char* cpItem; // what the names of the filled ones start with
    uint32_t EmptyId;   // stays behind, in the mod's numbers
    const char* cpEvent;
    const char* cpEventFemale;
    std::chrono::milliseconds Exhale;
    std::chrono::milliseconds End;
};

namespace
{
constexpr const char* kSmokeMod = "Cannabis.esp";
constexpr uint32_t kExhaleEffect = 0x46435;
constexpr float kSmellsIt = 900.f;
constexpr auto kLooksForPlace = 600s;
constexpr auto kGetsUp = 400ms;
constexpr auto kSmokesFor = 50s; // the last puff starts before this, so about a minute
constexpr float kWalkedOff = 150.f;
constexpr auto kReactAgain = 25s; // anyone, and the same guard
constexpr auto kSamePersonAgain = 300s;
const SmokeKind kSmokeKinds[] = {
    {"joint", "Joint Of", 0, "CannabisSmokeJoint", nullptr, 6000ms, 9800ms},
    {"blunt", "Blunt Of", 0, "CannabisSmokeBlunt", nullptr, 6000ms, 9800ms},
    {"bong", "DragonBong Full", 0x9ED99, "CannabisSmokeDragonBong", nullptr, 9000ms, 11000ms},
    {"gourd pipe", "Gourd Pipe Full", 0xA1E25, "CannabisSmokeGourdpipe", nullptr, 7000ms, 9800ms},
    {"long pipe", "Longpipe Full", 0x1917, "CannabisSmokeLongPipeBone", "CannabisSmokeLongPipeBoneFemale", 7000ms, 9800ms},
    {"bone pipe", "Bone Longpipe Full", 0x581C3, "CannabisSmokeLongPipeBone", "CannabisSmokeLongPipeBoneFemale", 7000ms, 9800ms},
};

constexpr bool kKnowsSeen = false;     // HasLOS and GetAnimationVariableBool haven't been tried in the game yet
constexpr float kSeesFar = 2500.f;
constexpr float kSeesClose = 450.f; // whatever is in between
constexpr float kReach = 400.f;        // about six meters
constexpr float kReachTalking = 700.f; // someone they were talking to already
constexpr float kNearby = 1000.f;
constexpr float kCanHear = 1500.f;
constexpr auto kMouthStep = 50ms;
constexpr float kInFront = 0.7f;       // radians to each side
constexpr auto kStillTalking = 60s;
constexpr auto kThinking = 30s; // looks at the player that long without an answer
constexpr auto kLookAfter = 6s;
constexpr uint32_t kIsPerson = 0x13794; // keyword ActorTypeNPC

std::string NameOf(TESForm* apForm) noexcept
{
    const auto* pName = apForm ? Cast<TESFullName>(apForm) : nullptr;
    const char* cpName = pName ? pName->value.AsAscii() : nullptr;
    return cpName ? cpName : "";
}

bool IsFemale(const Actor* apActor) noexcept
{
    const auto* pNpc = Cast<TESNPC>(apActor->baseForm);
    return pNpc && pNpc->actorData.actorBaseFlags & 1;
}

// A Papyrus native, under the first of these types that has it
const void* FindNative(std::initializer_list<const char*> aTypes, const char* acpName) noexcept
{
    for (const char* cpType : aTypes)
    {
        if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(cpType, acpName))
            return pFunction;
    }
    spdlog::error("No Papyrus function {}", acpName);
    return nullptr;
}

bool IsPerson(const Actor* apActor) noexcept
{
    static const void* s_pAddress = FindNative({"Form", "ObjectReference", "Actor"}, "HasKeyword");
    static const PapyrusFunction<bool, TESForm, TESForm*> s_hasKeyword(s_pAddress);
    TESForm* pKeyword = TESForm::GetById(kIsPerson);
    return !s_pAddress || !pKeyword || s_hasKeyword(apActor, pKeyword);
}

void LookAt(Actor* apActor, Actor* apTarget) noexcept
{
    static const void* s_pSetAddress = FindNative({"Actor", "ObjectReference"}, "SetLookAt");
    static const void* s_pClearAddress = FindNative({"Actor", "ObjectReference"}, "ClearLookAt");
    static const PapyrusFunction<void, Actor, TESObjectREFR*, bool> s_setLookAt(s_pSetAddress);
    static const PapyrusFunction<void, Actor> s_clearLookAt(s_pClearAddress);
    if (!s_pSetAddress || !s_pClearAddress)
        return;
    if (apTarget && !apActor->IsInCombat())
        s_setLookAt(apActor, apTarget, false);
    else
        s_clearLookAt(apActor);
}

// Calls a Papyrus native, or gives aDefault back when the game doesn't have it
template <class TReturn, class... TArgs> TReturn Native(const char* acpName, TReturn aDefault, Actor* apActor, TArgs... aArgs) noexcept
{
    const void* pFunction = FindNative({"Actor", "ObjectReference"}, acpName);
    return pFunction ? PapyrusFunction<TReturn, Actor, TArgs...>(pFunction)(apActor, std::move(aArgs)...) : aDefault;
}

template <class... TArgs> void NativeVoid(const char* acpName, Actor* apActor, TArgs... aArgs) noexcept
{
    if (const void* pFunction = FindNative({"Actor", "ObjectReference"}, acpName))
    {
        const PapyrusFunction<void, Actor, TArgs...> cFunction(pFunction);
        cFunction(apActor, std::move(aArgs)...);
    }
}

bool IsIn(Actor* apActor, uint32_t aFactionId) noexcept
{
    auto* pFaction = Cast<TESFaction>(TESForm::GetById(aFactionId));
    return pFaction && Native<bool, TESFaction*>("IsInFaction", false, apActor, pFaction);
}

// "Hulda, got a minute?" also for someone called "Jon Battle-Born", by any part of the name
bool IsCalled(const std::string& acName, const std::string& acText) noexcept
{
    const auto cWords = [](const std::string& acFrom)
    {
        std::vector<std::string> words(1);
        for (const char c : acFrom)
        {
            if (std::isalpha(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) > 127)
                words.back() += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            else if (!words.back().empty())
                words.emplace_back();
        }
        return words;
    };
    const auto cText = cWords(acText);
    const auto cName = cWords(acName);
    return std::any_of(cName.begin(), cName.end(), [&](const std::string& acWord) { return acWord.size() > 2 && acWord != "the" && std::find(cText.begin(), cText.end(), acWord) != cText.end(); });
}

uint32_t FromSmokeMod(uint32_t aBaseId) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(kSmokeMod);
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(aBaseId) : 0;
}

const SmokeKind* KindNamed(const std::string& acName) noexcept
{
    const auto it = std::find_if(std::begin(kSmokeKinds), std::end(kSmokeKinds), [&](const SmokeKind& acKind) { return acName == acKind.cpName; });
    return it != std::end(kSmokeKinds) ? it : nullptr;
}

// What of this kind the player could light now
Inventory ToSmoke(const SmokeKind& acKind) noexcept
{
    const uint32_t cMod = FromSmokeMod(0) >> 24;
    if (!cMod)
        return {};
    return PlayerCharacter::Get()->GetInventory([&](TESForm& aForm) { return aForm.formID >> 24 == cMod && NameOf(&aForm).rfind(acKind.cpItem, 0) == 0; });
}

std::string WhatToSmoke() noexcept
{
    std::string kinds;
    for (const auto& kind : kSmokeKinds)
    {
        const Inventory cItems = ToSmoke(kind);
        if (std::any_of(cItems.Entries.begin(), cItems.Entries.end(), [](const auto& acEntry) { return acEntry.Count > 0; }))
            kinds += (kinds.empty() ? "" : ",") + std::string(kind.cpName);
    }
    return kinds;
}

// Things from the plain game that someone could ask for: food, drinks, ingots, pelts, flowers, soul gems, torches
bool CanBeAskedFor(const TESForm& acForm) noexcept
{
    const auto cType = static_cast<uint8_t>(acForm.formType);
    return acForm.formID < 0x01000000 && (acForm.formType == FormType::Ingredient || acForm.formType == FormType::Alchemy || cType == 31 || cType == 32 || cType == 52);
}

Inventory ThingsToGive(uint32_t aId = 0) noexcept
{
    return PlayerCharacter::Get()->GetInventory([aId](TESForm& aForm) { return CanBeAskedFor(aForm) && (!aId || aForm.formID == aId); });
}

std::string WhatsInTheBag() noexcept
{
    std::map<uint32_t, int32_t> things;
    for (const auto& entry : ThingsToGive().Entries)
    {
        if (entry.Count > 0 && !entry.IsQuestItem)
            things[entry.BaseId.BaseId] += entry.Count;
    }
    std::string bag;
    for (const auto& [cId, cCount] : things)
        bag += fmt::format("{}{:X}:{}", bag.empty() ? "" : ",", cId, cCount);
    return bag;
}

void GetPaid(uint32_t aGold) noexcept
{
    Inventory::Entry gold{};
    if (!aGold || !World::Get().GetModSystem().GetServerModId(0xF, gold.BaseId))
        return;
    gold.Count = static_cast<int32_t>(aGold);
    PlayerCharacter::Get()->AddOrRemoveItem(gold);
}

// All of it or nothing, the bag can have changed since they asked
bool HandOver(uint32_t aId, int32_t aCount) noexcept
{
    const Inventory cItems = ThingsToGive(aId);
    int32_t has = 0;
    for (const auto& entry : cItems.Entries)
        has += entry.IsQuestItem ? 0 : std::max(0, entry.Count);
    if (has < aCount)
        return false;
    for (Inventory::Entry entry : cItems.Entries)
    {
        if (entry.IsQuestItem || entry.Count <= 0 || aCount <= 0)
            continue;
        const int32_t cPart = std::min(aCount, entry.Count);
        entry.Count = -cPart;
        PlayerCharacter::Get()->AddOrRemoveItem(entry);
        aCount -= cPart;
    }
    return true;
}

// Handed over, or smoked by someone else: one less, and the empty pipe or bong comes back
void UseUp(const SmokeKind& acKind, bool aKeepsEmpty) noexcept
{
    const Inventory cItems = ToSmoke(acKind);
    const auto it = std::find_if(cItems.Entries.begin(), cItems.Entries.end(), [](const auto& acEntry) { return acEntry.Count > 0; });
    if (it == cItems.Entries.end())
        return;
    Inventory::Entry item = *it;
    item.Count = -1;
    PlayerCharacter::Get()->AddOrRemoveItem(item);
    Inventory::Entry empty{};
    if (aKeepsEmpty && acKind.EmptyId && World::Get().GetModSystem().GetServerModId(FromSmokeMod(acKind.EmptyId), empty.BaseId))
    {
        empty.Count = 1;
        PlayerCharacter::Get()->AddOrRemoveItem(empty);
    }
}

float Distance(const Actor* apA, const Actor* apB) noexcept
{
    const float cX = apA->position.x - apB->position.x, cY = apA->position.y - apB->position.y, cZ = apA->position.z - apB->position.z;
    return std::sqrt(cX * cX + cY * cY + cZ * cZ);
}

Actor* GetNpc(uint32_t aFormId) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    return pActor && pActor->baseForm && !pActor->IsDead() && !pActor->IsDisabled() && !pActor->IsDeleted() ? pActor : nullptr;
}

template <class T> void ForEachNear(const T& acCallback) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != PlayerCharacter::Get() && pActor->baseForm && !pActor->IsDead() && !pActor->IsDisabled())
            acCallback(pActor);
    }
}

// Whether anyone else could see them: no players, no companion, nobody asleep
bool IsWatched(Actor* apActor) noexcept
{
    bool isWatched = false;
    ForEachNear(
        [&](Actor* apOther)
        {
            auto* pExtension = apOther->GetExtension();
            const float cDistance = isWatched || apOther == apActor ? kSeesFar : Distance(apOther, apActor);
            if (cDistance >= kSeesFar || !pExtension || pExtension->IsPlayer() || apOther->formID == SharedCharacter::GetFollower(0) || !IsPerson(apOther) || Native<int32_t>("GetSleepState", 0, apOther) != 0)
                return;
            const bool cIsHere = cDistance < kSeesClose && std::abs(apOther->position.z - apActor->position.z) < 150.f;
            isWatched = cIsHere || Native<bool>("HasLOS", false, apOther, static_cast<TESObjectREFR*>(apActor));
        });
    return isWatched;
}

void SetCompanion(Actor* apActor, bool aFollows) noexcept
{
    SharedCharacter::Data data{};
    data.Followers[0] = aFollows ? apActor->formID : 0;
    data.Followers[1] = SharedCharacter::GetFollower(1);
    SharedCharacter::ApplyFollowers(data);
}
// What the AI can't know about someone without a name of their own
std::string TraitsOf(Actor* apActor) noexcept
{
    std::string traits;
    const auto add = [&](bool aHas, const std::string& acName)
    {
        if (aHas)
            traits += (traits.empty() ? "" : ",") + acName;
    };
    const auto* pNpc = Cast<TESNPC>(apActor->baseForm);
    std::string job = NameOf(pNpc ? reinterpret_cast<TESForm*>(pNpc->npcClass) : nullptr);
    std::replace(job.begin(), job.end(), ',', ' ');
    std::string lower = job;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto is = [&](std::initializer_list<const char*> aWords)
    { return std::any_of(aWords.begin(), aWords.end(), [&](const char* acpWord) { return lower.find(acpWord) != std::string::npos; }); };

    add(Native<bool>("IsChild", true, apActor), "child"); // when in doubt
    add(Native<bool>("IsGuard", false, apActor), "guard");
    add(IsIn(apActor, 0x5091E) || IsIn(apActor, 0x1F259) || IsIn(apActor, 0x73EE3) || is({"mage", "wizard", "sorcerer", "conjurer", "necromancer", "warlock"}), "wizard");
    add(IsIn(apActor, 0x2BF9A), "imperial");
    add(IsIn(apActor, 0x2BF9B), "stormcloak");
    const uint32_t cFollower = SharedCharacter::GetFollower(0);
    add(cFollower == apActor->formID, "follows");
    add(cFollower && cFollower != apActor->formID, "hascompanion");
    if constexpr (kKnowsSeen) // the helper only offers quiet places when it hears about this
    {
        add(IsWatched(apActor), "watched");
        add(!IsWatched(apActor), "unseen");
    }
    add(!job.empty(), "job:" + job);
    return traits;
}

// Long enough to read
std::chrono::milliseconds TimeFor(const std::string& acText) noexcept
{
    return std::chrono::milliseconds(std::clamp<size_t>(1500 + acText.size() * 55, 3000, 12000));
}
} // namespace

NpcTalkService::NpcTalkService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_drawConnection = aImgui.OnDraw.connect<&NpcTalkService::OnDraw>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&NpcTalkService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&NpcTalkService::OnDisconnected>(this);
    m_voiceConnection = aDispatcher.sink<NotifyNpcVoice>().connect<&NpcTalkService::OnNpcVoice>(this);
    m_talkConnection = aDispatcher.sink<NotifyNpcTalk>().connect<&NpcTalkService::OnNpcTalk>(this);
}

// The one they call by name, or the closest person in front of the player, or the one they were talking to
Actor* NpcTalkService::FindListener(const std::string& acText) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pBest = nullptr;
    float best = 0.f;
    ForEachNear(
        [&](Actor* apActor)
        {
            const float cDistance = Distance(apActor, pPlayer);
            auto* pExtension = apActor->GetExtension();
            if (cDistance > kReach || !pExtension || pExtension->IsPlayer() || !IsPerson(apActor))
                return;
            // Forward is (sin, cos) of the rotation around z
            float angle = std::atan2(apActor->position.x - pPlayer->position.x, apActor->position.y - pPlayer->position.y) - pPlayer->rotation.z;
            angle = std::abs(std::remainder(angle, 6.2831853f));
            const bool cIsCalled = IsCalled(NameOf(apActor->baseForm), acText);
            const float cScore = cDistance * (1.f + 2.f * angle) - (cIsCalled ? 10000.f : 0.f);
            if ((angle < kInFront || cIsCalled) && (!pBest || cScore < best))
            {
                pBest = apActor;
                best = cScore;
            }
        });
    if (pBest)
        return pBest;
    Actor* pLast = m_lastListener && Clock::now() - m_lastTalk < kStillTalking ? GetNpc(m_lastListener) : nullptr;
    return pLast && pLast->GetNiNode() && Distance(pLast, pPlayer) < kReachTalking ? pLast : nullptr;
}

bool NpcTalkService::Say(const std::string& acText) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (acText.empty() || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell)
        return false;
    Actor* pListener = FindListener(acText);
    if (!pListener || !Tell(pListener, acText, false))
        return false;
    m_lastListener = pListener->formID;
    m_lastTalk = Clock::now();
    return true;
}

std::string NpcTalkService::NamesAround() const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    std::string names;
    ForEachNear(
        [&](Actor* apActor)
        {
            const std::string cName = NameOf(apActor->baseForm);
            if (names.size() < 200 && !cName.empty() && Distance(apActor, pPlayer) < kNearby && names.find(cName) == std::string::npos)
                names += (names.empty() ? "" : ", ") + cName;
        });
    return names;
}

void NpcTalkService::OnSmoked(const std::string& acEvent) noexcept
{
    const auto cNow = Clock::now();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cIsTooSoon = m_lastReaction != Clock::time_point{} && cNow - m_lastReaction < kReactAgain;
    if (acEvent.rfind("CannabisSmoke", 0) != 0 || cIsTooSoon || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell)
        return;

    // The guard, if there is one, otherwise whoever is closest
    Actor* pWitness = nullptr;
    float best = 0.f;
    ForEachNear(
        [&](Actor* apActor)
        {
            const float cDistance = Distance(apActor, pPlayer);
            auto* pExtension = apActor->GetExtension();
            const auto it = m_reacted.find(apActor->formID);
            if (cDistance > kSmellsIt || !pExtension || pExtension->IsPlayer() || apActor->IsInCombat() || !IsPerson(apActor))
                return;
            const bool cIsGuard = Native<bool>("IsGuard", false, apActor);
            if (it != m_reacted.end() && !cIsGuard && cNow - it->second < kSamePersonAgain)
                return;
            if (Native<bool>("IsChild", true, apActor) || Native<int32_t>("GetSleepState", 0, apActor) != 0)
                return;
            const float cScore = cDistance - (cIsGuard ? kSmellsIt : 0.f);
            if (!pWitness || cScore < best)
            {
                pWitness = apActor;
                best = cScore;
            }
        });
    if (!pWitness)
        return;

    const auto it = std::find_if(std::begin(kSmokeKinds), std::end(kSmokeKinds), [&](const SmokeKind& acKind) { return acEvent.rfind(acKind.cpEvent, 0) == 0; });
    if (Tell(pWitness, fmt::format("smokes weed close to you, from a {}", it != std::end(kSmokeKinds) ? it->cpName : "long pipe"), true))
        m_reacted[pWitness->formID] = m_lastReaction = cNow;
}

bool NpcTalkService::Tell(Actor* pListener, const std::string& acText, bool aIsEvent) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();

    const auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    const auto it = std::find_if(view.begin(), view.end(), [&](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == pListener->formID; });
    const auto cServerId = it != view.end() ? Utils::GetServerId(*it) : std::nullopt;
    if (!cServerId)
        return false;

    RequestNpcTalk request{};
    request.IsEvent = aIsEvent;
    request.Traits = TraitsOf(pListener).c_str();
    request.Carries = WhatToSmoke().c_str();
    request.Has = WhatsInTheBag().c_str();
    request.ServerId = *cServerId;
    request.Text = acText.c_str();
    request.Name = NameOf(pListener->baseForm).c_str();
    request.Race = NameOf(pListener->race).c_str();
    request.IsFemale = IsFemale(pListener);
    request.IsFighting = pListener->IsInCombat();
    request.PlayerRace = NameOf(pPlayer->race).c_str();
    request.IsPlayerFemale = IsFemale(pPlayer);

    // "The Bannered Mare, Whiterun", or whatever of it there is
    TESWorldSpace* pWorldSpace = pPlayer->parentCell->worldspace;
    std::string place = pWorldSpace ? std::string() : NameOf(pPlayer->parentCell);
    if (const std::string cLocation = NameOf(pPlayer->GetCurrentLocation()); !cLocation.empty() && cLocation != place)
        place += (place.empty() ? "" : ", ") + cLocation;
    // And what that is a part of, up to the hold
    constexpr size_t kParentLocation = 0x48; // after the form, its name and its keywords
    TESForm* pLocation = pPlayer->GetCurrentLocation();
    for (int i = 0; i < 4 && pLocation; ++i)
    {
        TESForm* pParent = *reinterpret_cast<TESForm**>(reinterpret_cast<uint8_t*>(pLocation) + kParentLocation);
        if (!pParent || pParent->formType != pLocation->formType)
            break;
        pLocation = pParent;
        if (const std::string cName = NameOf(pParent); !cName.empty() && cName != "Tamriel" && cName != "Skyrim" && place.find(cName) == std::string::npos)
            place += (place.empty() ? "" : ", ") + cName;
    }
    if (place.empty())
        place = NameOf(pWorldSpace);
    request.Place = place.c_str();

    std::string nearby;
    int count = 0;
    ForEachNear(
        [&](Actor* apActor)
        {
            const std::string cName = NameOf(apActor->baseForm);
            if (apActor == pListener || cName.empty() || count >= 6 || Distance(apActor, pListener) > kNearby)
                return;
            nearby += (nearby.empty() ? "" : ", ") + cName;
            ++count;
        });
    request.Nearby = nearby.c_str();

    spdlog::info("Talking to {:X} {} in {}, near {}. {}. Player has {}", pListener->formID, request.Name.c_str(), place, nearby, request.Traits.c_str(), request.Carries.c_str());
    return m_transport.Send(request);
}

void NpcTalkService::OnNpcTalk(const NotifyNpcTalk& acMessage) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ServerId);
    if (!pActor || !GetNpc(pActor->formID))
        return;

    if (!acMessage.Action.empty())
    {
        Act(pActor, acMessage.PlayerServerId, acMessage.Action.c_str());
        return;
    }

    auto& speaker = m_speakers[pActor->formID];
    if (!acMessage.Text.empty())
    {
        spdlog::info("{:X} says: {}", pActor->formID, acMessage.Text.c_str());
        if (speaker.Lines.empty() && !speaker.IsShowing)
            speaker.Until = Clock::now();
        Line line{acMessage.Text.c_str(), {}};
        if (const auto it = m_voices.find(acMessage.ServerId); it != m_voices.end())
        {
            line.Voice = std::move(it->second);
            m_voices.erase(it);
        }
        speaker.Lines.push_back(std::move(line));
        return;
    }

    if (!speaker.IsShowing)
        speaker.Until = Clock::now() + kThinking;
    LookAt(pActor, Utils::GetByServerId<Actor>(acMessage.PlayerServerId));
}

void NpcTalkService::OnNpcVoice(const NotifyNpcVoice& acMessage) noexcept
{
    auto& voice = m_voices[acMessage.ServerId];
    if (acMessage.Index == 0)
        voice.clear();
    if (voice.size() < 512 * 1024)
        voice.append(acMessage.Data.data(), acMessage.Data.size());
}

// The game plays files: it knows where the NPC stands, how loud voices are and what walls do
std::chrono::milliseconds NpcTalkService::Speak(Actor* apActor, const std::string& acVoice) noexcept
{
    const auto cSamples = VoiceCodec::Decode(acVoice);
    if (cSamples.empty() || !apActor->GetNiNode())
        return 0ms;

    // Two games on one PC (tests) share the Data folder. A few files are enough, by then the first has long been heard.
    std::error_code error;
    const auto cFolder = std::filesystem::path("Data") / "Sound" / "Voice" / "SkyrimTogether.esp" / std::to_string(GetCurrentProcessId() % 4);
    std::filesystem::create_directories(cFolder, error);
    const std::string cName = fmt::format("line{}.wav", m_soundNumber++ % 32);
    std::ofstream file(cFolder / cName, std::ios::binary | std::ios::trunc);
    const auto put = [&](auto aValue) { file.write(reinterpret_cast<const char*>(&aValue), sizeof(aValue)); };
    const auto cSize = static_cast<uint32_t>(cSamples.size() * sizeof(int16_t));
    file.write("RIFF", 4);
    put(static_cast<uint32_t>(36 + cSize));
    file.write("WAVEfmt ", 8);
    put(16u);
    put(static_cast<uint16_t>(1));
    put(static_cast<uint16_t>(1));
    put(VoiceCodec::kRate);
    put(VoiceCodec::kRate * 2);
    put(static_cast<uint16_t>(2));
    put(static_cast<uint16_t>(16));
    file.write("data", 4);
    put(cSize);
    file.write(reinterpret_cast<const char*>(cSamples.data()), cSize);
    file.close();
    if (!file)
    {
        spdlog::warn("Can't write {}", (cFolder / cName).string());
        return 0ms;
    }

    const float cPlayed = apActor->SpeakSound((cFolder / cName).string().c_str());
    const std::chrono::milliseconds cTime(cSamples.size() * 1000 / VoiceCodec::kRate);
    spdlog::info("{:X} speaks for {} ms, {}", apActor->formID, cTime.count(), cPlayed);

    auto& mouth = m_mouths[apActor->formID];
    mouth.Started = Clock::now();
    mouth.Loudness.clear();
    const size_t cStep = VoiceCodec::kRate * kMouthStep.count() / 1000;
    for (size_t i = 0; i < cSamples.size(); i += cStep)
    {
        double sum = 0;
        const size_t cEnd = std::min(i + cStep, cSamples.size());
        for (size_t j = i; j < cEnd; ++j)
            sum += static_cast<double>(cSamples[j]) * cSamples[j];
        mouth.Loudness.push_back(std::min(1.f, static_cast<float>(std::sqrt(sum / (cEnd - i)) / 6000.)));
    }
    return cTime;
}

void NpcTalkService::UpdateMouths() noexcept
{
    for (auto it = m_mouths.begin(); it != m_mouths.end();)
    {
        Actor* pActor = GetNpc(it->first);
        const float cAt = std::chrono::duration<float>(Clock::now() - it->second.Started) / std::chrono::duration<float>(kMouthStep);
        const auto& loudness = it->second.Loudness;
        const auto cIndex = static_cast<size_t>(std::max(0.f, cAt));
        if (!pActor || !pActor->GetNiNode() || cIndex + 1 >= loudness.size())
        {
            if (pActor && pActor->GetNiNode())
                pActor->SetMouth(0.f, 0.f);
            it = m_mouths.erase(it);
            continue;
        }
        const float cPart = cAt - static_cast<float>(cIndex);
        const float cOpen = loudness[cIndex] * (1.f - cPart) + loudness[cIndex + 1] * cPart;
        pActor->SetMouth(cOpen * 0.8f, 0.35f + 0.35f * std::sin(cAt * 0.9f)); // from wide to round and back
        ++it;
    }
}

// Every game shows it, the one the NPC belongs to moves it, and only the player it's about pays for it
void NpcTalkService::Act(Actor* apActor, uint32_t aPlayerServerId, const std::string& acAction) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    Actor* pPlayer = Utils::GetByServerId<Actor>(aPlayerServerId);
    const bool cIsMe = pPlayer == pMe;
    const bool cIsMine = apActor->GetExtension() && !apActor->GetExtension()->IsRemote();
    spdlog::info("{:X} does: {}, {}, {}", apActor->formID, acAction, cIsMe ? "with this player" : "with another player", cIsMine ? "from here" : "from another game");
    if (Native<bool>("IsChild", true, apActor))
        return;

    if (const bool cIsTheirs = acAction.rfind("smoke theirs ", 0) == 0; cIsTheirs || acAction.rfind("smoke own ", 0) == 0)
    {
        const auto* pKind = KindNamed(acAction.substr(cIsTheirs ? 13 : 10));
        if (pKind && cIsTheirs && cIsMe && !m_smoking.count(apActor->formID)) // still busy with the last one
            UseUp(*pKind, true);
        if (pKind)
            StartSmoking(apActor, pKind->cpName);
    }
    else if (acAction.rfind("take ", 0) == 0)
    {
        if (const auto* pKind = KindNamed(acAction.substr(5)); pKind && cIsMe)
            UseUp(*pKind, false);
    }
    else if (uint32_t item = 0, count = 0, gold = 0; std::sscanf(acAction.c_str(), "trade %x %u %u", &item, &count, &gold) == 3)
    {
        if (!cIsMe)
            return;
        const bool cGaveIt = HandOver(item, static_cast<int32_t>(count));
        spdlog::info("Gave {} of {:X} for {} gold: {}", count, item, gold, cGaveIt);
        if (cGaveIt)
            GetPaid(gold);
    }
    else if (uint32_t pay = 0; std::sscanf(acAction.c_str(), "paid %u", &pay) == 1)
    {
        if (cIsMe)
            GetPaid(pay);
    }
    else if ((acAction == "follow" || acAction == "come" || acAction == "stay") && cIsMe)
    {
        const uint32_t cNow = SharedCharacter::GetFollower(0);
        const bool cFollows = acAction != "stay";
        if (cFollows ? cNow != 0 : cNow != apActor->formID)
            return;
        SetCompanion(apActor, cFollows);
        m_outing = {};
        if (acAction == "come")
        {
            m_outing.FormId = apActor->formID;
            m_outing.Since = Clock::now();
            m_outing.FromX = apActor->position.x;
            m_outing.FromY = apActor->position.y;
        }
    }
    else if (acAction == "fight" && cIsMine && pPlayer && !pPlayer->IsDead())
        apActor->StartCombat(pPlayer);
    else if (acAction == "arrest" && cIsMe)
    {
        auto* pFaction = Native<TESFaction*>("GetCrimeFaction", nullptr, apActor);
        const void* pFine = FindNative({"Faction"}, "ModCrimeGold");
        const PapyrusFunction<void, TESFaction, int32_t, bool> cFine(pFine);
        if (pFaction && pFine) // the guards take it from there
            cFine(pFaction, 40, false);
    }
}

void NpcTalkService::StartSmoking(Actor* apActor, const std::string& acKind) noexcept
{
    const auto* pKind = KindNamed(acKind);
    if (!pKind || !FromSmokeMod(kExhaleEffect) || apActor->IsInCombat() || m_smoking.count(apActor->formID))
        return;
    if (!apActor->GetExtension()->IsRemote())
    {
        NativeVoid<bool>("SetHeadTracking", apActor, false);
        NativeVoid<bool>("SetDontMove", apActor, true);
    }
    // Leaning on a counter, sweeping, sitting: up first, those poses don't let go for anything else
    BSFixedString name("IdleForceDefaultState");
    const bool cIsUp = apActor->SendAnimationEvent(&name);
    spdlog::info("{:X} is going to smoke, {} {}, was sitting {}", apActor->formID, pKind->cpName, cIsUp, Native<int32_t>("GetSitState", 0, apActor));
    const auto cStart = Clock::now() + kGetsUp;
    m_smoking[apActor->formID] = {pKind, cStart, cStart + kSmokesFor, apActor->position.x, apActor->position.y};
}

void NpcTalkService::StopSmoking(uint32_t aFormId) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor || !pActor->baseForm)
        return;
    ModEffectService::PlayHere(TESForm::GetById(FromSmokeMod(kExhaleEffect)), pActor, false);
    const bool cIsMine = !pActor->GetExtension()->IsRemote();
    if (cIsMine)
    {
        NativeVoid<bool>("SetDontMove", pActor, false);
        NativeVoid<bool>("SetHeadTracking", pActor, true);
    }
    if (pActor->GetNiNode())
    {
        BSFixedString name("IdleStop");
        pActor->SendAnimationEvent(&name);
    }
    if (cIsMine)
        NativeVoid("EvaluatePackage", pActor);
}

void NpcTalkService::UpdateSmoking() noexcept
{
    const auto cNow = Clock::now();
    for (auto it = m_smoking.begin(); it != m_smoking.end();)
    {
        auto& smoke = it->second;
        Actor* pActor = GetNpc(it->first);
        // A companion doesn't stay behind for it: their own game lets them go, the others see them walk off
        bool isOver = !pActor || pActor->IsInCombat() || std::hypot(pActor->position.x - smoke.X, pActor->position.y - smoke.Y) > kWalkedOff;
        if (!isOver && !pActor->GetExtension()->IsRemote() && SharedCharacter::GetFollower(0) == it->first)
            isOver = Distance(pActor, PlayerCharacter::Get()) > kCanHear;
        const auto cInto = cNow - smoke.Started;
        if (!isOver && smoke.HasLit)
        {
            BSFixedString variable("bIdlePlaying");
            const bool cIsPlaying = kKnowsSeen && Native<bool>("GetAnimationVariableBool", false, pActor, &variable);
            if (cIsPlaying != smoke.IsPlaying)
                spdlog::info("{:X} smoking animation {} after {} ms", it->first, cIsPlaying ? "runs" : "stopped", std::chrono::duration_cast<std::chrono::milliseconds>(cInto).count());
            // Something of the game cut it short: start again
            const bool cIsCutShort = smoke.IsPlaying && !cIsPlaying && cInto < smoke.pKind->Exhale;
            smoke.IsPlaying = cIsPlaying;
            const bool cIsDone = cInto >= smoke.pKind->End;
            if (cIsDone && cNow >= smoke.Until)
                isOver = true;
            else if (cIsDone || (cIsCutShort && smoke.Interrupted++ < 5))
            {
                ModEffectService::PlayHere(TESForm::GetById(FromSmokeMod(kExhaleEffect)), pActor, false);
                smoke.Started = cIsDone ? cNow : cNow + kGetsUp;
                smoke.HasLit = smoke.IsExhaling = smoke.IsPlaying = false;
            }
        }
        if (isOver)
        {
            StopSmoking(it->first);
            it = m_smoking.erase(it);
            continue;
        }
        if (!smoke.HasLit && cNow >= smoke.Started)
        {
            smoke.HasLit = true;
            BSFixedString name(smoke.pKind->cpEventFemale && IsFemale(pActor) ? smoke.pKind->cpEventFemale : smoke.pKind->cpEvent);
            spdlog::info("{:X} smokes, {} {}", it->first, smoke.pKind->cpName, pActor->SendAnimationEvent(&name));
        }
        if (smoke.HasLit && !smoke.IsExhaling && cNow - smoke.Started >= smoke.pKind->Exhale)
        {
            smoke.IsExhaling = true;
            ModEffectService::PlayHere(TESForm::GetById(FromSmokeMod(kExhaleEffect)), pActor, true);
        }
        ++it;
    }
}

// Waits until the player has brought them somewhere quiet, lets them smoke there and sends them home again
void NpcTalkService::UpdateOuting() noexcept
{
    const auto cNow = Clock::now();
    if (!m_outing.FormId || cNow < m_outing.NextLook)
        return;
    m_outing.NextLook = cNow + 500ms;
    Actor* pActor = GetNpc(m_outing.FormId);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !m_transport.IsOnline()) // behind a loading screen
        return;
    if (SharedCharacter::GetFollower(0) != m_outing.FormId)
    {
        m_outing = {}; // sent home, or gone for another reason
        return;
    }

    const bool cStands = std::hypot(pPlayer->position.x - m_outing.LastX, pPlayer->position.y - m_outing.LastY) < 25.f;
    m_outing.LastX = pPlayer->position.x;
    m_outing.LastY = pPlayer->position.y;
    if (m_outing.There == Clock::time_point{})
    {
        if (cNow - m_outing.Since > kLooksForPlace)
        {
            spdlog::info("{:X} goes back, there was no quiet place", m_outing.FormId);
            if (pActor)
                SetCompanion(pActor, false);
            m_outing = {};
            return;
        }
        const bool cHasWalked = pActor && (std::hypot(pActor->position.x - m_outing.FromX, pActor->position.y - m_outing.FromY) > 400.f || cNow - m_outing.Since > 45s);
        if (!cHasWalked || !cStands || pActor->IsInCombat() || Distance(pActor, pPlayer) > kReach || IsWatched(pActor))
        {
            m_outing.QuietSince = {};
            return;
        }
        if (m_outing.QuietSince == Clock::time_point{})
            m_outing.QuietSince = cNow;
        if (cNow - m_outing.QuietSince < 2500ms)
            return;
        spdlog::info("{:X} is in a quiet place now", m_outing.FormId);
        if (Tell(pActor, "found a quiet place with you where nobody can see you", true))
            m_outing.There = cNow;
        return;
    }

    if (m_smoking.count(m_outing.FormId))
    {
        m_outing.HasSmoked = true;
        m_outing.Leaves = cNow + 15s; // a word or two afterwards
        return;
    }
    if (m_outing.HasSmoked ? cNow >= m_outing.Leaves : cNow - m_outing.There > 45s)
    {
        spdlog::info("{:X} goes back, smoked {}", m_outing.FormId, m_outing.HasSmoked);
        if (pActor)
            SetCompanion(pActor, false);
        m_outing = {};
    }
}

void NpcTalkService::OnUpdate(const UpdateEvent&) noexcept
{
    UpdateSmoking();
    UpdateOuting();
    UpdateMouths();
    const auto cNow = Clock::now();
    for (auto it = m_speakers.begin(); it != m_speakers.end();)
    {
        auto& speaker = it->second;
        if (cNow < speaker.Until)
        {
            ++it;
            continue;
        }

        Actor* pActor = GetNpc(it->first);
        if (pActor && !speaker.Lines.empty())
        {
            const Line cLine = std::move(speaker.Lines.front());
            speaker.Lines.pop_front();
            speaker.IsShowing = true;
            const auto cVoiceTime = Speak(pActor, cLine.Voice);
            speaker.Until = cNow + (cVoiceTime > 0ms ? cVoiceTime + 150ms : TimeFor(cLine.Text));
            std::scoped_lock _(m_drawLock);
            if (Distance(pActor, PlayerCharacter::Get()) < kCanHear)
                m_subtitles[it->first] = NameOf(pActor->baseForm) + ": " + cLine.Text;
            else
                m_subtitles.erase(it->first);
            ++it;
            continue;
        }

        if (speaker.IsShowing && pActor)
        {
            HideSubtitle(it->first);
            speaker.IsShowing = false;
            speaker.Until = cNow + kLookAfter;
            ++it;
            continue;
        }

        if (pActor)
            LookAt(pActor, nullptr);
        HideSubtitle(it->first);
        it = m_speakers.erase(it);
    }
}

void NpcTalkService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    for (auto& [formId, speaker] : m_speakers)
    {
        HideSubtitle(formId);
        if (Actor* pActor = GetNpc(formId))
            LookAt(pActor, nullptr);
    }
    m_speakers.clear();
    m_outing = {};
    m_voices.clear();
    for (auto& [formId, mouth] : m_mouths)
    {
        if (Actor* pActor = GetNpc(formId))
            pActor->SetMouth(0.f, 0.f);
    }
    m_mouths.clear();
    for (const auto& [formId, smoke] : m_smoking)
        StopSmoking(formId);
    m_smoking.clear();
    m_lastListener = 0;
}

void NpcTalkService::HideSubtitle(uint32_t aFormId) noexcept
{
    std::scoped_lock _(m_drawLock);
    m_subtitles.erase(aFormId);
}

// Not the game's own subtitles: those only show for players who turned them on, and these have no voice to go with them
void NpcTalkService::OnDraw() noexcept
{
    std::scoped_lock _(m_drawLock);
    if (m_subtitles.empty())
        return;

    const auto& io = ImGui::GetIO();
    ImFont* pFont = io.Fonts->Fonts.Size > 1 ? io.Fonts->Fonts[1] : ImGui::GetFont();
    const float cFontSize = std::max(18.f, io.DisplaySize.y / 36.f);
    const float cWidth = io.DisplaySize.x * 0.55f;
    auto* pDrawList = ImGui::GetBackgroundDrawList();
    float bottom = io.DisplaySize.y * 0.86f;
    for (const auto& [formId, text] : m_subtitles)
    {
        const ImVec2 cSize = pFont->CalcTextSizeA(cFontSize, FLT_MAX, cWidth, text.c_str());
        const ImVec2 cAt((io.DisplaySize.x - cSize.x) / 2.f, bottom - cSize.y);
        pDrawList->AddText(pFont, cFontSize, ImVec2(cAt.x + 2.f, cAt.y + 2.f), IM_COL32(0, 0, 0, 230), text.c_str(), nullptr, cWidth);
        pDrawList->AddText(pFont, cFontSize, cAt, IM_COL32(255, 255, 255, 255), text.c_str(), nullptr, cWidth);
        bottom = cAt.y - cFontSize * 0.5f;
    }
}
