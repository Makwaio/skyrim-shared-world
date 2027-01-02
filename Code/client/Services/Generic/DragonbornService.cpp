#include <TiltedOnlinePCH.h>

#include <AI/AIProcess.h>
#include <Services/DragonbornService.h>
#include <Services/NpcTalkService.h>
#include <Services/ModEffectService.h>
#include <Services/OwnNature.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/AddTargetEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/RemoveSpellEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBlessing.h>
#include <Messages/NotifyHome.h>
#include <Messages/NotifyLetter.h>
#include <Messages/NotifyRemoveSpell.h>
#include <Messages/NotifyStep.h>
#include <Messages/RequestSoul.h>

#include <Components/TESFullName.h>
#include <Combat/CombatController.h>
#include <Forms/SpellItem.h>
#include <Forms/TESWorldSpace.h>
#include <Structs/GridCellCoords.h>
#include <Magic/EffectItem.h>
#include <Magic/MagicTarget.h>
#include <Forms/BGSAction.h>
#include <Forms/TESCombatStyle.h>
#include <Forms/TESFaction.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESRace.h>
#include <Forms/TESObjectARMO.h>
#include <Games/Animation/ActorMediator.h>
#include <Games/Animation/TESActionData.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Misc/ActorState.h>
#include <Misc/GameVM.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <random>
#include <set>

bool IsStanding(Actor* apActor) noexcept; // written further down

namespace
{
using Clock = std::chrono::steady_clock;

constexpr float kGoalMoved = 60.f;
constexpr uint32_t kSkyrim = 0x3C; // the land under the open sky
constexpr float kThingSeen = 7000.f, kThingGone = 10000.f;
constexpr float kLost = 6000.f; // further than this from where he should be: put there

const char* const kPlugin = "TogetherDragonborn.esp";
constexpr uint32_t kFirstBook = 0x840; // in TogetherDragonbornHome.esp, below it are the letters of the other plugin
constexpr uint32_t kFirstWings = 0x844; // the visual effects of plugin.py: at rest, opening, beating, gliding
enum { kRest, kOpen, kBeat, kGlide };
constexpr uint32_t kHaloShown = 0x849;
// White with red eyes in his seven days, the same with his own eyes on the last of them, nothing on him any more. And the light that falls around him, a softer one at the end
constexpr uint32_t kGloryShown[]{0, 0x8E2, 0x8E7, 0}, kShining = 0x8E5, kGlimmering = 0x8EA;
enum GloryStage
{
    kNoGlory,
    kFullGlory,
    kMildGlory,
    kLastGlory,
};
constexpr float kOpens = 0.7f; // seconds

constexpr uint32_t kIsAnimal = 0x13798, kIsPerson = 0x13794, kIsGiant = 0x10E984; // keywords
constexpr uint32_t kGreatHealing = 0xB62EE;

// How he fights. The first of two is the man, the second the angel
constexpr uint32_t kStyles[] = {0x950, 0x951};
constexpr float kArms[] = {1.1f, 1.3f}, kBreath[] = {150.f, 300.f}; // how fast his blade is, how fast stamina and magicka come back, where 100 is any other man
constexpr uint32_t kRightBlow = 0x13005, kHardBlow = 0x13383;       // the game's own actions
constexpr float kArmsReach = 175.f, kArmsHeight = 130.f;
constexpr int kBetween[] = {450, 150}, kBetweenMore[] = {700, 350}; // milliseconds from the end of a blow to the next
constexpr int kHardOnes[] = {15, 30};                               // of a hundred
constexpr float kHardCosts = 60.f;                                  // stamina

// The bolts in front of the player they hit, and what lies there to hang them on
constexpr uint32_t kBoltFelt[] = {0x853, 0x854}, kBoltSeen[] = {0x952, 0x953}, kNothingThere = 0xB79FF;
constexpr float kBoltAhead = 270.f;

// For whoever follows the player he fights
constexpr uint32_t kStillness = 0x955;
constexpr float kStillWithin = 3500.f;
constexpr auto kStillAgain = 40s, kStillAfter = 5s;
constexpr uint32_t kSpellForm = 22; // a form's type
constexpr float kRival = 2500.f;
constexpr uint32_t kPlayersAllies = 0x5A1A4; // a faction
constexpr uint32_t kRobe = 0xBACF3, kSandals = 0x3CA00; // his outfit
constexpr uint32_t kWhiteRobe = 0x970, kWhiteHood = 0x972, kWreath = 0x8FE; // white robes, foot wraps and hood, and the wreath of his seven days
constexpr float kStrength[] = {0.f, 5000.f, 3000.f}, kWeakness[] = {0.f, 300.f, 400.f}; // health (the server says how much), magicka, stamina
constexpr float kFlees = 0.1f; // of his health
constexpr uint8_t kRunsAway = 7;     // NotifyDragonborn::Doing, after kFly: a man without wings, nearly dead
constexpr uint32_t kConfidence = 1;  // the actor value: nobody without any stands and fights
constexpr float kHisCourage = 4.f, kRunsFrom = 2500.f;
constexpr uint32_t kCalm = 0x4DEE9; // a spell
constexpr uint32_t kKynesPeace = 0x82A3A, kKynesLight = 0x84B39; // the shout that calms beasts, as a spell, and its light on them
constexpr float kBareAt = 1300.f, kWaveGoes = 2100.f;            // how near an animal is that he does something about, and how far that reaches
constexpr float kWakes = 2.f;                                    // so much of its health takes a blow that wakes it
constexpr std::chrono::milliseconds kLullAgain = 4s, kWaveTakes = 1200ms, kBaredFor = 3s, kStaysQuiet = 60s, kIsLeftTo = 30s; // the last two: after a whole sleep, and after somebody woke it
constexpr size_t kFallsFrom = 0x240;                             // in a bhkCharacterController: the highest point, the damage of a fall counts from there
constexpr auto kMercyLasts = 90s, kNoSecondMercy = 600s;
constexpr float kLeaves = 0.3f; // of the health of townspeople and guards who only get in his way

// Whoever beats him into a corner is thrown back at once, on all three words of Unrelenting Force. The server hears of it too, he looks for a way out then
constexpr uint32_t kForce = 0x13F3A;
constexpr auto kLooksBack = 3s, kPushAgain = 7s, kPushAgainAsMan = 10s, kCallsAgain = 4s;
constexpr float kPushes = 450.f, kFalling = 0.08f, kThin = 0.35f, kLasts = 5.f; // how near they are, of his health in that time, of his health, and seconds

// Between a blow and whoever it's meant for. How near whoever strikes is to them, how near he is to the place between the two, and nobody taller than this: a giant's club nobody stops with his arm
constexpr float kStrikes = 200.f, kStrikesHigh = 130.f, kOneStep = 240.f, kTooTall = 190.f, kSwingsWide = 0.95f;
constexpr float kStepTakes = 0.24f, kStepMeets = 0.34f, kComesLate = 0.3f, kStepStands = 2.2f; // seconds: on his way, the blow on his arm, how much later that is when he's late, and how long he stands there
constexpr float kHeFeels = 0.33f, kStepBreath = 45.f, kDrillBreath = 12.f;                       // of the blow, and stamina
constexpr std::chrono::milliseconds kHeldLongest = 3s, kHeldLeast = 600ms, kStepAgain = 8s, kDrillAgain = 2500ms, kTeacherStrikes = 4500ms;
constexpr auto kNumb = 12s; // his sword arm, after a blow he called back
constexpr float kInThePath = 0.5f, kCallCosts = 0.25f; // how far to the side somebody stands whom he didn't aim at, and of all his stamina
constexpr float kLetsGo = 280.f, kTurnedAway = 1.2f; // how far whoever struck has to go back, or turn, until he has nobody to hold any more
constexpr uint32_t kIsDragon = 0x35D59, kLowDust = 0x1A13C, kThud = 0x137D1; // a keyword, the game's own small dust, and a blow on a light shield

// The empty hand. How little is left of whoever he fights, from how far, how long it is held out, and how long nobody has to answer for a blow that was under way already
constexpr float kNearlyBeaten = 0.4f, kHandReaches = 500.f, kOneStepBack = 60.f, kBackTakes = 0.5f, kWasUnderWay = 1.3f, kStrikesAtHand = 320.f;
constexpr uint8_t kHandOut = 5;
constexpr auto kPeaceLasts = 600s;
constexpr uint32_t kIsVampire = 0xA82BB, kHeapOfStones = 0x97710; // a keyword, and flat stones from the game itself. As it is it would cover a cart
constexpr float kHeapScale = 0.45f, kHeapHides = 170.f;

// Flying, in units a second
constexpr float kFast = 475.f, kUp = 260.f, kStart = 125.f, kPush = 210.f;

// The last bit to whoever he fights he takes in one quick step of about 6 feet. From farther away he runs like anybody else
constexpr float kRushFrom = 230.f, kRushTo = 420.f; // how far away whoever he goes for is
constexpr float kStep = 130.f, kSteps = 520.f, kStepStops = 100.f; // how far it goes, how fast, in units a second, and never closer to them than this
constexpr float kRushStops = 170.f, kRushes = 1300.f; // the leaps: how far in front of them he ends, and how fast he gets there
constexpr auto kRushAgain = 12s, kRushAgainInWrath = 9s;
constexpr float kGlidesTo = 4000.f, kGlidesIndoors = 1200.f; // freed from a tight spot he goes there on his own feet, as far as this, and is never simply gone
constexpr auto kStuck = 5s; // on one spot in a fight: with wings he goes over whatever is between them
constexpr float kLeapTo = 9000.f, kLeaps = 1500.f;
constexpr uint32_t kWhirlwinds[] = {0x2F7BE, 0x2F7BF, 0x2F7C0}; // one, two and three words of it, for the sound
constexpr float kSwift = 115.f, kSwiftWithWings = 155.f;          // where 100 is any other man
constexpr float kFists = 16.f;                                  // what a bare hand of his does, about an iron sword

// His work
constexpr float kReach = 330.f;                     // from here the game itself brings him to a forge or a bench
constexpr uint32_t kHarvested = 1 << 13;            // a plant that has nothing on it any more
constexpr auto kTree = static_cast<FormType>(38), kFlora = static_cast<FormType>(39), kFurniture = static_cast<FormType>(40);

// What can be caught without becoming anything, from Skyrim.esm and Dragonborn.esm
constexpr uint32_t kDiseases[] = {0x10A24A, 0x10A24C, 0x10A24D, 0x10A24E, 0x10A24F, 0x10A250, 0xB877C, 0xB877E, 0xB877F, 0xB8781, 0xB8782, 0xB8783};
constexpr uint32_t kDiseasesOfSolstheim[] = {0x285C1, 0x1FF2E};

std::atomic<uint32_t> s_bodyId{}, s_carried{}, s_prey{}, s_spared{}, s_holds{};

// How his fights go, for the log: numbers to set him right by
struct Fight
{
    Clock::time_point Last{};
    int Given{}, Taken{};
    float Gave{}, Took{}, Hardest{};
    Clock::time_point LastGiven{}, LastTaken{};
    float Burned{}, Burns{}; // out of Gave and Took: what fire, frost, sparks and the like do in every frame, each time a little
    uint32_t With{};
    Clock::time_point First{};
    int Swings{}, Mine{}; // how often he and this player struck, hit or not
};
std::mutex s_stillLock;
std::set<uint32_t> s_still;    // nothing hurts them
std::set<uint32_t> s_sleeping; // animals he has put to sleep: only a blow hurts them, the ground doesn't
std::mutex s_betweenLock;
struct
{
    uint32_t Against{}, For{}, Teacher{};
    uint8_t How{};
    bool IsFelt{};
    float Owed{}; // what whoever stands behind him would have lost
    Clock::time_point Until{}, Taught{};
} s_between; // from two threads
std::atomic<int64_t> s_calledBack{}; // until then no blow of his lands: he called it back
std::mutex s_fightLock;
Fight s_fight{};
std::atomic<float> s_hisBlows{1.f}, s_giantBlows{1.f}, s_playerBlows{1.f}, s_mobBlows{1.f};

// Whom this player struck, and what they took. From the hooks, told to the server between two frames
struct Blow
{
    Clock::time_point Last{};
    float Least{1.f}; // of their health
    bool WasPeaceful{}, IsTold{}, IsSpared{};
};
std::mutex s_soulLock;
std::map<uint32_t, Blow> s_blows;
std::atomic<bool> s_struckHim{}; // this player him, since the server heard of it
std::vector<std::pair<uint8_t, uint32_t>> s_thefts; // kind, whose pockets

// The game calls this when a sentence has been slept off. Whoever breaks out or pays never comes by here
using TServePrisonTime = void (*)(PlayerCharacter*);
TServePrisonTime RealServePrisonTime = nullptr;
constexpr size_t kServePrisonTime = 0xBA;                                                 // right before Actor::PayFine
constexpr size_t kPrisonFaction = offsetof(PlayerCharacter, objectives) + 0x198; // whose prisoner they are, a TESFaction*
std::atomic<uint32_t> s_servedFor{}; // the law of that jail, until the server has heard of it

void HookServePrisonTime(PlayerCharacter* apThis)
{
    // Afterwards the game doesn't know any more
    const auto* pLaw = *reinterpret_cast<TESForm* const*>(reinterpret_cast<const uint8_t*>(apThis) + kPrisonFaction);
    const uint32_t cLaw = pLaw ? pLaw->formID : 0;
    RealServePrisonTime(apThis);
    spdlog::info("Jail: a sentence is served, law {:X}", cLaw);
    s_servedFor = cLaw;
}

// Above whoever he hunts: how near and far, how low and high, never lower than, and how fast while he takes aim
constexpr float kNear = 600.f, kFar = 1500.f, kLow = 420.f, kHigh = 950.f, kLowest = 330.f, kAiming = 90.f;
// He crouches, leaps, and has his feet out before he touches the ground
constexpr float kCrouches = 0.22f, kSprings = 540.f, kLeapLasts = 0.6f, kFeetOut = 330.f, kTouches = 0.9f;
constexpr uint32_t kDust = 0x1A13B, kHardDust = 0xD5100; // the game's own, the second one is a dragon's landing
enum Stage : uint8_t { kGround, kLeap, kAloft, kDrop, kTouch };
constexpr uint32_t kLightBow = 0x90A, kLightArrow = 0x90E;
constexpr uint32_t kReleases = 0x13454; // the game's own action, the string is let go
constexpr uint32_t kVoice = 0x13008;                      // the game's own action, he draws his breath for a shout
constexpr uint32_t kStringDrawn = 10, kStringGone = 11;   // attack states of a bow, the last ones are four
constexpr uint32_t kFirstArrow = 0x956, kLastArrow = 0x958; // arrows of light as spells
constexpr int32_t kBow = 7;             // GetEquippedItemType
constexpr auto kDraws = 900ms;

// Through the game's own entrance, that's where the other players hear of it. ActorMediator::PerformAction goes past it
bool Perform(TESActionData* apAction) noexcept
{
    using TPerform = uint8_t(ActorMediator*, TESActionData*);
    POINTER_SKYRIMSE(TPerform, s_perform, 38949);
    return s_perform.Get()(ActorMediator::Get(), apAction) != 0;
}

template <class TType, class... TArgs> void Call(const char* acpType, const char* acpName, const TType* apThis, TArgs... aArgs) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName))
    {
        const PapyrusFunction<void, TType, TArgs...> cFunction(pFunction);
        cFunction(apThis, std::move(aArgs)...);
    }
    else
        spdlog::error("No Papyrus function {}", acpName);
}

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

// The way the game's own scripts cast: at once, without a move of the hands and without magicka
// From his left hand: the one with the bow
void CastAt(Actor* apCaster, uint32_t aSpell, TESObjectREFR* apTarget, MagicSystem::CastingSource aFrom = MagicSystem::CastingSource::INSTANT) noexcept
{
    TESForm* pForm = aSpell ? TESForm::GetById(aSpell) : nullptr;
    auto* pSpell = pForm ? Cast<MagicItem>(pForm) : nullptr;
    MagicCaster* pCaster = apCaster->GetMagicCaster(aFrom);
    if (!pSpell || !pCaster)
    {
        spdlog::warn("The Dragonborn can't cast {:X}", aSpell);
        return;
    }
    // MagicCaster.h leaves out the last one, who is to blame for it
    using TCast = uint64_t(MagicCaster*, MagicItem*, bool, TESObjectREFR*, float, bool, float, Actor*);
    (*reinterpret_cast<TCast***>(pCaster))[1](pCaster, pSpell, false, apTarget, 1.f, false, 0.f, apCaster);
}

bool Is(const Actor* apActor, uint32_t aKeyword) noexcept
{
    TESForm* pKeyword = TESForm::GetById(aKeyword);
    return pKeyword && Ask<bool, TESForm>("Form", "HasKeyword", false, static_cast<const TESForm*>(apActor), pKeyword);
}

uint32_t FormOf(const char* acpPlugin, uint32_t aId) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(acpPlugin);
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(aId) : 0;
}

float HealthOf(const Actor* apActor) noexcept
{
    const float cAll = apActor->GetActorPermanentValue(ActorValueInfo::kHealth);
    return cAll > 0.f ? apActor->GetActorValue(ActorValueInfo::kHealth) / cAll : 1.f;
}

// Somebody who belongs to a hold, and whom the server hasn't named as the one he came for
bool IsBystander(Actor* apActor) noexcept
{
    return apActor->formID != s_prey && !apActor->GetExtension()->IsPlayer() && Is(apActor, kIsPerson) && Ask<TESFaction*, Actor>("Actor", "GetCrimeFaction", nullptr, apActor);
}

// An arrow of light as a spell
bool IsArrow(uint32_t aSpell) noexcept
{
    const uint32_t cKind = aSpell & 0xFFF;
    return cKind >= kFirstArrow && cKind <= kLastArrow && aSpell == FormOf(kPlugin, cKind);
}

bool Animate(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString name(acpEvent);
    return apActor->SendAnimationEvent(&name);
}

// 29/12: he snaps his fingers, and it is heard. The click is made here, quieter from further away
void SnapSound(float aFar) noexcept
{
    const float cLoud = aFar < 350.f ? 1.f : (2800.f - aFar) / 2450.f; // full within 5 m, gone at 40 m
    if (cLoud <= 0.f)
        return;
    constexpr uint32_t cRate = 44100, cCount = cRate / 16;
    static uint8_t s_wav[44 + cCount * 2];
    uint8_t* pAt = s_wav;
    const auto cPut = [&pAt](uint32_t aValue, int aBytes)
    {
        for (int i = 0; i < aBytes; ++i)
            *pAt++ = static_cast<uint8_t>(aValue >> (8 * i));
    };
    const auto cSay = [&pAt](const char* acpFour)
    {
        for (int i = 0; i < 4; ++i)
            *pAt++ = static_cast<uint8_t>(acpFour[i]);
    };
    cSay("RIFF");
    cPut(36 + cCount * 2, 4);
    cSay("WAVE");
    cSay("fmt ");
    cPut(16, 4);
    cPut(1, 2); // plain samples
    cPut(1, 2); // one channel
    cPut(cRate, 4);
    cPut(cRate * 2, 4);
    cPut(2, 2);
    cPut(16, 2);
    cSay("data");
    cPut(cCount * 2, 4);
    uint32_t noise = 22695477;
    float before = 0.f;
    for (uint32_t i = 0; i < cCount; ++i)
    {
        noise = noise * 1664525u + 1013904223u;
        const float cNoise = static_cast<float>(noise >> 16) / 32768.f - 1.f;
        const float cTime = static_cast<float>(i) / static_cast<float>(cRate);
        const float cWave = (cNoise - before) * 0.45f * std::exp(-cTime / 0.004f) + std::sin(6.2831853f * 2300.f * cTime) * 0.5f * std::exp(-cTime / 0.009f);
        before = cNoise;
        const float cHeard = cWave > 1.f ? 1.f : cWave < -1.f ? -1.f : cWave;
        cPut(static_cast<uint16_t>(static_cast<int16_t>(cHeard * cLoud * 30000.f)), 2);
    }
    using TPlay = int(__stdcall*)(const void*, void*, unsigned long);
    static const auto s_play = reinterpret_cast<TPlay>(GetProcAddress(LoadLibraryA("winmm.dll"), "PlaySoundA"));
    if (s_play)
        s_play(s_wav, nullptr, 0x0001 | 0x0002 | 0x0004); // without waiting, no other sound if it fails, from memory
}

// Both hands, open, towards whoever is in front of him. The Greybeards' own move is taken by his body, but nothing is to be seen of it
bool RaiseHands(Actor* apActor) noexcept
{
    return Animate(apActor, "IdleCO2Ceremony2Blessing") || Animate(apActor, "IdlePray");
}

// The game's own moves for a kind of work, the first one he knows is taken
bool PlayWork(Actor* apActor, uint8_t aTask) noexcept
{
    static const std::map<uint8_t, std::vector<const char*>> s_moves{
        {NotifyDragonborn::kForge, {"IdleBlackSmithForgeEnter"}},
        {NotifyDragonborn::kAnvil, {"IdleBlackSmithingEnterStart"}},
        {NotifyDragonborn::kSmelter, {"IdleSmelterEnter"}},
        {NotifyDragonborn::kRack, {"IdleTanningEnter"}},
        {NotifyDragonborn::kWheel, {"IdleSharpeningWheelStart"}},
        {NotifyDragonborn::kBench, {"IdleHammerTableEnter"}},
        {NotifyDragonborn::kEnchanter, {"IdleEnchantingEnter"}},
        {NotifyDragonborn::kAlchemy, {"IdleAlchemyEnter"}},
        {NotifyDragonborn::kChop, {"IdleWoodChopStart"}},
        {NotifyDragonborn::kMine, {"IdlePickaxeFloorEnter"}},
        {NotifyDragonborn::kCook, {"IdleCookingPotEnter", "IdleCookingSpitEnter"}},
        {NotifyDragonborn::kHammer, {"IdleHammerTableEnter"}},
        {NotifyDragonborn::kPray, {"IdlePray"}},
        {NotifyDragonborn::kFarm, {"IdleHoe", "IdlePickup_Ground"}},
        {NotifyDragonborn::kSweep, {"idleLooseSweepingStart"}},
        {NotifyDragonborn::kWarm, {"IdleWarmHands", "IdleWarmHandsStanding"}},
        {NotifyDragonborn::kLook, {"IdleLookFar"}},
        {NotifyDragonborn::kPick, {"IdlePickup_Ground"}},
        {NotifyDragonborn::kShelve, {"IdleGive", "IdleTake"}},
        {NotifyDragonborn::kOffer, {"IdleGive"}},
        {NotifyDragonborn::kSetDown, {"IdlePickup_Ground"}}, // the wood pile's own move leaves a log in his hands
        {NotifyDragonborn::kKnot, {"IdleSitCrossLeggedEnter"}},
        {NotifyDragonborn::kDig, {"IdleHoe", "IdlePickaxeFloorEnter"}},
        {NotifyDragonborn::kKneel, {"IdlePrayCrouchedEnter", "IdleKneelingEnter", "IdlePray"}},
        {NotifyDragonborn::kLean, {"IdleLeanTableEnter", "IdleRailLeanEnter"}},
        {NotifyDragonborn::kServe, {"IdleOffsetCarryPotServe", "IdleGive"}},
        {NotifyDragonborn::kStool, {"IdleStoolEnter"}},
        {NotifyDragonborn::kDesk, {"IdleWriteTableChairEnterInstant"}},
        {NotifyDragonborn::kEat, {"idleEatingStandingStart"}},
        {NotifyDragonborn::kDrink, {"idleDrinkingStandingStart", "IdleDrink"}},
    };
    // At a table he does it sitting
    if ((aTask == NotifyDragonborn::kEat || aTask == NotifyDragonborn::kDrink) && apActor->actorState.IsInFurniture())
        return Animate(apActor, aTask == NotifyDragonborn::kEat ? "ChairEatingStart" : "ChairDrinkingStart");
    const auto it = s_moves.find(aTask);
    return it != s_moves.end() && std::any_of(it->second.begin(), it->second.end(), [apActor](const char* acpMove) { return Animate(apActor, acpMove); });
}

