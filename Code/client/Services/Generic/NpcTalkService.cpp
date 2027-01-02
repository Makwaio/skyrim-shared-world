#include <TiltedOnlinePCH.h>
#include <Services/ModKeys.h>

#include <Services/BattleService.h>
#include <Services/CityFloorService.h>
#include <Services/DragonbornService.h>
#include <Services/ImguiService.h>
#include <Services/ModEffectService.h>
#include <Services/NavPath.h>
#include <Services/RoadWalk.h>
#include <Services/WalkRules.h>
#include <Services/NpcTalkService.h>
#include <Services/NpcWatchService.h>
#include <Services/BrawlService.h>
#include <Services/GateService.h>
#include <Services/OverlayService.h>
#include <Services/OwnCrimesService.h>
#include <Services/PapyrusService.h>
#include <Services/QuestService.h>
#include <Services/RiderService.h>
#include <Services/ShackleService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>
#include <Services/VoiceService.h>
#include <Services/WorldDropsService.h>
#include <Services/WorldMarksService.h>

#include <AI/AIProcess.h>
#include <Events/DisconnectedEvent.h>
#include <Events/HitEvent.h>
#include <Events/InventoryChangeEvent.h>
#include <Events/LockChangeEvent.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Games/Misc/Lock.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyJoint.h>
#include <Events/ActivateEvent.h>
#include <Messages/NotifyActivate.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifyNpcVoice.h>
#include <Messages/NotifyNpcsAway.h>
#include <Messages/RequestJoint.h>
#include <Messages/RequestNpcTalk.h>
#include <Messages/RequestShackle.h>
#include <Messages/RequestShackle.h>

#include <Camera/PlayerCamera.h>
#include <Components/TESFullName.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/AlchemyItem.h>
#include <Forms/TESClass.h>
#include <Forms/TESFaction.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectARMO.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Forms/TESWorldSpace.h>
#include <EquipManager.h>
#include <Interface/UI.h>
#include <Games/Skyrim/Interface/Menus/HUDMenuUtils.h>
#include <Messages/RequestModEffect.h>
#include <ExtraData/ExtraAliasInstanceArray.h>
#include <Games/ActorExtension.h>
#include <Games/Overrides.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Forms/TESWeather.h>
#include <filesystem>
#include <fstream>
#include <Sky/Sky.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>
#include <Systems/OwnershipSystem.h>
#include <Structs/RestingPlaces.h>
#include <Structs/VoiceCodec.h>
#include <Structs/WarRanks.h>
#include <Structs/MeleeTurns.h>

#include <imgui.h>
#include <map>
#include <random>
#include <set>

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
constexpr uint32_t kMouthSmoke = 0x9B23E;
// Joint and blunt of the mod to wear, one for each of its three levels. The ones for its own NPCs have a script, these don't.
constexpr uint32_t kMouthJoints[] = {0x1C6D6, 0x1C6D9, 0x1C6DB};
constexpr uint32_t kMouthBlunts[] = {0xA18B8, 0xA18B9, 0x8A1E3};
constexpr auto kHoldToPass = 450ms;
constexpr auto kBurnsFor = 300s;      // like the mod's
constexpr float kArmsLength = 230.f;
constexpr auto kPassedPuffs = 12s;    // two puffs of a joint that was handed over
constexpr auto kModSmokes = 15s;      // how long the mod's own script has the player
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

uint32_t s_moreParts = 0; // NotifyNpcsAway::More
uint32_t s_parts = 0; // NotifyNpcsAway::Part, what the server has switched on
constexpr uint32_t kConfidence = 1, kAssistance = 5;
constexpr float kSpeaksUp = 320.f;      // how close they are when they start to talk to a player
constexpr float kChatApart = 330.f;     // two people who stand together
constexpr float kOverhears = 1100.f;
constexpr auto kSpeaksUpAgain = 900s;   // the same person
constexpr auto kChatsAgain = 480s;      // the same two
constexpr auto kLeavesPost = 900s;     // a guard
// The game's own movements, by the name that the server and the helper use. Seconds: 0 ends by itself, -1 as long as they speak. A pose is something
// that has to be got up from
struct GestureKind
{
    const char* cpName;
    const char* cpEvent;
    int Seconds;
    bool IsPose;
};
constexpr GestureKind kGestures[] = {
    {"talk", "IdleDialogueExpressiveStart", -1, false}, {"angry", "IdleDialogueAngryStart", -1, false}, {"happy", "IdleDialogueHappyStart", -1, false}, {"shake", "idleHeadshake", 0, false}, {"laugh", "IdleLaugh", 0, false},
    {"wave", "IdleWave", 0, false}, {"come", "IdleComeThisWay", 0, false}, {"point", "IdlePointClose", 0, false}, {"far", "IdlePointFar_01", 0, false}, {"salute", "IdleSalute", 0, false}, {"nervous", "IdleNervous", 6, false},
    {"think", "IdleStudy", 5, false}, {"brow", "IdleWipeBrow", 0, false}, {"scratch", "IdleHeadScratch", 0, false}, {"behind", "IdleHandsBehindBack", 20, false}, {"clap", "IdleApplaud3", 5, false}, {"mock", "IdleApplaudSarcastic", 5, false},
    {"give", "IdleGive", 0, false}, {"take", "IdleTake", 0, false}, {"pick", "IdlePickup_Ground", 0, false}, {"kneel", "IdleKneeling", 20, true}, {"pray", "IdlePray", 20, true}, {"grave", "IdleGrave_01", 0, false}, {"study", "IdleExamine", 6, false},
    {"drink", "IdleDrink", 0, false}, {"eat", "idleEatingStandingStart", 15, false}, {"bow", "IdleSilentBow", 0, false}, {"warm", "IdleWarmHandsStanding", 20, false}, {"look", "IdleLookAround", 0, false}, {"ground", "IdleSitCrossLeggedEnter", 60, true},
    {"book", "IdleBook_Read", 20, false}, {"note", "IdleNoteRead", 10, false}, {"hoe", "IdleHoe", 15, false}, {"sweep", "idleLooseSweepingStart", 20, false}, {"hammer", "IdleHammerWallEnter", 16, false}, {"throw", "IdleGive", 0, false}, {"lute", "IdleLuteStart", 60, false}, {"flute", "IdleFluteStart", 60, false},
    {"drum", "IdleDrumStart", 60, false}, {"dance", "IdleCiceroDance1", 0, false}, {"cough", "IdleUncontrollableCough", 0, false}, {"surrender", "IdleSurrender", 6, false}, {"call", "IdleGetAttention", 0, false}, {"bless", "IdleCO2Ceremony2Blessing", 0, false}, {"lean", "IdleLeanTableEnter", 8, false},
    {"yes", "LooseDialogueResponsePositive", 0, false}, {"no", "LooseDialogueResponseNegative", 0, false},
    {"cheer", "IdleCivilWarCheer", 0, false}, {"attention", "IdleSnapToAttention", 0, false}, {"horizon", "IdleLookFar", 0, false},
    {"arms", "IdleWarmArms", 6, false}, {"sell", "IdleSell", 0, false}, {"hurt", "IdleWounded_02", 8, false}, {"gawk", "SpectatorGawk", 6, false}}; // left with IdleStop like the Dragonborn, not with a jerk
// The same for people on a chair or a bench. Nothing of it gets them up, and a piece of furniture that doesn't know the movement leaves it out
const std::map<std::string, std::vector<const char*>> kSeatedHands{
    {"talk", {"idleChairVar2"}}, {"happy", {"idleChairVar2"}}, {"look", {"idleChairVar2"}}, {"scratch", {"idleChairVar2"}}, {"yes", {"idleChairVar2"}}};
constexpr float kGestureMoves = 60.f;       // whoever walks off is done with it
constexpr auto kLeftToSay = 1200ms;         // less than that and nobody was talked over
constexpr float kOverhearsMeeting = 1700.f; // it's quiet out there, and they think they're alone
constexpr auto kMeetsAgain = 20min;
constexpr auto kQuietBefore = 75s;      // since the player last talked to anyone
constexpr float kSeesFar = 2500.f;
constexpr float kSeesClose = 450.f; // whatever is in between
constexpr float kReach = 400.f;        // about six meters
constexpr float kReachTalking = 700.f; // someone they were talking to already
constexpr float kMeter = 70.f;
constexpr float kFaceToFace = 200.f;   // nobody further away comes before them
float s_talkDistance = 1400.f;         // someone they look at or call, from the server
constexpr float kNearby = 1000.f;
constexpr float kLivesNear = 2500.f;   // daily life that a player could see
constexpr float kWalksToWork = 3000.f;
constexpr auto kWalksAtMost = 90s;
constexpr auto kWorksFor = 50s;
constexpr std::chrono::seconds kSitsFor = 300s; // on a seat, when a player told them to
constexpr auto kRestsFor = 600s;       // the same person
const std::set<uint32_t> kBlocks{0x7022E, 0xA91BF};
const std::set<uint32_t> kForges{0xCAE0B, 0xBF9E1, 0xBBCF1, 0x1A2AD}; // the last one is the anvil
constexpr uint32_t kAnvil = 0x1A2AD, kSmiths = 0x5091D, kInnkeepers = 0x5091B, kLumberjacks = 0x51595;
constexpr float kShouts = 900.f;       // a guard who attacks the player
constexpr auto kPeace = 120s;
constexpr auto kPeaceOfOthers = 600s;  // bandits would begin again right away
constexpr float kFightsBeside = 1500.f;
constexpr auto kFightsAlong = 300s;
constexpr auto kLastBlows = 5s;        // arrows that were in the air already don't count
constexpr float kHelpsWithin = 3000.f;
constexpr float kStopsYou = 260.f;     // a guard with questions
constexpr float kStepsAway = 700.f, kRunsAway = 1500.f;
constexpr auto kComesFor = 90s;        // looks for the player that long
constexpr auto kChases = 40s;
constexpr auto kAsksAgain = 12s, kGivesThemTime = 14s, kJudges = 9s, kBinds = 25s;
constexpr auto kAfterTheWord = 3500ms;
constexpr auto kLooksForYou = 20s;     // whether a guard in sight has questions
constexpr float kGuardSeesYou = 1800.f;
constexpr auto kArrestsAgain = 45s; // who got away or talked their way out has that long
constexpr auto kStillOnThem = 3600s;   // what guards can see of a theft
constexpr float kCallsOff = 5000.f;
constexpr float kIsWith = 230.f;       // a step of a plan: next to somebody
constexpr float kCanHear = 1500.f;
constexpr auto kStabs = 30s, kKills = 80s, kFlees = 14s;
constexpr float kKeepsBack = 550.f;    // someone who follows somebody and doesn't want to be seen
constexpr uint32_t kEssentialBase = 2, kProtectedBase = 0x800;
constexpr uint32_t kFollowerQuest = 0x750BA; // every player has their own
constexpr auto kMouthStep = 50ms;
constexpr float kInFront = 0.7f;       // radians to each side
constexpr auto kStillTalking = 60s;
constexpr auto kStaysWith = 25s; // so long nobody else is meant, unless called by name
constexpr auto kGetsOutOfBed = 7s; // then they answer lying down after all
constexpr auto kStaysUp = 45s;     // after the last words, then back to bed
constexpr float kHearsOrders = 4000.f; // whoever follows them, over the noise of a fight
constexpr float kSeesFoes = 3500.f;
constexpr float kSearchesFor = 2000.f;
constexpr auto kSearches = 60s, kGoesFor = 40s, kKeepsBackFor = 8s;
constexpr float kNotices = 650.f;
constexpr auto kStillBloody = 600s, kStillTalked = 900s; // after a kill
constexpr auto kSameRemark = 1800s;                      // the same person about the same thing
constexpr auto kSameRemarkAny = 420s;                    // anyone about the same thing
constexpr size_t kMostRemarks = 12;                      // in an hour, every one of them costs something
constexpr uint32_t kBodySlot = 4;
constexpr auto kHitAgain = 9s;    // the same NPC says something about being hit
constexpr auto kFightAgain = 20s; // or that a fight breaks out
constexpr int kFightLines = 5;    // in one fight
constexpr auto kThinking = 30s; // looks at the player that long without an answer
constexpr auto kLookAfter = 6s;
constexpr uint32_t kIsPerson = 0x13794; // keyword ActorTypeNPC

std::string NameOf(TESForm* apForm) noexcept;
// The name over his head: a commander has one of his own
std::string CalledOf(Actor* apActor) noexcept
{
    const auto* pText = Cast<ExtraTextDisplayData>(apActor->extraData.GetByType(ExtraDataType::TextDisplayData));
    if (pText && pText->usCustomNameLength > 0 && pText->DisplayName.AsAscii() && *pText->DisplayName.AsAscii())
        return pText->DisplayName.AsAscii();
    return NameOf(apActor->baseForm);
}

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

// The game's own word for it is a flag of the race, and UpdateChildren takes that away for a while
std::set<uint32_t> s_openRaces;
constexpr uint32_t kChildFlag = 4;
constexpr uint32_t kInvulnerable = 0x80000000;
// Children in no quest that matters, from Skyrim.esm: weed\kids.py
const std::set<uint32_t> kNotNeeded{0x13385, 0x135E5, 0x136B9, 0x136BA, 0x19A2C, 0x19C01, 0x14133, 0x13668, 0x135EE, 0x13294, 0x13BAD, 0x13B78, 0x135F1, 0xB94A3, 0xB94A9, 0xC029C};

int Dice(int aFrom, int aTo) noexcept
{
    static std::mt19937 s_random{std::random_device{}()};
    return std::uniform_int_distribution<int>(aFrom, aTo)(s_random);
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

// Whose word the next order to walk is, see WalkRules.h. Set for as long as one part of the mod speaks
uint8_t s_rank = WalkRules::kPlain;
WalkRules::Bosses s_bosses;
struct Speaks
{
    explicit Speaks(uint8_t aRank) noexcept : Before(std::exchange(s_rank, aRank)) {}
    ~Speaks() { s_rank = Before; }
    uint8_t Before;
};

// Walks there with the game's own path finding, whatever the actor's day plans say. The script that would wait for the
// arrival doesn't exist, its number is never used
bool WalkTo(Actor* apActor, TESObjectREFR* apTarget, float aSpeed) noexcept
{
    constexpr uint32_t cNobodyWaits = 0xFFFFFF00;
    using TPathToReference = bool(__fastcall*)(void*, uint32_t, Actor*, TESObjectREFR*, float);
    if (!s_bosses.Hears(apActor->formID, s_rank, std::chrono::steady_clock::now()))
        return false;
    const void* pFunction = FindNative({"Actor"}, "PathToReference");
    return pFunction && reinterpret_cast<TPathToReference>(pFunction)(GameVM::Get()->virtualMachine, cNobodyWaits, apActor, apTarget, aSpeed);
}

std::vector<TESObjectCELL*> CellsAround() noexcept;

// The walkable surface of everything that's loaded, as it lies in the game's memory
std::vector<NavPath::Mesh> MeshesAround() noexcept
{
    constexpr uint8_t kNavMesh = 0x49;
    constexpr size_t kCorners = 0x38, kTriangles = 0x50, kLinks = 0x68; // in the form
    static_assert(offsetof(TESObjectCELL, pNavMeshes) == 0x80);
    std::vector<NavPath::Mesh> meshes;
    for (const TESObjectCELL* pCell : CellsAround())
    {
        const auto* pList = static_cast<const GameArray<const uint8_t*>*>(pCell->pNavMeshes);
        for (uint32_t i = 0; pList && pList->data && i < pList->length && pList->length < 256; ++i)
        {
            const uint8_t* pMesh = (*pList)[i];
            const auto* pForm = reinterpret_cast<const TESForm*>(pMesh);
            if (!pMesh || static_cast<uint8_t>(pForm->formType) != kNavMesh)
                continue;
            const auto& cCorners = *reinterpret_cast<const GameArray<NavPath::Point>*>(pMesh + kCorners);
            const auto& cTriangles = *reinterpret_cast<const GameArray<NavPath::Triangle>*>(pMesh + kTriangles);
            const auto& cLinks = *reinterpret_cast<const GameArray<NavPath::Link>*>(pMesh + kLinks);
            const NavPath::Mesh cMesh{pForm->formID, cCorners.data, cTriangles.data, cLinks.data, cCorners.length, cTriangles.length, cLinks.length};
            if (NavPath::Finder::IsSane(cMesh))
                meshes.push_back(cMesh);
        }
    }
    static bool s_hasTold = false;
    if (!std::exchange(s_hasTold, true))
        spdlog::info("Walking: {} navmeshes in {} cells", meshes.size(), CellsAround().size());
    return meshes;
}

// Someone who is steered, and the corners they still have to pass
struct Walk
{
    NavPath::Point StuckAt{};
    int Stucks{};
    using Time = std::chrono::steady_clock::time_point;
    std::vector<NavPath::Point> Corners;
    size_t At{};
    NavPath::Point To{}, Stood{}, Last{};
    Time Called{}, Found{}, Moved{};
    bool HasMoved{};
    std::vector<std::pair<NavPath::BadSpot, Time>> Bad;
    RoadWalk Road; // a long way: the stretch of road they're on
    WalkRules::Progress Onward;
};

// A closed door on the way. People who are steered walk against it.
void OpenDoor(const Actor* apActor, const NavPath::Point& acCorner) noexcept
{
    const void *pState = FindNative({"ObjectReference"}, "GetOpenState"), *pLocked = FindNative({"ObjectReference"}, "IsLocked"), *pOpen = FindNative({"ObjectReference"}, "SetOpen");
    if (!pState || !pLocked || !pOpen)
        return;
    const Vector<FormType> cDoors{FormType::Door};
    const float cX = acCorner.X - apActor->position.x, cY = acCorner.Y - apActor->position.y, cLength = std::max(std::hypot(cX, cY), 1.f);
    for (TESObjectCELL* pCell : CellsAround())
    {
        for (TESObjectREFR* pDoor : pCell->GetRefsByFormTypes(cDoors))
        {
            if (!pDoor || std::abs(pDoor->position.z - apActor->position.z) > 150.f)
                continue;
            const float cToX = pDoor->position.x - apActor->position.x, cToY = pDoor->position.y - apActor->position.y;
            const float cAhead = (cToX * cX + cToY * cY) / cLength, cBeside = std::abs(cToX * cY - cToY * cX) / cLength;
            if (cAhead < -20.f || cAhead > std::min(150.f, cLength) || cBeside > 90.f) // those to other places are where the way ends
                continue;
            if (PapyrusFunction<int32_t, TESObjectREFR>(pState)(pDoor) != 3 || PapyrusFunction<bool, TESObjectREFR>(pLocked)(pDoor))
                continue;
            spdlog::info("{:X} opens door {:X}", apActor->formID, pDoor->formID);
            const PapyrusFunction<void, TESObjectREFR, bool> cOpen(pOpen);
            cOpen(pDoor, true);
        }
    }
}

void StandUp(Actor* apActor) noexcept;

// Skyrim lets nobody but a player sit down by using a chair. So they are put in front of it, held there, and do the move.
// Where that is, in degrees and units from the chair. "@body <npc> seat <turn> <ahead>" changes it for a try.
float s_seatTurn = 0.f, s_seatAhead = 0.f;
constexpr uint32_t kNothingPushes = 1 << 4; // the game's own mark for "no collision", as "tcl" sets it

void KeepOnSeat(Actor* apActor, const TESObjectREFR* apSeat) noexcept
{
    const float cTurn = apSeat->rotation.z + s_seatTurn * 3.14159265f / 180.f;
    NiPoint3 at = apSeat->position;
    at.x += std::sin(cTurn) * s_seatAhead;
    at.y += std::cos(cTurn) * s_seatAhead;
    if (std::hypot(at.x - apActor->position.x, at.y - apActor->position.y) + std::abs(at.z - apActor->position.z) > 1.5f)
        apActor->ForcePosition(at);
}

void TakeSeat(Actor* apActor, const TESObjectREFR* apSeat) noexcept
{
    const float cTurn = apSeat->rotation.z + s_seatTurn * 3.14159265f / 180.f;
    NativeVoid<bool>("SetDontMove", apActor, true);
    KeepOnSeat(apActor, apSeat);
    apActor->SetRotation(0.f, 0.f, cTurn);
    spdlog::info("{:X} takes the seat {:X}, which is at {:.0f} {:.0f} {:.0f} turned {:.2f}", apActor->formID, apSeat->formID, apSeat->position.x, apSeat->position.y, apSeat->position.z, apSeat->rotation.z);
}

void FreeSeat(Actor* apActor) noexcept
{
    apActor->flags &= ~kNothingPushes;
    NativeVoid<bool>("SetRestrained", apActor, false);
    NativeVoid<bool>("SetDontMove", apActor, false);
}

// How they are steered to a corner: how far past it the place is that they get, from where on they only go as fast as whoever
// they keep to (who mostly stands still), and how close is close enough. Can be tried out with "@walk".
float s_ahead = 0.f, s_cornerCatchUp = 12.f, s_cornerRadius = 8.f;

// Which way to go now to get there around everything that's in between. False: straight there, or there is no way.
bool NextCorner(Actor* apActor, const NavPath::Point& acTo, NavPath::Point& aOut) noexcept
{
    static std::unordered_map<uint32_t, Walk> s_walks;
    const auto cNow = std::chrono::steady_clock::now();
    if (s_walks.size() > 64)
        std::erase_if(s_walks, [&](const auto& acEntry) { return cNow - acEntry.second.Called > 60s; });
    const NavPath::Point cHere{apActor->position.x, apActor->position.y, apActor->position.z};
    Walk& walk = s_walks[apActor->formID];
    const bool cIsNew = cNow - std::exchange(walk.Called, cNow) > 1500ms;
    if (UI::Get()->IsGamePaused()) // nobody gets anywhere, and nothing is in their way (29/12)
        walk.Moved = cNow;
    if (cIsNew || NavPath::Flat(walk.Stood, cHere) > 25.f)
    {
        walk.HasMoved = !cIsNew;
        walk.Stood = cHere;
        walk.Moved = cNow;
    }
    std::erase_if(walk.Bad, [&](const auto& acSpot) { return cNow > acSpot.second; });
    // Three ways to be stuck: standing with a way ahead, standing with no way found at all, and moving without getting closer.
    // A long way over the roads winds, so the last one is only for what's near
    const float cToGo = NavPath::Flat(cHere, acTo);
    const bool cHasCorner = walk.At < walk.Corners.size();
    const bool cWinds = walk.Onward.IsGettingNowhere(acTo.X, acTo.Y, cToGo, cNow, cIsNew || UI::Get()->IsGamePaused() || cToGo > RoadWalk::kNear);
    const bool cIsStuck = cToGo > 150.f && ((cNow - walk.Moved > 2500ms && cHasCorner) || (cNow - walk.Moved > 5s && walk.Corners.empty()) || cWinds);
    if (cIsStuck)
    {
        const NavPath::Point cCorner = cHasCorner ? walk.Corners[walk.At] : acTo;
        OpenDoor(apActor, cCorner);
        const float cPart = std::min(1.f, 40.f / std::max(NavPath::Flat(cHere, cCorner), 1.f));
        if (!walk.HasMoved) // still at their desk or counter: it's not the way (Malur Seloth, 27/12)
            StandUp(apActor);
        else if (cHasCorner && walk.Bad.size() < 6)
            walk.Bad.push_back({{{cHere.X + (cCorner.X - cHere.X) * cPart, cHere.Y + (cCorner.Y - cHere.Y) * cPart, cHere.Z}}, cNow + 25s});
        walk.Moved = cNow;
        spdlog::info("{:X} doesn't get on at {:.0f} {:.0f}, looks for another way", apActor->formID, cHere.X, cHere.Y);
        // Three times at one spot: no other way helps. Where nobody sees it they're set down at the next corner
        if (NavPath::Flat(walk.StuckAt, cHere) > 150.f)
        {
            walk.StuckAt = cHere;
            walk.Stucks = 0;
        }
        PlayerCharacter* pMe = PlayerCharacter::Get();
        if (++walk.Stucks >= 3 && pMe && apActor->parentCell && !apActor->IsInCombat() && !World::Get().ctx().at<BattleService>().IsASoldier(apActor->formID) && NavPath::Flat({pMe->position.x, pMe->position.y, 0.f}, cHere) > 800.f &&
            !Native<bool>("HasLOS", true, static_cast<Actor*>(pMe), static_cast<TESObjectREFR*>(apActor)))
        {
            NavPath::Point cOn = cCorner;
            // No way was found: a short step towards where they should be, onto the walkable surface
            if (!cHasCorner)
            {
                const float cStep = std::min(1.f, 300.f / std::max(cToGo, 1.f));
                const NavPath::Point cAhead{cHere.X + (acTo.X - cHere.X) * cStep, cHere.Y + (acTo.Y - cHere.Y) * cStep, cHere.Z + (acTo.Z - cHere.Z) * cStep};
                if (!NavPath::Finder(MeshesAround()).Nearest(cAhead, cOn))
                    return false;
            }
            NiPoint3 to = apActor->position;
            to.x = cOn.X;
            to.y = cOn.Y;
            to.z = cOn.Z;
            apActor->MoveTo(apActor->parentCell, to);
            spdlog::info("{:X} is set down past what held them, at {:.0f} {:.0f}", apActor->formID, cOn.X, cOn.Y);
            walk.Stucks = 0;
            walk.Found = {};
            walk.Bad.clear();
            return false;
        }
    }
    if (cIsNew || cIsStuck || cNow - walk.Found > 1s || NavPath::Flat(walk.To, acTo) > 60.f)
    {
        const NavPath::Finder cFinder(MeshesAround());
        std::vector<NavPath::BadSpot> bad;
        for (const auto& spot : walk.Bad)
            bad.push_back(spot.first);
        // A long way goes by the roads, one stretch of them at a time. Only on Skyrim's own map, other worlds have other numbers
        NavPath::Point aim = acTo;
        const TESWorldSpace* pWorld = apActor->parentCell ? apActor->parentCell->worldspace : nullptr;
        const bool cByRoad = pWorld && pWorld->formID == 0x3C && !apActor->IsInCombat() && walk.Road.Aim(cHere, acTo, aim);
        // Places further than what's loaded: as far in that direction as possible
        const float cFar = NavPath::Flat(cHere, aim);
        NavPath::Point to = aim, on;
        for (float part = 1.f; !cFinder.Nearest(to, on) && part * cFar > 1000.f;)
        {
            part -= std::max(500.f / cFar, 0.05f);
            to = {cHere.X + (aim.X - cHere.X) * part, cHere.Y + (aim.Y - cHere.Y) * part, cHere.Z + (aim.Z - cHere.Z) * part};
        }
        const bool cHadWay = !walk.Corners.empty();
        walk.Corners = cFinder.Find(cHere, to, bad);
        if (cByRoad && cIsNew)
            spdlog::info("{:X} takes the road: {} points, now towards {:.0f} {:.0f}", apActor->formID, walk.Road.Way.size(), aim.X, aim.Y);
        walk.At = 0;
        walk.To = acTo;
        walk.Found = cNow;
        if (cIsNew || cHadWay == walk.Corners.empty())
            spdlog::info("{:X} at {:.0f} {:.0f} goes to {:.0f} {:.0f}: {} corners", apActor->formID, cHere.X, cHere.Y, acTo.X, acTo.Y, walk.Corners.size());
        if (cIsNew || cIsStuck)
        {
            std::string way;
            for (size_t i = 0; i < std::min<size_t>(walk.Corners.size(), 8); ++i)
                way += fmt::format(" ({:.0f} {:.0f})", walk.Corners[i].X, walk.Corners[i].Y);
            spdlog::info("{:X} goes by{}", apActor->formID, way);
        }
    }
    while (walk.At < walk.Corners.size() && NavPath::Flat(cHere, walk.Corners[walk.At]) < (walk.At + 1 < walk.Corners.size() ? 22.f : 35.f))
        ++walk.At;
    // Running they can be past a corner between two looks
    const NavPath::Point cLast = cIsNew ? cHere : walk.Last;
    walk.Last = cHere;
    if (walk.At + 1 < walk.Corners.size())
    {
        const NavPath::Point& cNext = walk.Corners[walk.At];
        const float cX = cHere.X - cLast.X, cY = cHere.Y - cLast.Y, cLength = cX * cX + cY * cY;
        const float cPart = cLength > 1.f ? ((cNext.X - cLast.X) * cX + (cNext.Y - cLast.Y) * cY) / cLength : 0.f;
        if (cPart > 0.f && cPart < 1.f && std::hypot(cLast.X + cX * cPart - cNext.X, cLast.Y + cY * cPart - cNext.Y) < 30.f)
        {
            ++walk.At;
            walk.Found = {}; // from here the way may be another one
        }
    }
    if (walk.At >= walk.Corners.size())
        return false;
    // A place off the walkable surface, such as behind a wall, makes them stand still
    const NavPath::Point& cCorner = walk.Corners[walk.At];
    const float cAway = NavPath::Flat(cHere, cCorner), cPart = std::max(cAway, s_ahead) / std::max(cAway, 1.f);
    aOut = {cHere.X + (cCorner.X - cHere.X) * cPart, cHere.Y + (cCorner.Y - cHere.Y) * cPart, cCorner.Z};
    return true;
}

// What people were last told, to repeat it in between: at a run they get 100 further in a quarter of a second
struct Steered
{
    uint32_t TargetId{};
    float X{}, Y{}, Z{}, AngleX{}, AngleY{}, AngleZ{}, CatchUp{}, Radius{};
    std::chrono::steady_clock::time_point Told{};
    uint8_t Rank{};
};
std::unordered_map<uint32_t, Steered> s_steered;
std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_tied; // whom the game still keeps next to somebody: it holds that until it is told to stop

void LetGo(Actor* apActor) noexcept
{
    if (!apActor)
        return;
    s_steered.erase(apActor->formID);
    s_tied.erase(apActor->formID);
    NativeVoid("ClearKeepOffsetFromActor", apActor);
}

// The bed only lets go of somebody who is about to get up. Without that they answer and stay lying
void GetsUp(Actor* apActor) noexcept
{
    constexpr uint32_t kAsleep = 7, kWantsToWake = 8;
    auto& flags = apActor->actorState.flags1;
    if ((flags >> 14 & 0xF) == kAsleep)
        flags = (flags & ~(0xFu << 14)) | kWantsToWake << 14;
}

// Next to somebody, as the game's companions do it. Whoever sits, leans or lies has to get up first, and what they're told
// before they stand is lost, so this is for calling again and again until they're there.
bool s_isTheRope = false; // the walk comes from ShackleService
bool s_isRepeating = false; // SteerAgain says the last order once more
uint32_t s_inTalkMenu = 0; // whom this player has in the game's own dialogue menu

// Sent to two far apart places by turns: two parts of the mod are steering the same person
void NoteTwoBosses(uint32_t aFormId, const NavPath::Point& acTo) noexcept
{
    struct Seen
    {
        NavPath::Point To{}, Before{};
        std::chrono::steady_clock::time_point Told{}, Since{}, Logged{};
        int Returns{};
    };
    static std::unordered_map<uint32_t, Seen> s_seen;
    const auto cNow = std::chrono::steady_clock::now();
    if (s_seen.size() > 256)
        std::erase_if(s_seen, [&](const auto& acEntry) { return cNow - acEntry.second.Told > 60s; });
    Seen& seen = s_seen[aFormId];
    if (cNow - seen.Since > 5s)
    {
        seen.Since = cNow;
        seen.Returns = 0;
    }
    if (cNow - seen.Told < 600ms && NavPath::Flat(seen.To, acTo) > 500.f)
    {
        // Back at the place from before the last one: one who only moved on doesn't count
        if (NavPath::Flat(seen.Before, acTo) < 200.f && ++seen.Returns >= 3 && cNow - seen.Logged > 60s)
        {
            seen.Logged = cNow;
            spdlog::warn("{:X} has two bosses: sent to {:.0f} {:.0f} and {:.0f} {:.0f} by turns", aFormId, seen.To.X, seen.To.Y, acTo.X, acTo.Y);
        }
        seen.Before = seen.To;
    }
    seen.To = acTo;
    seen.Told = cNow;
}

void KeepNextTo(Actor* apActor, Actor* apTarget, float aX, float aY, float aZ, float aAngleX, float aAngleY, float aAngleZ, float aCatchUp, float aRadius) noexcept
{
    if (!s_isTheRope && ShackleService::IsBound(apActor->formID))
        return;
    if (!s_isTheRope && apActor->formID == s_inTalkMenu)
    {
        LetGo(apActor);
        return;
    }
    // One boss at a time: whoever ranks lower than the one who's walking them right now isn't heard
    const uint8_t cRank = s_isTheRope ? uint8_t{WalkRules::kRope} : s_rank;
    const auto cWhen = std::chrono::steady_clock::now();
    if (s_isRepeating ? !s_bosses.StillHears(apActor->formID, cRank, cWhen) : !s_bosses.Hears(apActor->formID, cRank, cWhen))
        return;
    auto& steered = s_steered[apActor->formID];
    const float cTurnX = std::sin(apTarget->rotation.z), cTurnY = std::cos(apTarget->rotation.z);
    // As a place in the world, the other one may turn around meanwhile
    steered = {apTarget->formID, apTarget->position.x + aX * cTurnY + aY * cTurnX, apTarget->position.y - aX * cTurnX + aY * cTurnY, apTarget->position.z + aZ, aAngleX, aAngleY, aAngleZ, aCatchUp, aRadius, cWhen, cRank};
    const bool cSits = Native<int32_t>("GetSitState", 0, apActor) == 3, cSleeps = Native<int32_t>("GetSleepState", 0, apActor) == 3;
    // The game steers them in a straight line, also against a counter. So it only gets the next corner.
    const float cSin = std::sin(apTarget->rotation.z), cCos = std::cos(apTarget->rotation.z);
    const NavPath::Point cTo{apTarget->position.x + aX * cCos + aY * cSin, apTarget->position.y - aX * cSin + aY * cCos, apTarget->position.z + aZ};
    NoteTwoBosses(apActor->formID, cTo);
    if (NavPath::Point corner; !cSits && !cSleeps && NavPath::Flat({apActor->position.x, apActor->position.y, 0.f}, cTo) > 60.f && NextCorner(apActor, cTo, corner))
    {
        const float cX = corner.X - apTarget->position.x, cY = corner.Y - apTarget->position.y;
        aX = cX * cCos - cY * cSin;
        aY = cX * cSin + cY * cCos;
        aZ = corner.Z - apTarget->position.z;
        aAngleX = aAngleY = aAngleZ = 0.f;
        aCatchUp = std::min(aCatchUp, s_cornerCatchUp);
        aRadius = s_cornerRadius;
    }
    NativeVoid<Actor*, float, float, float, float, float, float, float, float>("KeepOffsetFromActor", apActor, apTarget, aX, aY, aZ, aAngleX, aAngleY, aAngleZ, aCatchUp, aRadius);
    s_tied[apActor->formID] = cWhen;
    if (!cSits && !cSleeps)
        return;
    static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_next;
    const auto cNow = std::chrono::steady_clock::now();
    auto& next = s_next[apActor->formID];
    if (cNow < next)
        return;
    next = cNow + 3s;
    if (cSleeps)
        GetsUp(apActor);
    BSFixedString leave(cSleeps ? "IdleBedExitStart" : "IdleChairExitStart");
    const bool cLeaves = apActor->SendAnimationEvent(&leave);
    spdlog::info("{:X} is told to walk, first gets out of {}: {}", apActor->formID, cSleeps ? "bed" : "the seat", cLeaves);
}

// Further away than this from where they should be they walk at their own speed, closer they only go as fast as whoever
// they keep to. Somebody who stands still would keep them standing as well.
constexpr float kOwnSpeed = 300.f;
float s_catchUp = kOwnSpeed;

void SteerAgain() noexcept
{
    static std::chrono::steady_clock::time_point s_next;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 50ms;
    std::erase_if(s_steered, [&](const auto& acEntry) { return cNow - acEntry.second.Told > 400ms; });
    // Nobody tells them any more: a fight, the other player's game or their march takes over, and what was said here must not hold them.
    // Somebody who was told once to stay by another keeps to that
    for (auto it = s_tied.begin(); it != s_tied.end();)
    {
        const auto [cId, cTold] = *it;
        if (s_steered.count(cId) || cNow - cTold < 3s) // some are only told every second or so
        {
            ++it;
            continue;
        }
        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        if (!pActor)
        {
            it = s_tied.erase(it);
            continue;
        }
        const bool cIsRemote = pActor->GetExtension() && pActor->GetExtension()->IsRemote();
        if (!cIsRemote && !pActor->IsInCombat() && !World::Get().ctx().at<BattleService>().IsASoldier(cId))
        {
            ++it;
            continue;
        }
        NativeVoid("ClearKeepOffsetFromActor", pActor);
        if (!cIsRemote && !pActor->IsInCombat())
            NativeVoid("EvaluatePackage", pActor);
        it = s_tied.erase(it);
    }
    const auto cSteered = s_steered;
    for (const auto& [formId, how] : cSteered)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
        Actor* pTarget = Cast<Actor>(TESForm::GetById(how.TargetId));
        if (!pActor || !pTarget || !pActor->GetNiNode() || !pTarget->GetNiNode() || pActor->IsDead() || cNow - how.Told < 40ms || (pActor->GetExtension() && pActor->GetExtension()->IsRemote()))
            continue;
        const float cX = how.X - pTarget->position.x, cY = how.Y - pTarget->position.y, cSin = std::sin(pTarget->rotation.z), cCos = std::cos(pTarget->rotation.z);
        const Speaks cWhoSays(how.Rank);
        s_isRepeating = true;
        KeepNextTo(pActor, pTarget, cX * cCos - cY * cSin, cX * cSin + cY * cCos, how.Z - pTarget->position.z, how.AngleX, how.AngleY, how.AngleZ, how.CatchUp, how.Radius);
        s_isRepeating = false;
        s_steered[formId].Told = how.Told; // only a new order keeps them going
    }
}
std::chrono::milliseconds s_walkEvery = 250ms;

bool IsAsleep(Actor* apActor) noexcept
{
    if (Native<int32_t>("GetSleepState", 0, apActor) != 0)
        return true;
    if (!(s_parts & NotifyNpcsAway::kSleepers) || apActor->IsDead() || apActor->IsInCombat() || apActor->actorState.IsKnockedDown() || apActor->actorState.IsBleedingOut())
        return false;
    // Whoever was in bed when their place loaded lies there while the game says they're up (Korir, 26/12)
    // Lying: the head no higher than the hips. In bed about 5, sitting and sneaking more than 30, in the game's own units.
    constexpr size_t kWorldHeight = 0xA8; // of a node
    static BSFixedString s_head("NPC Head [Head]"), s_hips("NPC Pelvis [Pelv]");
    auto* pRoot = apActor->GetNiNode();
    const auto* pHead = pRoot ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_head)) : nullptr;
    const auto* pHips = pRoot ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_hips)) : nullptr;
    return pHead && pHips && std::abs(*reinterpret_cast<const float*>(pHead + kWorldHeight) - *reinterpret_cast<const float*>(pHips + kWorldHeight)) < 18.f;
}

bool IsKid(Actor* apActor) noexcept
{
    return (apActor->race && s_openRaces.count(apActor->race->formID)) || Native<bool>("IsChild", true, apActor); // when in doubt
}

// RACE_DATA: two heights, two weights, then the flags. Found by asking the game itself whether it makes a difference.
uint32_t* RaceFlags(Actor* apChild) noexcept
{
    static size_t s_offset = 0;
    static bool s_hasLooked = false;
    auto* pRace = reinterpret_cast<uint8_t*>(apChild->race);
    if (!s_hasLooked && Native<bool>("IsChild", false, apChild))
    {
        s_hasLooked = true;
        for (size_t offset = 0x40; offset < 0x200 && !s_offset; offset += 4)
        {
            const auto* pBefore = reinterpret_cast<const float*>(pRace + offset - 16);
            auto* pFlags = reinterpret_cast<uint32_t*>(pRace + offset);
            if (!(*pFlags & kChildFlag) || !std::all_of(pBefore, pBefore + 4, [](float aSize) { return aSize > 0.3f && aSize < 2.f; }))
                continue;
            *pFlags &= ~kChildFlag;
            if (!Native<bool>("IsChild", true, apChild))
                s_offset = offset;
            *pFlags |= kChildFlag;
        }
        spdlog::info("Child flag of races at {:X}", s_offset);
    }
    return s_offset ? reinterpret_cast<uint32_t*>(pRace + s_offset) : nullptr;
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
    const auto cName = cWords(acName);
    // "Proventus, do you want to buy this captive?" isn't meant for the captive soldier
    const auto cText = cWords(cName.front() == "captive" ? acText.substr(0, acText.find_first_of(",.!?")) : acText);
    return std::any_of(cName.begin(), cName.end(), [&](const std::string& acWord) { return acWord.size() > 2 && acWord != "the" && std::find(cText.begin(), cText.end(), acWord) != cText.end(); });
}

// "Yo Frederick" finds the one who has that name over his head, whatever the game calls him (1/1/2027 18:00). 2: by the whole name,
// 1: by the first. The words of a rank aren't anybody's name
int CalledByName(Actor* apActor, const std::string& acText) noexcept
{
    const std::string cCalled = CalledOf(apActor);
    if (cCalled == NameOf(apActor->baseForm))
        return 0;
    // Only the letters, small: "J'zargo" is also "jzargo", and "Digs-In-Silt" what somebody writes as "digs in silt"
    const auto cWords = [](const std::string& acFrom, bool aKeepsTogether)
    {
        std::vector<std::string> words(1);
        for (const char c : acFrom)
        {
            if (std::isalpha(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) > 127)
                words.back() += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            else if (!words.back().empty() && (!aKeepsTogether || c == ' '))
                words.emplace_back();
        }
        if (words.back().empty())
            words.pop_back();
        return words;
    };
    static const std::set<std::string> s_ranks = [&]
    {
        std::set<std::string> all{"commander", "captain", "general", "legate", "jarl", "sir", "lady", "lord"};
        for (const auto& cSide : WarRanks::kNames)
        {
            for (const char* cpRank : cSide)
            {
                for (const std::string& word : cWords(cpRank, true))
                    all.insert(word);
            }
        }
        return all;
    }();
    // One letter off in a long name: the microphone writes "Fredrick"
    const auto cIsLike = [](const std::string& acSaid, const std::string& acName)
    {
        if (acSaid == acName)
            return true;
        if (acName.size() < 6 || acSaid.size() + 1 < acName.size() || acName.size() + 1 < acSaid.size())
            return false;
        size_t head = 0, tail = 0;
        while (head < acSaid.size() && head < acName.size() && acSaid[head] == acName[head])
            ++head;
        while (tail < acSaid.size() - head && tail < acName.size() - head && acSaid[acSaid.size() - 1 - tail] == acName[acName.size() - 1 - tail])
            ++tail;
        return head + tail + 1 >= std::max(acSaid.size(), acName.size());
    };
    std::vector<std::string> name = cWords(cCalled.substr(0, cCalled.find(", ")), true);
    while (!name.empty() && s_ranks.count(name.front()))
        name.erase(name.begin());
    if (name.empty() || name.front().size() < 3)
        return 0;
    std::string whole;
    for (const std::string& part : name)
        whole += part;
    const auto cSaid = cWords(acText, false);
    int found = 0;
    for (size_t i = 0; i < cSaid.size(); ++i)
    {
        std::string joined;
        for (size_t j = i; j < cSaid.size() && j < i + 6; ++j)
        {
            joined += cSaid[j];
            if (name.size() > 1 && cIsLike(joined, whole))
                return 2;
            if (cIsLike(joined, name.front()))
                found = 1;
        }
    }
    return found;
}

// "Hey Lydia, come here", not "I haven't seen Lydia today"
std::string FirstWords(const std::string& acText) noexcept
{
    size_t end = 0;
    for (int i = 0; i < 3 && end != std::string::npos; ++i)
        end = acText.find(' ', end ? end + 1 : 0);
    return acText.substr(0, end);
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

// Whose counter opens as soon as they've said their sentence
struct Counter
{
    uint32_t FormId{};
    std::chrono::steady_clock::time_point From{}, Until{};
};
Counter s_counter;

Actor* GetNpc(uint32_t aFormId) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    return pActor && pActor->baseForm && !pActor->IsDead() && !pActor->IsDisabled() && !pActor->IsDeleted() ? pActor : nullptr;
}

// Has a body and a mind of the game's own. Right after a jump or fast travel the lists still name people who are half gone, and half of the game's functions don't look
bool IsReallyHere(Actor* apActor) noexcept
{
    return apActor && apActor->baseForm && apActor->currentProcess && apActor->parentCell && apActor->loadedState && apActor->GetNiNode();
}

template <class T> void ForEachNear(const T& acCallback) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor != PlayerCharacter::Get() && IsReallyHere(pActor) && !pActor->IsDead() && !pActor->IsDisabled() && !pActor->IsDeleted())
            acCallback(pActor);
    }
}

// How far a voice reaches: out in the open, with at most two others close by, three times as far as in a town
float TalkDistance() noexcept
{
    static float s_distance = 0.f;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return std::max(s_distance, s_talkDistance);
    s_next = cNow + 500ms;
    s_distance = s_talkDistance;
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kFarTalk) || !pMe || !pMe->parentCell || !pMe->parentCell->worldspace)
        return s_distance;
    int close = 0;
    ForEachNear([&](Actor* apActor) { close += std::hypot(apActor->position.x - pMe->position.x, apActor->position.y - pMe->position.y) < s_talkDistance; });
    if (close <= 2)
        s_distance = std::max(s_talkDistance, 60.f * kMeter);
    return s_distance;
}

// Who talked with a player lately, and until when the game's own remarks stay silent. The game may ask from another thread
constexpr auto kOwnWordsFor = 180s;
std::mutex s_hushLock;
std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_hushed;
std::atomic<uint32_t> s_lawSpeaks{}; // the guard who opens the talk about a bounty: those words always come
std::chrono::steady_clock::time_point s_lawSpeaksUntil{};

// Said in the game's own dialogue, until it's over
struct OwnLine
{
    uint32_t FormId{};
    bool IsPlayer{};
    std::string Text{};
};
constexpr auto kDialogueOver = 12s;
std::vector<OwnLine> s_ownLines;
std::chrono::steady_clock::time_point s_ownLineAt{};

void Hush(uint32_t aFormId) noexcept
{
    std::scoped_lock _(s_hushLock);
    if (s_hushed.size() > 200)
        s_hushed.clear();
    s_hushed[aFormId] = std::chrono::steady_clock::now() + kOwnWordsFor;
}

bool IsForMouth(uint32_t aFormId) noexcept
{
    const uint32_t cMod = FromSmokeMod(0);
    const auto cIsOne = [&](uint32_t aBaseId) { return aFormId == (cMod | aBaseId); };
    return cMod && (std::any_of(std::begin(kMouthJoints), std::end(kMouthJoints), cIsOne) || std::any_of(std::begin(kMouthBlunts), std::end(kMouthBlunts), cIsOne));
}

const SmokeKind* KindInMouth(uint32_t aFormId) noexcept
{
    const bool cIsBlunt = std::any_of(std::begin(kMouthBlunts), std::end(kMouthBlunts), [&](uint32_t aBaseId) { return (aFormId & 0xFFFFFF) == aBaseId; });
    return KindNamed(cIsBlunt ? "blunt" : "joint");
}

// 0 for pipes and bongs, those are put away
uint32_t ForMouth(const SmokeKind* apKind) noexcept
{
    const std::string cName = apKind ? apKind->cpName : "";
    return cName == "joint" ? FromSmokeMod(kMouthJoints[0]) : cName == "blunt" ? FromSmokeMod(kMouthBlunts[0]) : 0;
}

struct Lit
{
    uint32_t FormId{};
    bool IsWorn{};
    std::vector<Inventory::Entry> Entries;
};

Lit JointOf(const Actor* apActor) noexcept
{
    Lit lit{};
    for (const auto& entry : apActor->GetInventory([](TESForm& aForm) { return IsForMouth(aForm.formID); }).Entries)
    {
        if (entry.Count <= 0)
            continue;
        lit.Entries.push_back(entry);
        if (lit.FormId && !entry.IsWorn())
            continue;
        lit.FormId = World::Get().GetModSystem().GetGameId(entry.BaseId);
        lit.IsWorn |= entry.IsWorn();
    }
    return lit;
}

// Smoke, for everyone. Only for actors of this game.
void ShowSmoke(Actor* apActor, uint32_t aBaseId, bool aStart) noexcept
{
    const uint32_t cEffect = FromSmokeMod(aBaseId);
    if (!cEffect || !apActor->GetNiNode())
        return;
    World::Get().ctx().at<ModEffectService>().OnPlayed(apActor->formID, aStart ? RequestModEffect::kVisualPlay : RequestModEffect::kVisualStop, cEffect, "", aStart ? -1.f : 0.f);
    ModEffectService::PlayHere(TESForm::GetById(cEffect), apActor, aStart);
}

// Out of the mouth, for a puff or for good. Only for actors of this game.
void TakeOutOfMouth(Actor* apActor, bool aIsGone) noexcept
{
    const Lit cLit = JointOf(apActor);
    TESForm* pItem = cLit.FormId ? TESForm::GetById(cLit.FormId) : nullptr;
    if (!pItem)
        return;
    ShowSmoke(apActor, kMouthSmoke, false);
    if (cLit.IsWorn)
        EquipManager::Get()->UnEquip(apActor, pItem, nullptr, 1, nullptr, false, true, false, false, nullptr); // the mod forces it on
    if (!aIsGone)
        return;
    for (Inventory::Entry entry : JointOf(apActor).Entries)
    {
        entry.Count = -entry.Count;
        apActor->AddOrRemoveItem(entry);
    }
}

// Only for actors of this game
bool PutInMouth(Actor* apActor, uint32_t aFormId) noexcept
{
    TESForm* pItem = IsForMouth(aFormId) ? TESForm::GetById(aFormId) : nullptr;
    if (!pItem || apActor->IsDead() || !apActor->GetNiNode() || (apActor != PlayerCharacter::Get() && IsKid(apActor)))
        return false;
    Lit has = JointOf(apActor);
    if (has.FormId && has.FormId != aFormId)
    {
        TakeOutOfMouth(apActor, true);
        has = {};
    }
    if (!has.FormId)
    {
        Inventory::Entry entry{};
        if (!World::Get().GetModSystem().GetServerModId(aFormId, entry.BaseId))
            return false;
        entry.Count = 1;
        apActor->AddOrRemoveItem(entry);
    }
    if (!has.IsWorn)
        EquipManager::Get()->Equip(apActor, pItem, nullptr, 1, nullptr, false, apActor != PlayerCharacter::Get(), false, false); // the player can take it out
    ShowSmoke(apActor, kMouthSmoke, true);
    spdlog::info("{:X} has {:X} in the mouth", apActor->formID, aFormId);
    return true;
}

bool IsBusySmoking(const Actor* apActor) noexcept
{
    return JointOf(apActor).FormId != 0;
}

std::optional<uint32_t> ServerIdOf(const Actor* apActor) noexcept
{
    const auto view = World::Get().view<FormIdComponent>(entt::exclude<ObjectComponent>);
    const auto it = std::find_if(view.begin(), view.end(), [&](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == apActor->formID; });
    return it != view.end() ? Utils::GetServerId(*it) : std::nullopt;
}

// The mod's script leaves everyone in first person, also those who weren't
std::atomic<bool> s_keepsThird{false};
TP_THIS_FUNCTION(TForceFirstPerson, void, PlayerCamera);
TForceFirstPerson* RealForceFirstPerson = nullptr;

void TP_MAKE_THISCALL(HookForceFirstPerson, PlayerCamera)
{
    if (s_keepsThird.exchange(false))
        return;
    TiltedPhoques::ThisCall(RealForceFirstPerson, apThis);
}

TiltedPhoques::Initializer s_cameraHook(
    []()
    {
        POINTER_SKYRIMSE(TForceFirstPerson, s_forceFirstPerson, 50790);
        RealForceFirstPerson = s_forceFirstPerson.Get();
        TP_HOOK(&RealForceFirstPerson, HookForceFirstPerson);
    });

bool IsFirstPerson() noexcept
{
    const auto* pCamera = PlayerCamera::Get();
    return pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFirstPerson;
}

bool IsFrom(const Actor* apActor, const char* acpMod) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(acpMod);
    return pMod && pMod->IsLoaded() && ((apActor->formID >> 24) == (pMod->GetFormId(0) >> 24) || (apActor->baseForm && (apActor->baseForm->formID >> 24) == (pMod->GetFormId(0) >> 24)));
}

// Raiders in a battle for a city come to kill, and the Dragonborn has his own mind
bool CanParley(const Actor* apActor) noexcept
{
    return s_moreParts & NotifyNpcsAway::kParley && IsPerson(apActor) && !IsFrom(apActor, "TogetherBattles.esp") && !IsFrom(apActor, "TogetherDragonborn.esp");
}

// Somebody who is after this player. The copy of one that another game runs may not know about the fight, but it has its weapon out.
bool IsAttackingMe(Actor* apActor) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (IsKid(apActor) || !(Native<bool>("IsGuard", false, apActor) ? (s_parts & NotifyNpcsAway::kBribes) != 0 : CanParley(apActor)))
        return false;
    const auto* pExtension = apActor->GetExtension();
    const bool cIsInCombat = apActor->IsInCombat();
    if (cIsInCombat && apActor->GetCombatTarget() == pMe)
        return true;
    return (cIsInCombat || (pExtension && pExtension->IsRemote() && apActor->actorState.IsWeaponDrawn())) && Native<bool, Actor*>("IsHostileToActor", false, apActor, pMe);
}

TESFaction* CrimeFactionOf(Actor* apActor) noexcept
{
    return Native<TESFaction*>("GetCrimeFaction", nullptr, apActor);
}

bool IsMenuOpen() noexcept;

int32_t Bounty(TESFaction* apFaction) noexcept
{
    const void* pGet = FindNative({"Faction"}, "GetCrimeGold");
    return apFaction && pGet ? PapyrusFunction<int32_t, TESFaction>(pGet)(apFaction) : 0;
}

int32_t MyGold() noexcept
{
    return Native<int32_t>("GetGoldAmount", 0, PlayerCharacter::Get());
}

int32_t PayGold(uint32_t aGold) noexcept
{
    const int32_t cPaid = std::min(static_cast<int32_t>(aGold), MyGold());
    Inventory::Entry gold{};
    if (cPaid <= 0 || !World::Get().GetModSystem().GetServerModId(0xF, gold.BaseId))
        return 0;
    gold.Count = -cPaid;
    PlayerCharacter::Get()->AddOrRemoveItem(gold);
    return cPaid;
}

// What this player owes to the law a guard works for. How much it was.
int32_t ForgetBounty(Actor* apGuard) noexcept
{
    TESFaction* pFaction = CrimeFactionOf(apGuard);
    const int32_t cBounty = Bounty(pFaction);
    for (const char* cpName : {"SetCrimeGold", "SetCrimeGoldViolent"})
    {
        const void* pSet = pFaction && cBounty > 0 ? FindNative({"Faction"}, cpName) : nullptr;
        if (!pSet)
            continue;
        const PapyrusFunction<void, TESFaction, int32_t> cSet(pSet);
        cSet(pFaction, 0);
    }
    return cBounty;
}

// The same things the game marks red
template <class T> bool BelongsToSomeone(const T* apThing, const char* acpType) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const void* pWho = FindNative({acpType}, "GetActorOwner");
    if (const TESForm* pOwner = pWho ? reinterpret_cast<const TESForm*>(PapyrusFunction<TESNPC*, T>(pWho)(apThing)) : nullptr)
        return pOwner != reinterpret_cast<const TESForm*>(pMe->baseForm);
    const void* pWhich = FindNative({acpType}, "GetFactionOwner");
    const TESForm* pFaction = pWhich ? reinterpret_cast<const TESForm*>(PapyrusFunction<TESFaction*, T>(pWhich)(apThing)) : nullptr;
    return pFaction && !IsIn(pMe, pFaction->formID);
}

bool IsTheft(const TESObjectREFR* apThing) noexcept
{
    return BelongsToSomeone(apThing, "ObjectReference") || (apThing->parentCell && BelongsToSomeone(apThing->parentCell, "Cell"));
}

// Up to somebody, on the side they come from, and face to face. They run when it's further than aRuns.
// (Until 57 it was a place in front of them, looking the same way: whoever came showed their back.)
void WalkTo(Actor* apActor, Actor* apTarget, float aApart, float aRuns) noexcept
{
    constexpr float kDegrees = 57.29578f;
    float x = apActor->position.x - apTarget->position.x, y = apActor->position.y - apTarget->position.y;
    const float cAway = std::sqrt(x * x + y * y), cHeading = apTarget->rotation.z;
    if (cAway < 1.f)
    {
        x = std::sin(cHeading);
        y = std::cos(cHeading);
    }
    else
    {
        x /= cAway;
        y /= cAway;
    }
    const float cSin = std::sin(cHeading), cCos = std::cos(cHeading), cApart = std::min(aApart, std::max(cAway, 60.f)); // nobody steps back
    const float cFaces = std::remainder(std::atan2(-x, -y) - cHeading, 6.2831853f) * kDegrees;
    KeepNextTo(apActor, apTarget, (x * cCos - y * cSin) * cApart, (x * cSin + y * cCos) * cApart, 0.f, 0.f, 0.f, cFaces, std::min(aRuns, kOwnSpeed), std::min(aApart, 60.f));
}

// Off the chair, the counter or the forge: from there they never start walking
void StandUp(Actor* apActor) noexcept
{
    BSFixedString leave("IdleChairExitStart"), stand("IdleForceDefaultState");
    const bool cSits = Native<int32_t>("GetSitState", 0, apActor) != 0;
    const bool cLeaves = cSits && apActor->SendAnimationEvent(&leave);
    const bool cStands = !cLeaves && apActor->SendAnimationEvent(&stand);
    spdlog::info("{:X} gets up to walk, was sitting {}, leaves {}, stands {}", apActor->formID, cSits, cLeaves, cStands);
}

// The place as seen from somebody else, that's how the game keeps two people apart
void WalkTo(Actor* apActor, Actor* apFrom, float aX, float aY, float aZ, float aRuns = 100000.f) noexcept
{
    const float cX = aX - apFrom->position.x, cY = aY - apFrom->position.y;
    const float cSin = std::sin(apFrom->rotation.z), cCos = std::cos(apFrom->rotation.z);
    KeepNextTo(apActor, apFrom, cX * cCos - cY * cSin, cX * cSin + cY * cCos, aZ - apFrom->position.z, 0.f, 0.f, 0.f, std::min(aRuns, kOwnSpeed), 120.f);
}

// Whether anyone else could see them: no players, no companion, nobody asleep
bool IsWatched(Actor* apActor) noexcept
{
    bool isWatched = false;
    if (!(s_parts & NotifyNpcsAway::kQuietPlaces))
        return false;
    ForEachNear(
        [&](Actor* apOther)
        {
            auto* pExtension = apOther->GetExtension();
            const float cDistance = isWatched || apOther == apActor ? kSeesFar : Distance(apOther, apActor);
            if (cDistance >= kSeesFar || !pExtension || pExtension->IsPlayer() || apOther->formID == SharedCharacter::GetFollower(0) || !IsPerson(apOther) || IsAsleep(apOther))
                return;
            const bool cIsHere = cDistance < kSeesClose && std::abs(apOther->position.z - apActor->position.z) < 150.f;
            isWatched = cIsHere || Native<bool>("HasLOS", false, apOther, static_cast<TESObjectREFR*>(apActor));
        });
    return isWatched;
}

void SetCompanion(Actor* apActor, bool aFollows) noexcept
{
    apActor->actorValueOwner.SetBaseValue(ActorValueInfo::kWaitingForPlayer, 0.f); // told to wait once isn't told to wait for good
    SharedCharacter::Data data{};
    data.Followers[0] = aFollows ? apActor->formID : 0;
    data.Followers[1] = SharedCharacter::GetFollower(1);
    SharedCharacter::ApplyFollowers(data);
}
// What the AI can't know about someone without a name of their own
int32_t PicksOf(Actor* apActor) noexcept
{
    TESForm* pPick = TESForm::GetById(0xA);
    return pPick ? static_cast<int32_t>(apActor->GetItemCountInInventory(pPick)) : 0;
}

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

    add(IsKid(apActor), "child");
    add(Native<int32_t>("GetSitState", 0, apActor) != 0, "sits");
    add(s_parts & NotifyNpcsAway::kSleepers && IsAsleep(apActor), "asleep");
    add(Native<bool>("IsGuard", false, apActor), "guard");
    add(IsIn(apActor, 0x5C84D), "companion"); // one of Skyrim's own followers
    if (IsAttackingMe(apActor))
        add(true, fmt::format("attacks,bounty:{},gold:{}", Bounty(CrimeFactionOf(apActor)), MyGold()));
    add(IsIn(apActor, 0x5091E) || IsIn(apActor, 0x1F259) || IsIn(apActor, 0x73EE3) || is({"mage", "wizard", "sorcerer", "conjurer", "necromancer", "warlock"}), "wizard");
    add(IsIn(apActor, 0x2BF9A), "imperial");
    add(IsIn(apActor, 0x2BF9B), "stormcloak");
    const uint32_t cFollower = SharedCharacter::GetFollower(0);
    add(cFollower == apActor->formID, "follows");
    add(true, "bag2"); // this game can move worn things, gold and keys, and knows about locks
    if (cFollower == apActor->formID)
        add(true, fmt::format("picks:{}", PicksOf(apActor)));
    add(cFollower && cFollower != apActor->formID, "hascompanion");
    if (s_parts & NotifyNpcsAway::kQuietPlaces) // the helper only offers quiet places when it hears about this
    {
        add(true, IsWatched(apActor) ? "watched" : "unseen");
    }
    // Those who are always in the game's memory can go away and come back, wherever the players are
    if (s_parts & NotifyNpcsAway::kTrips)
    {
        add(!apActor->IsTemporary() && (apActor->flags & 0x400) && !apActor->IsInCombat() && !Native<void*>("GetCurrentScene", nullptr, apActor), "cango");
        add(true, fmt::format("level:{}", Native<int32_t>("GetLevel", 1, apActor)));
    }
    if (s_parts & NotifyNpcsAway::kHires && !IsKid(apActor))
        add(true, fmt::format("gold:{}", MyGold())); // whether this player can pay
    if (const auto* pMe = PlayerCharacter::Get(); pMe && s_moreParts & NotifyNpcsAway::kLeavesWithWords && !IsKid(apActor))
        add(true, fmt::format("speech:{:.0f}", std::clamp(pMe->actorValueOwner.GetValue(ActorValueInfo::kSpeechcraft), 0.f, 100.f))); // how well this player talks
    add(!job.empty(), "job:" + job);
    return traits;
}

// 0 clear, 1 cloudy, 2 rain, 3 snow, -1 nobody knows
int32_t WeatherNow() noexcept
{
    const Sky* pSky = Sky::Get();
    TESWeather* pWeather = pSky ? pSky->GetWeather() : nullptr;
    static const void* s_pFunction = FindNative({"Weather"}, "GetClassification");
    return pWeather && s_pFunction ? PapyrusFunction<int32_t, TESWeather>(s_pFunction)(pWeather) : -1;
}

bool IsOutside(const Actor* apActor) noexcept
{
    return apActor->parentCell && apActor->parentCell->worldspace;
}

// "The Bannered Mare, Whiterun", up to the hold, or whatever of it there is
std::string PlaceOf(Actor* apActor) noexcept
{
    TESWorldSpace* pWorldSpace = apActor->parentCell ? apActor->parentCell->worldspace : nullptr;
    std::string place = pWorldSpace || !apActor->parentCell ? std::string() : NameOf(apActor->parentCell);
    if (const std::string cLocation = NameOf(apActor->GetCurrentLocation()); !cLocation.empty() && cLocation != place)
        place += (place.empty() ? "" : ", ") + cLocation;
    // And what that is a part of
    constexpr size_t kParentLocation = 0x48; // after the form, its name and its keywords
    TESForm* pLocation = apActor->GetCurrentLocation();
    for (int i = 0; i < 4 && pLocation; ++i)
    {
        TESForm* pParent = *reinterpret_cast<TESForm**>(reinterpret_cast<uint8_t*>(pLocation) + kParentLocation);
        if (!pParent || pParent->formType != pLocation->formType)
            break;
        pLocation = pParent;
        if (const std::string cName = NameOf(pParent); !cName.empty() && cName != "Tamriel" && cName != "Skyrim" && place.find(cName) == std::string::npos)
            place += (place.empty() ? "" : ", ") + cName;
    }
    return place.empty() && pWorldSpace ? NameOf(pWorldSpace) : place;
}

// Roles in quests that are in the journal with something left to do
std::set<uint32_t> PeopleInQuests() noexcept
{
    std::set<uint32_t> people;
    for (TESQuest* pQuest : ModManager::Get()->quests)
    {
        if (!pQuest || pQuest->IsStopped() || pQuest->flags & TESQuest::Completed || pQuest->formID == kFollowerQuest || QuestService::GetSharedType(pQuest) == TESQuest::Type::None)
            continue;
        bool isOnIt = false;
        for (const TESQuest::Objective* pObjective : pQuest->objectives)
            isOnIt = isOnIt || (pObjective && pObjective->state == 1);
        for (uint32_t i = 0; isOnIt && i < pQuest->aliases.length; ++i)
        {
            auto* pAlias = static_cast<BGSBaseAlias*>(pQuest->aliases.data[i]);
            const char* cpType = pAlias ? pAlias->GetTypeName().AsAscii() : nullptr;
            if (!cpType || std::string_view(cpType) == "Loc")
                continue;
            if (const TESObjectREFR* pRef = pQuest->GetAliasedRef(pAlias->aliasId))
                people.insert(pRef->formID);
        }
    }
    return people;
}

// The room the player is in, or the land around them
std::vector<TESObjectCELL*> CellsAround() noexcept
{
    std::vector<TESObjectCELL*> cells;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cIsOutside = pPlayer->parentCell && pPlayer->parentCell->worldspace;
    if (const auto* pGrid = TES::Get()->cells; cIsOutside && pGrid && pGrid->arr)
    {
        for (uint32_t i = 0; i < pGrid->dimension * pGrid->dimension; ++i)
        {
            if (pGrid->arr[i])
                cells.push_back(pGrid->arr[i]);
        }
    }
    else if (pPlayer->parentCell)
        cells.push_back(pPlayer->parentCell);
    return cells;
}

// The closest piece of furniture of these kinds, 0 when there is none
uint32_t FurnitureNear(const Actor* apActor, const std::set<uint32_t>& acKinds) noexcept
{
    uint32_t found = 0;
    float best = kWalksToWork;
    const Vector<FormType> cFurniture{static_cast<FormType>(40)};
    for (TESObjectCELL* pCell : CellsAround())
    {
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(cFurniture))
        {
            if (!pRef || !pRef->baseForm || !acKinds.count(pRef->baseForm->formID) || pRef->formID >= 0x05000000 || pRef->IsDisabled() || std::abs(pRef->position.z - apActor->position.z) > 400.f)
                continue;
            const float cAway = std::hypot(pRef->position.x - apActor->position.x, pRef->position.y - apActor->position.y);
            if (cAway < best)
            {
                best = cAway;
                found = pRef->formID;
            }
        }
    }
    return found;
}

// Something to sit on that nobody uses, nullptr when there is none
TESObjectREFR* SeatNear(const Actor* apActor, const std::set<uint32_t>& acTaken = {}) noexcept
{
    constexpr float kSeatsWithin = 900.f;
    static const void* s_pInUse = FindNative({"ObjectReference"}, "IsFurnitureInUse");
    TESObjectREFR* pFound = nullptr;
    float best = kSeatsWithin;
    const Vector<FormType> cFurniture{static_cast<FormType>(40)};
    for (TESObjectCELL* pCell : CellsAround())
    {
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(cFurniture))
        {
            if (!pRef || !pRef->baseForm || pRef->IsDisabled() || std::abs(pRef->position.z - apActor->position.z) > 150.f || acTaken.count(pRef->formID))
                continue;
            const float cAway = std::hypot(pRef->position.x - apActor->position.x, pRef->position.y - apActor->position.y);
            if (cAway >= best)
                continue;
            std::string name = NameOf(pRef->baseForm);
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const bool cIsSeat = name.find("chair") != std::string::npos || name.find("stool") != std::string::npos || name.find("bench") != std::string::npos;
            if (!cIsSeat || name.find("workbench") != std::string::npos || (s_pInUse && PapyrusFunction<bool, TESObjectREFR, bool>(s_pInUse)(pRef, false)))
                continue;
            best = cAway;
            pFound = pRef;
        }
    }
    return pFound;
}

// Not a door: the tent of Faendal's mother near Riverwood, 0 when it isn't around here
uint32_t TentOfFaendalsMother(const Actor* apActor) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName("TogetherDragonbornHome.esp");
    const auto* pTent = pMod && pMod->IsLoaded() ? Cast<TESObjectREFR>(TESForm::GetById(pMod->GetFormId(0x1200))) : nullptr;
    if (!pTent || pTent->IsDisabled() || pTent->GetWorldSpace() != apActor->GetWorldSpace())
        return 0;
    const float cAway = std::hypot(pTent->position.x - apActor->position.x, pTent->position.y - apActor->position.y);
    return cAway > 500.f && cAway < 12000.f ? pTent->formID : 0;
}

// Doors around them, the helper knows what is behind each, and somewhere away from people
std::string PlacesFor(Actor* apActor, uint32_t& aQuiet) noexcept
{
    aQuiet = 0;
    const std::vector<TESObjectCELL*> cells = CellsAround();
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cIsOutside = pPlayer->parentCell && pPlayer->parentCell->worldspace;

    std::vector<NiPoint3> people;
    ForEachNear(
        [&](Actor* apOther)
        {
            auto* pExtension = apOther->GetExtension();
            if (apOther != apActor && pExtension && !pExtension->IsPlayer() && IsPerson(apOther))
                people.push_back(apOther->position);
        });
    const auto cFar = [](const NiPoint3& acA, const NiPoint3& acB) { return std::hypot(acA.x - acB.x, acA.y - acB.y); };

    std::vector<std::pair<float, uint32_t>> doors, quiet;
    const Vector<FormType> cDoorTypes{FormType::Door};
    const Vector<FormType> cSpotTypes{FormType::Door, FormType::Container, static_cast<FormType>(39), static_cast<FormType>(40)}; // flora, furniture
    for (TESObjectCELL* pCell : cells)
    {
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(cDoorTypes))
        {
            if (pRef && pRef->formID < 0x05000000 && !pRef->IsDisabled() && cFar(pRef->position, apActor->position) < 7000.f && cFar(pRef->position, apActor->position) > 500.f)
                doors.emplace_back(cFar(pRef->position, apActor->position), pRef->formID);
        }
        if (!cIsOutside)
            continue;
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(cSpotTypes))
        {
            if (!pRef || pRef->formID >= 0x05000000 || pRef->IsDisabled() || std::abs(pRef->position.z - apActor->position.z) > 500.f)
                continue;
            const float cAway = cFar(pRef->position, apActor->position);
            if (cAway < 900.f || cAway > 4500.f)
                continue;
            float closest = 5000.f;
            for (const auto& person : people)
                closest = std::min(closest, cFar(person, pRef->position));
            if (closest > 1100.f)
                quiet.emplace_back(cAway - closest * 0.5f, pRef->formID);
        }
    }
    std::sort(doors.begin(), doors.end());
    std::sort(quiet.begin(), quiet.end());
    std::string places;
    for (size_t i = 0; i < doors.size() && i < 40; ++i)
        places += fmt::format("{}{:X}", places.empty() ? "" : ",", doors[i].second);
    if (const uint32_t cTent = cIsOutside ? TentOfFaendalsMother(apActor) : 0)
        places = fmt::format("tent:{:X}{}{}", cTent, places.empty() ? "" : ",", places);
    if (!quiet.empty())
    {
        aQuiet = quiet[Dice(0, static_cast<int>(std::min<size_t>(quiet.size(), 4)) - 1)].second;
        places = fmt::format("quiet:{:X}{}{}", aQuiet, places.empty() ? "" : ",", places);
    }
    return places;
}

// "Drop your weapon and give up!" The same words as CALLS in the helper's npccaptive.py
bool AsksToYield(const std::string& acText) noexcept
{
    static constexpr const char* s_calls[] = {"surrender", "give up", "give yourself up", "yield", "drop your", "drop the", "drop weapon", "throw down", "lay down", "put down", "you've lost", "you have lost", "it's over", "on your knees", "let you live", "spare you", "no need to die", "have to die"};
    std::string text = acText;
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char aChar) { return static_cast<char>(std::tolower(aChar)); });
    return std::any_of(std::begin(s_calls), std::end(s_calls), [&](const char* acpCall) { return text.find(acpCall) != std::string::npos; });
}

// Short words to a companion that make sense without a name or a look: "wait here", "okay, loot that chest"
bool IsOrder(const std::string& acText) noexcept
{
    static const std::set<std::string> s_before{"okay", "ok", "hey", "now", "please", "alright", "quick", "quickly", "and", "just", "you", "can", "could", "go"};
    static const std::set<std::string> s_orders{"wait", "stay", "hold", "sneak", "crouch", "stand", "loot", "search", "attack", "shoot", "kill", "follow", "come", "back", "fall", "retreat", "stop", "hide", "keep", "quiet", "don", "quit", "cease", "leave", "focus", "target", "fight", "hit", "open", "check", "empty", "raid", "grab", "catch", "pick", "fetch", "bring"}; // "don" is "don't"
    std::string word;
    int words = 0;
    for (const char c : acText + " ")
    {
        if (std::isalpha(static_cast<unsigned char>(c)))
        {
            word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            continue;
        }
        if (word.empty())
            continue;
        if (s_orders.count(word))
            return true;
        if (!s_before.count(word) || ++words > 4)
            return false;
        word.clear();
    }
    return false;
}

// How far beside the player's view, in radians
float AngleTo(const TESObjectREFR* apThing) noexcept
{
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    const float cAngle = std::atan2(apThing->position.x - pMe->position.x, apThing->position.y - pMe->position.y) - pMe->rotation.z;
    return std::abs(std::remainder(cAngle, 6.2831853f));
}

bool HasAny(const std::string& acText, std::initializer_list<const char*> aWords) noexcept
{
    return std::any_of(aWords.begin(), aWords.end(), [&](const char* acpWord) { return acText.find(acpWord) != std::string::npos; });
}

// Everyone who wants to fight this player and is in sight or fighting already
template <class T> void ForEachFoe(const T& acCallback) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    ForEachNear(
        [&](Actor* apActor)
        {
            auto* pExtension = apActor->GetExtension();
            if (!pExtension || pExtension->IsPlayer() || !apActor->GetNiNode() || Distance(apActor, pMe) > kSeesFoes || IsKid(apActor) || !Native<bool, Actor*>("IsHostileToActor", false, apActor, pMe))
                return;
            if (apActor->IsInCombat() || Native<bool>("HasLOS", false, pMe, static_cast<TESObjectREFR*>(apActor)))
                acCallback(apActor);
        });
}

Actor* FindFoe(const std::string& acWords) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    Actor* pBest = nullptr;
    float best = 0.f;
    ForEachFoe(
        [&](Actor* apActor)
        {
            const int32_t cHolds = Native<int32_t, int32_t>("GetEquippedItemType", 0, apActor, 1); // 7 bow, 12 crossbow, 8 staff, 9 spell
            const bool cIsMeant = IsCalled(NameOf(apActor->baseForm), acWords) || IsCalled(NameOf(apActor->race), acWords) || (HasAny(acWords, {"archer", "bow", "shooter"}) && (cHolds == 7 || cHolds == 12)) ||
                                  (HasAny(acWords, {"mage", "wizard", "caster", "witch", "necro"}) && (cHolds == 8 || cHolds == 9));
            const float cAngle = AngleTo(apActor), cDistance = Distance(apActor, pMe);
            const float cScore = cDistance * (1.f + cAngle) - (cIsMeant ? 20000.f : 0.f) - (cAngle < 0.2f ? 3000.f : 0.f);
            if (!pBest || cScore < best)
            {
                pBest = apActor;
                best = cScore;
            }
        });
    return pBest;
}

// A chest or a body: the one they name, look at or stand next to
TESObjectREFR* FindLoot(const std::string& acWords) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    TESObjectREFR* pBest = nullptr;
    float best = 0.f;
    const bool cWantsBody = HasAny(acWords, {"body", "bodies", "corpse", "remains", "dead"}) || acWords == "him" || acWords == "her" || acWords == "them";
    const auto cLook = [&](TESObjectREFR* apThing, bool aIsBody)
    {
        const float cAway = std::hypot(apThing->position.x - pMe->position.x, apThing->position.y - pMe->position.y), cAngle = AngleTo(apThing);
        if (cAway > kSearchesFor || std::abs(apThing->position.z - pMe->position.z) > 300.f || (cWantsBody && !aIsBody))
            return;
        const bool cIsNamed = IsCalled(NameOf(apThing->baseForm), acWords), cIsAimed = cAngle < 0.3f;
        if (!cIsNamed && !cIsAimed && cAway > 500.f)
            return;
        const float cScore = cAway * (1.f + 2.f * cAngle) - (cIsNamed ? 10000.f : 0.f) - (cIsAimed ? 800.f : 0.f);
        if (!pBest || cScore < best)
        {
            pBest = apThing;
            best = cScore;
        }
    };
    const Vector<FormType> cContainers{FormType::Container};
    for (TESObjectCELL* pCell : CellsAround())
    {
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(cContainers))
        {
            if (pRef && pRef->baseForm && !pRef->IsDisabled() && !NameOf(pRef->baseForm).empty())
                cLook(pRef, false);
        }
    }
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        auto* pExtension = pActor ? pActor->GetExtension() : nullptr;
        if (pExtension && !pExtension->IsPlayer() && pActor->baseForm && pActor->IsDead() && !pActor->IsDisabled())
            cLook(pActor, true);
    }
    return pBest;
}

// ---- Locks that a companion picks. The game's own numbers: 1, 25, 50, 75, 100, and 255 for those that need a key
bool IsShut(TESObjectREFR* apThing) noexcept
{
    const Lock* pLock = apThing->GetLock();
    return pLock && pLock->IsLocked();
}

int32_t LockLevelOf(TESObjectREFR* apThing) noexcept
{
    const void* pLevel = FindNative({"ObjectReference"}, "GetLockLevel");
    return pLevel ? PapyrusFunction<int32_t, TESObjectREFR>(pLevel)(apThing) : apThing->GetLock()->lockLevel;
}

int32_t PickChance(int32_t aLevel, float aSkill) noexcept
{
    const int32_t cBase = aLevel <= 10 ? 90 : aLevel <= 25 ? 70 : aLevel <= 50 ? 50 : aLevel <= 75 ? 30 : 15;
    return std::clamp(cBase + static_cast<int32_t>(std::clamp((aSkill - 25.f) * 0.3f, -10.f, 20.f)), 5, 97);
}

// Whoever owns the thing itself, where it stands, or what's behind the door
bool IsBreakingIn(TESObjectREFR* apThing) noexcept
{
    if (IsTheft(apThing))
        return true;
    struct Teleport : BSExtraData
    {
        const uint32_t* pLinked; // the handle of the door on the other side comes first
    };
    static_assert(offsetof(Teleport, pLinked) == 0x10);
    auto* pExtra = apThing->GetExtraDataList();
    const auto* pTeleport = pExtra && pExtra->Contains(ExtraDataType::Teleport) ? reinterpret_cast<const Teleport*>(pExtra->GetByType(ExtraDataType::Teleport)) : nullptr;
    TESObjectREFR* pOther = pTeleport && pTeleport->pLinked && *pTeleport->pLinked ? TESObjectREFR::GetByHandle(*pTeleport->pLinked) : nullptr;
    const TESObjectCELL* pBehind = pOther ? pOther->GetParentCellEx() : nullptr;
    return pBehind && BelongsToSomeone(pBehind, "Cell");
}

bool IsLoadDoor(TESObjectREFR* apThing) noexcept
{
    const auto* pExtra = apThing->GetExtraDataList();
    return pExtra && pExtra->Contains(ExtraDataType::Teleport);
}

void OpenIt(TESObjectREFR* apThing) noexcept
{
    const void* pOpen = FindNative({"ObjectReference"}, "SetOpen");
    if (!pOpen || apThing->baseForm->formType != FormType::Door || IsLoadDoor(apThing))
        return;
    const PapyrusFunction<void, TESObjectREFR, bool> cOpen(pOpen);
    cOpen(apThing, true);
}

// The door or chest they mean: what the words name, what the player looks at, and rather one that's locked
TESObjectREFR* FindLock(const std::string& acWords) noexcept
{
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    const bool cWantsDoor = HasAny(acWords, {"door", "gate", "house", "cell", "grate"});
    const Vector<FormType> cDoors{FormType::Door}, cBoth{FormType::Door, FormType::Container};
    TESObjectREFR* pBest = nullptr;
    float best = 0.f;
    for (TESObjectCELL* pCell : CellsAround())
    {
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(cWantsDoor ? cDoors : cBoth))
        {
            if (!pRef || !pRef->baseForm || pRef->IsDisabled() || pRef->IsDeleted())
                continue;
            const float cAway = std::hypot(pRef->position.x - pMe->position.x, pRef->position.y - pMe->position.y), cAngle = AngleTo(pRef);
            if (cAway > kSearchesFor || std::abs(pRef->position.z - pMe->position.z) > 300.f)
                continue;
            const bool cIsNamed = IsCalled(NameOf(pRef->baseForm), acWords), cIsAimed = cAngle < 0.3f, cIsShut = IsShut(pRef);
            if (!cIsNamed && !cIsAimed && (!cIsShut || cAway > 800.f))
                continue;
            const float cScore = cAway * (1.f + 2.f * cAngle) - (cIsNamed ? 1500.f : 0.f) - (cIsAimed ? 800.f : 0.f) - (cIsShut ? 3000.f : 0.f);
            if (!pBest || cScore < best)
            {
                pBest = pRef;
                best = cScore;
            }
        }
    }
    return pBest;
}

// A grown-up who sees it tells the guards, as when the player does it
bool FineForLock(Actor* apActor) noexcept
{
    TESFaction* pFaction = nullptr;
    ForEachNear(
        [&](Actor* apOther)
        {
            auto* pExtension = apOther->GetExtension();
            if (pFaction || apOther == apActor || !pExtension || pExtension->IsPlayer() || apOther->IsDead() || !IsPerson(apOther) || IsAsleep(apOther) || Distance(apOther, apActor) > 1500.f)
                return;
            TESFaction* pTheirs = CrimeFactionOf(apOther);
            if (pTheirs && Native<bool>("HasLOS", false, apOther, static_cast<TESObjectREFR*>(apActor)))
                pFaction = pTheirs;
        });
    const void* pFine = pFaction ? FindNative({"Faction"}, "ModCrimeGold") : nullptr;
    if (!pFine)
        return false;
    const PapyrusFunction<void, TESFaction, int32_t, bool> cFine(pFine);
    cFine(pFaction, 5, false);
    return true;
}

// Somebody is taken along who is held in this city. Its guards have to see it, or the soldiers who watch over it
void FineForCaptive(Actor* apCaptive, int32_t aGold) noexcept
{
    TESFaction *pFaction = nullptr, *pAround = nullptr;
    bool hasSeen = false;
    ForEachNear(
        [&](Actor* apOther)
        {
            auto* pExtension = apOther->GetExtension();
            if ((hasSeen && pFaction) || apOther == apCaptive || !pExtension || pExtension->IsPlayer() || apOther->IsDead() || Distance(apOther, apCaptive) > 3000.f)
                return;
            TESFaction* pTheirs = CrimeFactionOf(apOther);
            pAround = pAround ? pAround : pTheirs;
            if ((!Native<bool>("IsGuard", false, apOther) && !World::Get().ctx().at<BattleService>().IsSoldier(apOther)) || IsAsleep(apOther) || !Native<bool>("HasLOS", false, apOther, static_cast<TESObjectREFR*>(apCaptive)))
                return;
            hasSeen = true;
            pFaction = pTheirs;
        });
    pFaction = pFaction ? pFaction : pAround;
    const void* pFine = hasSeen && pFaction ? FindNative({"Faction"}, "ModCrimeGold") : nullptr;
    spdlog::info("{:X} is taken along, {}", apCaptive->formID, pFine ? "a guard sees it" : "no guard sees it");
    if (!pFine)
        return;
    const PapyrusFunction<void, TESFaction, int32_t, bool> cFine(pFine);
    cFine(pFaction, aGold, false); // the guards take it from there
}

// Everything in it that can be taken goes to the player. What it was, in words.
std::string TakeAll(TESObjectREFR* apFrom) noexcept
{
    const void* pRemove = FindNative({"ObjectReference"}, "RemoveItem");
    if (!pRemove)
        return {};
    const PapyrusFunction<void, TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*> cRemove(pRemove);
    std::string names;
    int kinds = 0;
    for (const auto& entry : apFrom->GetInventory().Entries)
    {
        TESForm* pForm = entry.Count > 0 && !entry.IsQuestItem ? TESForm::GetById(World::Get().GetModSystem().GetGameId(entry.BaseId)) : nullptr;
        const std::string cName = pForm ? NameOf(pForm) : std::string();
        if (cName.empty())
            continue;
        cRemove(apFrom, pForm, entry.Count, true, static_cast<TESObjectREFR*>(PlayerCharacter::Get()));
        spdlog::info("Companion hands over {} of {:X}", entry.Count, pForm->formID);
        if (++kinds <= 8)
            names += (names.empty() ? "" : ", ") + (entry.Count > 1 ? std::to_string(entry.Count) + " " : std::string()) + cName;
    }
    return kinds > 8 ? names + " and more" : names;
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
    WorldWays::SetFolder(TiltedPhoques::GetPath()); // navways.bin, for walks across the land
    m_drawConnection = aImgui.OnDraw.connect<&NpcTalkService::OnDraw>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&NpcTalkService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&NpcTalkService::OnDisconnected>(this);
    m_voiceConnection = aDispatcher.sink<NotifyNpcVoice>().connect<&NpcTalkService::OnNpcVoice>(this);
    m_awayConnection = aDispatcher.sink<NotifyNpcsAway>().connect<&NpcTalkService::OnNpcsAway>(this);
    m_talkConnection = aDispatcher.sink<NotifyNpcTalk>().connect<&NpcTalkService::OnNpcTalk>(this);
    m_jointConnection = aDispatcher.sink<NotifyJoint>().connect<&NpcTalkService::OnJoint>(this);
    m_hitConnection = aDispatcher.sink<HitEvent>().connect<&NpcTalkService::OnHit>(this);
    m_menuTalkConnection = aDispatcher.sink<ActivateEvent>().connect<&NpcTalkService::OnMenuTalk>(this);
    m_otherMenuTalkConnection = aDispatcher.sink<NotifyActivate>().connect<&NpcTalkService::OnOtherMenuTalk>(this);
    m_takeConnection = aDispatcher.sink<InventoryChangeEvent>().connect<&NpcTalkService::OnInventoryChange>(this);
}

void HeardSorry() noexcept; // BattleNeutral.inl

// The one they call by name, or the closest person in front of the player, or the one they were talking to
Actor* NpcTalkService::FindListener(const std::string& acText) noexcept
{
    std::string said = acText;
    std::transform(said.begin(), said.end(), said.begin(), [](unsigned char aChar) { return static_cast<char>(std::tolower(aChar)); });
    if (HasAny(said, {"sorry", "apologi", "didn't mean", "didn't see you", "my bad", "my mistake", "an accident", "by accident", "on your side", "same side"}))
        HeardSorry();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pBest = nullptr;
    float best = 0.f;
    bool isMeant = false, isCalled = false, isAttacked = false, isFaced = false;
    const bool cAsksToYield = AsksToYield(acText);
    ForEachNear(
        [&](Actor* apActor)
        {
            const float cDistance = Distance(apActor, pPlayer);
            auto* pExtension = apActor->GetExtension();
            if (cDistance > std::max(kShouts, TalkDistance()) || !pExtension || pExtension->IsPlayer() || !IsPerson(apActor))
                return;
            const bool cIsSoldier = BattleService::IsFighting(apActor->formID);
            if (cIsSoldier && (!cAsksToYield || cDistance > kReach || apActor->IsDead()))
                return;
            const bool cAttacks = cDistance < kShouts && IsAttackingMe(apActor);
            // Forward is (sin, cos) of the rotation around z
            float angle = std::atan2(apActor->position.x - pPlayer->position.x, apActor->position.y - pPlayer->position.y) - pPlayer->rotation.z;
            angle = std::abs(std::remainder(angle, 6.2831853f));
            const bool cIsFar = cDistance > kReach;
            const int cByName = CalledByName(apActor, cIsFar ? FirstWords(acText) : acText);
            const bool cIsCalled = cByName || IsCalled(NameOf(apActor->baseForm), cIsFar ? FirstWords(acText) : acText);
            // Right in the middle of the view: less than a meter beside where the player looks, and nothing in between
            NiPoint3 chest = apActor->position, onScreen{};
            chest.z += IsAsleep(apActor) ? 40.f : 80.f; // in bed
            const bool cIsCentered = HUDMenuUtils::WorldPtToScreenPt3(chest, onScreen) && onScreen.z > 0.f && std::abs(onScreen.x - 0.5f) < 0.05f && std::abs(onScreen.y - 0.5f) < 0.25f; // third person looks past the player
            const bool cIsAimed = (cIsCentered || (angle < 0.35f && cDistance * std::sin(angle) < 65.f)) && (!cIsFar || cIsCalled || Native<bool>("HasLOS", false, pPlayer, static_cast<TESObjectREFR*>(apActor)));
            if (cIsFar && !cAttacks && !cIsCalled && !cIsAimed) // too far to be the one who happens to stand there
                return;
            const bool cIsFirst = cIsAimed || (cDistance < kFaceToFace && angle < kInFront);
            const float cScore = cDistance * (1.f + 2.f * angle) - (cIsCalled ? 10000.f : 0.f) - cByName * 10000.f - (cAttacks ? 2000.f : 0.f) - (cIsFirst ? 3000.f : 0.f);
            if ((angle < kInFront || cIsCalled || cAttacks) && (!pBest || cScore < best))
            {
                pBest = apActor;
                best = cScore;
                isMeant = cIsCalled || cIsAimed || cAttacks;
                isCalled = cIsCalled;
                isAttacked = cAttacks || cIsSoldier;
                isFaced = cIsAimed && cDistance < kFaceToFace;
            }
        });
    // An answer goes to the one they're talking with, also when a companion or a waitress happens to stand closer
    if (Actor* pLast = s_moreParts & NotifyNpcsAway::kStaysWith && !isCalled && !isAttacked && m_lastListener && Clock::now() - m_lastTalk < kStaysWith ? GetNpc(m_lastListener) : nullptr;
        pLast && pLast != pBest && pLast->GetNiNode() && !pLast->IsDead() && Distance(pLast, pPlayer) < std::max(kReachTalking, TalkDistance()))
    {
        const float cAngle = std::atan2(pLast->position.x - pPlayer->position.x, pLast->position.y - pPlayer->position.y) - pPlayer->rotation.z;
        const bool cIsInFront = std::abs(std::remainder(cAngle, 6.2831853f)) < kInFront;
        if (cIsInFront || !isFaced) // turned away and right in front of somebody else: it's for them
        {
            spdlog::info("{:X} is still the one who's talked to, not {:X}", pLast->formID, pBest ? pBest->formID : 0);
            pBest = pLast;
            isMeant = cIsInFront;
        }
    }
    // They walk behind the player, and nobody looks around first to say "wait here"
    if (const uint32_t cFollower = s_parts & NotifyNpcsAway::kOrders && !isMeant ? SharedCharacter::GetFollower(0) : 0)
    {
        Actor* pFollower = GetNpc(cFollower);
        if (pFollower && (IsOrder(acText) || IsCalled(NameOf(pFollower->baseForm), FirstWords(acText))) && pFollower->GetNiNode() && IsPerson(pFollower) && Distance(pFollower, pPlayer) < kHearsOrders)
            return pFollower;
    }
    if (pBest)
        return pBest;
    Actor* pLast = m_lastListener && Clock::now() - m_lastTalk < kStillTalking ? GetNpc(m_lastListener) : nullptr;
    return pLast && pLast->GetNiNode() && Distance(pLast, pPlayer) < std::max(kReachTalking, TalkDistance()) ? pLast : nullptr;
}

void NpcTalkService::WalkBehind(Actor* apActor, Actor* apTarget, float aRight, float aAhead) noexcept
{
    s_isTheRope = true;
    KeepNextTo(apActor, apTarget, aRight, aAhead, 0.f, 0.f, 0.f, 0.f, 200.f, 60.f);
    s_isTheRope = false;
}

bool NpcTalkService::IsSteered(uint32_t aFormId) noexcept
{
    return s_steered.count(aFormId) != 0;
}

void NpcTalkService::SendWalking(Actor* apActor, Actor* apNear, float aX, float aY, float aZ, bool aRuns) noexcept
{
    const float cX = aX - apNear->position.x, cY = aY - apNear->position.y, cSin = std::sin(apNear->rotation.z), cCos = std::cos(apNear->rotation.z);
    s_isTheRope = true;
    // Further off than this they run to get there: for a runner that is nearly always
    KeepNextTo(apActor, apNear, cX * cCos - cY * cSin, cX * cSin + cY * cCos, aZ - apNear->position.z, 0.f, 0.f, 0.f, aRuns ? 48.f : kOwnSpeed, 40.f);
    s_isTheRope = false;
}

void NpcTalkService::WalkAlone(Actor* apActor) noexcept
{
    LetGo(apActor);
}

void NpcTalkService::Creep(Actor* apActor) noexcept
{
    if (!apActor->IsInCombat() && !Native<bool>("IsSneaking", false, apActor))
        NativeVoid("StartSneaking", apActor);
}

bool NpcTalkService::IsSomebody(const Actor* apActor) noexcept
{
    return IsPerson(apActor);
}

bool NpcTalkService::IsNeeded(uint32_t aFormId) noexcept
{
    return PeopleInQuests().count(aFormId) != 0;
}

void NpcTalkService::RideTo(Actor* apRider, Actor* apTarget) noexcept
{
    RideTo(apRider, apTarget, apTarget->position);
}

bool NpcTalkService::RideTo(Actor* apRider, Actor* apTarget, const NiPoint3& acPlace) noexcept
{
    // The game only knows straight lines here as well, so the horse gets the next corner
    const NavPath::Point cTo{acPlace.x, acPlace.y, acPlace.z};
    NavPath::Point corner = cTo;
    const bool cHasWay = NextCorner(apRider, cTo, corner);
    const float cX = corner.X - apTarget->position.x, cY = corner.Y - apTarget->position.y, cSin = std::sin(apTarget->rotation.z), cCos = std::cos(apTarget->rotation.z);
    NativeVoid<Actor*, float, float, float, float, float, float, float, float>("KeepOffsetFromActor", apRider, apTarget, cX * cCos - cY * cSin, cX * cSin + cY * cCos, corner.Z - apTarget->position.z, 0.f, 0.f, 0.f,
                                                                               kOwnSpeed, 60.f);
    return cHasWay;
}

void NpcTalkService::StopRiding(Actor* apRider) noexcept
{
    NativeVoid("ClearKeepOffsetFromActor", apRider);
}
void NpcTalkService::TestWalk(uint32_t aFormId, uint32_t aTargetId, int aHow, float aSpeed) noexcept
{
    if (aHow == 3)
    {
        s_catchUp = aSpeed;
        s_walkEvery = std::chrono::milliseconds(aTargetId);
        return;
    }
    if (aHow >= 5 && aHow <= 7)
    {
        (aHow == 5 ? s_ahead : aHow == 6 ? s_cornerCatchUp : s_cornerRadius) = aSpeed;
        return;
    }
    Actor* pActor = GetNpc(aFormId);
    auto* pTarget = Cast<TESObjectREFR>(TESForm::GetById(aTargetId));
    if (!pActor || (!pTarget && aHow != 2))
        return;
    if (aHow == 4)
        Lead(pActor, PlayerCharacter::Get(), aTargetId);
    else if (aHow == 0)
        spdlog::info("{:X} walks to {:X}: {}", aFormId, aTargetId, WalkTo(pActor, pTarget, aSpeed));
    else if (aHow == 1)
        KeepNextTo(pActor, PlayerCharacter::Get(), 0.f, 600.f, 0.f, 0.f, 0.f, 0.f, 200.f, 20.f);
    else if (aHow == 8) // a while all by itself, straight to the player
    {
        spdlog::info("{:X} is steered to the player", aFormId);
        KeepNextTo(pActor, PlayerCharacter::Get(), 0.f, 100.f, 0.f, 0.f, 0.f, 0.f, 200.f, 20.f);
    }
    else
    {
        LetGo(pActor);
        NativeVoid("EvaluatePackage", pActor);
    }
}

void NpcTalkService::TestBody(uint32_t aFormId, const std::string& acWhat) noexcept
{
    if (acWhat.rfind("seat ", 0) == 0)
    {
        sscanf_s(acWhat.c_str() + 5, "%f %f", &s_seatTurn, &s_seatAhead);
        return;
    }
    Actor* pActor = GetNpc(aFormId);
    auto* pRoot = pActor ? pActor->GetNiNode() : nullptr;
    if (!pRoot)
        return;
    bool result = false;
    if (acWhat == "revert")
        result = pActor->animationGraphHolder.RevertAnimationGraphManager();
    else if (acWhat == "wake" || acWhat == "wakenow") // the game's own state for somebody who is about to get up
    {
        pActor->actorState.flags1 = (pActor->actorState.flags1 & ~(0xFu << 14)) | ((acWhat == "wake" ? 8u : 0u) << 14);
        BSFixedString leave("IdleBedExitStart");
        result = pActor->SendAnimationEvent(&leave);
    }
    else if (acWhat == "wakeflag")
        pActor->actorState.flags1 = (pActor->actorState.flags1 & ~(0xFu << 14)) | (8u << 14);
    else if (acWhat == "move" && pActor->parentCell)
        pActor->MoveTo(pActor->parentCell, pActor->position);
    else if (acWhat == "off" || acWhat == "on")
        NativeVoid<bool>(acWhat == "off" ? "DisableNoWait" : "EnableNoWait", pActor, false);
    if (!pActor->GetNiNode())
        return;
    else if (acWhat == "think")
        NativeVoid("EvaluatePackage", pActor);
    else if (acWhat == "seat" && pActor->parentCell)
    {
        TESObjectREFR* pSeat = nullptr;
        float best = 200.f;
        for (TESObjectREFR* pRef : pActor->parentCell->GetRefsByFormTypes({static_cast<FormType>(40)}))
        {
            const float cDistance = pRef ? std::hypot(pRef->position.x - pActor->position.x, pRef->position.y - pActor->position.y) : best;
            if (cDistance < best && std::abs(pRef->position.z - pActor->position.z) < 100.f)
            {
                pSeat = pRef;
                best = cDistance;
            }
        }
        if (pSeat)
        {
            pSeat->Activate(pActor, 0, nullptr, 1, 0);
            spdlog::info("Seat {:X} for {:X}, {:.0f} away", pSeat->formID, aFormId, best);
        }
    }
    else if (!acWhat.empty() && acWhat != "look" && acWhat != "move" && acWhat != "off" && acWhat != "on" && acWhat != "revert" && acWhat.rfind("wake", 0) != 0)
    {
        BSFixedString event(acWhat.c_str());
        result = pActor->SendAnimationEvent(&event);
    }
    constexpr size_t kWorldHeight = 0xA8; // of a node
    const auto cHeight = [&](const char* acpNode)
    {
        BSFixedString name(acpNode);
        const auto* pNode = reinterpret_cast<const uint8_t*>(pRoot->GetByName(name));
        return pNode ? *reinterpret_cast<const float*>(pNode + kWorldHeight) - pActor->position.z : -999.f;
    };
    spdlog::info("Body of {:X}, {} {}: flags {:X} combat {} head {:.0f}, hips {:.0f}, sits {}, sleeps {}, counts as asleep {}, remote {}, at {:.0f} {:.0f} {:.0f}", aFormId, acWhat, result, pActor->actorState.flags1, pActor->IsInCombat(), cHeight("NPC Head [Head]"), cHeight("NPC Pelvis [Pelv]"),
        Native<int32_t>("GetSitState", -1, pActor), Native<int32_t>("GetSleepState", -1, pActor), IsAsleep(pActor), pActor->GetExtension() && pActor->GetExtension()->IsRemote(), pActor->position.x, pActor->position.y, pActor->position.z);
}

NpcTalkService::Ahead NpcTalkService::WhoIsAhead() const noexcept
{
    Ahead ahead{};
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell)
        return ahead;
    if (Actor* pTalks = m_menuSpeaker ? Cast<Actor>(TESForm::GetById(m_menuSpeaker)) : nullptr; pTalks && pTalks->GetNiNode())
    {
        ahead.Look = pTalks->formID;
        ahead.Far = Distance(pTalks, pPlayer);
        ahead.LookName = NameOf(pTalks->baseForm);
        return ahead;
    }
    const auto cAngleTo = [&](const Actor* apActor)
    {
        const float cAngle = std::atan2(apActor->position.x - pPlayer->position.x, apActor->position.y - pPlayer->position.y) - pPlayer->rotation.z;
        return std::abs(std::remainder(cAngle, 6.2831853f));
    };
    float best = 0.f;
    ForEachNear(
        [&](Actor* apActor)
        {
            const float cDistance = Distance(apActor, pPlayer);
            const auto* pExtension = apActor->GetExtension();
            if (cDistance > kReachTalking || !pExtension || pExtension->IsPlayer() || !IsPerson(apActor) || apActor->IsDead() || BattleService::IsFighting(apActor->formID))
                return;
            const float cAngle = cAngleTo(apActor);
            NiPoint3 chest = apActor->position, onScreen{};
            chest.z += IsAsleep(apActor) ? 40.f : 80.f;
            const bool cIsCentered = HUDMenuUtils::WorldPtToScreenPt3(chest, onScreen) && onScreen.z > 0.f && std::abs(onScreen.x - 0.5f) < 0.05f && std::abs(onScreen.y - 0.5f) < 0.25f;
            if (!cIsCentered && !(cAngle < 0.35f && cDistance * std::sin(cAngle) < 65.f))
                return;
            const float cScore = cDistance * (1.f + 2.f * cAngle);
            if ((!ahead.Look || cScore < best) && Native<bool>("HasLOS", false, pPlayer, static_cast<TESObjectREFR*>(apActor)))
            {
                best = cScore;
                ahead.Look = apActor->formID;
                ahead.Far = cDistance;
                ahead.LookName = NameOf(apActor->baseForm);
            }
        });
    Actor* pLast = m_lastListener ? GetNpc(m_lastListener) : nullptr;
    if (pLast && pLast->GetNiNode() && !pLast->IsDead() && Distance(pLast, pPlayer) < std::max(kReachTalking, TalkDistance()))
    {
        const auto cNow = Clock::now();
        const bool cIsLast = m_answerBy == m_lastListener && m_answerUntil > m_lastTalk;
        ahead.Talk = m_lastListener;
        ahead.TalkName = NameOf(pLast->baseForm);
        ahead.Since = std::max(0.f, std::chrono::duration<float>(cNow - (cIsLast ? m_answerUntil : m_lastTalk)).count());
        ahead.IsInFront = cAngleTo(pLast) < kInFront;
        ahead.HasAsked = cIsLast && m_answerAsks;
    }
    return ahead;
}

bool NpcTalkService::Say(const std::string& acText, uint32_t aTo) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (m_world.ctx().at<ShackleService>().OnWords(acText)) // an order to somebody on the rope
        return true;
    if (acText.empty() || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell)
        return false;
    Actor* pListener = m_menuSpeaker ? GetNpc(m_menuSpeaker) : aTo ? GetNpc(aTo) : nullptr; // with the dialogue screen open it's for them
    if (!pListener || !pListener->GetNiNode() || Distance(pListener, pPlayer) > std::max(kReachTalking, TalkDistance()))
        pListener = FindListener(acText);
    if (!pListener || !Tell(pListener, acText, false))
        return false;
    Noted(pPlayer, acText, pListener, false);
    m_lastListener = pListener->formID;
    m_lastTalk = Clock::now();
    return true;
}

void NpcTalkService::Listen() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell)
        return;
    if (Actor* pListener = FindListener({}); pListener && !pListener->IsInCombat())
        Tell(pListener, "listen:", true);
}

std::string NpcTalkService::NamesAround() const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    std::string names;
    ForEachNear(
        [&](Actor* apActor)
        {
            const std::string cName = NameOf(apActor->baseForm);
            if (names.size() < 200 && !cName.empty() && Distance(apActor, pPlayer) < std::max(kNearby, TalkDistance()) && names.find(cName) == std::string::npos)
                names += (names.empty() ? "" : ", ") + cName;
            // and the names over their heads, so that the ear spells them right
            if (const std::string cCalled = CalledOf(apActor); names.size() < 200 && cCalled != cName && Distance(apActor, pPlayer) < std::max(kNearby, TalkDistance()))
                names += (names.empty() ? "" : ", ") + cCalled.substr(0, cCalled.find(", "));
        });
    return names;
}

void NpcTalkService::OnSmoked(const std::string& acEvent) noexcept
{
    const auto cNow = Clock::now();
    // The mod's own script, not a puff from here: it turned the view around just now, so longer ago is what the player wanted
    if (s_parts & NotifyNpcsAway::kJoints && !m_along.pKind && acEvent.rfind("CannabisSmoke", 0) == 0)
    {
        m_joints.erase(0x14); // a fresh one
        if (m_thirdSince != Clock::time_point{} && cNow - m_thirdSince > 5s)
        {
            m_keepsThirdUntil = cNow + kModSmokes;
            s_keepsThird = true;
        }
    }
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
            if (IsKid(apActor) || m_smoking.count(apActor->formID) || IsAsleep(apActor))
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

namespace
{
bool HeightsOf(Actor* apActor, float& aHead, float& aHips) noexcept; // further down

// One word for what somebody is doing, when it's worth a look. The helper knows these (npcsight.py)
const char* StateOf(Actor* apActor) noexcept
{
    constexpr uint32_t kMoves = 0xF, kRuns = 1 << 7 | 1 << 8, kSneaks = 1 << 9;
    constexpr float kSeated = 55.f; // hips over the feet, higher is standing at a forge or a counter
    const uint32_t cFlags = apActor->actorState.flags1;
    if (apActor->IsDead())
        return "dead";
    if (apActor->IsInCombat())
        return "fights";
    if (apActor->actorState.IsWeaponDrawn())
        return "drawn";
    if (IsAsleep(apActor) || Native<int32_t>("GetSleepState", 0, apActor) == 3)
        return "asleep";
    if (Native<int32_t>("GetSitState", 0, apActor) == 3)
    {
        float head = 0.f, hips = 0.f;
        return HeightsOf(apActor, head, hips) && hips > kSeated ? "works" : "sits";
    }
    if (cFlags & kSneaks)
        return "sneaks";
    return cFlags & kMoves && cFlags & kRuns ? "runs" : nullptr;
}
} // namespace

std::string NpcTalkService::NowOf(Actor* apActor) const noexcept
{
    const uint32_t cId = apActor->formID;
    std::vector<std::string> does;
    // A name of their own over their head (a soldier, a commander): the game's talk only knows them as "Imperial Soldier"
    if (const std::string cCalled = CalledOf(apActor); cCalled != NameOf(apActor->baseForm))
    {
        const auto cAt = cCalled.find(", ");
        does.push_back("your own name is " + cCalled.substr(0, cAt) + (cAt == std::string::npos ? std::string() : " and your rank is " + cCalled.substr(cAt + 2)));
    }
    auto& battle = World::Get().ctx().at<BattleService>();
    if (battle.IsSoldier(apActor))
    {
        const std::string cOf = battle.WhoseSoldier(apActor);
        does.push_back("you're a soldier under arms" + (cOf.empty() ? std::string() : " for " + cOf) + " and under your commander's orders");
        if (const std::string cNature = battle.NatureOf(apActor); !cNature.empty())
            does.push_back("as a person: " + cNature);
    }
    else if (HasFolkOrder(cId))
        does.push_back("you're carrying out an order of your own side's leader");
    if (SharedCharacter::GetFollower(0) == cId)
        does.push_back("you're travelling with the player you're talking to");
    if (const auto it = m_leading.find(cId); it != m_leading.end())
        does.push_back(it->second.PlaceId ? "you're walking ahead to show the way to a place nearby" : "you're leading the way on a long walk to another part of Skyrim");
    if (const auto it = m_plans.find(cId); it != m_plans.end() && it->second.At < it->second.Steps.size())
    {
        const std::string cStep = it->second.Steps[it->second.At].substr(0, it->second.Steps[it->second.At].find(':'));
        does.push_back(cStep == "go" || cStep == "to" ? "you're on your way somewhere because you said you would" :
                       cStep == "wait" || cStep == "guard" ? "you're standing and waiting because you said you would" : "you're in the middle of an errand you said you'd do");
    }
    if (const auto it = m_working.find(cId); it != m_working.end())
        does.push_back(it->second.IsSeat ? "you sat down because you were asked to" : it->second.IsMourner ? "you've gone to somebody who was just killed" : it->second.IsBearer ? "you're seeing to a body that lies in town" : it->second.IsSocial ? "you're looking in on a friend" : "you're at your work");
    if (m_sheltering.count(cId))
        does.push_back("you're getting out of the weather");
    if (apActor->actorValueOwner.GetValue(ActorValueInfo::kWaitingForPlayer) > 0.f)
        does.push_back("you're waiting where you were told to wait");
    if (const char* cpState = StateOf(apActor))
    {
        const std::string cState = cpState;
        if (cState == "sits")
            does.push_back("you're sitting");
        else if (cState == "works")
            does.push_back("you're busy with your hands");
        else if (cState == "asleep")
            does.push_back("you were asleep a moment ago");
        else if (cState == "drawn")
            does.push_back("your weapon is out");
        else if (cState == "sneaks")
            does.push_back("you're sneaking");
        else if (cState == "runs")
            does.push_back("you're running");
    }
    std::string out;
    for (const std::string& cOne : does)
        out += (out.empty() ? "" : "; ") + cOne;
    std::replace(out.begin(), out.end(), ',', ' ');
    return out;
}

bool NpcTalkService::Tell(Actor* pListener, const std::string& acText, bool aIsEvent, bool aIsFirst, Actor* apOther) noexcept
{
    // Only for their memory, nobody answers it: also in the middle of a battle
    const bool cIsNote = aIsEvent && (acText.rfind("said:", 0) == 0 || acText.rfind("watched:", 0) == 0 || acText.rfind("refused:", 0) == 0);
    // Soldiers in a battle broke off in the middle of a fight to say something (13:36, 28/12)
    if ((BattleService::IsFighting(pListener->formID) && !cIsNote && acText.rfind("colors:", 0) != 0 && (aIsEvent || apOther || !AsksToYield(acText))) || (apOther && BattleService::IsFighting(apOther->formID)))
        return false;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();

    // What was just picked in the game's own menu goes first, so that they know it when they answer. "listen:" is a player starting to speak
    if (!aIsEvent || acText == "listen:")
    {
        HeardUpdate(true);
        if (!apOther)
            TellThere(pListener); // and what they saw and heard around them
    }

    const auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    const auto cIdOf = [&](const Actor* apActor)
    {
        const auto it = std::find_if(view.begin(), view.end(), [&](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == apActor->formID; });
        return it != view.end() ? Utils::GetServerId(*it) : std::nullopt;
    };
    const auto cServerId = cIdOf(pListener);
    if (!cServerId)
        return false;
    if (!aIsEvent)
        Hush(pListener->formID);
    if (!aIsEvent && m_question.FormId == pListener->formID && !m_question.IsIrons) // an answer, so they wait again and may ask again
    {
        m_question.LastWord = Clock::now();
        m_question.IsAskedAgain = m_question.IsJudged = false;
    }
    if (!aIsEvent && !apOther && m_steel.Front == pListener->formID)
        m_steel.LastWord = Clock::now();

    RequestNpcTalk request{};
    request.IsFirst = aIsFirst;
    if (s_parts & NotifyNpcsAway::kLeadTheWay && !apOther && !IsKid(pListener) && !pListener->IsInCombat() && acText != "watch:")
        request.Places = PlacesFor(pListener, m_quietPlace).c_str();
    if (acText.rfind("daily:", 0) == 0)
        request.Places = m_workplaces.c_str();
    if (apOther)
    {
        const auto cOtherId = cIdOf(apOther);
        if (!cOtherId)
            return false;
        request.OtherId = *cOtherId;
        request.OtherName = NameOf(apOther->baseForm).c_str();
        request.OtherRace = NameOf(apOther->race).c_str();
        request.IsOtherFemale = IsFemale(apOther);
        request.OtherTraits = TraitsOf(apOther).c_str();
    }
    request.IsEvent = aIsEvent;
    std::string traits = TraitsOf(pListener);
    if (const Lit cLit = s_parts & NotifyNpcsAway::kJoints ? JointOf(pPlayer) : Lit{}; cLit.IsWorn)
        traits = fmt::format("lit:{},", KindInMouth(cLit.FormId)->cpName) + traits;
    if (const auto it = m_hurt.find(pListener->formID); it != m_hurt.end() && !cIsNote && acText != "named:" && acText.rfind("did:", 0) != 0 && acText.rfind("heard:", 0) != 0 && acText.rfind("tired:", 0) != 0 && acText.rfind("there:", 0) != 0 && acText != "listen:") // those aren't talks
    {
        traits = fmt::format("hurt:{},", std::min(it->second, 9)) + traits;
        m_hurt.erase(it);
    }
    // The player talks while they are still talking to this player: what they didn't get to say. The helper decides whether they stop for it
    if (const auto it = m_speakers.find(pListener->formID); s_moreParts & NotifyNpcsAway::kGestures && !aIsEvent && !aIsFirst && !apOther && it != m_speakers.end() && Utils::GetByServerId<Actor>(it->second.To) == pPlayer)
    {
        std::string unsaid;
        for (const Line& line : it->second.Lines)
            unsaid += (unsaid.empty() || line.Text.empty() ? "" : " ") + line.Text;
        if (!unsaid.empty() || (it->second.IsShowing && it->second.Until - Clock::now() > kLeftToSay))
        {
            std::replace(unsaid.begin(), unsaid.end(), ',', ' ');
            traits = fmt::format("over:{},", unsaid.empty() ? "-" : unsaid.substr(0, 160)) + traits;
        }
    }
    bool isFighting = pListener->IsInCombat();
    if (s_parts & NotifyNpcsAway::kFightTalk && !IsKid(pListener))
    {
        // The game that doesn't have them may not know about the fight
        const auto it = m_fights.find(pListener->formID);
        isFighting = isFighting || (it != m_fights.end() && it->second.Fought != Clock::time_point{} && Clock::now() - it->second.Fought < 12s);
        if (isFighting)
        {
            const Actor* pFoe = pListener->IsInCombat() ? pListener->GetCombatTarget() : nullptr;
            std::string foe = pFoe == pPlayer ? "me" : pFoe && pFoe->baseForm ? NameOf(pFoe->baseForm) : "";
            std::replace(foe.begin(), foe.end(), ',', ' ');
            if (!foe.empty())
                traits = fmt::format("fights:{},", foe) + traits;
            const float cMost = std::max(pListener->GetActorPermanentValue(ActorValueInfo::kHealth), 1.f);
            traits = fmt::format("hp:{},", std::clamp(static_cast<int>(pListener->GetActorValue(ActorValueInfo::kHealth) / cMost * 100.f), 0, 100)) + traits;
            const float cMine = std::max(pPlayer->GetActorPermanentValue(ActorValueInfo::kHealth), 1.f); // whoever gives up is only spared under 30
            traits = fmt::format("php:{},", std::clamp(static_cast<int>(pPlayer->GetActorValue(ActorValueInfo::kHealth) / cMine * 100.f), 0, 100)) + traits;
        }
    }
    if (const float cApart = Distance(pListener, pPlayer); s_parts & NotifyNpcsAway::kFarTalk && !aIsEvent && !aIsFirst && !apOther && cApart > 14.f * kMeter)
        traits = fmt::format("shouts:{:.0f},", cApart / kMeter) + traits;
    traits = WhatGuardsSee(pListener) + traits;
    if (s_parts & NotifyNpcsAway::kReacts && !IsKid(pListener))
        traits = Looks() + traits;
    if (!IsKid(pListener))
        traits = TownTraits(pListener->formID) + traits;
    if (!m_notice.empty())
        traits = fmt::format("notice:{},", m_notice) + traits;
    if (!m_body.empty())
        traits = fmt::format("body:{},{},", m_body, m_isBodyMine ? "bykiller" : "sawnobody") + traits;
    if (s_parts & NotifyNpcsAway::kShelter)
    {
        static const char* s_skies[] = {"clear", "cloudy", "rain", "snow"};
        if (const int32_t cSky = WeatherNow(); cSky >= 0 && cSky < 4)
            traits = fmt::format("weather:{},", s_skies[cSky]) + traits;
        if (m_sheltering.count(pListener->formID))
            traits = "shelter," + traits;
        if (IsOutside(pListener))
            traits = "outside," + traits;
    }
    if (s_parts & NotifyNpcsAway::kOrders && SharedCharacter::GetFollower(0) == pListener->formID)
    {
        std::string foes;
        int count = 0;
        ForEachFoe(
            [&](Actor* apFoe)
            {
                std::string name = NameOf(apFoe->baseForm);
                std::replace(name.begin(), name.end(), ',', ' ');
                if (!name.empty() && ++count <= 4)
                    foes += (foes.empty() ? "" : ";") + name;
            });
        if (!foes.empty())
            traits = fmt::format("foes:{},", foes) + traits;
        if (pListener->actorValueOwner.GetValue(ActorValueInfo::kWaitingForPlayer) > 0.f)
            traits = "waits," + traits;
    }
    traits = ServesTraits(pListener) + m_world.ctx().at<ShackleService>().TraitsOf(pListener) + DebtTraits(pListener) + FistTraits(pListener) + traits;
    if (const std::string cDoes = IsKid(pListener) ? std::string() : NowOf(pListener); !cDoes.empty())
        traits = fmt::format("now:{},", cDoes) + traits; // in front: the server cuts what's too long at the end
    if (s_moreParts & NotifyNpcsAway::kWatcher && !aIsEvent && !apOther && !IsKid(pListener))
    {
        if (const std::string cDoing = DoingOf(pListener); !cDoing.empty())
            traits = fmt::format("doing:{},", cDoing) + traits;
    }
    if (!apOther)
        traits = ItemTraits(pListener, acText, aIsEvent) + traits;
    request.Traits = traits.c_str();
    request.Carries = WhatToSmoke().c_str();
    request.Has = WhatsInTheBag().c_str();
    request.ServerId = *cServerId;
    request.Text = acText.c_str();
    request.Name = NameOf(pListener->baseForm).c_str();
    request.Race = NameOf(pListener->race).c_str();
    request.IsFemale = IsFemale(pListener);
    request.IsFighting = isFighting;
    request.PlayerRace = NameOf(pPlayer->race).c_str();
    request.IsPlayerFemale = IsFemale(pPlayer);

    const std::string place = PlaceOf(pPlayer);
    request.Place = place.c_str();

    // Whoever the words are about first, then the closest: a full inn has more people than fit
    std::string low = acText;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::vector<std::pair<float, std::string>> around, doing;
    ForEachNear(
        [&](Actor* apActor)
        {
            const std::string cName = NameOf(apActor->baseForm);
            const float cDistance = Distance(apActor, pListener);
            if (apActor == pListener || cName.empty() || cDistance > kNearby)
                return;
            std::string first = cName.substr(0, cName.find(' '));
            std::transform(first.begin(), first.end(), first.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            around.emplace_back(first.size() > 2 && low.find(first) != std::string::npos ? cDistance - kNearby : cDistance, cName);
            if (const char* cpState = apActor == pPlayer || !IsPerson(apActor) ? nullptr : StateOf(apActor); cpState && cName.find_first_of(",;=") == std::string::npos)
                doing.emplace_back(cDistance, cName + "=" + cpState);
        });
    std::sort(around.begin(), around.end());
    std::sort(doing.begin(), doing.end());
    if (!apOther && !doing.empty())
    {
        std::string those;
        for (size_t i = 0; i < std::min<size_t>(doing.size(), 6); i++)
            those += (i ? ";" : "") + doing[i].second;
        request.Traits = fmt::format("near:{},{}", those, request.Traits.c_str()).c_str();
    }
    std::string nearby;
    for (size_t i = 0; i < std::min<size_t>(around.size(), 12) && nearby.size() < 220; i++)
        nearby += (nearby.empty() ? "" : ", ") + around[i].second;
    request.Nearby = nearby.c_str();

    if (!aIsEvent) // hit before the answer comes, they don't give it any more
        TalksNow(pListener);
    spdlog::info("Talking to {:X} {} in {}, near {}. {}. Player has {}", pListener->formID, request.Name.c_str(), place, nearby, request.Traits.c_str(), request.Carries.c_str());
    return m_transport.Send(request);
}

void NpcTalkService::OnNpcTalk(const NotifyNpcTalk& acMessage) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ServerId);
    if (pActor && !acMessage.Action.empty() && m_shows.Start(pActor, acMessage.Action.c_str()))
        return;

    // A commander of the enemy to a player he knows, in a fight (server: BattleRivals.inl): "rival <kind> <his rank and name>"
    if (acMessage.Action.rfind("rival ", 0) == 0)
    {
        const std::string cAction(acMessage.Action.c_str());
        const auto cSpace = cAction.find(' ', 6);
        bool isSaid = false;
        if (pActor && GetNpc(pActor->formID)) // one who has fallen only has it written under his name
        {
            CutOff(pActor);
            isSaid = CallOut(pActor, acMessage.Text.c_str(), "");
        }
        if (cSpace != std::string::npos && Utils::GetByServerId<Actor>(acMessage.PlayerServerId) == PlayerCharacter::Get())
            m_world.ctx().at<BattleService>().ShowRival(cAction.substr(cSpace + 1), isSaid ? std::string() : std::string(acMessage.Text.c_str()));
        return;
    }

    if (!pActor || !GetNpc(pActor->formID))
    {
        // Left while the answer was on its way: the gold still changes hands, it's in the books already
        if (acMessage.Action.empty() || Utils::GetByServerId<Actor>(acMessage.PlayerServerId) != PlayerCharacter::Get())
            return;
        const char* cpAction = acMessage.Action.c_str();
        uint32_t item = 0, count = 0, gold = 0;
        if (std::sscanf(cpAction, "lend %u", &gold) == 1 || std::sscanf(cpAction, "refund %u", &gold) == 1 || std::sscanf(cpAction, "paid %u", &gold) == 1)
            GetPaid(gold);
        else if (std::sscanf(cpAction, "repay %u", &gold) == 1 || std::sscanf(cpAction, "hire %u", &gold) == 1)
            PayGold(gold);
        else if (std::sscanf(cpAction, "loot %x %u %u", &item, &count, &gold) == 3)
        {
            Inventory::Entry thing{};
            if (item && count && m_world.GetModSystem().GetServerModId(item, thing.BaseId))
            {
                thing.Count = static_cast<int32_t>(count);
                PlayerCharacter::Get()->AddOrRemoveItem(thing);
            }
            GetPaid(gold);
        }
        return;
    }

    if (acMessage.Action == "cut")
    {
        spdlog::info("{:X} breaks off", pActor->formID);
        m_voices.erase(acMessage.ServerId);
        CutOff(pActor);
        auto& fight = m_fights[pActor->formID];
        fight.Said = fight.Fought = Clock::now();
        return;
    }

    if (acMessage.Action == "quiet") // somebody talks over them, or they were noticed
    {
        spdlog::info("{:X} stops in the middle of it", pActor->formID);
        m_voices.erase(acMessage.ServerId);
        CutOff(pActor);
        return;
    }

    if (const std::string cAction(acMessage.Action.c_str()); cAction.rfind("play ", 0) == 0)
    {
        // Between the two sentences where it belongs, not while they still say the one before
        if (const auto it = m_speakers.find(pActor->formID); it != m_speakers.end() && !it->second.Lines.empty())
            it->second.Lines.push_back({{}, {}, cAction.substr(5), acMessage.PlayerServerId});
        else
            PlayGesture(pActor, cAction.substr(5), Utils::GetByServerId<Actor>(acMessage.PlayerServerId));
        return;
    }

    if (const std::string cAction(acMessage.Action.c_str()); cAction.rfind("march ", 0) == 0) // a slave runs to a barracks
    {
        Plan plan{};
        plan.PlayerId = PlayerCharacter::Get()->formID;
        plan.Steps = {"go:@" + cAction.substr(6)};
        plan.Since = plan.Moved = Clock::now();
        plan.X = plan.LastX = pActor->position.x;
        plan.Y = plan.LastY = pActor->position.y;
        plan.Z = pActor->position.z;
        m_plans[pActor->formID] = std::move(plan);
        return;
    }

    if (!acMessage.Action.empty())
    {
        if (!WaitsForMenu(pActor, acMessage.PlayerServerId, acMessage.Action.c_str()))
            Act(pActor, acMessage.PlayerServerId, acMessage.Action.c_str());
        return;
    }

    auto& speaker = m_speakers[pActor->formID];
    speaker.To = acMessage.PlayerServerId;
    if (!acMessage.Text.empty())
    {
        Actor* pTo = Utils::GetByServerId<Actor>(acMessage.PlayerServerId);
        if (pTo && pTo->GetExtension() && !pTo->GetExtension()->IsPlayer() && (IsAsleep(pActor) || IsAsleep(pTo)))
        {
            spdlog::info("{:X} went to bed, that talk is over", IsAsleep(pActor) ? pActor->formID : pTo->formID);
            m_voices.erase(acMessage.ServerId);
            return;
        }
        spdlog::info("{:X} says: {}", pActor->formID, acMessage.Text.c_str());
        TalksNow(pActor);
        // Two who talk to each other stop for it and face each other
        if (pTo && pTo->GetExtension() && !pTo->GetExtension()->IsPlayer() && !(Native<int32_t>("GetSitState", 0, pActor) != 0 && Native<int32_t>("GetSitState", 0, pTo) != 0))
            for (const auto& [pOne, pOther] : {std::pair<Actor*, Actor*>{pActor, pTo}, std::pair<Actor*, Actor*>{pTo, pActor}})
            {
                const auto cWay = m_bodyWays.find(pOne->formID);
                if ((cWay == m_bodyWays.end() || cWay->second.PlayerId == pOther->formID) && !pOne->IsInCombat() && !Native<bool>("IsPlayerTeammate", false, pOne))
                    BodyStart(pOne, pOther, "look");
            }
        if (speaker.Lines.empty() && !speaker.IsShowing)
            speaker.Until = Clock::now();
        Line line{acMessage.Text.c_str(), {}};
        line.WasFighting = pActor->IsInCombat();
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
    Actor* pTo = Utils::GetByServerId<Actor>(acMessage.PlayerServerId);
    if (pTo && pTo->GetExtension() && pTo->GetExtension()->IsPlayer())
        WakeUp(pActor, pTo);
    LookAt(pActor, pTo);
}

void NpcTalkService::OnNpcVoice(const NotifyNpcVoice& acMessage) noexcept
{
    auto& voice = m_voices[acMessage.ServerId];
    if (acMessage.Index == 0)
        voice.clear();
    if (voice.size() < 512 * 1024)
        voice.append(acMessage.Data.data(), acMessage.Data.size());
}

// A player talks to somebody in bed. The game they belong to gets them up, the others see it.
void NpcTalkService::WakeUp(Actor* apActor, Actor* apPlayer) noexcept
{
    const Speaks cWhoSays(WalkRules::kTalked);
    if (const auto it = m_awake.find(apActor->formID); it != m_awake.end()) // still up from before
    {
        it->second = Clock::now() + kStaysUp;
        m_wokenBy[apActor->formID] = apPlayer->formID;
        return;
    }
    if (!(s_parts & NotifyNpcsAway::kSleepers) || IsKid(apActor) || !IsAsleep(apActor))
        return;
    m_speakers[apActor->formID].GetsUpBy = Clock::now() + kGetsOutOfBed;
    if (!apActor->GetExtension() || apActor->GetExtension()->IsRemote())
        return;
    m_awake[apActor->formID] = Clock::now() + kStaysUp;
    m_wokenBy[apActor->formID] = apPlayer->formID;
    GetsUp(apActor);
    BSFixedString leave("IdleBedExitStart"), stand("IdleForceDefaultState");
    const bool cLeaves = apActor->SendAnimationEvent(&leave);
    const bool cStands = !cLeaves && apActor->SendAnimationEvent(&stand);
    spdlog::info("{:X} is woken up, leaves the bed {}, just stands {}", apActor->formID, cLeaves, cStands);
    KeepNextTo(apActor, apPlayer, 0.f, 120.f, 0.f, 0.f, 0.f, 0.f, 100000.f, 20.f); // or their day plan puts them right back
}

// The game's own talk menu. Nothing happens to them inside of the click itself
void NpcTalkService::OnMenuTalk(const ActivateEvent& acEvent) noexcept
{
    if (acEvent.pObject && acEvent.pActivator && acEvent.pActivator == PlayerCharacter::Get() && Cast<Actor>(acEvent.pObject))
        m_menuTalks[acEvent.pObject->formID] = acEvent.pActivator->formID;
}

void NpcTalkService::OnOtherMenuTalk(const NotifyActivate& acMessage) noexcept
{
    Actor* pPlayer = Utils::GetByServerId<Actor>(acMessage.ActivatorId);
    const uint32_t cFormId = World::Get().GetModSystem().GetGameId(acMessage.Id);
    if (pPlayer && pPlayer->GetExtension() && pPlayer->GetExtension()->IsPlayer() && Cast<Actor>(TESForm::GetById(cFormId)))
        m_menuTalks[cFormId] = pPlayer->formID;
}

// Paying, jail or a fight can't begin while the screen is open, and they finish their sentence first
bool NpcTalkService::WaitsForMenu(const Actor* apActor, uint32_t aPlayerServerId, const std::string& acAction) noexcept
{
    static constexpr const char* s_ends[] = {"law ", "calloff", "irons", "truce ", "side ", "fight", "fists", "follow", "come", "lead "};
    if (!m_menuSpeaker || m_menuSpeaker != apActor->formID || Utils::GetByServerId<Actor>(aPlayerServerId) != PlayerCharacter::Get() || m_afterMenu.size() > 8 ||
        std::none_of(std::begin(s_ends), std::end(s_ends), [&](const char* acpWord) { return acAction.rfind(acpWord, 0) == 0; }))
        return false;
    m_afterMenu.push_back({apActor->formID, aPlayerServerId, acAction, Clock::now()});
    return true;
}

bool NpcTalkService::GiveUpTo(uint32_t aGuardId) noexcept
{
    Actor* pGuard = GetNpc(aGuardId ? aGuardId : Clock::now() - m_screenGuardAt < 15s ? m_screenGuard : 0);
    const auto cId = pGuard && !pGuard->IsDead() ? ServerIdOf(pGuard) : std::nullopt;
    if (!cId || !m_transport.IsOnline() || ShackleService::IsBound(0x14))
        return false;
    RequestShackle request{};
    request.What = RequestShackle::kGiveUp;
    request.How = 2;
    request.TargetId = *cId;
    return m_transport.Send(request);
}

// Their bounty is put aside on the way, or every other guard would stop them. Whoever gets away has it back
void NpcTalkService::LedOffUpdate() noexcept
{
    if (Actor* pTalks = m_menuSpeaker ? GetNpc(m_menuSpeaker) : nullptr; pTalks && Native<bool>("IsGuard", false, pTalks))
    {
        m_screenGuard = m_menuSpeaker;
        m_screenGuardAt = Clock::now();
    }
    if (!m_ledOff.FactionId)
        return;
    const auto cNow = Clock::now();
    if (ShackleService::IsBound(0x14))
    {
        m_ledOff.WasBound = true;
        m_ledOff.Loose = cNow;
    }
    if (cNow - m_ledOff.Loose < (m_ledOff.WasBound ? 8s : 20s)) // "law in" comes at the jail's door
        return;
    spdlog::info("This player got away on the way to jail");
    BountyBack();
}

void NpcTalkService::LawLeftUpdate() noexcept
{
    constexpr auto kSettles = 2500ms; // what they chose on the screen needs a moment to come true
    constexpr auto kForgets = 300s;
    const auto cNow = Clock::now();
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (m_lawLeft.Times && cNow - m_lawLeft.Last > kForgets)
        m_lawLeft = {};
    if (m_menuSpeaker)
    {
        Actor* pTalks = GetNpc(m_menuSpeaker);
        m_lawLeft.IsOpen = pTalks && Native<bool>("IsGuard", false, pTalks) && Bounty(CrimeFactionOf(pTalks)) > 0;
        if (m_lawLeft.IsOpen)
            m_lawLeft.Guard = m_menuSpeaker;
        m_lawLeft.OpenAt = cNow;
        return;
    }
    if (!m_lawLeft.IsOpen)
        return;
    if (!m_afterMenu.empty())
        m_lawLeft.OpenAt = cNow;
    if (cNow - m_lawLeft.OpenAt < kSettles)
        return;
    m_lawLeft.IsOpen = false;
    Actor* pGuard = GetNpc(m_lawLeft.Guard);
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell || SharedCharacter::IsLoadingScreenUp() || pMe->IsDead() || pMe->IsInCombat() || ShackleService::IsBound(0x14) || m_ledOff.FactionId || !pGuard || !pGuard->GetNiNode() || pGuard->IsDead() ||
        pGuard->IsInCombat() || m_peace.count(m_lawLeft.Guard) || Bounty(CrimeFactionOf(pGuard)) <= 0 || Distance(pGuard, pMe) > 1500.f)
    {
        m_lawLeft = {};
        return;
    }
    ++m_lawLeft.Times;
    m_lawLeft.Last = cNow;
    m_nextArrest = cNow; // UpdateWanted waits for their answer first
    const bool cTold = Tell(pGuard, fmt::format("law:left {}", m_lawLeft.Times), true);
    m_lastListener = m_lawLeft.Guard; // the player can just answer
    m_lastTalk = cNow;
    LookAt(pGuard, pMe);
    spdlog::info("{:X}: this player turns away from the arrest, time {}, told {}", m_lawLeft.Guard, m_lawLeft.Times, cTold);
}

void NpcTalkService::BountyBack() noexcept
{
    auto* pFaction = m_ledOff.FactionId ? Cast<TESFaction>(TESForm::GetById(m_ledOff.FactionId)) : nullptr;
    if (const void* pSet = FindNative({"Faction"}, "SetCrimeGold"); pFaction && pSet)
    {
        const PapyrusFunction<void, TESFaction, int32_t> cSet(pSet);
        cSet(pFaction, Bounty(pFaction) + m_ledOff.Gold);
    }
    spdlog::info("The bounty of {} is back", m_ledOff.Gold);
    m_ledOff = {};
}

void NpcTalkService::AfterMenuUpdate() noexcept
{
    if (m_afterMenu.empty())
        return;
    static const BSFixedString s_dialogue("Dialogue Menu");
    const AfterMenu cNext = m_afterMenu.front();
    const auto cWaited = Clock::now() - cNext.Since;
    auto* pUi = UI::Get();
    if (pUi && pUi->GetMenuOpen(s_dialogue) && cWaited < 20s)
    {
        const auto it = m_speakers.find(cNext.FormId);
        const bool cSpeaks = it != m_speakers.end() && (it->second.IsShowing || !it->second.Lines.empty());
        if (cWaited > 600ms && (!cSpeaks || cWaited > 12s))
            pUi->CloseAllMenus();
        return;
    }
    m_afterMenu.erase(m_afterMenu.begin());
    if (Actor* pActor = GetNpc(cNext.FormId); pActor && !pActor->IsDead())
    {
        spdlog::info("{:X}, after the talk in the dialogue screen: {}", cNext.FormId, cNext.Action);
        Act(pActor, cNext.PlayerServerId, cNext.Action);
    }
}

void NpcTalkService::UpdateMenuTalks() noexcept
{
    constexpr auto kReadsMenu = 120s; // before they go back to bed, nobody chooses that fast
    // Whoever the open menu belongs to, however it was opened
    const auto* pMenu = MenuTopicManager::Get();
    const auto* pTalks = pMenu && pMenu->menuOpen && pMenu->speaker ? Cast<Actor>(TESObjectREFR::GetByHandle(pMenu->speaker.handle.iBits)) : nullptr;
    if (const uint32_t cSpeaker = pTalks ? pTalks->formID : 0; cSpeaker != std::exchange(m_menuSpeaker, cSpeaker) && cSpeaker)
    {
        m_menuTalks[cSpeaker] = PlayerCharacter::Get()->formID;
        if (Actor* pWho = Cast<Actor>(TESForm::GetById(cSpeaker)); pWho && pWho->GetExtension() && !pWho->GetExtension()->IsRemote())
            LetGo(pWho); // they stop for it, whatever walked them
    }
    s_inTalkMenu = m_menuSpeaker;
    const auto cTalks = std::move(m_menuTalks);
    m_menuTalks.clear();
    for (const auto& [formId, playerId] : cTalks)
    {
        if (Actor* pWho = GetNpc(formId))
            spdlog::info("{:X} is in the talk menu of {:X}, asleep {}, awake for it {}, parts {}, extension {}", formId, playerId, IsAsleep(pWho), m_awake.count(formId), (s_parts & NotifyNpcsAway::kSleepers) != 0, pWho->GetExtension() != nullptr);
    }
    for (const auto& [formId, playerId] : cTalks)
    {
        Actor* pActor = GetNpc(formId);
        Actor* pPlayer = Cast<Actor>(TESForm::GetById(playerId));
        if (!pActor || !pPlayer || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsPlayer() || pActor->IsDead() || pActor->IsInCombat() || !IsPerson(pActor))
            continue;
        WakeUp(pActor, pPlayer);
        if (const auto it = m_awake.find(formId); it != m_awake.end())
            it->second = Clock::now() + kReadsMenu;
    }
}

void NpcTalkService::UpdateAwake() noexcept
{
    const Speaks cWhoSays(WalkRules::kTalked);
    const auto cNow = Clock::now();
    for (auto it = m_awake.begin(); it != m_awake.end();)
    {
        const uint32_t cFormId = it->first;
        Actor* pActor = GetNpc(cFormId);
        const bool cIsHere = pActor && pActor->GetNiNode() && pActor->GetExtension() && !pActor->GetExtension()->IsRemote();
        const bool cHasOtherPlans = m_leading.count(cFormId) || m_plans.count(cFormId) || m_working.count(cFormId) || m_question.FormId == cFormId; // those walk the same way and end it themselves
        const bool cIsDone = !cIsHere || cHasOtherPlans || pActor->IsInCombat() || m_smoking.count(cFormId) || SharedCharacter::GetFollower(0) == cFormId || (cNow > it->second && !m_speakers.count(cFormId));
        if (!cIsDone)
        {
            Actor* pBy = Cast<Actor>(TESForm::GetById(m_wokenBy[cFormId]));
            KeepNextTo(pActor, pBy && pBy->GetNiNode() ? pBy : PlayerCharacter::Get(), 0.f, 120.f, 0.f, 0.f, 0.f, 0.f, 100000.f, 20.f); // said while they lay there it's lost
            ++it;
            continue;
        }
        if (cIsHere && !cHasOtherPlans)
        {
            LetGo(pActor);
            if (!pActor->IsInCombat() && !m_smoking.count(cFormId))
                NativeVoid("EvaluatePackage", pActor); // back to bed
        }
        it = m_awake.erase(it);
    }
}

// The game plays files: it knows where the NPC stands, how loud voices are and what walls do
std::chrono::milliseconds NpcTalkService::Speak(Actor* apActor, const std::string& acVoice) noexcept
{
    const auto cSamples = VoiceCodec::Decode(acVoice);
    if (cSamples.empty() || !(s_parts & NotifyNpcsAway::kVoices) || !apActor->GetNiNode())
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

    Actor::SoundHandle sound{};
    const float cPlayed = apActor->SpeakSound((cFolder / cName).string().c_str(), &sound);
    static_assert(sizeof(sound) == sizeof(Speaker::Sound));
    if (const auto it = m_speakers.find(apActor->formID); it != m_speakers.end())
        std::memcpy(it->second.Sound, &sound, sizeof(sound));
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

void NpcTalkService::TalksNow(Actor* apActor) noexcept
{
    const auto [it, isNew] = m_fights.try_emplace(apActor->formID);
    it->second.Talked = Clock::now();
    if (isNew)
        it->second.WasFighting = apActor->IsInCombat();
}

// In the middle of a word
void NpcTalkService::CutOff(Actor* apActor) noexcept
{
    const auto it = m_speakers.find(apActor->formID);
    if (it != m_speakers.end())
    {
        auto& speaker = it->second;
        const bool cIsHeard = Clock::now() < speaker.Until && m_mouths.count(apActor->formID);
        Actor::SoundHandle sound{};
        std::memcpy(&sound, speaker.Sound, sizeof(sound));
        if (cIsHeard) // after that the number may belong to another sound
        {
            spdlog::info("{:X}: sound {:X} ends early", apActor->formID, sound.Id);
            Actor::FadeSound(sound, 60);
        }
        m_speakers.erase(it);
    }
    HideSubtitle(apActor->formID);
    if (m_mouths.erase(apActor->formID) && apActor->GetNiNode())
        apActor->SetMouth(0.f, 0.f);
}

// The player who hits them says so. When it's somebody else, the game that has the NPC does.
void NpcTalkService::UpdateFights() noexcept
{
    const auto cNow = Clock::now();
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kFightTalk) || !m_transport.IsOnline() || !pMe || !pMe->parentCell || pMe->IsDead())
    {
        m_hits.clear();
        m_fights.clear();
        return;
    }
    for (auto it = m_fights.begin(); it != m_fights.end();)
    {
        const uint32_t cFormId = it->first;
        auto& fight = it->second;
        Actor* pActor = GetNpc(cFormId);
        if (!pActor || !pActor->GetNiNode())
        {
            // The dead don't finish their sentence
            if (Actor* pDead = Cast<Actor>(TESForm::GetById(cFormId)); pDead && pDead->baseForm && pDead->IsDead() && m_speakers.count(cFormId))
                CutOff(pDead);
            it = m_fights.erase(it);
            continue;
        }
        const bool cIsFighting = pActor->IsInCombat();
        const auto cSpeaker = m_speakers.find(cFormId);
        const bool cIsSpeaking = cSpeaker != m_speakers.end() && (cSpeaker->second.IsShowing || !cSpeaker->second.Lines.empty());
        if (cIsFighting)
            fight.Fought = cNow;
        else if (cNow - fight.Fought > 60s)
            fight.Count = 0;
        if (!cIsSpeaking && cNow - fight.Talked > 90s && cNow - fight.Fought > 60s)
        {
            it = m_fights.erase(it);
            continue;
        }
        const bool cIsMine = pActor->GetExtension() && !pActor->GetExtension()->IsRemote();
        const bool cIsHit = m_hits.count(cFormId) != 0;
        bool starts = cIsFighting && !fight.WasFighting && cIsMine;
        // The game picks whom they fight a moment after they begin. Without a name they would blame whoever they talked to
        if (starts && !cIsHit && !pActor->GetCombatTarget())
        {
            if (fight.Began == Clock::time_point{})
                fight.Began = cNow;
            starts = cNow - fight.Began >= 800ms;
        }
        fight.WasFighting = cIsFighting && (starts || !cIsMine || fight.WasFighting);
        if (!cIsFighting || fight.WasFighting)
            fight.Began = {};
        ++it;
        // Somebody who was just paid to stop still has the fight in them for a moment
        if (!cIsHit && (!starts || m_peace.count(cFormId) || m_listening.count(cFormId))) // nor is it a new fight while they hear somebody out
            continue;
        // The Dragonborn has his own way, and a fistfight between two NPCs its own words
        const bool cIsBrawling = std::any_of(m_brawls.begin(), m_brawls.end(), [&](const Brawl& acBrawl) { return acBrawl.Sides[0].FormId == cFormId || acBrawl.Sides[1].FormId == cFormId; });
        const bool cHasFists = std::any_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.FormId == cFormId; });
        if (IsKid(pActor) || !IsPerson(pActor) || cIsBrawling || cHasFists || BattleService::IsFighting(cFormId) || NameOf(pActor->baseForm) == "Dragonborn")
            continue;
        if (fight.Count >= kFightLines || cNow - fight.Said < (cIsHit ? kHitAgain : kFightAgain))
            continue;
        const Actor* pFoe = cIsFighting ? pActor->GetCombatTarget() : nullptr;
        const std::string cWhat = cIsHit ? "hit" : pFoe == pMe ? "you" : pFoe && pFoe->baseForm ? NameOf(pFoe->baseForm) : "";
        CutOff(pActor); // here at once, for the others the server says it
        fight.Said = fight.Fought = cNow;
        ++fight.Count;
        spdlog::info("{:X} is in a fight in the middle of a talk: {}", cFormId, cWhat);
        Tell(pActor, "fight:" + cWhat, true);
    }
    m_hits.clear();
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

// "body sit", "order wait", "plan": as the helper knows it in "did:" and "refused:"
static std::string DidWord(const std::string& acAction) noexcept
{
    return acAction.substr(0, acAction.find_first_of(" |:", acAction.rfind("body ", 0) == 0 || acAction.rfind("order ", 0) == 0 ? 6 : 0));
}

// Every game shows it, the one the NPC belongs to moves it, and only the player it's about pays for it
void NpcTalkService::Act(Actor* apActor, uint32_t aPlayerServerId, const std::string& acAction) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    Actor* pPlayer = Utils::GetByServerId<Actor>(aPlayerServerId);
    const bool cIsMe = pPlayer == pMe;
    const bool cIsMine = apActor->GetExtension() && !apActor->GetExtension()->IsRemote();
    spdlog::info("{:X} does: {}, {}, {}", apActor->formID, acAction, cIsMe ? "with this player" : "with another player", cIsMine ? "from here" : "from another game");
    if (IsKid(apActor))
        return;
    if (acAction == "trail 1" || acAction == "trail 0")
    {
        const bool cStarts = acAction == "trail 1" && pPlayer;
        if (const auto it = m_trailing.find(apActor->formID); it == m_trailing.end() && cStarts)
            m_trailing[apActor->formID] = {pPlayer->formID, Clock::now() + 60s};
        else if (it != m_trailing.end())
        {
            it->second.PlayerId = cStarts ? pPlayer->formID : 0;
            it->second.Until = cStarts ? Clock::now() + 60s : Clock::time_point{};
        }
        return;
    }

    if (acAction == "seat 1") // in a scene with others, nobody of them a player
        return Seat(apActor);
    if (acAction == "seat 0")
        return EndSeat(apActor);

    // Somebody who was told to sit gets up for the next thing they're told
    static constexpr const char* s_getsUp[] = {"follow", "come", "lead ", "body ", "order ", "plan ", "pickup ", "fetch ", "fight", "fists"};
    if (std::any_of(std::begin(s_getsUp), std::end(s_getsUp), [&](const char* acpWhat) { return acAction.rfind(acpWhat, 0) == 0; }) && acAction != "body sheathe" && acAction != "body draw" && acAction != "body sit")
        EndSeat(apActor);

    if (acAction.rfind("visit ", 0) == 0)
    {
        const std::string cName = acAction.substr(6);
        if (!cIsMine || !(s_parts & NotifyNpcsAway::kVisits) || apActor->IsInCombat() || m_working.count(apActor->formID) || m_plans.count(apActor->formID) || m_leading.count(apActor->formID) || SharedCharacter::GetFollower(0) == apActor->formID)
            return;
        for (Actor* pOther : PeopleAround(kLivesNear * 1.5f))
        {
            if (pOther == apActor || NameOf(pOther->baseForm) != cName)
                continue;
            EndShelter(apActor->formID, false);
            Work work{};
            work.TargetId = pOther->formID;
            work.IsVisit = work.IsSocial = true;
            work.Since = work.Moved = Clock::now();
            work.X = apActor->position.x;
            work.Y = apActor->position.y;
            m_working[apActor->formID] = work;
            spdlog::info("{:X} drops by {:X} {}", apActor->formID, pOther->formID, cName);
            return;
        }
        return;
    }

    if (acAction == "goods")
    {
        if (cIsMe)
            s_counter = {apActor->formID, Clock::now() + 1200ms, Clock::now() + 15s};
        return;
    }
    if (acAction == "fists")
    {
        FistsStart(apActor, pPlayer);
        return;
    }
    static constexpr const char* s_moves[] = {"follow", "stay", "come", "lead ", "body ", "order ", "plan ", "fists", "pickup ", "fetch "};
    if (cIsMe && std::any_of(std::begin(s_moves), std::end(s_moves), [&](const char* acpWhat) { return acAction.rfind(acpWhat, 0) == 0; }))
        m_did[apActor->formID] = {DidWord(acAction), apActor->position.x, apActor->position.y, Clock::now(), 0};
    if (acAction.rfind("tired ", 0) == 0)
    {
        if (!cIsMe || SharedCharacter::GetFollower(0) != apActor->formID)
            return;
        const std::string cHow = acAction.substr(6);
        const char* cpText = cHow == "grumble" ? "has kept you on your feet for a long time without a break. You're getting tired and grumble about it, one or two sentences, and keep going for now" :
                             cHow == "turn"    ? "has kept you running for so long that your legs are done. Speak up now: you are tired, and you think you're going to turn back and leave them to it. They may still talk you into going on" :
                                                 "gave you no good reason to go on. You've had enough, you turn around and go home now. Say so, short";
        if (cHow == "leave")
        {
            Part(apActor, cpText, true);
            return;
        }
        static_cast<void>(Tell(apActor, cpText, true));
        return;
    }
    if (acAction.rfind("part ", 0) == 0)
    {
        const bool cGoes = acAction.rfind("part goes ", 0) == 0;
        if (cIsMe && SharedCharacter::GetFollower(0) == apActor->formID && acAction.size() > 10)
            Part(apActor, acAction.substr(10), cGoes);
        return;
    }
    if (acAction.rfind("body ", 0) == 0)
    {
        BodyStart(apActor, pPlayer, acAction.substr(5));
        return;
    }
    if (acAction == "brawl") // the other one stands where the player would
    {
        BrawlStart(apActor, pPlayer);
        return;
    }

    if (int likes = 0; std::sscanf(acAction.c_str(), "feels %d", &likes) == 1)
    {
        m_townFeels[{apActor->formID, aPlayerServerId}] = likes;
        return;
    }
    if (const bool cIsTheirs = acAction.rfind("smoke theirs ", 0) == 0; cIsTheirs || acAction.rfind("smoke own ", 0) == 0)
    {
        const auto* pKind = KindNamed(acAction.substr(cIsTheirs ? 13 : 10));
        if (pKind && cIsTheirs && cIsMe && !m_smoking.count(apActor->formID)) // still busy with the last one
            UseUp(*pKind, true);
        const bool cIsNew = !m_smoking.count(apActor->formID);
        if (pKind)
            StartSmoking(apActor, pKind->cpName);
        if (const auto it = m_smoking.find(apActor->formID); cIsNew && it != m_smoking.end() && pPlayer)
            it->second.SharedWith = pPlayer->formID;
        if (pKind && cIsNew && cIsMe && m_smoking.count(apActor->formID))
            SmokeAlong(pKind);
    }
    else if (acAction.rfind("puff ", 0) == 0) // they want the one in the player's mouth
    {
        const Lit cLit = cIsMe ? JointOf(pMe) : Lit{};
        if (cLit.IsWorn && !m_along.pKind && !m_smoking.count(apActor->formID) && Distance(apActor, pMe) < kReach)
            SendJoint(pMe, apActor, cLit.FormId);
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
    else if (uint32_t loot = 0, many = 0, coins = 0; std::sscanf(acAction.c_str(), "loot %x %u %u", &loot, &many, &coins) == 3)
    {
        Inventory::Entry thing{};
        if (cIsMe && loot && many && m_world.GetModSystem().GetServerModId(loot, thing.BaseId))
        {
            thing.Count = static_cast<int32_t>(many);
            PlayerCharacter::Get()->AddOrRemoveItem(thing);
        }
        if (cIsMe)
            GetPaid(coins);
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
        if (const auto cHeld = m_bodyWays.find(apActor->formID); cFollows && cHeld != m_bodyWays.end() && (cHeld->second.Holds || !cHeld->second.Follows))
            BodyEnd(apActor->formID); // told to stand or wait before that, or it holds them for two more minutes
        if (cFollows && m_parting.FormId == apActor->formID)
            m_parting = {}; // they come along after all
        if (cFollows && cNow != 0 && cNow != apActor->formID)
            return Refused(apActor, pPlayer, acAction, "somebody else is travelling with them already");
        if (cFollows ? cNow != 0 : cNow != apActor->formID)
            return;
        if (cFollows)
            SetCompanion(apActor, true);
        else
            Part(apActor, {}, true, true); // the words are on their way
        m_outing = {};
        if (acAction == "come")
        {
            m_outing.FormId = apActor->formID;
            m_outing.Since = Clock::now();
            m_outing.FromX = apActor->position.x;
            m_outing.FromY = apActor->position.y;
        }
    }
    else if (float x = 0.f, y = 0.f, z = 0.f; std::sscanf(acAction.c_str(), "lead @%f,%f,%f", &x, &y, &z) == 3)
    {
        NiPoint3 to = apActor->position;
        to.x = x, to.y = y, to.z = z;
        LeadTo(apActor, pPlayer, 0, to);
    }
    else if (uint32_t place = 0; std::sscanf(acAction.c_str(), "lead %x", &place) == 1)
        Lead(apActor, pPlayer, place);
    else if (uint32_t workplace = 0; std::sscanf(acAction.c_str(), "work %x", &workplace) == 1)
    {
        // Only the game that has them, the others see it. Someone who sits or works already stays there.
        if (cIsMine && workplace && !m_working.count(apActor->formID) && !apActor->IsInCombat() && Native<int32_t>("GetSitState", 0, apActor) == 0)
        {
            const auto cNow = Clock::now();
            m_working[apActor->formID] = {workplace, false, false, false, cNow, cNow, {}, apActor->position.x, apActor->position.y};
        }
    }
    else if (uint32_t made = 0, pieces = 0; std::sscanf(acAction.c_str(), "got %x %u", &made, &pieces) == 2)
    {
        Inventory::Entry thing{};
        if (cIsMine && m_world.GetModSystem().GetServerModId(made, thing.BaseId))
        {
            thing.Count = static_cast<int32_t>(pieces);
            apActor->AddOrRemoveItem(thing);
        }
    }
    else if (uint32_t seconds = 0; std::sscanf(acAction.c_str(), "listen %u", &seconds) == 1)
        ParleyStart(apActor, pPlayer, seconds);
    else if (acAction == "goon")
        ParleyEnd(apActor, pPlayer, false);
    else if (uint32_t bribe = 0; std::sscanf(acAction.c_str(), "truce %u", &bribe) == 1)
        MakePeace(apActor, pPlayer, bribe, false);
    else if (uint32_t reward = 0; std::sscanf(acAction.c_str(), "side %u", &reward) == 1)
        MakePeace(apActor, pPlayer, reward, true);
    else if (acAction == "fight" && pPlayer && !pPlayer->IsDead())
    {
        m_peace.erase(apActor->formID);
        if (const auto it = m_hidden.find(apActor->formID); it != m_hidden.end() && it->second.IsVisit)
        {
            if (cIsMine)
                LeaveSpot(apActor, it->second);
            it->second.FightsUntil = Clock::now() + 60s;
        }
        m_world.ctx().at<OwnCrimesService>().OnProvoked(apActor->formID, pPlayer->formID); // so that player's own game gets them
        if (cIsMine)
        {
            auto& values = apActor->actorValueOwner;
            if (SharedCharacter::GetFollower(0) != apActor->formID) // a follower's courage is seen to elsewhere
            {
                const auto cStirred = m_stirred.try_emplace(apActor->formID, Stirred{values.GetBaseValue(kConfidence)}).first;
                cStirred->second.Until = Clock::now() + 60s;
                values.SetBaseValue(kConfidence, 4.f); // less than that and they run from anybody stronger
            }
            apActor->StartCombat(pPlayer);
        }
    }
    else if (acAction == "question")
    {
        if (cIsMe && !m_question.FormId && !pMe->IsDead())
        {
            m_question = {};
            m_question.FormId = apActor->formID;
            m_question.Since = m_question.SeenAt = Clock::now();
        }
    }
    else if (acAction == "irons")
    {
        if (cIsMe && !pMe->IsDead() && !ShackleService::IsBound(0x14))
        {
            if (m_question.FormId != apActor->formID)
                EndQuestion();
            m_question.FormId = apActor->formID;
            m_question.IsIrons = true;
            m_question.IsAsking = m_question.IsChasing = m_question.IsArrest = false;
            m_question.Since = m_question.SeenAt = Clock::now();
            m_question.NextTry = m_question.Since + kAfterTheWord; // they hear it first
            FreeFromSpot(apActor, kBinds);
            spdlog::info("{:X} arrests this player and is going to bind their hands", apActor->formID);
        }
    }
    else if (acAction.rfind("steel ", 0) == 0)
    {
        if (cIsMe)
            OnSteel(apActor, acAction.substr(6));
    }
    else if (acAction == "clear" && cIsMe)
        EndQuestion();
    else if (uint32_t hush = 0; std::sscanf(acAction.c_str(), "hush %u", &hush) == 1)
    {
        if (!cIsMe || m_question.FormId != apActor->formID) // two answers in a row: nobody pays twice
            return;
        PayGold(hush);
        EndQuestion();
    }
    else if (acAction == "calloff")
        CallOff(apActor, pPlayer);
    else if (uint32_t fee = 0; std::sscanf(acAction.c_str(), "hire %u", &fee) == 1)
    {
        if (cIsMe)
            spdlog::info("{:X} is hired for {} gold, {} paid", apActor->formID, fee, PayGold(fee));
    }
    else if (uint32_t back = 0; std::sscanf(acAction.c_str(), "refund %u", &back) == 1)
    {
        if (cIsMe)
            GetPaid(back);
    }
    else if (RefusalAct(apActor, cIsMe, acAction) || DebtAct(apActor, cIsMe, acAction))
    {
    }
    else if (ItemAct(apActor, pPlayer, cIsMe, acAction))
    {
    }
    else if (uint32_t whom = 0; std::sscanf(acAction.c_str(), "where %x", &whom) == 1)
    {
        // The game keeps track of people with a name, also of those who are far away
        if (!cIsMe)
            return;
        Actor* pWhom = Cast<Actor>(TESForm::GetById(whom));
        const char* cpState = !pWhom || pWhom->IsDisabled() || pWhom->IsDeleted() ? "gone" : pWhom->IsDead() ? "dead" : pWhom->IsInCombat() ? "fights" : IsAsleep(pWhom) ? "sleeps" : Native<int32_t>("GetSitState", 0, pWhom) != 0 ? "sits" : "up";
        const std::string cPlace = pWhom ? PlaceOf(pWhom) : std::string();
        const bool cIsClose = pWhom && pWhom->GetNiNode() && Distance(pWhom, pMe) < kNearby * 3.f;
        // Under the same sky: how far to the east and north of the player, so that the helper can tell the way
        const bool cIsSameLand = pWhom && IsOutside(pWhom) && IsOutside(pMe) && pWhom->parentCell->worldspace == pMe->parentCell->worldspace;
        const std::string cWay = cIsSameLand ? fmt::format("|{:.0f},{:.0f}", pWhom->position.x - pMe->position.x, pWhom->position.y - pMe->position.y) : std::string();
        Report(apActor->formID, fmt::format("where:{:X}|{}|{}|{}{}", whom, cpState, cIsClose ? "close" : "far", cPlace, cWay));
        m_reports.back().Tries = 1;
    }
    else if (acAction.rfind("order ", 0) == 0)
    {
        if (cIsMe)
            Order(apActor, acAction.substr(6));
    }
    else if (acAction.rfind("plan ", 0) == 0)
        StartPlan(apActor, pPlayer, acAction);
    else if (acAction.rfind("takes ", 0) == 0 && cIsMe)
        FineForCaptive(apActor, std::atoi(acAction.c_str() + 6));
    else if (acAction.rfind("law ", 0) == 0)
    {
        auto* pFaction = Native<TESFaction*>("GetCrimeFaction", nullptr, apActor);
        const std::string cWay = acAction.substr(4);
        if (cWay == "led" || cWay == "in")
        {
            if (cWay == "in")
                m_ledOff = {};
            else if (cIsMe && pFaction)
            {
                if (m_question.FormId == apActor->formID)
                    EndQuestion();
                m_ledOff = {pFaction->formID, Bounty(pFaction), Clock::now(), false};
                for (const char* cpName : {"SetCrimeGold", "SetCrimeGoldViolent"})
                {
                    const PapyrusFunction<void, TESFaction, int32_t> cSet(FindNative({"Faction"}, cpName));
                    cSet(pFaction, 0);
                }
            }
            spdlog::info("{:X} and the way to jail: {}, bounty {}", apActor->formID, cWay, m_ledOff.Gold);
            return;
        }
        if (cWay == "cell" && cIsMe && m_ledOff.FactionId)
            BountyBack();
        if (cWay == "jail" && cIsMe && GiveUpTo(apActor->formID))
            return;
        if (cWay == "fight")
        {
            if (cIsMe)
                NativeVoid("SetPlayerResistingArrest", apActor);
            m_peace.erase(apActor->formID);
            m_world.ctx().at<OwnCrimesService>().OnProvoked(apActor->formID, pPlayer->formID); // as with "fight"
            if (cIsMine)
                apActor->StartCombat(pPlayer);
        }
        else if (const void* pEnds = cIsMe && pFaction ? FindNative({"Faction"}, cWay == "pay" ? "PlayerPayCrimeGold" : "SendPlayerToJail") : nullptr)
        {
            if (m_question.FormId == apActor->formID)
                EndQuestion();
            const PapyrusFunction<void, TESFaction, bool, bool> cEnds(pEnds);
            cEnds(pFaction, true, cWay != "pay"); // what was stolen is taken away, and to jail or not
        }
        spdlog::info("{:X} and the law: {}, this player {}", apActor->formID, cWay, cIsMe);
    }
    else if (acAction.rfind("arrest", 0) == 0 && cIsMe)
    {
        uint32_t fine = 40;
        static_cast<void>(std::sscanf(acAction.c_str(), "arrest %u", &fine));
        if (m_question.FormId == apActor->formID && !m_question.IsChasing)
            EndQuestion();
        auto* pFaction = Native<TESFaction*>("GetCrimeFaction", nullptr, apActor);
        const void* pFine = FindNative({"Faction"}, "ModCrimeGold");
        const PapyrusFunction<void, TESFaction, int32_t, bool> cFine(pFine);
        if (pFaction && pFine) // the guards take it from there
            cFine(pFaction, static_cast<int32_t>(fine), false);
    }
}

static bool BrawlIsMine(Actor* apActor) noexcept
{
    return apActor && apActor->GetExtension() && !apActor->GetExtension()->IsRemote();
}

void NpcTalkService::MakePeace(Actor* apActor, Actor* apPlayer, uint32_t aGold, bool aIsAlly) noexcept
{
    if (!apPlayer || apPlayer->IsDead())
        return;
    const auto cNow = Clock::now();
    const auto it = m_peace.find(apActor->formID);
    const bool cIsNew = it == m_peace.end() || it->second.PlayerId != apPlayer->formID;
    if (!cIsNew && (it->second.IsAlly || !aIsAlly)) // two answers in a row: nobody pays twice
        return;
    const bool cIsGuard = Native<bool>("IsGuard", false, apActor);
    m_peace[apActor->formID] = {apPlayer->formID, aIsAlly, cNow, cNow + (aIsAlly ? kFightsAlong : cIsGuard ? kPeace : kPeaceOfOthers), {}, apActor->GetActorValue(ActorValueInfo::kHealth)};
    ParleyEnd(apActor, apPlayer, true);
    apActor->StopCombat();
    m_world.ctx().at<OwnCrimesService>().OnPeace(apActor->formID);
    if (apPlayer != PlayerCharacter::Get())
        return;

    const int32_t cPaid = PayGold(aGold);
    // Otherwise the same guard comes right back to arrest them. Other guards who are fighting already go on.
    const int32_t cBounty = cIsGuard ? ForgetBounty(apActor) : 0;
    spdlog::info("{:X} makes peace, helps {}, {} gold paid of {}, bounty was {}", apActor->formID, aIsAlly, cPaid, aGold, cBounty);
    if (aIsAlly && !SharedCharacter::GetFollower(0)) // with someone else along they only help in this fight
    {
        SetCompanion(apActor, true);
        m_outing = {};
    }
}

// The same one always decides the same way, about two in three do what the one who talked did
static bool FollowsSuit(const Actor* apActor) noexcept
{
    return (apActor->formID * 2654435761u >> 8) % 100 < 65;
}

static bool IsAfter(Actor* apActor, const Actor* apPlayer) noexcept
{
    return apActor->IsInCombat() && apActor->GetCombatTarget() == apPlayer;
}

// A blow that went astray while others attacked this player: nobody remembers it, and it costs nothing. aOwed: what they owed before
void NpcTalkService::ForgiveStray(Actor* apActor, int32_t aOwed, bool aGrumbles) noexcept
{
    if (m_question.FormId == apActor->formID && m_question.IsIrons) // they're busy with an arrest
        return;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    m_hurt.erase(apActor->formID);
    m_hits.erase(apActor->formID);
    m_struck.erase(apActor->formID);
    TESFaction* const pLaw = CrimeFactionOf(apActor);
    if (pLaw && Bounty(pLaw) > aOwed)
    {
        ForgetBounty(apActor);
        if (const void* pSet = aOwed > 0 ? FindNative({"Faction"}, "SetCrimeGold") : nullptr)
        {
            const PapyrusFunction<void, TESFaction, int32_t> cSet(pSet);
            cSet(pLaw, aOwed);
        }
    }
    const auto cCalm = [&](Actor* apOne) {
        m_world.ctx().at<OwnCrimesService>().OnPeace(apOne->formID);
        m_peace.try_emplace(apOne->formID, Peace{pMe->formID, false, cNow, cNow + 20s, {}, apOne->GetActorValue(ActorValueInfo::kHealth)});
        if (!IsAfter(apOne, pMe))
            return;
        apOne->StopCombat();
        NativeVoid("StopCombatAlarm", apOne);
        spdlog::info("{:X} lets it go, the blow wasn't meant for them", apOne->formID);
    };
    cCalm(apActor);
    if (aGrumbles && IsPerson(apActor))
        static_cast<void>(Tell(apActor, "just kicked or bumped into you, and it looked like an accident. You're annoyed, you let it go this once and tell them to watch it", true));
    if (aOwed > 0) // the others may come for something else
        return;
    ForEachNear([&](Actor* apOther) {
        const auto* pExtension = apOther->GetExtension();
        if (apOther == apActor || !pExtension || pExtension->IsPlayer() || apOther->IsDead() || !IsAfter(apOther, pMe) || Distance(apOther, apActor) > 3000.f)
            return;
        if (pLaw && CrimeFactionOf(apOther) == pLaw)
            cCalm(apOther);
    });
}

bool NpcTalkService::IsFistfight(uint32_t aFormId) const noexcept
{
    return std::any_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.FormId == aFormId; });
}

void NpcTalkService::ParleyStart(Actor* apActor, Actor* apPlayer, uint32_t aSeconds) noexcept
{
    if (!(s_moreParts & NotifyNpcsAway::kParley) || !apPlayer || apPlayer->IsDead() || apActor->IsDead() || m_peace.count(apActor->formID))
        return;
    const auto cUntil = Clock::now() + std::chrono::seconds(std::min(aSeconds, 30u));
    const auto cHold = [&](Actor* apOne) { m_listening[apOne->formID] = {apPlayer->formID, apActor->formID, cUntil, apOne->GetActorValue(ActorValueInfo::kHealth)}; };
    // Longer, when they're listening already
    for (auto& [formId, listening] : m_listening)
    {
        if (listening.Speaker == apActor->formID && listening.PlayerId == apPlayer->formID)
            listening.Until = cUntil;
    }
    cHold(apActor);
    ForEachNear(
        [&](Actor* apOther)
        {
            const auto* pExtension = apOther->GetExtension();
            if (apOther == apActor || !pExtension || pExtension->IsPlayer() || m_listening.count(apOther->formID) || m_peace.count(apOther->formID) || IsKid(apOther) || !IsAfter(apOther, apPlayer) || Distance(apOther, apActor) > kFightsBeside)
                return;
            if (Native<bool>("IsGuard", false, apOther) || CanParley(apOther))
                cHold(apOther);
        });
    m_nextListening = {};
    spdlog::info("{:X} hears {:X} out for {} s, {} of them wait", apActor->formID, apPlayer->formID, aSeconds, m_listening.size());
}

// Peace: the others leave it as well, or they don't. No peace: all of them go on.
void NpcTalkService::ParleyEnd(Actor* apActor, Actor* apPlayer, bool aIsPeace) noexcept
{
    if (!apPlayer)
        return;
    const auto cNow = Clock::now();
    const bool cHasOwnWord = m_listening.count(apActor->formID) && m_listening[apActor->formID].Speaker == apActor->formID;
    m_listening.erase(apActor->formID);
    if (!aIsPeace && BrawlIsMine(apActor) && !apActor->IsDead() && !apPlayer->IsDead())
        apActor->StartCombat(apPlayer);
    if (!cHasOwnWord)
        return;
    for (auto it = m_listening.begin(); it != m_listening.end();)
    {
        if (it->second.Speaker != apActor->formID || it->second.PlayerId != apPlayer->formID)
        {
            ++it;
            continue;
        }
        Actor* pOther = GetNpc(it->first);
        const bool cIsHere = pOther && pOther->GetNiNode() && !pOther->IsDead();
        if (cIsHere && aIsPeace && (FollowsSuit(pOther) || (Native<bool>("IsGuard", false, pOther) && Native<bool>("IsGuard", false, apActor))))
        {
            m_peace[pOther->formID] = {apPlayer->formID, false, cNow, cNow + kPeaceOfOthers, {}, pOther->GetActorValue(ActorValueInfo::kHealth)};
            pOther->StopCombat();
            m_world.ctx().at<OwnCrimesService>().OnPeace(pOther->formID);
            spdlog::info("{:X} leaves it as well", pOther->formID);
        }
        else if (cIsHere)
        {
            if (BrawlIsMine(pOther) && !apPlayer->IsDead())
                pOther->StartCombat(apPlayer);
            spdlog::info("{:X} goes on", pOther->formID);
        }
        it = m_listening.erase(it);
    }
}

void NpcTalkService::ParleyUpdate() noexcept
{
    const auto cNow = Clock::now();
    if (m_listening.empty() || cNow < m_nextListening)
        return;
    m_nextListening = cNow + 200ms;
    uint32_t over = 0;
    for (auto it = m_listening.begin(); it != m_listening.end();)
    {
        Actor* pActor = GetNpc(it->first);
        Actor* pPlayer = Cast<Actor>(TESForm::GetById(it->second.PlayerId));
        if (!pActor || !pActor->GetNiNode() || pActor->IsDead() || !pPlayer || pPlayer->IsDead())
        {
            // The one who talked is gone: nobody waits any longer
            if (it->second.Speaker == it->first)
                over = it->first;
            it = m_listening.erase(it);
            continue;
        }
        const float cHealth = pActor->GetActorValue(ActorValueInfo::kHealth);
        const bool cIsHurt = cHealth < it->second.Health - 3.f; // struck while they were listening
        it->second.Health = cHealth;
        if (cIsHurt || cNow > it->second.Until)
            over = it->second.Speaker;
        else if (IsAfter(pActor, pPlayer))
        {
            pActor->StopCombat();
            NativeVoid("StopCombatAlarm", pActor);
        }
        ++it;
    }
    if (!over)
        return;
    spdlog::info("{:X} doesn't listen any longer", over);
    for (auto it = m_listening.begin(); it != m_listening.end();)
    {
        if (it->second.Speaker != over)
        {
            ++it;
            continue;
        }
        Actor* pActor = GetNpc(it->first);
        Actor* pPlayer = Cast<Actor>(TESForm::GetById(it->second.PlayerId));
        if (pActor && pPlayer && !pPlayer->IsDead() && !pActor->IsDead() && pActor->GetNiNode() && BrawlIsMine(pActor))
            pActor->StartCombat(pPlayer);
        it = m_listening.erase(it);
    }
}

void NpcTalkService::UpdatePeace() noexcept
{
    const auto cNow = Clock::now();
    if (m_peace.empty() || cNow < m_nextPeace)
        return;
    m_nextPeace = cNow + 250ms;
    for (auto it = m_peace.begin(); it != m_peace.end();)
    {
        auto& peace = it->second;
        Actor* pActor = GetNpc(it->first);
        Actor* pPlayer = Cast<Actor>(TESForm::GetById(peace.PlayerId));
        if (!pActor || !pActor->GetNiNode() || !pPlayer || pPlayer->IsDead() || cNow > peace.Until)
        {
            spdlog::info("{:X}: the peace is over", it->first);
            it = m_peace.erase(it);
            continue;
        }
        const float cHealth = pActor->GetActorValue(ActorValueInfo::kHealth);
        if (cHealth < peace.Health - 3.f)
            peace.HurtAt = cNow;
        peace.Health = cHealth;

        Actor* pTarget = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if (pTarget == pPlayer)
        {
            // Hit again by the one who paid them
            if (!peace.IsAlly && cNow - peace.Since > kLastBlows && peace.HurtAt > peace.Since + kLastBlows && cNow - peace.HurtAt < 3s)
            {
                spdlog::info("{:X}: the peace is broken", it->first);
                it = m_peace.erase(it);
                continue;
            }
            pActor->StopCombat();
            pTarget = nullptr;
        }
        const auto* pExtension = pActor->GetExtension();
        if (peace.IsAlly && !pTarget && pExtension && !pExtension->IsRemote())
        {
            Actor* pEnemy = nullptr;
            float best = kHelpsWithin;
            ForEachNear(
                [&](Actor* apOther)
                {
                    const float cDistance = Distance(apOther, pActor);
                    if (apOther == pActor || cDistance >= best || m_peace.count(apOther->formID) || !apOther->IsInCombat() || apOther->GetCombatTarget() != pPlayer || IsKid(apOther))
                        return;
                    auto* pOther = apOther->GetExtension();
                    if (!pOther || pOther->IsPlayer())
                        return;
                    pEnemy = apOther;
                    best = cDistance;
                });
            if (pEnemy)
            {
                spdlog::info("{:X} helps against {:X}", it->first, pEnemy->formID);
                pActor->StartCombat(pEnemy);
            }
        }
        ++it;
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
    Smoke smoke{pKind, cStart, cStart + kSmokesFor, apActor->position.x, apActor->position.y};
    smoke.JointId = ForMouth(pKind);
    if (!apActor->GetExtension()->IsRemote())
    {
        if (const Lit cLit = JointOf(apActor); cLit.FormId) // one at a time
            TakeOutOfMouth(apActor, true);
        m_joints.erase(apActor->formID);
    }
    m_smoking[apActor->formID] = smoke;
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
            const bool cIsPlaying = (s_parts & NotifyNpcsAway::kSmokeAgain) && Native<bool>("GetAnimationVariableBool", false, pActor, &variable);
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
            KeepJoint(it->first, smoke);
            it = m_smoking.erase(it);
            continue;
        }
        // An animation started on somebody who was thrown down keeps them there
        if (pActor->actorState.IsKnockedDown())
        {
            if (smoke.HasLit)
            {
                spdlog::info("{:X} fell while smoking, goes on after getting up", it->first);
                ModEffectService::PlayHere(TESForm::GetById(FromSmokeMod(kExhaleEffect)), pActor, false);
            }
            smoke.Started = cNow + kGetsUp;
            smoke.HasLit = smoke.IsExhaling = smoke.IsPlaying = false;
            ++it;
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
            smoke.IsExhaling = smoke.HasPuffed = true;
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
                Part(pActor, "walked around with you and there was no quiet place to be found. You give up on it and go back to your own things now, so say that and goodbye, short", true);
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
            Part(pActor, m_outing.HasSmoked ? "had a smoke with you. You go back to your own things now, so say goodbye, short, in the mood you're in" : "stood around with you and nobody lit anything. You go back to your own things now, so say that and goodbye, short", true);
        m_outing = {};
    }
}

void NpcTalkService::OnNpcsAway(const NotifyNpcsAway& acMessage) noexcept
{
    if (s_parts != acMessage.Parts)
        spdlog::info("Talking NPCs: parts {}", acMessage.Parts);
    s_parts = acMessage.Parts;
    s_moreParts = acMessage.MoreParts;
    if (acMessage.TalkDistance)
        s_talkDistance = static_cast<float>(acMessage.TalkDistance) * kMeter;
    for (const auto& npc : acMessage.Npcs)
    {
        const uint32_t cFormId = m_world.GetModSystem().GetGameId(npc.Id);
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (!pActor || !pActor->baseForm)
        {
            spdlog::warn("Someone who left or came back isn't in this game: {:X}", npc.Id.BaseId);
            continue;
        }
        spdlog::info("{:X} {} is {}, disabled {}, dead {}", cFormId, NameOf(pActor->baseForm), npc.IsAway ? "away" : "back", pActor->IsDisabled(), pActor->IsDead());
        if (npc.IsAway && SharedCharacter::GetFollower(0) == cFormId)
            SetCompanion(pActor, false);
        const auto cBefore = m_hidden.find(cFormId);
        const bool cIsPlaced = cBefore != m_hidden.end() && cBefore->second.IsPlaced, cIsHeld = cBefore != m_hidden.end() && cBefore->second.IsHeld;
        if (npc.IsAway && !cIsPlaced && !pActor->IsDisabled() && pActor->GetNiNode())
            NativeVoid<float, bool>("SetAlpha", pActor, 0.f, true);
        // Somebody takes them along: they stay where they are, but nothing holds them there
        if (!npc.IsAway && !npc.IsVisit && cIsPlaced)
            LeaveSpot(pActor, cBefore->second);
        Hidden hidden{npc.IsAway, Clock::now() + (npc.IsAway && !cIsPlaced ? 2500ms : 0ms)};
        if (npc.IsVisit)
        {
            const auto& modSystem = m_world.GetModSystem();
            hidden.IsVisit = true;
            hidden.CellId = npc.Cell ? modSystem.GetGameId(npc.Cell) : 0;
            hidden.WorldId = npc.World ? modSystem.GetGameId(npc.World) : 0;
            hidden.Position.x = npc.Position.x;
            hidden.Position.y = npc.Position.y;
            hidden.Position.z = npc.Position.z;
            hidden.Turn = glm::radians(static_cast<float>(npc.Turn));
            hidden.IsPlaced = cIsPlaced;
            hidden.IsHeld = cIsHeld;
            hidden.IsStill = cBefore != m_hidden.end() && cBefore->second.IsStill;
            if (cBefore != m_hidden.end() && cBefore->second.Lies)
            {
                const auto& before = cBefore->second;
                hidden.Lies = true;
                hidden.BedId = before.BedId;
                hidden.HasLooked = std::hypot(before.Position.x - hidden.Position.x, before.Position.y - hidden.Position.y) < 1.f && before.CellId == hidden.CellId;
            }
        }
        m_hidden[cFormId] = hidden;
    }
}

// An innkeeper who comes along runs away from the first wolf otherwise
void NpcTalkService::UpdateFollower() noexcept
{
    // Guards who left their post, until it wears off. Not in the middle of a fight.
    const auto cNow = Clock::now();
    const uint32_t cCompanion = SharedCharacter::GetFollower(0);
    if (cCompanion != m_guard)
    {
        Actor* pCompanion = cCompanion ? GetNpc(cCompanion) : nullptr;
        m_guard = cCompanion;
        m_guardUntil = pCompanion && Native<bool>("IsGuard", false, pCompanion) ? cNow + kLeavesPost : Clock::time_point{};
    }
    if (m_guard && m_guardUntil != Clock::time_point{} && cNow > m_guardUntil && s_parts & NotifyNpcsAway::kGuardsGoBack && !(s_moreParts & NotifyNpcsAway::kLeavesWithWords) && !m_outing.FormId)
    {
        Actor* pGuard = GetNpc(m_guard);
        PlayerCharacter* pMe = PlayerCharacter::Get();
        if (pMe && pMe->parentCell && !pMe->IsInCombat() && !(pGuard && pGuard->IsInCombat()))
        {
            spdlog::info("{:X} goes back to their post", m_guard);
            if (pGuard && pGuard->GetNiNode())
                Tell(pGuard, "has been out with you for a while. Your head is clear again and you go back to your post now, so say goodbye", true);
            if (Actor* pActor = Cast<Actor>(TESForm::GetById(m_guard)))
                SetCompanion(pActor, false);
            m_guardUntil = {};
        }
    }
    const uint32_t cFollower = (s_parts & NotifyNpcsAway::kBraveFollowers) && !m_outing.FormId ? SharedCharacter::GetFollower(0) : 0;
    if (cFollower == m_brave)
        return;
    if (Actor* pBefore = m_brave ? Cast<Actor>(TESForm::GetById(m_brave)) : nullptr)
    {
        pBefore->actorValueOwner.SetBaseValue(kConfidence, m_confidence);
        pBefore->actorValueOwner.SetBaseValue(kAssistance, m_assistance);
    }
    m_brave = 0;
    if (Actor* pNow = cFollower ? GetNpc(cFollower) : nullptr)
    {
        m_brave = cFollower;
        m_confidence = pNow->actorValueOwner.GetBaseValue(kConfidence);
        m_assistance = pNow->actorValueOwner.GetBaseValue(kAssistance);
        spdlog::info("{:X} follows, confidence {}, helps {}", cFollower, m_confidence, m_assistance);
        pNow->actorValueOwner.SetBaseValue(kConfidence, std::max(3.f, m_confidence)); // brave
        pNow->actorValueOwner.SetBaseValue(kAssistance, 2.f);                         // friends and allies
    }
}

void NpcTalkService::EndsWaiting(Actor* apActor) noexcept
{
    if (apActor->GetExtension() && !apActor->GetExtension()->IsRemote() && apActor->actorValueOwner.GetValue(ActorValueInfo::kWaitingForPlayer) > 0.f)
        apActor->actorValueOwner.SetBaseValue(ActorValueInfo::kWaitingForPlayer, 0.f);
}

void NpcTalkService::Lead(Actor* apActor, Actor* apPlayer, uint32_t aPlaceId) noexcept
{
    if (const auto* pPlace = Cast<TESObjectREFR>(TESForm::GetById(aPlaceId)))
        LeadTo(apActor, apPlayer, aPlaceId, pPlace->position);
}

void NpcTalkService::LeadTo(Actor* apActor, Actor* apPlayer, uint32_t aPlaceId, const NiPoint3& acTo) noexcept
{
    if (!apPlayer)
        return;
    if (apActor->IsInCombat())
        return Refused(apActor, apPlayer, "lead", "you are in the middle of a fight");
    // One boss at a time: whoever is under orders leads nobody about, but for the player's own man
    if (IsUnderOrders(apActor) && !World::Get().ctx().at<BattleService>().IsManOf(apActor->formID, apPlayer))
        return Refused(apActor, apPlayer, "lead", "you are under orders and may not leave for that");
    const auto cNow = Clock::now();
    const float cFar = std::hypot(acTo.x - apActor->position.x, acTo.y - apActor->position.y);
    spdlog::info("{:X} leads the way to {:X} at {:.0f} {:.0f}, {:.0f} away", apActor->formID, aPlaceId, acTo.x, acTo.y, cFar);
    if (apActor->GetExtension() && !apActor->GetExtension()->IsRemote())
        StandUp(apActor);
    EndsWaiting(apActor);
    m_plans.erase(apActor->formID);
    // A far place takes as long as it takes: roads are longer than the straight line, and the player stops on the way
    m_leading[apActor->formID] = {apPlayer->formID, aPlaceId, apPlayer == PlayerCharacter::Get(), aPlaceId && aPlaceId == m_quietPlace, false, cNow, cNow, apActor->position.x, apActor->position.y,
                                  false, false, 0, acTo.x, acTo.y, acTo.z, std::chrono::seconds(300 + static_cast<int>(cFar / 60.f))};
}

// One behind the other they'd push each other over, so everybody has a place of their own. Whoever has the captive in their game
// steers them; through a door only the player they belong to can take them.
void NpcTalkService::UpdateTrail() noexcept
{
    const Speaks cWhoSays(WalkRules::kCaptive);
    constexpr float kBehind = 130.f, kApart = 90.f, kLost = 3500.f;
    const auto cNow = Clock::now();
    if (m_trailing.empty() || cNow < m_nextTrail)
        return;
    m_nextTrail = cNow + s_walkEvery;
    int place = 0;
    for (auto it = m_trailing.begin(); it != m_trailing.end();)
    {
        auto& trail = it->second;
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        Actor* pPlayer = trail.PlayerId ? Cast<Actor>(TESForm::GetById(trail.PlayerId)) : nullptr;
        const bool cIsMine = pActor && !pActor->IsDeleted() && pActor->GetExtension() && !pActor->GetExtension()->IsRemote();
        if (!cIsMine || pActor->IsDead() || cNow > trail.Until)
        {
            if (std::exchange(trail.IsSteered, false) && cIsMine)
            {
                LetGo(pActor);
                if (pActor->GetNiNode() && !pActor->IsDead())
                    NativeVoid("EvaluatePackage", pActor);
            }
            if (!pActor || pActor->IsDead() || cNow > trail.Until)
                it = m_trailing.erase(it);
            else
                ++it;
            continue;
        }
        const int cPlace = place++;
        const uint32_t cId = it->first;
        ++it;
        if (!pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || pActor->IsInCombat())
            continue;
        const float cX = static_cast<float>(cPlace % 2 ? kApart : -kApart) * (cPlace ? 1.f : 0.f), cY = -kBehind - kApart * static_cast<float>(cPlace / 2);
        const bool cIsOutside = IsOutside(pActor) && IsOutside(pPlayer);
        if (pActor->GetNiNode() && (cIsOutside || pActor->parentCell == pPlayer->parentCell) && Distance(pActor, pPlayer) < kLost)
        {
            trail.LostSince = {};
            if (m_sheltering.count(cId))
                EndShelter(cId, false);
            KeepNextTo(pActor, pPlayer, cX, cY, 0.f, 0.f, 0.f, 0.f, 200.f, 60.f);
            trail.IsSteered = true;
            continue;
        }
        if (pPlayer != PlayerCharacter::Get() || pActor->IsTemporary() || World::Get().ctx().at<BattleService>().IsASoldier(pActor->formID))
            continue;
        if (trail.LostSince == Clock::time_point{})
            trail.LostSince = cNow;
        if (cNow - trail.LostSince < 2500ms)
            continue;
        trail.LostSince = {};
        const float cSin = std::sin(pPlayer->rotation.z), cCos = std::cos(pPlayer->rotation.z);
        NiPoint3 to = pPlayer->position;
        to.x += cX * cCos + cY * cSin;
        to.y += cY * cCos - cX * cSin;
        LetGo(pActor);
        pActor->MoveTo(pPlayer->parentCell, to);
        spdlog::info("{:X} comes after this player", cId);
    }
}

void NpcTalkService::UpdateLead() noexcept
{
    const Speaks cWhoSays(WalkRules::kSaid);
    const auto cNow = Clock::now();
    if (m_leading.empty() || cNow < m_nextLead)
        return;
    m_nextLead = cNow + s_walkEvery;
    for (auto it = m_leading.begin(); it != m_leading.end();)
    {
        auto& lead = it->second;
        Actor* pActor = GetNpc(it->first);
        Actor* pPlayer = Cast<Actor>(TESForm::GetById(lead.PlayerId));
        auto* pPlace = lead.PlaceId ? Cast<TESObjectREFR>(TESForm::GetById(lead.PlaceId)) : nullptr;
        const bool cIsHere = pActor && pActor->GetNiNode() && pPlayer && pPlayer->GetNiNode() && (pPlace || !lead.PlaceId);
        const bool cIsMine = cIsHere && !pActor->GetExtension()->IsRemote();
        if (pPlace)
            lead.ToX = pPlace->position.x, lead.ToY = pPlace->position.y, lead.ToZ = pPlace->position.z;
        const float cLeft = cIsHere ? std::hypot(lead.ToX - pActor->position.x, lead.ToY - pActor->position.y) : 0.f;
        const float cBehind = cIsHere ? Distance(pActor, pPlayer) : 0.f;
        const auto stop = [&]()
        {
            if (cIsMine && lead.IsWalking)
            {
                LetGo(pActor);
                if (lead.HasPath)
                    NativeVoid("EvaluatePackage", pActor);
            }
            lead.IsWalking = lead.HasPath = false;
        };

        if (cIsHere && (!lead.IsWalking || UI::Get()->IsGamePaused() || m_menuSpeaker == it->first || std::hypot(pActor->position.x - lead.X, pActor->position.y - lead.Y) > 60.f))
        {
            lead.Moved = cNow;
            lead.X = pActor->position.x;
            lead.Y = pActor->position.y;
        }
        const bool cIsThere = cIsHere && cLeft < 260.f;
        const bool cIsStuck = cNow - lead.Moved > 15s;
        const bool cToldToWait = cIsMine && pActor->actorValueOwner.GetValue(ActorValueInfo::kWaitingForPlayer) > 0.f;
        if (cIsThere && cBehind > 450.f && cNow - lead.Since < lead.Most) // waits for the player
        {
            stop();
            ++it;
            continue;
        }
        if (!cIsHere || cIsThere || cIsStuck || cToldToWait || pActor->IsInCombat() || cNow - lead.Since > lead.Most)
        {
            const uint32_t cFormId = it->first;
            const Leading cLead = lead;
            stop();
            it = m_leading.erase(it);
            spdlog::info("{:X} is done leading, there {}, stuck {}, {} left", cFormId, cIsThere, cIsStuck, cLeft);
            if (!cIsHere || !cLead.IsForMe || cToldToWait || pActor->IsInCombat() || (!cIsThere && !cIsStuck))
                continue;
            if (cLead.IsQuiet && !SharedCharacter::GetFollower(0)) // from here on it's the same as when the player had chosen the place
            {
                SetCompanion(pActor, true);
                m_outing = {};
                m_outing.FormId = cFormId;
                m_outing.Since = cNow - 60s;
            }
            else
                Tell(pActor, cIsThere ? "came along with you to where you wanted to go. You're both there now" : "came along with you, but you can't get any further and stop here", true);
            break; // the list may have changed
        }
        if (cIsMine)
        {
            if (cBehind > (lead.IsWalking ? 800.f : 380.f))
            {
                stop();
                LookAt(pActor, pPlayer);
            }
            else
            {
                // No step for a while: the other way of walking, a few times in turns
                if (pPlace && lead.IsWalking && lead.Tries < 6 && cNow - lead.Moved > 4s)
                {
                    ++lead.Tries;
                    lead.Moved = cNow;
                    lead.UsesPath = !lead.UsesPath;
                    stop();
                    StandUp(pActor);
                    spdlog::info("{:X} doesn't get on, {} left, {}", it->first, cLeft, lead.UsesPath ? "takes the game's own path" : "keeps to the player again");
                }
                if (!lead.UsesPath || !pPlace)
                    WalkTo(pActor, pPlayer, lead.ToX, lead.ToY, lead.ToZ);
                else if (!lead.HasPath)
                    lead.HasPath = WalkTo(pActor, pPlace, 0.5f);
                lead.IsWalking = true;
            }
        }
        else
            lead.IsWalking = cBehind <= 800.f; // for the clock above
        ++it;
    }
}

static bool BrawlHasMagic(Actor* apActor) noexcept;
void NpcTalkService::OnHit(const HitEvent& acEvent) noexcept
{
    if (acEvent.HitterId != 0x14 || acEvent.HitteeId == 0x14 || !m_transport.IsOnline())
        return;
    // Agreed on: no attack that anybody would remember or report
    if (std::any_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.FormId == acEvent.HitteeId && acFists.IsForMe; }))
        return;
    // Nor one that wasn't meant for them
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const auto cIsBare = [&](uint32_t aHand) { const TESForm* pHeld = pMe->GetEquippedWeapon(aHand); return !pHeld || pHeld->formType != FormType::Weapon || pHeld->formID == 0x1F4; };
    Actor* pHit = Cast<Actor>(TESForm::GetById(acEvent.HitteeId));
    if (pMe && pHit && m_world.ctx().at<BattleService>().TakesAsStray(acEvent.HitteeId, !IsKid(pHit) && (BrawlService::HasJustStruck(acEvent.HitteeId) || !pMe->actorState.IsWeaponDrawn() || (cIsBare(0) && cIsBare(1) && !BrawlHasMagic(pMe)))))
        return;
    // The peace after a stray blow doesn't outlast one that was meant
    if (const auto it = m_peace.find(acEvent.HitteeId); it != m_peace.end() && !it->second.IsAlly && it->second.Until - it->second.Since <= 20s)
        m_peace.erase(it);
    if (m_hurt.size() > 64)
        m_hurt.clear();
    ++m_hurt[acEvent.HitteeId];
    m_hits.insert(acEvent.HitteeId);
    if (m_struck.size() < 64)
        m_struck[acEvent.HitteeId] = Clock::now();
}

void NpcTalkService::OnTaking(TESObjectREFR* apObject) noexcept
{
    if (m_transport.IsOnline() && s_parts & NotifyNpcsAway::kReports && apObject && m_taken.size() < 100 && IsTheft(apObject))
    {
        m_taken.emplace_back(Clock::now(), false);
        DragonbornService::OnTheft(nullptr); // the Dragonborn knows what they did
    }
}

// Out of a chest that isn't theirs, or out of the pockets of someone who is alive. Followers share, and a shop has another menu.
void NpcTalkService::OnInventoryChange(const InventoryChangeEvent& acEvent) noexcept
{
    if (!acEvent.IsPlayerTransfer || acEvent.Item.Count >= 0 || !(s_parts & NotifyNpcsAway::kReports) || m_taken.size() >= 100)
        return;
    static const BSFixedString s_menu("ContainerMenu");
    const auto* pUi = UI::Get();
    auto* pFrom = Cast<TESObjectREFR>(TESForm::GetById(acEvent.FormId));
    if (!pFrom || !pUi || !pUi->GetMenuOpen(s_menu))
        return;
    if (Actor* pVictim = Cast<Actor>(pFrom))
    {
        if (!pVictim->IsDead() && IsPerson(pVictim) && !Native<bool>("IsPlayerTeammate", false, pVictim))
        {
            m_taken.emplace_back(Clock::now(), true);
            DragonbornService::OnTheft(pVictim);
        }
    }
    else if (IsTheft(pFrom))
    {
        m_taken.emplace_back(Clock::now(), false);
        DragonbornService::OnTheft(nullptr);
    }
}

std::string NpcTalkService::WhatGuardsSee(Actor* apGuard) const noexcept
{
    if (!(s_parts & NotifyNpcsAway::kReports) || IsKid(apGuard) || !Native<bool>("IsGuard", false, apGuard))
        return {};
    std::string traits;
    bool isHunted = false;
    ForEachNear([&](Actor* apOther) { isHunted = isHunted || (apOther != apGuard && apOther->IsInCombat() && apOther->GetCombatTarget() == PlayerCharacter::Get() && Native<bool>("IsGuard", false, apOther)); });
    if (const int32_t cBounty = Bounty(CrimeFactionOf(apGuard)); cBounty > 0 || isHunted)
        traits += fmt::format("wanted:{},", cBounty) + (cBounty > 0 && m_menuSpeaker == apGuard->formID ? "arrests," : "") + (cBounty > 0 ? fmt::format("gold:{},", MyGold()) : "");
    if (m_ledOff.FactionId && ShackleService::IsBound(0x14)) // put aside on the way to jail, but nobody forgets why
        traits += fmt::format("forfine:{},", m_ledOff.Gold);
    if (m_question.FormId != apGuard->formID)
        return traits;
    const auto cNow = Clock::now();
    const auto cCount = [&](bool aIsPocket) { return std::count_if(m_taken.begin(), m_taken.end(), [&](const auto& acTaken) { return acTaken.second == aIsPocket && cNow - acTaken.first < kStillOnThem; }); };
    return traits + fmt::format("stole:{},pockets:{},gold:{},", cCount(false), cCount(true), MyGold());
}

void NpcTalkService::EndQuestion() noexcept
{
    Actor* pGuard = m_question.FormId ? GetNpc(m_question.FormId) : nullptr;
    if (pGuard && m_question.IsWalking && pGuard->GetExtension() && !pGuard->GetExtension()->IsRemote())
        LetGo(pGuard);
    if (m_question.FormId)
        spdlog::info("{:X} has no more questions, asked {}, chased {}", m_question.FormId, m_question.IsAsking, m_question.IsChasing);
    m_question = {};
}

void NpcTalkService::UpdateQuestion() noexcept
{
    const Speaks cWhoSays(WalkRules::kLaw);
    const auto cNow = Clock::now();
    if (!m_question.FormId || cNow < m_nextQuestion)
        return;
    m_nextQuestion = cNow + 250ms;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;
    Actor* pGuard = GetNpc(m_question.FormId);
    const bool cIsHere = pGuard && pGuard->GetNiNode() && pGuard->GetExtension();
    if (cIsHere)
        m_question.SeenAt = cNow;
    const auto cTakes = cNow - m_question.Since;
    const bool cIsTooLate = m_question.IsChasing ? cTakes > kChases : m_question.IsIrons ? cTakes > kBinds : m_question.IsJudged ? cNow - m_question.LastWord > kJudges : !m_question.IsAsking && cTakes > kComesFor;
    if (pMe->IsDead() || cIsTooLate || cNow - m_question.SeenAt > 10s || (cIsHere && pGuard->IsInCombat()))
    {
        EndQuestion();
        return;
    }
    if (!cIsHere)
        return;

    m_world.ctx().at<OwnCrimesService>().OnQuestioned(m_question.FormId); // so this game gets them
    const bool cIsMine = !pGuard->GetExtension()->IsRemote();
    const float cDistance = Distance(pGuard, pMe);
    if (m_question.IsIrons)
    {
        if (ShackleService::IsBound(0x14))
        {
            ForgetBounty(pGuard); // the time in jail is what they pay
            EndQuestion();
        }
        else if (cDistance > kStepsAway) // whoever runs resists
        {
            spdlog::info("{:X}: this player runs from an arrest", m_question.FormId);
            NativeVoid("SetPlayerResistingArrest", pGuard);
            m_world.ctx().at<OwnCrimesService>().OnProvoked(pGuard->formID, pMe->formID);
            EndQuestion();
            if (cIsMine)
                pGuard->StartCombat(pMe);
        }
        else
        {
            if (cIsMine)
                KeepNextTo(pGuard, pMe, 0.f, -75.f, 0.f, 0.f, 0.f, 0.f, kOwnSpeed, 40.f); // behind them, looking at their back
            m_question.IsWalking = true;
            if (cNow >= m_question.NextTry && cDistance < 170.f && !IsMenuOpen())
            {
                m_question.NextTry = cNow + 2s;
                BSFixedString hands("IdleGive");
                if (cIsMine)
                    pGuard->SendAnimationEvent(&hands);
                RequestShackle request{}; // they stand still for it. The server only takes it from somebody who is under arrest
                request.What = RequestShackle::kGiveUp;
                m_transport.Send(request);
            }
        }
        return;
    }
    if (cIsMine && ((m_question.IsAsking && !m_question.IsChasing) || cDistance > (m_question.IsWalking ? 180.f : kStopsYou))) // with a question they stay before the player
    {
        WalkTo(pGuard, pMe, 130.f, 450.f);
        m_question.IsWalking = true;
    }
    else if (m_question.IsWalking)
    {
        if (cIsMine)
            LetGo(pGuard);
        m_question.IsWalking = false;
        LookAt(pGuard, pMe);
    }
    if (m_question.IsChasing)
    {
        if (cDistance < kStopsYou) // the law takes it from here, there's a bounty now
            EndQuestion();
        return;
    }
    if (!m_question.IsAsking)
    {
        if (cDistance > (m_question.IsArrest ? 200.f : kStopsYou) || cNow < m_question.NextTry || std::abs(pGuard->position.z - pMe->position.z) > 150.f)
            return;
        m_question.NextTry = cNow + 3s;
        if (m_question.IsArrest)
        {
            if (IsMenuOpen())
                return;
            {
                std::scoped_lock _(s_hushLock); // whoever just talked with them keeps the game's own words back, and without their greeting no dialogue screen opens
                s_hushed.erase(pGuard->formID);
                s_lawSpeaks = pGuard->formID;
                s_lawSpeaksUntil = std::chrono::steady_clock::now() + 3s;
            }
            const bool cOpens = pGuard->Activate(pMe, 0, nullptr, 1, 0); // the game's own talk about the bounty
            spdlog::info("{:X} arrests this player: {}", m_question.FormId, cOpens);
            const auto* pOpened = MenuTopicManager::Get(); // now and then the guard is busy with something else and nothing opens: didnt open, so soon again
            m_nextArrest = cNow + (pOpened && pOpened->menuOpen ? kArrestsAgain : 6s);
            FreeFromSpot(pGuard, 20s);
            EndQuestion();
            return;
        }
        if (!Tell(pGuard, "is stopped by you for questioning", true))
            return;
        m_question.IsAsking = true;
        m_question.Since = m_question.LastWord = m_lastTalk = cNow;
        m_lastListener = m_question.FormId; // the player can just answer
        return;
    }
    if (cDistance < kStepsAway)
    {
        m_question.FarSince = {};
        // What they say to somebody else is no answer (30/12: a guard went on waiting while Max talked to the Dragonborn)
        if (!m_question.IsJudged && cDistance < kStopsYou && !IsMenuOpen() && cNow >= m_question.NextTry && cNow - m_question.LastWord > (m_question.IsAskedAgain ? kGivesThemTime : kAsksAgain))
        {
            m_question.NextTry = cNow + 3s;
            const bool cWasAsked = m_question.IsAskedAgain;
            if (Tell(pGuard, cWasAsked ? "gives you no answer at all" : "hasn't answered your question", true))
            {
                (cWasAsked ? m_question.IsJudged : m_question.IsAskedAgain) = true;
                m_question.LastWord = cNow;
                m_lastListener = m_question.FormId;
                LookAt(pGuard, pMe);
                spdlog::info("{:X} {}", m_question.FormId, cWasAsked ? "decides without an answer" : "asks again");
            }
        }
        return;
    }
    if (m_question.FarSince == Clock::time_point{})
        m_question.FarSince = cNow;
    if ((cNow - m_question.FarSince > 2500ms || cDistance > kRunsAway) && cNow >= m_question.NextTry)
    {
        m_question.NextTry = cNow + 3s;
        if (!Tell(pGuard, "runs away from your questions", true))
            return;
        m_question.IsChasing = true;
        m_question.Since = cNow;
    }
}

// Not back to their spot for a while, if they stand on one
void NpcTalkService::FreeFromSpot(Actor* apActor, std::chrono::seconds aTime) noexcept
{
    const auto it = m_hidden.find(apActor->formID);
    if (it == m_hidden.end() || !it->second.IsVisit)
        return;
    if (apActor->GetExtension() && !apActor->GetExtension()->IsRemote())
        LeaveSpot(apActor, it->second);
    it->second.FightsUntil = Clock::now() + aTime;
}

// Only for the law of the Dragonborn's town, all other guards do it by themselves
bool NpcTalkService::GoesToArrest(Actor* apGuard) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName("TogetherDragonbornHome.esp");
    const TESFaction* pLaw = CrimeFactionOf(apGuard);
    return pMod && pMod->IsLoaded() && pLaw && pLaw->formID == pMod->GetFormId(0x5000);
}

// A giant, or an animal or creature that is out for blood. Deer, dogs, cows and what belongs to somebody are left alone
bool IsWildBeast(Actor* apActor, Actor* apGuard) noexcept
{
    constexpr uint32_t kIsGiant = 0x10E984; // keyword ActorTypeGiant
    static const void* s_pAddress = FindNative({"Form", "ObjectReference", "Actor"}, "HasKeyword");
    static const PapyrusFunction<bool, TESForm, TESForm*> s_hasKeyword(s_pAddress);
    if (IsPerson(apActor) || !apActor->GetNiNode() || !apActor->GetExtension() || apActor->GetExtension()->IsPlayer() || IsFrom(apActor, "TogetherDragonborn.esp") || Native<bool>("IsPlayerTeammate", false, apActor) ||
        Native<bool>("IsCommandedActor", false, apActor))
        return false;
    TESForm* pGiant = TESForm::GetById(kIsGiant);
    return (s_pAddress && pGiant && s_hasKeyword(apActor, pGiant)) || Native<bool, Actor*>("IsHostileToActor", false, apActor, apGuard);
}

// Each game sends the guards it moves itself, at most four at one beast
void NpcTalkService::UpdateBeasts() noexcept
{
    constexpr float kComesNear = 3000.f;
    constexpr int kAtOne = 4;
    const auto cNow = Clock::now();
    if (cNow < m_nextBeasts)
        return;
    m_nextBeasts = cNow + 2s;
    if (!(s_parts & NotifyNpcsAway::kReports) || !m_transport.IsOnline())
        return;

    std::vector<Actor*> guards;
    std::map<uint32_t, int> after;
    ForEachNear(
        [&](Actor* apActor)
        {
            if (Actor* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr)
            {
                ++after[pTarget->formID];
                return;
            }
            const auto* pExtension = apActor->GetExtension();
            if (pExtension && !pExtension->IsRemote() && !pExtension->IsPlayer() && apActor->GetNiNode() && Native<bool>("IsGuard", false, apActor) && GoesToArrest(apActor) && !IsKid(apActor) && !IsAsleep(apActor))
                guards.push_back(apActor);
        });
    for (Actor* pGuard : guards)
    {
        Actor* pBeast = nullptr;
        float best = kComesNear;
        ForEachNear(
            [&](Actor* apActor)
            {
                const float cDistance = Distance(apActor, pGuard);
                if (cDistance >= best || after[apActor->formID] >= kAtOne || !IsWildBeast(apActor, pGuard))
                    return;
                pBeast = apActor;
                best = cDistance;
            });
        if (!pBeast)
            continue;
        spdlog::info("{:X} guards the town against {:X}, {:.0f} away", pGuard->formID, pBeast->formID, best);
        ++after[pBeast->formID];
        FreeFromSpot(pGuard, 60s);
        auto& values = pGuard->actorValueOwner;
        const auto cStirred = m_stirred.try_emplace(pGuard->formID, Stirred{values.GetBaseValue(kConfidence)}).first;
        cStirred->second.Until = cNow + 60s;
        values.SetBaseValue(kConfidence, 4.f); // less than that and they run from a giant
        pGuard->StartCombat(pBeast);
    }
}

#include "NpcSteel.inl"
void NpcTalkService::UpdateWanted() noexcept
{
    const auto cNow = Clock::now();
    if (!(s_parts & NotifyNpcsAway::kReports) || cNow < m_nextWanted)
        return;
    m_nextWanted = cNow + 2s;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (cNow < m_nextArrest || m_question.FormId || !m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || pMe->IsDead() || pMe->IsInCombat() || SharedCharacter::IsLoadingScreenUp() || IsMenuOpen())
        return;
    if (m_menuSpeaker || !m_afterMenu.empty() || m_lawLeft.IsOpen || cNow - m_lastTalk < (m_lawLeft.Times ? 14s : 5s) || ShackleService::IsBound(0x14)) // whoever fined them says it first
        return;
    Actor* pBest = nullptr;
    float best = Native<bool>("IsSneaking", false, pMe) ? 350.f : kGuardSeesYou;
    ForEachNear(
        [&](Actor* apActor)
        {
            const float cDistance = Distance(apActor, pMe);
            if (cDistance >= best || apActor->IsInCombat() || !Native<bool>("IsGuard", false, apActor) || Bounty(CrimeFactionOf(apActor)) <= 0 || BattleService::IsFighting(apActor->formID) || IsKid(apActor) || apActor->formID == SharedCharacter::GetFollower(0) || IsAsleep(apActor) ||
                m_peace.count(apActor->formID) || !Native<bool>("HasLOS", false, apActor, static_cast<TESObjectREFR*>(pMe)))
                return;
            pBest = apActor;
            best = cDistance;
        });
    if (!pBest)
        return;
    // The same one comes back to it, not the next who knows nothing of it
    if (Actor* pSame = m_lawLeft.Times ? GetNpc(m_lawLeft.Guard) : nullptr; pSame && pSame->GetNiNode() && !pSame->IsDead() && !pSame->IsInCombat() && Bounty(CrimeFactionOf(pSame)) > 0 && Distance(pSame, pMe) < 2000.f)
        pBest = pSame;
    spdlog::info("{:X} has seen this player, who has a bounty of {}, {:.0f} away", pBest->formID, Bounty(CrimeFactionOf(pBest)), best);
    FreeFromSpot(pBest, 95s);
    m_question = {};
    m_question.FormId = pBest->formID;
    m_question.IsArrest = true;
    m_question.Since = m_question.SeenAt = cNow;
}

// The server knows whether someone told the guards about this player
void NpcTalkService::UpdateWatch() noexcept
{
    const auto cNow = Clock::now();
    if (!(s_parts & NotifyNpcsAway::kReports) || cNow < m_nextWatch)
        return;
    m_nextWatch = cNow + kLooksForYou;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (m_question.FormId || !m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || pMe->IsDead() || pMe->IsInCombat() || SharedCharacter::IsLoadingScreenUp())
        return;
    Actor* pBest = nullptr;
    float best = kGuardSeesYou;
    ForEachNear(
        [&](Actor* apActor)
        {
            const float cDistance = Distance(apActor, pMe);
            if (cDistance >= best || apActor->IsInCombat() || !Native<bool>("IsGuard", false, apActor) || IsKid(apActor) || apActor->formID == SharedCharacter::GetFollower(0) || IsAsleep(apActor) ||
                !Native<bool>("HasLOS", false, apActor, static_cast<TESObjectREFR*>(pMe)))
                return;
            pBest = apActor;
            best = cDistance;
        });
    if (pBest)
        static_cast<void>(Tell(pBest, "watch:", true));
}

// One guard tells the others to stop. Every game does this for the guards it has, the player's own forgets the bounty.
void NpcTalkService::CallOff(Actor* apGuard, Actor* apPlayer) noexcept
{
    if (!apPlayer || apPlayer->IsDead())
        return;
    std::vector<Actor*> hunters;
    ForEachNear(
        [&](Actor* apActor)
        {
            if (apActor != apGuard && apActor->IsInCombat() && apActor->GetCombatTarget() == apPlayer && Distance(apActor, apPlayer) < kCallsOff && Native<bool>("IsGuard", false, apActor))
                hunters.push_back(apActor);
        });
    for (Actor* pHunter : hunters)
        MakePeace(pHunter, apPlayer, 0, false);
    spdlog::info("{:X} calls off {} guards", apGuard->formID, hunters.size());
    if (apPlayer != PlayerCharacter::Get())
        return;
    ForgetBounty(apGuard);
    EndQuestion();
}

void NpcTalkService::StartPlan(Actor* apActor, Actor* apPlayer, const std::string& acPlan) noexcept
{
    uint32_t id = 0;
    int at = 0;
    if (!apPlayer || std::sscanf(acPlan.c_str(), "plan %u %n", &id, &at) != 1 || !at)
        return;
    if (apActor->IsInCombat())
        return Refused(apActor, apPlayer, "plan", "you are in the middle of a fight");
    if (SharedCharacter::GetFollower(0) == apActor->formID)
        return Refused(apActor, apPlayer, "plan", "you are travelling with them and stay at their side");
    if (IsUnderOrders(apActor) && !World::Get().ctx().at<BattleService>().IsManOf(apActor->formID, apPlayer))
        return Refused(apActor, apPlayer, "plan", "you are under orders and may not leave for that");
    Plan plan{};
    plan.Id = id;
    plan.PlayerId = apPlayer->formID;
    plan.IsForMe = apPlayer == PlayerCharacter::Get();
    for (size_t from = static_cast<size_t>(at); from < acPlan.size();)
    {
        const size_t cEnd = std::min(acPlan.find('|', from), acPlan.size());
        plan.Steps.push_back(acPlan.substr(from, cEnd - from));
        from = cEnd + 1;
    }
    plan.Since = plan.Moved = Clock::now() + 2s; // finishes talking first
    plan.X = plan.LastX = apActor->position.x;
    plan.Y = plan.LastY = apActor->position.y;
    plan.Z = apActor->position.z;
    m_leading.erase(apActor->formID);
    if (apActor->GetExtension() && !apActor->GetExtension()->IsRemote())
        StandUp(apActor);
    EndsWaiting(apActor);
    m_plans[apActor->formID] = std::move(plan);
}

static bool IsDeed(const std::string& acVerb) noexcept
{
    return acVerb == "rob" || acVerb == "stab" || acVerb == "kill" || acVerb == "flee";
}

void NpcTalkService::UpdatePlans() noexcept
{
    const Speaks cWhoSays(WalkRules::kSaid);
    const auto cNow = Clock::now();
    if (m_plans.empty() || cNow < m_nextPlans)
        return;
    m_nextPlans = cNow + 250ms;
    const auto cIsMine = [](Actor* apActor) { return apActor && apActor->GetExtension() && !apActor->GetExtension()->IsRemote(); };
    const auto cLetGo = [&](uint32_t aFormId)
    {
        if (Actor* pActor = aFormId ? GetNpc(aFormId) : nullptr; pActor && pActor->GetNiNode() && cIsMine(pActor))
            LetGo(pActor);
    };
    // "#123" is a player, anything else the name of someone close by
    const auto cFind = [&](Actor* apFrom, const std::string& acWho) -> Actor*
    {
        if (acWho[0] == '#')
            return Utils::GetByServerId<Actor>(static_cast<uint32_t>(std::strtoul(acWho.c_str() + 1, nullptr, 10)));
        Actor* pBest = nullptr;
        float best = 6000.f;
        ForEachNear(
            [&](Actor* apOther)
            {
                const auto* pExtension = apOther->GetExtension();
                if (const float cDistance = Distance(apOther, apFrom); apOther != apFrom && pExtension && !pExtension->IsPlayer() && cDistance < best && NameOf(apOther->baseForm) == acWho)
                {
                    pBest = apOther;
                    best = cDistance;
                }
            });
        return pBest;
    };

    std::vector<uint32_t> ids;
    for (const auto& [formId, plan] : m_plans)
        ids.push_back(formId);
    for (const uint32_t cFormId : ids)
    {
        auto& plan = m_plans[cFormId];
        Actor* pActor = GetNpc(cFormId);
        Actor* pPlayer = Cast<Actor>(TESForm::GetById(plan.PlayerId));
        const bool cIsDeed = plan.At < plan.Steps.size() && IsDeed(plan.Steps[plan.At].substr(0, plan.Steps[plan.At].find(':')));
        const bool cToldToWait = cIsMine(pActor) && pActor->actorValueOwner.GetValue(ActorValueInfo::kWaitingForPlayer) > 0.f;
        if (plan.At >= plan.Steps.size() || !pActor || !pActor->GetNiNode() || !pPlayer || !pPlayer->GetNiNode() || (pActor->IsInCombat() && !cIsDeed) || SharedCharacter::GetFollower(0) == cFormId || m_question.FormId == cFormId || cToldToWait)
        {
            spdlog::info("{:X} is done with plan {}, {} of {} steps", cFormId, plan.Id, plan.At, plan.Steps.size());
            cLetGo(plan.Called);
            if (m_question.FormId != cFormId)
                cLetGo(cFormId);
            m_plans.erase(cFormId);
            continue;
        }
        if (cNow < plan.Since)
            continue;

        const std::string& step = plan.Steps[plan.At];
        const auto cColon = step.find(':');
        const std::string cVerb = step.substr(0, cColon);
        std::string rest = cColon == std::string::npos ? std::string() : step.substr(cColon + 1);
        const auto cTakes = cNow - plan.Since;
        const bool cMine = cIsMine(pActor);
        if (m_menuSpeaker == cFormId || std::hypot(pActor->position.x - plan.LastX, pActor->position.y - plan.LastY) > 60.f)
        {
            plan.Moved = cNow;
            plan.LastX = pActor->position.x;
            plan.LastY = pActor->position.y;
        }
        const bool cIsStuck = cNow - plan.Moved > 12s;
        const auto cTellServer = [&](Actor* apOther)
        {
            if (!plan.IsForMe || plan.HasSent)
                return;
            // The server is deaf for them while they still answer, so again until they say something. The helper does it once.
            const bool cTalks = m_speakers.count(cFormId) != 0;
            plan.HasSent = cTalks && plan.Sends;
            if (cTalks || cNow < plan.NextTry || plan.Sends >= 6)
                return;
            plan.NextTry = cNow + 3s;
            plan.Sends += Tell(pActor, fmt::format("plan:{}:{}", plan.Id, plan.At), true, false, apOther);
        };
        bool isDone = false, holds = false;
        if (cVerb == "to")
        {
            Actor* pTo = cFind(pActor, rest);
            isDone = !pTo || !pTo->GetNiNode() || Distance(pTo, pActor) < kIsWith || cIsStuck || cTakes > 90s;
            if (!isDone && cMine)
                WalkTo(pActor, pTo, 110.f, 100000.f);
        }
        else if (cVerb == "go")
        {
            float x = 0.f, y = 0.f, z = 0.f; // a thing, or a spot written "@x,y,z"
            bool isKnown = std::sscanf(rest.c_str(), "@%f,%f,%f", &x, &y, &z) == 3;
            if (const auto* pPlace = isKnown ? nullptr : Cast<TESObjectREFR>(TESForm::GetById(static_cast<uint32_t>(std::strtoul(rest.c_str(), nullptr, 16)))))
                x = pPlace->position.x, y = pPlace->position.y, z = pPlace->position.z, isKnown = true;
            const float cFar = isKnown ? std::hypot(x - pActor->position.x, y - pActor->position.y) : 0.f;
            if (isKnown && plan.Longest < std::chrono::seconds(180))
                plan.Longest = std::chrono::seconds(180 + static_cast<int>(cFar / 60.f));
            // On a long way a short stop is no reason to give up
            isDone = !isKnown || cFar < 260.f || (cIsStuck && (cFar < RoadWalk::kNear || cNow - plan.Moved > 40s)) || cTakes > plan.Longest;
            if (!isDone && cMine)
                WalkTo(pActor, pPlayer, x, y, z);
        }
        else if (cIsDeed)
        {
            const Deed cDeed = UpdateDeed(pActor, plan, cVerb, cFind(pActor, rest));
            isDone = cDeed != Deed::kBusy;
            if (isDone && plan.IsForMe && cVerb != "flee")
                Report(cFormId, fmt::format("deed:{}:{}", plan.Id, cDeed == Deed::kDone ? "done" : "failed"));
        }
        else if (cVerb == "follow" || cVerb == "shadow")
        {
            const auto cLast = rest.rfind(':');
            const auto cFor = std::chrono::seconds(std::strtoul(rest.c_str() + cLast + 1, nullptr, 10));
            Actor* pTo = cFind(pActor, rest.substr(0, cLast));
            isDone = !pTo || !pTo->GetNiNode() || cTakes > cFor;
            if (!isDone && cMine)
                WalkTo(pActor, pTo, cVerb == "shadow" ? kKeepsBack : 160.f, cVerb == "shadow" ? 1200.f : 600.f);
        }
        else if (cVerb == "call")
        {
            holds = true;
            Actor* pOther = plan.Called ? GetNpc(plan.Called) : cFind(pActor, rest);
            isDone = !pOther || !pOther->GetNiNode() || pOther->IsInCombat() || IsKid(pOther) || Distance(pOther, pActor) < kIsWith || cTakes > 40s;
            if (!isDone)
            {
                plan.Called = pOther->formID;
                if (cIsMine(pOther))
                    WalkTo(pOther, pActor, 110.f, 100000.f);
            }
        }
        else if (cVerb == "tell")
        {
            holds = true;
            Actor* pTo = cFind(pActor, rest);
            const bool cIsTalking = pTo && (m_speakers.count(cFormId) || m_speakers.count(pTo->formID));
            isDone = !pTo || Distance(pTo, pActor) > 600.f || cTakes > 60s || (cTakes > (plan.HasSent ? 12s : 30s) && !cIsTalking);
            if (!isDone)
                cTellServer(pTo);
        }
        else if (cVerb == "say" || cVerb == "give")
        {
            holds = true;
            cTellServer(nullptr);
            isDone = cTakes > 25s || (cTakes > 5s && (plan.HasSent || !plan.IsForMe) && !m_speakers.count(cFormId));
        }
        else
        {
            holds = true;
            isDone = cTakes > std::chrono::seconds(std::strtoul(rest.c_str(), nullptr, 10));
        }

        if (!isDone)
        {
            if (holds && cMine) // otherwise they go back to what they were doing
                WalkTo(pActor, pPlayer, plan.X, plan.Y, plan.Z);
            continue;
        }
        spdlog::info("{:X} plan {} step {} {}: done after {} s, stuck {}", cFormId, plan.Id, plan.At, step, std::chrono::duration_cast<std::chrono::seconds>(cTakes).count(), cIsStuck);
        cLetGo(plan.Called);
        ++plan.At;
        plan.Called = 0;
        plan.HasSent = false;
        plan.Sends = 0;
        plan.NextTry = {};
        plan.Since = plan.Moved = cNow;
        plan.Longest = {};
        plan.X = pActor->position.x;
        plan.Y = pActor->position.y;
        plan.Z = pActor->position.z;
    }
}

NpcTalkService::Deed NpcTalkService::UpdateDeed(Actor* apActor, Plan& aPlan, const std::string& acVerb, Actor* apVictim) noexcept
{
    const auto cNow = Clock::now();
    const auto cTakes = cNow - aPlan.Since;
    const auto cIsMine = [](Actor* apWho) { return apWho && apWho->GetExtension() && !apWho->GetExtension()->IsRemote(); };
    if (acVerb == "flee")
    {
        if (!cIsMine(apActor))
            return cTakes > kFlees ? Deed::kDone : Deed::kBusy;
        if (apActor->IsInCombat() && cTakes < 4s) // they came for one thing only
            apActor->StopCombat();
        Actor* pFrom = apVictim && apVictim->GetNiNode() ? apVictim : PlayerCharacter::Get();
        float x = aPlan.X - pFrom->position.x, y = aPlan.Y - pFrom->position.y;
        const float cLength = std::hypot(x, y);
        x = cLength > 1.f ? x / cLength : std::sin(apActor->rotation.z);
        y = cLength > 1.f ? y / cLength : std::cos(apActor->rotation.z);
        WalkTo(apActor, pFrom, aPlan.X + x * 3000.f, aPlan.Y + y * 3000.f, aPlan.Z, 100.f);
        return cTakes > kFlees || std::hypot(apActor->position.x - aPlan.X, apActor->position.y - aPlan.Y) > 2500.f ? Deed::kDone : Deed::kBusy;
    }

    Actor* pVictim = aPlan.VictimId ? Cast<Actor>(TESForm::GetById(aPlan.VictimId)) : apVictim;
    if (!pVictim || !pVictim->GetNiNode() || !pVictim->GetExtension() || pVictim->GetExtension()->IsPlayer() || IsKid(pVictim) || m_needed.count(pVictim->formID))
        return Deed::kFailed;
    aPlan.VictimId = pVictim->formID;
    if (pVictim->IsDead())
        return aPlan.HasStruck ? Deed::kDone : Deed::kFailed;

    if (acVerb == "rob")
    {
        if (Distance(apActor, pVictim) > kIsWith * 1.6f)
            return Deed::kFailed;
        if (cIsMine(apActor))
            WalkTo(apActor, pVictim, 80.f, 100000.f);
        return cTakes > 4s ? Deed::kDone : Deed::kBusy;
    }

    const bool cIsKill = acVerb == "kill";
    if (cIsKill)
        m_exposed[pVictim->formID] = cNow + 10s;
    if (!aPlan.IsForMe) // another game does it
        return cTakes > kKills ? Deed::kFailed : Deed::kBusy;
    auto& crimes = m_world.ctx().at<OwnCrimesService>();
    crimes.OnHired(apActor->formID);
    crimes.OnHired(pVictim->formID);
    if (cTakes > (cIsKill ? kKills : kStabs))
    {
        apActor->StopCombat();
        return Deed::kFailed;
    }
    const float cHealth = pVictim->GetActorValue(ActorValueInfo::kHealth);
    if (!cIsMine(apActor) || !cIsMine(pVictim))
    {
        aPlan.VictimHealth = cHealth;
        return Deed::kBusy;
    }
    if (!aPlan.HasStruck)
    {
        LetGo(apActor);
        aPlan.VictimHealth = cHealth;
        aPlan.HasStruck = true;
        spdlog::info("{:X} goes for {:X}, hired to {}", apActor->formID, pVictim->formID, acVerb);
    }
    if (!cIsKill && cHealth < aPlan.VictimHealth - 1.f)
    {
        apActor->StopCombat();
        return Deed::kDone;
    }
    if (!apActor->IsInCombat() || apActor->GetCombatTarget() != pVictim)
        apActor->StartCombat(pVictim);
    return Deed::kBusy;
}

// The server doesn't listen while they are still talking, and the helper takes the same news only once
void NpcTalkService::Report(uint32_t aFormId, const std::string& acText) noexcept
{
    m_reports.push_back({aFormId, acText, 3, Clock::now()});
}

void NpcTalkService::UpdateReports() noexcept
{
    const auto cNow = Clock::now();
    for (auto& report : m_reports)
    {
        if (cNow < report.Next)
            continue;
        report.Next = cNow + 4s;
        --report.Tries;
        if (Actor* pActor = GetNpc(report.FormId); pActor && m_transport.IsOnline())
            static_cast<void>(Tell(pActor, report.Text, true));
    }
    std::erase_if(m_reports, [](const DeedReport& acReport) { return acReport.Tries <= 0; });
}

// The game itself keeps everyone alive who matters in any quest. Here only those stay safe who are needed for one in the
// journal, the rest come back after some days.
// Neighbours stand together when a dragon or bandits come: who's brave fights along, whoever likes the player helps them, whoever
// can't stand them looks the other way. Everyone's courage goes back to what it was.
namespace
{
constexpr uint32_t kTownBandits = 0x1BCC0; // the faction
constexpr uint32_t kTownElders = 0x67CD8;  // the race
constexpr uint32_t kTownSword = 0x12EB7, kTownBow = 0x13985, kTownArrows = 0x1397D;
constexpr int32_t kTownArrowCount = 12;
constexpr float kTownSeesDragon = 3500.f, kTownSeesBandits = 1800.f, kTownTooFar = 6000.f;
constexpr int kTownLikes = 25, kTownHates = -30; // on the helper's scale, -100 to 100
constexpr int kTownBraveOnes = 45;               // of a hundred
constexpr size_t kTownMostFighters = 8;
constexpr auto kTownForgets = 10s, kTownFightsFor = 180s, kTownRests = 300s, kTownRemembers = 900s;

bool TownIsDragon(Actor* apActor) noexcept
{
    std::string race = NameOf(apActor->race);
    std::transform(race.begin(), race.end(), race.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return race.find("dragon") != std::string::npos && race.find("priest") == std::string::npos && race.find("dragonborn") == std::string::npos;
}

// A dragon or a bandit that is fighting. The copy of one that another game runs may not know about the fight, but it has its weapon out.
bool TownIsThreat(Actor* apActor) noexcept
{
    const auto* pExtension = apActor->GetExtension();
    if (!pExtension || pExtension->IsPlayer() || !apActor->GetNiNode() || apActor->formID == SharedCharacter::GetFollower(0) || apActor->formID == SharedCharacter::GetFollower(1))
        return false;
    const bool cIsDragon = TownIsDragon(apActor);
    if (!cIsDragon && !IsIn(apActor, kTownBandits))
        return false;
    if (!apActor->IsInCombat() && !(pExtension->IsRemote() && (cIsDragon || apActor->actorState.IsWeaponDrawn())))
        return false;
    return !IsKid(apActor) && !Native<bool>("IsGuard", false, apActor) && Native<bool, Actor*>("IsHostileToActor", false, apActor, PlayerCharacter::Get());
}

// The player it's after: the one it fights, or the closest one
Actor* TownVictim(Actor* apThreat) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    Actor* pTarget = apThreat->IsInCombat() ? apThreat->GetCombatTarget() : nullptr;
    if (pTarget && (pTarget == pMe || (pTarget->GetExtension() && pTarget->GetExtension()->IsPlayer())))
        return pTarget;
    Actor* pBest = Distance(pMe, apThreat) < 2500.f ? pMe : nullptr;
    if (pTarget) // it's after somebody else
        return nullptr;
    ForEachNear(
        [&](Actor* apActor)
        {
            const auto* pExtension = apActor->GetExtension();
            if (pExtension && pExtension->IsPlayer() && Distance(apActor, apThreat) < (pBest ? Distance(pBest, apThreat) : 2500.f))
                pBest = apActor;
        });
    return pBest;
}

// Always the same for the same person, in every game
bool TownIsBrave(const Actor* apActor, float aConfidence) noexcept
{
    if (aConfidence >= 3.f)
        return true;
    const int cDice = static_cast<int>(((apActor->formID * 2654435761u) >> 16) % 100);
    return cDice < (aConfidence < 1.f ? kTownBraveOnes / 3 : kTownBraveOnes);
}

int32_t TownCount(const Actor* apActor, uint32_t aFormId) noexcept
{
    int32_t count = 0;
    for (const auto& entry : apActor->GetInventory([aFormId](TESForm& aForm) { return aForm.formID == aFormId; }).Entries)
        count += entry.Count;
    return count;
}

void TownGive(Actor* apActor, uint32_t aFormId, int32_t aCount) noexcept
{
    Inventory::Entry entry{};
    if (!aCount || !TESForm::GetById(aFormId) || !World::Get().GetModSystem().GetServerModId(aFormId, entry.BaseId))
        return;
    entry.Count = aCount;
    apActor->AddOrRemoveItem(entry);
}
} // namespace

// Someone of this game has nothing to do with it anymore. Their own courage back, and what they were lent.
void NpcTalkService::TownLetGo(uint32_t aFormId) noexcept
{
    const auto it = m_townSides.find(aFormId);
    if (it == m_townSides.end())
        return;
    const TownSide cSide = it->second;
    m_townSides.erase(it);
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor)
        return;
    pActor->actorValueOwner.SetBaseValue(kConfidence, cSide.Confidence); // these only ever changed in this game
    pActor->actorValueOwner.SetBaseValue(kAssistance, cSide.Assistance);
    const bool cIsMine = pActor->GetExtension() && !pActor->GetExtension()->IsRemote();
    spdlog::info("{:X} is done with {:X}, confidence {} and help {} again, {}", aFormId, cSide.FoeId, cSide.Confidence, cSide.Assistance, cIsMine ? "from here" : "from another game by now");
    if (!cIsMine || pActor->IsDead() || !pActor->GetNiNode())
        return;
    if (Actor* pTarget = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr; pTarget && pTarget->formID == cSide.FoeId)
        pActor->StopCombat();
    if (cSide.WasArmed)
    {
        for (const uint32_t cItem : {kTownSword, kTownBow, kTownArrows}) // they had no weapon at all before
            TownGive(pActor, cItem, -std::min(TownCount(pActor, cItem), cItem == kTownArrows ? kTownArrowCount : 1));
    }
}

void NpcTalkService::TownEnd() noexcept
{
    while (!m_townSides.empty())
        TownLetGo(m_townSides.begin()->first);
    m_townMemory.clear();
    m_townFeels.clear();
}

void NpcTalkService::TownJoin(Actor* apActor, Actor* apFoe, bool aIsDragon) noexcept
{
    const auto cNow = Clock::now();
    if (const auto it = m_townMemory.find(apActor->formID); it != m_townMemory.end() && it->second.FoeId == apFoe->formID && cNow - it->second.At < kTownRests)
        return; // made up their mind about this one
    auto& values = apActor->actorValueOwner;
    const float cConfidence = values.GetBaseValue(kConfidence), cAssistance = values.GetBaseValue(kAssistance);
    Actor* pVictim = TownVictim(apFoe);
    const auto cVictimId = pVictim ? ServerIdOf(pVictim) : std::nullopt;
    const auto cFeels = cVictimId ? m_townFeels.find({apActor->formID, *cVictimId}) : m_townFeels.end();
    const int cLikes = cFeels != m_townFeels.end() ? cFeels->second : 0;
    const bool cIsOld = apActor->race && apActor->race->formID == kTownElders;
    const bool cHates = cLikes <= kTownHates;
    const bool cIsBrave = !cIsOld && (TownIsBrave(apActor, cConfidence) || cLikes >= kTownLikes);
    // Bandits who are after nobody they care about: only the brave ones step in
    const auto cFighters = static_cast<size_t>(std::count_if(m_townSides.begin(), m_townSides.end(), [](const auto& acEntry) { return acEntry.second.Fights; }));
    const bool cFights = !cHates && cIsBrave && cFighters < kTownMostFighters;
    if (!cFights && !cHates && !aIsDragon) // nothing special, the game knows what those do
        return;

    TownSide side{cConfidence, cAssistance, apFoe->formID, cFights, false, cNow, cNow, {}};
    // Only the one they stand up against: nobody gets drawn into a fight with guards or players
    values.SetBaseValue(kAssistance, 0.f);
    if (cFights)
    {
        values.SetBaseValue(kConfidence, std::max(3.f, cConfidence));
        if (apActor->GetInventory([](TESForm& aForm) { return aForm.formType == FormType::Weapon; }).Entries.empty())
        {
            side.WasArmed = true;
            TownGive(apActor, aIsDragon ? kTownBow : kTownSword, 1);
            if (aIsDragon)
                TownGive(apActor, kTownArrows, kTownArrowCount);
        }
    }
    else if (!cHates)
        values.SetBaseValue(kConfidence, 0.f); // runs
    m_townSides[apActor->formID] = side;
    std::string name = NameOf(apFoe->baseForm);
    std::replace(name.begin(), name.end(), ',', ' ');
    m_townMemory[apActor->formID] = {cFights ? "stood" : cHates ? "ignored" : "hid", name.substr(0, 40), apFoe->formID, pVictim ? pVictim->formID : 0, cNow};
    spdlog::info("{:X} {} against {:X} {}, likes the player {}, confidence {}, help {}, lent a weapon {}", apActor->formID, cFights ? "stands up" : cHates ? "looks the other way" : "runs", apFoe->formID, name, cLikes, cConfidence, cAssistance, side.WasArmed);
}

void NpcTalkService::TownUpdate() noexcept
{
    // A companion's courage is looked after elsewhere, and that has to start from their own
    for (const uint32_t cFollower : {SharedCharacter::GetFollower(0), SharedCharacter::GetFollower(1)})
    {
        if (cFollower && m_townSides.count(cFollower))
            TownLetGo(cFollower);
    }
    const auto cNow = Clock::now();
    if (cNow < m_nextTown)
        return;
    m_nextTown = cNow + 1s;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kTowns) || !m_transport.IsOnline() || !pMe || !pMe->parentCell)
    {
        if (!m_townSides.empty())
            TownEnd();
        return;
    }
    std::erase_if(m_townMemory, [&](const auto& acEntry) { return cNow - acEntry.second.At > kTownRemembers; });

    std::vector<std::pair<Actor*, bool>> threats; // and whether it's a dragon
    ForEachNear(
        [&](Actor* apActor)
        {
            if (threats.size() < 12 && TownIsThreat(apActor))
                threats.emplace_back(apActor, TownIsDragon(apActor));
        });

    std::vector<uint32_t> done;
    for (auto& [formId, side] : m_townSides)
    {
        Actor* pActor = GetNpc(formId);
        Actor* pFoe = GetNpc(side.FoeId);
        const bool cIsThreat = pFoe && std::any_of(threats.begin(), threats.end(), [&](const auto& acThreat) { return acThreat.first == pFoe; });
        if (cIsThreat)
            side.Seen = cNow;
        Actor* pTarget = pActor && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        const bool cIsAfterPlayer = pTarget && (pTarget == pMe || (pTarget->GetExtension() && pTarget->GetExtension()->IsPlayer()));
        if (!pActor || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsRemote() || cIsAfterPlayer || cNow - side.Seen > kTownForgets || cNow - side.Since > kTownFightsFor || (pFoe && Distance(pActor, pFoe) > kTownTooFar))
        {
            done.push_back(formId);
            continue;
        }
        if (!cIsThreat)
            continue;
        if (side.Fights && pActor->GetActorValue(ActorValueInfo::kHealth) < pActor->GetActorPermanentValue(ActorValueInfo::kHealth) * 0.35f)
        {
            spdlog::info("{:X} is hurt and runs", formId);
            side.Fights = false;
            pActor->actorValueOwner.SetBaseValue(kConfidence, 0.f);
        }
        const bool cHates = m_townMemory.count(formId) && m_townMemory[formId].Did == "ignored";
        if (!cHates && !pActor->IsInCombat() && cNow >= side.NextTry && (side.Fights || Distance(pActor, pFoe) < 1500.f))
        {
            side.NextTry = cNow + 3s;
            pActor->StartCombat(pFoe); // without any courage that means running from it
        }
    }
    for (const uint32_t cFormId : done)
        TownLetGo(cFormId);
    if (threats.empty())
        return;

    ForEachNear(
        [&](Actor* apActor)
        {
            const auto* pExtension = apActor->GetExtension();
            const uint32_t cId = apActor->formID;
            if (!pExtension || pExtension->IsPlayer() || pExtension->IsRemote() || !apActor->GetNiNode() || m_townSides.count(cId) || IsUnderOrders(apActor) || !IsPerson(apActor) || IsKid(apActor) || cId == SharedCharacter::GetFollower(0) || cId == SharedCharacter::GetFollower(1))
                return;
            if (apActor->IsInCombat() || m_plans.count(cId) || m_leading.count(cId) || m_smoking.count(cId) || m_working.count(cId) || m_peace.count(cId) || m_question.FormId == cId || m_outing.FormId == cId)
                return;
            // Somebody who lives by the law of a hold, no guards: those know what to do
            if (!CrimeFactionOf(apActor) || IsIn(apActor, kTownBandits) || Native<bool>("IsGuard", false, apActor) || IsAsleep(apActor) || Native<void*>("GetCurrentScene", nullptr, apActor) || Native<bool, Actor*>("IsHostileToActor", true, apActor, pMe))
                return;
            Actor* pFoe = nullptr;
            bool isDragon = false;
            float best = 1e9f;
            for (const auto& [pThreat, cIsDragon] : threats)
            {
                const float cDistance = Distance(apActor, pThreat);
                if (cDistance < best && cDistance < (cIsDragon ? kTownSeesDragon : kTownSeesBandits))
                {
                    pFoe = pThreat;
                    isDragon = cIsDragon;
                    best = cDistance;
                }
            }
            if (pFoe)
                TownJoin(apActor, pFoe, isDragon);
        });
}

// "stood:Frost Dragon,": what this neighbour did not long ago, for the talk about it
std::string NpcTalkService::TownTraits(uint32_t aFormId) const noexcept
{
    const auto it = m_townMemory.find(aFormId);
    if (!(s_parts & NotifyNpcsAway::kTowns) || it == m_townMemory.end())
        return {};
    // Looking the other way was about one player
    if (it->second.Did == "ignored" && it->second.VictimId != PlayerCharacter::Get()->formID)
        return {};
    return fmt::format("{}:{},", it->second.Did, it->second.Name);
}

void NpcTalkService::UpdateMortals() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextMortals)
        return;
    m_nextMortals = cNow + 1s;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kMortals) || !m_transport.IsOnline() || !pMe || !pMe->parentCell)
    {
        EndMortals();
        return;
    }
    if (cNow >= m_nextNeeded)
    {
        m_nextNeeded = cNow + 5s;
        m_needed = PeopleInQuests();
    }
    std::erase_if(m_exposed, [&](const auto& acEntry) { return cNow > acEntry.second; });
    ForEachNear(
        [&](Actor* apActor)
        {
            auto* pNpc = Cast<TESNPC>(apActor->baseForm);
            const auto* pExtension = apActor->GetExtension();
            if (!pNpc || !pExtension || pExtension->IsPlayer() || !IsPerson(apActor) || IsKid(apActor))
                return;
            if (std::any_of(m_brawls.begin(), m_brawls.end(), [&](const Brawl& acBrawl) { return (acBrawl.Sides[0].FormId == apActor->formID && acBrawl.Sides[0].MadeSafe) || (acBrawl.Sides[1].FormId == apActor->formID && acBrawl.Sides[1].MadeSafe); }))
                return; // protected for the fistfight only
            if (std::any_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.FormId == apActor->formID && acFists.MadeSafe; }))
                return;
            auto& baseFlags = pNpc->actorData.actorBaseFlags;
            constexpr uint32_t kSafe = Actor::IS_ESSENTIAL | Actor::IS_PROTECTED, kSafeBase = kEssentialBase | kProtectedBase;
            auto it = m_mortals.find(apActor->formID);
            if (m_needed.count(apActor->formID))
            {
                if (it != m_mortals.end())
                {
                    baseFlags |= it->second.BaseFlags;
                    apActor->flags2 |= it->second.Flags;
                    m_mortals.erase(it);
                }
                return;
            }
            if (it == m_mortals.end())
            {
                if (!(apActor->flags2 & kSafe) && !(baseFlags & kSafeBase))
                    return;
                it = m_mortals.emplace(apActor->formID, Mortal{pNpc->formID, baseFlags & kSafeBase, apActor->flags2 & kSafe}).first;
                spdlog::info("{:X} {} can be killed now", apActor->formID, NameOf(pNpc));
            }
            const bool cIsExposed = m_exposed.count(apActor->formID) != 0 || BattleService::IsHunted(apActor->formID);
            baseFlags = (baseFlags & ~kSafeBase) | (cIsExposed ? 0 : kProtectedBase);
            apActor->flags2 = (apActor->flags2 & ~kSafe) | (cIsExposed ? 0 : static_cast<uint32_t>(Actor::IS_PROTECTED));
        });
}

void NpcTalkService::EndMortals() noexcept
{
    for (const auto& [formId, mortal] : m_mortals)
    {
        if (auto* pNpc = Cast<TESNPC>(TESForm::GetById(mortal.BaseId)))
            pNpc->actorData.actorBaseFlags = (pNpc->actorData.actorBaseFlags & ~(kEssentialBase | kProtectedBase)) | mortal.BaseFlags;
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(formId)))
            pActor->flags2 = (pActor->flags2 & ~static_cast<uint32_t>(Actor::IS_ESSENTIAL | Actor::IS_PROTECTED)) | mortal.Flags;
    }
    m_mortals.clear();
    m_exposed.clear();
    m_needed.clear();
}

void NpcTalkService::StartTalk(Actor* apActor) noexcept
{
    if (Tell(apActor, "is close by", true, true))
    {
        spdlog::info("{:X} feels like talking", apActor->formID);
        m_spokeUp[apActor->formID] = m_lastTalk = Clock::now();
        m_lastListener = apActor->formID; // the player can just answer
    }
}

std::vector<Actor*> NpcTalkService::PeopleAround(float aReach) const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    std::vector<Actor*> people;
    ForEachNear(
        [&](Actor* apActor)
        {
            auto* pExtension = apActor->GetExtension();
            if (people.size() < 12 && pExtension && !pExtension->IsPlayer() && Distance(apActor, pPlayer) < aReach && !apActor->IsInCombat() && !m_smoking.count(apActor->formID) && !m_working.count(apActor->formID) && !m_picking.count(apActor->formID) && !m_listening.count(apActor->formID) &&
                !NameOf(apActor->baseForm).empty() && IsPerson(apActor) && !IsKid(apActor) && !IsAsleep(apActor) && !Native<void*>("GetCurrentScene", nullptr, apActor) &&
                !Native<bool, Actor*>("IsHostileToActor", true, apActor, pPlayer))
                people.push_back(apActor);
        });
    return people;
}

// Someone of this game goes and orders something, or the server is asked whether there is wood to chop or something to forge
bool NpcTalkService::StartDaily() noexcept
{
    const auto cNow = Clock::now();
    std::vector<Actor*> free;
    Actor* pSmith = nullptr;
    for (Actor* pActor : PeopleAround(kLivesNear))
    {
        if (!pSmith && IsIn(pActor, kSmiths))
            pSmith = pActor;
        const auto it = m_worked.find(pActor->formID);
        if (!IsSpokenFor(pActor) && !pActor->GetExtension()->IsRemote() && (it == m_worked.end() || cNow - it->second > kRestsFor) && pActor->GetNiNode() &&
            Native<int32_t>("GetSitState", 0, pActor) == 0)
            free.push_back(pActor);
    }
    const auto ask = [&](Actor* apActor, const char* acpWhat, const char* acpKind, uint32_t aPlace)
    {
        m_workplaces = fmt::format("{}:{:X}", acpKind, aPlace);
        m_worked[apActor->formID] = cNow;
        return Tell(apActor, acpWhat, true);
    };

    const int cFirst = Dice(0, 2);
    for (int i = 0; i < 3; ++i)
    {
        const int cWhat = (cFirst + i) % 3;
        if (cWhat == 0 && pSmith)
        {
            std::vector<Actor*> customers;
            for (Actor* pActor : free)
            {
                if (pActor != pSmith && !IsIn(pActor, kSmiths) && !pActor->IsTemporary() && Distance(pActor, pSmith) < kLivesNear && std::abs(pActor->position.z - pSmith->position.z) < 400.f)
                    customers.push_back(pActor);
            }
            if (customers.empty())
                continue;
            Actor* pCustomer = customers[Dice(0, static_cast<int>(customers.size()) - 1)];
            spdlog::info("{:X} walks to the smith {:X}", pCustomer->formID, pSmith->formID);
            m_working[pCustomer->formID] = {pSmith->formID, true, false, false, cNow, cNow, {}, pCustomer->position.x, pCustomer->position.y};
            return true;
        }
        if (cWhat == 1 && pSmith && std::find(free.begin(), free.end(), pSmith) != free.end())
        {
            if (const uint32_t cForge = FurnitureNear(pSmith, kForges))
                return ask(pSmith, "daily:forge", "forge", cForge);
        }
        if (cWhat == 2)
        {
            std::vector<Actor*> choppers, lumberjacks;
            for (Actor* pActor : free)
            {
                if (Native<bool>("IsGuard", false, pActor) || IsIn(pActor, kSmiths) || IsIn(pActor, kInnkeepers))
                    continue;
                choppers.push_back(pActor);
                if (IsIn(pActor, kLumberjacks))
                    lumberjacks.push_back(pActor);
            }
            const auto& who = lumberjacks.empty() ? choppers : lumberjacks;
            if (who.empty())
                continue;
            Actor* pChopper = who[Dice(0, static_cast<int>(who.size()) - 1)];
            const uint32_t cBlock = FurnitureNear(pChopper, kBlocks);
            const bool cIsTaken = std::any_of(m_working.begin(), m_working.end(), [&](const auto& acWork) { return acWork.second.TargetId == cBlock; });
            if (cBlock && !cIsTaken)
                return ask(pChopper, "daily:chop", "block", cBlock);
        }
    }
    return false;
}

// Somebody who has the time drops by a friend. The helper knows who likes whom and picks one of those in reach.
bool NpcTalkService::StartVisit() noexcept
{
    const auto cNow = Clock::now();
    const std::vector<Actor*> cPeople = PeopleAround(kLivesNear);
    std::vector<std::pair<Actor*, std::string>> visitors;
    for (Actor* pActor : cPeople)
    {
        const auto it = m_worked.find(pActor->formID);
        if (IsSpokenFor(pActor) || pActor->GetExtension()->IsRemote() || !pActor->GetNiNode() || pActor->IsTemporary() ||
            Native<bool>("IsGuard", false, pActor) || IsIn(pActor, kInnkeepers) || (it != m_worked.end() && cNow - it->second < kRestsFor))
            continue;
        std::string names;
        for (Actor* pOther : cPeople)
        {
            const float cAway = Distance(pActor, pOther);
            if (pOther == pActor || cAway < 500.f || cAway > 3500.f || pOther->IsTemporary() || !pOther->GetNiNode() || std::abs(pOther->position.z - pActor->position.z) > 300.f || Native<bool>("IsGuard", false, pOther) || names.size() > 300)
                continue;
            std::string name = NameOf(pOther->baseForm);
            if (name.find_first_of(",|:") == std::string::npos)
                names += (names.empty() ? "" : "|") + name;
        }
        if (!names.empty())
            visitors.emplace_back(pActor, std::move(names));
    }
    if (visitors.empty())
        return false;
    const auto& [pActor, names] = visitors[Dice(0, static_cast<int>(visitors.size()) - 1)];
    m_workplaces = "visit:" + names;
    const bool cIsTold = Tell(pActor, "daily:visit", true);
    m_workplaces.clear();
    return cIsTold;
}

void NpcTalkService::EndShelter(uint32_t aFormId, bool aLetGo) noexcept
{
    if (!m_sheltering.erase(aFormId) || !aLetGo)
        return;
    Actor* pActor = GetNpc(aFormId);
    if (!pActor || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsRemote())
        return;
    LetGo(pActor);
    if (!pActor->IsInCombat())
        NativeVoid("EvaluatePackage", pActor); // back to what they were doing
}

// The game that has them sends some of those who stand in the rain to the closest door, where most houses have a roof
bool NpcTalkService::IsUnderOrders(Actor* apActor) const noexcept
{
    return apActor && (World::Get().ctx().at<BattleService>().IsSoldier(apActor) || ShackleService::IsBound(apActor->formID) || HasFolkOrder(apActor->formID));
}

bool NpcTalkService::IsSpokenFor(Actor* apActor) const noexcept
{
    if (!apActor)
        return true;
    const uint32_t cId = apActor->formID;
    const auto cHidden = m_hidden.find(cId);
    return IsUnderOrders(apActor) || apActor->IsInCombat() || cId == SharedCharacter::GetFollower(0) || m_leading.count(cId) || m_plans.count(cId) || m_working.count(cId) || m_sheltering.count(cId) || m_awake.count(cId) || m_townSides.count(cId) || m_picking.count(cId) ||
           m_question.FormId == cId || m_outing.FormId == cId || (cHidden != m_hidden.end() && cHidden->second.IsAway && cHidden->second.IsHeld);
}

void NpcTalkService::UpdateShelter() noexcept
{
    const Speaks cWhoSays(WalkRules::kRoutine);
    const auto cNow = Clock::now();
    if (cNow < m_nextShelter)
        return;
    m_nextShelter = cNow + 250ms;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cIsOn = s_parts & NotifyNpcsAway::kShelter && m_transport.IsOnline() && pPlayer && pPlayer->parentCell && pPlayer->GetNiNode() && !pPlayer->IsDead();
    const bool cRains = cIsOn && IsOutside(pPlayer) && WeatherNow() == 2;
    if (cRains)
    {
        if (m_rainSince == Clock::time_point{})
            m_rainSince = cNow;
        m_dryAt = {};
    }
    else if (m_dryAt == Clock::time_point{})
        m_dryAt = cNow;
    const bool cIsOver = !cIsOn || (!cRains && cNow - m_dryAt > 15s);
    if (cIsOver)
    {
        m_rainSince = {};
        if (m_sheltering.empty())
        {
            m_wentDry.clear();
            return;
        }
    }

    constexpr float kIsDry = 130.f;
    std::vector<std::pair<uint32_t, bool>> done;
    for (auto& [formId, shelter] : m_sheltering)
    {
        Actor* pActor = GetNpc(formId);
        const bool cIsMine = pActor && pActor->GetNiNode() && pActor->GetExtension() && !pActor->GetExtension()->IsRemote();
        // Those walk the same way and end it themselves
        const bool cHasOtherPlans = m_leading.count(formId) || m_plans.count(formId) || m_working.count(formId) || m_awake.count(formId) || m_question.FormId == formId || m_outing.FormId == formId || SharedCharacter::GetFollower(0) == formId || (pActor && IsUnderOrders(pActor));
        if (!cIsMine || cHasOtherPlans || cIsOver || !pPlayer || !pPlayer->GetNiNode() || pActor->IsInCombat() || m_smoking.count(formId) || !IsOutside(pActor))
        {
            done.emplace_back(formId, !cHasOtherPlans);
            continue;
        }
        if (std::hypot(pActor->position.x - shelter.LastX, pActor->position.y - shelter.LastY) > 60.f)
        {
            shelter.LastX = pActor->position.x;
            shelter.LastY = pActor->position.y;
            shelter.Moved = cNow;
        }
        const float cLeft = std::hypot(pActor->position.x - shelter.X, pActor->position.y - shelter.Y);
        if (!shelter.IsThere && cLeft < kIsDry)
        {
            shelter.IsThere = true;
            spdlog::info("{:X} is out of the rain", formId);
        }
        if ((!shelter.IsThere && cNow - shelter.Moved > 12s) || cNow - shelter.Since > 480s)
        {
            spdlog::info("{:X} has enough of waiting, there {}, {:.0f} left", formId, shelter.IsThere, cLeft);
            done.emplace_back(formId, true);
            continue;
        }
        const float cX = shelter.X - pPlayer->position.x, cY = shelter.Y - pPlayer->position.y;
        const float cSin = std::sin(pPlayer->rotation.z), cCos = std::cos(pPlayer->rotation.z);
        KeepNextTo(pActor, pPlayer, cX * cCos - cY * cSin, cX * cSin + cY * cCos, shelter.Z - pPlayer->position.z, 0.f, 0.f, 0.f, s_catchUp, shelter.IsThere ? kIsDry : 60.f);
    }
    for (const auto& [formId, letGo] : done)
        EndShelter(formId, letGo);

    if (!cRains || cNow - m_rainSince < 20s || cNow < m_nextSeek || m_sheltering.size() >= 8)
        return;
    m_nextSeek = cNow + std::chrono::seconds(Dice(2, 5)); // not all of them in the same second
    Actor* pBest = nullptr;
    TESObjectREFR* pDoor = nullptr;
    float best = 2500.f;
    std::vector<TESObjectREFR*> doors;
    const Vector<FormType> cDoorTypes{FormType::Door};
    for (TESObjectCELL* pCell : CellsAround())
    {
        for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes(cDoorTypes))
        {
            if (pRef && pRef->formID < 0x05000000 && !pRef->IsDisabled() && pRef->extraData.Contains(ExtraDataType::Teleport))
                doors.push_back(pRef);
        }
    }
    for (Actor* pActor : PeopleAround(kLivesNear))
    {
        const uint32_t cFormId = pActor->formID;
        if (IsSpokenFor(pActor) || pActor->GetExtension()->IsRemote() || !pActor->GetNiNode() || !IsOutside(pActor) || m_wentDry.count(cFormId) || m_sheltering.count(cFormId) || HasFolkOrder(cFormId) || m_leading.count(cFormId) || m_plans.count(cFormId) || m_awake.count(cFormId) || m_speakers.count(cFormId) ||
            m_question.FormId == cFormId || m_outing.FormId == cFormId || cFormId == SharedCharacter::GetFollower(0) || Native<bool>("IsGuard", false, pActor) || IsIn(pActor, 0x2BF9A) || IsIn(pActor, 0x2BF9B) || Native<int32_t>("GetSitState", 0, pActor) != 0)
            continue;
        if (cFormId * 2654435761u >> 30 == 0) // a quarter of them don't mind, always the same ones
            continue;
        for (TESObjectREFR* pRef : doors)
        {
            const float cAway = std::hypot(pRef->position.x - pActor->position.x, pRef->position.y - pActor->position.y);
            if (cAway < best && std::abs(pRef->position.z - pActor->position.z) < 350.f)
            {
                best = cAway;
                pBest = pActor;
                pDoor = pRef;
            }
        }
    }
    if (!pBest)
        return;
    // In front of it, next to those who are there already, and never in the way
    const int cAlready = static_cast<int>(std::count_if(m_sheltering.begin(), m_sheltering.end(), [&](const auto& acOther) { return std::hypot(acOther.second.X - pDoor->position.x, acOther.second.Y - pDoor->position.y) < 400.f; }));
    m_wentDry.insert(pBest->formID);
    if (cAlready >= 3)
        return;
    const float cLength = std::max(best, 1.f), cToX = (pBest->position.x - pDoor->position.x) / cLength, cToY = (pBest->position.y - pDoor->position.y) / cLength;
    const float cAside = cAlready == 0 ? 90.f : cAlready == 1 ? -90.f : 170.f;
    Shelter shelter{};
    shelter.X = pDoor->position.x + cToX * 70.f - cToY * cAside;
    shelter.Y = pDoor->position.y + cToY * 70.f + cToX * cAside;
    shelter.Z = pDoor->position.z;
    shelter.LastX = pBest->position.x;
    shelter.LastY = pBest->position.y;
    shelter.Since = shelter.Moved = cNow;
    m_sheltering[pBest->formID] = shelter;
    spdlog::info("{:X} gets out of the rain, to the door {:X}, {:.0f} away", pBest->formID, pDoor->formID, best);
}

// Everybody near a town who lies there dead, whoever they were, except the ones the game itself has lying around: those the server
// leaves where they are, and nobody comes for them a second time
void NpcTalkService::UpdateBearers() noexcept
{
    constexpr uint32_t kTamriel = 0x3C;
    constexpr auto kLiesFor = 60s, kKneels = 8s, kTakenAtLast = 45s, kNextOne = 50s, kNotAgain = 900s;
    constexpr float kWalksOff = 500.f; // then it goes with them, soon they are too far away for the server
    constexpr float kIsThere = 700.f; // from the middle of the place
    const auto cNow = Clock::now();
    if (cNow < m_nextLying)
        return;
    m_nextLying = cNow + 1s;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const TESWorldSpace* pWorldSpace = pMe ? pMe->GetWorldSpace() : nullptr;
    if (!(s_moreParts & NotifyNpcsAway::kCarriesDead) || !m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || !pWorldSpace || pWorldSpace->formID != kTamriel)
    {
        m_bearers.clear();
        m_lying.clear();
        return;
    }

    for (auto it = m_bearers.begin(); it != m_bearers.end();)
    {
        Actor* pActor = GetNpc(it->first);
        Actor* pBody = Cast<Actor>(TESForm::GetById(it->second.BodyId));
        if (!pActor || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsInCombat() || !pBody || !pBody->IsDead())
        {
            it = m_bearers.erase(it);
            continue;
        }
        if (!it->second.IsUp && cNow - it->second.Since > kKneels)
        {
            it->second.IsUp = true;
            BSFixedString name("IdleForceDefaultState");
            pActor->SendAnimationEvent(&name);
            NativeVoid("EvaluatePackage", pActor);
        }
        // Not while the player looks at it, it would be gone before their eyes
        const float cX = pBody->position.x - pMe->position.x, cY = pBody->position.y - pMe->position.y, cAway = std::max(std::hypot(cX, cY), 1.f);
        const bool cIsWatched = (cX * std::sin(pMe->rotation.z) + cY * std::cos(pMe->rotation.z)) / cAway > 0.6f && cAway < 4000.f;
        if (it->second.IsUp && (!cIsWatched || Distance(pActor, pBody) > kWalksOff || cNow - it->second.Since > kTakenAtLast))
        {
            if (const auto cBodyId = ServerIdOf(pBody))
                Report(it->first, fmt::format("carry:{}", *cBodyId));
            m_lying[pBody->formID] = cNow + kNotAgain;
            it = m_bearers.erase(it);
            continue;
        }
        ++it;
    }

    std::unordered_map<uint32_t, Clock::time_point> lying;
    Actor* pNext = nullptr;
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || !pActor->IsDead() || !pActor->baseForm || pActor->IsTemporary() || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsPlayer() || !IsPerson(pActor) || IsFrom(pActor, "TogetherDragonborn.esp") || IsFrom(pActor, "TogetherBattles.esp"))
            continue;
        const RestingPlace* pPlace = RestingPlace::Of(pActor->position.x, pActor->position.y);
        if (!pPlace || std::hypot(pActor->position.x - static_cast<float>(pPlace->X), pActor->position.y - static_cast<float>(pPlace->Y)) < kIsThere)
            continue;
        const auto cKnown = m_lying.find(pActor->formID);
        const auto cFrom = lying[pActor->formID] = cKnown != m_lying.end() ? cKnown->second : cNow + kLiesFor;
        if (!pNext && cNow > cFrom)
            pNext = pActor;
    }
    for (const auto& [formId, from] : m_lying) // out of sight for a moment
    {
        if (from > cNow + kLiesFor)
            lying.emplace(formId, from);
    }
    m_lying = std::move(lying);
    if (!pNext || !m_bearers.empty() || cNow < m_nextBearer || pMe->IsInCombat() || pMe->IsDead() || !m_speakers.empty())
        return;
    m_nextBearer = cNow + 10s;
    if (std::any_of(m_working.begin(), m_working.end(), [&](const auto& acWork) { return acWork.second.TargetId == pNext->formID; }))
        return; // somebody mourns there
    StartBearer(pNext);
    if (std::any_of(m_working.begin(), m_working.end(), [](const auto& acWork) { return acWork.second.IsBearer; }))
        m_nextBearer = cNow + kNextOne;
}

void NpcTalkService::StartBearer(Actor* apBody) noexcept
{
    constexpr float kComesFrom = 2500.f, kGuardsFirst = 0.6f, kSameFloor = 300.f;
    const auto cNow = Clock::now();
    Actor* pBest = nullptr;
    float best = kComesFrom;
    for (Actor* pActor : PeopleAround(kLivesNear))
    {
        const float cAway = Distance(pActor, apBody) * (Native<bool>("IsGuard", false, pActor) ? kGuardsFirst : 1.f);
        if (cAway >= best || IsUnderOrders(pActor) || m_working.count(pActor->formID) || pActor->GetExtension()->IsRemote() || !pActor->GetNiNode() || pActor->IsTemporary() || m_leading.count(pActor->formID) || m_plans.count(pActor->formID) || pActor->formID == SharedCharacter::GetFollower(0) || IsFrom(pActor, "TogetherDragonborn.esp") ||
            std::abs(pActor->position.z - apBody->position.z) > kSameFloor)
            continue;
        best = cAway;
        pBest = pActor;
    }
    if (!pBest)
        return;
    EndShelter(pBest->formID, false);
    Work work{};
    work.TargetId = apBody->formID;
    work.IsBearer = true;
    work.Since = work.Moved = cNow;
    work.X = pBest->position.x;
    work.Y = pBest->position.y;
    m_working[pBest->formID] = work;
    spdlog::info("{:X} goes to carry {:X} away", pBest->formID, apBody->formID);
}

// Somebody with a name has just been killed, and when it's quiet again one of those around goes there
void NpcTalkService::UpdateBodies() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextBodies)
        return;
    m_nextBodies = cNow + 1s;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kGrief) || !m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode())
    {
        m_bodies.clear();
        m_seenAlive.clear();
        return;
    }
    if (m_seenAlive.size() > 512)
        m_seenAlive.clear();
    constexpr uint32_t kUnique = 1 << 5;
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == pMe || !pActor->baseForm || pActor->IsTemporary() || !pActor->GetExtension() || pActor->GetExtension()->IsPlayer())
            continue;
        if (!pActor->IsDead())
        {
            const auto* pNpc = Cast<TESNPC>(pActor->baseForm);
            if (pNpc && pNpc->actorData.actorBaseFlags & kUnique && IsPerson(pActor) && !IsKid(pActor))
                m_seenAlive.insert(pActor->formID);
        }
        else if (m_seenAlive.erase(pActor->formID) && NameOf(pActor->baseForm) != "Dragonborn")
        {
            const auto it = m_struck.find(pActor->formID);
            m_bodies.push_back({pActor->formID, it != m_struck.end() && cNow - it->second < 20s, cNow});
        }
    }
    while (!m_bodies.empty() && (cNow - m_bodies.front().At > 150s || m_bodies.size() > 6))
        m_bodies.pop_front();
    if (m_bodies.empty() || cNow < m_nextMourner || pMe->IsInCombat() || pMe->IsDead() || !m_speakers.empty())
        return;

    for (const auto& body : m_bodies)
    {
        Actor* pBody = Cast<Actor>(TESForm::GetById(body.FormId));
        if (cNow - body.At < 12s || !pBody || !pBody->GetNiNode() || !pBody->IsDead())
            continue;
        Actor* pBest = nullptr;
        float best = 2200.f;
        for (Actor* pActor : PeopleAround(kLivesNear))
        {
            const float cAway = Distance(pActor, pBody);
            if (cAway >= best || IsUnderOrders(pActor) || m_working.count(pActor->formID) || pActor->GetExtension()->IsRemote() || !pActor->GetNiNode() || pActor->IsTemporary() || m_leading.count(pActor->formID) || m_plans.count(pActor->formID) || pActor->formID == SharedCharacter::GetFollower(0) ||
                Native<bool>("IsGuard", false, pActor) || std::abs(pActor->position.z - pBody->position.z) > 300.f)
                continue;
            best = cAway;
            pBest = pActor;
        }
        if (!pBest)
            continue;
        EndShelter(pBest->formID, false);
        Work work{};
        work.TargetId = body.FormId;
        work.IsMourner = true;
        work.Since = work.Moved = cNow;
        work.X = pBest->position.x;
        work.Y = pBest->position.y;
        m_working[pBest->formID] = work;
        m_nextMourner = cNow + 240s;
        spdlog::info("{:X} goes to {:X}, who was killed", pBest->formID, body.FormId);
        return;
    }
}

// People who sit in another player's game: Skyrim doesn't pass the move on, so it's done here as well, once they are on their chair
void NpcTalkService::UpdatePosed() noexcept
{
    const auto cNow = Clock::now();
    if (m_posed.empty() || cNow < m_nextPosed)
        return;
    m_nextPosed = cNow + 250ms;
    for (auto it = m_posed.begin(); it != m_posed.end();)
    {
        Posed& posed = it->second;
        Actor* pActor = GetNpc(it->first);
        if (!pActor || !pActor->GetNiNode() || !pActor->GetExtension() || (!posed.HasBegun && cNow - posed.Since > 45s))
        {
            it = m_posed.erase(it);
            continue;
        }
        const bool cIsMine = !pActor->GetExtension()->IsRemote();
        const float cMoved = std::hypot(pActor->position.x - posed.X, pActor->position.y - posed.Y);
        if (cIsMine || (posed.HasBegun && (cMoved > 60.f || pActor->IsInCombat())))
        {
            if (posed.HasBegun)
                StandUp(pActor);
            it = m_posed.erase(it);
            continue;
        }
        if (!posed.HasBegun)
        {
            if (cMoved > 25.f)
            {
                posed.X = pActor->position.x;
                posed.Y = pActor->position.y;
                posed.Still = cNow;
            }
            else if (cNow - posed.Still > 700ms)
            {
                const TESObjectREFR* pSeat = SeatNear(pActor);
                if (pSeat && std::hypot(pSeat->position.x - pActor->position.x, pSeat->position.y - pActor->position.y) < 40.f)
                {
                    BSFixedString name("IdleChairFrontEnter");
                    posed.HasBegun = pActor->SendAnimationEvent(&name);
                    spdlog::info("{:X} sits down in another game, here too: {}", it->first, posed.HasBegun);
                }
                posed.Still = cNow; // again in a moment if it got lost
            }
        }
        ++it;
    }
}

// Off the seat and back to the floor, from on top of a chair they never get down
void StepOff(Actor* apActor, const NiPoint3& acStood) noexcept
{
    if (apActor->GetExtension() && !apActor->GetExtension()->IsRemote() && std::hypot(acStood.x - apActor->position.x, acStood.y - apActor->position.y) < 350.f)
        apActor->ForcePosition(acStood);
}

void NpcTalkService::UpdateWork() noexcept
{
    const Speaks cWhoSays(WalkRules::kRoutine);
    UpdatePosed();
    const auto cNow = Clock::now();
    for (const auto& [formId, seated] : m_working) // every frame, the chair pushes them away
    {
        if (!seated.IsSeat || !seated.HasBegun || !seated.IsPlaying || cNow - seated.Moved < 2500ms)
            continue;
        Actor* pSeated = GetNpc(formId);
        const auto* pSeat = Cast<TESObjectREFR>(TESForm::GetById(seated.TargetId));
        if (pSeat && pSeated && pSeated->GetNiNode() && pSeated->GetExtension() && !pSeated->GetExtension()->IsRemote() && !pSeated->IsInCombat())
            KeepOnSeat(pSeated, pSeat);
    }
    if (m_working.empty() || cNow < m_nextWork)
        return;
    m_nextWork = cNow + 250ms;
    for (auto it = m_working.begin(); it != m_working.end();)
    {
        auto& work = it->second;
        const Speaks cAsked(work.IsSeat ? WalkRules::kSaid : WalkRules::kRoutine); // a seat a player asked for counts as their word
        Actor* pActor = GetNpc(it->first);
        PlayerCharacter* pPlayer = PlayerCharacter::Get();
        auto* pTarget = Cast<TESObjectREFR>(TESForm::GetById(work.TargetId));
        Actor* pSmith = work.IsVisit ? GetNpc(work.TargetId) : nullptr;
        const bool cIsHere = pActor && pActor->GetNiNode() && pActor->GetExtension() && !pActor->GetExtension()->IsRemote() && pPlayer && pPlayer->GetNiNode() && pTarget && (!work.IsVisit || (pSmith && pSmith->GetNiNode()));
        const float cLeft = cIsHere ? std::hypot(pTarget->position.x - pActor->position.x, pTarget->position.y - pActor->position.y) : 0.f;
        const bool cIsBusy = cIsHere && (pActor->IsInCombat() || m_leading.count(it->first) || m_plans.count(it->first) || (SharedCharacter::GetFollower(0) == it->first && !work.IsSeat) || (!work.IsSeat && IsUnderOrders(pActor)));

        if (work.HasBegun)
        {
            const bool cSits = cIsHere && Native<int32_t>("GetSitState", 0, pActor) != 0;
            if (cIsHere && !cIsBusy && !cSits && !work.IsPlaying && !work.IsSeat && cNow - work.Began > 5s)
            {
                const uint32_t cKind = pTarget->baseForm ? pTarget->baseForm->formID : 0;
                BSFixedString name(kBlocks.count(cKind) ? "IdleWoodChopStart" : cKind == kAnvil ? "IdleBlackSmithingEnterStart" : "IdleBlackSmithForgeEnter");
                work.IsPlaying = true;
                spdlog::info("{:X} doesn't use {:X}, animation {}", it->first, work.TargetId, pActor->SendAnimationEvent(&name));
            }
            if (cIsHere && !cIsBusy && work.IsSeat && !cSits && !work.IsPlaying && cNow - work.Moved > 1500ms) // the first try often gets lost
            {
                work.Moved = cNow;
                if (cNow - work.Began > 4s)
                    NativeVoid<bool>("SetRestrained", pActor, true);
                BSFixedString name("IdleChairFrontEnter");
                work.IsPlaying = pActor->SendAnimationEvent(&name); // the sitting state mostly stays 0, though they sit
                spdlog::info("{:X} sits down: {}", it->first, work.IsPlaying);
            }
            if (cIsHere && !cIsBusy && work.IsSeat && (cSits || (work.IsPlaying && cNow - work.Moved > 2500ms)))
            {
                pActor->flags |= kNothingPushes; // not before: without the floor the move breaks off
                KeepOnSeat(pActor, pTarget);
            }
            if (cIsHere && work.IsSeat && cSits && !work.IsPlaying)
            {
                work.IsPlaying = true;
                spdlog::info("{:X} sits, at {:.0f} {:.0f} {:.0f}", it->first, pActor->position.x, pActor->position.y, pActor->position.z);
            }
            if (cIsHere && !cIsBusy && cNow - work.Began < (work.IsSeat ? kSitsFor : kWorksFor) && !(work.IsSeat && !cSits && !work.IsPlaying && cNow - work.Began > 8s))
            {
                ++it;
                continue;
            }
            if (work.IsSeat && pActor && pActor->GetNiNode())
            {
                FreeSeat(pActor);
                if (cSits || work.IsPlaying) // also for a fight, or they stay in the pose
                    StandUp(pActor);
                StepOff(pActor, work.Stood);
                if (cIsHere && !pActor->IsInCombat())
                    NativeVoid("EvaluatePackage", pActor);
            }
            else if (cIsHere && !pActor->IsInCombat() && (cSits || work.IsPlaying) && cLeft < 300.f)
            {
                BSFixedString name("IdleChairExitStart");
                pActor->SendAnimationEvent(&name);
                NativeVoid("EvaluatePackage", pActor);
            }
            spdlog::info("{:X} is done working, sat {}", it->first, cSits);
            m_worked[it->first] = cNow;
            it = m_working.erase(it);
            continue;
        }

        if (cIsHere && (UI::Get()->IsGamePaused() || std::hypot(pActor->position.x - work.X, pActor->position.y - work.Y) > 60.f))
        {
            work.Moved = cNow;
            work.X = pActor->position.x;
            work.Y = pActor->position.y;
        }
        if (UI::Get()->IsGamePaused())
            work.Since = cNow;
        const bool cIsStuck = cNow - work.Moved > 12s;
        const bool cIsThere = cIsHere && cLeft < (work.IsVisit ? 230.f : cIsStuck ? 300.f : 150.f);
        if (!cIsHere || cIsBusy || cIsThere || cIsStuck || cNow - work.Since > kWalksAtMost)
        {
            if (pActor && pActor->GetNiNode() && pActor->GetExtension() && !pActor->GetExtension()->IsRemote())
                LetGo(pActor);
            spdlog::info("{:X} walked to {:X}, there {}, stuck {}, {} left", it->first, work.TargetId, cIsThere, cIsStuck, cLeft);
            if (cIsThere && !cIsBusy && !work.IsVisit && !work.IsMourner && !work.IsBearer)
            {
                work.HasBegun = true;
                work.Began = cNow;
                if (work.IsSeat)
                {
                    work.Stood = pActor->position;
                    TakeSeat(pActor, pTarget);
                    work.Moved = cNow - 500ms;
                }
                else
                    pTarget->Activate(pActor, 0, nullptr, 0, 1);
                ++it;
                continue;
            }
            const bool cIsMourner = work.IsMourner, cIsSocial = work.IsSocial, cIsBearer = work.IsBearer;
            const uint32_t cWorkerId = it->first;
            const uint32_t cTargetId = work.TargetId;
            const bool cOrders = cIsThere && !cIsBusy && pSmith && !pSmith->IsInCombat();
            m_worked[it->first] = cNow;
            it = m_working.erase(it);
            if (cIsBearer)
            {
                if (cIsThere && !cIsBusy)
                {
                    m_bearers[cWorkerId] = {cTargetId, cNow};
                    BSFixedString name("IdleKneeling");
                    spdlog::info("{:X} kneels at the body of {:X}: {}", cWorkerId, cTargetId, pActor->SendAnimationEvent(&name));
                }
            }
            else if (cIsMourner)
            {
                const auto cBody = std::find_if(m_bodies.begin(), m_bodies.end(), [&](const Body& acBody) { return acBody.FormId == cTargetId; });
                if (cIsThere && !cIsBusy && cBody != m_bodies.end())
                {
                    m_notice = "mourns";
                    m_body = NameOf(pTarget->baseForm);
                    std::replace(m_body.begin(), m_body.end(), ',', ' ');
                    m_isBodyMine = cBody->IsByMe;
                    StartTalk(pActor);
                    m_notice.clear();
                    m_body.clear();
                    m_bodies.erase(cBody);
                }
            }
            else if (cOrders && cIsSocial)
            {
                m_workplaces.clear();
                Tell(pActor, "daily:visit", true, false, pSmith);
            }
            else if (cOrders)
            {
                const uint32_t cForge = FurnitureNear(pSmith, kForges);
                m_workplaces = cForge ? fmt::format("forge:{:X}", cForge) : std::string();
                Tell(pActor, "daily:order", true, false, pSmith);
            }
            continue;
        }
        if (work.IsVisit) // right in front of them
            KeepNextTo(pActor, pSmith, 0.f, 120.f, 0.f, 0.f, 0.f, 180.f, s_catchUp, 60.f);
        else
        {
            // As in UpdateLead: the place as seen from the player
            const float cX = pTarget->position.x - pPlayer->position.x, cY = pTarget->position.y - pPlayer->position.y;
            const float cSin = std::sin(pPlayer->rotation.z), cCos = std::cos(pPlayer->rotation.z);
            KeepNextTo(pActor, pPlayer, cX * cCos - cY * cSin, cX * cSin + cY * cCos, pTarget->position.z - pPlayer->position.z, 0.f, 0.f, 0.f, s_catchUp, 60.f);
        }
        ++it;
    }
}

// Two people who stand together, close enough for the player to overhear them
// Fists only: takes away what they have in their hands, and remembers it for afterwards
static void BrawlDisarm(Actor* apActor, std::vector<uint32_t>& aHeld) noexcept
{
    constexpr uint32_t kBareHands = 0x1F4;
    for (const uint32_t cHand : {0u, 1u})
    {
        TESForm* pHeld = apActor->GetEquippedWeapon(cHand);
        if (!pHeld || pHeld->formType != FormType::Weapon || pHeld->formID == kBareHands)
            continue;
        if (std::find(aHeld.begin(), aHeld.end(), pHeld->formID) == aHeld.end())
            aHeld.push_back(pHeld->formID);
        NativeVoid("UnequipItem", apActor, pHeld, true, true); // and keeps them from taking it again
    }
}

// The other way round, so they end with what they had at first
static void BrawlRearm(Actor* apActor, std::vector<uint32_t>& aHeld) noexcept
{
    for (auto it = aHeld.rbegin(); it != aHeld.rend(); ++it)
    {
        if (TESForm* pHeld = TESForm::GetById(*it))
            NativeVoid("EquipItem", apActor, pHeld, false, true);
    }
    aHeld.clear();
}

// A staff or a spell in either hand
static bool BrawlHasMagic(Actor* apActor) noexcept
{
    const int32_t cLeft = Native<int32_t, int32_t>("GetEquippedItemType", 0, apActor, 0), cRight = Native<int32_t, int32_t>("GetEquippedItemType", 0, apActor, 1);
    return cLeft == 8 || cLeft == 9 || cRight == 8 || cRight == 9;
}

static float BrawlHealth(Actor* apActor) noexcept
{
    return apActor->GetActorValue(ActorValueInfo::kHealth) / std::max(apActor->GetActorPermanentValue(ActorValueInfo::kHealth), 1.f);
}


// Two NPCs who can't stand each other go at it with their fists. Every game in range hears of it. The one that has both of them
// makes them fight, and whichever has one of them later on makes that one stop.
void NpcTalkService::BrawlStart(Actor* apOne, Actor* apOther) noexcept
{
    if (!(s_parts & NotifyNpcsAway::kTies) || !apOther || apOne == apOther || !m_brawls.empty())
        return;
    const std::set<uint32_t> cNeeded = PeopleInQuests();
    const auto cCant = [&](Actor* apActor) -> const char*
    {
        const auto* pExtension = apActor->GetExtension();
        if (!pExtension || pExtension->IsPlayer() || !IsPerson(apActor) || IsKid(apActor))
            return "not someone who fights";
        if (!apActor->GetNiNode() || apActor->IsDead() || apActor->IsInCombat() || IsAsleep(apActor) || Native<void*>("GetCurrentScene", nullptr, apActor))
            return "busy";
        if (Native<bool>("IsGuard", false, apActor) || SharedCharacter::GetFollower(0) == apActor->formID || Native<bool>("IsPlayerTeammate", false, apActor))
            return "a guard or a companion";
        if (cNeeded.count(apActor->formID))
            return "needed by a quest";
        if (m_plans.count(apActor->formID) || m_leading.count(apActor->formID) || m_working.count(apActor->formID) || m_smoking.count(apActor->formID) || m_question.FormId == apActor->formID || m_outing.FormId == apActor->formID)
            return "doing something else";
        if (BrawlHasMagic(apActor) || BrawlHealth(apActor) < 0.7f)
            return "a mage or hurt";
        return nullptr;
    };
    const char* cpWhy = cCant(apOne);
    if (!cpWhy)
        cpWhy = cCant(apOther);
    if (!cpWhy && Distance(apOne, apOther) > 700.f)
        cpWhy = "too far apart";
    if (cpWhy)
    {
        spdlog::info("{:X} and {:X} don't fight: {}", apOne->formID, apOther->formID, cpWhy);
        return;
    }
    Brawl brawl{};
    brawl.IsForMe = BrawlIsMine(apOne) && BrawlIsMine(apOther);
    brawl.Since = Clock::now();
    brawl.Sides[0].FormId = apOne->formID;
    brawl.Sides[1].FormId = apOther->formID;
    m_brawls.push_back(std::move(brawl));
    spdlog::info("{:X} and {:X} have a fistfight, {}", apOne->formID, apOther->formID, m_brawls.back().IsForMe ? "from here" : "from another game");
}

void NpcTalkService::BrawlUpdate() noexcept
{
    constexpr auto kFightsFor = 25s, kCalmsDown = 6s;
    constexpr float kHasEnough = 0.5f;
    const auto cNow = Clock::now();
    if (m_brawls.empty() || cNow < m_nextBrawl)
        return;
    m_nextBrawl = cNow + 200ms;
    Brawl& brawl = m_brawls.front(); // one at a time
    Actor* const pSides[2] = {GetNpc(brawl.Sides[0].FormId), GetNpc(brawl.Sides[1].FormId)};
    if (!pSides[0] || !pSides[1] || !pSides[0]->GetNiNode() || !pSides[1]->GetNiNode() || !m_transport.IsOnline())
    {
        BrawlClear();
        return;
    }

    auto& crimes = m_world.ctx().at<OwnCrimesService>();
    if (!brawl.IsOver)
    {
        std::string why = cNow - brawl.Since > kFightsFor ? "long enough" : "";
        for (int i = 0; i < 2; ++i)
        {
            Actor *pActor = pSides[i], *pOther = pSides[1 - i];
            auto& side = brawl.Sides[i];
            side.Health = BrawlHealth(pActor);
            if (pActor->IsDead() || side.Health < kHasEnough)
                why = "one has enough";
            else if (BrawlHasMagic(pActor))
                why = "magic";
            else if (Actor* pTarget = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr; pTarget && pTarget != pOther)
                why = "someone else is in it";
            if (!BrawlIsMine(pActor))
                continue;
            if (!side.MadeSafe && !(pActor->flags2 & (Actor::IS_ESSENTIAL | Actor::IS_PROTECTED))) // nobody dies of it
            {
                pActor->flags2 |= Actor::IS_PROTECTED;
                side.MadeSafe = true;
            }
            BrawlDisarm(pActor, side.Held);
            if (side.Held.size() > 4)
                why = "too many weapons";
        }
        const bool cAreMine = BrawlIsMine(pSides[0]) && BrawlIsMine(pSides[1]);
        if (why.empty() && brawl.IsForMe && cAreMine)
        {
            for (int i = 0; i < 2; ++i)
            {
                crimes.OnHired(pSides[i]->formID); // both stay with this game
                if (cNow < brawl.Sides[i].NextBlow || (pSides[i]->IsInCombat() && pSides[i]->GetCombatTarget() == pSides[1 - i]))
                    continue;
                brawl.Sides[i].NextBlow = cNow + 1s;
                LetGo(pSides[i]);
                pSides[i]->StartCombat(pSides[1 - i]);
                brawl.HasBegun = true;
            }
        }
        if (!why.empty())
        {
            brawl.IsOver = true;
            brawl.Since = cNow;
            spdlog::info("The fistfight of {:X} and {:X} is over: {}, {:.2f} and {:.2f}", pSides[0]->formID, pSides[1]->formID, why, brawl.Sides[0].Health, brawl.Sides[1].Health);
        }
    }

    // Nobody joins in, and afterwards they leave each other alone
    ForEachNear(
        [&](Actor* apActor)
        {
            Actor* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
            const auto* pExtension = apActor->GetExtension();
            const bool cIsSide = apActor == pSides[0] || apActor == pSides[1];
            // Afterwards they also let go of whoever stepped in between, but not of a player, an animal or a bandit
            const bool cLetsGo = cIsSide && brawl.IsOver && pTarget && pTarget != PlayerCharacter::Get() && pTarget->GetExtension() && !pTarget->GetExtension()->IsPlayer() && IsPerson(pTarget) &&
                                 !Native<bool, Actor*>("IsHostileToActor", false, pTarget, PlayerCharacter::Get());
            if ((!cLetsGo && pTarget != pSides[0] && pTarget != pSides[1]) || !pExtension || pExtension->IsPlayer() || !BrawlIsMine(apActor) || !IsPerson(apActor) || (cIsSide && !brawl.IsOver) ||
                Native<bool, Actor*>("IsHostileToActor", false, apActor, PlayerCharacter::Get())) // bandits don't ask what's going on
                return;
            apActor->StopCombat();
            NativeVoid("StopCombatAlarm", apActor);
        });
    if (!brawl.IsOver || cNow - brawl.Since < kCalmsDown)
        return;

    if (brawl.IsForMe && brawl.HasBegun)
    {
        const float cApart = brawl.Sides[0].Health - brawl.Sides[1].Health;
        const int cWinner = cApart < 0.f ? 1 : 0;
        if (!pSides[cWinner]->IsDead())
            Report(pSides[cWinner]->formID, fmt::format("brawl:{}:{}", std::abs(cApart) < 0.08f ? "draw" : "won", NameOf(pSides[1 - cWinner]->baseForm)));
    }
    BrawlClear();
}

void NpcTalkService::BrawlClear() noexcept
{
    for (Brawl& brawl : m_brawls)
    {
        for (auto& side : brawl.Sides)
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(side.FormId));
            if (!pActor)
                continue;
            if (side.MadeSafe)
                pActor->flags2 &= ~static_cast<uint32_t>(Actor::IS_PROTECTED);
            if (pActor->IsDead())
                continue;
            const bool cIsHere = pActor->GetNiNode() != nullptr;
            if (cIsHere && !brawl.IsOver && BrawlIsMine(pActor) && pActor->IsInCombat())
                pActor->StopCombat();
            BrawlRearm(pActor, side.Held); // also when their place is gone already: they were kept from taking it again
            if (cIsHere && BrawlIsMine(pActor))
                NativeVoid("EvaluatePackage", pActor);
        }
    }
    m_brawls.clear();
}

// Somebody who could have a fistfight with a player right now
bool NpcTalkService::CanFist(Actor* apActor) const noexcept
{
    const auto* pExtension = apActor->GetExtension();
    return pExtension && !pExtension->IsPlayer() && IsPerson(apActor) && !IsKid(apActor) && apActor->GetNiNode() && !apActor->IsDead() && !apActor->IsInCombat() && !IsAsleep(apActor) &&
           NameOf(apActor->baseForm) != "Dragonborn" && !Native<bool>("IsGuard", false, apActor) && !Native<void*>("GetCurrentScene", nullptr, apActor) && !BrawlHasMagic(apActor) && BrawlHealth(apActor) >= 0.6f &&
           !m_plans.count(apActor->formID) && !m_leading.count(apActor->formID) && m_question.FormId != apActor->formID && m_outing.FormId != apActor->formID &&
           std::none_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.FormId == apActor->formID; }) &&
           std::none_of(m_brawls.begin(), m_brawls.end(), [&](const Brawl& acBrawl) { return acBrawl.Sides[0].FormId == apActor->formID || acBrawl.Sides[1].FormId == apActor->formID; });
}

std::string NpcTalkService::FistTraits(Actor* apActor) const noexcept
{
    if (std::any_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.FormId == apActor->formID && acFists.IsForMe && !acFists.IsOver; }))
        return "fistfight,";
    return CanFist(apActor) && BrawlHealth(PlayerCharacter::Get()) >= 0.5f ? "fistsok," : "";
}

// Every game in range hears of it. The one of the player who fights runs the NPC, the others only keep their own people out of it.
void NpcTalkService::FistsStart(Actor* apActor, Actor* apPlayer) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const bool cIsForMe = apPlayer == pMe;
    if (!apPlayer || apPlayer->IsDead() || !CanFist(apActor) || Distance(apActor, apPlayer) > 1000.f || std::any_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.PlayerId == apPlayer->formID; }))
    {
        spdlog::info("{:X} can't have a fistfight now", apActor->formID);
        if (apPlayer)
            Refused(apActor, apPlayer, "fists", apPlayer->IsDead() ? "they are in no state to fight" : apActor->IsInCombat() ? "you are in a real fight" : Distance(apActor, apPlayer) > 1000.f ? "they are too far away" : "this is no moment for a fistfight");
        return;
    }
    Fists fists{};
    fists.FormId = apActor->formID;
    fists.PlayerId = apPlayer->formID;
    fists.IsForMe = cIsForMe;
    fists.Since = Clock::now();
    fists.NextBlow = fists.Since + 2s; // time to put the weapons away
    if (cIsForMe)
    {
        fists.Bounty = Bounty(CrimeFactionOf(apActor));
        for (const uint32_t cHand : {0u, 1u})
        {
            TESForm* pHeld = pMe->GetEquippedWeapon(cHand);
            if (pHeld && pHeld->formType == FormType::Weapon && pHeld->formID != 0x1F4)
            {
                if (std::find(fists.MyHeld.begin(), fists.MyHeld.end(), pHeld->formID) == fists.MyHeld.end())
                    fists.MyHeld.push_back(pHeld->formID);
                NativeVoid("UnequipItem", pMe, pHeld, false, true); // they can take it again, that's their decision
            }
            if (TESForm* pSpell = Native<TESForm*, int32_t>("GetEquippedSpell", nullptr, pMe, static_cast<int32_t>(cHand)))
                NativeVoid("UnequipSpell", pMe, pSpell, static_cast<int32_t>(cHand));
        }
    }
    spdlog::info("{:X} and player {:X} have a fistfight, {}", apActor->formID, apPlayer->formID, cIsForMe ? "from here" : "from another game");
    m_fists.push_back(std::move(fists));
}

void NpcTalkService::FistsUpdate() noexcept
{
    constexpr auto kFightsFor = 90s, kCalmsDown = 6s, kPutsAway = 4s;
    constexpr float kHasEnough = 0.35f, kPlayerHasEnough = 0.3f;
    const auto cNow = Clock::now();
    if (m_fists.empty() || cNow < m_nextFists)
        return;
    m_nextFists = cNow + 200ms;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    auto& crimes = m_world.ctx().at<OwnCrimesService>();
    for (size_t i = 0; i < m_fists.size();)
    {
        Fists& fists = m_fists[i];
        Actor* pActor = GetNpc(fists.FormId);
        Actor* pPlayer = fists.IsForMe ? static_cast<Actor*>(pMe) : Cast<Actor>(TESForm::GetById(fists.PlayerId));
        const bool cIsHere = pActor && pActor->GetNiNode() && pPlayer && pPlayer->parentCell && pPlayer->GetNiNode() && m_transport.IsOnline();
        const bool cIsMine = cIsHere && BrawlIsMine(pActor);
        bool isReal = false; // somebody took a weapon after all
        if (cIsHere && !fists.IsOver)
        {
            const float cHealth = BrawlHealth(pActor), cPlayerHealth = BrawlHealth(pPlayer);
            if (cIsMine)
            {
                if (!fists.MadeSafe && !(pActor->flags2 & Actor::IS_ESSENTIAL)) // a player's fist can kill somebody who is only protected
                {
                    pActor->flags2 |= Actor::IS_ESSENTIAL;
                    fists.MadeSafe = true;
                }
                BrawlDisarm(pActor, fists.Held);
            }
            const char* cpWhy = nullptr;
            if (pPlayer->IsDead() || cPlayerHealth < kPlayerHasEnough)
                cpWhy = "lost", fists.cpEnd = "has had enough. You won the fistfight you both wanted, nobody is badly hurt, and it's over";
            else if (cHealth < kHasEnough)
                cpWhy = "won", fists.cpEnd = "has just beaten you in the fistfight you both wanted. You've had enough, nobody is badly hurt, and it's over";
            else if (cNow - fists.Since > kFightsFor)
                cpWhy = "long enough", fists.cpEnd = "is as tired as you are. The fistfight you both wanted ends without a winner";
            else if (Distance(pActor, pPlayer) > 2000.f)
                cpWhy = "ran off", fists.cpEnd = "ran away from the fistfight you both wanted";
            else if (Actor* pTarget = cIsMine && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr; pTarget && pTarget != pPlayer)
                cpWhy = "someone else is in it";
            else if (fists.IsForMe && cNow - fists.Since > kPutsAway && pMe->actorState.IsWeaponDrawn())
            {
                const TESForm* const pHands[2] = {pMe->GetEquippedWeapon(0), pMe->GetEquippedWeapon(1)};
                isReal = BrawlHasMagic(pMe) || std::any_of(std::begin(pHands), std::end(pHands), [](const TESForm* apHeld) { return apHeld && apHeld->formType == FormType::Weapon && apHeld->formID != 0x1F4; });
            }
            if (cpWhy)
            {
                spdlog::info("The fistfight of {:X} and player {:X} is over: {}, {:.2f} and {:.2f}", fists.FormId, fists.PlayerId, cpWhy, cHealth, cPlayerHealth);
                fists.IsOver = true;
                fists.Since = cNow;
                crimes.OnPeace(fists.FormId);
            }
            else if (fists.IsForMe && !isReal)
            {
                crimes.OnHired(fists.FormId); // stays with this game
                if (cIsMine && cNow >= fists.NextBlow && !(pActor->IsInCombat() && pActor->GetCombatTarget() == pPlayer))
                {
                    fists.NextBlow = cNow + 1s;
                    LetGo(pActor);
                    pActor->StartCombat(pPlayer); // the NPC begins, so hitting back is no crime
                    fists.HasBegun = true;
                }
            }
        }

        if (cIsHere && !isReal) // nobody joins in, and afterwards they leave each other alone
        {
            ForEachNear(
                [&](Actor* apActor)
                {
                    const auto* pExtension = apActor->GetExtension();
                    if (!pExtension || pExtension->IsPlayer() || !BrawlIsMine(apActor) || !IsPerson(apActor) || !apActor->IsInCombat())
                        return;
                    Actor* pTarget = apActor->GetCombatTarget();
                    const bool cIsSide = apActor == pActor;
                    if (cIsSide ? !fists.IsOver || pTarget != pPlayer : pTarget != pActor && (pTarget != pPlayer || Native<bool, Actor*>("IsHostileToActor", false, apActor, pPlayer)))
                        return;
                    apActor->StopCombat();
                    NativeVoid("StopCombatAlarm", apActor);
                });
        }
        if (cIsHere && !isReal && (!fists.IsOver || cNow - fists.Since < kCalmsDown))
        {
            ++i;
            continue;
        }

        const Fists cDone = fists;
        m_fists.erase(m_fists.begin() + static_cast<std::ptrdiff_t>(i));
        FistsEnd(cDone, isReal);
        if (!cDone.IsForMe || !pActor || !cIsHere)
            continue;
        if (isReal)
        {
            spdlog::info("{:X} fights for real now", cDone.FormId);
            pActor->StartCombat(pPlayer);
            static_cast<void>(Tell(pActor, "pulls a weapon on you in the middle of a fistfight, against what you agreed on", true));
        }
        else if (cDone.HasBegun && cDone.cpEnd)
            static_cast<void>(Tell(pActor, cDone.cpEnd, true));
    }
}

// Everything as it was before
void NpcTalkService::FistsEnd(const Fists& acFists, bool aIsReal) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    Actor* pActor = Cast<Actor>(TESForm::GetById(acFists.FormId));
    if (pActor)
    {
        if (acFists.MadeSafe)
            pActor->flags2 &= ~static_cast<uint32_t>(Actor::IS_ESSENTIAL);
        if (!pActor->IsDead())
        {
            std::vector<uint32_t> held = acFists.Held;
            const bool cIsMineNow = pActor->GetNiNode() && BrawlIsMine(pActor);
            if (cIsMineNow && !aIsReal && pActor->IsInCombat() && pActor->GetCombatTarget() == pMe)
                pActor->StopCombat();
            BrawlRearm(pActor, held);
            if (cIsMineNow && !aIsReal)
                NativeVoid("EvaluatePackage", pActor);
        }
    }
    if (!acFists.IsForMe || aIsReal || !pMe)
        return;
    std::vector<uint32_t> held = acFists.MyHeld;
    if (!pMe->IsDead() && !pMe->GetEquippedWeapon(0) && !pMe->GetEquippedWeapon(1))
        BrawlRearm(pMe, held);
    // No fine for what both wanted
    TESFaction* pFaction = pActor ? CrimeFactionOf(pActor) : nullptr;
    if (pFaction && Bounty(pFaction) > acFists.Bounty)
    {
        ForgetBounty(pActor);
        if (const void* pSet = acFists.Bounty > 0 ? FindNative({"Faction"}, "SetCrimeGold") : nullptr)
        {
            const PapyrusFunction<void, TESFaction, int32_t> cSet(pSet);
            cSet(pFaction, acFists.Bounty);
        }
    }
}

void NpcTalkService::FistsClear() noexcept
{
    for (const Fists& fists : std::exchange(m_fists, {}))
        FistsEnd(fists, false);
}

// How far apart, 70 are a meter. The same numbers as in npcbody.py of the helper, the Dragonborn keeps to them too
constexpr float kBodySpace = 450.f, kBodyFar = 800.f, kBodyClose = 150.f, kBodyNormal = 210.f, kBodyAway = 1100.f, kBodyLoses = 2600.f, kBodyComesFrom = 4600.f;
constexpr auto kBodyHolds = 120s, kBodyFor = 60s;
constexpr uint32_t kRealFollowers = 0x5C84D; // the faction of everybody the game itself offers as a companion

void NpcTalkService::Part(Actor* apActor, const std::string& acText, bool aGoes, bool aIsSaid) noexcept
{
    if (!(s_moreParts & NotifyNpcsAway::kLeavesWithWords)) // as it was before
    {
        if (!aIsSaid)
            Tell(apActor, acText, true);
        if (aGoes)
            SetCompanion(apActor, false);
        return;
    }
    if (m_parting.FormId == apActor->formID && m_parting.Goes) // they're going already
        return;
    m_parting = {apActor->formID, acText, aGoes, aIsSaid, false, Clock::now()};
    spdlog::info("Goodbye: {:X} {}", apActor->formID, aIsSaid ? "goes after these words" : aGoes ? "wants to say goodbye" : "wants to say that they're off");
}

void NpcTalkService::PartUpdate() noexcept
{
    if (!m_parting.FormId)
        return;
    Actor* pActor = GetNpc(m_parting.FormId);
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (SharedCharacter::GetFollower(0) != m_parting.FormId || (pActor && pActor->IsDead())) // it's over anyway
    {
        m_parting = {};
        return;
    }
    if (!pMe || !pMe->parentCell || UI::Get()->IsGamePaused() || SharedCharacter::IsLoadingScreenUp())
        return;
    const auto cNow = Clock::now();
    const bool cSpeaks = m_speakers.count(m_parting.FormId) != 0;
    if (!m_parting.IsSaid)
    {
        // Nobody leaves without a word: too far away or in a fight they wait until they can say it
        constexpr float kHears = 1100.f;
        if (!pActor || !pActor->GetNiNode() || pActor->IsInCombat() || pMe->IsInCombat() || !m_speakers.empty() || cNow - m_lastTalk < 4s || Distance(pActor, pMe) > kHears)
            return;
        if (!Tell(pActor, m_parting.Text, true))
        {
            m_lastTalk = cNow; // again in a moment
            return;
        }
        spdlog::info("Goodbye: {:X} says it", m_parting.FormId);
        m_parting.IsSaid = true;
        m_parting.Said = cNow;
        if (!m_parting.Goes) // now the player may talk them round
            m_parting = {};
        return;
    }
    m_parting.HasSpoken |= cSpeaks;
    if (cNow - m_parting.Said < (m_parting.HasSpoken && !cSpeaks ? 2s : 20s) || (cSpeaks && cNow - m_parting.Said < 40s))
        return;
    spdlog::info("Goodbye: {:X} goes, spoke {}", m_parting.FormId, m_parting.HasSpoken);
    if (Actor* pGone = Cast<Actor>(TESForm::GetById(m_parting.FormId)))
        SetCompanion(pGone, false);
    m_parting = {};
}

void NpcTalkService::RoadUpdate() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_road.Next)
        return;
    const uint32_t cFormId = m_outing.FormId ? 0 : SharedCharacter::GetFollower(0);
    Actor* pActor = cFormId ? GetNpc(cFormId) : nullptr;
    if (cFormId != m_road.FormId)
    {
        m_road = {};
        m_road.FormId = cFormId;
        m_road.Tells = cNow + 60s;
        if (pActor)
        {
            m_road.X = pActor->position.x;
            m_road.Y = pActor->position.y;
        }
    }
    m_road.Next = cNow + 1s;
    if (!cFormId || !pActor || !pActor->GetNiNode() || pActor->IsDead() || UI::Get()->IsGamePaused() || SharedCharacter::IsLoadingScreenUp() || NameOf(pActor->baseForm) == "Dragonborn")
        return;
    const bool cIsReal = IsIn(pActor, kRealFollowers); // they never tire, but they have a life and a mind of their own too
    if (cIsReal && !(s_moreParts & NotifyNpcsAway::kLeavesWithWords))
        return;
    const float cWay = std::hypot(pActor->position.x - m_road.X, pActor->position.y - m_road.Y);
    m_road.X = pActor->position.x;
    m_road.Y = pActor->position.y;
    if (cIsReal)
        m_road.Rested += 1.f;
    else if (cWay < 1500.f) // further is a door, a carriage or the game that puts them next to the player
        (cWay > 220.f ? m_road.Ran : cWay > 35.f ? m_road.Walked : m_road.Rested) += 1.f;
    if (cNow < m_road.Tells || pActor->IsInCombat() || PlayerCharacter::Get()->IsInCombat() || !m_speakers.empty() || cNow - m_lastTalk < 15s)
        return;
    m_road.Tells = cNow + 60s;
    ++m_road.Minutes;
    Report(cFormId, fmt::format("tired:{:.0f}|{:.0f}|{:.0f}|{}", m_road.Ran, m_road.Walked, m_road.Rested, m_road.Minutes));
    m_reports.back().Tries = 1;
    m_road.Ran = m_road.Walked = m_road.Rested = 0.f;
}

void NpcTalkService::DidUpdate() noexcept
{
    const auto cNow = Clock::now();
    if (m_did.empty() || cNow < m_nextDid)
        return;
    m_nextDid = cNow + 1s;
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    std::erase_if(m_did,
                  [&](auto& acEntry)
                  {
                      auto& [formId, did] = acEntry;
                      const auto cTakes = cNow - did.Since;
                      if (cTakes < (did.Told ? 40s : 12s))
                          return false;
                      Actor* pActor = GetNpc(formId);
                      if (!pActor || !pActor->GetNiNode() || !m_transport.IsOnline())
                          return true;
                      constexpr float kMeter = 70.f;
                      const char* cpState = pActor->IsDead() ? "dead" : pActor->IsInCombat() ? "fights" : IsAsleep(pActor) ? "sleeps" : Native<int32_t>("GetSitState", 0, pActor) != 0 || (IsOnSeat(formId) && m_working.at(formId).IsPlaying) ? "sits" : SharedCharacter::GetFollower(0) == formId ? "follows" : "stands";
                      Report(formId, fmt::format("did:{}|{}|{:.0f}|{:.0f}|{}", did.Action, did.Told ? 40 : 12, std::hypot(pActor->position.x - did.X, pActor->position.y - did.Y) / kMeter, Distance(pActor, pMe) / kMeter, cpState));
                      m_reports.back().Tries = 1;
                      return ++did.Told > 1;
                  });
}

// "Give me some space", "slow down", "wait", "go away": the helper found out what was meant and whether they want to
void NpcTalkService::BodyStart(Actor* apActor, Actor* apPlayer, const std::string& acWay) noexcept
{
    if (!apPlayer || !apActor->GetNiNode())
        return;
    const bool cIsDragonborn = NameOf(apActor->baseForm) == "Dragonborn"; // he moves himself, only his hands and the chair are done here
    if (cIsDragonborn && acWay != "sit" && acWay != "stand" && acWay != "sheathe" && acWay != "draw")
        return;
    const auto cNow = Clock::now();
    const bool cIsMe = apPlayer == PlayerCharacter::Get();
    const bool cFollows = cIsMe ? SharedCharacter::GetFollower(0) == apActor->formID : Native<bool>("IsPlayerTeammate", false, apActor);
    const bool cIsMine = apActor->GetExtension() && !apActor->GetExtension()->IsRemote();
    if (acWay == "sheathe" || acWay == "draw")
    {
        if (acWay == "draw")
            m_toldToDraw.insert(apActor->formID);
        else
            m_toldToDraw.erase(apActor->formID);
        if (acWay == "sheathe" && apActor->IsInCombat())
            return Refused(apActor, apPlayer, "body sheathe", "you are in the middle of a fight");
        if (cIsMine && !apActor->IsInCombat())
            apActor->SetWeaponDrawnEx(acWay == "draw");
        return;
    }
    if (acWay == "sit")
    {
        if (apActor->IsInCombat())
            return Refused(apActor, apPlayer, "body sit", "you are in the middle of a fight");
        if (!cIsMine)
            m_posed.try_emplace(apActor->formID, Posed{cNow, cNow, apActor->position.x, apActor->position.y, false});
        if (!cIsMine || apActor->IsInCombat() || IsOnSeat(apActor->formID) || Native<int32_t>("GetSitState", 0, apActor) != 0)
            return;
        std::set<uint32_t> taken; // the game doesn't know that somebody sits there
        for (const auto& [formId, other] : m_working)
            if (other.IsSeat)
                taken.insert(other.TargetId);
        TESObjectREFR* pSeat = SeatNear(apActor, taken);
        spdlog::info("{:X} is told to sit down, on {:X}", apActor->formID, pSeat ? pSeat->formID : 0);
        if (!pSeat)
        {
            m_reports.push_back({apActor->formID, "wants you to sit down, but there's no free seat close by", 1, cNow + 6s}); // not while they still answer
            return;
        }
        BodyEnd(apActor->formID);
        Work work{};
        work.TargetId = pSeat->formID;
        work.IsSeat = true;
        work.Since = work.Moved = cNow;
        work.X = apActor->position.x;
        work.Y = apActor->position.y;
        m_working[apActor->formID] = work;
        return;
    }
    if (cIsDragonborn) // stand
    {
        if (cIsMine && Native<int32_t>("GetSitState", 0, apActor) != 0)
            StandUp(apActor);
        return;
    }
    const auto it = m_bodyWays.find(apActor->formID);
    BodyWay way = it != m_bodyWays.end() && it->second.PlayerId == apPlayer->formID ? it->second : BodyWay{};
    if (way.GoesAway)
        way = {};
    way.PlayerId = apPlayer->formID;
    way.Follows = cFollows;
    way.Holds = false;
    way.Frees = 0;
    if (cFollows && cIsMe && acWay != "wait") // told to wait before that
        apActor->actorValueOwner.SetBaseValue(ActorValueInfo::kWaitingForPlayer, 0.f);

    if (acWay == "normal")
    {
        BodyEnd(apActor->formID);
        return;
    }
    if (acWay == "space")
        way.Apart = kBodySpace;
    else if (acWay == "far")
        way.Apart = kBodyFar;
    else if (acWay == "closer")
        way.Apart = kBodyClose;
    else if (acWay == "free")
    {
        way.Apart = kBodyClose;
        way.Frees = 1;
        way.FreeX = apActor->position.x;
        way.FreeY = apActor->position.y;
        way.FreeSince = cNow;
    }
    else if (acWay == "away")
    {
        way.Apart = kBodyAway;
        way.GoesAway = true;
    }
    else if (acWay == "wait" || acWay == "look" || acWay == "stand") // whoever sits gets up for it, and they turn to the player
    {
        way.Holds = true;
        way.HoldUntil = cNow + (acWay == "look" ? 20s : kBodyHolds);
        way.X = apActor->position.x;
        way.Y = apActor->position.y;
        way.Z = apActor->position.z;
    }
    else if (acWay == "walk" || acWay == "run")
    {
        way.OnlyWalks = acWay == "walk";
        way.Hurries = acWay == "run";
        if (way.Apart == 0.f)
            way.Apart = kBodyNormal;
    }
    way.Until = cFollows ? Clock::time_point::max() : cNow + (way.Holds ? kBodyHolds : (way.OnlyWalks || way.Hurries) ? std::chrono::seconds(600) : kBodyFor); // the others have a life of their own
    m_bodyWays[apActor->formID] = way;
    spdlog::info("{:X} moves as asked: {}, {} apart, follows {}", apActor->formID, acWay, way.Apart, cFollows);
}

void NpcTalkService::Seat(Actor* apActor) noexcept
{
    BodyStart(apActor, PlayerCharacter::Get(), "sit");
}

void NpcTalkService::EndSeat(Actor* apActor) noexcept
{
    if (const auto cPosed = m_posed.find(apActor->formID); cPosed != m_posed.end())
    {
        const bool cHasBegun = cPosed->second.HasBegun;
        m_posed.erase(cPosed);
        if (cHasBegun && apActor->GetNiNode())
            StandUp(apActor);
    }
    const auto it = m_working.find(apActor->formID);
    if (it == m_working.end() || !it->second.IsSeat)
        return;
    const bool cHasPose = it->second.IsPlaying, cHasSeat = it->second.HasBegun;
    const NiPoint3 cStood = it->second.Stood;
    m_working.erase(it);
    if (!apActor->GetNiNode() || !apActor->GetExtension())
        return;
    FreeSeat(apActor);
    if (apActor->GetExtension()->IsRemote())
        return;
    LetGo(apActor);
    if (cHasPose || Native<int32_t>("GetSitState", 0, apActor) != 0)
        StandUp(apActor);
    if (cHasSeat)
        StepOff(apActor, cStood);
}

// "You're stuck": first they just walk, then they let go of whatever holds them, and in the end they stand next to the player
void NpcTalkService::BodyFree(Actor* apActor, const Actor* apPlayer, BodyWay& aWay) noexcept
{
    const auto cNow = Clock::now();
    if (Distance(apActor, apPlayer) < 300.f)
    {
        aWay.Frees = 0;
        return;
    }
    if (std::hypot(apActor->position.x - aWay.FreeX, apActor->position.y - aWay.FreeY) > 120.f)
    {
        aWay.FreeX = apActor->position.x;
        aWay.FreeY = apActor->position.y;
        aWay.FreeSince = cNow;
        return;
    }
    if (cNow - aWay.FreeSince < 4s)
        return;
    aWay.FreeSince = cNow;
    spdlog::info("{:X} is still stuck, step {}, {:.0f} from the player", apActor->formID, aWay.Frees, Distance(apActor, apPlayer));
    if (aWay.Frees++ == 1)
    {
        LetGo(apActor);
        StandUp(apActor);
        return;
    }
    // A soldier is never set down next to anybody, he goes on walking (1/1/2027)
    if (World::Get().ctx().at<BattleService>().IsASoldier(apActor->formID))
    {
        aWay.Frees = 0;
        return;
    }
    // Behind the player there's room, that's where they came from
    NiPoint3 to = apPlayer->position;
    to.x -= std::sin(apPlayer->rotation.z) * 90.f;
    to.y -= std::cos(apPlayer->rotation.z) * 90.f;
    LetGo(apActor);
    apActor->MoveTo(apPlayer->parentCell, to);
    aWay.Frees = 0;
}

void NpcTalkService::BodyEnd(uint32_t aFormId) noexcept
{
    const auto it = m_bodyWays.find(aFormId);
    if (it == m_bodyWays.end())
        return;
    const bool cWasSteered = it->second.IsSteered;
    m_bodyWays.erase(it);
    Actor* pActor = cWasSteered ? GetNpc(aFormId) : nullptr;
    if (!pActor || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsRemote())
        return;
    LetGo(pActor);
    NativeVoid("EvaluatePackage", pActor);
}

// A companion who said yes and still doesn't come along: something else in the game keeps them there, so they're steered from here
void NpcTalkService::WalksAlong() noexcept
{
    const auto cNow = Clock::now();
    const uint32_t cFormId = s_moreParts & NotifyNpcsAway::kWalksAlong && !m_outing.FormId ? SharedCharacter::GetFollower(0) : 0;
    Actor* pActor = cFormId && !m_bodyWays.count(cFormId) ? GetNpc(cFormId) : nullptr;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!pActor || !pMe || !pActor->GetNiNode() || !pMe->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsRemote() || pActor->IsDead() || pActor->IsInCombat() || pMe->IsInCombat() ||
        IsIn(pActor, 0x5C84D) || NameOf(pActor->baseForm) == "Dragonborn" || pActor->actorValueOwner.GetValue(ActorValueInfo::kWaitingForPlayer) > 0.f || UI::Get()->IsGamePaused() ||
        std::abs(pActor->position.z - pMe->position.z) > 600.f || Distance(pActor, pMe) < kBodySpace || Distance(pActor, pMe) > kBodyLoses)
    {
        m_lagging = {};
        return;
    }
    if (m_lagging.FormId != cFormId || std::hypot(pActor->position.x - m_lagging.X, pActor->position.y - m_lagging.Y) > 40.f)
    {
        m_lagging = {cFormId, pActor->position.x, pActor->position.y, cNow};
        return;
    }
    if (cNow - m_lagging.Since < 5s)
        return;
    spdlog::info("{:X} said yes but stays behind, {:.0f} away, is steered from now on", cFormId, Distance(pActor, pMe));
    m_lagging = {};
    BodyWay way{};
    way.PlayerId = pMe->formID;
    way.Follows = true;
    way.Apart = kBodyNormal;
    way.Until = Clock::time_point::max();
    m_bodyWays[cFormId] = way;
}

void NpcTalkService::BodyUpdate() noexcept
{
    const Speaks cWhoSays(WalkRules::kBody);
    WalksAlong();
    const auto cNow = Clock::now();
    if (m_bodyWays.empty() || cNow < m_nextBody)
        return;
    m_nextBody = cNow + s_walkEvery;
    std::vector<uint32_t> over;
    for (auto& [formId, way] : m_bodyWays)
    {
        Actor* pActor = GetNpc(formId);
        Actor* pPlayer = Cast<Actor>(TESForm::GetById(way.PlayerId));
        if (!pActor || !pPlayer || pActor->IsDead() || pActor->IsDisabled())
        {
            over.push_back(formId);
            continue;
        }
        if (way.Follows && way.PlayerId == 0x14 && SharedCharacter::GetFollower(0) != formId) // no longer together
        {
            over.push_back(formId);
            continue;
        }
        if (cNow > way.Until)
        {
            over.push_back(formId);
            continue;
        }
        const bool cIsMine = pActor->GetExtension() && !pActor->GetExtension()->IsRemote();
        const bool cIsNear = pActor->GetNiNode() && pPlayer->GetNiNode() && pActor->parentCell && pPlayer->parentCell && std::abs(pActor->position.z - pPlayer->position.z) < (way.Apart == kBodyClose ? 1500.f : 600.f) && Distance(pActor, pPlayer) < (way.Apart == kBodyClose ? kBodyComesFrom : kBodyLoses);
        // Everything else that moves them comes first, also the game's own way to catch up after a door
        const bool cHasOtherPlans = m_leading.count(formId) || m_picking.count(formId) || m_handed.count(formId) || m_plans.count(formId) || m_working.count(formId) || m_sheltering.count(formId) || m_question.FormId == formId || m_creditor.FormId == formId || m_outing.FormId == formId ||
                                    (m_task.FormId == formId && m_task.What != Job::kNone) || std::any_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.FormId == formId; }) ||
                                    (way.Follows && pActor->actorValueOwner.GetValue(ActorValueInfo::kWaitingForPlayer) > 0.f) || Native<void*>("GetCurrentScene", nullptr, pActor);
        if (!cIsMine || !cIsNear || cHasOtherPlans || pActor->IsInCombat() || pPlayer->IsInCombat() || UI::Get()->IsGamePaused())
        {
            if (way.IsSteered && cIsMine && pActor->GetNiNode() && !cHasOtherPlans && !UI::Get()->IsGamePaused())
            {
                LetGo(pActor);
                NativeVoid("EvaluatePackage", pActor);
            }
            way.IsSteered = way.IsSteered && UI::Get()->IsGamePaused();
            if (!cIsNear && way.Holds) // left behind: they come after the player again
                way.Holds = false;
            continue;
        }

        if (way.Frees)
            BodyFree(pActor, pPlayer, way);
        const float cMoved = std::hypot(pPlayer->position.x - way.PlayerX, pPlayer->position.y - way.PlayerY);
        const bool cPlayerMoves = cMoved > 12.f;
        way.PlayerX = pPlayer->position.x;
        way.PlayerY = pPlayer->position.y;
        if (way.Holds && cNow > way.HoldUntil)
            way.Holds = false;
        if (!way.Holds && way.Apart == 0.f)
        {
            over.push_back(formId);
            continue;
        }

        // From the player to them: whoever walks behind stays behind, whoever stands in front backs off
        float cX = pActor->position.x - pPlayer->position.x, cY = pActor->position.y - pPlayer->position.y;
        const float cAway = std::hypot(cX, cY);
        if (cAway < 1.f)
        {
            cX = -std::sin(pPlayer->rotation.z);
            cY = -std::cos(pPlayer->rotation.z);
        }
        else
        {
            cX /= cAway;
            cY /= cAway;
        }
        float toX = pActor->position.x, toY = pActor->position.y, toZ = pActor->position.z;
        const bool cIsRight = cAway > way.Apart * 0.85f && cAway < way.Apart * 1.3f;
        const bool cStands = way.Holds || (way.GoesAway ? cAway > way.Apart * 0.85f : cIsRight && !cPlayerMoves);
        if (way.Holds)
        {
            toX = way.X;
            toY = way.Y;
            toZ = way.Z;
        }
        else if (!cStands)
        {
            toX = pPlayer->position.x + cX * way.Apart;
            toY = pPlayer->position.y + cY * way.Apart;
            toZ = pPlayer->position.z;
        }
        // Walking only goes as fast as the player does, and when the player stands they'd stand as well
        const float cRuns = way.OnlyWalks && cPlayerMoves ? 100000.f : way.Hurries ? 60.f : kOwnSpeed;
        const float cSin = std::sin(pPlayer->rotation.z), cCos = std::cos(pPlayer->rotation.z);
        const float cOffX = toX - pPlayer->position.x, cOffY = toY - pPlayer->position.y;
        constexpr float kDegrees = 57.29578f;
        const float cFaces = cStands && !way.GoesAway && !cPlayerMoves ? std::remainder(std::atan2(-cX, -cY) - pPlayer->rotation.z, 6.2831853f) * kDegrees : 0.f; // at the player
        KeepNextTo(pActor, pPlayer, cOffX * cCos - cOffY * cSin, cOffX * cSin + cOffY * cCos, toZ - pPlayer->position.z, 0.f, 0.f, cFaces, cRuns, 60.f);
        way.IsSteered = true;
    }
    for (const uint32_t cFormId : over)
        BodyEnd(cFormId);
}

void NpcTalkService::StartChat() noexcept
{
    const auto cNow = Clock::now();
    const std::vector<Actor*> people = PeopleAround(kOverhears);
    std::vector<std::pair<Actor*, Actor*>> pairs;
    for (size_t i = 0; i < people.size(); ++i)
    {
        for (size_t j = i + 1; j < people.size(); ++j)
        {
            const auto it = m_chatted.find(std::minmax(people[i]->formID, people[j]->formID));
            const bool cIsLongAgo = it == m_chatted.end() || cNow - it->second > kChatsAgain;
            if (cIsLongAgo && !IsUnderOrders(people[i]) && !IsUnderOrders(people[j]) && Distance(people[i], people[j]) < kChatApart && std::abs(people[i]->position.z - people[j]->position.z) < 100.f && NameOf(people[i]->baseForm) != NameOf(people[j]->baseForm))
                pairs.emplace_back(people[i], people[j]);
        }
    }
    if (pairs.empty())
        return;
    auto [pOne, pOther] = pairs[Dice(0, static_cast<int>(pairs.size()) - 1)];
    if (Dice(0, 1))
        std::swap(pOne, pOther);
    m_chatted[std::minmax(pOne->formID, pOther->formID)] = cNow;
    Tell(pOne, "is close by", true, false, pOther);
}

bool NpcTalkService::StartMeeting() noexcept
{
    if (std::none_of(m_hidden.begin(), m_hidden.end(), [](const auto& acHidden) { return acHidden.second.IsVisit && acHidden.second.IsHeld; }))
        return false;
    const auto cNow = Clock::now();
    std::vector<Actor*> people = PeopleAround(kOverhearsMeeting);
    std::erase_if(people, [&](const Actor* apActor) { const auto it = m_hidden.find(apActor->formID); return it == m_hidden.end() || !it->second.IsVisit || !it->second.IsPlaced; });
    for (size_t i = 0; i < people.size(); ++i)
    {
        for (size_t j = i + 1; j < people.size(); ++j)
        {
            Actor *pOne = people[i], *pOther = people[j];
            auto& last = m_chatted[std::minmax(pOne->formID, pOther->formID)];
            if ((last != Clock::time_point{} && cNow - last < kMeetsAgain) || Distance(pOne, pOther) > kChatApart || NameOf(pOne->baseForm) == "Dragonborn" || NameOf(pOther->baseForm) == "Dragonborn")
                continue;
            last = cNow;
            return Tell(pOne, "is close by", true, false, pOther);
        }
    }
    return false;
}

void NpcTalkService::UpdateInitiative() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextLook)
        return;
    m_nextLook = cNow + 3s;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!(s_parts & (NotifyNpcsAway::kStartTalks | NotifyNpcsAway::kTalkTogether | NotifyNpcsAway::kDailyLife)) || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || pPlayer->IsDead())
    {
        m_nextFirst = m_nextChat = {};
        return;
    }
    if (m_nextFirst == Clock::time_point{}) // just arrived
    {
        m_nextFirst = cNow + std::chrono::seconds(Dice(60, 150));
        m_nextChat = cNow + std::chrono::seconds(Dice(30, 90));
        m_nextDaily = cNow + std::chrono::seconds(Dice(20, 60));
        m_nextVisit = cNow + std::chrono::seconds(Dice(120, 240));
    }
    static const BSFixedString s_menus[] = {"Dialogue Menu", "Loading Menu", "Console", "Sleep/Wait Menu", "RaceSex Menu", "Lockpicking Menu"};
    const auto* pUi = UI::Get();
    const bool cIsBusy = pPlayer->IsInCombat() || !m_speakers.empty() || m_outing.FormId || m_along.pKind || !m_leading.empty() || !m_plans.empty() || m_question.FormId || (pUi && std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acMenu) { return pUi->GetMenuOpen(acMenu); }));
    if (!cIsBusy && s_parts & NotifyNpcsAway::kTalkTogether && cNow - m_lastTalk > 8s && StartMeeting())
    {
        m_nextChat = cNow + std::chrono::seconds(Dice(90, 200));
        return;
    }
    if (cIsBusy || cNow - m_lastTalk < kQuietBefore)
        return;

    if (s_parts & NotifyNpcsAway::kVisits && s_parts & NotifyNpcsAway::kDailyLife && cNow >= m_nextVisit)
    {
        m_nextVisit = cNow + std::chrono::seconds(Dice(480, 840)); // every one is a question to the AI
        if (StartVisit())
            return;
        m_nextVisit = cNow + 60s;
    }
    if (s_parts & NotifyNpcsAway::kDailyLife && cNow >= m_nextDaily)
    {
        m_nextDaily = cNow + std::chrono::seconds(Dice(50, 110));
        if (StartDaily())
            return;
    }
    if (s_parts & NotifyNpcsAway::kTalkTogether && cNow >= m_nextChat)
    {
        m_nextChat = cNow + std::chrono::seconds(Dice(90, 200));
        StartChat();
        return;
    }
    if (!(s_parts & NotifyNpcsAway::kStartTalks) || cNow < m_nextFirst)
        return;
    Actor* pBest = nullptr;
    float best = kSpeaksUp;
    ForEachNear(
        [&](Actor* apActor)
        {
            auto* pExtension = apActor->GetExtension();
            const float cDistance = Distance(apActor, pPlayer);
            const auto it = m_spokeUp.find(apActor->formID);
            if (cDistance >= best || !pExtension || pExtension->IsPlayer() || apActor->IsInCombat() || IsUnderOrders(apActor) || (it != m_spokeUp.end() && cNow - it->second < kSpeaksUpAgain) || m_smoking.count(apActor->formID) || NameOf(apActor->baseForm).empty())
                return;
            if (!IsPerson(apActor) || IsKid(apActor) || IsAsleep(apActor) || Native<void*>("GetCurrentScene", nullptr, apActor) || Native<bool, Actor*>("IsHostileToActor", true, apActor, pPlayer) ||
                !Native<bool>("HasLOS", false, apActor, static_cast<TESObjectREFR*>(pPlayer)))
                return;
            pBest = apActor;
            best = cDistance;
        });
    if (!pBest)
        return; // looks again in a moment
    m_nextFirst = cNow + std::chrono::seconds(Dice(180, 420));
    StartTalk(pBest);
}

// The same pipe goes around: the animation only, what is in it was the NPC's puff
void NpcTalkService::SmokeAlong(const SmokeKind* apKind) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kSmokeTogether) || !pPlayer || pPlayer->IsInCombat() || m_along.pKind)
        return;
    m_along = {apKind, Clock::now() + 1500ms, pPlayer->position.x, pPlayer->position.y};
    if (!(s_parts & NotifyNpcsAway::kJoints))
        return;
    const Lit cLit = JointOf(pPlayer);
    m_along.HadJoint = cLit.IsWorn;
    m_along.JointId = cLit.IsWorn ? cLit.FormId : ForMouth(apKind);
}

void NpcTalkService::Puff() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kJoints) || !pPlayer || !pPlayer->GetNiNode() || pPlayer->IsDead() || pPlayer->IsInCombat() || m_along.pKind || !m_handing.empty() || Native<int32_t>("GetSitState", 0, pPlayer) != 0 ||
        pPlayer->actorState.IsSwimming() || Native<bool>("IsOnMount", false, pPlayer))
        return;
    const Lit cLit = JointOf(pPlayer);
    if (!cLit.IsWorn)
        return;
    m_along = {KindInMouth(cLit.FormId), Clock::now(), pPlayer->position.x, pPlayer->position.y};
    m_along.Most = 1;
    m_along.JointId = cLit.FormId;
    m_along.HadJoint = true;
}

// It was in the hand for the puffs, now it goes back
void NpcTalkService::EndAlong() noexcept
{
    const Along cAlong = m_along;
    m_along = {};
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;
    if (cAlong.JointId && (cAlong.HadJoint || cAlong.Puffs > 0) && PutInMouth(pPlayer, cAlong.JointId))
        m_joints.try_emplace(pPlayer->formID, Joint{cAlong.JointId, Clock::now() + kBurnsFor});
    if (cAlong.WasFirstPerson && !IsFirstPerson() && !pPlayer->IsDead())
        PlayerCamera::Get()->ForceFirstPerson();
}

void NpcTalkService::UpdateAlong() noexcept
{
    if (!m_along.pKind)
        return;
    const auto cNow = Clock::now();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    auto& effects = m_world.ctx().at<ModEffectService>();
    const uint32_t cExhale = FromSmokeMod(kExhaleEffect);
    const auto exhale = [&](bool aStart)
    {
        effects.OnPlayed(pPlayer->formID, aStart ? RequestModEffect::kVisualPlay : RequestModEffect::kVisualStop, cExhale, "", aStart ? -1.f : 0.f);
        ModEffectService::PlayHere(TESForm::GetById(cExhale), pPlayer, aStart);
    };
    const bool cHasMoved = !pPlayer || std::hypot(pPlayer->position.x - m_along.X, pPlayer->position.y - m_along.Y) > 40.f;
    if (cHasMoved || !cExhale || pPlayer->IsInCombat() || pPlayer->IsDead() || !pPlayer->GetNiNode())
    {
        if (pPlayer && m_along.IsExhaling)
            exhale(false);
        if (pPlayer && m_along.HasLit && pPlayer->GetNiNode() && !pPlayer->IsDead())
        {
            BSFixedString name("IdleStop");
            pPlayer->SendAnimationEvent(&name);
        }
        EndAlong();
        return;
    }
    if (cNow < m_along.Started)
        return;
    if (!m_along.HasLit)
    {
        m_along.HasLit = true;
        if (m_along.HadJoint)
            TakeOutOfMouth(pPlayer, false);
        if (IsFirstPerson()) // there's nothing to see from there
        {
            m_along.WasFirstPerson = true;
            PlayerCamera::Get()->ForceThirdPerson();
        }
        const char* cpEvent = m_along.pKind->cpEventFemale && IsFemale(pPlayer) ? m_along.pKind->cpEventFemale : m_along.pKind->cpEvent;
        spdlog::info("Smoking along: {}", cpEvent);
        effects.PlayOnMe(cpEvent);
    }
    else if (!m_along.IsExhaling && cNow - m_along.Started >= m_along.pKind->Exhale)
    {
        m_along.IsExhaling = true;
        exhale(true);
    }
    else if (cNow - m_along.Started >= m_along.pKind->End)
    {
        exhale(false);
        m_along.HasLit = m_along.IsExhaling = false;
        m_along.Started = cNow + 1500ms;
        if (++m_along.Puffs >= m_along.Most)
            EndAlong();
    }
}

std::chrono::seconds NpcTalkService::TimeLeft(uint32_t aFormId) const noexcept
{
    const auto it = m_joints.find(aFormId);
    return it != m_joints.end() ? std::max<std::chrono::seconds>(10s, std::chrono::duration_cast<std::chrono::seconds>(it->second.Until - Clock::now())) : std::chrono::seconds(kBurnsFor);
}

// After an NPC's puffs. The others see it as soon as the game they belong to has done it.
void NpcTalkService::KeepJoint(uint32_t aFormId, const Smoke& acSmoke) noexcept
{
    Actor* pActor = GetNpc(aFormId);
    if (!(s_parts & NotifyNpcsAway::kJoints) || !acSmoke.HasPuffed || !acSmoke.JointId || !pActor || pActor->GetExtension()->IsRemote() || !PutInMouth(pActor, acSmoke.JointId))
        return;
    const auto cNow = Clock::now();
    m_joints[aFormId] = {acSmoke.JointId, cNow + acSmoke.Left, acSmoke.SharedWith, cNow + std::chrono::seconds(Dice(8, 25))};
}

void NpcTalkService::SendJoint(const Actor* apFrom, const Actor* apTo, uint32_t aFormId) noexcept
{
    const auto cFrom = ServerIdOf(apFrom), cTo = ServerIdOf(apTo);
    RequestJoint request{};
    if (!cFrom || !cTo || !m_world.GetModSystem().GetServerModId(aFormId, request.Form))
        return;
    request.FromId = *cFrom;
    request.ToId = *cTo;
    request.Seconds = static_cast<uint32_t>(TimeLeft(apFrom->formID).count());
    spdlog::info("{:X} hands {:X} to {:X}, {} s left", apFrom->formID, aFormId, apTo->formID, request.Seconds);
    m_transport.Send(request);
}

// To a friend straight away, an NPC thinks about it first: "puff joint" comes back when they want it
void NpcTalkService::PassJoint() noexcept
{
    const auto cNow = Clock::now();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kJoints) || cNow < m_nextPass || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell || pPlayer->IsDead() || pPlayer->IsInCombat() || m_along.pKind || !m_handing.empty())
        return;
    const Lit cLit = JointOf(pPlayer);
    if (!cLit.IsWorn)
        return;
    Actor* pTarget = nullptr;
    float best = kArmsLength;
    ForEachNear(
        [&](Actor* apActor)
        {
            const float cDistance = Distance(apActor, pPlayer);
            const float cAngle = std::atan2(apActor->position.x - pPlayer->position.x, apActor->position.y - pPlayer->position.y) - pPlayer->rotation.z;
            if (cDistance >= best || std::abs(std::remainder(cAngle, 6.2831853f)) > kInFront || !apActor->GetExtension())
                return;
            if (!apActor->GetExtension()->IsPlayer() && (!IsPerson(apActor) || IsKid(apActor) || IsAsleep(apActor)))
                return;
            pTarget = apActor;
            best = cDistance;
        });
    if (!pTarget || pTarget->IsInCombat() || m_smoking.count(pTarget->formID) || IsBusySmoking(pTarget))
        return;
    m_nextPass = cNow + 3s;
    if (pTarget->GetExtension()->IsPlayer())
        SendJoint(pPlayer, pTarget, cLit.FormId);
    else if (Tell(pTarget, fmt::format("holds out the lit {} they are smoking, for you to have a puff", KindInMouth(cLit.FormId)->cpName), true))
    {
        m_lastListener = pTarget->formID;
        m_lastTalk = cNow;
    }
}

void NpcTalkService::OnJoint(const NotifyJoint& acMessage) noexcept
{
    Actor* pFrom = Utils::GetByServerId<Actor>(acMessage.FromId);
    Actor* pTo = Utils::GetByServerId<Actor>(acMessage.ToId);
    const uint32_t cFormId = m_world.GetModSystem().GetGameId(acMessage.Form);
    if (!pFrom || !pTo || !pFrom->GetExtension() || !pTo->GetExtension() || !IsForMouth(cFormId) || (!pTo->GetExtension()->IsPlayer() && IsKid(pTo)))
        return;
    spdlog::info("{:X} gets {:X} from {:X}", pTo->formID, cFormId, pFrom->formID);
    if (!pFrom->GetExtension()->IsPlayer())
        LookAt(pFrom, pTo);
    if (!pTo->GetExtension()->IsPlayer())
        LookAt(pTo, pFrom);
    if (pFrom->GetNiNode() && !pFrom->actorState.IsWeaponDrawn())
    {
        BSFixedString name("IdleGive");
        pFrom->SendAnimationEvent(&name);
    }
    m_handing.push_back({pFrom->formID, pTo->formID, cFormId, std::chrono::seconds(acMessage.Seconds), Clock::now() + 800ms});
}
void NpcTalkService::UpdateHanding() noexcept
{
    const auto cNow = Clock::now();
    for (size_t i = 0; i < m_handing.size();)
    {
        Handing& hand = m_handing[i];
        if (cNow < hand.At)
        {
            ++i;
            continue;
        }
        Actor* pTo = GetNpc(hand.ToId);
        if (!hand.HasLetGo)
        {
            hand.HasLetGo = true;
            hand.At = cNow + 700ms;
            if (Actor* pFrom = Cast<Actor>(TESForm::GetById(hand.FromId)); pFrom && pFrom->GetExtension())
            {
                if (!pFrom->GetExtension()->IsRemote())
                {
                    TakeOutOfMouth(pFrom, true);
                    m_joints.erase(hand.FromId);
                }
                if (!pFrom->GetExtension()->IsPlayer())
                    LookAt(pFrom, nullptr);
            }
            if (pTo && pTo->GetNiNode() && !pTo->actorState.IsWeaponDrawn())
            {
                BSFixedString name("IdleTake");
                pTo->SendAnimationEvent(&name);
            }
            ++i;
            continue;
        }
        const Handing cHand = hand;
        m_handing.erase(m_handing.begin() + i);
        if (!pTo || !pTo->GetExtension())
            continue;
        const bool cIsMine = !pTo->GetExtension()->IsRemote();
        if (!pTo->GetExtension()->IsPlayer())
        {
            LookAt(pTo, nullptr);
            StartSmoking(pTo, KindInMouth(cHand.FormId)->cpName);
            if (const auto it = m_smoking.find(cHand.ToId); it != m_smoking.end())
            {
                it->second.Until = it->second.Started + kPassedPuffs;
                it->second.JointId = cHand.FormId;
                it->second.Left = cHand.Left;
                it->second.SharedWith = cHand.FromId;
                continue;
            }
        }
        if (cIsMine && PutInMouth(pTo, cHand.FormId))
            m_joints[cHand.ToId] = {cHand.FormId, cNow + cHand.Left};
    }
}

void NpcTalkService::UpdateJoints() noexcept
{
    UpdateView();
    UpdateJointKey();
    UpdateHanding();
    const auto cNow = Clock::now();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (cNow < m_nextJoints || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || !FromSmokeMod(0))
        return;
    m_nextJoints = cNow + 1s;

    // The mod's own script puts one there too, and ones from before can still be there after coming back
    if (const Lit cLit = JointOf(pPlayer); cLit.FormId)
        m_joints.try_emplace(pPlayer->formID, Joint{cLit.FormId, cNow + kBurnsFor + 15s});
    if (cNow >= m_nextJointScan)
    {
        m_nextJointScan = cNow + 10s;
        ForEachNear(
            [&](Actor* apActor)
            {
                auto* pExtension = apActor->GetExtension();
                if (!pExtension || pExtension->IsRemote() || pExtension->IsPlayer() || m_joints.count(apActor->formID) || !IsPerson(apActor))
                    return;
                if (const Lit cLit = JointOf(apActor); cLit.FormId)
                    m_joints[apActor->formID] = {cLit.FormId, cNow + kBurnsFor};
            });
    }

    for (auto it = m_joints.begin(); it != m_joints.end();)
    {
        auto& joint = it->second;
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (!pActor || !pActor->baseForm || pActor->IsDeleted() || !pActor->GetExtension() || pActor->GetExtension()->IsRemote())
        {
            it = m_joints.erase(it); // the game that has them now finds it by itself
            continue;
        }
        if ((pActor == pPlayer && m_along.pKind) || !pActor->GetNiNode()) // in the hand right now
        {
            ++it;
            continue;
        }
        const Lit cLit = JointOf(pActor);
        if (!cLit.FormId || cNow >= joint.Until)
        {
            if (cLit.FormId)
                TakeOutOfMouth(pActor, true);
            it = m_joints.erase(it);
            continue;
        }
        if (joint.PassTo && cNow >= joint.PassAt)
        {
            Actor* pTo = GetNpc(joint.PassTo);
            const bool cIsReady = pTo && cLit.IsWorn && pTo->GetNiNode() && Distance(pActor, pTo) < kArmsLength && !pActor->IsInCombat() && !pTo->IsInCombat() && !m_smoking.count(it->first) && !(pTo == pPlayer && m_along.pKind) && !IsBusySmoking(pTo);
            if (cIsReady)
                SendJoint(pActor, pTo, cLit.FormId);
            if (cIsReady || cNow > joint.PassAt + 60s)
                joint.PassTo = 0;
        }
        ++it;
    }
}
// Tap for a puff, hold to pass it on
void NpcTalkService::UpdateJointKey() noexcept
{
    const auto cNow = Clock::now();
    bool isDown = s_parts & NotifyNpcsAway::kJoints && m_transport.IsOnline() && VoiceService::IsKeyDown(ModKeys::Code(ModKeys::kJoint));
    if (isDown || m_isJointKeyDown)
    {
        static const BSFixedString s_menus[] = {"Dialogue Menu", "InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "MapMenu", "Journal Menu", "Book Menu", "Lockpicking Menu", "Sleep/Wait Menu", "StatsMenu", "TweenMenu", "FavoritesMenu", "Training Menu", "MessageBoxMenu"};
        const auto* pUi = UI::Get();
        if (pUi && std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acName) { return pUi->GetMenuOpen(acName); }))
        {
            isDown = false;
            m_hasPassed = true; // whatever it was meant for, not this
        }
    }
    if (isDown && !m_isJointKeyDown)
    {
        m_jointKeyAt = cNow;
        m_hasPassed = false;
    }
    if (isDown && !m_hasPassed && cNow - m_jointKeyAt >= kHoldToPass)
    {
        m_hasPassed = true;
        PassJoint();
    }
    if (!isDown && m_isJointKeyDown && !m_hasPassed)
        Puff();
    m_isJointKeyDown = isDown;
}

void NpcTalkService::UpdateView() noexcept
{
    const auto cNow = Clock::now();
    const bool cIsFirst = IsFirstPerson();
    if (cIsFirst)
        m_thirdSince = {};
    else if (m_thirdSince == Clock::time_point{})
        m_thirdSince = cNow;
    if (m_keepsThirdUntil == Clock::time_point{})
        return;
    // The player can't change the view themselves until the script is done with them
    if (cIsFirst && s_keepsThird.exchange(false))
        PlayerCamera::Get()->ForceThirdPerson();
    if (!s_keepsThird || cNow >= m_keepsThirdUntil)
    {
        s_keepsThird = false;
        m_keepsThirdUntil = {};
    }
}

void NpcTalkService::CloseRaces() noexcept
{
    for (const uint32_t cRace : s_openRaces)
    {
        if (auto* pRace = TESForm::GetById(cRace))
            *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(pRace) + m_flagsAt) |= kChildFlag;
    }
    s_openRaces.clear();
    for (const auto& [cBase, cFlags] : m_guarded)
    {
        if (auto* pBase = Cast<TESNPC>(TESForm::GetById(cBase)); pBase && !(cFlags & kInvulnerable))
            pBase->actorData.actorBaseFlags &= ~kInvulnerable;
    }
    m_guarded.clear();
    m_isOpen = false;
}

// Only while a weapon or a spell is out, or raiders go for them too: conversations, adoption and the rest see children as ever
void NpcTalkService::UpdateChildren() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cIsArmed = pPlayer && pPlayer->parentCell && m_transport.IsOnline() && (BattleService::AreChildrenHunted() || (s_parts & NotifyNpcsAway::kKillableChildren && pPlayer->actorState.IsWeaponDrawn()));
    if (!cIsArmed)
    {
        if (m_isOpen)
            CloseRaces();
        return;
    }
    const auto cNow = Clock::now();
    if (m_isOpen && cNow < m_nextChildren)
        return;
    m_isOpen = true;
    m_nextChildren = cNow + 250ms;
    std::vector<Actor*> kids;
    ForEachNear(
        [&](Actor* apActor)
        {
            auto* pExtension = apActor->GetExtension();
            if (apActor->race && pExtension && !pExtension->IsPlayer() && IsPerson(apActor) && IsKid(apActor))
                kids.push_back(apActor);
        });
    // First the ones a quest needs, their race can be the same
    bool hasOne = false;
    for (Actor* pKid : kids)
    {
        auto* pNpc = Cast<TESNPC>(pKid->baseForm);
        if (!pNpc)
            continue;
        if (kNotNeeded.count(pNpc->formID))
        {
            hasOne = true;
            continue;
        }
        m_guarded.try_emplace(pNpc->formID, pNpc->actorData.actorBaseFlags);
        pNpc->actorData.actorBaseFlags |= kInvulnerable;
    }
    for (Actor* pKid : kids)
    {
        if (!hasOne || !kNotNeeded.count(pKid->baseForm->formID) || s_openRaces.count(pKid->race->formID))
            continue;
        uint32_t* pFlags = RaceFlags(pKid);
        if (!pFlags)
            continue;
        m_flagsAt = reinterpret_cast<uint8_t*>(pFlags) - reinterpret_cast<uint8_t*>(pKid->race);
        *pFlags &= ~kChildFlag;
        s_openRaces.insert(pKid->race->formID);
        spdlog::info("{:X} {} isn't safe now", pKid->formID, NameOf(pKid->baseForm));
    }
}

namespace
{
constexpr float kIsInBed = 25.f, kBesideBed = 66.f;

// Where the game itself has somebody who sleeps in it: a bit towards the foot of the bed, turned like the bed. From the mark in the model of
// the common bed, the same as measured with sleeping people. Another number: how far to the side
NiPoint3 SleepsAt(const TESObjectREFR* apBed, float aSide = 0.f) noexcept
{
    constexpr float kToTheFoot = -11.2f;
    const float cSin = std::sin(apBed->rotation.z), cCos = std::cos(apBed->rotation.z);
    NiPoint3 at = apBed->position;
    at.x += aSide * cCos + kToTheFoot * cSin;
    at.y += -aSide * cSin + kToTheFoot * cCos;
    return at;
}

float FromBed(const Actor* apActor, const TESObjectREFR* apBed) noexcept
{
    const NiPoint3 cAt = SleepsAt(apBed);
    return std::hypot(cAt.x - apActor->position.x, cAt.y - apActor->position.y) + std::abs(cAt.z - apActor->position.z);
}

// Beds are furniture, only their names tell them from chairs
uint32_t BedAt(const TESObjectCELL* apCell, const NiPoint3& acSpot) noexcept
{
    for (const TESObjectREFR* pRef : apCell->GetRefsByFormTypes({static_cast<FormType>(40)}))
    {
        if (!pRef || !pRef->baseForm || std::hypot(pRef->position.x - acSpot.x, pRef->position.y - acSpot.y) > kIsInBed || std::abs(pRef->position.z - acSpot.z) > 40.f)
            continue;
        std::string name = NameOf(pRef->baseForm);
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
        if (name.find("bed") != std::string::npos)
            return pRef->formID;
    }
    return 0;
}

// To their feet, and whoever this game moves next to the bed: from on top of it they'd never get down
void LeaveBed(Actor* apActor, uint32_t aBedId) noexcept
{
    const bool cIsMine = apActor->GetExtension() && !apActor->GetExtension()->IsRemote();
    const auto* pBed = Cast<TESObjectREFR>(TESForm::GetById(aBedId));
    if (cIsMine)
        FreeSeat(apActor);
    if (!apActor->GetNiNode() || apActor->IsDead())
        return;
    BSFixedString leave("IdleBedExitStart"), stand("IdleForceDefaultState");
    const bool cLeaves = apActor->SendAnimationEvent(&leave);
    const bool cStands = !cLeaves && apActor->SendAnimationEvent(&stand);
    if (cIsMine && pBed && FromBed(apActor, pBed) < kIsInBed + 15.f)
        apActor->ForcePosition(SleepsAt(pBed, kBesideBed));
    spdlog::info("{:X} gets out of the bed {:X}: leaves {}, stands {}", apActor->formID, aBedId, cLeaves, cStands);
}
} // namespace

bool NpcTalkService::UpdateSleep(Actor* apActor, Hidden& aHidden) noexcept
{
    constexpr float kClose = 100.f;
    constexpr int kMostTries = 5;
    const auto cNow = Clock::now();
    const bool cIsMine = !apActor->GetExtension()->IsRemote();
    const auto* pBed = Cast<TESObjectREFR>(TESForm::GetById(aHidden.BedId));
    const bool cMayLie = pBed && aHidden.HasLooked && !apActor->IsInCombat() && !m_awake.count(apActor->formID) && !m_bodyWays.count(apActor->formID);
    if (!cIsMine) // their place comes from the other game, the pose doesn't
    {
        const bool cIsStill = std::hypot(aHidden.Seen.x - apActor->position.x, aHidden.Seen.y - apActor->position.y) < 5.f;
        aHidden.Seen = apActor->position;
        const bool cIsIn = cMayLie && FromBed(apActor, pBed) < kIsInBed;
        if (aHidden.Lies && !cIsIn)
        {
            LeaveBed(apActor, aHidden.BedId);
            aHidden.Lies = false;
            aHidden.Tries = 0;
        }
        else if (cIsIn && cIsStill && !IsAsleep(apActor) && cNow >= aHidden.NextTry && aHidden.Tries < kMostTries)
        {
            BSFixedString lie("IdleBedLeftEnterInstant");
            aHidden.Lies |= apActor->SendAnimationEvent(&lie);
            aHidden.NextTry = cNow + 3s;
            ++aHidden.Tries;
            spdlog::info("{:X} sleeps in another game, here too: {}", apActor->formID, aHidden.Lies);
        }
        return cIsIn;
    }

    if (!cMayLie)
    {
        if (std::exchange(aHidden.Lies, false))
        {
            aHidden.IsHeld = false;
            LeaveBed(apActor, aHidden.BedId);
        }
        aHidden.Tries = 0;
        aHidden.NextTry = cNow + 2s;
        return m_awake.count(apActor->formID) != 0; // whoever woke them has them for now
    }
    if (!aHidden.Lies)
    {
        if (FromBed(apActor, pBed) > kClose || cNow < aHidden.NextTry)
            return false;
        LetGo(apActor);
        aHidden.Lies = aHidden.IsHeld = true;
        aHidden.Tries = 0;
        aHidden.NextTry = cNow + 500ms;
        NativeVoid<bool>("SetRestrained", apActor, true);
        NativeVoid<bool>("SetDontMove", apActor, true);
        apActor->ForcePosition(SleepsAt(pBed));
        apActor->SetRotation(0.f, 0.f, pBed->rotation.z);
        return true;
    }
    if (IsAsleep(apActor))
    {
        if (!(apActor->flags & kNothingPushes))
            spdlog::info("{:X} sleeps in the bed {:X}, at {:.0f} {:.0f} {:.0f}", apActor->formID, aHidden.BedId, apActor->position.x, apActor->position.y, apActor->position.z);
        apActor->flags |= kNothingPushes; // not before, as with chairs
    }
    else if (cNow >= aHidden.NextTry && aHidden.Tries < kMostTries)
    {
        apActor->flags &= ~kNothingPushes;
        BSFixedString lie(aHidden.Tries % 2 ? "IdleBedRightEnterInstant" : "IdleBedLeftEnterInstant");
        const bool cGoes = apActor->SendAnimationEvent(&lie);
        aHidden.NextTry = cNow + 3s;
        ++aHidden.Tries;
        spdlog::info("{:X} lies down in the bed {:X}, try {}: {}", apActor->formID, aHidden.BedId, aHidden.Tries, cGoes);
    }
    return true;
}

// Only who is at the spot and has nothing else to do there: work, a seat, a smoke and a walk with somebody move them or hold them in their own way
void NpcTalkService::KeepStill(Actor* apActor, Hidden& aHidden) noexcept
{
    if (!apActor->GetNiNode() || !apActor->GetExtension())
        return;
    const uint32_t cId = apActor->formID;
    if (aHidden.Lies || m_smoking.count(cId)) // those set it themselves, and take it away in the end
    {
        aHidden.IsStill = false;
        return;
    }
    const bool cHolds = aHidden.IsHeld && !apActor->GetExtension()->IsRemote() && !apActor->IsDead() && !m_working.count(cId) && !m_trailing.count(cId);
    const auto cWork = m_working.find(cId);
    if (cHolds != aHidden.IsStill && !(cWork != m_working.end() && cWork->second.IsSeat && cWork->second.HasBegun)) // the seat holds them too
        NativeVoid<bool>("SetDontMove", apActor, cHolds);
    aHidden.IsStill = cHolds;
}

void NpcTalkService::LeaveSpot(Actor* apActor, Hidden& aHidden) noexcept
{
    if (std::exchange(aHidden.IsStill, false))
        NativeVoid<bool>("SetDontMove", apActor, false);
    if (std::exchange(aHidden.Lies, false))
        LeaveBed(apActor, aHidden.BedId);
    if (std::exchange(aHidden.IsHeld, false))
        NativeVoid<bool>("SetRestrained", apActor, false);
    LetGo(apActor);
}

bool NpcTalkService::UpdateVisitor(Actor* apActor, Hidden& aHidden) noexcept
{
    const Speaks cWhoSays(WalkRules::kTalked);
    constexpr auto kWalksFor = 14s; // then something is in the way, and they are put there
    constexpr float kIsThere = 90.f, kComesBack = 220.f, kGivesUpAt = 1200.f, kWalksUpTo = 3500.f, kSeesThem = 9000.f;
    const auto cNow = Clock::now();
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!pMe || !pMe->parentCell || (!aHidden.CellId && !aHidden.WorldId))
        return false;
    TESObjectCELL* pCell = nullptr;
    if (aHidden.CellId)
        pCell = pMe->parentCell->formID == aHidden.CellId ? pMe->parentCell : nullptr;
    else if (TESWorldSpace* pWorldSpace = pMe->GetWorldSpace(); pWorldSpace && pWorldSpace->formID == aHidden.WorldId && std::hypot(pMe->position.x - aHidden.Position.x, pMe->position.y - aHidden.Position.y) < kSeesThem)
        pCell = ModManager::Get()->GetCellFromCoordinates(static_cast<int32_t>(std::floor(aHidden.Position.x / 4096.f)), static_cast<int32_t>(std::floor(aHidden.Position.y / 4096.f)), pWorldSpace, false);
    if (!pCell || !pCell->IsAttached())
        return false;

    const float cX = aHidden.Position.x - apActor->position.x, cY = aHidden.Position.y - apActor->position.y, cAway = std::hypot(cX, cY);
    const bool cIsElsewhere = aHidden.CellId ? apActor->parentCell != pCell : apActor->GetWorldSpace() != pMe->GetWorldSpace();
    if (!aHidden.HasLooked && aHidden.IsPlaced)
    {
        const uint32_t cBedId = BedAt(pCell, aHidden.Position);
        if (aHidden.Lies && cBedId != aHidden.BedId)
        {
            aHidden.Lies = aHidden.IsHeld = false;
            LeaveBed(apActor, aHidden.BedId);
        }
        aHidden.BedId = cBedId;
        aHidden.HasLooked = true;
        aHidden.Tries = 0;
    }
    if (!aHidden.IsPlaced || cIsElsewhere || cAway > kWalksUpTo)
    {
        if (cNow < aHidden.At)
            return true;
        LeaveSpot(apActor, aHidden);
        if (apActor->IsDisabled())
            apActor->EnableImpl();
        apActor->MoveTo(pCell, aHidden.Position);
        NativeVoid<bool>("SetRestrained", apActor, true);
        aHidden.IsHeld = true;
        aHidden.IsPlaced = true;
        aHidden.At = cNow + 3s;
        aHidden.Settles = cNow + 8s;
        aHidden.WalksSince = {};
        spdlog::info("{:X} is here on a visit, at {:.0f} {:.0f} {:.0f}", apActor->formID, aHidden.Position.x, aHidden.Position.y, aHidden.Position.z);
        return true;
    }
    if (!apActor->GetNiNode())
        return true;
    NativeVoid<float, bool>("SetAlpha", apActor, 1.f, false);
    if (apActor->GetExtension() && (aHidden.BedId || aHidden.Lies) && UpdateSleep(apActor, aHidden))
        return true;
    if (!apActor->GetExtension() || apActor->GetExtension()->IsRemote())
        return true;
    if (apActor->IsInCombat() || cNow < aHidden.FightsUntil)
    {
        if (aHidden.IsHeld)
            LeaveSpot(apActor, aHidden);
        return true;
    }
    if (cAway > kIsThere && cAway < kGivesUpAt && (cNow < aHidden.Settles || (aHidden.WalksSince != Clock::time_point{} && cNow - aHidden.WalksSince > kWalksFor)))
    {
        LetGo(apActor);
        apActor->ForcePosition(aHidden.Position);
        aHidden.IsHeld = aHidden.HasTurned = false;
        aHidden.WalksSince = {};
    }
    else if (aHidden.IsHeld ? cAway > kComesBack : cAway > kIsThere)
    {
        if (aHidden.WalksSince == Clock::time_point{})
            aHidden.WalksSince = cNow;
        if (std::exchange(aHidden.IsHeld, false))
            NativeVoid<bool>("SetRestrained", apActor, false);
        // As in UpdateWork: the place as seen from the player
        Actor* pFrom = PlayerCharacter::Get();
        const float cToX = aHidden.Position.x - pFrom->position.x, cToY = aHidden.Position.y - pFrom->position.y, cSin = std::sin(pFrom->rotation.z), cCos = std::cos(pFrom->rotation.z);
        KeepNextTo(apActor, pFrom, cToX * cCos - cToY * cSin, cToX * cSin + cToY * cCos, aHidden.Position.z - pFrom->position.z, 0.f, 0.f, 0.f, s_catchUp, 60.f);
        return true;
    }
    aHidden.WalksSince = {};
    if (!aHidden.IsHeld || !aHidden.HasTurned)
    {
        LetGo(apActor);
        apActor->SetRotation(0.f, 0.f, aHidden.Turn);
        NativeVoid<bool>("SetRestrained", apActor, true); // or the day they have at home calls them away
        aHidden.IsHeld = aHidden.HasTurned = true;
    }
    return true;
}

// Again and again for those who are away: a game that takes them over from another player shows them
void NpcTalkService::UpdateHidden() noexcept
{
    const auto cNow = Clock::now();
    for (const auto& [formId, hidden] : m_hidden) // every frame, the bed pushes them away as a chair does
    {
        if (!hidden.Lies)
            continue;
        Actor* pSleeper = GetNpc(formId);
        const auto* pBed = Cast<TESObjectREFR>(TESForm::GetById(hidden.BedId));
        if (pSleeper && pBed && pSleeper->GetNiNode() && pSleeper->GetExtension() && !pSleeper->GetExtension()->IsRemote() && !pSleeper->IsDead() && FromBed(pSleeper, pBed) > 1.5f && FromBed(pSleeper, pBed) < 150.f &&
            pSleeper->flags & kNothingPushes)
            pSleeper->ForcePosition(SleepsAt(pBed));
    }
    if ((m_hidden.empty() && m_stirred.empty()) || cNow < m_nextHidden)
        return;
    m_nextHidden = cNow + 500ms;
    std::erase_if(m_stirred, [cNow](const auto& acStirred) {
        Actor* pActor = Cast<Actor>(TESForm::GetById(acStirred.first));
        if (pActor && !pActor->IsDeleted() && !pActor->IsDead() && (cNow < acStirred.second.Until || pActor->IsInCombat()))
            return false;
        if (pActor && !pActor->IsDeleted())
            pActor->actorValueOwner.SetBaseValue(kConfidence, acStirred.second.Confidence);
        return true;
    });
    for (auto it = m_hidden.begin(); it != m_hidden.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (!pActor || !pActor->baseForm || pActor->IsDeleted())
        {
            it = m_hidden.erase(it);
            continue;
        }
        if (it->second.IsAway && it->second.IsVisit && it->second.IsPlaced && pActor->IsDead()) // stays where they fell
        {
            if (it->second.IsHeld)
                LeaveSpot(pActor, it->second);
            ++it;
            continue;
        }
        if (it->second.IsAway && it->second.IsVisit && HasFolkOrder(it->first)) // their leader needs them elsewhere, NpcFolk.inl
        {
            if (std::exchange(it->second.IsPlaced, false))
                LeaveSpot(pActor, it->second);
            ++it;
            continue;
        }
        if (it->second.IsAway && it->second.IsVisit)
        {
            if (UpdateVisitor(pActor, it->second))
            {
                KeepStill(pActor, it->second);
                ++it;
                continue;
            }
            if (std::exchange(it->second.IsPlaced, false))
                LeaveSpot(pActor, it->second);
        }
        if (it->second.IsAway)
        {
            if (!pActor->IsDisabled() && !pActor->IsDead() && cNow >= it->second.At)
            {
                spdlog::info("{:X} is hidden", it->first);
                pActor->Disable();
            }
            ++it;
            continue;
        }
        if (pActor->IsDisabled())
        {
            spdlog::info("{:X} is shown again", it->first);
            pActor->Enable();
        }
        if (std::exchange(it->second.Lies, false))
            LeaveBed(pActor, it->second.BedId);
        if (it->second.IsVisit)
        {
            if (it->second.IsStill)
                NativeVoid<bool>("SetDontMove", pActor, false);
            NativeVoid<bool>("SetRestrained", pActor, false);
            LetGo(pActor);
            if (!pActor->IsDead())
                pActor->MoveHome();
        }
        if (pActor->GetNiNode())
            NativeVoid<float, bool>("SetAlpha", pActor, 1.f, false);
        it = m_hidden.erase(it);
    }
}

void NpcTalkService::EndTask() noexcept
{
    Actor* pActor = m_task.What == Job::kLoot || m_task.What == Job::kPick ? GetNpc(m_task.FormId) : nullptr;
    if (pActor && pActor->GetNiNode())
    {
        LetGo(pActor);
        NativeVoid("EvaluatePackage", pActor);
    }
    m_task = {};
}

void NpcTalkService::Order(Actor* apActor, const std::string& acOrder) noexcept
{
    if (SharedCharacter::GetFollower(0) != apActor->formID)
        return Refused(apActor, PlayerCharacter::Get(), "order " + acOrder, "you are not travelling with them");
    const auto cNow = Clock::now();
    const auto cSpace = acOrder.find(' ');
    const std::string cVerb = acOrder.substr(0, cSpace), cWords = cSpace == std::string::npos ? std::string() : acOrder.substr(cSpace + 1);
    auto* pExtension = apActor->GetExtension();
    spdlog::info("{:X} is told to {}, {}", apActor->formID, acOrder, pExtension && !pExtension->IsRemote() ? "from here" : "from another game");
    EndTask();
    const auto cSayOnce = [&](const std::string& acText)
    {
        m_task = {};
        m_reports.push_back({apActor->formID, acText, 1, Clock::now() + 6s}); // not while they still answer
    };

    if (cVerb == "sneak" || cVerb == "stand")
    {
        m_sneaks = cVerb == "sneak" ? apActor->formID : 0;
        m_nextSneak = {};
        if (cVerb == "stand" && Native<bool>("IsSneaking", false, apActor))
        {
            BSFixedString stop("SneakStop");
            apActor->SendAnimationEvent(&stop);
        }
        return;
    }
    // The game's own companions look at this number
    apActor->actorValueOwner.SetBaseValue(ActorValueInfo::kWaitingForPlayer, cVerb == "wait" ? 1.f : 0.f);
    if (cVerb == "wait" || cVerb == "come")
    {
        if (const auto it = m_bodyWays.find(apActor->formID); it != m_bodyWays.end())
            it->second.Holds = false;
        if (cVerb == "come")
            m_sneaks = 0;
        NativeVoid("EvaluatePackage", apActor);
        return;
    }

    m_task.FormId = apActor->formID;
    m_task.Since = m_task.Moved = cNow;
    m_task.X = apActor->position.x;
    m_task.Y = apActor->position.y;
    if (cVerb == "back")
    {
        m_task.What = Job::kBackOff;
        return;
    }
    if (cVerb == "attack")
    {
        Actor* pFoe = FindFoe(cWords);
        spdlog::info("{:X} goes for {:X}", apActor->formID, pFoe ? pFoe->formID : 0);
        if (!pFoe)
        {
            cSayOnce("wants you to attack someone, but you see no enemy anywhere");
            return;
        }
        m_task.What = Job::kAttack;
        m_task.TargetId = pFoe->formID;
        return;
    }

    if (cVerb == "pick")
    {
        TESObjectREFR* pShut = FindLock(cWords);
        const std::string cCalled = pShut ? NameOf(pShut->baseForm) : std::string();
        std::string but;
        if (!pShut)
            but = "but there's no door or chest like that close by";
        else if (!IsShut(pShut) && (pShut->baseForm->formType != FormType::Door || IsLoadDoor(pShut)))
            but = "but it isn't locked, they can just open it";
        else if (IsShut(pShut) && LockLevelOf(pShut) > 100)
            but = "but no lockpick opens that one, it needs its key";
        else if (IsShut(pShut) && PicksOf(apActor) <= 0)
            but = "but it's locked and you have no lockpick on you. They could give you some";
        else if (const float cMorals = apActor->GetActorValue(ActorValueInfo::kMorality); IsShut(pShut) && IsBreakingIn(pShut) && (cMorals == 1.f || cMorals >= 3.f))
            but = "but it belongs to somebody else, and breaking in is against what you stand for. Say why in your own way";
        spdlog::info("{:X} is to open {:X} {}, locked {}, level {}, picks {}: {}", apActor->formID, pShut ? pShut->formID : 0, cCalled, pShut && IsShut(pShut), pShut && IsShut(pShut) ? LockLevelOf(pShut) : 0, PicksOf(apActor), but);
        if (!but.empty())
        {
            cSayOnce(fmt::format("wants you to open {}, {}", pShut ? "the " + cCalled : "a lock", but));
            return;
        }
        m_task.What = Job::kPick;
        m_task.TargetId = pShut->formID;
        return;
    }

    TESObjectREFR* pThing = FindLoot(cWords);
    const bool cIsBody = pThing && Cast<Actor>(pThing);
    const void* pIsLocked = FindNative({"ObjectReference"}, "IsLocked");
    std::string why;
    if (!pThing)
        why = "but there's nothing like that close by";
    else if (!cIsBody && IsTheft(pThing))
        why = "but it belongs to somebody else and you're not going to steal it";
    else if (!cIsBody && pIsLocked && PapyrusFunction<bool, TESObjectREFR>(pIsLocked)(pThing))
        why = "but it's locked";
    if (!why.empty())
    {
        cSayOnce(fmt::format("wants you to search {}, {}", pThing ? "the " + NameOf(pThing->baseForm) : "something", why));
        return;
    }
    spdlog::info("{:X} goes to search {:X} {}", apActor->formID, pThing->formID, NameOf(pThing->baseForm));
    m_task.What = Job::kLoot;
    m_task.TargetId = pThing->formID;
}

void NpcTalkService::UpdateOrder() noexcept
{
    const Speaks cWhoSays(WalkRules::kOrder);
    const auto cNow = Clock::now();
    if (cNow < m_nextOrder || (!m_sneaks && m_task.What == Job::kNone))
        return;
    m_nextOrder = cNow + 250ms;
    const uint32_t cFollower = SharedCharacter::GetFollower(0);
    if (m_sneaks && m_sneaks != cFollower)
        m_sneaks = 0;
    if (Actor* pSneaks = m_sneaks && cNow >= m_nextSneak ? GetNpc(m_sneaks) : nullptr)
    {
        m_nextSneak = cNow + 3s;
        if (IsReallyHere(pSneaks) && !pSneaks->IsInCombat() && !Native<bool>("IsSneaking", false, pSneaks))
            NativeVoid("StartSneaking", pSneaks);
    }
    if (m_task.What == Job::kNone)
        return;

    Actor* pActor = GetNpc(m_task.FormId);
    auto* pTarget = Cast<TESObjectREFR>(TESForm::GetById(m_task.TargetId));
    if (!IsReallyHere(pActor) || m_task.FormId != cFollower)
    {
        EndTask();
        return;
    }
    const auto cTakes = cNow - m_task.Since;
    if (m_task.What == Job::kBackOff)
    {
        if (pActor->IsInCombat())
            pActor->StopCombat();
        if (cTakes > kKeepsBackFor)
            EndTask();
        return;
    }
    if (m_task.What == Job::kAttack)
    {
        Actor* pFoe = Cast<Actor>(pTarget);
        if (!IsReallyHere(pFoe) || pFoe->IsDead() || cTakes > kGoesFor)
        {
            EndTask();
            return;
        }
        if (cNow >= m_task.Moved && (!pActor->IsInCombat() || pActor->GetCombatTarget() != pFoe))
        {
            pActor->StartCombat(pFoe);
            m_task.Moved = cNow + 1s;
        }
        return;
    }

    // To the chest or the body, a moment there, and everything in it goes to the player
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!pTarget || !pTarget->baseForm || !pMe->parentCell)
    {
        EndTask();
        return;
    }
    if (pActor->IsInCombat()) // first the fight, then the chest
    {
        LetGo(pActor);
        m_task.Since = m_task.Moved = cNow;
        m_task.There = {};
        m_task.Picked = 0;
        m_task.HasPath = false;
        return;
    }
    const auto cEnd = [&](const std::string& acText)
    {
        m_reports.push_back({pActor->formID, acText, 1, std::max(cNow, m_task.Since + 7s)}); // not while they still answer
        EndTask();
    };
    const std::string cName = NameOf(pTarget->baseForm);
    const float cLeft = std::hypot(pTarget->position.x - pActor->position.x, pTarget->position.y - pActor->position.y);
    if (std::hypot(pActor->position.x - m_task.X, pActor->position.y - m_task.Y) > 60.f)
    {
        m_task.Moved = cNow;
        m_task.X = pActor->position.x;
        m_task.Y = pActor->position.y;
    }
    if (m_task.There == Clock::time_point{} && cLeft < 170.f && std::abs(pTarget->position.z - pActor->position.z) < 130.f)
    {
        m_task.There = cNow;
        LetGo(pActor);
        if (m_task.What == Job::kPick)
            PlayHands(pActor, "IdleLockPick");
        return;
    }
    if (m_task.There != Clock::time_point{} && m_task.What == Job::kPick)
    {
        if (cNow - m_task.There < 2500ms + 3000ms * m_task.Picked)
            return;
        const std::string cLost = m_task.Broke ? fmt::format(" It cost you {} lockpick{}", m_task.Broke, m_task.Broke == 1 ? "" : "s") : std::string();
        if (!IsShut(pTarget))
        {
            OpenIt(pTarget);
            cEnd(fmt::format("asked you to open the {}. It's open now", cName));
            return;
        }
        if (PicksOf(pActor) <= 0)
        {
            cEnd(fmt::format("asked you to pick the lock of the {}. You couldn't do it, and your last lockpick broke.{}", cName, cLost));
            return;
        }
        if (m_task.Picked >= 15)
        {
            cEnd(fmt::format("asked you to pick the lock of the {}. It's too hard for you and you give up.{}", cName, cLost));
            return;
        }
        if (!m_task.Picked++ && IsBreakingIn(pTarget) && FineForLock(pActor))
            m_world.GetOverlayService().SendSystemMessage("Somebody saw that. You have a bounty for it.");
        const int32_t cLevel = LockLevelOf(pTarget), cChance = PickChance(cLevel, pActor->GetActorValue(ActorValueInfo::kLockpicking));
        static std::mt19937 s_dice{std::random_device{}()};
        const int32_t cRoll = std::uniform_int_distribution<int32_t>(1, 100)(s_dice);
        spdlog::info("{:X} tries the lock of {:X}, level {}, chance {}, rolled {}, {} picks", pActor->formID, pTarget->formID, cLevel, cChance, cRoll, PicksOf(pActor));
        if (cRoll <= cChance)
        {
            Lock* pLock = pTarget->GetLock();
            const uint8_t cRaw = pLock->lockLevel;
            pLock->SetLock(false);
            pTarget->LockChange();
            World::Get().GetRunner().Trigger(LockChangeEvent(pTarget->formID, false, cRaw)); // for everybody
            OpenIt(pTarget);
            cEnd(fmt::format("asked you to pick the lock of the {}. You did it, it's open now.{}", cName, cLost));
            return;
        }
        ++m_task.Broke;
        if (auto* pPick = Cast<TESBoundObject>(TESForm::GetById(0xA)))
            pActor->RemoveItem(pPick, 1, ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
        if (m_task.Picked % 2 == 0)
            PlayHands(pActor, "IdleLockPick");
        return;
    }
    if (m_task.There != Clock::time_point{})
    {
        if (cNow - m_task.There < 2500ms)
            return;
        const std::string cGot = TakeAll(pTarget);
        cEnd(cGot.empty() ? fmt::format("sent you to search the {}. You did, and there was nothing in it", cName) : fmt::format("sent you to search the {}. You did, and you hand them all of it: {}", cName, cGot));
        return;
    }
    if (cTakes > kSearches || m_task.Tries > 6)
    {
        spdlog::info("{:X} can't get to {:X}, {} left", pActor->formID, pTarget->formID, cLeft);
        cEnd(fmt::format("sent you to {} the {}, but you can't find a way to get there", m_task.What == Job::kPick ? "open" : "search", cName));
        return;
    }
    if (cNow - m_task.Moved > 4s) // no step for a while: the other way of walking
    {
        ++m_task.Tries;
        m_task.Moved = cNow;
        m_task.UsesPath = !m_task.UsesPath;
        m_task.HasPath = false;
        LetGo(pActor);
        StandUp(pActor);
    }
    if (!m_task.UsesPath)
        WalkTo(pActor, pMe, pTarget->position.x, pTarget->position.y, pTarget->position.z);
    else if (!m_task.HasPath)
        m_task.HasPath = WalkTo(pActor, pTarget, 1.f);
}

// "wears:Steel Armor,drawn:Iron Sword,bloody,": what anyone can see
std::string NpcTalkService::Looks() const noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    std::string looks;
    const auto cAdd = [&](const char* acpWhat, std::string aName)
    {
        std::replace(aName.begin(), aName.end(), ',', ' ');
        looks += fmt::format("{}{},", acpWhat, aName.substr(0, 40));
    };
    if (TESForm* pBody = m_wears ? TESForm::GetById(m_wears) : nullptr)
        cAdd("wears:", NameOf(pBody));
    else if (m_bareSince != Clock::time_point{})
        cAdd("naked", {});
    if (pMe->actorState.IsWeaponDrawn())
    {
        TESForm* pWeapon = pMe->GetEquippedWeapon(1);
        cAdd("drawn:", pWeapon ? NameOf(pWeapon) : std::string());
    }
    if (pMe->GetActorValue(ActorValueInfo::kHealth) < pMe->GetActorPermanentValue(ActorValueInfo::kHealth) * 0.35f)
        cAdd("wounded", {});
    if (!m_kills.empty() && cNow - m_kills.back().At < kStillBloody)
        cAdd("bloody", {});
    const auto it = std::find_if(m_kills.rbegin(), m_kills.rend(), [&](const Kill& acKill) { return acKill.IsBig && cNow - acKill.At < kStillTalked; });
    if (it != m_kills.rend())
        cAdd("killed:", it->Name);
    return looks;
}

void NpcTalkService::UpdateNotice() noexcept
{
    const auto cNow = Clock::now();
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (cNow < m_nextNotice)
        return;
    m_nextNotice = cNow + 2s;
    if (!(s_parts & NotifyNpcsAway::kReacts) || !m_transport.IsOnline() || !IsReallyHere(pMe) || pMe->IsDead() || SharedCharacter::IsLoadingScreenUp())
        return;

    for (auto it = m_struck.begin(); it != m_struck.end();)
    {
        Actor* pStruck = Cast<Actor>(TESForm::GetById(it->first));
        if (pStruck && pStruck->baseForm && pStruck->IsDead())
        {
            const std::string cName = NameOf(pStruck->baseForm);
            std::string low = cName + " " + NameOf(pStruck->race);
            std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const bool cIsBig = HasAny(low, {"dragon", "giant", "mammoth", "troll", "hagraven", "centurion", "spriggan", "sabre", "werewolf", "deathlord"}) && low.find("dragonborn") == std::string::npos;
            m_kills.push_back({cName, cIsBig, cNow});
            if (m_kills.size() > 20)
                m_kills.pop_front();
        }
        else if (pStruck && cNow - it->second < 120s)
        {
            ++it;
            continue;
        }
        it = m_struck.erase(it);
    }

    uint32_t body = 0;
    for (const auto& entry : pMe->GetWornArmor().Entries)
    {
        const uint32_t cId = m_world.GetModSystem().GetGameId(entry.BaseId);
        const auto* pArmor = Cast<TESObjectARMO>(TESForm::GetById(cId));
        if (pArmor && pArmor->slotType & kBodySlot)
            body = cId;
    }
    if (body && m_wears && body != m_wears)
        m_dressedAt = cNow;
    if (body || SharedCharacter::IsInBeastForm())
        m_bareSince = {};
    else if (m_bareSince == Clock::time_point{})
        m_bareSince = cNow;
    if (body || cNow - m_bareSince > 6s) // not in the middle of changing
        m_wears = body;
    if (!pMe->actorState.IsWeaponDrawn())
        m_drawnSince = {};
    else if (m_drawnSince == Clock::time_point{})
        m_drawnSince = cNow;

    if (m_nextRemark == Clock::time_point{}) // just arrived
        m_nextRemark = cNow + 30s;
    static const BSFixedString s_menus[] = {"Dialogue Menu", "Loading Menu", "Console", "Sleep/Wait Menu", "RaceSex Menu", "Lockpicking Menu", "InventoryMenu", "BarterMenu", "ContainerMenu", "MapMenu", "Journal Menu"};
    const auto* pUi = UI::Get();
    const bool cIsBusy = m_outing.FormId || m_along.pKind || !m_leading.empty() || !m_plans.empty() || m_question.FormId || m_task.What != Job::kNone || !m_speakers.empty() || pMe->IsInCombat();
    if (cIsBusy || cNow < m_nextRemark || cNow - m_lastTalk < 25s || Native<bool>("IsSneaking", false, pMe) || (pUi && std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acMenu) { return pUi->GetMenuOpen(acMenu); })))
        return;
    while (!m_remarks.empty() && cNow - m_remarks.front() > 3600s)
        m_remarks.pop_front();
    if (m_remarks.size() >= kMostRemarks)
        return;

    std::vector<std::string> seen;
    const auto cSince = [&](Clock::time_point aAt) { return aAt == Clock::time_point{} ? 0s : std::chrono::duration_cast<std::chrono::seconds>(cNow - aAt); };
    const auto cKilled = m_kills.empty() ? 9999s : cSince(m_kills.back().At);
    if (cKilled < 300s && m_kills.back().IsBig)
        seen.emplace_back("killed");
    if (cSince(m_bareSince) > 8s)
        seen.emplace_back("naked");
    if (cSince(m_drawnSince) > 6s)
        seen.emplace_back("drawn");
    if (pMe->GetActorValue(ActorValueInfo::kHealth) < pMe->GetActorPermanentValue(ActorValueInfo::kHealth) * 0.35f)
        seen.emplace_back("wounded");
    if (cKilled < 240s)
        seen.emplace_back("bloody");
    if (cSince(m_dressedAt) > 8s && cSince(m_dressedAt) < 900s)
        seen.emplace_back("new");
    std::erase_if(
        seen,
        [&](const std::string& acWhat)
        {
            const auto it = m_noticed.find({0u, acWhat});
            return it != m_noticed.end() && cNow - it->second < kSameRemarkAny;
        });
    if (seen.empty())
        return;

    Actor* pBest = nullptr;
    std::string what;
    float best = kNotices;
    for (Actor* pActor : PeopleAround(kNotices))
    {
        const auto it = std::find_if(
            seen.begin(), seen.end(),
            [&](const std::string& acWhat)
            {
                if (acWhat == "drawn" && pActor->formID == SharedCharacter::GetFollower(0)) // they know why
                    return false;
                const auto cAt = m_noticed.find({pActor->formID, acWhat});
                return cAt == m_noticed.end() || cNow - cAt->second > kSameRemark;
            });
        const float cDistance = Distance(pActor, pMe);
        if (it == seen.end() || cDistance >= best || !Native<bool>("HasLOS", false, pActor, static_cast<TESObjectREFR*>(pMe)))
            continue;
        pBest = pActor;
        what = *it;
        best = cDistance;
    }
    if (!pBest)
        return;
    m_notice = what;
    const bool cIsTold = Tell(pBest, "is close by", true, true);
    m_notice.clear();
    if (!cIsTold)
        return;
    spdlog::info("{:X} notices something about this player: {}", pBest->formID, what);
    m_spokeUp[pBest->formID] = m_lastTalk = cNow;
    m_lastListener = pBest->formID; // the player can just answer
    m_noticed[{0u, what}] = m_noticed[{pBest->formID, what}] = cNow;
    m_remarks.push_back(cNow);
    m_nextRemark = cNow + std::chrono::seconds(Dice(90, 180));
    m_nextFirst = std::max(m_nextFirst, cNow + 120s);
}

namespace
{
constexpr float kOddNear = 2500.f;    // from the player
constexpr float kOddWitness = 1400.f; // from whoever sees it
constexpr float kInTheAir = 130.f, kInTheFloor = -70.f; // over what can be walked on: more than a table, more than the knees
constexpr auto kOddSettles = 20s;     // after a loading screen
constexpr auto kOddTurns = 3s;
constexpr auto kOddSame = 1800s;      // about the same person and thing
constexpr auto kOddAny = 90s;
constexpr float kStep = 12.f; // a foot is in front of the body or behind it
constexpr int32_t kSteps = 8;

// How high they are over the closest thing to walk on right above or below them. False where there is none.
bool OverTheFloor(const Actor* apActor, float& aOut) noexcept
{
    const auto& cAt = apActor->position;
    bool hasFloor = false;
    for (const NavPath::Mesh& cMesh : MeshesAround())
    {
        for (uint32_t i = 0; i < cMesh.TriangleCount; ++i)
        {
            const NavPath::Triangle& cTriangle = cMesh.Triangles[i];
            if (cTriangle.Flags & NavPath::Triangle::kDeleted)
                continue;
            const NavPath::Point &cA = cMesh.Corners[cTriangle.Corners[0]], &cB = cMesh.Corners[cTriangle.Corners[1]], &cC = cMesh.Corners[cTriangle.Corners[2]];
            const float cArea = (cB.X - cA.X) * (cC.Y - cA.Y) - (cB.Y - cA.Y) * (cC.X - cA.X);
            if (std::abs(cArea) < 1.f)
                continue;
            const float cU = ((cB.X - cAt.x) * (cC.Y - cAt.y) - (cB.Y - cAt.y) * (cC.X - cAt.x)) / cArea;
            const float cV = ((cC.X - cAt.x) * (cA.Y - cAt.y) - (cC.Y - cAt.y) * (cA.X - cAt.x)) / cArea;
            if (cU < 0.f || cV < 0.f || cU + cV > 1.f)
                continue;
            const float cOver = cAt.z - (cU * cA.Z + cV * cB.Z + (1.f - cU - cV) * cC.Z);
            if (!hasFloor || std::abs(cOver) < std::abs(aOut))
                aOut = cOver;
            hasFloor = true;
        }
    }
    return hasFloor;
}

// Head and hips over the feet, in the game's own units
bool HeightsOf(Actor* apActor, float& aHead, float& aHips) noexcept
{
    constexpr size_t kWorldHeight = 0xA8; // of a node
    static BSFixedString s_head("NPC Head [Head]"), s_hips("NPC Pelvis [Pelv]");
    auto* pRoot = apActor->GetNiNode();
    const auto* pHead = pRoot ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_head)) : nullptr;
    const auto* pHips = pRoot ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_hips)) : nullptr;
    if (!pHead || !pHips)
        return false;
    aHead = *reinterpret_cast<const float*>(pHead + kWorldHeight) - apActor->position.z;
    aHips = *reinterpret_cast<const float*>(pHips + kWorldHeight) - apActor->position.z;
    return true;
}
// The left foot, seen from the middle of the body
bool FootOf(Actor* apActor, float& aX, float& aY) noexcept
{
    constexpr size_t kWorldX = 0xA0, kWorldY = 0xA4; // of a node
    static BSFixedString s_foot("NPC L Foot [Lft ]");
    auto* pRoot = apActor->GetNiNode();
    const auto* pFoot = pRoot ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_foot)) : nullptr;
    if (!pFoot)
        return false;
    aX = *reinterpret_cast<const float*>(pFoot + kWorldX) - apActor->position.x;
    aY = *reinterpret_cast<const float*>(pFoot + kWorldY) - apActor->position.y;
    return true;
}
} // namespace

bool NpcTalkService::PutOnFloor(Actor* apActor) noexcept
{
    float over = 0.f;
    if (!OverTheFloor(apActor, over) || std::abs(over) < 20.f)
        return false;
    NiPoint3 to = apActor->position;
    to.z += 8.f - over;
    apActor->ForcePosition(to);
    return true;
}

void NpcTalkService::UpdateOdd() noexcept
{
    const auto cNow = Clock::now();
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (cNow < m_nextOddTurn)
        return;
    m_nextOddTurn = cNow + 100ms;
    if (!(s_moreParts & NotifyNpcsAway::kOddThings) || !m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || SharedCharacter::IsLoadingScreenUp() || UI::Get()->IsGamePaused())
    {
        m_oddFrom = cNow + kOddSettles;
        m_odd.clear();
        return;
    }
    // People are still being put in their places
    if (std::exchange(m_oddCell, pMe->parentCell->formID) != pMe->parentCell->formID && !pMe->parentCell->worldspace)
        m_oddFrom = cNow + kOddSettles;

    std::vector<Actor*> around;
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == pMe || !pActor->baseForm || pActor->IsDisabled() || pActor->IsDeleted() || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsPlayer() || Distance(pActor, pMe) > kOddNear)
            continue;
        around.push_back(pActor);
        Odd& odd = m_odd[pActor->formID];
        const float cHeading = pActor->rotation.z;
        if (odd.Seen == Clock::time_point{} || cNow - odd.Turned > kOddTurns || std::hypot(pActor->position.x - odd.X, pActor->position.y - odd.Y) > 60.f)
        {
            if (std::hypot(pActor->position.x - odd.X, pActor->position.y - odd.Y) > 60.f || odd.Seen == Clock::time_point{})
            {
                odd.Stood = cNow;
                odd.Foot = odd.Steps = 0;
            }
            odd.X = pActor->position.x;
            odd.Y = pActor->position.y;
            odd.Turned = cNow;
            odd.Turn = 0.f;
        }
        else
            odd.Turn += std::remainder(cHeading - odd.Heading, 6.2831853f);
        odd.Heading = cHeading;
        odd.Seen = cNow;
        // "Is walking" also stays on for people who wait or just stand there. Their feet tell
        float footX = 0.f, footY = 0.f;
        if (pActor->actorState.flags1 & 0xF && cNow - odd.Stood > 5s && FootOf(pActor, footX, footY))
        {
            const float cFront = footX * std::sin(cHeading) + footY * std::cos(cHeading);
            const int32_t cFoot = cFront > kStep ? 1 : cFront < -kStep ? -1 : odd.Foot;
            if (cFoot != odd.Foot)
            {
                odd.Steps = cNow - odd.Step > 1500ms ? 1 : odd.Steps + 1;
                odd.Step = cNow;
                odd.Foot = cFoot;
            }
        }
    }
    if (cNow < m_nextOdd)
        return;
    m_nextOdd = cNow + 1s;
    std::erase_if(m_odd, [&](const auto& acEntry) { return cNow - acEntry.second.Seen > 10s; });
    if (around.empty() || cNow < m_oddFrom)
        return;

    // The floor is the only expensive one: one person at a time
    const uint32_t cFloorOf = around[++m_oddFloor % around.size()]->formID;
    Actor* pFound = nullptr;
    std::string found;
    for (Actor* pActor : around)
    {
        Odd& odd = m_odd[pActor->formID];
        const std::string cName = NameOf(pActor->baseForm);
        const bool cIsDead = pActor->IsDead();
        const uint32_t cFlags = pActor->actorState.flags1;
        const bool cIsHim = cName == "Dragonborn"; // he has wings
        const auto* pNpc = Cast<TESNPC>(pActor->baseForm);
        const bool cIsUnique = pNpc && pNpc->actorData.actorBaseFlags & (1 << 5);
        if (cName.empty() || !IsPerson(pActor) || IsKid(pActor) || BattleService::IsFighting(pActor->formID) || pActor->IsInCombat())
        {
            odd.What.clear();
            odd.IsSure = false;
            continue;
        }
        odd.WasAlive |= !cIsDead;
        const bool cIsFree = !cIsDead && !pActor->actorState.IsInFurniture() && !pActor->actorState.IsKnockedDown() && !pActor->actorState.IsBleedingOut() && !(cFlags & (1 << 10 | 7 << 18)) && // swims or flies
                             Native<int32_t>("GetSleepState", 0, pActor) == 0 && !Native<void*>("GetCurrentScene", nullptr, pActor) && !m_working.count(pActor->formID) && !m_smoking.count(pActor->formID) && !m_gestures.count(pActor->formID);
        float head = 0.f, hips = 0.f, over = 0.f;
        const bool cHasHeights = HeightsOf(pActor, head, hips);
        std::string what;
        auto lasts = 5s;
        if (cIsDead)
        {
            if (odd.WasAlive && cHasHeights && head > 75.f && head - hips > 30.f)
                what = "standsdead"; // some hang or sit where they do on purpose, those were never alive here
        }
        else if (cIsUnique && std::any_of(around.begin(), around.end(), [&](const Actor* apOther) { return apOther != pActor && apOther->baseForm == pActor->baseForm && !apOther->IsDead(); }))
            what = "twice";
        else if (std::abs(odd.Turn) > 7.5f)
        {
            what = "spins";
            lasts = 0s;
        }
        else if (cIsFree && cHasHeights && std::abs(head - hips) < 18.f)
        {
            what = "lies";
            lasts = 12s;
        }
        else if (cIsFree && cFlags & 0xF && cFlags & (7 << 6) && cNow - odd.Stood > 9s && odd.Steps >= kSteps && cNow - odd.Step < 1500ms)
        {
            what = "wall";
            lasts = 0s;
        }
        else if (cIsFree && cIsUnique && !cIsHim)
        {
            const auto cWorn = pActor->GetWornArmor();
            const bool cIsDressed = std::any_of(
                cWorn.Entries.begin(), cWorn.Entries.end(),
                [&](const auto& acEntry)
                {
                    const auto* pArmor = Cast<TESObjectARMO>(TESForm::GetById(m_world.GetModSystem().GetGameId(acEntry.BaseId)));
                    return pArmor && pArmor->slotType & kBodySlot;
                });
            if (!cIsDressed)
            {
                what = "naked";
                lasts = 15s;
            }
        }
        if (what.empty() && cIsFree && !cIsHim)
        {
            const bool cWasOff = odd.What == "floats" || odd.What == "sunk";
            if (pActor->formID == cFloorOf || cWasOff)
            {
                if (OverTheFloor(pActor, over) && cNow - odd.Stood > 3s)
                    what = over > kInTheAir ? "floats" : over < kInTheFloor ? "sunk" : "";
            }
        }
        if (what != odd.What)
        {
            odd.What = what;
            odd.Since = cNow;
        }
        odd.IsSure = !what.empty() && cNow - odd.Since >= lasts;
        if (what.empty() || cNow - odd.Since < lasts || pFound)
            continue;
        const auto it = m_oddTold.find({pActor->formID, what});
        if (it != m_oddTold.end() && cNow - it->second < kOddSame)
            continue;
        if (it == m_oddTold.end())
        {
            spdlog::warn("Odd: {:X} {} {}, at {:.0f} {:.0f} {:.0f}, {:.0f} over the floor, head {:.0f}, hips {:.0f}, flags {:X}, remote {}", pActor->formID, cName, what, pActor->position.x, pActor->position.y, pActor->position.z, over, head, hips, cFlags, pActor->GetExtension()->IsRemote());
            m_oddTold[{pActor->formID, what}] = cNow - kOddSame; // in the log once, but nobody has said anything yet
        }
        pFound = pActor;
        found = what;
    }
    if (!pFound || cNow < m_nextOddTold || !m_speakers.empty() || cNow - m_lastTalk < 10s || pMe->IsInCombat() || pMe->IsDead())
        return;

    Actor* pWitness = nullptr;
    float best = kOddWitness;
    for (Actor* pActor : PeopleAround(kNotices * 2.f))
    {
        const float cDistance = Distance(pActor, pFound);
        if (pActor == pFound || m_odd[pActor->formID].What == found || cDistance >= best || NameOf(pActor->baseForm) == "Dragonborn" || !Native<bool>("HasLOS", false, pActor, static_cast<TESObjectREFR*>(pFound)))
            continue;
        pWitness = pActor;
        best = cDistance;
    }
    GameId id{};
    if (!pWitness || !m_world.GetModSystem().GetServerModId(pFound->formID, id))
        return;
    std::string name = NameOf(pFound->baseForm);
    std::replace(name.begin(), name.end(), '|', ' ');
    if (!Tell(pWitness, fmt::format("odd:{}|{}|{:x}|{:.0f}|{:.0f}|{:.0f}|{:.0f}|{}", found, name, pFound->formID, pFound->position.x, pFound->position.y, pFound->position.z, best / kMeter, pFound->GetExtension()->IsRemote() ? "theirs" : "mine"), true))
        return;
    spdlog::info("{:X} notices that {:X} {}", pWitness->formID, pFound->formID, found);
    LookAt(pWitness, pFound);
    m_oddTold[{pFound->formID, found}] = cNow;
    m_nextOddTold = cNow + kOddAny;
    m_lastTalk = cNow;
    m_lastListener = pWitness->formID; // the player can just answer
}

// What a merchant is to the helper, and what this player has in the purse
// What somebody does for gold in the game's own dialogue
std::string NpcTalkService::ServesTraits(Actor* apActor) const noexcept
{
    if (!(s_parts & NotifyNpcsAway::kRefuses) || IsKid(apActor))
        return {};
    static constexpr uint32_t s_rides[] = {0x17F04, 0xDDDA8, 0x02016849, 0x03007890}; // carriages, ferries, the driver of one's own house
    static constexpr uint32_t s_rooms[] = {0x5091B, 0x9CC97};
    static constexpr uint32_t s_goods[] = {0x51596, 0x5091B, 0x5091C, 0x5091D, 0x50921, 0x7F6BE, 0x806A8, 0x806A9, 0x806AA};
    static constexpr uint32_t s_lessons[] = {0xE3A49};
    const auto isAny = [&](const auto& acFactions) { return std::any_of(std::begin(acFactions), std::end(acFactions), [&](const uint32_t cFaction) { return IsIn(apActor, cFaction); }); };
    std::string serves;
    const auto add = [&](bool aHas, const char* acpWhat)
    {
        if (aHas)
            serves += (serves.empty() ? "serves:" : ";") + std::string(acpWhat);
    };
    add(isAny(s_rides), "ride");
    add(isAny(s_rooms), "room");
    add(isAny(s_goods), "trade");
    add(isAny(s_lessons), "training");
    return serves.empty() ? serves : serves + ",";
}

bool NpcTalkService::RefusalAct(Actor* apActor, bool aIsMe, const std::string& acAction) noexcept
{
    uint32_t formId = 0;
    if (acAction == "refuse" || acAction == "serve")
    {
        if (aIsMe && acAction == "refuse")
            m_refused.insert(apActor->formID);
        else if (aIsMe)
            m_refused.erase(apActor->formID);
        return true;
    }
    if (std::sscanf(acAction.c_str(), "refuses %x", &formId) != 1) // the first one is nobody: the list starts again
        return false;
    if (aIsMe && !formId)
        m_refused.clear();
    else if (aIsMe)
        m_refused.insert(formId);
    return true;
}

// Only what is for sale to anybody. Everything else, quests above all, stays open.
// Soldiers and guards near the player wait their turn: one at a time, at most four of them within half a minute
static bool HasToWait(Actor* apActor) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!apActor || !pPlayer || apActor == pPlayer || !apActor->baseForm)
        return false;
    const std::string cName = NameOf(apActor->baseForm);
    static const char* const s_military[] = {"Soldier", "Guard", "Archer", "Legionnaire", "Stormcloak", "Imperial", "Warrior", "Captain"};
    if (std::none_of(std::begin(s_military), std::end(s_military), [&](const char* acpWord) { return cName.find(acpWord) != std::string::npos; }) || Distance(apActor, pPlayer) > 3000.f)
        return false;
    static std::mutex s_lock;
    static std::map<uint32_t, std::chrono::steady_clock::time_point> s_spoke;
    const auto cNow = std::chrono::steady_clock::now();
    std::scoped_lock _(s_lock);
    for (auto it = s_spoke.begin(); it != s_spoke.end();)
        it = cNow - it->second > std::chrono::seconds(30) ? s_spoke.erase(it) : std::next(it);
    for (const auto& [formId, at] : s_spoke)
        if (formId != apActor->formID && cNow - at < std::chrono::seconds(4))
            return true;
    if (s_spoke.size() >= 4 && !s_spoke.count(apActor->formID))
        return true;
    s_spoke[apActor->formID] = cNow;
    return false;
}

bool NpcTalkService::IsHushed(Actor* apActor) noexcept
{
    if (apActor && s_lawSpeaks == apActor->formID)
    {
        std::scoped_lock _(s_hushLock);
        if (std::chrono::steady_clock::now() < s_lawSpeaksUntil)
            return false;
    }
    if (HasToWait(apActor))
        return true;
    if (!apActor || !(s_parts & NotifyNpcsAway::kOwnWords) || apActor->IsInCombat())
        return false;
    std::scoped_lock _(s_hushLock);
    const auto it = s_hushed.find(apActor->formID);
    return it != s_hushed.end() && std::chrono::steady_clock::now() < it->second;
}

void NpcTalkService::OnOwnLine(uint32_t aFormId, bool aIsPlayer, const char* acpText) noexcept
{
    if (!acpText || !(s_moreParts & NotifyNpcsAway::kHeard))
        return;
    std::string text = std::string(acpText).substr(0, 300);
    std::replace_if(text.begin(), text.end(), [](unsigned char c) { return c < 32; }, ' ');
    if (std::none_of(text.begin(), text.end(), [](unsigned char c) { return std::isalpha(c) || c >= 0x80; }))
        return;
    std::scoped_lock _(s_hushLock);
    s_ownLineAt = std::chrono::steady_clock::now();
    if (s_ownLines.size() < 60 && (s_ownLines.empty() || s_ownLines.back().Text != text))
        s_ownLines.push_back({aFormId, aIsPlayer, std::move(text)});
}

// "heard:>what the player said<newline><what they said", in pieces the server lets through
void NpcTalkService::HeardUpdate(bool aIsNow) noexcept
{
    std::vector<OwnLine> lines;
    {
        std::scoped_lock _(s_hushLock);
        if (s_ownLines.empty())
            return;
        // Talk menu shut: over in a moment, so a question out loud right after it finds them knowing what was picked
        static const BSFixedString s_talkMenu("Dialogue Menu");
        const auto cQuiet = std::chrono::steady_clock::now() - s_ownLineAt;
        auto* pUi = UI::Get();
        if (!aIsNow && cQuiet < kDialogueOver && (cQuiet < 1500ms || !pUi || pUi->GetMenuOpen(s_talkMenu)))
            return;
        lines.swap(s_ownLines);
    }
    std::string text;
    uint32_t speaker = 0;
    const auto cSend = [&]
    {
        if (text.empty())
            return;
        // Right ahead of a talk it can't wait for the next round of reports
        Actor* pActor = aIsNow && m_transport.IsOnline() ? GetNpc(speaker) : nullptr;
        if (!pActor || !Tell(pActor, "heard:" + text, true))
        {
            Report(speaker, "heard:" + text);
            m_reports.back().Tries = 1;
        }
        text.clear();
    };
    for (const OwnLine& line : lines)
    {
        if (line.FormId != speaker || text.size() + line.Text.size() > 480)
            cSend();
        speaker = line.FormId;
        text += (text.empty() ? "" : "\n") + std::string(line.IsPlayer ? ">" : "<") + line.Text;
        // and whoever stands there has heard it
        if (Actor* pOther = GetNpc(line.FormId))
            Noted(line.IsPlayer ? PlayerCharacter::Get() : pOther, line.Text, line.IsPlayer ? pOther : PlayerCharacter::Get(), false);
    }
    cSend();
}

namespace
{
// The quests this player follows, for the one who is asked along
std::string FollowedQuests() noexcept
{
    std::string names;
    int count = 0;
    for (const TESQuest* pQuest : ModManager::Get()->quests)
    {
        if (!pQuest || !pQuest->IsActive() || !pQuest->IsEnabled() || pQuest->flags & (TESQuest::Completed | TESQuest::Failed) || pQuest->type == TESQuest::Type::None)
            continue;
        const char* cpName = pQuest->fullName.value.AsAscii();
        if (!cpName || !*cpName || std::strchr(cpName, '<') || ++count > 3)
            continue;
        names += (names.empty() ? "\"" : ", \"") + std::string(cpName) + "\"";
    }
    return names;
}

// A line of the Dragonborn's own menu (TogetherDragonborn.esp), the way it's said to him. Nothing: the game shows the lines under it.
// Empty: there's nothing to say
std::optional<std::string> SaidToHim(const std::string& acText) noexcept
{
    static constexpr const char* s_asItIs[] = {"Will you come with me for a while?", "You can go home now. Thank you for coming along.", "Is a war about to break out anywhere?", "Who holds which land right now?", "What are you doing today?", "I want to talk with you. Will you listen?", "I submit."};
    if (std::any_of(std::begin(s_asItIs), std::end(s_asItIs), [&](const char* acpLine) { return acText == acpLine; }))
        return acText;
    if (acText == "Will you do a quest with me?")
    {
        const std::string cNames = FollowedQuests();
        return cNames.empty() ? acText : acText + " I am on " + cNames + ".";
    }
    if (acText.size() > 4 && acText.rfind("To ", 0) == 0 && acText.back() == '.')
        return fmt::format("Which way is it to {}? Walk me to the road and show me, please.", acText.substr(3, acText.size() - 4));
    if (acText == "Never mind.")
        return std::string{};
    return std::nullopt;
}
} // namespace

// Closes his menu, not from inside of its own click, and says it to him
void NpcTalkService::MenuPickUpdate() noexcept
{
    if (!m_menuPick.FormId)
        return;
    static const BSFixedString s_dialogue("Dialogue Menu");
    auto* pUi = UI::Get();
    if (pUi && pUi->GetMenuOpen(s_dialogue))
    {
        if (Clock::now() - m_menuPick.Since < 5s)
            pUi->CloseAllMenus();
        else
            m_menuPick = {};
        return;
    }
    Actor* pActor = GetNpc(m_menuPick.FormId);
    const std::string cWords = std::move(m_menuPick.Words);
    m_menuPick = {};
    if (!pActor || cWords.empty() || !Tell(pActor, cWords, false))
        return;
    m_lastListener = pActor->formID; // whatever is spoken next is meant for him too
    m_lastTalk = Clock::now();
}

bool NpcTalkService::OnTopicPicked(uint32_t aSpeakerId, const char* acpText) noexcept
{
    if (acpText && m_transport.IsOnline() && DragonbornService::IsHim(Cast<Actor>(TESForm::GetById(aSpeakerId))))
    {
        if (auto words = SaidToHim(acpText))
        {
            spdlog::info("Picked in the Dragonborn's menu: {}, said to him: {}", acpText, *words);
            m_menuPick = {aSpeakerId, std::move(*words), Clock::now()};
            return true;
        }
    }
    m_topicSpeaker = aSpeakerId;
    OnOwnLine(aSpeakerId, true, acpText);
    // "My name is ...", or a line with the name in it: from now on they know who this is
    if (acpText && m_transport.IsOnline() && !m_toldName.count(aSpeakerId))
    {
        const std::string cSaid = acpText, cName = NameOf(PlayerCharacter::Get()->baseForm);
        if ((cName.size() > 2 && cSaid.find(cName) != std::string::npos) || cSaid.find("My name is") != std::string::npos || cSaid.find("my name is") != std::string::npos || cSaid.find("My name's") != std::string::npos || cSaid.find("my name's") != std::string::npos)
        {
            m_toldName.insert(aSpeakerId);
            Report(aSpeakerId, "named:");
            m_reports.back().Tries = 1;
        }
    }
    if (!acpText || !(s_parts & NotifyNpcsAway::kRefuses) || !m_transport.IsOnline() || !m_refused.count(aSpeakerId))
        return false;
    std::string low = acpText;
    std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static constexpr std::pair<const char*, const char*> s_lines[] = {
        {"hire your carriage", "a ride"}, {"i need a ride", "a ride"}, {"i want to stop at", "a ride"}, {"take me near the castle", "a ride"},
        {"rent a room", "a room"}, {"rent the attic room", "a room"}, {"rent tiber septim", "a room"},
        {"for sale?", "your goods"}, {"anything to trade?", "your goods"}, {"what do you have to trade?", "your goods"}, {"wanted to buy some spells", "your goods"},
        {"looking to buy something", "your goods"}, {"show me your wares", "your goods"},
        {"training in ", "lessons"}, {"training for ", "lessons"}, {"ready for more training", "lessons"}};
    const char* cpWants = nullptr;
    for (const auto& [cpLine, cpWhat] : s_lines)
        cpWants = !cpWants && low.find(cpLine) != std::string::npos ? cpWhat : cpWants;
    if (!cpWants && low.find(" gold)") != std::string::npos) // where to: "Riften. (50 gold)"
    {
        static constexpr const char* s_towns[] = {"dawnstar. (", "falkreath. (", "markarth. (", "morthal. (", "riften. (", "solitude. (", "whiterun. (", "windhelm. (", "winterhold. ("};
        if (std::any_of(std::begin(s_towns), std::end(s_towns), [&](const char* acpTown) { return low.rfind(acpTown, 0) == 0; }))
            cpWants = "a ride";
    }
    if (!cpWants)
        return false;
    spdlog::info("{:X} doesn't serve this player: {}", aSpeakerId, acpText);
    m_refusal = {aSpeakerId, cpWants, Clock::now()};
    return true;
}

// Closes the menu, not from inside of its own click, and lets them say why
void NpcTalkService::RefusalUpdate() noexcept
{
    static const BSFixedString s_dialogue("Dialogue Menu"), s_barter("BarterMenu"), s_training("Training Menu");
    auto* pUi = UI::Get();
    if (!pUi || (!m_refusal.FormId && (m_refused.empty() || !m_refused.count(m_topicSpeaker))))
        return;
    const bool cIsTrading = pUi->GetMenuOpen(s_barter), cIsLearning = pUi->GetMenuOpen(s_training);
    if (!m_refusal.FormId && (cIsTrading || cIsLearning)) // with a line that isn't on the list
        m_refusal = {m_topicSpeaker, cIsLearning ? "lessons" : "your goods", Clock::now()};
    if (!m_refusal.FormId)
        return;
    if (cIsTrading || cIsLearning || pUi->GetMenuOpen(s_dialogue))
    {
        if (Clock::now() - m_refusal.Since < 5s)
            pUi->CloseAllMenus();
        else
            m_refusal = {};
        return;
    }
    Actor* pActor = GetNpc(m_refusal.FormId);
    const std::string cWants = m_refusal.cpWants;
    m_refusal = {};
    m_topicSpeaker = 0;
    if (pActor && !pActor->IsDead())
        static_cast<void>(Tell(pActor, "asks you for " + cWants + " as if nothing had happened, though you turned them away", true));
}

std::string NpcTalkService::DebtTraits(Actor* apActor) const noexcept
{
    if (!(s_parts & NotifyNpcsAway::kDebts) || IsKid(apActor))
        return {};
    std::string traits;
    static constexpr uint32_t s_sells[] = {0x51596, 0x5091B, 0x5091C, 0x5091D, 0x7F6BE, 0x806A8, 0x806A9, 0x806AA}; // merchant, inn, apothecary, blacksmith, stall, tailor, jeweler, fence
    if (std::any_of(std::begin(s_sells), std::end(s_sells), [&](const uint32_t cFaction) { return IsIn(apActor, cFaction); }))
        traits += "sells,";
    if (IsIn(apActor, 0x50920) || IsIn(apActor, 0x50922)) // jarls and stewards
        traits += "rich,";
    return traits + fmt::format("gold:{},", MyGold());
}

// ---- Things that change hands: from the ground, and between players and NPCs -----------------------------------------

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

namespace
{
constexpr float kFloorReach = 1000.f, kFloorHeight = 300.f;
constexpr std::chrono::milliseconds kPicksFor = 45s, kBends = 900ms, kKneels = 1500ms, kStaysDown = 900ms, kPutsAway = 1600ms, kBringsFor = 30s, kAnswersWithin = 30s, kMayStillAnswer = 150s;
constexpr size_t kMostListed = 6, kLongestList = 300;
constexpr uint32_t kGoldId = 0xF;
// Weapons, armor, food, potions, books, scrolls, torches, ingots, soul gems
const Vector<FormType>& Carried() noexcept
{
    static const Vector<FormType> s_carried{FormType::Armor, FormType::Book, FormType::Ingredient, FormType::Weapon, FormType::Ammo, FormType::Alchemy, static_cast<FormType>(23), static_cast<FormType>(31), static_cast<FormType>(32), static_cast<FormType>(33), static_cast<FormType>(45), static_cast<FormType>(52)};
    return s_carried;
}

bool IsCarried(const TESForm* apForm) noexcept
{
    const auto& types = Carried();
    return std::find(types.begin(), types.end(), apForm->formType) != types.end();
}

// He has hands and gifts of his own
bool IsTheDragonborn(const Actor* apActor) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName("TogetherDragonborn.esp");
    return pMod && pMod->IsLoaded() && apActor->formID == pMod->GetFormId(0x801);
}

// Without the signs that part the lists
std::string ListName(TESForm* apForm) noexcept
{
    std::string name = NameOf(apForm).substr(0, 40);
    std::replace_if(name.begin(), name.end(), [](unsigned char c) { return c == ',' || c == ';' || c == '=' || c < 32; }, ' ');
    return name;
}

std::string Low(std::string aText) noexcept
{
    std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return aText;
}

int32_t ValueOf(const TESForm* apForm) noexcept
{
    const void* pFunction = FindNative({"Form"}, "GetGoldValue");
    return pFunction ? std::max(0, PapyrusFunction<int32_t, TESForm>(pFunction)(apForm)) : 0;
}

bool LiesThere(const TESObjectREFR* apThing) noexcept
{
    return apThing && apThing->baseForm && !apThing->IsDeleted() && !apThing->IsDisabled() && apThing->parentCell;
}

// What it is and how many of it, with everything that makes it special
Inventory::Entry Describe(TESObjectREFR* apThing) noexcept
{
    Inventory::Entry item{};
    World::Get().GetModSystem().GetServerModId(apThing->baseForm->formID, item.BaseId);
    item.Count = 1;
    AlchemyItem::Describe(apThing->baseForm, item);
    if (auto* pExtra = apThing->GetExtraDataList())
        TESObjectREFR::GetItemFromExtraData(item, pExtra);
    item.Count = std::max(1, item.Count);
    return item;
}

// "+" their own, "*" somebody else's, nothing: nobody's. What was dropped somewhere doesn't belong to the house.
const char* WhoseIs(TESObjectREFR* apThing, Actor* apFor) noexcept
{
    const bool cIsDrop = apThing->IsTemporary();
    if (cIsDrop ? !BelongsToSomeone(apThing, "ObjectReference") : !IsTheft(apThing))
        return "";
    const auto cIsTheirs = [&]<class T>(const T* apWhat, const char* acpType)
    {
        const void* pWho = FindNative({acpType}, "GetActorOwner");
        if (const TESForm* pOwner = pWho ? reinterpret_cast<const TESForm*>(PapyrusFunction<TESNPC*, T>(pWho)(apWhat)) : nullptr)
            return pOwner == reinterpret_cast<const TESForm*>(apFor->baseForm);
        const void* pWhich = FindNative({acpType}, "GetFactionOwner");
        const TESForm* pFaction = pWhich ? reinterpret_cast<const TESForm*>(PapyrusFunction<TESFaction*, T>(pWhich)(apWhat)) : nullptr;
        return pFaction && IsIn(apFor, pFaction->formID);
    };
    const bool cIsAlone = BelongsToSomeone(apThing, "ObjectReference"); // has an owner of its own, whoever's house it is
    return (cIsAlone ? cIsTheirs(static_cast<const TESObjectREFR*>(apThing), "ObjectReference") : cIsTheirs(static_cast<const TESObjectCELL*>(apThing->parentCell), "Cell")) ? "+" : "*";
}

// What lies loose around the player: first what the words name, then what the player looks at, then what's close
std::string WhatLiesAround(Actor* apFor, const std::string& acWords) noexcept
{
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    auto& drops = World::Get().ctx().at<WorldDropsService>();
    std::vector<std::pair<float, TESObjectREFR*>> things;
    for (TESObjectCELL* pCell : CellsAround())
    {
        for (TESObjectREFR* pThing : pCell->GetRefsByFormTypes(Carried()))
        {
            if (!LiesThere(pThing) || !pThing->GetNiNode() || std::abs(pThing->position.z - pMe->position.z) > kFloorHeight)
                continue;
            const float cAway = std::hypot(pThing->position.x - pMe->position.x, pThing->position.y - pMe->position.y);
            if (cAway > kFloorReach)
                continue;
            const std::string cName = NameOf(pThing->baseForm);
            if (cName.empty())
                continue;
            const float cAngle = AngleTo(pThing);
            things.emplace_back(cAway * (1.f + 2.f * cAngle) - (IsCalled(cName, acWords) ? 10000.f : 0.f) - (cAngle < 0.3f ? 300.f : 0.f), pThing);
        }
    }
    std::sort(things.begin(), things.end(), [](const auto& acOne, const auto& acOther) { return acOne.first < acOther.first; });
    std::string list;
    size_t count = 0;
    for (const auto& [score, pThing] : things)
    {
        const Inventory::Entry cItem = Describe(pThing);
        if (cItem.IsQuestItem)
            continue;
        const uint32_t cNumber = drops.NumberOf(pThing->formID);
        const bool cIsFixed = !cNumber && pThing->formID < 0x05000000;
        const std::string cPart = fmt::format("{}{}{:X}={:X}={}={}={}", list.empty() ? "" : ";", cNumber ? 'd' : cIsFixed ? 'r' : 'n', cNumber ? cNumber : pThing->formID, pThing->baseForm->formID, cItem.Count, WhoseIs(pThing, apFor), ListName(pThing->baseForm));
        if (++count > kMostListed || list.size() + cPart.size() > kLongestList)
            break;
        list += cPart;
    }
    return list;
}

// What they have on them and could part with: what the words name, then the most valuable
std::string WhatTheyCarry(Actor* apActor, const std::string& acWords, bool aIsWorn = false) noexcept
{
    const bool cIsMine = SharedCharacter::GetFollower(0) == apActor->formID; // knows no secrets from the one they travel with
    std::map<uint32_t, int32_t> counts;
    for (const auto& entry : apActor->GetInventory().Entries)
    {
        if (entry.Count > 0 && !entry.IsQuestItem && entry.IsWorn() == aIsWorn)
            counts[World::Get().GetModSystem().GetGameId(entry.BaseId)] += entry.Count;
    }
    std::vector<std::tuple<bool, int32_t, std::string>> things;
    for (const auto& [formId, count] : counts)
    {
        TESForm* pForm = formId && formId != kGoldId ? TESForm::GetById(formId) : nullptr;
        if (!pForm || !IsCarried(pForm) || IsForMouth(formId))
            continue;
        const std::string cName = ListName(pForm);
        const int32_t cValue = ValueOf(pForm);
        if (!cName.empty() && (!aIsWorn || cIsMine || IsCalled(cName, acWords)))
            things.emplace_back(IsCalled(cName, acWords), cValue, fmt::format("{:X}={}={}={}", formId, count, cValue, cName));
    }
    std::sort(things.rbegin(), things.rend());
    std::string list;
    for (size_t i = 0; i < std::min(things.size(), cIsMine ? size_t(24) : kMostListed) && list.size() + std::get<2>(things[i]).size() < (cIsMine && !aIsWorn ? size_t(800) : kLongestList); ++i)
        list += (list.empty() ? "" : ";") + std::get<2>(things[i]);
    return list;
}

int32_t CountOf(const TESObjectREFR* apWho, uint32_t aItemId) noexcept
{
    TESForm* pForm = TESForm::GetById(aItemId);
    return pForm ? static_cast<int32_t>(apWho->GetItemCountInInventory(pForm)) : 0;
}

// Whether the others hear of what changes in their bag here. Somebody who's out of sight has no number in this game any more:
// what's taken from them then would still be with them for everybody else.
bool IsKnownToAll(const TESObjectREFR* apWho) noexcept
{
    if (!apWho)
        return false;
    if (apWho == PlayerCharacter::Get())
        return true;
    World& world = World::Get();
    auto view = world.view<FormIdComponent>();
    const auto it = std::find_if(std::begin(view), std::end(view), [&view, formId = apWho->formID](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == formId; });
    return it != std::end(view) && OwnershipSystem::GetOutgoingOwnership(world, *it, true).has_value();
}

// From one to the other, both as this game has them: from there it goes on its way to the other games. Piece by piece, with
// its own enchantment, poison and name, or the others would hear of a plain one. First the very piece that's meant, then
// those that are special, and what they wear last. How many it really was.
int32_t MoveItem(TESObjectREFR* apFrom, TESObjectREFR* apTo, uint32_t aItemId, int32_t aCount, const Inventory::Entry* apWhich = nullptr) noexcept
{
    auto* pItem = Cast<TESBoundObject>(TESForm::GetById(aItemId));
    const int32_t cBefore = pItem ? CountOf(apFrom, aItemId) : 0;
    int32_t left = std::min(aCount, cBefore);
    if (left <= 0)
        return 0;
    if (!IsKnownToAll(apFrom) || !IsKnownToAll(apTo))
    {
        spdlog::info("{} of {:X} stay with {:X}, {:X} is out of sight", aCount, aItemId, apFrom->formID, IsKnownToAll(apFrom) ? apTo->formID : apFrom->formID);
        return 0;
    }
    std::vector<std::pair<int, Inventory::Entry>> pieces;
    const Inventory cAll = apFrom->GetInventory([aItemId](TESForm& aForm) { return aForm.formID == aItemId; });
    for (const Inventory::Entry& entry : cAll.Entries)
    {
        if (entry.Count <= 0 || entry.IsQuestItem)
            continue;
        Inventory::Entry bare = entry;
        bare.ExtraWorn = bare.ExtraWornLeft = false;
        Inventory::Entry wanted = apWhich ? *apWhich : Inventory::Entry{};
        wanted.ExtraWorn = wanted.ExtraWornLeft = wanted.IsQuestItem = false;
        const bool cIsIt = apWhich && bare.IsExtraDataEquals(wanted);
        const bool cIsLikeIt = bare.ContainsExtraData() == (!apWhich || wanted.ContainsExtraData()); // the charge of a staff may have changed
        pieces.emplace_back(cIsIt ? 0 : entry.IsWorn() ? 3 : cIsLikeIt ? 1 : 2, entry);
    }
    std::stable_sort(pieces.begin(), pieces.end(), [](const auto& acOne, const auto& acOther) { return acOne.first < acOther.first; });
    for (const auto& [rank, piece] : pieces)
    {
        if (left <= 0)
            break;
        ExtraDataList* pExtra = piece.ContainsExtraData() ? apFrom->FindExtraData(pItem, piece) : nullptr;
        if (piece.ContainsExtraData() && !pExtra)
            continue;
        const int32_t cPart = std::min(left, piece.Count);
        apFrom->RemoveItem(pItem, cPart, ITEM_REMOVE_REASON::kStoreInContainer, pExtra, apTo);
        left -= cPart;
    }
    const int32_t cMoved = std::min(aCount, cBefore) - left; // the game itself does it a moment later, so there's nothing to count yet
    spdlog::info("{} of {} {:X} go from {:X} to {:X}", cMoved, aCount, aItemId, apFrom->formID, apTo->formID);
    return cMoved;
}

// Off the ground, by someone of this game, and between two frames. It only counts once they really have it. The other games
// hear of it as of any other thing that comes into a bag, and the thing itself goes there because it's gone here.
void TakeFromGround(uint32_t aActorId, uint32_t aThingId) noexcept
{
    QueueMainLoopTask(
        [aActorId, aThingId]()
        {
            Actor* pActor = GetNpc(aActorId);
            auto* pThing = Cast<TESObjectREFR>(TESForm::GetById(aThingId));
            if (!pActor || !pActor->GetNiNode() || !pThing || !LiesThere(pThing) || !IsKnownToAll(pActor))
                return;
            const uint32_t cItemId = pThing->baseForm->formID;
            const bool cIsDrop = pThing->IsTemporary();
            const Inventory::Entry cItem = Describe(pThing);
            const int32_t cBefore = CountOf(pActor, cItemId);
            {
                ScopedInventoryOverride _; // told below, once
                pActor->PickUpObject(pThing, cItem.Count, false, 1.f);
            }
            const int32_t cGot = CountOf(pActor, cItemId) - cBefore;
            spdlog::info("{:X} picks up {:X}, {} of {:X}", aActorId, aThingId, cGot, cItemId);
            if (cGot <= 0)
                return;
            World::Get().GetRunner().Queue(
                [aActorId, aThingId, cIsDrop, cItem]()
                {
                    World::Get().GetRunner().Trigger(InventoryChangeEvent(aActorId, cItem, false, true));
                    if (cIsDrop)
                        World::Get().ctx().at<WorldDropsService>().OnTakenByNpc(aThingId);
                    else
                        World::Get().ctx().at<WorldMarksService>().OnBookOpened(aThingId); // looks a moment later whether it's gone, for everybody
                });
        });
}

// To a place, as seen from the player: the game only keeps people next to people
void GoTo(Actor* apActor, const NiPoint3& acTo, float aRadius) noexcept
{
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    const float cX = acTo.x - pMe->position.x, cY = acTo.y - pMe->position.y, cSin = std::sin(pMe->rotation.z), cCos = std::cos(pMe->rotation.z);
    KeepNextTo(apActor, PlayerCharacter::Get(), cX * cCos - cY * cSin, cX * cSin + cY * cCos, acTo.z - pMe->position.z, 0.f, 0.f, 0.f, s_catchUp, aRadius);
}

// Somebody a player can put something into the hands of
bool CanTakeThings(Actor* apActor) noexcept
{
    auto* pExtension = apActor->GetExtension();
    return pExtension && !pExtension->IsPlayer() && apActor->GetNiNode() && IsKnownToAll(apActor) && !apActor->IsDead() && !apActor->IsInCombat() && IsPerson(apActor) && !IsKid(apActor) && !IsAsleep(apActor) &&
           !Native<bool, Actor*>("IsHostileToActor", false, apActor, PlayerCharacter::Get());
}

bool IsMenuOpen() noexcept
{
    static const BSFixedString s_menus[] = {"Dialogue Menu", "InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "MapMenu", "Journal Menu", "Book Menu", "Lockpicking Menu", "Sleep/Wait Menu", "StatsMenu", "TweenMenu", "FavoritesMenu", "Training Menu", "MessageBoxMenu", "Crafting Menu", "Console", "Loading Menu", "RaceSex Menu"};
    const auto* pUi = UI::Get();
    return !pUi || std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acName) { return pUi->GetMenuOpen(acName); });
}

void ShowGiftMenu(Actor* apActor) noexcept
{
    NativeVoid<bool, TESForm*, bool, bool>("ShowGiftMenu", apActor, true, static_cast<TESForm*>(nullptr), true, false);
}
} // namespace

// For the helper: what they could pick up, have in their pockets, or were just given. Only when the words are about something like that.
std::string NpcTalkService::ItemTraits(Actor* apActor, const std::string& acText, bool aIsEvent) noexcept
{
    if (!(s_parts & NotifyNpcsAway::kHandOver) || apActor->IsInCombat() || IsKid(apActor) || !IsPerson(apActor) || (IsTheDragonborn(apActor) && !aIsEvent)) // of him the helper only hears what was handed to him
        return {};
    const std::string cLow = Low(acText);
    std::string traits;
    const auto cAdd = [&](const char* acpName, const std::string& acList)
    {
        if (!acList.empty())
            traits += fmt::format("{}:{},", acpName, acList);
    };
    if (aIsEvent)
    {
        const auto it = m_handed.find(apActor->formID);
        if (it == m_handed.end() || it->second.IsBack || cLow.rfind("hands you ", 0) != 0)
            return {};
        std::string list;
        for (const auto& thing : it->second.Items)
        {
            TESForm* pForm = TESForm::GetById(thing.FormId);
            if (!pForm || list.size() > kLongestList)
                continue;
            const auto cType = static_cast<uint8_t>(pForm->formType);
            const char cKind = pForm->formType == FormType::Weapon || cType == 31 ? 'w' : pForm->formType == FormType::Armor ? 'a' : pForm->formType == FormType::Alchemy || pForm->formType == FormType::Ingredient ? 'f' : 'o';
            const std::string cName = ListName(pForm);
            list += fmt::format("{}{:X}={}={}={}={}{}", list.empty() ? "" : ";", thing.FormId, thing.Count, ValueOf(pForm), cKind, cName.empty() ? "something" : cName, thing.What.ExtraSoulLevel >= 5 ? " (filled)" : thing.What.ExtraSoulLevel > 0 ? " (with a small soul)" : "");
            if (cKind == 'a' && IsTheDragonborn(apActor)) // he may dye it: how fine it is, and whether somebody put an enchantment into it that isn't its own
                list += fmt::format("={:.2f}{}", thing.What.ExtraHealth, thing.What.ExtraEnchantId ? "*" : "");
        }
        cAdd("handed", list);
        cAdd("pocket", WhatTheyCarry(apActor, cLow));
        return traits;
    }
    if (HasAny(cLow, {"pick", "take", "grab", "get", "collect", "gather", "fetch", "bring", "drop", "floor", "ground", "hand", "pass", "lying", "keep", "have", "give", "snatch", "eat th", "drink th", "wear th", "equip th", "put on th"}))
        cAdd("floor", WhatLiesAround(apActor, cLow));
    const auto cNow = Clock::now();
    if (HasAny(cLow, {"give", "trade", "swap", "exchange", "sell", "buy", "back", "spare", "lend", "carry", "on you", "have", "want", "got", "hand", "get", "pass"}))
        m_deals[apActor->formID] = cNow + 180s;
    const bool cIsMine = SharedCharacter::GetFollower(0) == apActor->formID;
    if (const auto it = m_deals.find(apActor->formID); cIsMine || (it != m_deals.end() && cNow < it->second))
    {
        cAdd("pocket", WhatTheyCarry(apActor, cLow));
        cAdd("worn", WhatTheyCarry(apActor, cLow, true));
        if (const int32_t cGold = CountOf(apActor, kGoldId); cGold > 0 && (cIsMine || HasAny(cLow, {"gold", "coin", "money", "septim"})))
            cAdd("coins", fmt::format("F={}=1=Gold", cGold));
    }
    return traits;
}

// True when it's seen
bool NpcTalkService::PlayHands(Actor* apActor, const char* acpName) const noexcept
{
    if (!apActor->GetNiNode() || apActor->actorState.IsWeaponDrawn() || m_smoking.count(apActor->formID) || Native<int32_t>("GetSitState", 0, apActor) != 0)
        return false;
    BSFixedString name(acpName);
    const bool cPlays = apActor->SendAnimationEvent(&name);
    spdlog::info("{:X} {}: {}", apActor->formID, acpName, cPlays);
    return cPlays;
}

void NpcTalkService::PlayGesture(Actor* apActor, const std::string& acWhat, Actor* apTo) noexcept
{
    if (IsKid(apActor) || apActor->IsDead() || apActor->IsInCombat() || !apActor->GetNiNode() || IsAsleep(apActor))
        return;
    const auto cSpace = acWhat.find(' ');
    const std::string cName = acWhat.substr(0, cSpace);
    const int cSeconds = cSpace == std::string::npos ? 0 : std::clamp(std::atoi(acWhat.c_str() + cSpace), 0, 900);
    const bool cIsMine = apActor->GetExtension() && !apActor->GetExtension()->IsRemote();
    if (m_gestures.count(apActor->formID) || cName == "stop")
        EndGesture(apActor);
    m_gestures.erase(apActor->formID);
    if (cName == "stop")
        return;
    if (cName == "away") // doesn't want to look at them any more
    {
        LookAt(apActor, nullptr);
        if (cIsMine && !m_working.count(apActor->formID) && !m_leading.count(apActor->formID) && !m_plans.count(apActor->formID) && Native<int32_t>("GetSitState", 0, apActor) == 0)
            apActor->SetRotation(0.f, 0.f, std::fmod(apActor->rotation.z + 1.9f, 6.2831853f));
        return;
    }
    if (cName == "smoke") // one of their own, with nobody asking for it
    {
        if (m_working.count(apActor->formID) || m_smoking.count(apActor->formID) || apActor->actorState.IsWeaponDrawn() || Native<int32_t>("GetSitState", 0, apActor) != 0)
            return;
        StartSmoking(apActor, "blunt");
        if (const auto it = m_smoking.find(apActor->formID); it != m_smoking.end() && cSeconds)
            it->second.Until = it->second.Started + std::chrono::seconds(cSeconds);
        return;
    }
    if (cName == "stub") // a guard takes it away
    {
        if (const auto it = m_smoking.find(apActor->formID); it != m_smoking.end())
        {
            m_smoking.erase(it);
            StopSmoking(apActor->formID);
        }
        if (cIsMine)
        {
            TakeOutOfMouth(apActor, true);
            m_joints.erase(apActor->formID);
        }
        return;
    }
    const auto cKind = std::find_if(std::begin(kGestures), std::end(kGestures), [&](const GestureKind& acKind) { return cName == acKind.cpName; });
    if (cKind == std::end(kGestures))
        return;
    if (apTo && apTo != apActor && !cKind->IsPose)
        LookAt(apActor, apTo);
    if (const auto cSeated = kSeatedHands.find(cName); cSeated != kSeatedHands.end() && Native<int32_t>("GetSitState", 0, apActor) == 3 && !m_working.count(apActor->formID) && !m_smoking.count(apActor->formID))
    {
        BSFixedString name(cSeated->second[static_cast<size_t>(std::rand()) % cSeated->second.size()]);
        const bool cPlays = apActor->SendAnimationEvent(&name);
        spdlog::info("{:X} sits, {} as {}: {}", apActor->formID, cName, name.AsAscii(), cPlays);
        return;
    }
    // Hands that hold a hammer have something else to do
    if (m_working.count(apActor->formID) || apActor->actorState.IsWeaponDrawn() || m_smoking.count(apActor->formID) || Native<int32_t>("GetSitState", 0, apActor) != 0)
        return;
    PlayHands(apActor, cKind->cpEvent);
    if (cKind->Seconds || cSeconds)
        m_gestures[apActor->formID] = {cSeconds || cKind->Seconds > 0 ? Clock::now() + std::chrono::seconds(cSeconds ? cSeconds : cKind->Seconds) : Clock::time_point{}, cKind->IsPose, apActor->position.x, apActor->position.y};
}

void NpcTalkService::EndGesture(Actor* apActor) const noexcept
{
    if (!apActor->GetNiNode() || apActor->IsDead() || apActor->IsInCombat() || m_smoking.count(apActor->formID) || Native<int32_t>("GetSitState", 0, apActor) != 0)
        return;
    const auto it = m_gestures.find(apActor->formID);
    BSFixedString name(it != m_gestures.end() && it->second.IsPose ? "IdleForceDefaultState" : "IdleStop");
    apActor->SendAnimationEvent(&name);
}

void NpcTalkService::UpdateGestures() noexcept
{
    const auto cNow = Clock::now();
    for (auto it = m_gestures.begin(); it != m_gestures.end();)
    {
        Actor* pActor = GetNpc(it->first);
        const auto& gesture = it->second;
        const auto cSpeaker = m_speakers.find(it->first);
        const bool cSpeaks = cSpeaker != m_speakers.end() && (cSpeaker->second.IsShowing || !cSpeaker->second.Lines.empty());
        const bool cIsOver = gesture.Until == Clock::time_point{} ? !cSpeaks : cNow >= gesture.Until;
        if (pActor && !cIsOver && std::hypot(pActor->position.x - gesture.X, pActor->position.y - gesture.Y) < kGestureMoves)
        {
            ++it;
            continue;
        }
        if (pActor)
            EndGesture(pActor);
        it = m_gestures.erase(it);
    }
}

bool NpcTalkService::ItemAct(Actor* apActor, Actor* apPlayer, bool aIsMe, const std::string& acAction) noexcept
{
    if (!(s_parts & NotifyNpcsAway::kHandOver))
        return false;
    const auto cNow = Clock::now();
    const uint32_t cFormId = apActor->formID;
    if (const bool cBrings = acAction.rfind("fetch ", 0) == 0; cBrings || acAction.rfind("pickup ", 0) == 0)
    {
        const char* cpRest = acAction.c_str() + (cBrings ? 6 : 7);
        char kind = 0;
        uint32_t number = 0;
        int at = 0;
        if (std::sscanf(cpRest, "%c%x %n", &kind, &number, &at) != 2 || !at || !apPlayer || (kind == 'n' && !aIsMe) || IsTheDragonborn(apActor))
            return true;
        if (apActor->IsInCombat() || m_plans.count(cFormId))
        {
            Refused(apActor, apPlayer, acAction, apActor->IsInCombat() ? "you are in the middle of a fight" : "you are busy with an errand already");
            return true;
        }
        const auto [it, cIsNew] = m_picking.try_emplace(cFormId);
        auto& picking = it->second;
        if (cIsNew)
        {
            picking.PlayerId = apPlayer->formID;
            picking.IsForMe = aIsMe;
            picking.Since = picking.Step = picking.Moved = cNow;
            picking.X = apActor->position.x;
            picking.Y = apActor->position.y;
            EndSeat(apActor);
            m_working.erase(cFormId);
            m_leading.erase(cFormId);
            EndShelter(cFormId, false);
            if (m_task.FormId == cFormId)
                EndTask();
        }
        if (picking.PlayerId == apPlayer->formID && picking.Todo.size() < 5)
            picking.Todo.push_back({kind, number, cpRest + at, cBrings});
        return true;
    }
    if (acAction == "offer")
    {
        if (aIsMe && !m_giving.FormId)
            OpenHand(apActor, 1500ms); // they say something first
        return true;
    }

    uint32_t item = 0, count = 0, gold = 0;
    const bool cReturns = acAction == "giveback", cWears = std::sscanf(acAction.c_str(), "wear %x", &item) == 1;
    const bool cHands = !cWears && std::sscanf(acAction.c_str(), "hand %x %u %u", &item, &count, &gold) == 3;
    if (!cReturns && !cWears && !cHands && acAction != "took")
        return false;
    PlayHands(apActor, cReturns || cHands ? "IdleGive" : "IdleTake");
    if (cWears)
        m_dressing[cFormId] = {item, cNow + 8s};
    if (!aIsMe)
        return true;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (const auto it = m_handed.find(cFormId); it != m_handed.end())
    {
        if (cReturns && !it->second.IsBack && !IsKnownToAll(apActor)) // they left while they were still thinking
        {
            it->second.IsTold = true;
            it->second.NextTry = cNow;
            return true;
        }
        const auto& handed = it->second;
        for (const auto& thing : handed.Items)
        {
            if (cReturns && !handed.IsBack)
                MoveItem(apActor, pMe, thing.FormId, thing.Count, &thing.What);
            else if (!cReturns && !cHands && handed.IsBack) // the answer came late, they get it after all
                MoveItem(pMe, apActor, thing.FormId, thing.Count, &thing.What);
            if (!cReturns && !cHands && IsTheDragonborn(apActor)) // he puts it away, only the server knows what he owns
            {
                Inventory::Entry gone = thing.What;
                gone.Count = -thing.Count;
                apActor->AddOrRemoveItem(gone);
            }
        }
        m_handed.erase(it);
    }
    if (!cHands)
        return true;
    if (MyGold() < static_cast<int32_t>(gold))
        m_world.GetOverlayService().SendSystemMessage("You don't have that much gold.");
    else if (MoveItem(apActor, pMe, item, static_cast<int32_t>(count)) <= 0)
        m_world.GetOverlayService().SendSystemMessage("They don't have it any more.");
    else if (gold)
        PayGold(gold);
    return true;
}

// Walks there, bends down, takes it, and brings it to the player if that's what they wanted
bool NpcTalkService::UpdatePick(Actor* apActor, Actor* apPlayer, Picking& aPicking) noexcept
{
    const Speaks cWhoSays(WalkRules::kBody);
    const auto cNow = Clock::now();
    const uint32_t cFormId = apActor->formID;
    const bool cIsMine = !apActor->GetExtension()->IsRemote();
    if (aPicking.IsForMe && !cIsMine && cFormId != SharedCharacter::GetFollower(0) && cFormId != SharedCharacter::GetFollower(1))
        m_world.ctx().at<OwnCrimesService>().OnHired(cFormId); // from this game, it knows best what this player means
    if (UI::Get()->IsGamePaused() || std::hypot(apActor->position.x - aPicking.X, apActor->position.y - aPicking.Y) > 40.f)
    {
        aPicking.Moved = cNow;
        aPicking.X = apActor->position.x;
        aPicking.Y = apActor->position.y;
    }
    const auto cTell = [&](const std::string& acText)
    {
        spdlog::info("{:X} for {:X}: {}", cFormId, aPicking.PlayerId, acText);
        if (aPicking.IsForMe)
            m_reports.push_back({cFormId, acText, 1, std::max(cNow, aPicking.Since + 6s)}); // not while they still answer
    };
    const auto cWalks = [&](TESObjectREFR* apTo, const auto& acSteers)
    {
        if (cNow - aPicking.Moved > 4s) // no step for a while: the other way of walking
        {
            ++aPicking.Tries;
            aPicking.Moved = cNow;
            aPicking.UsesPath = !aPicking.UsesPath;
            aPicking.HasPath = false;
            const bool cSitsAgain = Native<int32_t>("GetSitState", 0, apActor) != 0;
            LetGo(apActor);
            StandUp(apActor);
            if ((aPicking.Tries >= 2 && cSitsAgain) || aPicking.Tries == 4)
            {
                NiPoint3 to = apTo->position;
                const float cX = apActor->position.x - to.x, cY = apActor->position.y - to.y, cFar = std::max(1.f, std::hypot(cX, cY));
                to.x += cX / cFar * 75.f;
                to.y += cY / cFar * 75.f;
                if (std::abs(to.z - apActor->position.z) < 160.f)
                    to.z = apActor->position.z + 5.f;
                spdlog::info("{:X} doesn't get there on foot, try {}, sat {}, {:.0f} left", cFormId, aPicking.Tries, cSitsAgain, cFar);
                apActor->MoveTo(apTo->parentCell, to);
            }
        }
        if (!aPicking.UsesPath)
            acSteers();
        else if (!aPicking.HasPath)
            aPicking.HasPath = WalkTo(apActor, apTo, 1.f);
    };
    const auto cNext = [&]()
    {
        aPicking.Bent = aPicking.PutsAway = {};
        aPicking.UsesPath = aPicking.HasPath = false;
        aPicking.Tries = 0;
        aPicking.Step = aPicking.Moved = cNow;
    };

    if (!aPicking.Todo.empty())
    {
        Pick& pick = aPicking.Todo.front();
        const std::string cAsked = fmt::format("asked you to {} {}", pick.Brings ? "bring them" : "pick up", pick.Name);
        auto* pThing = Cast<TESObjectREFR>(TESForm::GetById(pick.Kind == 'd' ? m_world.ctx().at<WorldDropsService>().RefOf(pick.Number) : pick.Number));
        if (pThing && LiesThere(pThing) && pick.What.FormId && pThing->baseForm->formID != pick.What.FormId)
            pThing = nullptr; // the game gives the number of something that's gone to the next new thing
        if (!pThing || !LiesThere(pThing))
        {
            // Theirs, when they were bending down for it. Another game that has them may be a moment ahead.
            const bool cHasIt = pick.What.FormId && (pick.IsTaken || aPicking.Bent != Clock::time_point{} || (!cIsMine && std::hypot(aPicking.ThingX - apActor->position.x, aPicking.ThingY - apActor->position.y) < 400.f));
            if (cHasIt && pick.Brings)
            {
                aPicking.Got.push_back(pick.What);
                aPicking.Names += (aPicking.Names.empty() ? "" : " and ") + pick.Name;
            }
            else if (!cHasIt)
                cTell(cAsked + ", but it's gone, somebody else was quicker");
            spdlog::info("{:X} has {}: {}", cFormId, pick.Name, cHasIt);
            aPicking.Todo.pop_front();
            cNext();
            return false;
        }
        if (!pick.What.FormId)
        {
            const Inventory::Entry cItem = Describe(pThing);
            pick.What = {pThing->baseForm->formID, cItem.Count, cItem};
        }
        aPicking.ThingX = pThing->position.x;
        aPicking.ThingY = pThing->position.y;
        if (aPicking.Bent == Clock::time_point{})
        {
            const float cLeft = std::hypot(pThing->position.x - apActor->position.x, pThing->position.y - apActor->position.y), cHigher = pThing->position.z - apActor->position.z;
            const auto cStands = cNow - aPicking.Moved;
            if (cLeft < (cStands > 3s ? 220.f : cStands > 1200ms ? 150.f : 90.f) && std::abs(cHigher) < 160.f)
            {
                if (aPicking.PutsAway == Clock::time_point{})
                {
                    aPicking.PutsAway = cNow;
                    if (cIsMine)
                    {
                        LetGo(apActor);
                        if (apActor->actorState.IsWeaponDrawn())
                            apActor->SetWeaponDrawnEx(false);
                        apActor->SetRotation(0.f, 0.f, std::atan2(pThing->position.x - apActor->position.x, pThing->position.y - apActor->position.y));
                    }
                }
                if (apActor->actorState.IsWeaponDrawn() && cNow - aPicking.PutsAway < kPutsAway)
                    return false;
                aPicking.Bent = cNow;
                // Things on a table are taken standing
                aPicking.IsDown = cHigher < 50.f && PlayHands(apActor, "IdleKneeling");
                if (!aPicking.IsDown)
                    PlayHands(apActor, cHigher < 50.f ? "IdlePickup_Ground" : "IdleTake");
                else
                    m_kneeling[cFormId] = cNow + kKneels + kStaysDown;
            }
            else if (cNow - aPicking.Step > kPicksFor || aPicking.Tries > 6)
            {
                spdlog::info("{:X} can't get to {:X}, {} left", cFormId, pThing->formID, cLeft);
                cTell(cAsked + ", but you can't find a way to get there");
                aPicking.Todo.pop_front();
                cNext();
            }
            else if (cIsMine)
                cWalks(pThing, [&]() { GoTo(apActor, pThing->position, 40.f); });
            return false;
        }
        if (cNow - aPicking.Bent < (aPicking.IsDown ? kKneels : kBends))
            return false;
        if (cIsMine && !pick.IsTaken)
        {
            pick.IsTaken = true;
            TakeFromGround(cFormId, pThing->formID);
        }
        else if (cNow - aPicking.Bent > 6s)
        {
            cTell(cAsked + ", but you can't get it off the ground");
            aPicking.Todo.pop_front();
            cNext();
        }
        return false;
    }

    if (aPicking.Got.empty())
        return true;
    if (m_kneeling.count(cFormId))
        return false; // up first
    if (aPicking.Gave == Clock::time_point{})
    {
        if (Distance(apActor, apPlayer) < 190.f)
        {
            aPicking.Gave = cNow;
            if (cIsMine)
                LetGo(apActor);
            PlayHands(apActor, "IdleGive");
            return false;
        }
        if (cNow - aPicking.Step > kBringsFor)
        {
            cTell(fmt::format("asked you to bring them {}. You have it now, but you couldn't get to them", aPicking.Names));
            return true;
        }
        if (cIsMine)
            cWalks(apPlayer, [&]() { WalkTo(apActor, apPlayer, 130.f, 450.f); });
        return false;
    }
    if (cNow - aPicking.Gave < 700ms)
        return false;
    if (!aPicking.IsForMe)
        return true;
    for (auto& thing : aPicking.Got) // the game that has them may not have told this one yet
        thing.Count -= MoveItem(apActor, PlayerCharacter::Get(), thing.FormId, thing.Count, &thing.What);
    std::erase_if(aPicking.Got, [](const Things& acThing) { return acThing.Count <= 0; });
    if (!aPicking.Got.empty() && cNow - aPicking.Gave < 6s)
        return false;
    cTell(fmt::format("asked you to bring them {}, {}", aPicking.Names, aPicking.Got.empty() ? "and you've just handed it to them" : "but you don't have it any more"));
    return true;
}

void NpcTalkService::UpdatePicking() noexcept
{
    // Up again, a moment after they have it
    for (auto it = m_kneeling.begin(); it != m_kneeling.end();)
    {
        Actor* pDown = GetNpc(it->first);
        const bool cIsHere = pDown && pDown->GetNiNode() && !pDown->IsDead();
        if (cIsHere && !pDown->IsInCombat() && Clock::now() < it->second)
        {
            ++it;
            continue;
        }
        if (cIsHere)
        {
            BSFixedString up("IdleForceDefaultState");
            pDown->SendAnimationEvent(&up);
        }
        it = m_kneeling.erase(it);
    }
    const auto cNow = Clock::now();
    if (m_picking.empty() || cNow < m_nextPicking)
        return;
    m_nextPicking = cNow + 200ms;
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    for (auto it = m_picking.begin(); it != m_picking.end();)
    {
        Actor* pActor = GetNpc(it->first);
        Actor* pPlayer = Cast<Actor>(TESForm::GetById(it->second.PlayerId));
        const bool cIsHere = pActor && pActor->GetNiNode() && pActor->GetExtension() && pMe && pMe->parentCell;
        if (cIsHere && pPlayer && !pActor->IsInCombat() && !UpdatePick(pActor, pPlayer, it->second))
        {
            ++it;
            continue;
        }
        if (cIsHere && !pActor->GetExtension()->IsRemote())
        {
            LetGo(pActor);
            if (!pActor->IsInCombat())
                NativeVoid("EvaluatePackage", pActor); // back to what they were doing
        }
        m_worked[it->first] = cNow;
        it = m_picking.erase(it);
    }
}

void NpcTalkService::OnHanded(uint32_t aFormId, uint32_t aItemId, Inventory::Entry aItem) noexcept
{
    const int32_t cCount = aItem.Count;
    if (!aFormId || m_giving.FormId != aFormId || !m_giving.HasOpened || cCount <= 0)
        return;
    aItem.ExtraWorn = aItem.ExtraWornLeft = false;
    spdlog::info("{} of {:X} given to {:X}", cCount, aItemId, aFormId);
    const auto it = std::find_if(m_giving.Items.begin(), m_giving.Items.end(), [&](const Things& acThing) { return !acThing.IsUnheard && acThing.FormId == aItemId && acThing.What.IsExtraDataEquals(aItem); });
    const bool cIsHeard = IsKnownToAll(TESForm::GetById(aFormId) ? Cast<TESObjectREFR>(TESForm::GetById(aFormId)) : nullptr);
    if (cIsHeard && it != m_giving.Items.end())
        it->Count += cCount;
    else
        m_giving.Items.push_back({aItemId, cCount, std::move(aItem), !cIsHeard});
}

void NpcTalkService::TestHand(uint32_t aFormId, uint32_t aItemId, int32_t aCount) noexcept
{
    Actor* pActor = GetNpc(aFormId);
    if (!pActor || !aItemId)
        return OpenHand(pActor, 0ms);
    m_giving = {};
    m_giving.FormId = aFormId;
    m_giving.HasAsked = m_giving.HasOpened = true;
    MoveItem(PlayerCharacter::Get(), pActor, aItemId, aCount);
}

void NpcTalkService::OpenHand(Actor* apActor, std::chrono::milliseconds aIn) noexcept
{
    if (!apActor || !CanTakeThings(apActor))
        return;
    m_giving = {};
    m_giving.FormId = apActor->formID;
    m_giving.OpensAt = Clock::now() + aIn;
}

// The O key or their open hand: the game's own menu for gifts. Everything that's picked in it counts as one.
void NpcTalkService::UpdateGiving() noexcept
{
    static const BSFixedString s_gifts("GiftMenu");
    const auto cNow = Clock::now();
    const PlayerCharacter* pMe = PlayerCharacter::Get();
    const auto* pUi = UI::Get();
    const bool cIsOn = s_parts & NotifyNpcsAway::kHandOver && m_transport.IsOnline() && pUi && pMe && pMe->parentCell && !pMe->IsDead() && !SharedCharacter::IsLoadingScreenUp();
    const bool cIsDown = cIsOn && VoiceService::IsKeyDown(ModKeys::Code(ModKeys::kHandOver));
    const bool cWasDown = std::exchange(m_isHandKeyDown, cIsDown);
    const bool cIsPressed = cIsDown && !cWasDown;
    if (!cIsOn || (!cIsPressed && !m_giving.FormId))
        return;
    if (!m_giving.FormId)
    {
        if (pMe->IsInCombat() || IsMenuOpen())
            return;
        Actor* pActor = FindListener("");
        if (pActor && Distance(pActor, pMe) < kReach && CanTakeThings(pActor))
            OpenHand(pActor, 0ms);
        else
            m_world.GetOverlayService().SendSystemMessage("There's nobody in front of you who could take something from you.");
        return;
    }

    if (pUi->GetMenuOpen(s_gifts))
    {
        m_giving.HasOpened = true;
        m_giving.Closed = {};
        return;
    }
    if (!m_giving.HasOpened)
    {
        if (cNow < m_giving.OpensAt)
            return;
        Actor* pActor = GetNpc(m_giving.FormId);
        const bool cIsLate = cNow - m_giving.OpensAt > (m_giving.HasAsked ? 3s : 8s);
        if (cIsLate || !pActor || !CanTakeThings(pActor) || Distance(pActor, pMe) > kReachTalking)
        {
            m_giving = {};
            return;
        }
        if (m_giving.HasAsked || IsMenuOpen())
            return;
        m_giving.HasAsked = true;
        m_giving.OpensAt = cNow;
        ShowGiftMenu(pActor);
        return;
    }
    if (m_giving.Closed == Clock::time_point{})
        m_giving.Closed = cNow;
    if (cNow - m_giving.Closed < 300ms) // the last one may still be on its way
        return;
    if (!m_giving.Items.empty())
    {
        auto& handed = m_handed[m_giving.FormId];
        if (handed.IsBack)
            handed = {};
        handed.Items.insert(handed.Items.end(), m_giving.Items.begin(), m_giving.Items.end());
        handed.IsTold = false;
        handed.Since = handed.NextTry = cNow;
    }
    m_giving = {};
}

// They're told what they hold, and decide. Nobody loses anything because no answer comes.
void NpcTalkService::UpdateHanded() noexcept
{
    const auto cNow = Clock::now();
    for (auto it = m_handed.begin(); it != m_handed.end();)
    {
        auto& handed = it->second;
        if (cNow < handed.NextTry)
        {
            ++it;
            continue;
        }
        Actor* pActor = GetNpc(it->first);
        if (handed.IsBack) // too late for an answer
        {
            it = m_handed.erase(it);
            continue;
        }
        // They went out of sight with the menu still open: nobody else saw them get it, so it goes back the same way
        for (const auto& thing : handed.Items)
        {
            if (!thing.IsUnheard)
                continue;
            Inventory::Entry item = thing.What;
            if (pActor)
            {
                ScopedInventoryOverride _;
                item.Count = -thing.Count;
                pActor->AddOrRemoveItem(item);
            }
            item.Count = thing.Count;
            PlayerCharacter::Get()->AddOrRemoveItem(item);
            spdlog::info("{} of {:X} never reached {:X}", thing.Count, thing.FormId, it->first);
        }
        std::erase_if(handed.Items, [](const Things& acThing) { return acThing.IsUnheard; });
        if (handed.Items.empty())
        {
            it = m_handed.erase(it);
            continue;
        }
        if (!pActor || !pActor->GetNiNode() || handed.IsTold || cNow - handed.Since > kAnswersWithin)
        {
            // Out of sight it stays with them, until they meet again and this game knows what's in their bag
            if (!pActor || !pActor->GetNiNode() || !IsKnownToAll(pActor))
            {
                if (!handed.IsAway)
                {
                    spdlog::info("{:X} left with {} things", it->first, handed.Items.size());
                    m_world.GetOverlayService().SendSystemMessage("They left with it. You get it back when you see them again.");
                }
                handed.IsAway = true;
                handed.Met = {};
                handed.NextTry = cNow + 1s;
                ++it;
                continue;
            }
            if (handed.IsAway)
            {
                if (handed.Met == Clock::time_point{})
                    handed.Met = cNow;
                const bool cHasThem = std::all_of(handed.Items.begin(), handed.Items.end(), [&](const Things& acThing) { return CountOf(pActor, acThing.FormId) >= acThing.Count; });
                if (cNow - handed.Met < (cHasThem ? 3s : 20s))
                {
                    handed.NextTry = cNow + 500ms;
                    ++it;
                    continue;
                }
            }
            int32_t back = 0;
            for (const auto& thing : handed.Items)
                back += pActor ? MoveItem(pActor, PlayerCharacter::Get(), thing.FormId, thing.Count, &thing.What) : 0;
            spdlog::info("{:X} didn't answer, {} things back", it->first, back);
            if (back)
                m_world.GetOverlayService().SendSystemMessage("They didn't say anything to it, so it's back in your bag.");
            handed.IsBack = true;
            handed.NextTry = cNow + kMayStillAnswer;
            ++it;
            continue;
        }
        if (const auto speaker = m_speakers.find(it->first); speaker != m_speakers.end() && speaker->second.IsShowing && cNow - handed.Since < 8s)
        {
            handed.NextTry = cNow + 300ms; // lets them finish
            ++it;
            continue;
        }
        std::string names;
        for (size_t i = 0; i < std::min<size_t>(handed.Items.size(), 8); ++i)
        {
            const std::string cName = ListName(TESForm::GetById(handed.Items[i].FormId));
            names += (i == 0 ? "" : i + 1 == handed.Items.size() ? " and " : ", ") + (handed.Items[i].Count > 1 ? std::to_string(handed.Items[i].Count) + " " : std::string()) + (cName.empty() ? "something" : cName);
        }
        if (Tell(pActor, "hands you " + names, true))
        {
            m_lastListener = it->first;
            m_lastTalk = cNow;
            handed.IsTold = true; // once, or they'd decide and pay twice
        }
        handed.NextTry = cNow + (handed.IsTold ? kAnswersWithin : std::chrono::milliseconds(1s));
        ++it;
    }
}

void NpcTalkService::ItemUpdate() noexcept
{
    UpdatePicking();
    UpdateGiving();
    UpdateHanded();
    const auto cNow = Clock::now();
    for (auto it = m_dressing.begin(); it != m_dressing.end();)
    {
        const auto& [itemId, until] = it->second;
        Actor* pActor = GetNpc(it->first);
        TESForm* pItem = TESForm::GetById(itemId);
        const bool cIsMine = pActor && pActor->GetNiNode() && pActor->GetExtension() && !pActor->GetExtension()->IsRemote();
        const bool cHasIt = cIsMine && pItem && pActor->GetItemCountInInventory(pItem) > 0;
        if (cHasIt) // the others see it like all clothes. Armor stays on, a weapon they change as they like
            EquipManager::Get()->Equip(pActor, pItem, nullptr, 1, nullptr, false, pItem->formType == FormType::Armor, false, false);
        if (cHasIt)
            spdlog::info("{:X} puts on {:X}", it->first, itemId);
        it = cHasIt || !pActor || !pItem || cNow > until ? m_dressing.erase(it) : std::next(it);
    }
}

void NpcTalkService::ItemClear() noexcept
{
    for (const auto& [formId, picking] : m_picking)
    {
        if (Actor* pActor = GetNpc(formId); pActor && pActor->GetNiNode())
            LetGo(pActor);
    }
    m_picking.clear();
    m_handed.clear();
    m_dressing.clear();
    m_deals.clear();
    m_giving = {};
    m_isHandKeyDown = false;
}

// Whether this was about gold between them and a player
bool NpcTalkService::DebtAct(Actor* apActor, bool aIsMe, const std::string& acAction) noexcept
{
    uint32_t number = 0, amount = 0;
    if (std::sscanf(acAction.c_str(), "lend %u", &number) == 1)
    {
        if (aIsMe)
            GetPaid(number);
        return true;
    }
    if (std::sscanf(acAction.c_str(), "repay %u", &number) == 1)
    {
        if (aIsMe)
            spdlog::info("{:X} gets {} gold back, {} paid", apActor->formID, number, PayGold(number));
        if (aIsMe && m_creditor.FormId == apActor->formID)
            DebtEndVisit();
        return true;
    }
    if (std::sscanf(acAction.c_str(), "deal %u", &number) == 1)
    {
        if (aIsMe)
            m_deal = {apActor->formID, std::min(number, 25u), 0, false, Clock::now() + 30min};
        return true;
    }
    if (std::sscanf(acAction.c_str(), "owes %x %u", &number, &amount) == 2) // the first one is nobody: the list starts again
    {
        if (aIsMe && !number)
            m_owed.clear();
        else if (aIsMe)
            m_owed[number] = amount;
        return true;
    }
    return false;
}

void NpcTalkService::DebtEndVisit() noexcept
{
    Actor* pActor = m_creditor.FormId ? GetNpc(m_creditor.FormId) : nullptr;
    if (pActor && m_creditor.IsWalking && pActor->GetExtension() && !pActor->GetExtension()->IsRemote())
    {
        LetGo(pActor);
        NativeVoid("EvaluatePackage", pActor);
    }
    m_creditor = {};
}

// The game's own prices stay as they are on the screen. What was agreed on is given back when the trade is over, on what
// was spent or earned in all, so buying something and selling it again brings nothing.
void NpcTalkService::DebtUpdateDeal() noexcept
{
    constexpr float kTradesWith = 500.f;
    constexpr int32_t kMostBack = 300;
    if (!m_deal.FormId)
        return;
    static const BSFixedString s_barter("BarterMenu");
    const auto* pUi = UI::Get();
    const bool cIsTrading = pUi && pUi->GetMenuOpen(s_barter);
    const int32_t cGold = MyGold();
    if (cIsTrading)
    {
        Actor* pMerchant = GetNpc(m_deal.FormId);
        m_deal.IsTrading = m_deal.IsTrading || (pMerchant && pMerchant->GetNiNode() && Distance(pMerchant, PlayerCharacter::Get()) < kTradesWith);
        return;
    }
    if (m_deal.IsTrading)
    {
        const int32_t cTraded = std::abs(cGold - m_deal.Gold);
        const int32_t cBack = std::min(kMostBack, cTraded * static_cast<int32_t>(m_deal.Percent) / 100);
        spdlog::info("Traded for {} gold with {:X}, {} percent agreed, {} back", cTraded, m_deal.FormId, m_deal.Percent, cBack);
        if (cTraded) // only looked around: the deal still stands
        {
            m_deal = {};
            GetPaid(static_cast<uint32_t>(cBack));
            return;
        }
        m_deal.IsTrading = false;
    }
    m_deal.Gold = cGold;
    if (Clock::now() > m_deal.Until)
        m_deal = {};
}

// Whoever waits for their money and sees this player comes up to them. The helper says who that is, and how often.
void NpcTalkService::DebtUpdate() noexcept
{
    const Speaks cWhoSays(WalkRules::kTalked);
    constexpr float kSpotsYou = 2200.f, kStandsBefore = 230.f;
    constexpr auto kAsksWho = 90s, kComes = 45s, kComesAgain = 600s;
    const auto cNow = Clock::now();
    if (cNow < m_nextDebt)
        return;
    m_nextDebt = cNow + 250ms;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!(s_parts & NotifyNpcsAway::kDebts) || !m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || pMe->IsDead() || SharedCharacter::IsLoadingScreenUp())
    {
        DebtEndVisit();
        return;
    }
    DebtUpdateDeal();

    static const BSFixedString s_menus[] = {"Dialogue Menu", "Loading Menu", "Console", "Sleep/Wait Menu", "RaceSex Menu", "Lockpicking Menu", "InventoryMenu", "BarterMenu", "ContainerMenu", "MapMenu", "Journal Menu"};
    const auto* pUi = UI::Get();
    const bool cIsBusy = pMe->IsInCombat() || !m_speakers.empty() || m_outing.FormId || m_along.pKind || !m_leading.empty() || !m_plans.empty() || m_question.FormId || m_task.What != Job::kNone || cNow - m_lastTalk < 20s ||
                         (pUi && std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acMenu) { return pUi->GetMenuOpen(acMenu); }));
    if (cIsBusy)
    {
        DebtEndVisit(); // comes back to it later
        return;
    }

    if (!m_creditor.FormId)
    {
        for (const auto& [formId, amount] : m_owed)
        {
            Actor* pActor = GetNpc(formId);
            const auto it = m_demanded.find(formId);
            if (!pActor || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->IsDead() || pActor->IsInCombat() || (it != m_demanded.end() && cNow - it->second < kComesAgain))
                continue;
            if (Distance(pActor, pMe) > kSpotsYou || IsKid(pActor) || IsAsleep(pActor) || m_smoking.count(formId) || m_working.count(formId) || Native<void*>("GetCurrentScene", nullptr, pActor) ||
                !Native<bool>("HasLOS", false, pActor, static_cast<TESObjectREFR*>(pMe)))
                continue;
            spdlog::info("{:X} wants {} gold back and comes over", formId, amount);
            m_creditor = {formId, false, cNow};
            break;
        }
    }
    if (!m_creditor.FormId)
    {
        if (cNow < m_nextOwed)
            return;
        const auto cPeople = PeopleAround(kSpotsYou);
        if (cPeople.empty())
            return;
        m_nextOwed = cNow + kAsksWho;
        static_cast<void>(Tell(cPeople.front(), "debts:", true)); // nobody hears that, and no AI is asked
        return;
    }

    Actor* pActor = GetNpc(m_creditor.FormId);
    if (!pActor || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->IsDead() || pActor->IsInCombat() || cNow - m_creditor.Since > kComes)
    {
        m_demanded[m_creditor.FormId] = cNow - kComesAgain + 60s; // can't get here, not right away again
        DebtEndVisit();
        return;
    }
    const bool cIsMine = !pActor->GetExtension()->IsRemote();
    if (!cIsMine && m_creditor.FormId != SharedCharacter::GetFollower(0) && m_creditor.FormId != SharedCharacter::GetFollower(1))
        m_world.ctx().at<OwnCrimesService>().OnHired(m_creditor.FormId); // from this game, or they can't walk up to this player
    const float cDistance = Distance(pActor, pMe);
    const bool cIsHere = cDistance < kStandsBefore && std::abs(pActor->position.z - pMe->position.z) < 150.f;
    if (!cIsHere)
    {
        if (cIsMine && SharedCharacter::GetFollower(0) != m_creditor.FormId)
        {
            WalkTo(pActor, pMe, 130.f, 450.f);
            m_creditor.IsWalking = true;
        }
        return;
    }
    if (cNow < m_creditor.NextTry)
        return;
    m_creditor.NextTry = cNow + 3s;
    if (!Tell(pActor, "still owes you money and the day to pay it back is over. You walked up to them about it", true))
        return;
    m_demanded[m_creditor.FormId] = cNow;
    m_owed.erase(m_creditor.FormId);
    m_lastTalk = cNow;
    m_lastListener = m_creditor.FormId; // the player can just answer
    LookAt(pActor, pMe);
    DebtEndVisit();
}

void NpcTalkService::OnUpdate(const UpdateEvent&) noexcept
{
    UpdateSmoking();
    UpdateOuting();
    UpdateHidden();
    TownUpdate(); // before the companion's courage
    UpdateFollower();
    PartUpdate();
    UpdateMouths();
    UpdateAlong();
    UpdateJoints();
    UpdateLead();
    UpdateTrail();
    HeardUpdate();
    TakeTurns();
    ParleyUpdate();
    UpdatePeace();
    BrawlUpdate();
    FistsUpdate();
    BodyUpdate();
    DidUpdate();
    RoadUpdate();
    UpdateWork();
    UpdateShelter();
    UpdateFolk();
    UpdateHall();
    MenuTopicManager::UpdateAnswers();
    MenuTopicManager::SkipToPlea();
    UpdateBearers();
    UpdateBodies();
    UpdateChildren();
    UpdateInitiative();
    UpdateWanted();
    UpdateBeasts();
    UpdateQuestion();
    UpdateSteel();
    UpdateColors();
    SteerColors();
    UpdateWatch();
    DebtUpdate();
    if (s_counter.FormId && Clock::now() > s_counter.From)
    {
        static const BSFixedString s_menus[] = {"Dialogue Menu", "BarterMenu", "InventoryMenu", "ContainerMenu", "MagicMenu", "MapMenu", "Journal Menu", "Loading Menu", "Console", "Sleep/Wait Menu", "Book Menu", "Lockpicking Menu"};
        auto* pUi = UI::Get();
        PlayerCharacter* pMe = PlayerCharacter::Get();
        Actor* pTrader = GetNpc(s_counter.FormId);
        const auto cSpeaker = m_speakers.find(s_counter.FormId);
        const bool cIsSpeaking = cSpeaker != m_speakers.end() && (!cSpeaker->second.Lines.empty() || cSpeaker->second.IsShowing);
        if (Clock::now() > s_counter.Until || !pUi || !pMe || !pTrader || pTrader->IsDead() || pMe->IsDead() || pTrader->IsInCombat() || pMe->IsInCombat() || Distance(pTrader, pMe) > 400.f || m_refused.count(s_counter.FormId))
            s_counter = {};
        else if (!cIsSpeaking && std::none_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acMenu) { return pUi->GetMenuOpen(acMenu); }))
        {
            spdlog::info("{:X} shows this player their goods", s_counter.FormId);
            s_counter = {};
            NativeVoid("ShowBarterMenu", pTrader);
        }
    }
    RefusalUpdate();
    MenuPickUpdate();
    AfterMenuUpdate();
    LedOffUpdate();
    LawLeftUpdate();
    UpdateMortals();
    UpdatePlans();
    ItemUpdate();
    UpdateReports();
    UpdateNotes();
    UpdateMenuTalks();
    UpdateAwake();
    UpdateOrder();
    UpdateNotice();
    UpdateOdd();
    UpdateHangs();
    UpdateFights();
    UpdateGestures();
    m_shows.Update();
    SteerAgain();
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
        if (pActor && !speaker.Lines.empty() && cNow < speaker.GetsUpBy && IsAsleep(pActor)) // out of bed first
        {
            ++it;
            continue;
        }
        if (pActor && !speaker.Lines.empty())
        {
            const Line cLine = std::move(speaker.Lines.front());
            speaker.Lines.pop_front();
            if (!cLine.Gesture.empty())
            {
                PlayGesture(pActor, cLine.Gesture, Utils::GetByServerId<Actor>(cLine.To));
                continue; // the sentence that goes with it is next
            }
            if (const char* const cpWhy = CantSay(pActor, speaker, cLine))
            {
                NpcWatchService::Tell(pActor->formID, 8, fmt::format("drops a line, {}", cpWhy));
                continue;
            }
            speaker.IsShowing = true;
            Hush(pActor->formID);
            if (cLine.IsScripted)
                Said(pActor, cLine.Text);
            Noted(pActor, cLine.Text, cLine.IsScripted || !speaker.To ? nullptr : Utils::GetByServerId<Actor>(speaker.To), cLine.IsScripted);
            const auto cVoiceTime = Speak(pActor, cLine.Voice);
            speaker.Until = cNow + (cVoiceTime > 0ms ? cVoiceTime + 150ms : TimeFor(cLine.Text));
            if (speaker.To && Utils::GetByServerId<Actor>(speaker.To) == PlayerCharacter::Get())
            {
                m_answerBy = it->first;
                m_answerUntil = speaker.Until;
                m_answerAsks = !cLine.Text.empty() && cLine.Text.find_last_not_of(" \"'") != std::string::npos && cLine.Text[cLine.Text.find_last_not_of(" \"'")] == '?';
            }
            std::scoped_lock _(m_drawLock);
            if (Distance(pActor, PlayerCharacter::Get()) < std::max(kCanHear, TalkDistance() * 1.4f)) // they may walk on during the answer
                m_subtitles[it->first] = CalledOf(pActor) + ": " + cLine.Text;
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
        else if (!speaker.Lines.empty())
            NpcWatchService::Tell(it->first, 8, "drops what was left to say, dead or gone");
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
    for (const auto& [formId, gesture] : m_gestures)
    {
        if (Actor* pActor = GetNpc(formId))
            EndGesture(pActor);
    }
    m_gestures.clear();
    ReleaseStanding();
    m_shows.Clear();
    m_outing = {};
    m_hidden.clear();
    m_stirred.clear();
    m_trailing.clear();
    s_parts = 0;
    s_moreParts = 0;
    m_listening.clear();
    m_along = {};
    m_joints.clear();
    m_handing.clear();
    m_isJointKeyDown = false;
    m_keepsThirdUntil = {};
    s_keepsThird = false;
    std::set<uint32_t> steered{m_question.FormId, m_creditor.FormId};
    for (const auto& [formId, way] : m_bodyWays)
        steered.insert(formId);
    m_bodyWays.clear();
    m_did.clear();
    m_notes.clear();
    m_saidAt.clear();
    m_toldToDraw.clear();
    m_road = {};
    m_toldName.clear();
    for (const auto& [formId, lead] : m_leading)
        steered.insert(formId);
    for (const auto& [formId, plan] : m_plans)
    {
        steered.insert(formId);
        steered.insert(plan.Called);
    }
    for (const auto& [formId, work] : m_working)
    {
        steered.insert(formId);
        if (Actor* pActor = work.IsSeat ? GetNpc(formId) : nullptr; pActor && pActor->GetNiNode())
        {
            FreeSeat(pActor);
            if (work.IsPlaying)
                StandUp(pActor);
            if (work.HasBegun)
                StepOff(pActor, work.Stood);
        }
    }
    for (const auto& [formId, posed] : m_posed)
        if (Actor* pActor = posed.HasBegun ? GetNpc(formId) : nullptr; pActor && pActor->GetNiNode())
            StandUp(pActor);
    m_posed.clear();
    for (const auto& [formId, shelter] : m_sheltering)
        steered.insert(formId);
    m_sheltering.clear();
    m_wentDry.clear();
    m_rainSince = m_dryAt = {};
    m_bodies.clear();
    m_seenAlive.clear();
    for (const uint32_t cFormId : steered)
    {
        if (Actor* pActor = cFormId ? GetNpc(cFormId) : nullptr; pActor && pActor->GetNiNode())
            LetGo(pActor);
    }
    m_leading.clear();
    m_plans.clear();
    m_reports.clear();
    EndTask();
    m_wokenBy.clear();
    m_sneaks = 0;
    m_struck.clear();
    m_kills.clear();
    m_noticed.clear();
    m_nextRemark = {};
    m_wears = 0;
    EndMortals();
    TownEnd();
    m_question = {};
    EndSteel("over", 5s);
    m_hurt.clear();
    m_hits.clear();
    m_fights.clear();
    m_taken.clear();
    m_peace.clear();
    m_listening.clear();
    BrawlClear();
    FistsClear();
    ItemClear();
    m_creditor = {};
    m_deal = {};
    m_refusal = {};
    s_counter = {};
    m_menuPick = {};
    m_refused.clear();
    m_topicSpeaker = 0;
    m_owed.clear();
    m_nextOwed = {};
    m_working.clear();
    for (const auto& [formId, until] : m_awake)
    {
        if (Actor* pActor = GetNpc(formId))
            LetGo(pActor);
    }
    m_awake.clear();
    CloseRaces();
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

bool NpcTalkService::CallOut(Actor* apActor, const std::string& acText, std::string aVoice) noexcept
{
    if (!apActor || !apActor->GetNiNode() || m_speakers.count(apActor->formID))
        return false;
    Line line{acText, std::move(aVoice)};
    line.IsScripted = true;
    m_speakers[apActor->formID].Lines.push_back(std::move(line));
    return true;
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

#include "NpcHangs.inl"
#include "NpcFolk.inl"
#include "NpcHall.inl"
#include "NpcThere.inl"
#include "NpcTurns.inl"
#include "NpcColors.inl"
#include "NpcWatch.inl"