// The last steps, with the game's own path finding. The script that would wait for him doesn't exist, its number is never used
bool PathTo(Actor* apActor, TESObjectREFR* apTarget) noexcept
{
    constexpr uint32_t cNobodyWaits = 0xFFFFFF00;
    constexpr float cWalks = 0.5f;
    using TPathToReference = bool(__fastcall*)(void*, uint32_t, Actor*, TESObjectREFR*, float);
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "PathToReference");
    return pFunction && reinterpret_cast<TPathToReference>(pFunction)(GameVM::Get()->virtualMachine, cNobodyWaits, apActor, apTarget, cWalks);
}

// The game lets nobody but a player down on a chair or into a bed by using it. He has packages of his own for that, which count while this value says so
constexpr uint32_t kSeatValue = 73; // Variable06, his plugin reads it

float SeatHow(uint8_t aTask) noexcept
{
    switch (aTask)
    {
    case NotifyDragonborn::kEat:
    case NotifyDragonborn::kDrink:
    case NotifyDragonborn::kDesk:
    case NotifyDragonborn::kMill: return 1.f;
    case NotifyDragonborn::kBed: return 2.f;
    default: return 0.f;
    }
}

void TakeSeat(Actor* apActor, TESObjectREFR* apSeat, uint8_t aTask) noexcept
{
    const float cHow = SeatHow(aTask);
    if (cHow == 0.f)
    {
        apSeat->Activate(apActor, 0, nullptr, 0, 1);
        return;
    }
    if (apActor->GetActorValue(kSeatValue) != cHow)
        apActor->SetActorValue(kSeatValue, cHow);
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

uint32_t ServerIdOf(uint32_t aFormId) noexcept
{
    for (const auto entity : World::Get().view<FormIdComponent>())
    {
        if (World::Get().get<FormIdComponent>(entity).Id == aFormId)
            return Utils::GetServerId(entity).value_or(0);
    }
    return 0;
}

float Far(const NiPoint3& acA, const glm::vec3& acB) noexcept
{
    const float cX = acA.x - acB.x, cY = acA.y - acB.y, cZ = acA.z - acB.z;
    return std::sqrt(cX * cX + cY * cY + cZ * cZ);
}

NiPoint3 ToPoint(const glm::vec3& acFrom) noexcept
{
    NiPoint3 point{};
    point.x = acFrom.x;
    point.y = acFrom.y;
    point.z = acFrom.z;
    return point;
}

// What stands in his letters, by the number of the book in this game. Read by the game when it opens a book.
std::mutex s_lettersLock;
std::map<uint32_t, std::string> s_letters;

// The game's own string, as far as the book menu reads it
struct BookText
{
    const char* cpData;
    uint16_t Length;
    uint16_t Size;
    uint32_t Pad;
};
static_assert(sizeof(BookText) == 0x10);

using TOpenBookMenu = void(const BookText&, const void*, TESObjectREFR*, TESForm*, const NiPoint3&, const void*, float, bool);
TOpenBookMenu* RealOpenBookMenu = nullptr;

void HookOpenBookMenu(const BookText& acText, const void* apExtra, TESObjectREFR* apReference, TESForm* apBook, const NiPoint3& acPosition, const void* apRotation, float aScale, bool aUseDefault)
{
    static std::string s_open; // stays for as long as the book does
    if (apBook)
    {
        std::lock_guard _(s_lettersLock);
        if (const auto it = s_letters.find(apBook->formID); it != s_letters.end())
        {
            s_open = it->second;
            const BookText cText{s_open.c_str(), static_cast<uint16_t>(s_open.size()), static_cast<uint16_t>(s_open.size() + 1), 0};
            RealOpenBookMenu(cText, apExtra, apReference, apBook, acPosition, apRotation, aScale, aUseDefault);
            return;
        }
    }
    RealOpenBookMenu(acText, apExtra, apReference, apBook, acPosition, apRotation, aScale, aUseDefault);
}

TiltedPhoques::Initializer s_bookHook(
    []()
    {
        // BookMenu::OpenBookMenu, number from CommonLibSSE-NG (50122 in SE, 51053 in AE)
        const VersionDbPtr<TOpenBookMenu> cOpenBookMenu(51053);
        RealOpenBookMenu = cOpenBookMenu.Get();
        TP_HOOK(&RealOpenBookMenu, HookOpenBookMenu);
    });
} // namespace

DragonbornService::DragonbornService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_dragonbornConnection = aDispatcher.sink<NotifyDragonborn>().connect<&DragonbornService::OnDragonborn>(this);
    m_letterConnection = aDispatcher.sink<NotifyLetter>().connect<&DragonbornService::OnLetter>(this);
    m_homeConnection = aDispatcher.sink<NotifyHome>().connect<&DragonbornService::OnHome>(this);
    m_blessingConnection = aDispatcher.sink<NotifyBlessing>().connect<&DragonbornService::OnBlessing>(this);
    m_stepConnection = aDispatcher.sink<NotifyStep>().connect<&DragonbornService::OnStep>(this);
    m_stillEndsConnection = aDispatcher.sink<NotifyRemoveSpell>().connect<&DragonbornService::OnStillEnds>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&DragonbornService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&DragonbornService::OnDisconnected>(this);
}

namespace
{
// What can be said to him with E: its conditions look at these two numbers (TogetherDragonborn.esp, made by addmenu.py)
void KeepMenu(const NotifyDragonborn& acMessage) noexcept
{
    constexpr const char* kPlugin = "TogetherDragonborn.esp";
    const auto cSet = [&](uint32_t aId, bool aIs)
    {
        const uint32_t cId = FormOf(kPlugin, aId);
        auto* pGlobal = cId ? Cast<TESGlobal>(TESForm::GetById(cId)) : nullptr;
        if (pGlobal && pGlobal->f != (aIs ? 1.f : 0.f))
            pGlobal->f = aIs ? 1.f : 0.f;
    };
    const bool cInWrath = (acMessage.Looks & NotifyDragonborn::kWrath) != 0;
    cSet(0x982, cInWrath);
    // While he stands and talks he still walks with whoever he walked with before
    if (acMessage.Doing == NotifyDragonborn::kFollow)
        cSet(0x981, acMessage.PlayerServerId && Utils::GetByServerId<Actor>(acMessage.PlayerServerId) == PlayerCharacter::Get());
    else if (acMessage.Doing != NotifyDragonborn::kStay || !acMessage.PlayerServerId)
        cSet(0x981, false);
    // In his seven days he walks with nobody: the line for it is there, but grey, the way the game shows what was said already
    const uint32_t cLine = FormOf(kPlugin, 0x9C0), cTopic = FormOf(kPlugin, 0x9A0);
    auto* pLine = cLine && cTopic ? reinterpret_cast<uint8_t*>(TESForm::GetById(cLine)) : nullptr;
    if (pLine && *reinterpret_cast<TESForm**>(pLine + 0x30) == TESForm::GetById(cTopic)) // its topic, 0x2A: said once
        pLine[0x2A] = cInWrath ? 1 : 0;
}
} // namespace

void DragonbornService::OnDragonborn(const NotifyDragonborn& acMessage) noexcept
{
    KeepMenu(acMessage);
    Actor* pActor = Cast<Actor>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.Body)));
    if (!pActor || !pActor->baseForm)
    {
        static bool s_hasTold = false;
        if (!std::exchange(s_hasTold, true))
            spdlog::warn("The Dragonborn isn't in this game: TogetherDragonborn.esp is missing");
        return;
    }
    s_bodyId = m_bodyId = pActor->formID;
    m_doing = acMessage.Doing;
    const bool cSnaps = (acMessage.Looks & NotifyDragonborn::kSnaps) && !(m_looks & NotifyDragonborn::kSnaps);
    m_looks = acMessage.Looks;
    m_task = acMessage.Task;
    m_thing = m_task && acMessage.Doing == NotifyDragonborn::kStay ? m_world.GetModSystem().GetGameId(acMessage.Thing) : 0;
    if (m_givenUp != m_thing)
        m_givenUp = 0;
    // Every game counts the blows this player and its own NPCs get from him, so all of them need to know
    s_hisBlows = acMessage.Might[1];
    s_giantBlows = acMessage.Might[2];
    s_playerBlows = acMessage.Might[3];
    s_mobBlows = acMessage.Might[4];
    const Actor* pNamed = acMessage.PlayerServerId && (acMessage.Doing == NotifyDragonborn::kHunt || acMessage.Doing == NotifyDragonborn::kFly) ? Utils::GetByServerId<Actor>(acMessage.PlayerServerId) : nullptr;
    s_prey = pNamed ? pNamed->formID : 0;
    if (s_prey == 0x14)
        m_stillUntil = Clock::now() + 120s;
    else
        m_stillUntil = std::min(m_stillUntil, Clock::now() + kStillAfter);
    m_isMover = acMessage.IsMover && acMessage.Doing != NotifyDragonborn::kAway;
    m_sure = acMessage.Between;
    m_calls = acMessage.Calls;
    m_opens = acMessage.Hand;
    m_notFor.clear();
    for (const uint32_t cWho : acMessage.NotFor)
        if (const Actor* pNot = Utils::GetByServerId<Actor>(cWho))
            m_notFor.push_back(pNot->formID);
    m_isAbove = acMessage.Doing == NotifyDragonborn::kFly && acMessage.PlayerServerId;
    if (!m_isMover)
        s_holds = 0;
    // His fingers snap. Heard and seen only where he is: the same room or the same land
    if (cSnaps && !pActor->IsDead())
    {
        PlayerCharacter* pPlayer = PlayerCharacter::Get();
        if (pActor->GetWorldSpace() ? pActor->GetWorldSpace() == pPlayer->GetWorldSpace() : pActor->parentCell == pPlayer->parentCell)
            SnapSound(glm::distance(static_cast<const glm::vec3&>(pPlayer->position), static_cast<const glm::vec3&>(pActor->position)));
        if (m_isMover && !pActor->GetExtension()->IsRemote() && !m_flight.IsOn && !pActor->IsInCombat() && !pActor->actorState.IsWeaponDrawn() && IsStanding(pActor))
            Animate(pActor, "IdleComeThisWay");
    }
    if (!m_isMover && m_flight.IsOn)
    {
        m_flight = {};
        s_carried = 0;
    }

    if (acMessage.Doing == NotifyDragonborn::kAway)
    {
        if (!pActor->IsDisabled())
        {
            spdlog::info("The Dragonborn goes his own way, out of this game");
            pActor->Disable();
        }
        m_isHere = m_isHunting = m_isStrong = false;
        return;
    }
    if (!acMessage.IsMover) // comes like every other NPC, from the game that has him
    {
        const uint32_t cSpell = acMessage.Strike ? m_world.GetModSystem().GetGameId(acMessage.Strike) : 0;
        if (cSpell && !IsArrow(cSpell) && pActor->GetNiNode() && !pActor->IsDead()) // the bow comes with his other movements
            Gather(pActor, cSpell);
        m_isHunting = m_isStrong = false;
        return;
    }

    BringIn(pActor, acMessage);
    if (!pActor->GetNiNode()) // the next message finds him
        return;
    Equip(pActor, acMessage);
    StayDressed(pActor, acMessage);
    MakeStrong(pActor, acMessage);
    if (std::exchange(m_isNew, false) && acMessage.Health > 0.f && !pActor->IsDead()) // as badly hurt as he was where he comes from
        pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::clamp(acMessage.Health, 0.05f, 1.f) * pActor->GetActorPermanentValue(ActorValueInfo::kHealth));

    const uint32_t cWasAbove = m_below;
    m_below = acMessage.Doing == NotifyDragonborn::kFly && pNamed && !const_cast<Actor*>(pNamed)->IsDead() && const_cast<Actor*>(pNamed)->GetNiNode() ? pNamed->formID : 0;
    if (acMessage.Doing == NotifyDragonborn::kFly)
        TakeOff(pActor, acMessage.Goal, acMessage.Height, false);
    else if (m_flight.IsOn && cWasAbove && pNamed) // down to them, he'd fall like a stone otherwise
    {
        const NiPoint3& there = pNamed->position;
        const float cX = pActor->position.x - there.x, cY = pActor->position.y - there.y, cFar = std::max(1.f, std::hypot(cX, cY));
        m_flight.Goal = {there.x + cX / cFar * 160.f, there.y + cY / cFar * 160.f, there.z + 10.f};
        m_flight.Height = pActor->position.z;
        m_flight.IsFleeing = m_flight.IsClimbing = false;
        m_comesDown = Clock::now();
    }
    else if (m_flight.IsOn && Clock::now() - m_comesDown > 12s && (!m_flight.IsFleeing || Clock::now() - m_flight.Since > 8s)) // the server says that he has arrived
        Land(pActor);
    if (m_flight.IsOn && m_below)
    {
        Actor* pBelow = const_cast<Actor*>(pNamed);
        Aim(pActor, pBelow);
        if (acMessage.Strike)
            Throw(pActor, pBelow, m_world.GetModSystem().GetGameId(acMessage.Strike));
        if (acMessage.Looks & NotifyDragonborn::kAims)
            Shoot(pActor, pBelow);
    }

    // The server names whoever he listens to
    const bool cHolds = !(m_looks & NotifyDragonborn::kHealing) && !m_flight.IsOn && (m_looks & NotifyDragonborn::kArmed || (m_looks & NotifyDragonborn::kWrath && acMessage.PlayerServerId && (acMessage.Doing == NotifyDragonborn::kStay || acMessage.Doing == NotifyDragonborn::kWalk)));
    const bool cHeld = s_holds.exchange(cHolds ? pActor->formID : 0) != 0;
    if (cHolds && !pActor->actorState.IsWeaponDrawn() && Clock::now() > m_nextDraw)
    {
        m_nextDraw = Clock::now() + 3s;
        pActor->SetWeaponDrawnEx(true);
        spdlog::info("The Dragonborn draws, he listens to player {} with it in his hand", acMessage.PlayerServerId);
    }
    else if (cHeld && !cHolds && acMessage.Doing != NotifyDragonborn::kHunt && !m_flight.IsOn && !pActor->IsInCombat())
        pActor->SetWeaponDrawnEx(false);

    // Whoever he talks with has him in front of them
    if (acMessage.IsMover && acMessage.Doing == NotifyDragonborn::kStay && acMessage.PlayerServerId && !m_flight.IsOn && !pActor->IsInCombat() && !pActor->actorState.IsInFurniture())
    {
        if (const Actor* pWith = Utils::GetByServerId<Actor>(acMessage.PlayerServerId))
        {
            const float cFaces = std::atan2(pWith->position.x - pActor->position.x, pWith->position.y - pActor->position.y);
            if (std::abs(std::remainder(cFaces - pActor->rotation.z, 6.28318f)) > 0.5f)
                pActor->SetRotation(0.f, 0.f, cFaces);
        }
    }

    const bool cRuns = acMessage.Doing == kRunsAway;
    TakeSides(pActor, !cRuns && acMessage.Doing != NotifyDragonborn::kHunt && !m_isAbove && !(acMessage.Looks & NotifyDragonborn::kAloof) && !(acMessage.Looks & NotifyDragonborn::kWrath && acMessage.PlayerServerId));
    if (!m_flight.IsOn)
    {
        const bool cIsHunting = acMessage.Doing == NotifyDragonborn::kHunt;
        Actor* pPrey = cIsHunting ? Utils::GetByServerId<Actor>(acMessage.PlayerServerId) : nullptr;
        if (pPrey && pPrey->IsDead())
            pPrey = nullptr;
        // In his seven days he only fights the player he came for. Nobody else, and nobody he listens to or has forgiven
        const Actor* pFights = !cIsHunting && m_looks & NotifyDragonborn::kWrath && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if ((!cIsHunting && std::exchange(m_isHunting, false)) || (pFights && const_cast<Actor*>(pFights)->GetExtension()->IsPlayer()))
            pActor->StopCombat();
        m_isHunting = cIsHunting;
        if (const float cCourage = pActor->actorValueOwner.GetBaseValue(kConfidence); cRuns != (cCourage < 1.f))
        {
            pActor->actorValueOwner.SetBaseValue(kConfidence, cRuns ? 0.f : kHisCourage);
            spdlog::info("The Dragonborn {}, health {:.0f}", cRuns ? "runs for his life" : "has his courage back", pActor->GetActorValue(ActorValueInfo::kHealth));
        }
        Actor* pFrom = cRuns ? Utils::GetByServerId<Actor>(acMessage.PlayerServerId) : nullptr;
        if (pFrom && !pFrom->IsDead() && !pActor->IsInCombat() && glm::distance(static_cast<const glm::vec3&>(pFrom->position), static_cast<const glm::vec3&>(pActor->position)) < kRunsFrom && Clock::now() > m_nextTurn)
        {
            m_nextTurn = Clock::now() + 3s;
            pActor->StartCombat(pFrom); // without any courage that means running from them
        }
        Actor* pFoe = cIsHunting || m_looks & NotifyDragonborn::kWrath ? Rival(pActor, pPrey) : nullptr;
        if (!pFoe)
            pFoe = pPrey;
        if (m_hand.IsOn) // not now
            pFoe = nullptr;
        // Guards and townspeople who stand in his way pull him over with their blows, he turns back to whom he came for every few seconds
        if (pFoe && (!pActor->IsInCombat() || (pActor->GetCombatTarget() != pFoe && (m_foe != pFoe->formID || Clock::now() > m_nextTurn))))
        {
            m_foe = pFoe->formID;
            m_nextTurn = Clock::now() + (pFoe == pPrey ? 2s : 6s);
            spdlog::info("The Dragonborn goes for {:X}", pFoe->formID);
            pActor->StartCombat(pFoe);
        }
        if (cIsHunting && pFoe && !pActor->actorState.IsWeaponDrawn() && !(m_looks & NotifyDragonborn::kHealing) && Clock::now() > m_nextDraw)
        {
            m_nextDraw = Clock::now() + 3s;
            pActor->SetWeaponDrawnEx(true);
            spdlog::info("The Dragonborn draws again, he is after {:X}", pFoe->formID);
        }
        if (pFoe && acMessage.Strike)
        {
            CastAt(pActor, m_world.GetModSystem().GetGameId(acMessage.Strike), pFoe);
            if (m_world.GetModSystem().GetGameId(acMessage.Strike) == 0x13F3A) // thrown back already
                m_nextPush = Clock::now() + 7s;
        }
    }

    if (acMessage.Shout)
        CastAt(pActor, m_world.GetModSystem().GetGameId(acMessage.Shout), nullptr);
}

// The giant or whatever else he is fighting already he finishes first, a minute at most, and doesn't turn from one to the other. People are no rivals:
// bandits and their like the server names itself, and for whoever only defends a neighbour he has no great spells.
Actor* DragonbornService::Rival(Actor* apActor, const Actor* apPrey) noexcept
{
    const auto cNow = Clock::now();
    const auto cCounts = [&](Actor* apOther) { return apOther && apOther != apPrey && apOther != apActor && !apOther->IsDead() && !apOther->IsDisabled() && !Is(apOther, kIsAnimal) && !Is(apOther, kIsPerson) && Far(apOther->position, glm::vec3(apActor->position.x, apActor->position.y, apActor->position.z)) < kRival; };
    Actor* pRival = m_rival ? Cast<Actor>(TESForm::GetById(m_rival)) : nullptr;
    if (cCounts(pRival) && cNow < m_rivalUntil)
        return pRival;
    if (std::exchange(m_rival, 0) && cNow >= m_rivalUntil && apPrey) // now it's their turn
        m_rivalUntil = cNow + 60s;
    else if (!apPrey || cNow >= m_rivalUntil)
    {
        Actor* pNow = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
        if (cCounts(pNow))
        {
            m_rival = pNow->formID;
            m_rivalUntil = cNow + 60s;
            return pNow;
        }
    }
    return nullptr;
}

// He belongs to the area this player is in, so their own cell is near enough for the game to find the right one
void DragonbornService::BringIn(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    TESObjectCELL* pCell = PlayerCharacter::Get()->parentCell;
    if (!pCell)
        return;
    const bool cIsNew = apActor->IsDisabled() || !m_isHere;
    const glm::vec3 cAt = static_cast<const glm::vec3&>(acMessage.At), cStands{apActor->position.x, apActor->position.y, apActor->position.z};
    const float cWay = glm::distance(cStands, cAt);
    const bool cIsSamePlace = apActor->parentCell && (apActor->GetWorldSpace() ? apActor->GetWorldSpace() == PlayerCharacter::Get()->GetWorldSpace() && cWay < kGlidesTo : apActor->parentCell == pCell && cWay < kGlidesIndoors);
    if (!cIsNew && acMessage.HasJump && cIsSamePlace && !apActor->IsDead() && apActor->GetNiNode() && !apActor->GetExtension()->IsRemote())
    {
        if (!m_flight.IsOn && !m_rush.IsOn && cWay > 100.f)
        {
            m_rush = {};
            m_rush.IsOn = true;
            m_rush.From = cStands;
            m_rush.To = cAt;
            m_rush.Far = cWay;
            m_rush.High = apActor->GetWorldSpace() ? std::clamp(cWay * 0.25f, 60.f, 500.f) : 0.f;
            m_rush.Speed = kRushes;
            s_carried = apActor->formID;
            spdlog::info("The Dragonborn gets out of there in one leap, {:.0f} far", cWay);
        }
    }
    // In the air this game knows best where he is
    else if (cIsNew || acMessage.HasJump || (!m_flight.IsOn && Far(apActor->position, acMessage.At) > kLost))
    {
        const bool cWasDead = apActor->IsDead();
        if (cWasDead)
            apActor->Respawn();
        apActor->MoveTo(pCell, ToPoint(acMessage.At));
        if (apActor->IsDisabled())
            apActor->Enable();
        spdlog::info("The Dragonborn is here at {:.0f} {:.0f} {:.0f}", acMessage.At.x, acMessage.At.y, acMessage.At.z);
        m_flight = {};
        s_carried = 0;
        m_isStrong = false;
        m_health = 0.f;
        m_isNew = cIsNew || cWasDead;
        m_worn.clear();
        m_spells.clear();
        LayDown(apActor, acMessage);
        m_isHere = true;
    }

    auto* pMarker = Cast<TESObjectREFR>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.Marker)));
    m_markerId = pMarker ? pMarker->formID : 0;
    if (pMarker && (cIsNew || acMessage.HasJump || glm::distance(m_goal, static_cast<const glm::vec3&>(acMessage.Goal)) > kGoalMoved))
    {
        m_goal = m_shows = acMessage.Goal;
        m_road = {};
        m_nextStretch = {};
        pMarker->MoveTo(pCell, ToPoint(m_goal));
        Call<Actor>("Actor", "EvaluatePackage", apActor);
    }
}

// As an ally of the players he helps whoever he walks with. But the game lets no ally raise a hand against them, so for a hunt he leaves.
void DragonbornService::TakeSides(Actor* apActor, bool aIsAlly) const noexcept
{
    auto* pAllies = Cast<TESFaction>(TESForm::GetById(kPlayersAllies));
    if (!pAllies || Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", aIsAlly, apActor, pAllies) == aIsAlly)
        return;
    if (aIsAlly)
        apActor->SetFactionRank(pAllies, 0);
    else
        Call<Actor, TESFaction*>("Actor", "RemoveFromFaction", apActor, pAllies);
    spdlog::info("The Dragonborn is {} the players' allies", aIsAlly ? "back among" : "no longer one of");
}

// What he still has on him from an earlier visit or from the other game, and doesn't wear any more or has worked finer since
void DragonbornService::LayDown(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    // The game dresses him in his robe anew at every load, and the robe he had is brought along too: one of each is enough, the one he wears first
    Inventory inventory = apActor->GetActorInventory();
    const auto cIsWorn = [](const Inventory::Entry& acEntry) { return acEntry.ExtraWorn || acEntry.ExtraWornLeft; };
    std::stable_partition(inventory.Entries.begin(), inventory.Entries.end(), cIsWorn);
    std::set<uint32_t> keeps, wore;
    for (const auto& has : inventory.Entries)
    {
        const uint32_t cId = m_world.GetModSystem().GetGameId(has.BaseId);
        const TESForm* pItem = TESForm::GetById(cId);
        if (!pItem || has.Count < 1 || (pItem->formType != FormType::Weapon && pItem->formType != FormType::Armor))
            continue;
        const int cFine = has.ExtraHealth > 1.f ? static_cast<int>(std::lround((has.ExtraHealth - 1.f) * 10.f)) : 0;
        bool isHis = cId == kRobe || cId == kSandals || (cId >= FormOf(kPlugin, kWhiteRobe) && cId <= FormOf(kPlugin, kWhiteHood));
        if (isHis && cIsWorn(has))
            wore.insert(cId);
        for (size_t i = 0; i < acMessage.Worn.size(); ++i)
            isHis |= acMessage.Worn[i] == has.BaseId && (i < acMessage.Fine.size() ? acMessage.Fine[i] : 0) == cFine;
        const int cSpare = has.Count - (isHis && keeps.insert(cId).second ? 1 : 0);
        if (cSpare < 1)
            continue;
        Inventory::Entry entry{};
        entry.BaseId = has.BaseId;
        entry.Count = -cSpare;
        apActor->AddOrRemoveItem(entry);
    }
    for (const uint32_t cId : wore)
    {
        TESForm* pItem = TESForm::GetById(cId);
        if (!Ask<bool, Actor, TESForm*>("Actor", "IsEquipped", true, apActor, pItem))
            Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pItem, false, true);
    }
}

// The game has its own mind about clothes: what it takes off him that he should wear, he puts on again.
// What comes last in the list lies on top, whatever shares its place with that stays in his bag. A shield makes room for a bow, so nobody looks at that.
void DragonbornService::StayDressed(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    constexpr uint32_t kShieldArm = 1 << 9;
    constexpr int kTries = 5;
    const auto cNow = Clock::now();
    if (cNow < m_nextMirror || apActor->IsDead())
        return;
    m_nextMirror = cNow + 3s;
    uint32_t covered = 0;
    for (size_t i = acMessage.Worn.size(); i-- > 0;)
    {
        const uint32_t cId = m_world.GetModSystem().GetGameId(acMessage.Worn[i]);
        TESForm* pItem = TESForm::GetById(cId);
        if (!pItem || pItem->formType != FormType::Armor)
            continue;
        const uint32_t cPlaces = static_cast<TESObjectARMO*>(pItem)->slotType;
        const bool cIsUnder = cPlaces & covered;
        covered |= cPlaces;
        if (cIsUnder || cPlaces & kShieldArm || apActor->GetItemCountInInventory(pItem) < 1)
            continue;
        if (Ask<bool, Actor, TESForm*>("Actor", "IsEquipped", true, apActor, pItem))
        {
            m_putOn.erase(cId);
            continue;
        }
        if (++m_putOn[cId] > kTries)
            continue;
        Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pItem, false, true);
        spdlog::info("The Dragonborn puts {:X} on again, places {:X}", cId, cPlaces);
    }
}

void DragonbornService::Equip(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    // What he doesn't wear any more: a sword of his seven days, or armor he has made a better one of
    for (auto it = m_worn.begin(); it != m_worn.end();)
    {
        bool isWorn = false; // a piece he has worked finer since then is another piece
        for (size_t i = 0; i < acMessage.Worn.size(); ++i)
            isWorn |= m_world.GetModSystem().GetGameId(acMessage.Worn[i]) == it->first && (i < acMessage.Fine.size() ? acMessage.Fine[i] : 0) == it->second;
        TESForm* pItem = isWorn ? nullptr : TESForm::GetById(it->first);
        if (!pItem)
        {
            ++it;
            continue;
        }
        Inventory::Entry entry{};
        m_world.GetModSystem().GetServerModId(it->first, entry.BaseId);
        entry.Count = -1;
        apActor->AddOrRemoveItem(entry);
        it = m_worn.erase(it);
    }
    for (size_t i = 0; i < acMessage.Worn.size(); ++i)
    {
        const GameId& id = acMessage.Worn[i];
        const uint8_t cFine = i < acMessage.Fine.size() ? acMessage.Fine[i] : 0;
        const uint32_t cId = m_world.GetModSystem().GetGameId(id);
        TESForm* pItem = TESForm::GetById(cId);
        if (!pItem || !m_worn.emplace(cId, cFine).second)
            continue;
        const bool cIsPotion = pItem->formType == FormType::Alchemy; // he drinks it himself when he's badly hurt
        if (apActor->GetItemCountInInventory(pItem) < 1)
        {
            Inventory::Entry entry{};
            entry.BaseId = id;
            entry.Count = cIsPotion ? 2 : 1;
            entry.ExtraHealth = cFine ? 1.f + cFine * 0.1f : 0.f;
            apActor->AddOrRemoveItem(entry);
        }
        if (cIsPotion)
            continue;
        Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pItem, cId == FormOf(kPlugin, kLightBow), true); // the bow only we take out of his hands
    }
    std::set<uint32_t> knows;
    for (const auto& id : acMessage.Spells)
    {
        const uint32_t cId = m_world.GetModSystem().GetGameId(id);
        TESForm* pSpell = TESForm::GetById(cId);
        if (!pSpell)
            continue;
        knows.insert(cId);
        if (m_spells.insert(cId).second)
            Call<Actor, TESForm*, bool>("Actor", "AddSpell", apActor, pSpell, false);
    }
    // With too many the game's own mind only puts one protection after the other on him. Powers, abilities and what mods gave him stay.
    std::vector<MagicItem*> forgets;
    for (uint32_t i = 0; i < apActor->addedSpells.size; ++i)
    {
        auto* pForm = reinterpret_cast<TESForm*>(apActor->addedSpells.Get(i));
        if (pForm && static_cast<uint32_t>(pForm->formType) == kSpellForm && !reinterpret_cast<SpellItem*>(pForm)->unk6C[2] && !knows.count(pForm->formID))
            forgets.push_back(reinterpret_cast<MagicItem*>(pForm));
    }
    for (MagicItem* pSpell : forgets)
    {
        m_spells.erase(pSpell->formID);
        apActor->RemoveSpell(pSpell);
    }
}

// Strong for his seven days, afterwards the man he was
void DragonbornService::MakeStrong(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    const bool cIsStrong = m_looks & (NotifyDragonborn::kWrath | NotifyDragonborn::kWings);
    const float cHealth = std::clamp(acMessage.Might[0], 50.f, 20000.f);
    // The other game's numbers may still arrive after ours
    const bool cIsOff = std::abs(apActor->GetActorPermanentValue(ActorValueInfo::kHealth) - cHealth) >= 1.f && Clock::now() > m_nextWeighed;
    if (cIsStrong != m_isStrong || m_health != cHealth || cIsOff)
    {
        m_nextWeighed = Clock::now() + 20s;
        m_isStrong = cIsStrong;
        m_health = cHealth;
        // Growing he keeps his share, shrinking he keeps what he has: 593 of a leftover 3000 is a man in good health
        const float cHas = apActor->GetActorValue(ActorValueInfo::kHealth);
        const float cPart = std::clamp(apActor->GetActorPermanentValue(ActorValueInfo::kHealth) > cHealth ? cHas / cHealth : HealthOf(apActor), 0.05f, 1.f);
        const auto& base = cIsStrong ? kStrength : kWeakness;
        const float values[] = {cHealth, base[1], base[2]};
        constexpr uint32_t cIds[] = {ActorValueInfo::kHealth, ActorValueInfo::kMagicka, ActorValueInfo::kStamina};
        for (size_t i = 0; i < std::size(cIds); ++i)
        {
            if (std::abs(apActor->GetActorPermanentValue(cIds[i]) - values[i]) < 1.f)
                continue;
            // Whole first: with 2400 of 3000 missing, a maximum of 600 left him with less than nothing, and he fell dead
            if (i == 0 && !apActor->IsDead())
                apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, cIds[i], apActor->GetActorPermanentValue(cIds[i]));
            // What came over from the other game sits on top of his own number, and would stay there: 3000 for a man of 600
            apActor->SetActorValue(cIds[i], values[i]);
            apActor->ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, cIds[i], values[i]);
            apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, cIds[i], values[i] * (i ? 1.f : cPart));
        }
        spdlog::info("The Dragonborn is {}, health {:.0f} of {:.0f}", cIsStrong ? "full of wrath" : "a man like any other", apActor->GetActorValue(ActorValueInfo::kHealth), apActor->GetActorPermanentValue(ActorValueInfo::kHealth));
    }
    // The way he fights belongs to him and to the fight he is in
    if (auto* pStyle = Cast<TESCombatStyle>(TESForm::GetById(FormOf(kPlugin, kStyles[cIsStrong]))))
    {
        if (auto* pBase = Cast<TESNPC>(apActor->baseForm); pBase && pBase->combatStyle != pStyle)
        {
            pBase->combatStyle = pStyle;
            m_pStyleOf = nullptr;
        }
        if (CombatController* pFight = apActor->pCombatController; pFight && pFight != m_pStyleOf)
        {
            pFight->pCombatStyle = pStyle;
            m_pStyleOf = pFight;
        }
    }
    if (std::abs(apActor->GetActorPermanentValue(ActorValueInfo::kWeaponSpeedMult) - kArms[cIsStrong]) >= 0.01f)
        apActor->SetActorValue(ActorValueInfo::kWeaponSpeedMult, kArms[cIsStrong]);
    for (const uint32_t cId : {ActorValueInfo::kStaminaRateMult, ActorValueInfo::kMagickaRateMult})
        if (std::abs(apActor->GetActorPermanentValue(cId) - kBreath[cIsStrong]) >= 0.5f)
            apActor->SetActorValue(cId, kBreath[cIsStrong]);
    // He was a carpenter: his hands do something without a blade, and nobody walks faster
    for (const auto& [cId, cValue] : {std::pair{ActorValueInfo::kSpeedMult, cIsStrong ? kSwiftWithWings : kSwift}, std::pair{ActorValueInfo::kUnarmedDamage, kFists}})
        if (std::abs(apActor->GetActorPermanentValue(cId) - cValue) >= 0.5f)
            apActor->SetActorValue(cId, cValue);
    // On the ground after a flight: back to full in about three minutes. The server asks every two seconds
    const float cAll = apActor->GetActorPermanentValue(ActorValueInfo::kHealth), cNow = apActor->GetActorValue(ActorValueInfo::kHealth);
    if (m_looks & NotifyDragonborn::kHealing && !m_flight.IsOn && !apActor->IsDead() && cNow < cAll)
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::min(cAll, cNow + cAll / 90.f));
}

bool DragonbornService::IsCarried(const Actor* apActor) noexcept
{
    return apActor && s_carried && apActor->formID == s_carried;
}

bool DragonbornService::HoldsSword(const Actor* apActor) noexcept
{
    return apActor && s_holds && apActor->formID == s_holds;
}

bool DragonbornService::IsHim(const Actor* apActor) noexcept
{
    return apActor && apActor->formID == s_bodyId;
}
bool DragonbornService::IsPeace(const Actor* apHitter, const Actor* apVictim) noexcept
{
    const uint32_t cHim = s_bodyId;
    if (!cHim || !apHitter || !apVictim || (apHitter->formID != cHim && apVictim->formID != cHim))
        return false;
    return Is(apHitter->formID == cHim ? apVictim : apHitter, kIsAnimal);
}

float DragonbornService::Weigh(const Actor* apHitter, const Actor* apVictim, float aDamage) noexcept
{
    const uint32_t cHim = s_bodyId;
    if (apVictim && (!apHitter || apHitter == apVictim))
    {
        std::lock_guard _(s_stillLock);
        if (s_sleeping.count(apVictim->formID))
            return std::min(aDamage, 0.f);
    }
    if (!cHim || !apHitter || !apVictim)
        return aDamage;
    if (apHitter->formID == cHim && aDamage > 0.f && Clock::now().time_since_epoch().count() < s_calledBack)
        return 0.f;
    {
        std::lock_guard _(s_stillLock);
        if (s_still.count(apVictim->formID))
            return std::min(aDamage, 0.f);
    }
    if (aDamage > 0.f)
    {
        std::lock_guard _(s_betweenLock);
        const auto cNow = Clock::now();
        if (s_between.Teacher == apHitter->formID && apVictim->formID == cHim && cNow < s_between.Taught)
            return 0.f;
        if (s_between.Against == apHitter->formID && cNow < s_between.Until)
        {
            if (apVictim->formID == s_between.For)
            {
                s_between.Owed = std::max(s_between.Owed, aDamage);
                return 0.f;
            }
            if (apVictim->formID == cHim)
            {
                const bool cIsFirst = !std::exchange(s_between.IsFelt, true);
                return cIsFirst && s_between.How == NotifyStep::kLate ? aDamage : aDamage * kHeFeels;
            }
        }
    }
    const Actor* pMaster = apHitter->formID == cHim ? nullptr : apHitter->GetCommandingActor(); // the atronach he calls does what he wants
    const bool cIsHis = apHitter->formID == cHim || (pMaster && pMaster->formID == cHim);
    if (!cIsHis && apVictim->formID != cHim)
        return aDamage;
    Actor* pVictim = const_cast<Actor*>(apVictim);
    if (cIsHis && !pVictim->GetExtension()->IsPlayer() && pVictim->GetActorValue(ActorValueInfo::kParalysis) > 0.f)
        return std::min(aDamage, 0.f);
    if (cIsHis && !pMaster)
        aDamage *= pVictim->GetExtension()->IsPlayer() ? s_playerBlows : s_hisBlows;
    if (cIsHis && aDamage > 0.f && IsBystander(pVictim)) // half of what's left, the difficulty may double it
    {
        const float cRoom = (pVictim->GetActorValue(ActorValueInfo::kHealth) - pVictim->GetActorPermanentValue(ActorValueInfo::kHealth) * kLeaves) * 0.5f;
        if (aDamage > cRoom && s_spared.exchange(pVictim->formID) != pVictim->formID)
            spdlog::info("The Dragonborn spares {:X}, who only stands in his way", pVictim->formID);
        aDamage = std::clamp(cRoom, 0.f, aDamage);
    }
    if (!cIsHis && Is(apHitter, kIsGiant))
        aDamage *= s_giantBlows;
    else if (!cIsHis && aDamage > 0.f && !const_cast<Actor*>(apHitter)->GetExtension()->IsPlayer())
        aDamage *= s_mobBlows; // many of them are his end
    std::lock_guard _(s_fightLock);
    s_fight.Last = Clock::now();
    if (s_fight.First == Clock::time_point{})
        s_fight.First = s_fight.Last;
    s_fight.With = (cIsHis ? apVictim : apHitter)->formID;
    auto& last = cIsHis ? s_fight.LastGiven : s_fight.LastTaken;
    if (aDamage < 8.f && s_fight.Last - last < 150ms)
        (cIsHis ? s_fight.Burned : s_fight.Burns) += aDamage;
    else
        ++(cIsHis ? s_fight.Given : s_fight.Taken);
    last = s_fight.Last;
    (cIsHis ? s_fight.Gave : s_fight.Took) += aDamage;
    if (!cIsHis)
        s_fight.Hardest = std::max(s_fight.Hardest, aDamage);
    return aDamage;
}

void DragonbornService::OnBlow(const Actor* apHitter, const Actor* apVictim) noexcept
{
    if (!apHitter || !apVictim || apHitter->formID != 0x14 || apVictim->formID == 0x14 || apVictim->IsDead())
        return;
    if (apVictim->formID == s_bodyId)
    {
        std::lock_guard _(s_betweenLock); // that one wasn't meant for him, he took it
        if ((s_between.Against == 0x14 && Clock::now() < s_between.Until) || (s_between.Teacher == 0x14 && Clock::now() < s_between.Taught))
            return;
        s_struckHim = true;
    }
    const bool cWasPeaceful = !apVictim->IsInCombat();
    std::lock_guard _(s_soulLock);
    if (s_blows.size() > 64)
        s_blows.clear();
    auto [it, isNew] = s_blows.try_emplace(apVictim->formID);
    if (isNew)
        it->second.WasPeaceful = cWasPeaceful;
    it->second.Last = Clock::now();
}

void DragonbornService::OnRaised(Actor* apActor) noexcept
{
    constexpr uint32_t kReanimateShader = 0x75272; // ReanimateFXShader
    if (TESForm* pShader = apActor ? TESForm::GetById(kReanimateShader) : nullptr)
        Call("EffectShader", "Play", pShader, static_cast<TESObjectREFR*>(apActor), 8.f);
}

void DragonbornService::OnTheft(const Actor* apVictim) noexcept
{
    std::lock_guard _(s_soulLock);
    if (s_thefts.size() < 20)
        s_thefts.emplace_back(apVictim ? RequestSoul::kPocketed : RequestSoul::kStole, apVictim ? apVictim->formID : 0);
}

static std::string TownOf(const TESFaction* apLaw) noexcept
{
    static constexpr std::pair<uint32_t, const char*> s_towns[] = {{0x267EA, "Whiterun"}, {0x28170, "Falkreath"}, {0x267E3, "Windhelm"}, {0x29DB0, "Solitude"}, {0x2816D, "Morthal"},
                                                                    {0x2816F, "Winterhold"}, {0x2816B, "Riften"}, {0x2816C, "Markarth"}, {0x2816E, "Dawnstar"}};
    for (const auto& [id, cpName] : s_towns)
    {
        if (id == apLaw->formID)
            return cpName;
    }
    if (apLaw->formID == FormOf("Dragonborn.esm", 0x18279))
        return "Raven Rock";
    const char* cpName = apLaw->fullname.value.AsAscii();
    return cpName && *cpName ? cpName : "that place";
}

// What the server can't see by itself: what this player is, whom they strike first, whom they let live
void DragonbornService::TellSoul() noexcept
{
    const auto cNow = Clock::now();
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get(); pPlayer && !RealServePrisonTime)
        RealServePrisonTime = TiltedPhoques::HookVTable(pPlayer, kServePrisonTime, &HookServePrisonTime);
    // Every blow against him, not only the first of a fight: with two players around nobody can guess whose it was
    if (m_bodyId && cNow >= m_nextStruck && m_transport.IsOnline() && s_struckHim.exchange(false))
    {
        m_nextStruck = cNow + 1s;
        RequestSoul request{};
        request.What = RequestSoul::kStruck;
        request.Nature = static_cast<uint8_t>(std::max(0, m_nature));
        request.Who = ServerIdOf(m_bodyId);
        if (request.Who)
            m_transport.Send(request);
    }
    if (cNow < m_nextSoul || !m_transport.IsOnline() || !SharedCharacter::CanCapture())
        return;
    m_nextSoul = cNow + 3s;

    int nature = OwnNature::WhatAmI();
    const Actor* pMe = PlayerCharacter::Get();
    const auto cHas = [pMe](uint32_t aId)
    {
        TESForm* pSpell = aId ? TESForm::GetById(aId) : nullptr;
        return pSpell && Ask<bool, Actor>("Actor", "HasSpell", false, pMe, pSpell);
    };
    if (std::any_of(std::begin(kDiseases), std::end(kDiseases), cHas) || std::any_of(std::begin(kDiseasesOfSolstheim), std::end(kDiseasesOfSolstheim), [&](uint32_t aId) { return cHas(FormOf("Dragonborn.esm", aId)); }))
        nature |= NotifyBlessing::kDisease;
    if (nature != m_nature)
    {
        m_nature = nature;
        RequestSoul request{};
        request.What = RequestSoul::kNature;
        request.Nature = static_cast<uint8_t>(nature);
        m_transport.Send(request);
    }

    if (const uint32_t cLaw = s_servedFor.exchange(0))
    {
        if (const TESFaction* pLaw = Cast<TESFaction>(TESForm::GetById(cLaw)))
        {
            RequestSoul request{};
            request.What = RequestSoul::kServed;
            request.Nature = static_cast<uint8_t>(m_nature);
            request.Told = TownOf(pLaw).c_str();
            m_transport.Send(request);
        }
    }

    std::vector<std::pair<uint8_t, uint32_t>> news;
    {
        std::lock_guard _(s_soulLock);
        news.swap(s_thefts);
        for (auto it = s_blows.begin(); it != s_blows.end();)
        {
            Blow& blow = it->second;
            Actor* pVictim = Cast<Actor>(TESForm::GetById(it->first));
            const bool cIsHere = pVictim && pVictim->GetNiNode();
            if (cIsHere && !pVictim->IsDead())
                blow.Least = std::min(blow.Least, HealthOf(pVictim));
            if (cIsHere && blow.WasPeaceful && !std::exchange(blow.IsTold, true) && Is(pVictim, kIsPerson))
                news.emplace_back(RequestSoul::kStruck, it->first);
            const auto cAgo = cNow - blow.Last;
            if (cIsHere && !pVictim->IsDead() && blow.Least < 0.25f && cAgo > 40s && !pVictim->IsInCombat() && !std::exchange(blow.IsSpared, true) && Is(pVictim, kIsPerson))
                news.emplace_back(RequestSoul::kSpared, it->first);
            if (!cIsHere || pVictim->IsDead() || cAgo > 10min)
                it = s_blows.erase(it);
            else
                ++it;
        }
    }
    std::sort(news.begin(), news.end());
    news.erase(std::unique(news.begin(), news.end()), news.end());
    for (const auto& [what, who] : news)
    {
        RequestSoul request{};
        request.What = what;
        request.Nature = static_cast<uint8_t>(m_nature);
        request.Who = who ? ServerIdOf(who) : 0;
        m_transport.Send(request);
    }
}

void DragonbornService::OnBlessing(const NotifyBlessing& acMessage) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->IsDead())
        return;
    if (acMessage.Weather)
    {
        const auto& party = m_world.GetPartyService();
        TESForm* pWeather = TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.Weather));
        if (pWeather && (!party.IsInParty() || party.IsLeader())) // the others get the leader's
            Call<TESForm, bool, bool>("Weather", "SetActive", pWeather, false, false);
    }
    if (!acMessage.What)
        return;
    if (acMessage.What & NotifyBlessing::kDisease)
    {
        const auto cHeal = [pPlayer](uint32_t aId)
        {
            TESForm* pSpell = aId ? TESForm::GetById(aId) : nullptr;
            if (!pSpell)
                return;
            Ask<bool, Actor>("Actor", "RemoveSpell", false, pPlayer, pSpell);
            Ask<bool, Actor>("Actor", "DispelSpell", false, pPlayer, pSpell);
        };
        for (const uint32_t cId : kDiseases)
            cHeal(cId);
        for (const uint32_t cId : kDiseasesOfSolstheim)
            cHeal(FormOf("Dragonborn.esm", cId));
    }
    OwnNature::Heal(acMessage.What);
    pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, pPlayer->GetActorPermanentValue(ActorValueInfo::kHealth));
    CastAt(pPlayer, kGreatHealing, pPlayer);
    m_nextSoul = {};
    spdlog::info("The Dragonborn heals this player: {}", acMessage.What);
}

// Takes away only what is still that thing: the numbers of references made for a moment are given out again
void DragonbornService::TakeAway(Thing& aThing) noexcept
{
    auto* pRef = aThing.Ref ? Cast<TESObjectREFR>(TESForm::GetById(std::exchange(aThing.Ref, 0))) : nullptr;
    if (!pRef || pRef->IsDeleted() || !pRef->IsTemporary() || !pRef->baseForm || pRef->baseForm->formID != aThing.Base)
        return;
    pRef->Disable();
    pRef->Delete();
}

void DragonbornService::TendThings() noexcept
{
    if (m_things.empty() || Clock::now() < m_nextThings || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextThings = Clock::now() + 1s;
    auto* pPlayer = PlayerCharacter::Get();
    TESWorldSpace* pWorld = pPlayer ? pPlayer->GetWorldSpace() : nullptr;
    const bool cIsOutside = pWorld && pWorld->formID == kSkyrim;
    TESObjectCELL* pRoom = pPlayer && !pWorld ? pPlayer->parentCell : nullptr;
    int came = 0;
    for (auto& thing : m_things)
    {
        const bool cIsHere = thing.Room ? pRoom && pRoom->formID == thing.Room : cIsOutside;
        const float cFar = cIsHere ? glm::distance(thing.At, glm::vec3(pPlayer->position.x, pPlayer->position.y, pPlayer->position.z)) : kThingGone;
        if (cFar >= kThingGone)
            TakeAway(thing);
        if (thing.Ref && thing.Base == kHeapOfStones && cFar < kThingSeen)
            HideUnder(thing.At);
        if (cFar > kThingSeen || thing.Ref)
            continue;
        const auto cCoords = GridCellCoords::CalculateGridCellCoords(thing.At.x, thing.At.y);
        TESObjectCELL* pCell = thing.Room ? pRoom : pWorld->GetCellForMove(cCoords.X, cCoords.Y);
        TESForm* pBase = TESForm::GetById(thing.Base);
        if (!pCell || !pBase)
            continue;
        using ObjectReference = TESObjectREFR;
        PAPYRUS_FUNCTION(TESObjectREFR*, ObjectReference, PlaceAtMe, TESForm*, int32_t, bool, bool);
        TESObjectREFR* pRef = s_pPlaceAtMe(pPlayer, pBase, 1, false, false);
        if (!pRef)
            continue;
        NiPoint3 at;
        at.x = thing.At.x;
        at.y = thing.At.y;
        at.z = thing.At.z;
        pRef->rotation.x = pRef->rotation.y = 0.f;
        pRef->rotation.z = glm::radians(static_cast<float>(thing.Turn));
        pRef->MoveTo(pCell, at);
        if (thing.Base == kHeapOfStones)
            Call<TESObjectREFR, float>("ObjectReference", "SetScale", pRef, kHeapScale);
        thing.Ref = pRef->formID;
        ++came;
    }
    if (came)
        spdlog::info("{} things of the Dragonborn appear outside, of {}", came, m_things.size());
}

void DragonbornService::OnHome(const NotifyHome& acMessage) noexcept
{
    std::vector<Thing> things;
    for (const auto& one : acMessage.Things)
    {
        Thing thing{m_world.GetModSystem().GetGameId(one.Base), {one.At.x, one.At.y, one.At.z}, one.Turn};
        if (one.Room && !(thing.Room = m_world.GetModSystem().GetGameId(one.Room)))
            continue;
        if (!thing.Base)
            continue;
        const auto cOld = std::find_if(m_things.begin(), m_things.end(), [&](const Thing& acOld) { return acOld.Base == thing.Base && acOld.Room == thing.Room && acOld.Ref && glm::distance(acOld.At, thing.At) < 20.f; });
        if (cOld != m_things.end())
            thing.Ref = std::exchange(cOld->Ref, 0);
        things.push_back(thing);
    }
    for (auto& old : m_things)
        TakeAway(old);
    m_things = std::move(things);
    m_home.clear();
    for (const auto* pList : {&acMessage.Hidden, &acMessage.Shown})
        for (const GameId& id : *pList)
            if (const uint32_t cId = m_world.GetModSystem().GetGameId(id))
                m_home[cId] = pList == &acMessage.Shown;
    m_nextHome = {};
    spdlog::info("The Dragonborn's house has {} pieces that come or go", m_home.size());
}

// The marks 5980 to 59DF stand for the weathers 80 (hex) before them, one mark for each of his skies and each strength
uint32_t DragonbornService::SkyOfHisLand() const noexcept
{
    for (const auto& [id, isThere] : m_home)
        if (const uint32_t cOwn = id & 0xFFFFFF; isThere && cOwn >= 0x5980 && cOwn < 0x59E0)
            return id - 0x80;
    return 0;
}

// A piece exists only while its place is loaded, and a save remembers how it was: so it's looked after once a second
void DragonbornService::Furnish() noexcept
{
    if (m_home.empty() || Clock::now() < m_nextHome || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextHome = Clock::now() + 1s;
    int came = 0, went = 0;
    for (const auto& [id, isThere] : m_home)
    {
        const auto* pPiece = Cast<TESObjectREFR>(TESForm::GetById(id));
        if (!pPiece || pPiece->IsDeleted() || pPiece->IsDisabled() != isThere)
            continue;
        if (isThere)
            pPiece->Enable();
        else
            pPiece->Disable();
        ++(isThere ? came : went);
    }
    if (came + went)
        spdlog::info("The Dragonborn's house: {} pieces appear, {} go", came, went);
}

void DragonbornService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    TellSoul();
    Furnish();
    TendThings();
    TendSleepers();
    ShowBolts();
    Actor* pActor = m_bodyId ? Cast<Actor>(TESForm::GetById(m_bodyId)) : nullptr;
    if (!pActor || pActor->IsDisabled() || !pActor->GetNiNode() || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
    {
        BringBack(pActor);
        m_wings = {};
        m_pHaloOn = nullptr;
        m_glory = {};
        m_hands = {};
        m_pHung = nullptr;
        return;
    }
    {
        std::lock_guard _(s_fightLock);
        if (s_fight.Given + s_fight.Taken && Clock::now() - s_fight.Last > 6s)
        {
            if (const float cLong = std::chrono::duration<float>(s_fight.Last - s_fight.First).count(); cLong > 5.f)
                spdlog::info("In that fight of {:.0f} s he struck {} times, {:.0f} a minute, this player {} times, {:.0f} a minute", cLong, s_fight.Swings, s_fight.Swings * 60.f / cLong, s_fight.Mine, s_fight.Mine * 60.f / cLong);
            spdlog::info("The Dragonborn's fight, last with {:X}: {} blows given, {:.0f} in all, {:.0f} of it over time, {} taken, {:.0f} in all, {:.0f} of it over time, the hardest {:.0f}, health {:.0f} of {:.0f}{}", s_fight.With, s_fight.Given, s_fight.Gave, s_fight.Burned, s_fight.Taken, s_fight.Took, s_fight.Burns, s_fight.Hardest,
                         pActor->GetActorValue(ActorValueInfo::kHealth), pActor->GetActorPermanentValue(ActorValueInfo::kHealth), pActor->IsDead() ? ", dead" : "");
            s_fight = {};
        }
    }
    m_shownLast = Clock::now();
    const float cDelta = std::clamp(static_cast<float>(acEvent.Delta), 0.f, 0.1f);
    const bool cIsMine = m_isMover && !pActor->GetExtension()->IsRemote() && !pActor->IsDead();
    if (m_flight.IsOn && !cIsMine)
    {
        m_flight = {};
        s_carried = 0;
    }
    if (cIsMine && !m_flight.IsOn)
    {
        const Actor* pEnemy = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if (pEnemy && Is(pEnemy, kIsAnimal))
            pActor->StopCombat();
        // Nearly dead: up and away at once, the server says in a moment where to
        else if (m_looks & NotifyDragonborn::kWings && m_looks & NotifyDragonborn::kWrath && !(m_looks & (NotifyDragonborn::kHealing | NotifyDragonborn::kStands)) && HealthOf(pActor) < kFlees && pActor->GetWorldSpace())
        {
            const NiPoint3& me = pActor->position;
            glm::vec3 away{std::sin(pActor->rotation.z), std::cos(pActor->rotation.z), 0.f};
            if (pEnemy)
                away = {me.x - pEnemy->position.x, me.y - pEnemy->position.y, 0.f};
            const float cLength = std::max(1.f, glm::length(away));
            spdlog::info("The Dragonborn is badly hurt and flies away");
            TakeOff(pActor, glm::vec3(me.x, me.y, me.z) + away * (12000.f / cLength), me.z + 2600.f, true);
        }
    }
    if (cIsMine && m_looks & NotifyDragonborn::kWings) // whoever has wings doesn't fall to his death
    {
        if (auto* const pBody = pActor->currentProcess ? reinterpret_cast<uint8_t*>(pActor->currentProcess->GetCharController()) : nullptr)
            *reinterpret_cast<float*>(pBody + kFallsFrom) = pActor->position.z;
    }
    if (cIsMine)
    {
        WatchBlows(pActor);
        CallBack(pActor);
    }
    TryIt(pActor, cIsMine);
    Stand(pActor, cIsMine);
    HoldBack(pActor);
    Teach(pActor, cIsMine);
    if (cIsMine)
        OfferHand(pActor);
    HoldHand(pActor, cIsMine);
    HoldLegs(pActor, cIsMine && (m_flight.IsOn || m_wings.Stage == kTouch || m_step.IsOn || Clock::now() < m_standsUntil)); // until he stands
    if (m_raisesAt && Clock::now() >= *m_raisesAt)
    {
        // Something the game does when animals go for him ends the movement before it is to be seen. So he looks whether it runs, and raises them again
        const auto cNow = Clock::now();
        BSFixedString name("bIdlePlaying");
        const bool cAreUp = m_raises > 0 && Ask<bool, Actor>("ObjectReference", "GetAnimationVariableBool", false, pActor, &name);
        m_raisesAt.reset();
        if (cAreUp)
            m_gathers = {"IdleStop", cNow + 1200ms};
        else if (cIsMine && !m_flight.IsOn && m_raises < 3 && IsStanding(pActor) && !pActor->actorState.IsWeaponDrawn())
        {
            if (m_raises++)
                Call<Actor, bool>("Actor", "SetDontMove", pActor, false);
            RaiseHands(pActor);
            m_raisesAt = cNow + 600ms;
            m_standsUntil = cNow + 3s;
        }
        if (cAreUp || !m_raisesAt)
            spdlog::debug("The Dragonborn's hands, raised {} times, flag {}", m_raises, cAreUp);
    }
    if (m_shot.Spell && (!cIsMine || !m_flight.IsOn))
        m_shot = {};
    else if (m_shot.Spell)
        Draws(pActor);
    if (m_gathers.pOut && Clock::now() - m_gathers.Began > kDraws)
        Animate(pActor, std::exchange(m_gathers.pOut, nullptr));
    if (m_flight.IsOn)
    {
        Actor* pBelow = m_below ? Cast<Actor>(TESForm::GetById(m_below)) : nullptr;
        if (pBelow && !m_flight.IsFleeing && !pBelow->IsDead() && pBelow->GetNiNode())
            Circle(pActor, pBelow, cDelta);
        else
            Fly(pActor, cDelta);
    }
    if (cIsMine && !m_flight.IsOn)
        WalkFar(pActor);
    Rush(pActor, cDelta, cIsMine);
    CountSwings(pActor);
    if (cIsMine)
    {
        BreakFree(pActor);
        Strike(pActor);
        KeepGear(pActor);
    }
    else
        m_falls.clear();
    ShowWings(pActor, cDelta);
    ShowHalo(pActor);
    ShowGlory(pActor);
    if (Clock::now() >= m_nextWork)
    {
        m_nextWork = Clock::now() + 250ms;
        // Water carries him. In every game, or in the others he'd swim
        if (pActor->GetActorValue(ActorValueInfo::kWaterWalking) < 1.f)
            pActor->SetActorValue(ActorValueInfo::kWaterWalking, 1.f);
        UseHands(pActor, cIsMine);
        FreeHim(pActor, cIsMine);
        HangShield(pActor);
        Still(pActor);
        Lull(pActor, cIsMine);
        if (cIsMine)
            SpareTheFallen(pActor);
    }
}

// The game finds its way to what's loaded around him, no further. So a far goal is handed to him a stretch at a time (WorldWays.h)
void DragonbornService::WalkFar(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextStretch || !m_markerId)
        return;
    m_nextStretch = cNow + 2s;
    const TESWorldSpace* pWorld = apActor->parentCell ? apActor->parentCell->worldspace : nullptr;
    auto* pMarker = Cast<TESObjectREFR>(TESForm::GetById(m_markerId));
    TESObjectCELL* pCell = PlayerCharacter::Get()->parentCell;
    if (!pMarker || !pCell || !pWorld || pWorld->formID != 0x3C || apActor->IsInCombat() || m_thing || PlayerCharacter::Get()->GetWorldSpace() != pWorld)
        return;
    const NavPath::Point cGoal{m_goal.x, m_goal.y, m_goal.z};
    NavPath::Point aim = cGoal;
    if (!m_road.Aim({apActor->position.x, apActor->position.y, apActor->position.z}, cGoal, aim))
        aim = cGoal; // close by, or no way: the goal itself
    const glm::vec3 cShows{aim.X, aim.Y, aim.Z};
    // Moved when he's nearly at it, or when the way has turned a good bit
    const float cLeft = std::hypot(m_shows.x - apActor->position.x, m_shows.y - apActor->position.y);
    if (glm::distance(cShows, m_shows) < (cLeft < 900.f ? 100.f : 1800.f))
        return;
    m_shows = cShows;
    pMarker->MoveTo(pCell, ToPoint(m_shows));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

// Restrained, out cold, or a state the game doesn't even have: he can't take a step in those, and nothing of his own puts him into one for longer
void DragonbornService::FreeHim(Actor* apActor, bool aIsMine) noexcept
{
    const auto lifeOf = [apActor]() { return (apActor->actorState.flags1 & ActorState::kLifeState) >> 21; };
    const uint32_t cLife = lifeOf();
    if (cLife != m_life)
    {
        spdlog::info("The Dragonborn's life state goes from {} to {}, {}{}, at work {}, flags {:X}", m_life, cLife, aIsMine ? "moved by this game" : "moved by another game", m_isHeld ? ", held" : "", m_task, apActor->actorState.flags1);
        m_life = cLife;
        m_lifeSince = Clock::now();
    }
    if (m_world.ctx().at<NpcTalkService>().IsOnSeat(apActor->formID))
        m_lifeSince = Clock::now(); // sat down because a player asked him to
    // 0 alive, 1 dying, 2 dead, 7 and 8 down and bleeding
    if (!aIsMine || m_isHeld || m_flight.IsOn || cLife <= 2 || cLife == 7 || cLife == 8 || Clock::now() - m_lifeSince < 3s)
        return;
    Call<Actor, bool>("Actor", "SetDontMove", apActor, false);
    Call<Actor, bool>("Actor", "SetRestrained", apActor, true);
    Call<Actor, bool>("Actor", "SetRestrained", apActor, false);
    const uint32_t cAfter = lifeOf();
    if (cAfter != 0)
        apActor->actorState.flags1 &= ~ActorState::kLifeState;
    spdlog::warn("The Dragonborn stood rooted with life state {}, he's free again ({} after the game's own way)", cLife, cAfter);
    m_life = 0;
    m_lifeSince = Clock::now();
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

// Up to the forge, the chopping block or the plant, and to work. The server says how long: it names the next thing after a while.
void DragonbornService::UseHands(Actor* apActor, bool aIsMine) noexcept
{
    const auto cNow = Clock::now();
    if (m_thing && !Cast<TESObjectREFR>(TESForm::GetById(m_thing))) // one of his own things, this game gave it a number
        if (const uint32_t cRef = ThingOf(m_thing, apActor))
            m_thing = cRef;
    auto* pThing = m_thing ? Cast<TESObjectREFR>(TESForm::GetById(m_thing)) : nullptr;
    const bool cCan = pThing && pThing->baseForm && !pThing->IsDisabled() && !pThing->IsDeleted() && !m_flight.IsOn && !(m_looks & NotifyDragonborn::kWrath) && !apActor->IsInCombat() && !apActor->IsDead();
    const float cLeft = cCan ? std::hypot(pThing->position.x - apActor->position.x, pThing->position.y - apActor->position.y) : 0.f;
    if (m_hands.Thing && (!cCan || m_hands.Thing != m_thing || (m_hands.IsBusy && cLeft > kReach + 150.f)))
    {
        LeaveWork(apActor, aIsMine);
        return;
    }
    if (m_isHeld && !m_hands.IsBusy) // from a game before
        LeaveWork(apActor, aIsMine);
    if (!cCan || m_givenUp == m_thing)
        return;

    const bool cSits = apActor->actorState.IsInFurniture();
    const FormType cType = pThing->baseForm->formType;
    const bool cIsSeat = cType == kFurniture, cIsPlant = cType == kTree || cType == kFlora;
    const bool cIsMeal = m_task == NotifyDragonborn::kEat || m_task == NotifyDragonborn::kDrink;
    const glm::vec3 cHere{apActor->position.x, apActor->position.y, apActor->position.z};
    if (!m_hands.Thing)
    {
        m_hands.Thing = m_thing;
        m_hands.Task = m_task;
        m_hands.Stood = cHere;
        m_hands.Began = m_hands.Moved = cNow;
        // His own idea was another bench: up from there first
        if (aIsMine && cSits && (!cIsSeat || cLeft > 200.f))
        {
            Animate(apActor, "IdleChairExitStart");
            m_nextWork = cNow + 3s;
        }
        else if (aIsMine && apActor->actorState.IsWeaponDrawn())
        {
            apActor->SetWeaponDrawn(false);
            m_nextWork = cNow + 2s;
        }
        return;
    }
    if (glm::distance(cHere, m_hands.Stood) > 40.f)
    {
        m_hands.Stood = cHere;
        m_hands.Moved = cNow;
    }
    const auto cStill = cNow - m_hands.Moved;

    if (!aIsMine) // his walk and his seat come from the other game, the rest doesn't
    {
        const bool cShows = cLeft < kReach && (cSits ? cIsMeal && cStill > 3s : cStill > (cIsSeat ? 8s : 1s)) && m_task != NotifyDragonborn::kBed;
        if (cShows && !m_hands.IsPlaying)
        {
            PlayWork(apActor, m_hands.Task);
            m_hands.IsBusy = m_hands.IsPlaying = true;
        }
        else if (m_hands.IsPlaying && cStill < 500ms) // he goes on already
            LeaveWork(apActor, false);
        return;
    }

    const auto turn = [&](float aTo)
    {
        Call<Actor, bool>("Actor", "SetDontMove", apActor, true);
        m_isHeld = true;
        apActor->SetRotation(0.f, 0.f, aTo);
    };
    const float cTowards = std::atan2(pThing->position.x - cHere.x, pThing->position.y - cHere.y);
    if (!m_hands.IsBusy)
    {
        if (cLeft < (cIsSeat ? kReach : 130.f) || (cLeft < kReach && cStill > 3s))
        {
            m_hands.IsBusy = true;
            m_hands.Began = m_hands.Moved = cNow;
            m_hands.Tries = 0;
            if (cIsSeat)
                TakeSeat(apActor, pThing, m_hands.Task);
            else
            {
                turn(cIsPlant || (pThing != apActor && m_hands.Task > NotifyDragonborn::kShelve) ? cTowards : pThing->rotation.z);
                m_hands.IsPlaying = PlayWork(apActor, m_hands.Task);
            }
            spdlog::info("The Dragonborn works, kind {} at {:X}, {:.0f} away, animation {}", m_hands.Task, m_hands.Thing, cLeft, m_hands.IsPlaying);
        }
        else if (cStill > 3s || (!m_hands.Tries && cLeft < kReach))
        {
            m_hands.Moved = cNow;
            if (++m_hands.Tries <= 4)
                PathTo(apActor, pThing);
            else
            {
                spdlog::info("The Dragonborn doesn't get to {:X}, {:.0f} left", m_hands.Thing, cLeft);
                m_givenUp = m_hands.Thing;
                LeaveWork(apActor, true);
            }
        }
        return;
    }
    if (cIsSeat && !cSits && !m_hands.IsPlaying && cStill > 5s) // it didn't take him, and he isn't on his way to it any more
    {
        const bool cIsThere = cLeft < 150.f;
        if (++m_hands.Tries <= 3) // once more, from right in front of it when he's somewhere else
        {
            m_hands.Moved = cNow;
            if (cIsThere || m_hands.Tries == 2)
                TakeSeat(apActor, pThing, m_hands.Task);
            else
                PathTo(apActor, pThing);
        }
        else
        {
            if (cIsThere) // never his moves in the air, far from what they're for
            {
                turn(cTowards);
                m_hands.IsPlaying = PlayWork(apActor, m_hands.Task);
            }
            spdlog::info("The Dragonborn has no seat at {:X}, {:.0f} away, animation {}", m_hands.Thing, cLeft, m_hands.IsPlaying);
            if (!m_hands.IsPlaying)
            {
                m_givenUp = m_hands.Thing;
                LeaveWork(apActor, true);
                return;
            }
        }
    }
    if (cIsMeal && cIsSeat && cSits && !m_hands.IsPlaying && cStill > 3s) // he sits, and begins
    {
        const bool cEats = PlayWork(apActor, m_hands.Task);
        m_hands.IsPlaying = true;
        spdlog::info("The Dragonborn sits at {:X} and has something, kind {}, animation {}", m_hands.Thing, m_hands.Task, cEats);
    }
    if (cIsPlant && !m_hands.HasPicked && cNow - m_hands.Began > 1200ms)
    {
        m_hands.HasPicked = true;
        if (!(pThing->flags & kHarvested))
            pThing->Activate(apActor, 0, nullptr, 0, 1);
    }
}

// Off the bench or out of the move he's in, and on
void DragonbornService::LeaveWork(Actor* apActor, bool aIsMine) noexcept
{
    const bool cSits = apActor->actorState.IsInFurniture();
    if (!apActor->IsDead() && m_hands.IsBusy && (m_hands.IsPlaying || (aIsMine && cSits && !apActor->IsInCombat())))
    {
        const bool cLeaves = cSits && (m_hands.Task == NotifyDragonborn::kBed ? Animate(apActor, "IdleBedExitStart") : Animate(apActor, "IdleChairExitStart"));
        if (!cLeaves && !Animate(apActor, "IdleStop"))
            Animate(apActor, "IdleForceDefaultState");
    }
    if (std::exchange(m_isHeld, false))
        Call<Actor, bool>("Actor", "SetDontMove", apActor, false);
    if (apActor->GetActorValue(kSeatValue) != 0.f)
        apActor->SetActorValue(kSeatValue, 0.f);
    if (aIsMine && m_hands.Thing && !apActor->IsDead() && !m_flight.IsOn)
        Call<Actor>("Actor", "EvaluatePackage", apActor);
    m_hands = {};
    m_nextWork = Clock::now() + 2s;
}

void DragonbornService::TakeOff(Actor* apActor, const glm::vec3& acGoal, float aHeight, bool aIsFleeing) noexcept
{
    const bool cIsNew = !m_flight.IsOn;
    if (!cIsNew && !m_flight.IsFleeing && glm::distance(m_flight.Goal, acGoal) < kGoalMoved)
        return;
    m_flight.Goal = acGoal;
    m_flight.Height = std::max({aHeight, acGoal.z + 300.f, cIsNew ? apActor->position.z + 600.f : 0.f});
    m_flight.IsFleeing = aIsFleeing;
    if (!cIsNew)
        return;
    m_flight.IsOn = m_flight.IsClimbing = true;
    m_flight.Speed = kStart;
    m_flight.Since = Clock::now();
    if (!m_below || aIsFleeing)
    {
        apActor->StopCombat();
        if (aIsFleeing || (!s_prey && !(m_looks & NotifyDragonborn::kArmed))) // on his way to somebody he keeps it in his hand
            apActor->SetWeaponDrawn(false);
    }
    s_carried = apActor->formID;
    spdlog::info("The Dragonborn takes off, to {:.0f} {:.0f} {:.0f}, {:.0f} high", acGoal.x, acGoal.y, acGoal.z, m_flight.Height);
}

// Up, across, and down in one line to where he wants to be
void DragonbornService::Fly(Actor* apActor, float aDelta) noexcept
{
    const NiPoint3& at = apActor->position;
    const glm::vec3 cHere{at.x, at.y, at.z};
    const glm::vec3 cAcross{m_flight.Goal.x - cHere.x, m_flight.Goal.y - cHere.y, 0.f};
    const float cLeft = glm::length(cAcross);
    const float cAbove = cHere.z - m_flight.Goal.z;
    glm::vec3 step{};
    const float cSince = std::chrono::duration<float>(Clock::now() - m_flight.Since).count();
    m_hasFeetOut = false;
    if (cSince < kCrouches)
        return;
    m_flight.Speed = std::min(kFast, m_flight.Speed + kPush * aDelta);
    if (!m_flight.IsFleeing && cAbove > 0.f && cLeft < cAbove * 1.6f + 200.f)
    {
        const glm::vec3 cWay = m_flight.Goal - cHere;
        const float cFar = glm::length(cWay);
        const float cSpeed = std::min(m_flight.Speed, 120.f + cFar * 0.5f);
        m_hasFeetOut = cFar < kFeetOut;
        if (cFar <= std::max(30.f, cSpeed * aDelta))
        {
            apActor->ForcePosition(ToPoint(m_flight.Goal));
            Land(apActor);
            return;
        }
        step = cWay * (cSpeed * aDelta / cFar);
    }
    else
    {
        const float cMissing = m_flight.Height - cHere.z;
        m_flight.IsClimbing = m_flight.IsClimbing && cMissing > 60.f;
        if (cLeft > 1.f)
            step = cAcross * (std::min(cLeft, m_flight.Speed * (m_flight.IsClimbing ? 0.6f : 1.f) * aDelta) / cLeft);
        step.z = std::clamp(cMissing, -kUp * aDelta, kUp * aDelta);
        if (cMissing > 0.f)
            step.z += kSprings * aDelta * std::max(0.f, 1.f - (cSince - kCrouches) / kLeapLasts);
    }
    apActor->ForcePosition(ToPoint(cHere + step));
    if (cLeft > 50.f)
        apActor->SetRotation(0.f, 0.f, std::atan2(cAcross.x, cAcross.y));
}

// Above whoever he hunts, out of reach of every sword, always with his face to them
void DragonbornService::Circle(Actor* apActor, const Actor* apBelow, float aDelta) noexcept
{
    static std::minstd_rand s_dice{std::random_device{}()};
    const auto cBetween = [](float aLeast, float aMost) { return aLeast + (aMost - aLeast) * static_cast<float>(s_dice() % 1000) / 1000.f; };
    const auto cNow = Clock::now();
    const float cSince = std::chrono::duration<float>(cNow - m_flight.Since).count();
    const glm::vec3 cHere{apActor->position.x, apActor->position.y, apActor->position.z};
    const glm::vec3 cFoe{apBelow->position.x, apBelow->position.y, apBelow->position.z};
    m_hasFeetOut = false;
    if (cSince < kCrouches)
    {
        m_heading = {0.f, 0.f, kSprings};
        m_turns = {};
        return;
    }
    const bool cAims = m_shot.Spell != 0;
    if (!cAims && (cNow > m_turns || glm::distance(cHere, cFoe + m_ahead) < 220.f)) // over them or past them, to the other side
    {
        if (s_dice() % 3 == 0)
            m_side = -m_side;
        const float cBearing = std::atan2(cHere.x - cFoe.x, cHere.y - cFoe.y) + m_side * cBetween(1.f, 2.8f), cAway = cBetween(kNear, kFar);
        m_ahead = {cAway * std::sin(cBearing), cAway * std::cos(cBearing), cBetween(kLow, kHigh)};
        m_turns = cNow + 8s;
    }
    const glm::vec3 cWay = cFoe + m_ahead - cHere;
    const float cFar = std::max(1.f, glm::length(cWay));
    m_heading += (cWay * ((cAims ? kAiming : kFast) / cFar) - m_heading) * std::min(1.f, aDelta * (cAims ? 3.5f : 1.5f));
    if (cHere.z < cFoe.z + kLowest)
        m_heading.z = std::max(m_heading.z, kUp);
    apActor->ForcePosition(ToPoint(cHere + m_heading * aDelta));
    // Where he flies to, and at them while he takes aim. Never at once
    const glm::vec3 cLook = cAims || std::hypot(m_heading.x, m_heading.y) < 60.f ? cFoe - cHere : m_heading;
    const float cTurn = std::remainder(std::atan2(cLook.x, cLook.y) - apActor->rotation.z, 6.28318f);
    apActor->SetRotation(cAims ? std::atan2(cHere.z - cFoe.z, std::max(1.f, std::hypot(cLook.x, cLook.y))) : 0.f, 0.f, apActor->rotation.z + cTurn * std::min(1.f, aDelta * (cAims ? 9.f : 4.f)));
}

// He would run on the spot up there, the game's own mind wants to get to whoever he fights
void DragonbornService::HoldLegs(Actor* apActor, bool aHold) noexcept
{
    if (std::exchange(m_hasStillLegs, aHold) != aHold && !m_isHeld)
        Call<Actor, bool>("Actor", "SetDontMove", apActor, aHold);
}

// In the fight up there too, with what he has in his hands
void DragonbornService::Aim(Actor* apActor, Actor* apBelow) noexcept
{
    if (!apActor->IsInCombat() || apActor->GetCombatTarget() != apBelow)
        apActor->StartCombat(apBelow);
    if (!apActor->actorState.IsWeaponDrawn() && Clock::now() > m_nextDraw)
    {
        m_nextDraw = Clock::now() + 3s;
        apActor->SetWeaponDrawnEx(true);
    }
    HoldBow(apActor);
}

// The game's own mind would rather have a spell in each hand up there
void DragonbornService::HoldBow(Actor* apActor) noexcept
{
    if (Clock::now() < m_nextBow || m_shot.Spell || m_gathers.pOut)
        return;
    m_nextBow = Clock::now() + 1500ms;
    TESForm* pBow = TESForm::GetById(FormOf(kPlugin, kLightBow));
    if (!pBow || !m_worn.count(pBow->formID) || apActor->GetItemCountInInventory(pBow) < 1)
        return;
    for (const int32_t cHand : {0, 1})
    {
        if (Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, apActor, cHand) == kBow)
            return;
    }
    Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pBow, true, true);
    spdlog::info("The Dragonborn has his bow back in his hands");
}

// With the bow in his hand he draws it first. Everything else is out of his hand at once
void DragonbornService::Throw(Actor* apActor, Actor* apBelow, uint32_t aSpell) noexcept
{
    if (m_shot.Spell) // the one before is still on the string
        LetGo(apActor);
    const bool cHasBow = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, apActor, 1) == kBow || Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, apActor, 0) == kBow;
    const uint32_t cArm = apActor->actorState.GetAttackState();
    m_shot = {aSpell, apBelow->formID, Clock::now(), IsArrow(aSpell) && cHasBow, false, cArm};
    if (!m_shot.IsBow)
        Gather(apActor, aSpell);
    else if (auto* pDraw = !cArm && apActor->actorState.IsWeaponFullyDrawn() ? Cast<BGSAction>(TESForm::GetById(kRightBlow)) : nullptr) // his own game has often begun already
    {
        TESActionData draw(2, apActor, pDraw, nullptr);
        Perform(&draw);
    }
}

// In every game: a shout is a shout, and what is made of light and ice he gathers with both arms raised
void DragonbornService::Gather(Actor* apActor, uint32_t aSpell) noexcept
{
    static constexpr uint32_t s_shouts[] = {0x13F3A, 0x9CAF0, 0x1862B, 0x8BB29, kKynesPeace};
    const bool cIsShout = std::find(std::begin(s_shouts), std::end(s_shouts), aSpell) != std::end(s_shouts);
    if (m_gathers.pOut) // one after the other
        Animate(apActor, m_gathers.pOut);
    m_gathers = {};
    const uint32_t cArm = apActor->actorState.GetAttackState();
    if (cArm) // an arrow still on the string, his arms are needed for this
        Animate(apActor, "attackStop");
    static constexpr const char* s_ways[][2] = {{"shoutStart", "shoutStop"}, {"RitualSpellStart", "RitualSpellOut"}};
    const char* pWay = nullptr;
    for (const auto* pMove : {s_ways[cIsShout ? 0 : 1], s_ways[cIsShout ? 1 : 0]}) // his body doesn't take every one of them at any time
    {
        if (!Animate(apActor, pMove[0]))
            continue;
        pWay = pMove[0];
        m_gathers = {pMove[1], Clock::now()};
        break;
    }
    if (!pWay && !apActor->GetExtension()->IsRemote())
    {
        auto* pVoice = Cast<BGSAction>(TESForm::GetById(kVoice));
        TESActionData voice(2, apActor, pVoice, nullptr);
        if (pVoice && Perform(&voice))
        {
            pWay = "the voice";
            m_gathers = {"shoutStop", Clock::now()};
        }
    }
    spdlog::info("The Dragonborn gathers {:X} in the air, {}, by {}, arm {}", aSpell, cIsShout ? "a shout" : "light and ice", pWay ? pWay : "nothing to be seen", cArm);
}

// Between two frames, in the game that moves him: when what he aims with leaves his hands
void DragonbornService::Draws(Actor* apActor) noexcept
{
    const auto cSince = Clock::now() - m_shot.Began;
    if (!m_shot.IsBow)
    {
        if (cSince > kDraws)
            LetGo(apActor);
        return;
    }
    const uint32_t cArm = apActor->actorState.GetAttackState();
    const uint32_t cWas = std::exchange(m_shot.Arm, cArm);
    if ((cArm >= kStringGone && cArm < kStringGone + 4) || cSince > 2200ms || (cWas == kStringDrawn && !cArm))
    {
        spdlog::info("The Dragonborn lets an arrow go from the air after {} ms, arm {} from {}, {}", std::chrono::duration_cast<std::chrono::milliseconds>(cSince).count(), cArm, cWas, m_shot.IsReleased ? "by us" : "by himself");
        return LetGo(apActor);
    }
    if (cArm == kStringDrawn && cSince > kDraws && !m_shot.IsReleased)
    {
        m_shot.IsReleased = true;
        TESActionData release(2, apActor, Cast<BGSAction>(TESForm::GetById(kReleases)), nullptr);
        Perform(&release);
    }
}

void DragonbornService::LetGo(Actor* apActor) noexcept
{
    const auto cShot = std::exchange(m_shot, {});
    Actor* pFoe = Cast<Actor>(TESForm::GetById(cShot.Foe));
    if (pFoe && !pFoe->IsDead() && pFoe->GetNiNode())
        CastAt(apActor, cShot.Spell, pFoe, MagicSystem::CastingSource::LEFT_HAND);
}

// The way the game's own scripts let a bow go off. He looks down at them for the moment it takes
void DragonbornService::Shoot(Actor* apActor, const Actor* apBelow) noexcept
{
    const TESForm* pBow = TESForm::GetById(FormOf(kPlugin, kLightBow));
    TESForm* pArrow = TESForm::GetById(FormOf(kPlugin, kLightArrow));
    if (!pBow || !pArrow)
        return;
    const float cX = apBelow->position.x - apActor->position.x, cY = apBelow->position.y - apActor->position.y, cDown = apActor->position.z - apBelow->position.z;
    const float cYaw = std::atan2(cX, cY);
    apActor->SetRotation(std::atan2(cDown, std::max(1.f, std::hypot(cX, cY))), 0.f, cYaw);
    Call<TESForm, TESObjectREFR*, TESForm*>("Weapon", "Fire", pBow, apActor, pArrow);
    apActor->SetRotation(0.f, 0.f, cYaw);
}

// A quick step towards whoever he fights, or with wings a leap over whatever is between them, but never through a wall
void DragonbornService::Rush(Actor* apActor, float aDelta, bool aIsMine) noexcept
{
    const auto cNow = Clock::now();
    const glm::vec3 cHere{apActor->position.x, apActor->position.y, apActor->position.z};
    if (m_rush.IsOn)
    {
        m_rush.Done += m_rush.Speed * aDelta;
        const float cPart = std::min(1.f, m_rush.Done / m_rush.Far);
        const bool cIsOver = cPart >= 1.f || !aIsMine || m_flight.IsOn;
        if (aIsMine && !m_flight.IsOn)
        {
            glm::vec3 at = glm::mix(m_rush.From, m_rush.To, m_rush.IsStep ? cPart : cPart * cPart * (3.f - 2.f * cPart)); // out of a run he doesn't slow down first
            at.z += m_rush.High * std::sin(cPart * 3.14159f);
            apActor->ForcePosition(ToPoint(at));
        }
        if (cIsOver)
        {
            m_rush = {};
            if (!m_flight.IsOn)
                s_carried = 0;
        }
        return;
    }
    // Whoever is out of his sight he drops after a moment, and the server's next word sends him at them again
    Actor* pFoe = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (!pFoe && m_isHunting && m_foe)
        pFoe = Cast<Actor>(TESForm::GetById(m_foe));
    if (glm::distance(cHere, m_stoodAt) > 60.f || !pFoe)
    {
        m_stoodAt = cHere;
        m_stoodSince = cNow;
    }
    if (!aIsMine || m_flight.IsOn || m_step.IsOn || m_hand.IsOn || cNow < m_nextRush || !pFoe || m_looks & NotifyDragonborn::kHealing || apActor->actorState.IsInFurniture())
        return;
    m_nextRush = cNow + 300ms;
    if (pFoe->IsDead() || pFoe->IsDisabled() || !pFoe->GetNiNode() || Is(pFoe, kIsAnimal))
        return;
    const glm::vec3 cWay{pFoe->position.x - cHere.x, pFoe->position.y - cHere.y, pFoe->position.z - cHere.z};
    const float cFar = std::hypot(cWay.x, cWay.y);
    const bool cSeesThem = Ask<bool, Actor, TESObjectREFR*>("Actor", "HasLOS", false, apActor, pFoe);
    const bool cIsUp = Ask<int32_t, Actor>("Actor", "GetFlyingState", 0, pFoe) != 0; // the leap would end in the air
    const bool cLeaps = !cIsUp && m_looks & NotifyDragonborn::kWings && apActor->GetWorldSpace() && cNow - m_stoodSince > kStuck && glm::length(cWay) > 300.f && glm::length(cWay) < kLeapTo;
    if (!cLeaps && (!apActor->IsInCombat() || cFar < kRushFrom || cFar > kRushTo || std::abs(cWay.z) > 60.f + cFar * 0.35f || !cSeesThem))
        return;
    m_nextRush = cNow + (m_looks & NotifyDragonborn::kWrath ? kRushAgainInWrath : kRushAgain);
    m_rush.IsOn = true;
    m_rush.From = cHere;
    m_rush.IsStep = !cLeaps;
    m_rush.Far = cLeaps ? std::max(1.f, cFar - kRushStops) : std::min(kStep, cFar - kStepStops);
    const float cShare = m_rush.Far / std::max(1.f, cFar);
    m_rush.To = cHere + glm::vec3{cWay.x * cShare, cWay.y * cShare, cLeaps ? cWay.z + 12.f : cWay.z * cShare + 4.f};
    m_rush.High = cLeaps ? std::clamp(cFar * 0.3f, 260.f, 900.f) : 0.f;
    m_rush.Speed = cLeaps ? kLeaps : kSteps;
    if (cLeaps)
        m_rush.Far = std::max(m_rush.Far, 700.f); // straight up and down takes its time too
    m_stoodSince = cNow;
    s_carried = apActor->formID;
    apActor->SetRotation(0.f, 0.f, std::atan2(cWay.x, cWay.y));
    if (cLeaps)
        CastAt(apActor, kWhirlwinds[cFar < 1000.f ? 0 : cFar < 1800.f ? 1 : 2], nullptr);
    spdlog::info("The Dragonborn {} {:X}, {:.0f} away, {:.0f} far", cLeaps ? "flies over what is between him and" : "steps up to", pFoe->formID, cFar, m_rush.Far);
}

void DragonbornService::Land(Actor* apActor) noexcept
{
    spdlog::info("The Dragonborn has landed at {:.0f} {:.0f} {:.0f}", apActor->position.x, apActor->position.y, apActor->position.z);
    m_flight = {};
    s_carried = 0;
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

// Every game shows them by itself, on whoever it has as his body: nothing about it goes over the net but that he has them
void DragonbornService::ShowWings(Actor* apActor, float aDelta) noexcept
{
    const void* pBody = apActor->GetNiNode();
    if (m_wings.pBody != pBody)
        m_wings = {pBody, -1, 0.f, apActor->position.z};
    const bool cIsMine = m_isMover && !apActor->GetExtension()->IsRemote();
    // In the other games he is still coming down when the server says that he has arrived
    const bool cSinks = !cIsMine && m_wings.InAir > 0.f && m_wings.Climbs < -25.f && !m_isMover;
    const bool cFlies = !apActor->IsDead() && (m_flight.IsOn || (!m_isMover && m_doing == NotifyDragonborn::kFly) || cSinks);
    m_wings.Measured += aDelta;
    if (m_wings.Measured >= 0.25f)
    {
        m_wings.Climbs = (apActor->position.z - m_wings.LastZ) / m_wings.Measured;
        m_wings.LastZ = apActor->position.z;
        m_wings.Measured = 0.f;
    }
    // Hangs in the air, from Dragonborn.esm. Not while he shoots from up there, his arms have work to do then
    m_wings.InStage += aDelta;
    const auto cEnter = [this](uint8_t aStage) { m_wings.Stage = aStage; m_wings.InStage = 0.f; };
    if (apActor->IsDead())
        cEnter(kGround);
    else if (cFlies && (m_wings.Stage == kGround || m_wings.Stage == kTouch))
    {
        cEnter(kLeap);
        const bool cDid = Animate(apActor, "JumpStandingStart");
        spdlog::info("The Dragonborn leaps up, {}", cDid ? "his body too" : "his body doesn't");
    }
    else if (m_wings.Stage == kLeap && m_wings.InStage > kCrouches + kLeapLasts)
    {
        cEnter(kAloft);
        Animate(apActor, "JumpLandEnd");
        Animate(apActor, "IdleForceDefaultState");
        m_wings.IsFloating = false;
    }
    else if (m_wings.Stage == kAloft && cFlies && (cIsMine ? m_hasFeetOut : m_doing != NotifyDragonborn::kFly))
    {
        cEnter(kDrop);
        if (std::exchange(m_wings.IsFloating, false))
            Animate(apActor, "IdleForceDefaultState");
        Animate(apActor, "JumpFall");
    }
    else if (!cFlies && m_wings.Stage != kGround && m_wings.Stage != kTouch)
    {
        if (m_wings.Stage != kDrop)
        {
            Animate(apActor, "IdleForceDefaultState");
            Animate(apActor, "JumpFall");
        }
        cEnter(kTouch);
        m_wings.IsFloating = false;
        const bool cDid = Animate(apActor, "JumpLand"), cIsHard = m_looks & NotifyDragonborn::kWrath && !(m_looks & NotifyDragonborn::kHealing);
        if (TESForm* pDust = TESForm::GetById(cIsHard ? kHardDust : kDust))
            Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, apActor, pDust, 1, false, false);
        spdlog::info("The Dragonborn touches down{}, {}", cIsHard ? " hard" : "", cDid ? "his body too" : "his body doesn't");
    }
    else if (m_wings.Stage == kTouch && m_wings.InStage > kTouches)
        cEnter(kGround);
    const bool cFloats = m_wings.Stage == kAloft && cFlies && !m_isAbove;
    if (m_wings.Stage == kAloft && std::exchange(m_wings.IsFloating, cFloats) != cFloats)
        Animate(apActor, cFloats ? "IdleTelvanniTowerFloatUp" : "IdleForceDefaultState");
    m_wings.InAir = cFlies ? m_wings.InAir + aDelta : 0.f;

    int look = -1;
    if (m_looks & NotifyDragonborn::kWings)
    {
        look = !cFlies ? kRest : m_wings.InAir < kOpens ? kOpen : kBeat;
        // Down on spread wings, and now and then on the way
        if (look == kBeat && (m_wings.Climbs < -45.f || (std::abs(m_wings.Climbs) < 20.f && std::fmod(m_wings.InAir, 7.f) > 4.5f)))
            look = kGlide;
    }
    ShowAs(apActor, look);
}

void DragonbornService::ShowAs(Actor* apActor, int aLook) noexcept
{
    if (aLook == m_wings.Look)
        return;
    const auto cEffect = [](int a) { return a < 0 ? nullptr : TESForm::GetById(FormOf(kPlugin, kFirstWings + a)); };
    if (TESForm* pNew = cEffect(aLook))
        ModEffectService::PlayHere(pNew, apActor, true);
    if (TESForm* pOld = cEffect(m_wings.Look))
        ModEffectService::PlayHere(pOld, apActor, false);
    if ((aLook < 0) != (m_wings.Look < 0))
        spdlog::info("The Dragonborn's wings are {}", aLook < 0 ? "gone" : "there");
    m_wings.Look = aLook;
}

// It goes out when he dies
void DragonbornService::ShowHalo(Actor* apActor) noexcept
{
    const void* pBody = apActor->GetNiNode();
    const bool cHas = m_looks & NotifyDragonborn::kHalo && !apActor->IsDead();
    if (cHas == (m_pHaloOn == pBody))
        return;
    if (TESForm* pEffect = TESForm::GetById(FormOf(kPlugin, kHaloShown)); pEffect && (cHas || m_pHaloOn))
    {
        ModEffectService::PlayHere(pEffect, apActor, cHas);
        spdlog::info("The Dragonborn's halo {}", cHas ? "shines" : "is out");
    }
    m_pHaloOn = cHas ? pBody : nullptr;
}

// Seen from far away for his seven days, and it leaves him step by step. A game saved in the middle of them still has the light on him
void DragonbornService::ShowGlory(Actor* apActor) noexcept
{
    const void* pBody = apActor->GetNiNode();
    const int cStage = apActor->IsDead() ? kNoGlory : m_looks & (NotifyDragonborn::kWrath | NotifyDragonborn::kWings) ? m_looks & NotifyDragonborn::kMild ? kMildGlory : kFullGlory : m_looks & NotifyDragonborn::kGlimmer ? kLastGlory : kNoGlory;
    if (m_glory.pBody == pBody && m_glory.Stage == cStage)
        return;
    const auto cPlay = [apActor](int aStage, bool aIsOn)
    {
        if (TESForm* pEffect = kGloryShown[aStage] ? TESForm::GetById(FormOf(kPlugin, kGloryShown[aStage])) : nullptr)
            ModEffectService::PlayHere(pEffect, apActor, aIsOn);
    };
    cPlay(cStage, true);
    if (m_glory.pBody == pBody)
        cPlay(m_glory.Stage, false);
    if (cStage != kNoGlory || m_glory.pBody == pBody)
        spdlog::info("The Dragonborn's white light {}", cStage == kFullGlory ? "shines" : cStage == kMildGlory ? "shines, his eyes are his own" : cStage == kLastGlory ? "is going, a little is left" : "is out");
    for (const auto& [cId, cHas] : {std::pair{kShining, cStage == kFullGlory || cStage == kMildGlory}, std::pair{kGlimmering, cStage == kLastGlory}})
    {
        TESForm* pLight = TESForm::GetById(FormOf(kPlugin, cId));
        if (!pLight || Ask<bool, Actor, TESForm*>("Actor", "HasSpell", !cHas, apActor, pLight) == cHas)
            continue;
        if (cHas)
            Call<Actor, TESForm*, bool>("Actor", "AddSpell", apActor, pLight, false);
        else
            Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, apActor, pLight);
    }
    m_glory = {pBody, cStage};
}

// How a model sits on the one it hangs on, from CommonLibSSE-NG
struct Seat
{
    float Turned[3][3];
    float At[3];
    float Scale;
};
constexpr size_t kSeat = 0x48; // in every node
constexpr Seat kOnArm{{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}, {0.f, 0.f, 0.f}, 1.f};
constexpr Seat kOnBack{{{-1.f, 0.f, 0.f}, {0.f, -0.134f, 0.991f}, {0.f, 0.991f, 0.134f}}, {0.f, -8.9f, 5.6f}, 1.f}; // its front looks behind him

void Rehang(NiAVObject* apModel, NiNode* apFrom, NiNode* apTo, const Seat& acSeat) noexcept
{
    using TAttach = void(NiNode*, NiAVObject*, bool);
    using TDetach = void(NiNode*, NiAVObject*);
    InterlockedIncrement(&apModel->refCount); // between the two nobody else may hold it
    (*reinterpret_cast<TDetach***>(apFrom))[0x38](apFrom, apModel);
    *reinterpret_cast<Seat*>(reinterpret_cast<uint8_t*>(apModel) + kSeat) = acSeat;
    if (apTo)
        (*reinterpret_cast<TAttach***>(apTo))[0x35](apTo, apModel, true);
    InterlockedDecrement(&apModel->refCount);
}

// The game leaves a shield on the arm when the weapon goes back in its sheath, his goes on his back
void DragonbornService::HangShield(Actor* apActor) noexcept
{
    static BSFixedString s_arm("SHIELD"), s_spine("NPC Spine2 [Spn2]");
    auto* pBody = apActor->GetNiNode();
    auto* pArm = static_cast<NiNode*>(pBody->GetByName(s_arm));
    auto* pBack = static_cast<NiNode*>(pBody->GetByName(s_spine));
    if (!pArm || !pBack)
        return;
    // Only pointers are compared: a model that the game has thrown away isn't among them any more
    const auto cHangsOn = [](const NiNode* apNode, const void* apModel) -> NiAVObject*
    {
        for (uint16_t i = 0; i < apNode->children.length; ++i)
            if (NiAVObject* pChild = apNode->children.data[i]; pChild && (!apModel || pChild == apModel))
                return pChild;
        return nullptr;
    };
    NiAVObject* pHung = m_pHung ? cHangsOn(pBack, m_pHung) : nullptr;
    const bool cIsAway = apActor->actorState.GetWeaponState() == 0 && !apActor->IsDead();
    if (!pHung && !cIsAway)
        return;
    const bool cHas = Ask<TESForm*, Actor>("Actor", "GetEquippedShield", nullptr, apActor) != nullptr;
    if (pHung && (!cIsAway || !cHas))
    {
        Rehang(pHung, pBack, cHas && !cHangsOn(pArm, nullptr) ? pArm : nullptr, kOnArm);
        m_pHung = nullptr;
    }
    else if (NiAVObject* pShield = !pHung && cHas ? cHangsOn(pArm, nullptr) : nullptr)
    {
        if (!m_pHung)
            spdlog::info("The Dragonborn's shield goes on his back");
        Rehang(pShield, pArm, pBack, kOnBack);
        m_pHung = pShield;
    }
}

// Whoever goes down on their knees has given up: he leaves them be and lays a calm on them, so that whoever is with him doesn't have to fight them either.
// Once in a while only. Who gets up and goes for him again has had their chance.
void DragonbornService::SpareTheFallen(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    for (auto it = m_mercy.begin(); it != m_mercy.end();)
    {
        Actor* pOther = Cast<Actor>(TESForm::GetById(it->first));
        if (cNow > it->second.Until && std::exchange(it->second.IsCalmed, false) && pOther && !pOther->IsDead())
            pOther->SetActorValue(ActorValueInfo::kAggression, it->second.Aggression);
        it = cNow > it->second.Until + kNoSecondMercy ? m_mercy.erase(it) : std::next(it);
    }
    Actor* pEnemy = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (!pEnemy || pEnemy->IsDead() || pEnemy->GetExtension()->IsPlayer() || !Is(pEnemy, kIsPerson))
        return;
    const auto it = m_mercy.find(pEnemy->formID);
    if (it != m_mercy.end())
    {
        if (cNow < it->second.Until && !(pEnemy->IsInCombat() && !pEnemy->actorState.IsBleedingOut() && pEnemy->GetCombatTarget() == apActor))
            apActor->StopCombat();
        return;
    }
    if (!pEnemy->actorState.IsBleedingOut())
        return;
    auto& mercy = m_mercy[pEnemy->formID];
    mercy.Until = cNow + kMercyLasts;
    spdlog::info("The Dragonborn has mercy on {:X}, who gave up", pEnemy->formID);
    const auto cName = [](TESForm* apForm)
    {
        const auto* pName = Cast<TESFullName>(apForm);
        return std::string(pName && pName->value.AsAscii() ? pName->value.AsAscii() : "");
    };
    RequestSoul request{};
    request.What = RequestSoul::kYielded;
    request.Nature = static_cast<uint8_t>(m_nature);
    request.Who = ServerIdOf(pEnemy->formID);
    const auto* pNpc = Cast<TESNPC>(pEnemy->baseForm);
    request.Told = (cName(pEnemy->race) + "\t" + (pNpc && pNpc->actorData.actorBaseFlags & 1 ? "female" : "male") + "\t" + cName(pEnemy->baseForm)).c_str();
    if (request.Who)
        m_transport.Send(request);
    apActor->StopCombat();
    CastAt(apActor, kCalm, pEnemy);
    if (!pEnemy->GetExtension()->IsRemote())
    {
        mercy.Aggression = pEnemy->GetActorPermanentValue(ActorValueInfo::kAggression);
        mercy.IsCalmed = true;
        pEnemy->SetActorValue(ActorValueInfo::kAggression, 0.f);
        pEnemy->StopCombat();
    }
}

// Another game runs him and he should be near, but this one has no body to show: put to where the server has him, that makes the game build it anew
void DragonbornService::BringBack(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    TESObjectCELL* pCell = PlayerCharacter::Get() ? PlayerCharacter::Get()->parentCell : nullptr;
    if (!apActor || m_isMover || m_doing == NotifyDragonborn::kAway || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp() || !pCell)
    {
        m_shownLast = cNow;
        return;
    }
    if (cNow - m_shownLast < 15s)
        return;
    m_shownLast = cNow; // the next try as long after
    const auto view = m_world.view<RemoteComponent, InterpolationComponent>();
    for (const auto entity : view)
    {
        if (view.get<RemoteComponent>(entity).CachedRefId != apActor->formID)
            continue;
        const auto& at = view.get<InterpolationComponent>(entity).Position;
        spdlog::warn("The Dragonborn should be near and isn't to be seen, {}, brought to {:.0f} {:.0f} {:.0f}", apActor->IsDisabled() ? "switched off" : "without a body", at.x, at.y, at.z);
        apActor->MoveTo(pCell, at);
        apActor->Enable();
        return;
    }
}

// A player strikes as soon as the last blow is over, the game's own mind walks around first. So whoever stands within reach gets the next one from here
void DragonbornService::BreakFree(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    const float cHealth = HealthOf(apActor);
    if (m_falls.empty() || cNow - m_falls.back().first >= 200ms)
        m_falls.emplace_back(cNow, cHealth);
    while (cNow - m_falls.front().first > kLooksBack)
        m_falls.pop_front();
    const float cLost = m_falls.empty() ? 0.f : m_falls.front().second - cHealth;
    if (cLost < kFalling || cHealth <= 0.f)
        return;
    // Who it was: one of the last blows that hit him, or whoever he fights
    uint32_t hitter = 0;
    {
        std::lock_guard _(s_fightLock);
        if (cNow - s_fight.LastTaken < kLooksBack)
            hitter = s_fight.With;
    }
    const auto cNear = [apActor](Actor* apOther) { return apOther && apOther != apActor && !apOther->IsDead() && !apOther->IsDisabled() && apOther->GetNiNode() && std::hypot(apOther->position.x - apActor->position.x, apOther->position.y - apActor->position.y, apOther->position.z - apActor->position.z) < kPushes; };
    Actor* pFoe = hitter ? Cast<Actor>(TESForm::GetById(hitter)) : nullptr;
    if (!cNear(pFoe))
        pFoe = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (cNow >= m_nextPush && !m_flight.IsOn && !m_rush.IsOn && cNear(pFoe) && !Is(pFoe, kIsAnimal) && !apActor->actorState.IsKnockedDown() && !apActor->actorState.IsBleedingOut())
    {
        m_nextPush = cNow + (m_isStrong ? kPushAgain : kPushAgainAsMan);
        apActor->SetRotation(0.f, 0.f, std::atan2(pFoe->position.x - apActor->position.x, pFoe->position.y - apActor->position.y));
        CastAt(apActor, FormOf("Skyrim.esm", kForce), pFoe);
        spdlog::info("The Dragonborn lost {:.0f} of a hundred in a moment and throws {:X} back", cLost * 100.f, pFoe->formID);
    }
    const float cSeconds = std::max(0.5f, std::chrono::duration<float>(cNow - m_falls.front().first).count());
    if (cNow < m_nextCall || (cHealth >= kThin && cHealth / (cLost / cSeconds) >= kLasts))
        return;
    m_nextCall = cNow + kCallsAgain;
    RequestSoul request{};
    request.What = RequestSoul::kCornered;
    request.Nature = static_cast<uint8_t>(std::max(0, m_nature));
    request.Who = ServerIdOf(apActor->formID);
    if (!request.Who)
        return;
    m_transport.Send(request);
    spdlog::info("The Dragonborn is cornered, health {:.0f} of a hundred, {:.0f} less within {:.1f} s", cHealth * 100.f, cLost * 100.f, cSeconds);
}

void DragonbornService::Strike(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    Actor* pFoe = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (!pFoe || cNow < m_numb || m_flight.IsOn || m_rush.IsOn || m_step.IsOn || m_hand.IsOn || m_looks & NotifyDragonborn::kHealing || pFoe->IsDead() || pFoe->IsDisabled() || !pFoe->GetNiNode())
        return;
    const uint32_t cAttack = apActor->actorState.GetAttackState();
    if (cAttack) // the pause begins when this one is over
    {
        static std::minstd_rand s_dice{std::random_device{}()};
        m_nextStrike = cNow + std::chrono::milliseconds(kBetween[m_isStrong] + s_dice() % kBetweenMore[m_isStrong]);
        return;
    }
    if (cNow < m_nextStrike || apActor->actorState.IsKnockedDown() || apActor->actorState.IsInFurniture() || apActor->actorState.IsBleedingOut())
        return;
    const float cX = pFoe->position.x - apActor->position.x, cY = pFoe->position.y - apActor->position.y;
    if (std::hypot(cX, cY) > kArmsReach || std::abs(pFoe->position.z - apActor->position.z) > kArmsHeight)
        return;
    // Nobody who gave up, no animal, no townsman who only gets in his way, nobody who lies stunned
    if (m_mercy.count(pFoe->formID) || pFoe->actorState.IsBleedingOut() || Is(pFoe, kIsAnimal) || (m_isStrong && IsBystander(pFoe)))
        return;
    m_nextStrike = cNow + 200ms;
    if (!apActor->actorState.IsWeaponFullyDrawn())
    {
        if (!apActor->actorState.IsWeaponDrawn() && cNow > m_nextDraw)
        {
            m_nextDraw = cNow + 3s;
            apActor->SetWeaponDrawnEx(true);
        }
        return;
    }
    if (const int cHolds = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 9, apActor, 1); cHolds > 6) // bows, staffs and spells have their own time
        return;
    const float cYaw = std::atan2(cX, cY);
    if (std::abs(std::remainder(cYaw - apActor->rotation.z, 6.2832f)) > 0.45f)
        apActor->SetRotation(0.f, 0.f, cYaw);
    const bool cIsHard = apActor->GetActorValue(ActorValueInfo::kStamina) > kHardCosts && static_cast<int>(cNow.time_since_epoch().count() / 100 % 100) < kHardOnes[m_isStrong];
    auto* pBlow = Cast<BGSAction>(TESForm::GetById(cIsHard ? kHardBlow : kRightBlow));
    if (!pBlow)
        return;
    TESActionData blow(2, apActor, pBlow, nullptr);
    if (Perform(&blow) && cIsHard)
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kStamina, apActor->GetActorValue(ActorValueInfo::kStamina) - kHardCosts);
}

// The game's own mind puts the white helmet over the wreath, and after a landing a sword sometimes hangs half way between his back and his hand
void DragonbornService::KeepGear(Actor* apActor) noexcept
{
    constexpr uint32_t cWantsToSheathe = 4;
    const auto cNow = Clock::now();
    if (cNow > m_nextWreath)
    {
        m_nextWreath = cNow + 4s;
        TESForm* pWreath = TESForm::GetById(FormOf(kPlugin, kWreath));
        if (pWreath && m_worn.count(pWreath->formID) && apActor->GetItemCountInInventory(pWreath) > 0 && !Ask<bool, Actor, TESForm*>("Actor", "IsEquipped", true, apActor, pWreath))
            Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pWreath, false, true);
    }
    if (!apActor->IsInCombat() || m_flight.IsOn || m_rush.IsOn || m_step.IsOn || m_hand.IsOn || m_looks & NotifyDragonborn::kHealing || apActor->actorState.GetWeaponState() < cWantsToSheathe)
        m_halfWay = {};
    else if (m_halfWay == Clock::time_point{})
        m_halfWay = cNow;
    else if (cNow - m_halfWay > 1500ms && cNow > m_nextDraw)
    {
        m_nextDraw = cNow + 3s;
        m_halfWay = {};
        apActor->SetWeaponDrawnEx(true);
        spdlog::info("The Dragonborn's weapon hung half way, he draws it again");
    }
}

void DragonbornService::CountSwings(const Actor* apActor) const noexcept
{
    static bool s_hisArm = false, s_myArm = false;
    const auto cStrikes = [](const Actor* apWho, bool& aWas)
    {
        const uint32_t cState = apWho ? apWho->actorState.GetAttackState() : 0;
        const bool cIs = cState > 0 && cState < 8; // 8 and more is a bow
        return !std::exchange(aWas, cIs) && cIs;
    };
    const bool cHe = cStrikes(apActor, s_hisArm), cI = cStrikes(PlayerCharacter::Get(), s_myArm);
    std::lock_guard _(s_fightLock);
    if (s_fight.First == Clock::time_point{})
        return;
    s_fight.Swings += cHe;
    s_fight.Mine += cI;
}

// ---------------------------------------------------------------- between a blow and whoever it is meant for
glm::vec3 PlaceOf(const Actor* apActor) noexcept
{
    return {apActor->position.x, apActor->position.y, apActor->position.z};
}

// How far they would have to turn to look at that place
float TurnTo(const Actor* apActor, const glm::vec3& acAt) noexcept
{
    return std::remainder(std::atan2(acAt.x - apActor->position.x, acAt.y - apActor->position.y) - apActor->rotation.z, 6.28318f);
}

bool IsStanding(Actor* apActor) noexcept
{
    return apActor && apActor->GetNiNode() && !apActor->IsDead() && !apActor->IsDisabled() && !apActor->actorState.IsKnockedDown();
}

// The arm is up or comes down, the blow hasn't landed. Bows count from 8 on
bool IsStriking(const Actor* apActor) noexcept
{
    const uint32_t cState = apActor->actorState.GetAttackState();
    return cState == 1 || cState == 2;
}

// Everybody who stands within so many units of that place, the player here too
std::vector<Actor*> Around(const glm::vec3& acAt, float aFar) noexcept
{
    std::vector<Actor*> out;
    const auto cTake = [&](Actor* apWho)
    {
        if (IsStanding(apWho) && glm::distance(PlaceOf(apWho), acAt) < aFar)
            out.push_back(apWho);
    };
    cTake(PlayerCharacter::Get());
    if (ProcessLists* const pLists = ProcessLists::Get())
    {
        for (uint32_t i = 0; i < pLists->highActorHandleArray.length; ++i)
            cTake(Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i])));
    }
    return out;
}

// Half a step back, away from that place. 1 is as far as anybody goes back without falling
void Reel(Actor* apActor, const glm::vec3& acFrom, float aHow) noexcept
{
    BSFixedString direction("staggerDirection"), magnitude("staggerMagnitude");
    const float cTurn = TurnTo(apActor, acFrom) / 6.28318f;
    apActor->animationGraphHolder.SetVariableFloat(&direction, cTurn < 0.f ? cTurn + 1.f : cTurn);
    apActor->animationGraphHolder.SetVariableFloat(&magnitude, aHow);
    Animate(apActor, "attackStop");
    Animate(apActor, "staggerStart");
}

// About what a blow of theirs takes, for when no game could count this one
float BlowOf(const Actor* apActor) noexcept
{
    const TESForm* pWeapon = Ask<TESForm*, Actor, bool>("Actor", "GetEquippedWeapon", nullptr, apActor, false);
    return 1.5f * static_cast<float>(std::clamp(pWeapon ? Ask<int32_t, TESForm>("Weapon", "GetBaseDamage", 8, pWeapon) : 8, 4, 40));
}

// Whether he does it for them. The helper says how well he can and for whom he never would, here is what only the moment shows
bool DragonbornService::StepsFor(Actor* apActor, Actor* apAgainst, Actor* apFor) const noexcept
{
    if (!Is(apFor, kIsPerson) || Is(apAgainst, kIsGiant) || Is(apAgainst, kIsDragon) || apAgainst->GetHeight() > kTooTall)
        return false;
    if (apFor->formID == s_prey || apFor->formID == m_foe || (apActor->IsInCombat() && apActor->GetCombatTarget() == apFor) || std::find(m_notFor.begin(), m_notFor.end(), apFor->formID) != m_notFor.end())
        return false;
    const bool cIsPlayer = apFor->GetExtension()->IsPlayer(), cByPlayer = apAgainst->GetExtension()->IsPlayer();
    if (!cIsPlayer && Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apFor, apActor))
        return false;
    // Fists against fists is how they settle things here
    const auto cIsBare = [](Actor* apWho) { return Is(apWho, kIsPerson) && !Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 1, apWho, 1) && !Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 1, apWho, 0); };
    if (cIsBare(apAgainst) && cIsBare(apFor))
        return false;
    // Whoever fights a player with a weapon in the hand fights that fight. He comes between when they can't go on, or never began
    if (cByPlayer && apFor->actorState.IsWeaponDrawn() && !apFor->actorState.IsBleedingOut() && HealthOf(apFor) > 0.35f)
        return false;
    return true;
}

// In the game that moves him, every frame: whose arm goes up, and at whom
void DragonbornService::WatchBlows(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    const bool cIsTaught = m_drill.With && cNow < m_drill.Until;
    if (!m_sure && !cIsTaught)
        return;
    const glm::vec3 cHere = PlaceOf(apActor);
    const auto cNear = Around(cHere, kOneStep + kStrikes);
    if (m_arms.size() > 64)
        m_arms.clear();
    std::vector<Actor*> strikes;
    for (Actor* pWho : cNear)
        if (const bool cIs = IsStriking(pWho); std::exchange(m_arms[pWho->formID], cIs) != cIs && cIs && pWho != apActor)
            strikes.push_back(pWho);
    if (strikes.empty() || cNow < m_nextStep || m_step.IsOn || m_hand.IsOn || m_flight.IsOn || m_rush.IsOn || m_hands.Thing || m_isHunting || m_looks & NotifyDragonborn::kHealing || m_doing == kRunsAway || m_doing == NotifyDragonborn::kSleep || !IsStanding(apActor) || apActor->actorState.IsInFurniture() || apActor->actorState.IsBleedingOut() || apActor->GetActorValue(ActorValueInfo::kParalysis) > 0.f)
        return;
    static std::minstd_rand s_dice{std::random_device{}()};
    const auto cHow = [this]() -> uint8_t { return static_cast<int>(s_dice() % 100) < m_sure ? NotifyStep::kRight : s_dice() % 5 < 3 ? NotifyStep::kLate : NotifyStep::kHard; };
    for (Actor* pAgainst : strikes)
    {
        const glm::vec3 cFrom = PlaceOf(pAgainst);
        if (cIsTaught && pAgainst->formID == m_drill.With)
        {
            if (glm::distance(cFrom, cHere) > kStrikes || std::abs(TurnTo(pAgainst, cHere)) > kSwingsWide)
                continue;
            StepBetween(apActor, pAgainst, nullptr, cHow());
            return;
        }
        if (!m_sure || apActor->GetActorValue(ActorValueInfo::kStamina) < kStepBreath)
            continue;
        Actor* pFor = nullptr;
        float nearest = kStrikes;
        const Actor* pTarget = pAgainst->IsInCombat() ? pAgainst->GetCombatTarget() : nullptr;
        for (Actor* pWho : cNear)
        {
            const glm::vec3 cThere = PlaceOf(pWho);
            const float cFar = std::hypot(cThere.x - cFrom.x, cThere.y - cFrom.y);
            if (pWho == pAgainst || pWho == apActor || cFar >= nearest || std::abs(cThere.z - cFrom.z) > kStrikesHigh || std::abs(TurnTo(pAgainst, cThere)) > kSwingsWide)
                continue;
            pFor = pWho;
            nearest = pWho == pTarget ? 0.f : cFar;
        }
        // He is nearer than they are: the blow is meant for him, that's an ordinary fight
        if (!pFor || pTarget == apActor || !StepsFor(apActor, pAgainst, pFor))
            continue;
        const glm::vec3 cThere = PlaceOf(pFor), cSpot = glm::mix(cThere, cFrom, 0.45f);
        if (std::hypot(cSpot.x - cHere.x, cSpot.y - cHere.y) > kOneStep || std::abs(cSpot.z - cHere.z) > 80.f || !Ask<bool, Actor, TESObjectREFR*>("Actor", "HasLOS", false, apActor, pAgainst))
            continue;
        StepBetween(apActor, pAgainst, pFor, cHow());
        return;
    }
}

// Whoever his blade shouldn't meet: they are down, they lowered their weapon, or they never fought him
bool DragonbornService::IsToBeSpared(Actor* apActor, Actor* apWho) const noexcept
{
    if (!Is(apWho, kIsPerson) || Is(apWho, kIsGiant) || apWho->formID == s_prey)
        return false;
    if (apWho->actorState.IsBleedingOut())
        return true;
    const bool cIsFought = apActor->IsInCombat() && apActor->GetCombatTarget() == apWho;
    const bool cFights = apWho->IsInCombat() && apWho->GetCombatTarget() == apActor;
    if (const auto it = m_mercy.find(apWho->formID); it != m_mercy.end() && Clock::now() < it->second.Until && !cFights)
        return true;
    if (!apWho->actorState.IsWeaponDrawn())
        return !cIsFought || !cFights;
    return !cIsFought && !cFights && !Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", true, apWho, apActor);
}

// In the game that moves him, every frame: as far as he has learned it, a blow on its way to one of those stops a finger's width from them. One look for every blow, his arm pays for it.
// Not in the days of his wrath, and never an arrow or a spell
void DragonbornService::CallBack(Actor* apActor) noexcept
{
    if (!IsStriking(apActor))
    {
        m_hasLooked = false;
        return;
    }
    const auto cNow = Clock::now();
    if (cNow < m_numb)
    {
        Animate(apActor, "attackStop");
        return;
    }
    if (!m_calls || m_hasLooked || m_try.IsOn || m_step.IsOn || m_flight.IsOn || m_rush.IsOn || m_looks & NotifyDragonborn::kWrath)
        return;
    const glm::vec3 cHere = PlaceOf(apActor);
    const Actor* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    const float cToTarget = pTarget ? glm::distance(PlaceOf(pTarget), cHere) : kStrikes;
    for (Actor* pWho : Around(cHere, kStrikes))
    {
        const glm::vec3 cThere = PlaceOf(pWho);
        if (pWho == apActor || std::abs(cThere.z - cHere.z) > kStrikesHigh || std::abs(TurnTo(apActor, cThere)) > (pWho == pTarget ? kSwingsWide : kInThePath))
            continue;
        if ((pWho != pTarget && glm::distance(cThere, cHere) > cToTarget) || !IsToBeSpared(apActor, pWho))
            continue;
        m_hasLooked = true;
        static std::minstd_rand s_dice{std::random_device{}()};
        if (static_cast<int>(s_dice() % 100) >= m_calls)
        {
            spdlog::info("The Dragonborn sees too late that this blow isn't for {:X}", pWho->formID);
            return;
        }
        m_numb = cNow + kNumb;
        ShowCalled(apActor, 0);
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kStamina, std::max(0.f, apActor->GetActorValue(ActorValueInfo::kStamina) - apActor->GetActorPermanentValue(ActorValueInfo::kStamina) * kCallCosts));
        if (pWho == pTarget)
            apActor->StopCombat();
        TellStep(pWho->formID, 0, NotifyStep::kCalled);
        spdlog::info("The Dragonborn calls back a blow, {:.0f} from {:X}", glm::distance(cThere, cHere), pWho->formID);
        return;
    }
}

// In every game: the blade stops dead, his elbow jerks back, and the rest of it goes through his heels into the ground
void DragonbornService::ShowCalled(Actor* apActor, uint8_t aHow) noexcept
{
    s_calledBack = (Clock::now() + 900ms).time_since_epoch().count();
    Animate(apActor, "attackStop");
    if (aHow == 2) // he hasn't learned yet to let it through
    {
        const float cYaw = apActor->rotation.z;
        Reel(apActor, PlaceOf(apActor) + glm::vec3{std::sin(cYaw), std::cos(cYaw), 0.f} * 100.f, 1.f);
    }
    else if (!Animate(apActor, aHow ? "recoilStart" : "recoilLargeStart"))
        Animate(apActor, aHow ? "recoilLargeStart" : "recoilStart");
    if (TESForm* pThud = TESForm::GetById(kThud))
        Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pThud, apActor);
    if (TESForm* pDust = aHow == 1 ? nullptr : TESForm::GetById(kLowDust))
        Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, apActor, pDust, 1, false, false);
}

// One blow at his post. The game that moves him strikes, the others see it coming, and in every one of them it ends the way the server said
void DragonbornService::TryIt(Actor* apActor, bool aIsMine) noexcept
{
    if (!m_try.IsOn)
        return;
    const auto cNow = Clock::now();
    const bool cHasStruck = m_try.Struck != Clock::time_point{};
    const bool cIsOver = cNow - m_try.Began > 8s || !IsStanding(apActor) || m_flight.IsOn || apActor->IsInCombat() || apActor->actorState.IsInFurniture() || (m_try.HasMet && cNow - m_try.Struck > 2500ms);
    if (cIsOver)
    {
        if (aIsMine && m_try.HasDrawn && IsStanding(apActor) && !apActor->IsInCombat())
            apActor->SetWeaponDrawnEx(false);
        m_try = {};
        return;
    }
    if (cHasStruck)
    {
        if (cNow - m_try.Struck > 350ms && !std::exchange(m_try.HasMet, true))
            ShowCalled(apActor, m_try.How);
        return;
    }
    if (!aIsMine)
    {
        if (IsStriking(apActor))
            m_try.Struck = cNow;
        return;
    }
    if (!apActor->actorState.IsWeaponDrawn())
    {
        if (!std::exchange(m_try.HasDrawn, true))
            apActor->SetWeaponDrawnEx(true);
        return;
    }
    if (!apActor->actorState.IsWeaponFullyDrawn() || apActor->actorState.GetAttackState())
        return;
    auto* pBlow = Cast<BGSAction>(TESForm::GetById(kRightBlow));
    if (!pBlow)
        return;
    if (m_try.Turn < 360)
        apActor->SetRotation(0.f, 0.f, static_cast<float>(m_try.Turn) * 0.0174533f);
    TESActionData blow(2, apActor, pBlow, nullptr);
    if (Perform(&blow))
        m_try.Struck = cNow;
}

// It begins, in every game
void DragonbornService::StepBetween(Actor* apActor, Actor* apAgainst, Actor* apFor, uint8_t aHow) noexcept
{
    const auto cNow = Clock::now();
    const glm::vec3 cHere = PlaceOf(apActor), cFrom = PlaceOf(apAgainst);
    if (m_step.pOut)
        Animate(apActor, m_step.pOut);
    m_step = {};
    m_step.IsOn = true;
    m_step.How = aHow;
    m_step.Against = apAgainst->formID;
    m_step.For = apFor ? apFor->formID : 0;
    m_step.Began = cNow;
    m_step.From = m_step.To = cHere;
    if (apFor)
        m_step.To = glm::mix(PlaceOf(apFor), cFrom, 0.45f) + glm::vec3{0.f, 0.f, 4.f};
    {
        std::lock_guard _(s_betweenLock);
        s_between.Against = m_step.Against;
        s_between.For = m_step.For;
        s_between.How = aHow;
        s_between.IsFelt = false;
        s_between.Owed = 0.f;
        s_between.Until = apFor ? cNow + kHeldLongest + 500ms : cNow;
    }
    const bool cIsMine = m_isMover && !apActor->GetExtension()->IsRemote();
    if (cIsMine)
    {
        m_nextStep = cNow + (apFor ? kStepAgain : kDrillAgain);
        if (apFor)
            s_carried = apActor->formID;
        apActor->SetRotation(0.f, 0.f, std::atan2(cFrom.x - m_step.To.x, cFrom.y - m_step.To.y));
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kStamina, std::max(0.f, apActor->GetActorValue(ActorValueInfo::kStamina) - (apFor ? kStepBreath : kDrillBreath)));
        TellStep(m_step.Against, m_step.For, aHow);
    }
    if (apActor->actorState.GetAttackState())
        Animate(apActor, "attackStop");
    const char* pWay = nullptr;
    if (aHow != NotifyStep::kLate) // his arm comes up in front of him. With nothing in his hands his body doesn't know the first of them
    {
        static constexpr const char* s_ways[][2] = {{"blockStart", "blockStop"}, {"IdleWarmHandsStanding", "IdleStop"}};
        for (const auto* pMove : {s_ways[apActor->actorState.IsWeaponDrawn() ? 0 : 1], s_ways[apActor->actorState.IsWeaponDrawn() ? 1 : 0]})
        {
            if (!Animate(apActor, pMove[0]))
                continue;
            pWay = pMove[0];
            m_step.pOut = pMove[1];
            break;
        }
    }
    static constexpr const char* s_hows[] = {"as he should", "too late", "too hard"};
    spdlog::info("The Dragonborn steps between {:X} and {:X}, {}, {:.0f} units, by {}{}", m_step.Against, m_step.For, s_hows[std::min<size_t>(aHow, 2)], glm::distance(m_step.From, m_step.To), pWay ? pWay : "nothing to be seen", apFor ? "" : ", to learn it");
}

void DragonbornService::OnStep(const NotifyStep& acMessage) noexcept
{
    Actor* pActor = m_bodyId ? Cast<Actor>(TESForm::GetById(m_bodyId)) : nullptr;
    Actor* pAgainst = Utils::GetByServerId<Actor>(acMessage.Against);
    if (acMessage.How == NotifyStep::kCalled || acMessage.How == NotifyStep::kTries)
    {
        if (!IsStanding(pActor))
            return;
        if (acMessage.How == NotifyStep::kCalled)
            ShowCalled(pActor, 0);
        else if (!m_try.IsOn && !m_step.IsOn)
        {
            m_try = {};
            m_try.IsOn = true;
            m_try.How = acMessage.Lasts;
            m_try.Turn = acMessage.For;
            m_try.Began = Clock::now();
        }
        return;
    }
    if (acMessage.How == NotifyStep::kSits)
    {
        if (IsStanding(pAgainst) && pAgainst != pActor && !pAgainst->GetExtension()->IsPlayer())
            m_world.ctx().at<NpcTalkService>().Seat(pAgainst);
        return;
    }
    if (acMessage.How == NotifyStep::kLulls || acMessage.How == NotifyStep::kBares)
    {
        if (!pAgainst || pAgainst->GetExtension()->IsPlayer() || !Is(pAgainst, kIsAnimal))
            return;
        if (acMessage.How == NotifyStep::kBares)
        {
            m_bared[pAgainst->formID] = Clock::now() + kBaredFor;
            return;
        }
        if (IsStanding(pActor) && pActor->GetExtension()->IsRemote() && !m_gathers.pOut) // once for all of them
        {
            if (!pActor->actorState.IsWeaponDrawn() && RaiseHands(pActor))
                m_gathers = {"IdleStop", Clock::now() + 1800ms};
            else
                Gather(pActor, kKynesPeace);
        }
        FallAsleep(pAgainst, acMessage.Lasts);
        return;
    }
    if (pActor && (acMessage.How == NotifyStep::kTaken || acMessage.How == NotifyStep::kRefused))
    {
        if (m_hand.IsOn)
            EndHand(pActor, false, acMessage.How == NotifyStep::kTaken);
        return;
    }
    if (!IsStanding(pActor) || !IsStanding(pAgainst) || pAgainst == pActor)
        return;
    if (acMessage.How == NotifyStep::kOpenHand)
    {
        BeginHand(pActor, pAgainst, acMessage.Lasts ? acMessage.Lasts : kHandOut, acMessage.For == acMessage.Against, m_isMover && !pActor->GetExtension()->IsRemote());
        return;
    }
    if (acMessage.How == NotifyStep::kDrill)
    {
        const auto cUntil = Clock::now() + std::chrono::seconds(acMessage.Lasts);
        m_drill = {};
        m_drill.With = pAgainst->formID;
        m_drill.Until = cUntil;
        m_drill.Next = Clock::now() + kTeacherStrikes;
        std::lock_guard _(s_betweenLock);
        s_between.Teacher = pAgainst->formID;
        s_between.Taught = cUntil + 2s;
        spdlog::info("The Dragonborn practises, {:X} strikes at him for {} s", pAgainst->formID, acMessage.Lasts);
        return;
    }
    Actor* pFor = acMessage.For ? Utils::GetByServerId<Actor>(acMessage.For) : nullptr;
    if (acMessage.For && !pFor)
        return;
    StepBetween(pActor, pAgainst, pFor, acMessage.How);
}

// The step itself, the blow on his arm, and how he stands there afterwards
void DragonbornService::Stand(Actor* apActor, bool aIsMine) noexcept
{
    if (!m_step.IsOn)
        return;
    const float cSince = std::chrono::duration<float>(Clock::now() - m_step.Began).count() - (m_step.How == NotifyStep::kLate ? kComesLate : 0.f);
    Actor* pAgainst = Cast<Actor>(TESForm::GetById(m_step.Against));
    const bool cIsOver = !IsStanding(apActor) || m_flight.IsOn || cSince > (m_step.How == NotifyStep::kLate ? 1.f : kStepStands);
    if (aIsMine && m_step.For && cSince >= 0.f && !m_flight.IsOn)
    {
        const float cPart = std::min(1.f, cSince / kStepTakes);
        if (cPart < 1.f)
            apActor->ForcePosition(ToPoint(glm::mix(m_step.From, m_step.To, cPart * cPart * (3.f - 2.f * cPart))));
        else if (s_carried == apActor->formID)
        {
            apActor->ForcePosition(ToPoint(m_step.To));
            s_carried = 0;
        }
    }
    if (cSince >= kStepMeets && !std::exchange(m_step.HasMet, true) && pAgainst && IsStanding(apActor))
    {
        const glm::vec3 cHere = PlaceOf(apActor);
        if (TESForm* pThud = TESForm::GetById(kThud))
            Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pThud, apActor);
        if (m_step.How == NotifyStep::kLate)
            Reel(apActor, PlaceOf(pAgainst), 0.5f);
        else
        {
            Animate(apActor, "blockHitStart");
            if (TESForm* pDust = TESForm::GetById(kLowDust)) // the rest of it goes into the ground
                Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, apActor, pDust, 1, false, false);
            if (IsStanding(pAgainst))
                Reel(pAgainst, cHere, m_step.How == NotifyStep::kHard ? 1.f : 0.25f);
            if (m_step.For && !pAgainst->GetExtension()->IsRemote())
            {
                m_holds = {};
                m_holds.Whom = pAgainst->formID;
                m_holds.Began = Clock::now();
                m_holds.Until = m_holds.Began + kHeldLongest;
            }
        }
    }
    // His part of it, when no blade really touched him: they aimed at whoever stands behind him
    if (aIsMine && m_step.For && cSince >= kStepMeets + 0.45f && !std::exchange(m_step.IsPaid, true) && pAgainst)
    {
        float owed = 0.f;
        {
            std::lock_guard _(s_betweenLock);
            if (!s_between.IsFelt)
                owed = s_between.Owed;
            if (!std::exchange(s_between.IsFelt, true) && owed <= 0.f)
                owed = BlowOf(pAgainst);
        }
        if (owed > 0.f)
        {
            owed *= m_step.How == NotifyStep::kLate ? 1.f : kHeFeels;
            apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::max(1.f, apActor->GetActorValue(ActorValueInfo::kHealth) - owed));
            spdlog::info("The Dragonborn feels {:.0f} of the blow", owed);
        }
    }
    if (!cIsOver)
        return;
    if (m_step.pOut)
        Animate(apActor, m_step.pOut);
    if (aIsMine && s_carried == apActor->formID && !m_flight.IsOn && !m_rush.IsOn)
        s_carried = 0;
    m_step = {};
}

// In the game that has whoever struck: they can't lift their arm against him as long as they stand there. Lowering the weapon ends it, turning away and going back too
void DragonbornService::HoldBack(Actor* apActor) noexcept
{
    if (!m_holds.Whom)
        return;
    const auto cNow = Clock::now();
    Actor* pWho = Cast<Actor>(TESForm::GetById(m_holds.Whom));
    const bool cIsThere = IsStanding(pWho), cIsPlayer = m_holds.Whom == 0x14;
    const char* pEnds = !cIsThere || !IsStanding(apActor) ? "one of them is gone"
                        : cNow > m_holds.Until ? "that's as long as he can"
                        : cNow - m_holds.Began < kHeldLeast ? nullptr
                        : !pWho->actorState.IsWeaponDrawn() ? "the weapon is down"
                        : std::abs(TurnTo(pWho, PlaceOf(apActor))) > kTurnedAway ? "they turned away"
                        : glm::distance(PlaceOf(pWho), PlaceOf(apActor)) > kLetsGo ? "they went back" : nullptr;
    if (!pEnds)
    {
        if (const uint32_t cArm = pWho->actorState.GetAttackState(); cArm && cArm < 8)
            Animate(pWho, "attackStop");
        if (!cIsPlayer && !std::exchange(m_holds.IsStill, true))
            Call<Actor, bool>("Actor", "SetDontMove", pWho, true);
        if (!cIsPlayer && !m_holds.IsBraced && cNow - m_holds.Began > 700ms) // pressing against his arm
        {
            m_holds.IsBraced = true;
            if (Is(pWho, kIsPerson))
                Animate(pWho, "blockStart");
        }
        return;
    }
    if (cIsThere && !cIsPlayer)
    {
        if (m_holds.IsBraced && Is(pWho, kIsPerson))
            Animate(pWho, "blockStop");
        if (m_holds.IsStill)
            Call<Actor, bool>("Actor", "SetDontMove", pWho, false);
    }
    spdlog::info("The Dragonborn held {:X} back for {:.1f} s, {}", m_holds.Whom, std::chrono::duration<float>(cNow - m_holds.Began).count(), pEnds);
    m_holds = {};
    std::lock_guard _(s_betweenLock);
    s_between.Until = cNow;
}

// Somebody strikes at him so that he learns it: slowly, one blow after the other, and none of them hurts
void DragonbornService::Teach(Actor* apActor, bool aIsMine) noexcept
{
    if (!m_drill.With)
        return;
    const auto cNow = Clock::now();
    Actor* pWith = Cast<Actor>(TESForm::GetById(m_drill.With));
    const bool cHasThem = IsStanding(pWith) && !pWith->GetExtension()->IsPlayer() && !pWith->GetExtension()->IsRemote();
    if (cNow > m_drill.Until || !IsStanding(pWith) || !IsStanding(apActor) || m_flight.IsOn)
    {
        if (cHasThem)
        {
            if (m_drill.IsStill)
                Call<Actor, bool>("Actor", "SetDontMove", pWith, false);
            pWith->SetWeaponDrawnEx(false);
            Call<Actor>("Actor", "EvaluatePackage", pWith);
        }
        spdlog::info("The Dragonborn has practised enough");
        m_drill = {};
        std::lock_guard _(s_betweenLock);
        s_between.Teacher = 0;
        return;
    }
    const glm::vec3 cHere = PlaceOf(apActor), cThere = PlaceOf(pWith);
    const float cFar = glm::distance(cHere, cThere);
    // Nobody is angry with anybody here
    if (cHasThem && pWith->IsInCombat() && pWith->GetCombatTarget() == apActor)
        pWith->StopCombat();
    if (aIsMine && apActor->IsInCombat() && apActor->GetCombatTarget() == pWith)
        apActor->StopCombat();
    if (cNow >= m_drill.Turns && !m_step.IsOn)
    {
        m_drill.Turns = cNow + 1500ms;
        if (aIsMine && cFar > kStrikes * 0.8f)
            PathTo(apActor, pWith);
        else if (aIsMine && std::abs(TurnTo(apActor, cThere)) > 0.3f)
            apActor->SetRotation(0.f, 0.f, std::atan2(cThere.x - cHere.x, cThere.y - cHere.y));
        if (cHasThem && cFar < kStrikes)
        {
            if (!std::exchange(m_drill.IsStill, true))
                Call<Actor, bool>("Actor", "SetDontMove", pWith, true);
            if (std::abs(TurnTo(pWith, cHere)) > 0.2f)
                pWith->SetRotation(0.f, 0.f, std::atan2(cHere.x - cThere.x, cHere.y - cThere.y));
            if (!pWith->actorState.IsWeaponDrawn())
                pWith->SetWeaponDrawnEx(true);
        }
    }
    if (!cHasThem || cNow < m_drill.Next || cFar > kStrikes || !pWith->actorState.IsWeaponFullyDrawn() || pWith->actorState.GetAttackState())
        return;
    m_drill.Next = cNow + kTeacherStrikes;
    if (auto* pBlow = Cast<BGSAction>(TESForm::GetById(kRightBlow)))
    {
        TESActionData blow(2, pWith, pBlow, nullptr);
        Perform(&blow);
    }
}

void DragonbornService::TellStep(uint32_t aAgainst, uint32_t aFor, uint8_t aHow) noexcept
{
    RequestSoul request{};
    request.What = RequestSoul::kStepped;
    request.Nature = static_cast<uint8_t>(std::max(0, m_nature));
    request.Who = ServerIdOf(aAgainst);
    request.Told = fmt::format("{}\t{}", aFor ? ServerIdOf(aFor) : 0, aHow).c_str();
    if (request.Who)
        m_transport.Send(request);
}

// ---------------------------------------------------------------- animals that go for him
// Nothing on four legs dies by his hand, and none of them goes on biting whoever is with him either
bool GoesForThem(Actor* apAnimal, const Actor* apHim) noexcept
{
    if (!IsStanding(apAnimal) || apAnimal == apHim || !apAnimal->IsInCombat() || apAnimal->GetExtension()->IsPlayer() || !Is(apAnimal, kIsAnimal) || Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, apAnimal))
        return false;
    Actor* const pPrey = apAnimal->GetCombatTarget();
    return pPrey && (pPrey == apHim || pPrey->GetExtension()->IsPlayer() || Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, pPrey));
}

void DragonbornService::Lull(Actor* apActor, bool aIsMine) noexcept
{
    const auto cNow = Clock::now();
    if (!m_lulls.empty() && cNow >= m_lullsAt)
    {
        for (const uint32_t cId : std::exchange(m_lulls, {}))
        {
            Actor* pAnimal = Cast<Actor>(TESForm::GetById(cId));
            if (!IsStanding(pAnimal) || m_asleep.count(cId))
                continue;
            TellStep(cId, 0, NotifyStep::kLulls);
            FallAsleep(pAnimal, NotifyStep::kSleeps);
        }
    }
    if (cNow < m_nextLull || !IsStanding(apActor))
        return;
    m_nextLull = cNow + 500ms;
    std::erase_if(m_bared, [cNow](const auto& acOne) { return cNow > acOne.second; });
    const glm::vec3 cHere = PlaceOf(apActor);
    bool isNear = false;
    std::vector<uint32_t> found;
    for (Actor* pWho : Around(cHere, kWaveGoes))
    {
        if (m_asleep.count(pWho->formID) || (!m_bared.count(pWho->formID) && !GoesForThem(pWho, apActor)))
            continue;
        if (!aIsMine && pWho->GetExtension()->IsRemote()) // whoever has it says so
            continue;
        found.push_back(pWho->formID);
        const Actor* pPrey = pWho->GetCombatTarget();
        isNear = isNear || glm::distance(PlaceOf(pWho), cHere) < kBareAt || (pPrey && glm::distance(PlaceOf(pPrey), cHere) < kBareAt);
    }
    if (!isNear)
        return;
    if (!aIsMine)
    {
        m_nextLull = cNow + 2s;
        for (const uint32_t cId : found)
            TellStep(cId, 0, NotifyStep::kBares);
        return;
    }
    if (m_flight.IsOn || m_rush.IsOn || m_step.IsOn || m_hand.IsOn || m_shot.Spell || m_looks & NotifyDragonborn::kHealing)
        return;
    m_nextLull = cNow + kLullAgain;
    m_lullsAt = cNow + kWaveTakes;
    m_lulls = found;
    if (apActor->IsInCombat() && apActor->GetCombatTarget() && Is(apActor->GetCombatTarget(), kIsAnimal))
        apActor->StopCombat();
    // His open hands. With a weapon in one of them he draws his breath instead
    const bool cHasHand = !apActor->actorState.IsWeaponDrawn();
    if (cHasHand)
    {
        m_raises = 0;
        m_raisesAt = cNow + 300ms;
        m_standsUntil = cNow + 3s;
    }
    else
        Gather(apActor, kKynesPeace);
    CastAt(apActor, kKynesPeace, apActor);
    spdlog::info("The Dragonborn puts {} animals to sleep, {}", found.size(), cHasHand ? "with his open hands" : "with his breath");
}

// In every game, on what each of them has of it. They sink down where they stand: bears, cats and wolves take the calls for lying down and stay on their feet
void DragonbornService::FallAsleep(Actor* apAnimal, uint8_t aLasts) noexcept
{
    if (!IsStanding(apAnimal) || m_asleep.count(apAnimal->formID))
        return;
    const bool cIsOurs = !apAnimal->GetExtension()->IsRemote();
    Sleeper& sleeper = m_asleep[apAnimal->formID];
    sleeper.Until = Clock::now() + std::chrono::seconds(aLasts ? aLasts : NotifyStep::kSleeps);
    sleeper.Health = apAnimal->GetActorValue(ActorValueInfo::kHealth);
    sleeper.Aggression = apAnimal->GetActorPermanentValue(ActorValueInfo::kAggression);
    apAnimal->StopCombat();
    if (TESForm* pLight = TESForm::GetById(kKynesLight))
        Call("EffectShader", "Play", pLight, static_cast<TESObjectREFR*>(apAnimal), 6.f);
    {
        std::lock_guard _(s_stillLock);
        s_sleeping.insert(apAnimal->formID);
    }
    apAnimal->SetActorValue(ActorValueInfo::kParalysis, 1.f);
    Call<TESObjectREFR, Actor*, float>("ObjectReference", "PushActorAway", apAnimal, apAnimal, 0.f);
    spdlog::info("{:X} falls asleep, health {:.0f}, moved by {} game", apAnimal->formID, sleeper.Health, cIsOurs ? "this" : "another");
}

void DragonbornService::WakeUp(Actor* apAnimal, const char* acpWhy) noexcept
{
    const auto it = m_asleep.find(apAnimal->formID);
    if (it == m_asleep.end() || std::exchange(it->second.IsAwake, true))
        return;
    {
        std::lock_guard _(s_stillLock);
        s_sleeping.erase(apAnimal->formID);
    }
    apAnimal->SetActorValue(ActorValueInfo::kParalysis, 0.f);
    spdlog::info("{:X} wakes up, {}, health {:.0f} of {:.0f}", apAnimal->formID, acpWhy, apAnimal->GetActorValue(ActorValueInfo::kHealth), it->second.Health);
}

// Whatever becomes of him in the meantime: none of them lies there for good
void DragonbornService::TendSleepers() noexcept
{
    const auto cNow = Clock::now();
    if (m_asleep.empty() || cNow < m_nextSleepers || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextSleepers = cNow + 250ms;
    for (auto it = m_asleep.begin(); it != m_asleep.end();)
    {
        Sleeper& sleeper = it->second;
        Actor* pAnimal = Cast<Actor>(TESForm::GetById(it->first));
        if (!pAnimal || pAnimal->IsDead())
        {
            std::lock_guard _(s_stillLock);
            s_sleeping.erase(it->first);
            it = m_asleep.erase(it);
            continue;
        }
        const bool cIsThere = pAnimal->GetNiNode() && !pAnimal->IsDisabled(), cIsOurs = !pAnimal->GetExtension()->IsRemote();
        const float cHealth = pAnimal->GetActorValue(ActorValueInfo::kHealth);
        if (!sleeper.IsAwake && (!cIsThere || cNow > sleeper.Until || cHealth < sleeper.Health - kWakes))
        {
            const bool cIsStruck = cIsThere && cNow <= sleeper.Until;
            WakeUp(pAnimal, !cIsThere ? "nobody is there any more" : cIsStruck ? "somebody struck it" : "it has slept long enough");
            sleeper.Until = cNow + (cIsStruck ? kIsLeftTo : kStaysQuiet);
            if (cIsStruck && std::exchange(sleeper.IsQuiet, false)) // it may defend itself
                pAnimal->SetActorValue(ActorValueInfo::kAggression, sleeper.Aggression);
        }
        if (sleeper.IsAwake && cNow > sleeper.Until)
        {
            if (sleeper.IsQuiet)
                pAnimal->SetActorValue(ActorValueInfo::kAggression, sleeper.Aggression);
            it = m_asleep.erase(it);
            continue;
        }
        if (!sleeper.IsAwake)
        {
            sleeper.Health = std::max(sleeper.Health, cHealth);
            if (cIsOurs && !std::exchange(sleeper.IsQuiet, true)) // perhaps it was another game's until now
                pAnimal->SetActorValue(ActorValueInfo::kAggression, 0.f);
            if (pAnimal->IsInCombat())
                pAnimal->StopCombat();
        }
        ++it;
    }
}

// ---------------------------------------------------------------- an empty hand after the fight
// The last one who still stands against him is nearly beaten: he stops first. Not while he hunts, and to nobody twice
void DragonbornService::OfferHand(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    if (!m_opens || m_hand.IsOn || cNow < m_nextOffer || m_flight.IsOn || m_rush.IsOn || m_step.IsOn || m_isHunting || m_looks & (NotifyDragonborn::kWrath | NotifyDragonborn::kHealing) || !apActor->IsInCombat() || !IsStanding(apActor))
        return;
    m_nextOffer = cNow + 300ms;
    Actor* pFoe = apActor->GetCombatTarget();
    if (!IsStanding(pFoe) || pFoe->GetExtension()->IsPlayer() || !Is(pFoe, kIsPerson) || Is(pFoe, kIsVampire) || pFoe->actorState.IsBleedingOut() || HealthOf(pFoe) > kNearlyBeaten || m_mercy.count(pFoe->formID) || m_offered.count(pFoe->formID))
        return;
    const glm::vec3 cHere = PlaceOf(apActor);
    if (glm::distance(cHere, PlaceOf(pFoe)) > kHandReaches)
        return;
    for (Actor* pWho : Around(cHere, 1500.f))
        if (pWho != pFoe && pWho != apActor && !pWho->GetExtension()->IsPlayer() && pWho->IsInCombat() && Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, pWho, apActor))
            return; // it isn't over yet
    if (m_offered.size() > 64)
        m_offered.clear();
    m_offered.insert(pFoe->formID);
    static std::minstd_rand s_dice{std::random_device{}()};
    static constexpr int s_stops[] = {90, 80, 65, 45, 25}; // of a hundred, from a coward to somebody who knows no fear
    const bool cIsWilling = static_cast<int>(s_dice() % 100) < s_stops[std::clamp(static_cast<int>(pFoe->GetActorValue(kConfidence)), 0, 4)];
    TellStep(pFoe->formID, cIsWilling ? pFoe->formID : 0, NotifyStep::kOpenHand);
    BeginHand(apActor, pFoe, kHandOut, cIsWilling, true);
}

void DragonbornService::BeginHand(Actor* apActor, Actor* apWho, uint8_t aLasts, bool aIsWilling, bool aIsMine) noexcept
{
    const auto cNow = Clock::now();
    const glm::vec3 cHere = PlaceOf(apActor), cThere = PlaceOf(apWho);
    const glm::vec2 cAway{cHere.x - cThere.x, cHere.y - cThere.y};
    m_hand = {};
    m_hand.IsOn = true;
    m_hand.IsWilling = aIsWilling && !apWho->GetExtension()->IsPlayer();
    m_hand.Who = apWho->formID;
    m_hand.Began = cNow;
    m_hand.Until = cNow + std::chrono::seconds(aLasts);
    m_hand.From = m_hand.To = cHere;
    if (const float cFar = glm::length(cAway); cFar > 1.f && apActor->GetWorldSpace()) // between four walls there isn't always room for it
        m_hand.To = cHere + glm::vec3{cAway * (kOneStepBack / cFar), 3.f};
    if (apActor->actorState.GetAttackState())
        Animate(apActor, "attackStop");
    if (aIsMine)
    {
        apActor->StopCombat();
        apActor->SetWeaponDrawnEx(false);
        apActor->SetRotation(0.f, 0.f, std::atan2(cThere.x - cHere.x, cThere.y - cHere.y));
        s_carried = apActor->formID;
    }
    spdlog::info("The Dragonborn steps back from {:X} and holds out his empty hand, {:.0f} s, health {:.2f}, {}", m_hand.Who, static_cast<float>(aLasts), HealthOf(apWho), m_hand.IsWilling ? "they are going to stop" : "they decide");
}

// In every game: the step, the hand, and what whoever stands there does with it
void DragonbornService::HoldHand(Actor* apActor, bool aIsMine) noexcept
{
    const auto cNow = Clock::now();
    for (auto it = m_calmed.begin(); it != m_calmed.end();)
    {
        Actor* pWho = Cast<Actor>(TESForm::GetById(it->first));
        if (pWho && !pWho->IsDead() && cNow < it->second.Until)
        {
            ++it;
            continue;
        }
        if (pWho && !pWho->IsDead())
            pWho->SetActorValue(ActorValueInfo::kAggression, it->second.Aggression);
        it = m_calmed.erase(it);
    }
    if (!m_hand.IsOn)
        return;
    const float cSince = std::chrono::duration<float>(cNow - m_hand.Began).count();
    Actor* pWho = Cast<Actor>(TESForm::GetById(m_hand.Who));
    if (!IsStanding(apActor) || !IsStanding(pWho) || m_flight.IsOn || (!aIsMine && cNow > m_hand.Until + 2s))
    {
        EndHand(apActor, aIsMine, true);
        return;
    }
    if (aIsMine && s_carried == apActor->formID)
    {
        const float cPart = std::min(1.f, cSince / kBackTakes);
        apActor->ForcePosition(ToPoint(glm::mix(m_hand.From, m_hand.To, cPart * cPart * (3.f - 2.f * cPart))));
        if (cPart >= 1.f)
            s_carried = 0;
    }
    if (aIsMine && cNow > m_hand.Looks)
    {
        m_hand.Looks = cNow + 250ms;
        if (apActor->IsInCombat())
            apActor->StopCombat();
        if (cSince > 0.8f && apActor->actorState.IsWeaponDrawn())
            apActor->SetWeaponDrawnEx(false);
    }
    // With a blade in it his hand isn't empty
    if (!m_hand.IsShown && cSince > kBackTakes && (!apActor->actorState.IsWeaponDrawn() || cSince > 2.f))
    {
        m_hand.IsShown = true;
        const char* pShown = nullptr;
        for (const char* pMove : {"IdlePray", "IdleGive"}) // both arms held out, empty, until he's told to stop
        {
            if (!Animate(apActor, pMove))
                continue;
            pShown = pMove;
            break;
        }
        spdlog::info("The Dragonborn's hand is out after {:.1f} s, {}", cSince, pShown ? pShown : "nothing to be seen");
    }
    if (m_hand.IsWilling && cSince > 1.f && !std::exchange(m_hand.HasStopped, true))
    {
        if (aIsMine)
            m_mercy[m_hand.Who].Until = cNow + kPeaceLasts;
        if (!pWho->GetExtension()->IsRemote())
        {
            m_calmed.try_emplace(m_hand.Who, Calmed{pWho->GetActorPermanentValue(ActorValueInfo::kAggression), cNow + kPeaceLasts});
            pWho->SetActorValue(ActorValueInfo::kAggression, 0.f);
            pWho->StopCombat();
            pWho->SetWeaponDrawnEx(false);
        }
    }
    if (!aIsMine)
        return;
    const bool cIsStruck = cSince > kWasUnderWay && IsStriking(pWho) && glm::distance(PlaceOf(pWho), PlaceOf(apActor)) < kStrikesAtHand && std::abs(TurnTo(pWho, PlaceOf(apActor))) < kSwingsWide;
    if (!cIsStruck && cNow < m_hand.Until)
        return;
    // Nobody can give in who has gone on fighting all the time, only from further away
    const bool cIsTaken = !cIsStruck && (pWho->GetExtension()->IsPlayer() || m_hand.IsWilling || !pWho->IsInCombat());
    TellStep(m_hand.Who, 0, cIsTaken ? NotifyStep::kTaken : NotifyStep::kRefused);
    EndHand(apActor, true, cIsTaken);
}

void DragonbornService::EndHand(Actor* apActor, bool aIsMine, bool aIsTaken) noexcept
{
    spdlog::info("The Dragonborn's hand is {}, {:X}", aIsTaken ? "taken" : "refused", m_hand.Who);
    if (m_hand.IsShown && !apActor->IsDead())
        Animate(apActor, "IdleStop");
    Actor* pWho = Cast<Actor>(TESForm::GetById(m_hand.Who));
    if (aIsMine && s_carried == apActor->formID && !m_flight.IsOn && !m_rush.IsOn)
        s_carried = 0;
    if (aIsMine && !aIsTaken && IsStanding(pWho) && IsStanding(apActor))
    {
        apActor->SetWeaponDrawnEx(true);
        apActor->StartCombat(pWho);
    }
    m_hand = {};
}

// ---------------------------------------------------------------- his things
// The nearest of them of that kind which stands there now
uint32_t DragonbornService::ThingOf(uint32_t aBase, const Actor* apActor) const noexcept
{
    const Thing* pBest = nullptr;
    for (const Thing& one : m_things)
        if (one.Ref && one.Base == aBase && (!pBest || glm::distance(one.At, PlaceOf(apActor)) < glm::distance(pBest->At, PlaceOf(apActor))))
            pBest = &one;
    return pBest ? pBest->Ref : 0;
}

// Whoever killed it left it lying there. Now it lies under his stones
void DragonbornService::HideUnder(const glm::vec3& acAt) const noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pBody = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pBody || !pBody->IsDead() || pBody->IsDisabled() || !Is(pBody, kIsAnimal) || glm::distance(PlaceOf(pBody), acAt) > kHeapHides)
            continue;
        spdlog::info("{:X} lies under the stones of the Dragonborn", pBody->formID);
        pBody->Disable();
    }
}

// The game lets nothing that he casts touch somebody whom another player's game moves. So that one is told, and does the same there
void LayStill(Actor* apHim, Actor* apOther, MagicItem* apSpell) noexcept
{
    if (!apOther->GetExtension()->IsRemote())
        return;
    for (EffectItem* pEffect : apSpell->listOfEffects)
    {
        if (!pEffect || !pEffect->pEffectSetting)
            continue;
        MagicTarget::AddTargetData data{};
        data.pCaster = apHim;
        data.pSpell = apSpell;
        data.pEffectItem = pEffect;
        data.fMagnitude = pEffect->data.fMagnitude;
        data.fUnkFloat1 = 1.0f;
        data.eCastingSource = MagicSystem::CastingSource::CASTING_SOURCE_COUNT;
        apOther->magicTarget.AddTarget(data, false, false);
        AddTargetEvent told{};
        told.TargetID = apOther->formID;
        told.CasterID = apHim->formID;
        told.SpellID = apSpell->formID;
        told.EffectID = pEffect->pEffectSetting->formID;
        told.Magnitude = pEffect->data.fMagnitude;
        World::Get().GetRunner().Trigger(told);
    }
}

// Only the game of the player they follow knows them. They get up again a few seconds after it is over
// The game of the player they follow says that it's over, this one moves them
void DragonbornService::OnStillEnds(const NotifyRemoveSpell& acMessage) noexcept
{
    const uint32_t cStillness = FormOf(kPlugin, kStillness);
    if (cStillness == 0 || m_world.GetModSystem().GetGameId(acMessage.SpellId) != cStillness)
        return;
    TESForm* pStillness = TESForm::GetById(cStillness);
    Actor* pOther = Utils::GetByServerId<Actor>(acMessage.TargetId);
    if (!pStillness || !pOther || !pOther->GetNiNode())
        return;
    Ask<bool, Actor, TESForm*>("Actor", "DispelSpell", false, pOther, pStillness);
    spdlog::info("{:X} gets up again, the other game says it's over", pOther->formID);
}

void DragonbornService::Still(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    TESForm* pStillness = TESForm::GetById(FormOf(kPlugin, kStillness));
    ProcessLists* const pLists = ProcessLists::Get();
    if (!pStillness || !pLists)
        return;
    if (cNow < m_stillUntil && !apActor->IsDead())
    {
        for (uint32_t i = 0; i < pLists->highActorHandleArray.length; ++i)
        {
            Actor* pOther = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
            if (!pOther || pOther == apActor || pOther == PlayerCharacter::Get() || !pOther->GetNiNode() || pOther->IsDead() || pOther->IsDisabled() || pOther->GetExtension()->IsPlayer())
                continue;
            if (Far(pOther->position, glm::vec3(apActor->position.x, apActor->position.y, apActor->position.z)) > kStillWithin || !Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, pOther))
                continue;
            auto [it, isNew] = m_still.try_emplace(pOther->formID);
            if (!isNew && cNow < it->second)
                continue;
            it->second = cNow + kStillAgain;
            if (isNew)
            {
                spdlog::info("The Dragonborn stills {:X}, who follows this player", pOther->formID);
                std::lock_guard _(s_stillLock);
                s_still.insert(pOther->formID);
            }
            CastAt(apActor, pStillness->formID, pOther);
            if (auto* pSpell = Cast<MagicItem>(pStillness))
                LayStill(apActor, pOther, pSpell);
            pOther->StopCombat();
        }
        return;
    }
    if (m_still.empty())
        return;
    for (const auto& [id, again] : m_still)
        if (Actor* pOther = Cast<Actor>(TESForm::GetById(id)))
        {
            Ask<bool, Actor, TESForm*>("Actor", "DispelSpell", false, pOther, pStillness);
            RemoveSpellEvent told{};
            told.TargetId = id;
            told.SpellId = pStillness->formID;
            m_world.GetRunner().Trigger(told);
        }
    spdlog::info("{} who lay stunned get up again", m_still.size());
    m_still.clear();
    std::lock_guard _(s_stillLock);
    s_still.clear();
}

// The bolt hangs on the body it hits. Whoever looks out of that body sees nothing of it, so for them another one comes down a few steps ahead
void DragonbornService::ShowBolts() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!(m_looks & NotifyDragonborn::kWrath) || !m_bodyId || !pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
    {
        m_wasHit[0] = m_wasHit[1] = false;
        return;
    }
    auto* pSpot = m_spot ? Cast<TESObjectREFR>(TESForm::GetById(m_spot)) : nullptr;
    if (pSpot && (pSpot->IsDeleted() || pSpot->parentCell != pPlayer->parentCell || !pSpot->GetNiNode()))
    {
        static Clock::time_point s_nextMove{};
        if (Clock::now() < s_nextMove)
            return;
        s_nextMove = Clock::now() + 1s;
        if (!pSpot->IsDeleted() && pSpot->parentCell != pPlayer->parentCell)
            pSpot->MoveTo(pPlayer->parentCell, pPlayer->position);
        return;
    }
    if (!pSpot)
    {
        TESForm* pNothing = TESForm::GetById(kNothingThere);
        if (s_prey != 0x14 || !pNothing || !TESForm::GetById(FormOf(kPlugin, kBoltSeen[0])))
            return;
        pSpot = Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pPlayer, pNothing, 1, false, false);
        m_spot = pSpot ? pSpot->formID : 0;
        return;
    }
    for (int i = 0; i < 2; ++i)
    {
        TESForm* pFelt = TESForm::GetById(FormOf(kPlugin, kBoltFelt[i]));
        const bool cIsHit = pFelt && Ask<bool, Actor, TESForm*>("Actor", "HasMagicEffect", false, pPlayer, pFelt);
        if (std::exchange(m_wasHit[i], cIsHit) || !cIsHit)
            continue;
        TESForm* pBolt = TESForm::GetById(FormOf(kPlugin, kBoltSeen[i]));
        if (!pBolt)
            continue;
        NiPoint3 there = pPlayer->position;
        there.x += std::sin(pPlayer->rotation.z) * kBoltAhead;
        there.y += std::cos(pPlayer->rotation.z) * kBoltAhead;
        pSpot->MoveTo(pPlayer->parentCell, there);
        ModEffectService::PlayHere(pBolt, pSpot, false);
        ModEffectService::PlayHere(pBolt, pSpot, true);
    }
}

void DragonbornService::OnLetter(const NotifyLetter& acMessage) noexcept
{
    const uint32_t cBook = m_world.GetModSystem().GetGameId(acMessage.Book);
    if (!cBook)
        return;
    std::string text = "<font face='$HandwrittenFont'>";
    for (const char* cpText : {acMessage.Title.c_str(), "\n\n", acMessage.Text.c_str()})
    {
        for (; *cpText; ++cpText)
            text += *cpText == '<' ? "(" : *cpText == '>' ? ")" : std::string(1, *cpText); // the menu reads its own marks out of it
    }
    if ((cBook & 0xFFFFFF) >= kFirstBook) // one he wrote himself is called what he called it, a letter is just a letter
    {
        if (auto* pName = Cast<TESFullName>(TESForm::GetById(cBook)))
            pName->value.Set(acMessage.Title.c_str());
    }
    std::lock_guard _(s_lettersLock);
    s_letters[cBook] = text + "</font>";
    if (acMessage.IsNew)
        spdlog::info("A letter from the Dragonborn: {}", acMessage.Title.c_str());
}

void DragonbornService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    for (auto& thing : m_things)
        TakeAway(thing);
    m_things.clear();
    m_isHere = m_isHunting = m_isStrong = m_isMover = false;
    m_worn.clear();
    m_spells.clear();
    m_flight = {};
    m_rush = {};
    for (auto& [id, sleeper] : m_asleep)
    {
        Actor* pAnimal = Cast<Actor>(TESForm::GetById(id));
        if (!pAnimal || pAnimal->IsDead())
            continue;
        WakeUp(pAnimal, "the server is gone");
        if (sleeper.IsQuiet)
            pAnimal->SetActorValue(ActorValueInfo::kAggression, sleeper.Aggression);
    }
    {
        std::lock_guard _(s_stillLock);
        s_sleeping.clear();
    }
    m_asleep.clear();
    m_bared.clear();
    m_lulls.clear();
    m_step = {};
    m_holds = {};
    m_drill = {};
    m_hand = {};
    m_offered.clear();
    m_opens = false;
    m_sure = m_calls = 0;
    m_numb = {};
    m_try = {};
    {
        std::lock_guard _(s_betweenLock);
        s_between = {};
    }
    s_bodyId = s_carried = s_prey = s_holds = m_bodyId = 0;
    m_shot = {};
    m_hasStillLegs = m_isAbove = false;
    m_looks = m_doing = m_task = 0;
    m_thing = m_givenUp = 0;
    m_nature = -1;
    m_mercy.clear();
    {
        std::lock_guard _(s_soulLock);
        s_blows.clear();
        s_thefts.clear();
    }
    std::lock_guard _(s_lettersLock);
    s_letters.clear();
}