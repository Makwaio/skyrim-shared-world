#include <Services/BattleService.h>
#include <Services/DragonbornService.h>
#include <Services/HandsService.h>
#include <Services/NpcTalkService.h>
#include <Services/ShackleService.h>
#include <Services/SquadService.h>
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <ChatMessageTypes.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyActorTeleport.h>
#include <Messages/NotifyJoint.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifyNpcVoice.h>
#include <Messages/NotifyNpcsAway.h>
#include <Messages/NotifyVoiceText.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/RequestJoint.h>
#include <Messages/RequestNpcTalk.h>
#include <Messages/RequestVoice.h>
#include <Setting.h>
#include <Structs/VoiceCodec.h>

#include <fstream>
#include <httplib.h>
#include <set>
#include <sstream>
#include <thread>

namespace
{
Console::Setting uHelperPort{"TalkingNpcs:uHelperPort", "Port of the program on this PC that answers for NPCs (npchelper.py uses 8350). 0 turns talking NPCs off", 0u};

// Each part of it can go off while the server runs: /set TalkingNpcs:bVoices false
Console::Setting bVoices{"TalkingNpcs:bVoices", "NPCs that players talk to have a voice, not only subtitles", true};
Console::Setting bMeleeTurns{"Gameplay:bMeleeTurns", "Nobody stands inside anybody else in a fight, and everybody goes for an enemy they can reach, at most eight for one", true};
Console::Setting bQuietPlaces{"TalkingNpcs:bQuietPlaces", "NPCs can go along to smoke where nobody sees it", true};
Console::Setting bTrips{"TalkingNpcs:bTrips", "Players can send NPCs off to fetch something, fight or explore", true};
Console::Setting bSmokeAgain{"TalkingNpcs:bSmokeAgain", "NPCs whose smoking animation is cut short start it again", true};
Console::Setting bBraveFollowers{"TalkingNpcs:bBraveFollowers", "Anyone who follows a player helps in fights, also those who would run away", true};
Console::Setting bStartTalks{"TalkingNpcs:bStartTalks", "NPCs say something to players by themselves now and then", true};
Console::Setting bTalkTogether{"TalkingNpcs:bTalkTogether", "NPCs talk to each other when players are close", true};
Console::Setting bSmokeTogether{"TalkingNpcs:bSmokeTogether", "A player who shares something to smoke with an NPC smokes along", true};
Console::Setting bKillableChildren{"TalkingNpcs:bKillableChildren", "Children that no quest needs can be killed", true};
Console::Setting bLeadTheWay{"TalkingNpcs:bLeadTheWay", "NPCs can ask players to come along somewhere and walk ahead", true};
Console::Setting bGuardsGoBack{"TalkingNpcs:bGuardsGoBack", "Guards who follow a player go back to their post after a while", true};
Console::Setting bBribes{"TalkingNpcs:bBribes", "Guards who attack a player can be paid or talked into stopping, or into helping them", true};
Console::Setting bDailyLife{"TalkingNpcs:bDailyLife", "NPCs chop firewood when a town runs low and order things from the blacksmith", true};
Console::Setting bJoints{"TalkingNpcs:bJoints", "Joints and blunts stay in the mouth and can be passed on", true};
Console::Setting bGroupTalk{"TalkingNpcs:bGroupTalk", "NPCs hear everyone who stands with them and answer them together", true};
Console::Setting bReports{"TalkingNpcs:bReports", "Players can report each other to a guard, who questions and arrests them", false};
Console::Setting bPlans{"TalkingNpcs:bPlans", "NPCs can put a few simple steps together: go to someone, tell them something, come back", false};
Console::Setting bMortals{"TalkingNpcs:bMortals", "Everybody can be killed by players, except those a quest needs right now", false};
Console::Setting bHires{"TalkingNpcs:bHires", "Players can pay NPCs to follow, rob, stab or kill other NPCs", false};
Console::Setting uTalkDistance{"TalkingNpcs:uTalkDistance", "How far away someone can be whom a player looks at or calls by name and talks to, in meters (6 to 50)", 20u};
Console::Setting bTowns{"TalkingNpcs:bTowns", "Neighbours stand together against dragons and bandits, and help the players they like", true};
Console::Setting bSleepers{"TalkingNpcs:bSleepers", "NPCs in bed do not talk, and get up first when a player talks to them", true};
Console::Setting bOrders{"TalkingNpcs:bOrders", "Whoever follows a player does what they say: wait, sneak, search that chest, attack that one", true};
Console::Setting bRefusals{"TalkingNpcs:bRefusals", "Drivers, innkeepers, merchants and trainers who turned a player away for being rude don't serve them in the menu either, until they make up for it", true};
Console::Setting bFistfights{"TalkingNpcs:bFistfights", "NPCs have a fistfight with a player when both want it: no weapons, nobody dies", true};
Console::Setting bBody{"TalkingNpcs:bBody", "NPCs keep their distance, slow down, stop, come closer or go away when a player asks for it", true};
Console::Setting bRecord{"TalkingNpcs:bRecord", "The games tell the helper's record what NPCs really did after they decided something", true};
Console::Setting bTired{"TalkingNpcs:bTired", "NPCs who come along get tired: some grumble, some turn back unless a player talks them into going on. Real followers never do", true};
Console::Setting bFarTalk{"TalkingNpcs:bFarTalk", "Out in the open, with hardly anybody around, players can talk to someone up to 60 meters away whom they look at or call by name", true};
Console::Setting bOwnWords{"TalkingNpcs:bOwnWords", "The game's own greetings and side remarks stay silent for whoever is in a talk, and three minutes after it", true};
Console::Setting bHeard{"TalkingNpcs:bHeard", "NPCs remember what they and a player said in the game's own dialogue", true};
Console::Setting bWalksAlong{"TalkingNpcs:bWalksAlong", "Whoever agreed to follow a player and stays behind is walked to them", true};
Console::Setting bStaysWith{"TalkingNpcs:bStaysWith", "What a player says without a name goes to whoever they were just talking with", true};
Console::Setting bParley{"TalkingNpcs:bParley", "Whoever attacks a player hears them out once in every fight, and stops or goes on", true};
Console::Setting bDebts{"TalkingNpcs:bDebts", "Players can haggle with merchants and borrow gold from NPCs, who come to get it back", true};
Console::Setting bReacts{"TalkingNpcs:bReacts", "NPCs say something about how a player looks and what they just did", true};
Console::Setting bTies{"TalkingNpcs:bTies", "NPCs have friends and grudges, gossip about players, and now and then two of them have a fistfight", true};
Console::Setting bFightTalk{"TalkingNpcs:bFightTalk", "A hit or a fight breaks off what an NPC is saying, and they say something about that instead", true};
Console::Setting bShelter{"TalkingNpcs:bShelter", "People get out of the rain and talk about the weather", true};
Console::Setting bVisits{"TalkingNpcs:bVisits", "NPCs drop by their friends and neighbours", true};
Console::Setting bHandOver{"TalkingNpcs:bHandOver", "NPCs pick up or bring what lies on the ground when they are told to, and players can hand them things and trade", true};
Console::Setting bVisitsFar{"TalkingNpcs:bVisitsFar", "Friends of the Dragonborn really go to his farm and can be met there", true};
Console::Setting bGrief{"TalkingNpcs:bGrief", "People go to a neighbour who was killed, miss their friends and know who did it", true};
Console::Setting bCarriesDead{"TalkingNpcs:bCarriesDead", "Townspeople and guards carry the dead that lie around to where the dead of their town lie", true};
Console::Setting bShows{"TalkingNpcs:bShows", "NPCs let things fly, hop, sing and burst, race toy boats, and have dye on their hands", true};
Console::Setting bGestures{"TalkingNpcs:bGestures", "NPCs gesture while they talk, let a player talk over them, and wave when somebody they like walks off", true};
Console::Setting bListens{"TalkingNpcs:bListens", "What a player says is written down while they still speak, whoever it's meant for turns to them at once and thinks about the answer already", true};
Console::Setting bOddThings{"TalkingNpcs:bOddThings", "NPCs notice when something is wrong with somebody close by (floating, dead on their feet, twice there), and it's written down", true};
Console::Setting bSaysGoodbye{"TalkingNpcs:bSaysGoodbye", "Whoever goes along with a player leaves only after saying so, for a reason of their own, and how well a player talks counts", true};
Console::Setting bMinds{"TalkingNpcs:bMinds", "NPCs only know what they saw or were told, and pass it on to each other", true};
Console::Setting bWatcher{"TalkingNpcs:bWatcher", "The games put right what looks wrong with somebody (slides, stuck, fights their own side, ...), and the helper hears what NPCs say and do outside of a talk", true};
Console::Setting bNews{"TalkingNpcs:bNews", "NPCs hear what players have been doing", true};

Console::Setting bChests{"TalkingNpcs:bChests", "NPCs notice what players take out of their chests, wardrobes and the like, or put into them", true};

constexpr float kSees = 2800.f; // about 40 meters
constexpr float kNotices = 900.f, kNoticesSneaking = 220.f; // somebody who stands at another one's chest
constexpr uint32_t kSneaks = 1 << 9; // in the first state of an actor
constexpr auto kRummages = std::chrono::seconds(8); // everything they take in one go is one theft

uint32_t MorePartsOn() noexcept
{
    return static_cast<uint32_t>((bParley ? NotifyNpcsAway::kParley : 0) | (bHeard ? NotifyNpcsAway::kHeard : 0) | (bStaysWith ? NotifyNpcsAway::kStaysWith : 0) | (bWalksAlong ? NotifyNpcsAway::kWalksAlong : 0) | (bCarriesDead ? NotifyNpcsAway::kCarriesDead : 0) | (bGestures ? NotifyNpcsAway::kGestures : 0) | (bOddThings ? NotifyNpcsAway::kOddThings : 0) | (bSaysGoodbye ? NotifyNpcsAway::kLeavesWithWords : 0) | (bMeleeTurns ? NotifyNpcsAway::kMeleeTurns : 0) | (bWatcher ? NotifyNpcsAway::kWatcher : 0));
}

uint32_t PartsOn() noexcept
{
    return static_cast<uint32_t>((bRefusals ? NotifyNpcsAway::kRefuses : 0) | (bOwnWords ? NotifyNpcsAway::kOwnWords : 0) | (bFarTalk ? NotifyNpcsAway::kFarTalk : 0) | (bShelter ? NotifyNpcsAway::kShelter : 0) | (bVisits ? NotifyNpcsAway::kVisits : 0) | (bGrief ? NotifyNpcsAway::kGrief : 0) | (bHandOver ? NotifyNpcsAway::kHandOver : 0) | (bFightTalk ? NotifyNpcsAway::kFightTalk : 0) | (bOrders ? NotifyNpcsAway::kOrders : 0) | (bDebts ? NotifyNpcsAway::kDebts : 0) | (bReacts ? NotifyNpcsAway::kReacts : 0) | (bTies ? NotifyNpcsAway::kTies : 0) | (bTowns ? NotifyNpcsAway::kTowns : 0) | (bSleepers ? NotifyNpcsAway::kSleepers : 0) | (bStartTalks ? NotifyNpcsAway::kStartTalks : 0) | (bTalkTogether ? NotifyNpcsAway::kTalkTogether : 0) | (bSmokeTogether ? NotifyNpcsAway::kSmokeTogether : 0) |
                                 (bKillableChildren ? NotifyNpcsAway::kKillableChildren : 0) | (bLeadTheWay ? NotifyNpcsAway::kLeadTheWay : 0) | (bGuardsGoBack ? NotifyNpcsAway::kGuardsGoBack : 0) | (bBribes ? NotifyNpcsAway::kBribes : 0) | (bDailyLife ? NotifyNpcsAway::kDailyLife : 0) | (bJoints ? NotifyNpcsAway::kJoints : 0) |
                                 (bReports ? NotifyNpcsAway::kReports : 0) | (bPlans ? NotifyNpcsAway::kPlans : 0) | (bMortals ? NotifyNpcsAway::kMortals : 0) | (bHires ? NotifyNpcsAway::kHires : 0) |
                                 (bQuietPlaces ? NotifyNpcsAway::kQuietPlaces : 0) | (bTrips ? NotifyNpcsAway::kTrips : 0) | (bSmokeAgain ? NotifyNpcsAway::kSmokeAgain : 0) | (bVoices ? NotifyNpcsAway::kVoices : 0) |
                                (bBraveFollowers ? NotifyNpcsAway::kBraveFollowers : 0));
}

constexpr uint32_t kMaxWaiting = 2;
constexpr size_t kMaxText = 500;
constexpr uint32_t kMostGold = 200;
constexpr uint32_t kMostLoot = 600;
constexpr uint32_t kMostBribe = 3000;
constexpr uint32_t kMostFee = 5000;
constexpr float kTriesFor = 3.f; // days that someone who was hired to kill waits for a good moment
constexpr auto kWorksAgain = 15s; // anywhere
constexpr auto kFightsAgain = 5s;  // two games may both notice it
constexpr auto kSaysGoodbye = 12s;
constexpr auto kPassesAgain = 1s;   // the same player's game
constexpr float kStandsWith = 700.f;  // ten meters: part of the same conversation
constexpr uint32_t kMostFine = 1000;
constexpr float kGoesAfter = 7000.f; // a hundred meters: how far away a guard goes to question someone
constexpr auto kOddAgain = 20s;       // whether something odd next to a player is worth a word
constexpr auto kLooksAgain = 10s;     // whether a guard who sees a player is looking for them
constexpr float kArmsLength = 600.f; // with some room, positions are a moment old
constexpr auto kStartsAgain = 240s; // the same NPC, with any player
constexpr auto kChatsAgain = 40s;    // anywhere
constexpr float kByeClose = 400.f, kByeAway = 620.f; // units between the two, before and after a player walks off
constexpr float kRepeatsBack = 1200.f; // the world is saved every few minutes, after that nobody has them hidden
constexpr size_t kVoiceChunk = 32 * 1024;
constexpr size_t kMaxVoice = VoiceCodec::kRate * 21; // the longest a game sends is 20 seconds

std::string Cut(const String& acText, size_t aMax) noexcept
{
    size_t size = std::min(acText.size(), aMax);
    while (size && size < acText.size() && (static_cast<uint8_t>(acText[size]) & 0xC0) == 0x80)
        --size; // not half a letter
    return std::string(acText.c_str(), size);
}

std::string FromBase64(const std::string& acText) noexcept
{
    static constexpr char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(acText.size() / 4 * 3);
    uint32_t bits = 0;
    int count = 0;
    for (const char c : acText)
    {
        const char* cpAt = c ? std::strchr(kLetters, c) : nullptr;
        if (!cpAt)
            break;
        bits = (bits << 6) | static_cast<uint32_t>(cpAt - kLetters);
        if ((count += 6) >= 8)
            out.push_back(static_cast<char>((bits >> (count -= 8)) & 0xFF));
    }
    return out;
}

bool HasWord(const String& acList, const char* acpWord) noexcept
{
    const std::string cList = "," + std::string(acList.c_str()) + ",";
    return cList.find(fmt::format(",{},", acpWord)) != std::string::npos;
}

std::vector<std::string> Split(const std::string& acText, char aBy) noexcept
{
    std::vector<std::string> parts;
    std::istringstream stream(acText);
    for (std::string part; std::getline(stream, part, aBy);)
        parts.push_back(part);
    return parts;
}

// "@x,y,z": a spot on Skyrim's map, for a place anywhere on it
bool IsSpot(const std::string& acText) noexcept
{
    float x = 0.f, y = 0.f, z = 0.f;
    char rest = 0;
    return std::sscanf(acText.c_str(), "@%f,%f,%f%c", &x, &y, &z, &rest) == 3 && std::abs(x) < 250000.f && std::abs(y) < 250000.f && std::abs(z) < 100000.f;
}

// "plan 123 to:Hulda|tell:Hulda|wait:20": nothing but these steps, a few of them, and none that takes long
bool IsPlan(const std::string& acAction) noexcept
{
    uint32_t id = 0;
    int at = 0;
    if (acAction.size() > 500 || std::sscanf(acAction.c_str(), "plan %u %n", &id, &at) != 1 || !at)
        return false;
    const auto cSteps = Split(acAction.substr(at), '|');
    return !cSteps.empty() && cSteps.size() <= 8 &&
           std::all_of(
               cSteps.begin(), cSteps.end(),
               [](const std::string& acStep)
               {
                   const auto cColon = acStep.find(':');
                   const std::string cVerb = acStep.substr(0, cColon), cRest = cColon == std::string::npos ? std::string() : acStep.substr(cColon + 1);
                   uint32_t number = 0;
                   char rest = 0;
                   if (cVerb == "say" || cVerb == "give")
                       return cRest.empty();
                   if (cVerb == "to" || cVerb == "tell" || cVerb == "call")
                       return !cRest.empty() && cRest.size() <= 64;
                   if (cVerb == "go")
                       return IsSpot(cRest) || std::sscanf(cRest.c_str(), "%x%c", &number, &rest) == 1 && number && number < 0x05000000;
                   if (cVerb == "rob" || cVerb == "stab" || cVerb == "kill" || cVerb == "flee")
                       return bHires && !cRest.empty() && cRest.size() <= 64 && cRest[0] != '@' && cRest[0] != '#';
                   if (cVerb == "follow" || (cVerb == "shadow" && bHires))
                   {
                       const auto cLast = cRest.rfind(':');
                       return cLast != std::string::npos && cLast && cLast <= 64 && std::sscanf(cRest.c_str() + cLast + 1, "%u%c", &number, &rest) == 1 && number <= 300;
                   }
                   return (cVerb == "wait" || cVerb == "guard") && std::sscanf(cRest.c_str(), "%u%c", &number, &rest) == 1 && number <= 300;
               });
}

// "order loot treasure chest": plain words, the game looks for what they mean
bool IsOrder(const std::string& acAction) noexcept
{
    static const std::set<std::string> s_alone{"wait", "come", "sneak", "stand", "back"}, s_withWords{"loot", "attack", "pick"};
    const std::string cOrder = acAction.substr(6);
    const auto cSpace = cOrder.find(' ');
    if (cSpace == std::string::npos)
        return s_alone.count(cOrder) || s_withWords.count(cOrder);
    return s_withWords.count(cOrder.substr(0, cSpace)) && cOrder.size() <= 60 && std::all_of(cOrder.begin(), cOrder.end(), [](const char c) { return (c >= 'a' && c <= 'z') || c == ' ' || c == '-' || c == '\''; });
}

// "play wave", "play kneel 30": a movement by its name, the games know which one that is (kGestures in the client). The number: for how many seconds
// The same words as in the client's NpcTalkService.cpp
bool AsksToYield(const std::string& acText) noexcept
{
    static constexpr const char* s_calls[] = {"surrender", "give up", "give yourself up", "yield", "drop your", "drop the", "drop weapon", "throw down", "lay down", "put down", "you've lost", "you have lost", "it's over", "on your knees", "let you live", "spare you", "no need to die", "have to die"};
    std::string text = acText;
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char aChar) { return static_cast<char>(std::tolower(aChar)); });
    return std::any_of(std::begin(s_calls), std::end(s_calls), [&](const char* acpCall) { return text.find(acpCall) != std::string::npos; });
}

bool IsGesture(const std::string& acAction) noexcept
{
    static const std::set<std::string> s_names{"talk", "angry", "happy", "shake", "laugh", "wave", "come", "point", "far", "salute", "nervous", "think", "brow", "scratch", "behind", "clap", "mock", "give", "take", "pick", "kneel", "pray", "grave", "study",
                                               "drink", "eat", "bow", "warm", "look", "ground", "book", "note", "hoe", "sweep", "lute", "flute", "drum", "dance", "cough", "surrender", "call", "bless", "away", "stop", "lean",
                                               "yes", "no", "cheer", "attention", "horizon", "arms", "sell", "hurt", "gawk"};
    char name[17]{}, rest = 0;
    uint32_t seconds = 0;
    const int cRead = std::sscanf(acAction.c_str(), "play %16[a-z] %u%c", name, &seconds, &rest);
    return bGestures && (cRead == 1 || cRead == 2) && s_names.count(name) && seconds <= 900 && acAction.size() <= 26;
}

// "fly ..." and "dye ...": what the games show around somebody (NpcShows in the client). Only numbers and a few letters
bool IsShow(const std::string& acAction) noexcept
{
    return bShows && acAction.size() <= 1500 && (acAction.rfind("fly ", 0) == 0 || acAction.rfind("march ", 0) == 0 || acAction.rfind("dye ", 0) == 0 || acAction == "serves 1" || acAction == "serves 0" || acAction == "trail 1" || acAction == "trail 0" || acAction == "seat 1" || acAction == "seat 0") && std::all_of(acAction.begin(), acAction.end(), [](unsigned char aChar) { return std::isalnum(aChar) || aChar == ' ' || aChar == ',' || aChar == ';' || aChar == '.' || aChar == '-'; });
}

// The helper only proposes, this is what an NPC can do at all. Children do nothing of the kind, whatever the AI says.
bool IsAllowed(const std::string& acAction, bool aIsChild, bool aIsGuard, bool aIsAttacking) noexcept
{
    static const std::set<std::string> s_kinds{"joint", "blunt", "bong", "gourd pipe", "long pipe", "bone pipe"};
    if (aIsChild)
        return false;
    if (acAction.rfind("play ", 0) == 0)
        return IsGesture(acAction);
    if (acAction.rfind("bye ", 0) == 0) // when the player walks off
        return IsGesture("play " + acAction.substr(4));
    if (acAction == "quiet")
        return bGestures;
    if (acAction == "takehand" || acAction == "letgo") // of the player they talk to
        return !aIsAttacking;
    // Small jobs: paid by hand, and what they asked for goes to them
    uint32_t item = 0, count = 0, gold = 0;
    char rest = 0;
    if (std::sscanf(acAction.c_str(), "paid %u%c", &gold, &rest) == 1)
        return gold <= kMostGold;
    if (std::sscanf(acAction.c_str(), "truce %u%c", &gold, &rest) == 1 || std::sscanf(acAction.c_str(), "side %u%c", &gold, &rest) == 1)
        return aIsAttacking && gold <= kMostBribe && (aIsGuard ? bBribes : bParley && acAction[0] == 't'); // only guards change sides
    if (std::sscanf(acAction.c_str(), "listen %u%c", &count, &rest) == 1)
        return bParley && aIsAttacking && count && count <= 30;
    if (acAction == "goon")
        return bParley && aIsAttacking;
    if (std::sscanf(acAction.c_str(), "hush %u%c", &gold, &rest) == 1)
        return bReports && aIsGuard && !aIsAttacking && gold <= kMostBribe;
    if (std::sscanf(acAction.c_str(), "arrest %u%c", &gold, &rest) == 1)
        return bReports && aIsGuard && gold <= kMostFine;
    if (acAction == "law pay" || acAction == "law jail" || acAction == "law fight") // the player gave themselves up, and said how it ends
        return bReports && aIsGuard;
    if (acAction == "clear" || acAction.rfind("question ", 0) == 0)
        return bReports && aIsGuard && acAction.size() <= 80;
    if (acAction == "irons")
        return bReports && aIsGuard && !aIsAttacking;
    if (acAction == "steel warn" || acAction == "steel hold" || acAction == "steel free" || acAction == "steel jail") // OnTalk has looked whose man it is
        return bReports && !aIsAttacking;
    if (acAction == "calloff")
        return bReports && aIsGuard;
    if (acAction.rfind("plan ", 0) == 0)
        return (bPlans || bHires) && IsPlan(acAction);
    if (std::sscanf(acAction.c_str(), "hire %u%c", &gold, &rest) == 1 || std::sscanf(acAction.c_str(), "refund %u%c", &gold, &rest) == 1)
        return bHires && gold && gold <= kMostFee;
    if (std::sscanf(acAction.c_str(), "lend %u%c", &gold, &rest) == 1)
        return bDebts && gold && gold <= kMostLoot;
    if (std::sscanf(acAction.c_str(), "repay %u%c", &gold, &rest) == 1)
        return bDebts && gold && gold <= 2 * kMostLoot;
    if (std::sscanf(acAction.c_str(), "deal %u%c", &count, &rest) == 1)
        return bDebts && count && count <= 25;
    if (acAction == "goods") // the trade window, for whoever asked
        return !aIsAttacking;
    if (acAction == "refuse" || acAction == "serve")
        return bRefusals;
    if (std::sscanf(acAction.c_str(), "refuses %x%c", &item, &rest) == 1)
        return bRefusals && item < 0x05000000;
    if (acAction == "fists")
        return bFistfights;
    if (acAction == "tired grumble" || acAction == "tired turn" || acAction == "tired leave")
        return bTired;
    if (acAction.rfind("part says ", 0) == 0 || acAction.rfind("part goes ", 0) == 0)
        return bSaysGoodbye && acAction.size() < 600;
    if (acAction.rfind("body ", 0) == 0)
    {
        static const std::set<std::string> s_ways{"space", "far", "closer", "walk", "run", "normal", "wait", "away", "look", "sit", "stand", "sheathe", "draw", "free"};
        return bBody && s_ways.count(acAction.substr(5));
    }
    if (std::sscanf(acAction.c_str(), "owes %x %u%c", &item, &gold, &rest) == 2)
        return bDebts && item < 0x05000000 && gold <= 2 * kMostLoot;
    if (acAction == "offer" || acAction == "took" || acAction == "giveback")
        return bHandOver;
    if (std::sscanf(acAction.c_str(), "wear %x%c", &item, &rest) == 1)
        return bHandOver && item && item < 0x05000000;
    if (std::sscanf(acAction.c_str(), "hand %x %u %u%c", &item, &count, &gold, &rest) == 3)
        return bHandOver && item && count && count <= (item == 0xF ? 5000u : 200u) && gold <= kMostLoot;
    if (acAction.rfind("pickup ", 0) == 0 || acAction.rfind("fetch ", 0) == 0)
    {
        char kind = 0; // a shared drop, something that was always there, or only in the game of the player who asked
        const bool cIsOne = std::sscanf(acAction.c_str() + acAction.find(' '), " %c%8x%c", &kind, &item, &rest) == 3 && rest == ' ' && item && (kind == 'd' || kind == 'r' || kind == 'n');
        return bHandOver && cIsOne && acAction.size() <= 70 && std::all_of(acAction.begin(), acAction.end(), [](const char c) { return c >= ' ' && c < 127; });
    }
    if (std::sscanf(acAction.c_str(), "where %x%c", &item, &rest) == 1)
        return bHires && item && item < 0x05000000;
    if (acAction.rfind("strike ", 0) == 0)
    {
        char plugin[33]{};
        return bHires && std::sscanf(acAction.c_str(), "strike %32[a-z.]:%6x %u%c", plugin, &item, &count, &rest) == 3 && item && count && count <= 48;
    }
    if (std::sscanf(acAction.c_str(), "work %x%c", &item, &rest) == 1)
        return bDailyLife && item && item < 0x05000000;
    if (std::sscanf(acAction.c_str(), "got %x %u%c", &item, &count, &rest) == 2)
        return bDailyLife && item && item < 0x800000 && count == 1;
    if (acAction.rfind("lead @", 0) == 0)
        return IsSpot(acAction.substr(5));
    if (std::sscanf(acAction.c_str(), "lead %x%c", &item, &rest) == 1)
        return item && item < 0x05000000;
    if (std::sscanf(acAction.c_str(), "leave %u%c", &count, &rest) == 1)
        return count && count <= 24;
    if (std::sscanf(acAction.c_str(), "loot %x %u %u%c", &item, &count, &gold, &rest) == 3)
        return item < 0x800000 && count <= 20 && gold <= kMostLoot;
    if (std::sscanf(acAction.c_str(), "trade %x %u %u%c", &item, &count, &gold, &rest) == 3)
        return item && item < 0x800000 && count && count <= 20 && gold <= kMostGold;
    if (acAction.rfind("order ", 0) == 0)
        return bOrders && IsOrder(acAction);
    if (int likes = 0; std::sscanf(acAction.c_str(), "feels %d%c", &likes, &rest) == 1)
        return bTowns && likes >= -100 && likes <= 100;
    if (acAction.rfind("visit ", 0) == 0)
        return bVisits && acAction.size() > 6 && acAction.size() <= 70;
    if (acAction == "puff joint" || acAction == "puff blunt")
        return bJoints;
    for (const std::string cWhose : {"smoke theirs ", "smoke own ", "take "})
    {
        if (acAction.rfind(cWhose, 0) == 0)
            return s_kinds.count(acAction.substr(cWhose.size())) != 0;
    }
    return acAction == "follow" || acAction == "come" || acAction == "stay" || acAction == "fight" || (acAction == "arrest" && aIsGuard);
}

// The games know each other's players by number. A step to someone who left becomes a moment of waiting.
std::string WithNumbers(World& aWorld, const std::string& acPlan) noexcept
{
    const auto cStart = acPlan.find(' ', 5) + 1;
    std::string out = acPlan.substr(0, cStart);
    for (const auto& step : Split(acPlan.substr(cStart), '|'))
    {
        std::string now = step;
        if (const auto cAt = step.find(":@"); cAt != std::string::npos && step.rfind("go:", 0) != 0) // "go:@x,y,z" is a spot, not a player
        {
            const bool cHasEnd = step.rfind("follow:", 0) == 0;
            const auto cEnd = cHasEnd ? step.rfind(':') : step.size();
            const Player* pPlayer = aWorld.GetPlayerManager().GetByUsername(String(step.substr(cAt + 2, cEnd - cAt - 2).c_str()));
            now = pPlayer && pPlayer->GetCharacter() ? fmt::format("{}:#{}{}", step.substr(0, cAt), World::ToInteger(*pPlayer->GetCharacter()), step.substr(cEnd)) : "wait:1";
        }
        out += (out.size() == cStart ? "" : "|") + now;
    }
    return out;
}

// After a talk between two NPCs: only what belongs to daily life
void GoesOnTo(uint32_t aServerId, const std::string& acAction, World* apWorld = nullptr, uint32_t aPlayerServerId = 0) noexcept
{
    const bool cIsPlan = apWorld && acAction.rfind("plan ", 0) == 0; // or what one of them asked the other to do
    if ((!cIsPlan && acAction.rfind("work ", 0) != 0 && acAction.rfind("got ", 0) != 0) || !IsAllowed(acAction, false, false, false))
        return;
    spdlog::info("{} goes on to {}", aServerId, acAction);
    NotifyNpcTalk act{};
    act.ServerId = aServerId;
    act.PlayerServerId = aPlayerServerId;
    act.Action = cIsPlan ? WithNumbers(*apWorld, acAction).c_str() : acAction.c_str();
    GameServer::Get()->SendToPlayersInRange(act, static_cast<entt::entity>(aServerId));
}
} // namespace

uint16_t NpcTalkService::HelperPort() noexcept
{
    return uHelperPort.value_as<uint16_t>();
}

NpcTalkService::NpcTalkService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_talkConnection = aDispatcher.sink<PacketEvent<RequestNpcTalk>>().connect<&NpcTalkService::OnTalk>(this);
    m_voiceConnection = aDispatcher.sink<PacketEvent<RequestVoice>>().connect<&NpcTalkService::OnVoice>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&NpcTalkService::OnUpdate>(this);
    m_deathConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&NpcTalkService::OnDeath>(this);
    m_chestConnection = aDispatcher.sink<PacketEvent<RequestInventoryChanges>>().connect<&NpcTalkService::OnChest>(this);
    m_actionConnection = aDispatcher.sink<PacketEvent<RequestActionEvents>>().connect<&NpcTalkService::OnActions>(this);
    m_jointConnection = aDispatcher.sink<PacketEvent<RequestJoint>>().connect<&NpcTalkService::OnJoint>(this);
}

// Only from someone of the sender's own game, to someone who stands next to them. Everyone around hears about it at once.
void NpcTalkService::OnJoint(const PacketEvent<RequestJoint>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    Player* pPlayer = acMessage.pPlayer;
    auto& store = m_world.GetWorldStoreService();
    if (!bJoints || packet.FromId == packet.ToId || !pPlayer->GetCharacter() || (store.IsEnabled() && !store.IsInWorld(pPlayer)))
        return;

    const auto cFrom = static_cast<entt::entity>(packet.FromId), cTo = static_cast<entt::entity>(packet.ToId);
    for (const auto cEntity : {cFrom, cTo})
    {
        if (!m_world.valid(cEntity) || !m_world.all_of<CharacterComponent, CellIdComponent, MovementComponent, OwnerComponent>(cEntity) || m_world.get<CharacterComponent>(cEntity).IsDead() ||
            !m_world.get<CellIdComponent>(cEntity).IsInRange(pPlayer->GetCellComponent(), false))
            return;
    }
    if (m_world.get<OwnerComponent>(cFrom).GetOwner() != pPlayer || glm::distance(m_world.get<MovementComponent>(cFrom).Position, m_world.get<MovementComponent>(cTo).Position) > kArmsLength)
        return;

    const auto cNow = std::chrono::steady_clock::now();
    auto& next = m_nextJoint[pPlayer->GetConnectionId()];
    if (cNow < next)
        return;
    next = cNow + kPassesAgain;

    NotifyJoint notify{};
    notify.FromId = packet.FromId;
    notify.ToId = packet.ToId;
    notify.Form = packet.Form;
    notify.Seconds = std::clamp(packet.Seconds, 10u, 300u);
    spdlog::info("{} hands a joint to {}, from the game of {}", packet.FromId, packet.ToId, pPlayer->GetUsername().c_str());
    GameServer::Get()->SendToPlayersInRange(notify, cFrom);
}
void NpcTalkService::OnTalk(const PacketEvent<RequestNpcTalk>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    Player* pPlayer = acMessage.pPlayer;
    const auto cPort = uHelperPort.value_as<uint16_t>();
    if (!cPort || packet.Text.empty() || packet.Name.empty())
        return;

    auto& store = m_world.GetWorldStoreService();
    if (!pPlayer->GetCharacter() || (store.IsEnabled() && !store.IsInWorld(pPlayer)))
        return;

    const auto cEntity = static_cast<entt::entity>(packet.ServerId);
    if (!m_world.valid(cEntity))
        return;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(cEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(cEntity);
    if (!pCharacter || pCharacter->IsPlayer() || pCharacter->IsDead() || !pCell || !pCell->IsInRange(pPlayer->GetCellComponent(), false))
        return;
    // What they saw and heard around them (NpcThere.inl), said right before somebody talks to them: it goes along with that talk
    if (packet.IsEvent && std::string(packet.Text.c_str()).rfind("there:", 0) == 0)
    {
        if (bHeard && !packet.OtherId)
        {
            if (m_there.size() > 200)
                m_there.clear();
            m_there[packet.ServerId] = Cut(String(packet.Text.c_str() + 6), 1000);
        }
        return;
    }
    // Somebody sees this player in an enemy's uniform, NpcColors.inl: "colors:<what> <side> <whose>"
    if (packet.IsEvent && std::string(packet.Text.c_str()).rfind("colors:", 0) == 0)
    {
        const std::string cText(packet.Text.c_str());
        const auto cLast = cText.rfind(' '), cFirst = cLast == std::string::npos || !cLast ? std::string::npos : cText.rfind(' ', cLast - 1);
        if (cFirst == std::string::npos || packet.OtherId)
            return;
        auto& battles = m_world.ctx().at<BattleService>();
        const auto cSide = static_cast<uint8_t>(std::min(std::strtoul(cText.c_str() + cFirst + 1, nullptr, 10), 255ul)), cWhose = static_cast<uint8_t>(BattleSide::Find(std::string_view(cText).substr(cLast + 1)));
        if (!battles.MindsColors(pPlayer, cSide, cWhose))
            return;
        const bool cIsStill = cText.rfind("colors:still", 0) == 0;
        if (cIsStill || cText.rfind("colors:foe", 0) == 0)
            battles.SawColors(pPlayer, cSide, cWhose);
        if (cIsStill)
            return;
    }
    // For their memory alone: what they said outside of a talk, what the watcher put right (NpcWatchService in the games), and what the game
    // couldn't let them do. Also in the middle of a battle
    const std::string cStarts = packet.IsEvent ? std::string(packet.Text.c_str()).substr(0, 8) : std::string();
    const bool cIsSaid = cStarts.rfind("said:", 0) == 0 || cStarts.rfind("watched:", 0) == 0, cIsRefused = cStarts.rfind("refused:", 0) == 0;
    if ((cIsSaid || cIsRefused) && (!bWatcher || packet.OtherId))
        return;
    if (!cIsSaid && !cIsRefused && (packet.IsEvent || packet.OtherId || !AsksToYield(packet.Text.c_str())) && m_world.ctx().at<BattleService>().IsBusy(cEntity) &&
        (packet.IsEvent || packet.OtherId || !m_world.ctx().at<BattleService>().HearsRival(cEntity))) // an enemy commander who isn't out to attack
        return; // no time for a word, unless a player tells them to give up

    const bool cIsChild = HasWord(packet.Traits, "child"), cIsGuard = HasWord(packet.Traits, "guard");
    if (cIsChild && (packet.IsEvent || packet.OtherId))
        return;

    // They knelt at a body in town and take it away. Not a talk
    if (const std::string cText(packet.Text.c_str()); packet.IsEvent && cText.rfind("carry:", 0) == 0)
    {
        if (bCarriesDead)
            m_world.GetWorldMemoryService().CarryAway(static_cast<entt::entity>(std::strtoul(cText.c_str() + 6, nullptr, 10)), cEntity);
        return;
    }

    // Not said by anyone: the game asks whether there is something to do. Typed text is never an event.
    const bool cIsDaily = packet.IsEvent && std::string(packet.Text.c_str()).rfind("daily:", 0) == 0;
    if (cIsDaily && !bDailyLife)
        return;
    // A guard sees this player, or an NPC has come to a step of what they set out to do
    const bool cIsWatch = packet.IsEvent && packet.Text == "watch:";
    const bool cIsStep = packet.IsEvent && std::string(packet.Text.c_str()).rfind("plan:", 0) == 0;
    // How a dirty job went, and what this game knows about someone who was followed
    const bool cIsDeed = packet.IsEvent && std::string(packet.Text.c_str()).rfind("deed:", 0) == 0;
    const bool cIsWhere = packet.IsEvent && std::string(packet.Text.c_str()).rfind("where:", 0) == 0;
    if ((cIsWatch && (!bReports || !cIsGuard || packet.OtherId)) || (cIsStep && !bPlans && !bHires) || ((cIsDeed || cIsWhere) && (!bHires || packet.OtherId)))
        return;
    // Whether anybody waits for money from this player
    const bool cIsDebts = packet.IsEvent && packet.Text == "debts:";
    if (cIsDebts && (!bDebts || packet.OtherId))
        return;
    // Somebody hits them, or a fight breaks out
    const bool cIsFight = packet.IsEvent && std::string(packet.Text.c_str()).rfind("fight:", 0) == 0;
    if (cIsFight)
    {
        const auto cAt = std::chrono::steady_clock::now();
        if (!bFightTalk || packet.OtherId)
            return;
        if (const auto it = m_foughtAt.find(packet.ServerId); it != m_foughtAt.end() && cAt - it->second < kFightsAgain)
            return;
        m_foughtAt[packet.ServerId] = cAt;
        ++m_rounds[packet.ServerId];
        m_answers.erase(packet.ServerId);
        NotifyNpcTalk cut{};
        cut.ServerId = packet.ServerId;
        cut.PlayerServerId = World::ToInteger(*pPlayer->GetCharacter());
        cut.Action = "cut";
        GameServer::Get()->SendToPlayersInRange(cut, cEntity);
    }
    // Said in the game's own dialogue: they know this player's name now
    const bool cIsNamed = packet.IsEvent && packet.Text == "named:";
    if (cIsNamed && packet.OtherId)
        return;
    // What became of something they decided, for the record
    const bool cIsDid = packet.IsEvent && std::string(packet.Text.c_str()).rfind("did:", 0) == 0;
    if (cIsDid && (!bRecord || packet.OtherId))
        return;
    // What was said in the game's own dialogue
    const bool cIsHeard = packet.IsEvent && std::string(packet.Text.c_str()).rfind("heard:", 0) == 0;
    if (cIsHeard && (!bHeard || packet.OtherId))
        return;
    // How long somebody has been on the road with this player
    const bool cIsTired = packet.IsEvent && std::string(packet.Text.c_str()).rfind("tired:", 0) == 0;
    if (cIsTired && ((!bTired && !bSaysGoodbye) || packet.OtherId))
        return;
    // Something is wrong with somebody they see. The helper has the words, and writes it down
    const bool cIsOdd = packet.IsEvent && std::string(packet.Text.c_str()).rfind("odd:", 0) == 0;
    if (cIsOdd && (!bOddThings || packet.OtherId))
        return;
    // They hold the key and speak. No answer yet, but whoever it's meant for turns to them, and the helper gets ready
    const bool cIsListen = packet.IsEvent && packet.Text == "listen:";
    if (cIsListen && (!bListens || packet.OtherId))
        return;
    // A patrol and a player with a weapon out. Nobody minds one of their own, and enemies don't talk about it
    const bool cIsSteel = packet.IsEvent && std::string(packet.Text.c_str()).rfind("steel:", 0) == 0;
    std::string stands;
    if (cIsSteel)
    {
        auto& battles = m_world.ctx().at<BattleService>();
        const auto cSide = battles.ActsFor(cEntity);
        if (!bReports || packet.OtherId || !cSide || !ShackleService::IsOn())
            return;
        std::string login = store.AccountOf(pPlayer);
        if (login.empty())
            login = pPlayer->GetUsername().c_str();
        std::transform(login.begin(), login.end(), login.begin(), [](unsigned char aChar) { return static_cast<char>(std::tolower(aChar)); });
        const int cSworn = battles.SwornTo(login);
        const auto cIs = cSworn < 0 ? War::Relation::kNeutral : battles.GetWar().GetRelation(static_cast<uint8_t>(cSworn), *cSide);
        if (std::string(packet.Text.c_str()).rfind("steel:warn", 0) == 0 && (cSworn == *cSide || cIs == War::Relation::kEnemy))
            return;
        stands = cSworn == *cSide ? "own" : cIs == War::Relation::kAlly ? "ally" : "neutral";
    }
    const bool cIsQuiet = cIsSaid || cIsRefused || cIsListen || cIsOdd || cIsHeard || cIsTired || cIsDid || cIsNamed || cIsDebts || cIsDaily || cIsWatch || cIsStep || cIsDeed || cIsWhere;

    const auto cNow = std::chrono::steady_clock::now();
    const auto cIsBusy = [&](uint32_t aId) { return m_answers.count(aId) || std::any_of(m_chats.begin(), m_chats.end(), [&](const auto& acChat) { return acChat.first == aId || acChat.second.OtherId == aId; }); };
    if (packet.OtherId)
    {
        const auto cOther = static_cast<entt::entity>(packet.OtherId);
        if ((!bTalkTogether && !cIsQuiet) || packet.OtherId == packet.ServerId || packet.OtherName.empty() || HasWord(packet.OtherTraits, "child") || (cNow < m_nextChat && !cIsQuiet) || cIsBusy(packet.ServerId) || cIsBusy(packet.OtherId) || !IsAlive(packet.OtherId) ||
            !m_world.get<CellIdComponent>(cOther).IsInRange(pPlayer->GetCellComponent(), false))
            return;
        m_nextChat = cNow + kChatsAgain;
    }
    else if (cIsDaily)
    {
        if (cNow < m_nextDaily || cIsBusy(packet.ServerId))
            return;
        m_nextDaily = cNow + kWorksAgain;
    }
    else if (cIsWatch)
    {
        auto& next = m_nextWatch[pPlayer->GetConnectionId()];
        if (cNow < next || cIsBusy(packet.ServerId))
            return;
        next = cNow + kLooksAgain;
    }
    else if (cIsOdd)
    {
        auto& next = m_nextOdd[pPlayer->GetConnectionId()];
        if (cNow < next || cIsBusy(packet.ServerId))
            return;
        next = cNow + kOddAgain;
    }
    else if (cIsDebts || cIsTired)
    {
        if (cIsBusy(packet.ServerId))
            return;
    }
    else if (cIsSaid || cIsRefused || cIsWhere || cIsNamed || cIsDid || cIsHeard || cIsListen) // comes right after the question, or needs no answer
    {
    }
    else if (cIsStep || cIsDeed)
    {
        if (cIsBusy(packet.ServerId))
            return;
    }
    else if (packet.IsFirst)
    {
        const auto it = m_startedAt.find(packet.ServerId);
        if (!bStartTalks || cIsBusy(packet.ServerId) || (it != m_startedAt.end() && cNow - it->second < kStartsAgain))
            return;
        m_startedAt[packet.ServerId] = cNow;
    }
    else // a player comes first
    {
        m_byes.erase(packet.ServerId);
        std::erase_if(
            m_chats,
            [&](const auto& acChat)
            {
                if (acChat.first != packet.ServerId && acChat.second.OtherId != packet.ServerId)
                    return false;
                for (const auto& line : acChat.second.Lines) // what they came for is theirs all the same
                {
                    if (line.rfind("!got ", 0) == 0 && IsAlive(acChat.first))
                        GoesOnTo(acChat.first, line.substr(1));
                }
                return true;
            });
    }

    auto& waiting = m_waiting[pPlayer->GetConnectionId()];
    if (!cIsFight && !cIsSaid && waiting >= (packet.OtherId || packet.IsFirst ? 1 : kMaxWaiting))
        return;

    // The same NPC in every run of the server: server ids and mod numbers change, plugin names don't
    std::string key = fmt::format("temp{:x}", packet.ServerId), mod;
    if (const auto* pForm = m_world.try_get<FormIdComponent>(cEntity); pForm && WorldFiles::ModIdToName(m_world, pForm->Id.ModId, mod))
        key = fmt::format("{}_{:x}", mod, pForm->Id.BaseId);
    // Soldiers and commanders of the war keep their memory over their bodies (1/1/2027 18:00)
    auto& war = m_world.ctx().at<BattleService>();
    if (const std::string cOwn = war.TalkKeyOf(cEntity); !cOwn.empty())
        key = cOwn;
    if (!cIsQuiet && !packet.IsEvent && !packet.IsFirst && !packet.OtherId)
        war.WasSpokenTo(cEntity);
    const std::string cRival = cIsQuiet || packet.OtherId ? std::string() : war.RivalTraitOf(cEntity, pPlayer); // as it was before this talk
    if (!cIsQuiet && !packet.IsEvent && !packet.IsFirst && !packet.OtherId)
        war.RivalDoes(cEntity, pPlayer, "talk");

    const auto& calendar = m_world.GetCalendarService();
    const auto [cHour, cMinute] = calendar.GetTime();
    const auto [cDay, cMonth, cYear] = calendar.GetDate();
    const auto cWorld = store.WorldDir().u8string();
    const std::string cLedBy = m_world.ctx().at<SquadService>().TraitOf(packet.ServerId);

    httplib::Params params{
        {"world", std::string(cWorld.begin(), cWorld.end())},
        {"key", key},
        {"npc", Cut(packet.Name, 64)},
        {"race", Cut(packet.Race, 64)},
        {"sex", packet.IsFemale ? "female" : "male"},
        {"combat", packet.IsFighting ? "1" : "0"},
        {"player", Cut(pPlayer->GetUsername(), 64)},
        {"player_race", Cut(packet.PlayerRace, 64)},
        {"player_sex", packet.IsPlayerFemale ? "female" : "male"},
        {"place", Cut(packet.Place, 128)},
        {"nearby", Cut(packet.Nearby, 256)},
        {"traits", cRival + Cut(packet.Traits, 2048) + (cLedBy.empty() ? "" : "," + cLedBy)},
        {"carries", cIsChild ? std::string() : Cut(packet.Carries, 128)},
        {"event", packet.IsEvent ? "1" : "0"},
        {"places", cIsChild ? std::string() : Cut(packet.Places, 512)},
        {"has", cIsChild ? std::string() : Cut(packet.Has, 4000)},
        {"voice", bVoices ? "1" : "0"},
        {"days", fmt::format("{:.3f}", calendar.GetDays())},
        {"hour", std::to_string(cHour)},
        {"minute", std::to_string(cMinute)},
        {"day", std::to_string(cDay)},
        {"month", std::to_string(cMonth + 1)},
        {"text", Cut(packet.Text, kMaxText)},
        {"first", packet.IsFirst ? "1" : "0"},
        {"news", bNews ? "1" : "0"},
        {"daily", bDailyLife ? "1" : "0"},
        {"reports", bReports ? "1" : "0"},
        {"plans", bPlans ? "1" : "0"},
        {"ties", bTies ? "1" : "0"},
        {"hires", bHires ? "1" : "0"},
        {"towns", bTowns ? "1" : "0"},
        {"debts", bDebts ? "1" : "0"},
        {"parley", bParley ? "1" : "0"},
        {"tires", bTired ? "1" : "0"},
        {"parts", bSaysGoodbye ? "1" : "0"},
        {"body", bBody ? "2" : "0"}, // 2: also sit, stand, look, sheathe, draw and free
        {"fists", bFistfights ? "1" : "0"},
        {"refuses", bRefusals ? "1" : "0"},
        {"orders", bOrders ? "1" : "0"},
        {"reacts", bReacts ? "1" : "0"},
        {"minds", bMinds ? "1" : "0"},
        {"visits", bVisits ? "1" : "0"},
        {"grief", bGrief ? "1" : "0"},
        {"handover", bHandOver ? "1" : "0"},
        {"gestures", bGestures ? "1" : "0"}, {"gestures2", "1"},
        {"shows", bShows ? "1" : "0"},
        {"law", bReports ? "1" : "0"},
        {"hands", "1"}, // takehand and letgo
        {"goods", "1"}, // the counter
        {"irons", bReports && ShackleService::IsOn() ? "1" : "0"}, // a guard may bind a player's hands
        {"shows", bShows ? "1" : "0"},
        {"law", bReports ? "1" : "0"},
    };
    if (const auto it = m_there.find(packet.ServerId); it != m_there.end() && !packet.OtherId && (!cIsQuiet || cIsListen))
    {
        params.emplace("there", it->second);
        if (!cIsListen) // the talk itself comes after
            m_there.erase(it);
    }
    if (cIsSteel)
        params.emplace("stands", stands);
    if (cIsWhere)
        params.emplace("seen", SeenOf(static_cast<uint32_t>(std::strtoul(packet.Text.c_str() + 6, nullptr, 16))));
    if ((bReports && cIsGuard) || bPlans)
        params.emplace("players", OtherPlayers(cEntity, pPlayer));
    if (bGroupTalk && !packet.OtherId)
        params.emplace("company", StandingWith(cEntity, pPlayer));
    if (packet.OtherId)
    {
        std::string otherKey = fmt::format("temp{:x}", packet.OtherId), otherMod;
        if (const auto* pForm = m_world.try_get<FormIdComponent>(static_cast<entt::entity>(packet.OtherId)); pForm && WorldFiles::ModIdToName(m_world, pForm->Id.ModId, otherMod))
            otherKey = fmt::format("{}_{:x}", otherMod, pForm->Id.BaseId);
        if (const std::string cOwn = war.TalkKeyOf(static_cast<entt::entity>(packet.OtherId)); !cOwn.empty())
            otherKey = cOwn;
        params.emplace("other_key", otherKey);
        params.emplace("other", Cut(packet.OtherName, 64));
        params.emplace("other_race", Cut(packet.OtherRace, 64));
        params.emplace("other_sex", packet.IsOtherFemale ? "female" : "male");
        params.emplace("other_traits", Cut(packet.OtherTraits, 256));
        spdlog::info("{} and {} talk, close to {}", packet.Name.c_str(), packet.OtherName.c_str(), pPlayer->GetUsername().c_str());
        m_chats[packet.ServerId].OtherId = packet.OtherId;
        m_chats[packet.ServerId].PlayerServerId = World::ToInteger(*pPlayer->GetCharacter());
        std::thread(&NpcTalkService::Ask, m_inbox, Talk{packet.ServerId, pPlayer->GetConnectionId(), packet.Name, key, false, cIsGuard, true, false, packet.OtherId}, cPort, httplib::detail::params_to_query_str(params)).detach();
        return;
    }

    if (!cIsSaid) // a player who talks to them meanwhile isn't turned away for it
        ++waiting;
    if (cIsFight)
        spdlog::info("{} breaks off, {}", packet.Name.c_str(), packet.Text.c_str());
    else if (!cIsQuiet || (cIsListen && !cIsBusy(packet.ServerId)))
    {
        spdlog::info("{} {} {} ({})", pPlayer->GetUsername().c_str(), packet.IsFirst ? "hears from" : cIsListen ? "begins to speak to" : "talks to", packet.Name.c_str(), key);

        NotifyNpcTalk notify{};
        notify.ServerId = packet.ServerId;
        notify.PlayerServerId = World::ToInteger(*pPlayer->GetCharacter());
        GameServer::Get()->SendToPlayersInRange(notify, cEntity);
    }

    std::thread(&NpcTalkService::Ask, m_inbox, Talk{packet.ServerId, pPlayer->GetConnectionId(), packet.Name, key, cIsChild, cIsGuard, packet.IsEvent || packet.IsFirst, packet.IsFirst, 0, HasWord(packet.Traits, "attacks"), RoundOf(packet.ServerId), cIsSaid}, cPort, httplib::detail::params_to_query_str(params)).detach();
}

uint32_t NpcTalkService::RoundOf(uint32_t aServerId) const noexcept
{
    const auto it = m_rounds.find(aServerId);
    return it != m_rounds.end() ? it->second : 0;
}

// Other players next to an NPC, by name. The helper waits a moment for what they have to say.
std::string NpcTalkService::StandingWith(const entt::entity aNpc, const Player* apSpeaker) const noexcept
{
    std::string names;
    const auto* pNpc = m_world.try_get<MovementComponent>(aNpc);
    const auto* pCell = m_world.try_get<CellIdComponent>(aNpc);
    auto& store = m_world.GetWorldStoreService();
    if (!pNpc || !pCell)
        return names;
    for (Player* pOther : m_world.GetPlayerManager())
    {
        if (pOther == apSpeaker || !pOther->GetCharacter() || (store.IsEnabled() && !store.IsInWorld(pOther)) || !pCell->IsInRange(pOther->GetCellComponent(), false))
            continue;
        const auto* pMovement = m_world.try_get<MovementComponent>(*pOther->GetCharacter());
        const auto* pCharacter = m_world.try_get<CharacterComponent>(*pOther->GetCharacter());
        if (pMovement && pCharacter && !pCharacter->IsDead() && glm::distance(pMovement->Position, pNpc->Position) < kStandsWith)
            names += (names.empty() ? "" : "|") + Cut(pOther->GetUsername(), 64);
    }
    return names;
}

std::string NpcTalkService::OtherPlayers(const entt::entity aNpc, const Player* apSpeaker) const noexcept
{
    std::string names;
    const auto* pNpc = m_world.try_get<MovementComponent>(aNpc);
    const auto* pCell = m_world.try_get<CellIdComponent>(aNpc);
    auto& store = m_world.GetWorldStoreService();
    if (!pNpc || !pCell)
        return names;
    for (Player* pOther : m_world.GetPlayerManager())
    {
        if (pOther == apSpeaker || !pOther->GetCharacter() || (store.IsEnabled() && !store.IsInWorld(pOther)))
            continue;
        const auto* pMovement = m_world.try_get<MovementComponent>(*pOther->GetCharacter());
        const bool cIsNear = pMovement && pCell->IsInRange(pOther->GetCellComponent(), false) && glm::distance(pMovement->Position, pNpc->Position) < kGoesAfter;
        names += (names.empty() ? "" : "|") + Cut(pOther->GetUsername(), 64) + (cIsNear ? ":near" : ":far");
    }
    return names;
}

// In a thread of its own. The helper sends one sentence per line, as soon as it has it.
void NpcTalkService::Ask(std::shared_ptr<Inbox> apInbox, Talk aTalk, uint16_t aPort, std::string aBody) noexcept
{
    const auto put = [&](std::string aText, bool aIsEnd, bool aHasFailed)
    {
        std::lock_guard _(apInbox->Lock);
        apInbox->Lines.push_back({aTalk, std::move(aText), aIsEnd, aHasFailed});
    };

    std::string rest;
    bool hasLine = false;
    int status = 0;
    httplib::Client client("127.0.0.1", aPort);
    client.set_connection_timeout(2);
    client.set_read_timeout(120); // the backup may have to start first
    httplib::Request request;
    request.method = "POST";
    request.path = "/talk";
    request.set_header("Content-Type", "application/x-www-form-urlencoded");
    request.body = std::move(aBody);
    request.response_handler = [&](const httplib::Response& acResponse)
    {
        status = acResponse.status;
        return status == 200;
    };
    request.content_receiver = [&](const char* acpData, size_t aSize, uint64_t, uint64_t)
    {
        rest.append(acpData, aSize);
        for (size_t end; (end = rest.find('\n')) != std::string::npos; rest.erase(0, end + 1))
        {
            hasLine = true;
            put(rest.substr(0, end), false, false);
        }
        return rest.size() < 1024 * 1024; // a sentence of speech is up to 150 KB
    };
    const auto cResult = client.send(request);
    if (!hasLine)
        spdlog::warn("No answer for {}: {}", aTalk.Name.c_str(), status ? std::to_string(status) : httplib::to_string(cResult.error()));
    put({}, true, !hasLine);
}

// What a player says out loud. The text goes back to their game, which does with it what it does with typed text.
void NpcTalkService::OnVoice(const PacketEvent<RequestVoice>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    Player* pPlayer = acMessage.pPlayer;
    auto& voice = m_voices[pPlayer->GetConnectionId()];
    const auto refuse = [&]()
    {
        NotifyVoiceText notify{};
        notify.Id = packet.Id;
        notify.HasFailed = true;
        pPlayer->Send(notify);
    };
    const auto& store = m_world.GetWorldStoreService();
    const auto cPort = uHelperPort.value_as<uint16_t>();
    if (!cPort || voice.IsBusy || !pPlayer->GetCharacter() || (store.IsEnabled() && !store.IsInWorld(pPlayer)))
    {
        if (packet.Index == 0)
            refuse();
        return;
    }
    if (packet.Index == 0)
        voice = {packet.Id, 0, {}, Cut(packet.Names, 256), false};
    const auto cSamples = VoiceCodec::Decode(std::string(packet.Data.data(), packet.Data.size()));
    const bool cIsLast = packet.Count != 0; // they have let go of the key
    if (packet.Id != voice.Id || packet.Index != voice.Next || (cIsLast && packet.Count != packet.Index + 1) || voice.Samples.size() + cSamples.size() > kMaxVoice)
    {
        voice = {};
        return;
    }
    voice.Samples.insert(voice.Samples.end(), cSamples.begin(), cSamples.end());
    ++voice.Next;
    const bool cIsOpen = voice.Names.rfind("~open", 0) == 0; // nobody holds a key: first of all it has to be found out whether it's for anybody here
    if (!cIsLast && (!bListens || cIsOpen))
        return;

    httplib::Params params{{"names", voice.Names}, {"player", Cut(pPlayer->GetUsername(), 64)}};
    if (bListens && !cIsOpen)
        params.emplace("id", fmt::format("{}-{}", pPlayer->GetConnectionId(), packet.Id));
    if (!cIsLast)
        params.emplace("more", "1");
    voice.IsBusy = cIsLast;
    std::thread(&NpcTalkService::Hear, cIsLast ? m_inbox : nullptr, Spoken{pPlayer->GetConnectionId(), packet.Id, {}, false}, cPort, voice.Samples, httplib::detail::params_to_query_str(params)).detach();
}

// In a thread of its own. Without an inbox they are still speaking, and nobody waits for the words.
void NpcTalkService::Hear(std::shared_ptr<Inbox> apInbox, Spoken aSpoken, uint16_t aPort, std::vector<int16_t> aSamples, std::string aQuery) noexcept
{
    httplib::Client client("127.0.0.1", aPort);
    client.set_connection_timeout(2);
    client.set_read_timeout(60);
    const auto cResult = client.Post("/hear?" + aQuery, reinterpret_cast<const char*>(aSamples.data()), aSamples.size() * sizeof(int16_t), "application/octet-stream");
    if (!apInbox)
        return;
    aSpoken.HasFailed = !cResult || cResult->status != 200;
    if (!aSpoken.HasFailed)
        aSpoken.Text = cResult->body;
    else
        spdlog::warn("Speech not understood: {}", cResult ? std::to_string(cResult->status) : httplib::to_string(cResult.error()));
    std::lock_guard _(apInbox->Lock);
    apInbox->Texts.push_back(std::move(aSpoken));
}

void NpcTalkService::Leave(const Talk& acTalk, uint32_t aHours) noexcept
{
    const Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(acTalk.Player);
    if (!pPlayer || acTalk.Key.rfind("temp", 0) == 0)
        return;
    std::erase_if(m_trips, [&](const Trip& acTrip) { return acTrip.Key == acTalk.Key; });
    Trip trip{};
    trip.Key = acTalk.Key;
    trip.Name = acTalk.Name.c_str();
    trip.Player = pPlayer->GetUsername().c_str();
    trip.Back = m_world.GetCalendarService().GetDays() + static_cast<float>(aHours) / 24.f;
    trip.Leaves = std::chrono::steady_clock::now() + kSaysGoodbye;
    m_trips.push_back(std::move(trip));
    SaveTrips();
}

void NpcTalkService::Settle(const std::string& acKey, const std::string& acName, bool aIsAway) noexcept
{
    if (acKey.rfind('_') == std::string::npos || acKey.rfind("temp", 0) == 0 || !m_world.GetWorldStoreService().IsEnabled())
        return;
    if (!m_hasTrips)
        LoadTrips();
    const auto cIt = std::find_if(m_trips.begin(), m_trips.end(), [&](const Trip& acTrip) { return acTrip.Key == acKey; });
    const bool cIsSettled = cIt != m_trips.end() && !cIt->IsBack && cIt->Back < 0.f;
    if (cIsSettled == aIsAway)
        return;
    if (!aIsAway)
    {
        cIt->Back = 0.f; // long ago: UpdateTrips brings them back
        cIt->Leaves = {};
        SaveTrips();
        return;
    }
    if (cIt != m_trips.end())
        m_trips.erase(cIt);
    Trip trip{};
    trip.Key = acKey;
    trip.Name = acName;
    std::replace_if(trip.Name.begin(), trip.Name.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
    trip.Player = "-";
    trip.Back = -1.f;
    trip.HasTold = true; // nobody waits for them
    trip.Leaves = std::chrono::steady_clock::now() + kSaysGoodbye;
    m_trips.push_back(std::move(trip));
    SaveTrips();
}

static GameId FormOf(World& aWorld, const std::string& acText, char aBetween) noexcept
{
    const auto cAt = acText.rfind(aBetween);
    uint32_t modId = 0;
    if (cAt == std::string::npos || !WorldFiles::ModNameToId(aWorld, acText.substr(0, cAt), modId))
        return {};
    return GameId(modId, static_cast<uint32_t>(std::strtoul(acText.c_str() + cAt + 1, nullptr, 16)));
}

void NpcTalkService::Gesture(entt::entity aNpc, const std::string& acAction, uint32_t aTo) noexcept
{
    const uint32_t cId = World::ToInteger(aNpc);
    // Whoever keeps watch at the Dragonborn's farm goes for somebody. Nobody else is sent at a player this way
    const auto cKeepsWatch = [&]
    {
        const auto* pForm = m_world.try_get<FormIdComponent>(aNpc);
        return bVisitsFar && pForm && std::any_of(m_trips.begin(), m_trips.end(), [&](const Trip& acTrip) { return acTrip.IsVisit && !acTrip.IsBack && FormOf(m_world, acTrip.Key, '_') == pForm->Id; });
    };
    if (!IsAlive(cId) || (acAction == "fight" ? !cKeepsWatch() : !IsShow(acAction) && (!bGestures || (acAction != "quiet" && !IsGesture(acAction)))))
        return;
    // Whoever goes along with a player isn't seated or led off somewhere, all of that waits
    if (acAction == "seat 1" || (acAction.rfind("trail ", 0) == 0 && acAction != "trail 0"))
    {
        const auto* pForm = m_world.try_get<FormIdComponent>(aNpc);
        if (pForm && m_world.GetWorldMemoryService().GetFollowed(pForm->Id))
            return;
    }
    if (acAction == "quiet") // and what the two were going to say to each other
        std::erase_if(m_chats, [&](const auto& acChat) { return acChat.first == cId || acChat.second.OtherId == cId; });
    NotifyNpcTalk act{};
    act.ServerId = cId;
    act.PlayerServerId = aTo;
    act.Action = acAction.c_str();
    GameServer::Get()->SendToPlayersInRange(act, aNpc);
}

namespace
{
// IsAlive is for people of the game only
bool IsBodyAlive(const World& acWorld, const std::optional<entt::entity>& acBody) noexcept
{
    const auto* pBody = acBody && acWorld.valid(*acBody) ? acWorld.try_get<CharacterComponent>(*acBody) : nullptr;
    return pBody && !pBody->IsDead();
}
} // namespace

// Guards who arrest a player: once that one's game says that the guard stands behind them, their hands are bound. From there it's
// like any other arrest: a cart or a walk to the jail of whoever holds the city, and the jail has its time limit.
// IsAskedAgain in the client is where it begins
void NpcTalkService::UpdateIrons() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextIrons)
        return;
    m_nextIrons = cNow + 250ms;
    UpdateSteel();
    auto& shackles = m_world.ctx().at<ShackleService>();
    for (auto it = m_irons.begin(); it != m_irons.end();)
    {
        const auto cGuard = static_cast<entt::entity>(it->first);
        Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(it->second.first);
        const auto cBody = pPlayer ? pPlayer->GetCharacter() : std::nullopt;
        const auto* pMine = IsAlive(it->first) ? m_world.try_get<MovementComponent>(cGuard) : nullptr;
        const auto* pTheirs = IsBodyAlive(m_world, cBody) ? m_world.try_get<MovementComponent>(*cBody) : nullptr;
        if (!pMine || !pTheirs || cNow - it->second.second > 27s)
        {
            it = m_irons.erase(it);
            continue;
        }
        if (!shackles.Pleads(*cBody) || glm::distance(static_cast<const glm::vec3&>(pMine->Position), static_cast<const glm::vec3&>(pTheirs->Position)) > 350.f)
        {
            ++it;
            continue;
        }
        const auto cSide = m_world.ctx().at<BattleService>().ActsFor(cGuard);
        const char* cpWhyNot = cSide ? shackles.Arrest(*cBody, cGuard, *cSide, false) : "the guard belongs to no side";
        spdlog::info("A guard {:X} binds the hands of {}: {}", it->first, pPlayer->GetUsername().c_str(), cpWhyNot ? cpWhyNot : "done");
        if (cpWhyNot) // the way it was before: a bounty, and the guards take it from there
        {
            NotifyNpcTalk act{};
            act.ServerId = it->first;
            act.PlayerServerId = World::ToInteger(*cBody);
            act.Action = "arrest 1000";
            GameServer::Get()->SendToPlayersInRange(act, cGuard);
        }
        it = m_irons.erase(it);
    }
}

// NpcSteel.inl in the client
void NpcTalkService::EndSteel(uint32_t aGuard, bool aIsJail) noexcept
{
    const auto it = m_steel.find(aGuard);
    if (it == m_steel.end())
        return;
    Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(it->second.Player);
    const auto cBody = pPlayer ? pPlayer->GetCharacter() : std::nullopt;
    if (cBody && it->second.IsBound)
    {
        auto& shackles = m_world.ctx().at<ShackleService>();
        const char* cpWhyNot = aIsJail ? shackles.Arrest(*cBody, static_cast<entt::entity>(aGuard), it->second.Side, false) : "they can go";
        if (cpWhyNot)
            shackles.Untie(*cBody);
        spdlog::info("Weapon out: {} and {:X}, {}", pPlayer->GetUsername().c_str(), aGuard, cpWhyNot ? cpWhyNot : "off to jail");
    }
    m_steel.erase(it);
}

void NpcTalkService::UpdateSteel() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    std::vector<uint32_t> over;
    for (auto& [guard, steel] : m_steel)
    {
        const auto cGuard = static_cast<entt::entity>(guard);
        Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(steel.Player);
        const auto cBody = pPlayer ? pPlayer->GetCharacter() : std::nullopt;
        const auto* pMine = IsAlive(guard) ? m_world.try_get<MovementComponent>(cGuard) : nullptr;
        const auto* pTheirs = IsBodyAlive(m_world, cBody) ? m_world.try_get<MovementComponent>(*cBody) : nullptr;
        const float cApart = pMine && pTheirs ? glm::distance(static_cast<const glm::vec3&>(pMine->Position), static_cast<const glm::vec3&>(pTheirs->Position)) : 1e9f;
        if (cApart > 5000.f || cNow - steel.Since > (steel.IsBound ? 100s : 45s))
        {
            over.push_back(guard);
            continue;
        }
        auto& shackles = m_world.ctx().at<ShackleService>();
        if (steel.IsBound || !shackles.Pleads(*cBody) || cApart > 400.f)
            continue;
        if (!shackles.Bind(*cBody, cGuard, steel.Side))
        {
            over.push_back(guard);
            continue;
        }
        steel.IsBound = true;
        steel.Since = cNow;
        spdlog::info("Weapon out: the patrol of {:X} binds the hands of {}", guard, pPlayer->GetUsername().c_str());
    }
    for (const uint32_t cGuard : over)
        EndSteel(cGuard, false);
}

// Whoever a player walks away from after a talk: a wave, or no more look
void NpcTalkService::UpdateByes() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextByes)
        return;
    m_nextByes = cNow + 500ms;
    for (auto it = m_byes.begin(); it != m_byes.end();)
    {
        const auto cNpc = static_cast<entt::entity>(it->first);
        const Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(it->second.Player);
        const auto* pMine = IsAlive(it->first) ? m_world.try_get<MovementComponent>(cNpc) : nullptr;
        const auto* pTheirs = pPlayer && pPlayer->GetCharacter() ? m_world.try_get<MovementComponent>(*pPlayer->GetCharacter()) : nullptr;
        const auto* pCell = pMine ? m_world.try_get<CellIdComponent>(cNpc) : nullptr;
        if (!pMine || !pTheirs || !pCell || cNow - it->second.Since > 90s || !pCell->IsInRange(pPlayer->GetCellComponent(), false))
        {
            it = m_byes.erase(it);
            continue;
        }
        const float cApart = glm::distance(static_cast<const glm::vec3&>(pMine->Position), static_cast<const glm::vec3&>(pTheirs->Position));
        it->second.WasClose |= cApart < kByeClose;
        if (it->second.WasClose && cApart > kByeAway)
        {
            if (cApart < 3.f * kByeAway) // not after somebody who is long gone
                Gesture(cNpc, "play " + it->second.What, World::ToInteger(*pPlayer->GetCharacter()));
            it = m_byes.erase(it);
            continue;
        }
        ++it;
    }
}

bool NpcTalkService::CanVisit() noexcept
{
    return bVisitsFar;
}

bool NpcTalkService::Visit(const std::string& acKey, const std::string& acName, const std::string& acCell, const std::string& acWorld, const glm::vec3& acPosition, float aTurn, bool aIsHeld) noexcept
{
    if (!bVisitsFar || acKey.rfind('_') == std::string::npos || acKey.rfind("temp", 0) == 0 || !m_world.GetWorldStoreService().IsEnabled())
        return false;
    if (!std::isfinite(acPosition.x) || !std::isfinite(acPosition.y) || !std::isfinite(acPosition.z) || !std::isfinite(aTurn))
        return false;
    if (!m_hasTrips)
        LoadTrips();
    auto it = std::find_if(m_trips.begin(), m_trips.end(), [&](const Trip& acTrip) { return acTrip.Key == acKey; });
    if (!aIsHeld && it != m_trips.end() && ((!it->IsVisit && !it->IsBack) || (it->IsHeld && !it->IsBack)))
        return false; // out for a player, gone for good, or a captive whom only being freed brings anywhere
    const bool cIsNew = it == m_trips.end() || it->IsBack || it->Back >= 0.f || !it->IsVisit;
    const GameId cId = FormOf(m_world, acKey, '_');
    if (cIsNew && (!cId || (!aIsHeld && m_world.GetWorldStoreService().IsInQuest(cId)) || m_world.GetWorldMemoryService().GetFollowed(cId)))
        return false;
    if (cIsNew)
    {
        if (it != m_trips.end())
            m_trips.erase(it);
        Trip trip{};
        trip.Key = acKey;
        trip.Name = acName;
        std::replace_if(trip.Name.begin(), trip.Name.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
        trip.Player = "-";
        trip.Back = -1.f;
        trip.HasTold = trip.IsVisit = true;
        m_trips.push_back(std::move(trip));
        it = std::prev(m_trips.end());
        spdlog::info("{} is {}", it->Name, aIsHeld ? "held as a captive" : "out on a visit");
    }
    it->IsHeld = aIsHeld;
    it->Cell = acCell;
    it->World = acWorld;
    it->Position = acPosition;
    it->Turn = aTurn;
    it->HasMoved = true;
    SaveTrips();
    return true;
}

void NpcTalkService::EndVisit(const std::string& acKey, bool aIsStaying, bool aIsFreed) noexcept
{
    if (!m_hasTrips)
        LoadTrips();
    const auto it = std::find_if(m_trips.begin(), m_trips.end(), [&](const Trip& acTrip) { return acTrip.Key == acKey && acTrip.IsVisit && !acTrip.IsBack; });
    if (it == m_trips.end() || (it->IsHeld && !aIsFreed))
        return;
    it->IsHeld = false;
    it->Back = 0.f; // UpdateTrips brings them back
    it->HasMoved = false;
    it->IsVisit = !aIsStaying;
    if (const auto cAt = acKey.rfind('_'); cAt != std::string::npos)
        m_world.GetWorldMemoryService().WentHome(acKey.substr(0, cAt), static_cast<uint32_t>(std::strtoul(acKey.c_str() + cAt + 1, nullptr, 16)));
    SaveTrips();
}

bool NpcTalkService::AddTo(NotifyNpcsAway& aMessage, const Trip& acTrip) const noexcept
{
    const auto cAt = acTrip.Key.rfind('_');
    uint32_t modId = 0;
    if (cAt == std::string::npos || !WorldFiles::ModNameToId(m_world, acTrip.Key.substr(0, cAt), modId))
        return false;
    const auto cBase = static_cast<uint32_t>(std::strtoul(acTrip.Key.c_str() + cAt + 1, nullptr, 16));
    aMessage.Npcs.push_back({GameId(modId, cBase), !acTrip.IsBack, acTrip.IsVisit});
    if (acTrip.IsVisit)
    {
        auto& entry = aMessage.Npcs.back();
        entry.Cell = FormOf(m_world, acTrip.Cell, '|');
        entry.World = FormOf(m_world, acTrip.World, '|');
        entry.Position = acTrip.Position;
        entry.Turn = static_cast<uint16_t>(static_cast<int>(std::fmod(std::fmod(acTrip.Turn, 360.f) + 360.f, 360.f)) % 360);
    }
    return true;
}

void NpcTalkService::UpdateTrips() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    auto& store = m_world.GetWorldStoreService();
    if (cNow < m_nextTrips || !store.IsEnabled())
        return;
    m_nextTrips = cNow + 1s;
    if (!m_hasTrips)
        LoadTrips();

    std::vector<Player*> there;
    std::set<ConnectionId_t> ids;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (store.IsInWorld(pPlayer))
        {
            there.push_back(pPlayer);
            ids.insert(pPlayer->GetConnectionId());
        }
    }
    std::erase_if(m_knowTrips, [&](ConnectionId_t aId) { return !ids.count(aId); });
    if (there.empty())
        return;

    const float cDay = m_world.GetCalendarService().GetDays();
    NotifyNpcsAway news{}, all{};
    news.Parts = all.Parts = PartsOn();
    news.MoreParts = all.MoreParts = MorePartsOn();
    news.TalkDistance = all.TalkDistance = std::clamp(uTalkDistance.value_as<uint32_t>(), 6u, 50u);
    const bool cIsOther = m_parts != news.Parts || m_moreParts != news.MoreParts || m_talkDistance != news.TalkDistance;
    m_parts = news.Parts;
    m_moreParts = news.MoreParts;
    m_talkDistance = news.TalkDistance;
    bool hasChanged = false;
    for (auto& trip : m_trips)
    {
        if (trip.Leaves != std::chrono::steady_clock::time_point{})
        {
            if (cNow < trip.Leaves)
                continue;
            trip.Leaves = {};
            spdlog::info("{} leaves for {}, back on day {:.2f}, now {:.2f}", trip.Name, trip.Player, trip.Back, cDay);
            static_cast<void>(AddTo(news, trip));
        }
        // More than a day too long: the calendar was set back
        else if (!trip.IsBack && trip.Back >= 0.f && (cDay >= trip.Back || trip.Back - cDay > 2.f))
        {
            trip.IsBack = hasChanged = true;
            trip.Repeat = kRepeatsBack;
            spdlog::info("{} is back", trip.Name);
            static_cast<void>(AddTo(news, trip));
        }
        else if (trip.IsBack)
            trip.Repeat -= 1.f;
        else if (std::exchange(trip.HasMoved, false))
            static_cast<void>(AddTo(news, trip));
        static_cast<void>(AddTo(all, trip));

        if (!trip.IsBack || trip.HasTold)
            continue;
        for (Player* pPlayer : there)
        {
            if (trip.Player != pPlayer->GetUsername().c_str())
                continue;
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = kSystemMessage;
            chat.PlayerName = "World";
            chat.ChatMessage = (trip.Name + " is back, where you last saw them. Go and talk to them.").c_str();
            pPlayer->Send(chat);
            trip.HasTold = hasChanged = true;
        }
    }
    for (Player* pPlayer : there)
    {
        const bool cIsNew = m_knowTrips.insert(pPlayer->GetConnectionId()).second;
        if (cIsNew || cIsOther || !news.Npcs.empty())
            pPlayer->Send(cIsNew ? all : news);
    }
    hasChanged |= std::erase_if(m_trips, [](const Trip& acTrip) { return acTrip.IsBack && acTrip.HasTold && acTrip.Repeat <= 0.f; }) != 0;
    if (hasChanged)
        SaveTrips();
}

void NpcTalkService::LoadTrips() noexcept
{
    m_hasTrips = true;
    std::ifstream file(m_world.GetWorldStoreService().WorldDir() / "npcs" / "away.txt");
    for (std::string line; std::getline(file, line);)
    {
        std::vector<std::string> parts;
        std::istringstream stream(line);
        for (std::string part; std::getline(stream, part, '\t');)
            parts.push_back(part);
        if (parts.size() != 6 && parts.size() != 12)
            continue;
        Trip trip{};
        trip.Key = parts[0];
        trip.Name = parts[1];
        trip.Player = parts[2];
        trip.Back = std::strtof(parts[3].c_str(), nullptr);
        trip.IsBack = parts[4] == "1";
        trip.HasTold = parts[5] == "1";
        trip.Repeat = kRepeatsBack;
        if (parts.size() == 12)
        {
            trip.IsVisit = true;
            trip.Cell = parts[6] == "-" ? "" : parts[6];
            trip.World = parts[7] == "-" ? "" : parts[7];
            trip.Position = {std::strtof(parts[8].c_str(), nullptr), std::strtof(parts[9].c_str(), nullptr), std::strtof(parts[10].c_str(), nullptr)};
            trip.Turn = std::strtof(parts[11].c_str(), nullptr);
        }
        m_trips.push_back(std::move(trip));
    }
}

void NpcTalkService::SaveTrips() const noexcept
{
    std::error_code error;
    const auto cFolder = m_world.GetWorldStoreService().WorldDir() / "npcs";
    std::filesystem::create_directories(cFolder, error);
    {
        std::ofstream file(cFolder / "away.tmp", std::ios::trunc);
        file.precision(9);
        for (const auto& trip : m_trips)
        {
            file << trip.Key << '\t' << trip.Name << '\t' << trip.Player << '\t' << trip.Back << '\t' << trip.IsBack << '\t' << trip.HasTold;
            if (trip.IsVisit)
                file << '\t' << (trip.Cell.empty() ? "-" : trip.Cell) << '\t' << (trip.World.empty() ? "-" : trip.World) << '\t' << trip.Position.x << '\t' << trip.Position.y << '\t' << trip.Position.z << '\t' << trip.Turn;
            file << '\n';
        }
    }
    std::filesystem::rename(cFolder / "away.tmp", cFolder / "away.txt", error);
}

// ---- Those who die ----------------------------------------------------------------------------------------------

std::string NpcTalkService::PersonOf(entt::entity aEntity) const noexcept
{
    std::string mod;
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    if (!pForm || !WorldFiles::ModIdToName(m_world, pForm->Id.ModId, mod))
        return {};
    std::transform(mod.begin(), mod.end(), mod.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return fmt::format("{}:{:06x}", mod, pForm->Id.BaseId);
}

// npcs/deaths.txt, for the helper: they remember it when they're back. Who, on which day, by a player or by an NPC, and which.
void NpcTalkService::AddDeath(const std::string& acPerson, const std::string& acKind, const std::string& acKiller, entt::entity aBody, entt::entity aKiller) noexcept
{
    const float cDay = m_world.GetCalendarService().GetDays();
    const auto cFolder = m_world.GetWorldStoreService().WorldDir() / "npcs";
    if (!m_hasDeaths)
    {
        m_hasDeaths = true;
        std::ifstream file(cFolder / "deaths.txt");
        for (std::string line; std::getline(file, line);)
        {
            const auto cParts = Split(line, '\t');
            if (cParts.size() >= 2)
                m_deaths[cParts[0]] = std::strtof(cParts[1].c_str(), nullptr);
        }
    }
    // A game that still had them alive catches up with the others: nobody killed them, and it isn't new
    const auto it = m_deaths.find(acPerson);
    if (it != m_deaths.end() && cDay >= it->second && cDay - it->second < (acKiller.empty() ? 30.f : 0.05f))
        return;
    m_deaths[acPerson] = cDay;
    std::error_code error;
    std::filesystem::create_directories(cFolder, error);
    std::ofstream file(cFolder / "deaths.txt", std::ios::app);
    file.precision(9);
    file << acPerson << '\t' << cDay << '\t' << acKind << '\t' << acKiller << '\n';
    spdlog::info("{} was killed on day {:.2f} by {} {}", acPerson, cDay, acKind, acKiller);
    if (bMinds)
        AddSeen(acPerson, acKind, acKiller, aBody, aKiller);
}

void NpcTalkService::AddSeen(const std::string& acPerson, const std::string& acKind, const std::string& acKiller, entt::entity aBody, entt::entity aKiller) const noexcept
{
    const auto textOf = [&](const GameId& acId)
    {
        std::string mod;
        return acId && WorldFiles::ModIdToName(m_world, acId.ModId, mod) ? fmt::format("{}:{:06x}", mod, acId.BaseId) : std::string{};
    };
    const auto baseOf = [&](entt::entity aEntity)
    {
        const auto* pCharacter = aEntity != entt::null && m_world.valid(aEntity) ? m_world.try_get<CharacterComponent>(aEntity) : nullptr;
        return !pCharacter || pCharacter->IsPlayer() ? std::string{} : textOf(pCharacter->LeveledNpcPickId.Id ? pCharacter->LeveledNpcPickId.Id : pCharacter->BaseId.Id);
    };
    std::string cell, space, seen;
    if (aBody != entt::null && m_world.valid(aBody) && m_world.all_of<CharacterComponent, CellIdComponent, MovementComponent>(aBody))
    {
        const auto& cPlace = m_world.get<CellIdComponent>(aBody);
        const auto cPosition = m_world.get<MovementComponent>(aBody).Position;
        const float cHowFar = m_world.get<CharacterComponent>(aBody).IsDragon() ? 3.f * kSees : kSees;
        cell = textOf(cPlace.Cell);
        space = textOf(cPlace.WorldSpaceId);
        size_t count = 0;
        for (const auto entity : m_world.view<CharacterComponent, CellIdComponent, MovementComponent, FormIdComponent>())
        {
            const auto& character = m_world.get<CharacterComponent>(entity);
            if (entity == aBody || entity == aKiller || character.IsPlayer() || character.IsDead() || character.IsMount() || character.IsPlayerSummon() || !cPlace.IsInRange(m_world.get<CellIdComponent>(entity), false) ||
                glm::distance(m_world.get<MovementComponent>(entity).Position, cPosition) > cHowFar)
                continue;
            const std::string cWho = PersonOf(entity);
            if (cWho.empty())
                continue;
            seen += (seen.empty() ? "" : "|") + cWho;
            if (++count == 40)
                break;
        }
    }
    std::ofstream file(m_world.GetWorldStoreService().WorldDir() / "npcs" / "seen.txt", std::ios::app | std::ios::binary);
    file.precision(9);
    file << m_world.GetCalendarService().GetDays() << '\t' << acPerson << '\t' << baseOf(aBody) << '\t' << acKind << '\t' << acKiller << '\t' << baseOf(aKiller) << '\t' << cell << '\t' << space << '\t' << seen << '\n';
}

// Whether a player sneaks, only for what NPCs notice
void NpcTalkService::OnActions(const PacketEvent<RequestActionEvents>& acMessage) noexcept
{
    const auto cCharacter = acMessage.pPlayer->GetCharacter();
    if (!bMinds || !bChests || !cCharacter)
        return;
    const uint32_t cId = World::ToInteger(*cCharacter);
    const auto it = acMessage.Packet.Actions.find(cId);
    if (it == std::end(acMessage.Packet.Actions) || it->second.empty())
        return;
    if (it->second.back().State1 & kSneaks)
        m_sneaking.insert(cId);
    else
        m_sneaking.erase(cId);
}

void NpcTalkService::OnChest(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    const auto cEntity = static_cast<entt::entity>(packet.ServerId);
    auto& store = m_world.GetWorldStoreService();
    if (!bMinds || !bChests || !packet.Item.Count || packet.OwnershipEpoch || !store.IsEnabled() || !store.IsInWorld(acMessage.pPlayer) || !m_world.valid(cEntity) ||
        !m_world.all_of<FormIdComponent, ObjectComponent, InventoryComponent>(cEntity) || m_world.all_of<CharacterComponent>(cEntity) || m_world.GetWorldMemoryService().IsOwnBeacon(packet.Item.BaseId))
        return;
    const auto textOf = [&](const GameId& acId)
    {
        std::string mod;
        return acId && WorldFiles::ModIdToName(m_world, acId.ModId, mod) ? fmt::format("{}:{:06x}", mod, acId.BaseId) : std::string{};
    };
    const std::string cChest = textOf(m_world.get<FormIdComponent>(cEntity).Id);
    std::string thing = textOf(packet.Item.BaseId);
    const auto cCharacter = acMessage.pPlayer->GetCharacter();
    if (cChest.empty() || !cCharacter || !m_world.all_of<CellIdComponent, MovementComponent>(*cCharacter))
        return;
    if (thing.empty())
        thing = "homemade"; // potions and the like that only exist in one game

    auto& rummage = m_rummages[{cChest, acMessage.pPlayer->GetConnectionId()}];
    rummage.Player = acMessage.pPlayer->GetUsername().c_str();
    rummage.Things[thing] += packet.Item.Count;
    rummage.Last = std::chrono::steady_clock::now();
    const auto& cPlace = m_world.get<CellIdComponent>(*cCharacter);
    const auto cPosition = m_world.get<MovementComponent>(*cCharacter).Position;
    const float cHowFar = m_sneaking.count(World::ToInteger(*cCharacter)) ? kNoticesSneaking : kNotices;
    for (const auto entity : m_world.view<CharacterComponent, CellIdComponent, MovementComponent, FormIdComponent>())
    {
        const auto& character = m_world.get<CharacterComponent>(entity);
        if (character.IsPlayer() || character.IsDead() || character.IsMount() || character.IsPlayerSummon() || !cPlace.IsInRange(m_world.get<CellIdComponent>(entity), false) ||
            glm::distance(m_world.get<MovementComponent>(entity).Position, cPosition) > cHowFar)
            continue;
        if (const std::string cWho = PersonOf(entity); !cWho.empty() && rummage.Seen.size() < 40)
            rummage.Seen.insert(cWho);
    }
}

void NpcTalkService::UpdateRummages() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = m_rummages.begin(); it != m_rummages.end();)
    {
        const auto& rummage = it->second;
        if (cNow - rummage.Last < kRummages)
        {
            ++it;
            continue;
        }
        std::string things, seen;
        for (const auto& [thing, count] : rummage.Things)
        {
            if (count) // out and in again is nothing
                things += fmt::format("{}{}*{}", things.empty() ? "" : "|", thing, count);
        }
        for (const auto& who : rummage.Seen)
            seen += (seen.empty() ? "" : "|") + who;
        if (!things.empty())
        {
            std::ofstream file(m_world.GetWorldStoreService().WorldDir() / "npcs" / "chests.txt", std::ios::app | std::ios::binary);
            file.precision(9);
            file << m_world.GetCalendarService().GetDays() << '\t' << it->first.first << '\t' << rummage.Player << '\t' << things << '\t' << seen << '\n';
        }
        it = m_rummages.erase(it);
    }
}

void NpcTalkService::OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    const auto cEntity = static_cast<entt::entity>(packet.Id);
    auto& store = m_world.GetWorldStoreService();
    if (!packet.IsDead || !store.IsEnabled() || !store.IsInWorld(acMessage.pPlayer) || !m_world.valid(cEntity) || !m_world.all_of<CharacterComponent, OwnerComponent>(cEntity) || m_world.get<CharacterComponent>(cEntity).IsPlayer() ||
        !m_world.get<OwnerComponent>(cEntity).IsCurrentOwner(acMessage.pPlayer, packet.OwnershipEpoch))
        return;
    const std::string cPerson = PersonOf(cEntity);
    if (cPerson.empty())
        return;
    const auto cKiller = static_cast<entt::entity>(packet.KillerId);
    if (packet.KillerId && m_world.valid(cKiller) && m_world.all_of<CharacterComponent>(cKiller))
    {
        if (!m_world.get<CharacterComponent>(cKiller).IsPlayer())
        {
            AddDeath(cPerson, "npc", PersonOf(cKiller), cEntity, cKiller);
            return;
        }
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer->GetCharacter() && *pPlayer->GetCharacter() == cKiller)
            {
                AddDeath(cPerson, "player", pPlayer->GetUsername().c_str(), cEntity, cKiller);
                return;
            }
        }
    }
    AddDeath(cPerson, "npc", {}, cEntity);
}

// Who was followed: whether they're alive, and which player is near them now
std::string NpcTalkService::SeenOf(uint32_t aId) const noexcept
{
    const auto& store = m_world.GetWorldStoreService();
    if (m_world.GetWorldMemoryService().IsKilled("skyrim.esm", aId))
        return "dead";
    const std::string cPerson = fmt::format("skyrim.esm:{:06x}", aId);
    for (const auto entity : m_world.view<CharacterComponent, CellIdComponent, MovementComponent, FormIdComponent>())
    {
        if (PersonOf(entity) != cPerson)
            continue;
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            const auto* pMovement = pPlayer->GetCharacter() && (!store.IsEnabled() || store.IsInWorld(pPlayer)) ? m_world.try_get<MovementComponent>(*pPlayer->GetCharacter()) : nullptr;
            if (pMovement && m_world.get<CellIdComponent>(entity).IsInRange(pPlayer->GetCellComponent(), false) && glm::distance(pMovement->Position, m_world.get<MovementComponent>(entity).Position) < kGoesAfter / 2.f)
                return fmt::format("alive|{}", pPlayer->GetUsername().c_str());
        }
        break;
    }
    return "alive";
}

// npcs/strikes.txt: who was hired to kill someone where no player is
void NpcTalkService::LoadStrikes() noexcept
{
    if (m_hasStrikes)
        return;
    m_hasStrikes = true;
    std::ifstream file(m_world.GetWorldStoreService().WorldDir() / "npcs" / "strikes.txt");
    for (std::string line; std::getline(file, line);)
    {
        const auto cParts = Split(line, '\t');
        if (cParts.size() == 3)
            m_strikes.push_back({cParts[0], cParts[1], std::strtof(cParts[2].c_str(), nullptr)});
    }
}

void NpcTalkService::SaveStrikes() const noexcept
{
    std::error_code error;
    const auto cFolder = m_world.GetWorldStoreService().WorldDir() / "npcs";
    std::filesystem::create_directories(cFolder, error);
    {
        std::ofstream file(cFolder / "strikes.tmp", std::ios::trunc);
        file.precision(9);
        for (const auto& strike : m_strikes)
            file << strike.Target << '\t' << strike.Killer << '\t' << strike.Due << '\n';
    }
    std::filesystem::rename(cFolder / "strikes.tmp", cFolder / "strikes.txt", error);
}

void NpcTalkService::UpdateStrikes() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextStrikes || !bHires || !m_world.GetWorldStoreService().IsEnabled())
        return;
    m_nextStrikes = cNow + 5s;
    LoadStrikes();
    const float cDay = m_world.GetCalendarService().GetDays();
    const size_t cBefore = m_strikes.size();
    std::erase_if(
        m_strikes,
        [&](const Strike& acStrike)
        {
            if (cDay < acStrike.Due)
                return acStrike.Due - cDay > kTriesFor; // the calendar was set back
            const auto cColon = acStrike.Target.find(':');
            if (!m_world.GetWorldMemoryService().KillFar(acStrike.Target.substr(0, cColon), static_cast<uint32_t>(std::strtoul(acStrike.Target.c_str() + cColon + 1, nullptr, 16))))
                return cDay - acStrike.Due > 0.9f / 24.f; // until the killer is back and says it didn't work
            const auto cAt = acStrike.Killer.rfind('_');
            std::string killer = acStrike.Killer.substr(0, cAt);
            std::transform(killer.begin(), killer.end(), killer.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            AddDeath(acStrike.Target, "npc", fmt::format("{}:{:06x}", killer, cAt == std::string::npos ? 0 : std::strtoul(acStrike.Killer.c_str() + cAt + 1, nullptr, 16)));
            return true;
        });
    if (m_strikes.size() != cBefore)
        SaveStrikes();
}

bool NpcTalkService::IsAlive(uint32_t aServerId) const noexcept
{
    const auto cEntity = static_cast<entt::entity>(aServerId);
    return m_world.valid(cEntity) && m_world.all_of<CharacterComponent, CellIdComponent>(cEntity) && !m_world.get<CharacterComponent>(cEntity).IsDead() && !m_world.get<CharacterComponent>(cEntity).IsPlayer();
}

void NpcTalkService::SendVoice(uint32_t aServerId, const std::string& acData) const noexcept
{
    NotifyNpcVoice voice{};
    voice.ServerId = aServerId;
    voice.Count = static_cast<uint32_t>((acData.size() + kVoiceChunk - 1) / kVoiceChunk);
    for (; voice.Index < voice.Count; ++voice.Index)
    {
        voice.Data = String(acData.data() + voice.Index * kVoiceChunk, std::min(kVoiceChunk, acData.size() - voice.Index * kVoiceChunk));
        GameServer::Get()->SendToPlayersInRange(voice, static_cast<entt::entity>(aServerId));
    }
}

// The helper sends "@0" or "@1" for who talks, then what they say
void NpcTalkService::UpdateChats() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = m_chats.begin(); it != m_chats.end();)
    {
        auto& chat = it->second;
        if (!IsAlive(it->first) || !IsAlive(chat.OtherId) || (chat.HasEnded && chat.Lines.empty() && cNow >= chat.Next))
        {
            it = m_chats.erase(it);
            continue;
        }
        while (!chat.Lines.empty() && cNow >= chat.Next)
        {
            const std::string cLine = std::move(chat.Lines.front());
            chat.Lines.pop_front();
            const uint32_t cSpeaker = chat.IsOther ? chat.OtherId : it->first;
            if (cLine[0] == '@')
            {
                chat.IsOther = cLine == "@1";
                // Both turn to each other first
                NotifyNpcTalk look{};
                look.ServerId = chat.IsOther ? chat.OtherId : it->first;
                look.PlayerServerId = chat.IsOther ? it->first : chat.OtherId;
                GameServer::Get()->SendToPlayersInRange(look, static_cast<entt::entity>(look.ServerId));
                continue;
            }
            if (cLine[0] == '~')
            {
                if (!bVoices)
                    continue;
                const std::string cVoice = FromBase64(cLine.substr(1));
                chat.Lasts = std::chrono::milliseconds(cVoice.size() * 2 * 1000 / VoiceCodec::kRate);
                SendVoice(cSpeaker, cVoice);
                continue;
            }
            if (cLine == "!brawl") // it was one word too many. Both are alive, and children never get this far
            {
                if (!bTies)
                    continue;
                spdlog::info("{} and {} start a fistfight", it->first, chat.OtherId);
                NotifyNpcTalk fight{};
                fight.ServerId = it->first;
                fight.PlayerServerId = chat.OtherId;
                fight.Action = "brawl";
                GameServer::Get()->SendToPlayersInRange(fight, static_cast<entt::entity>(it->first));
                continue;
            }
            if (cLine.rfind("!play ", 0) == 0)
            {
                Gesture(static_cast<entt::entity>(cSpeaker), cLine.substr(1), chat.IsOther ? it->first : chat.OtherId);
                continue;
            }
            if (cLine[0] == '!') // only what belongs to daily life
            {
                GoesOnTo(cSpeaker, cLine.substr(1), &m_world, chat.PlayerServerId);
                continue;
            }
            if (cLine[0] == '#')
                continue;
            NotifyNpcTalk notify{};
            notify.ServerId = cSpeaker;
            notify.PlayerServerId = chat.IsOther ? it->first : chat.OtherId;
            notify.Text = cLine.c_str();
            GameServer::Get()->SendToPlayersInRange(notify, static_cast<entt::entity>(cSpeaker));
            // As long as the games show it (TimeFor)
            chat.Next = cNow + (chat.Lasts > 0ms ? chat.Lasts + 450ms : std::chrono::milliseconds(std::clamp<size_t>(1500 + cLine.size() * 55, 3000, 12000) + 200));
            chat.Lasts = 0ms;
        }
        ++it;
    }
}

void NpcTalkService::NoteJourney(entt::entity aNpc, const std::string& acAction) noexcept
{
    static constexpr const char* s_moves[] = {"plan ", "order ", "lead ", "follow", "come", "body ", "fists", "pickup ", "fetch ", "work ", "leave ", "irons", "law ", "question"};
    if (std::none_of(std::begin(s_moves), std::end(s_moves), [&](const char* acpWord) { return acAction.rfind(acpWord, 0) == 0; }))
        return;
    if (!m_world.valid(aNpc) || !m_world.all_of<FormIdComponent, CharacterComponent, CellIdComponent, MovementComponent>(aNpc) || m_world.get<CharacterComponent>(aNpc).IsPlayer())
        return;
    const GameId cForm = m_world.get<FormIdComponent>(aNpc).Id;
    const uint64_t cKey = (static_cast<uint64_t>(cForm.ModId) << 32) | cForm.BaseId;
    m_journeys.erase(cKey);

    // "plan 12 go:@x,y,z|wait:30": only when the way is the first thing they do, and they're out on Skyrim's own map
    uint32_t id = 0;
    int at = 0;
    float x = 0.f, y = 0.f, z = 0.f;
    const auto& cCell = m_world.get<CellIdComponent>(aNpc);
    if (std::sscanf(acAction.c_str(), "plan %u %n", &id, &at) != 1 || !at || std::sscanf(acAction.c_str() + at, "go:@%f,%f,%f", &x, &y, &z) != 3 || cCell.WorldSpaceId.BaseId != 0x3C)
        return;
    // What can be done without anybody there: the way, and waiting at the end of it
    std::string steps;
    for (const std::string& cStep : Split(acAction.substr(at), '|'))
    {
        if (!steps.empty() && cStep.rfind("wait:", 0) != 0 && cStep.rfind("guard:", 0) != 0)
            break;
        steps += (steps.empty() ? "" : "|") + cStep;
    }
    std::set<uint32_t> told; // who gets this order with the talk
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (cCell.IsInRange(pPlayer->GetCellComponent(), false))
            told.insert(pPlayer->GetId());
    }
    const auto& cAt = m_world.get<MovementComponent>(aNpc).Position;
    const double cNow = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    LongWay& way = m_journeys[cKey];
    way.FormId = cForm;
    way.World = cCell.WorldSpaceId;
    way.Journey.Start(cNow, steps, {x, y, z}, {cAt.x, cAt.y, cAt.z}, std::move(told));
    spdlog::info("{:X} sets out on a long way to {:.0f} {:.0f}", cForm.BaseId, x, y);
}

void NpcTalkService::UpdateJourneys() noexcept
{
    const auto cClock = std::chrono::steady_clock::now();
    if (m_journeys.empty())
    {
        m_journeysAt = cClock;
        return;
    }
    if (cClock - m_journeysAt < std::chrono::seconds(1))
        return;
    const double cNow = std::chrono::duration<double>(cClock.time_since_epoch()).count();
    const double cSince = std::chrono::duration<double>(cClock - m_journeysAt).count();
    m_journeysAt = cClock;

    auto& store = m_world.GetWorldStoreService();
    std::vector<Player*> players;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (!store.IsEnabled() || store.IsInWorld(pPlayer))
            players.push_back(pPlayer);
    }

    const auto cView = m_world.view<FormIdComponent, CharacterComponent, CellIdComponent, MovementComponent, OwnerComponent>();
    for (auto it = m_journeys.begin(); it != m_journeys.end();)
    {
        LongWay& way = it->second;
        NpcJourney::Seen seen{};
        entt::entity found = entt::null;
        for (const auto entity : cView)
        {
            if (cView.get<FormIdComponent>(entity).Id == way.FormId)
            {
                found = entity;
                break;
            }
        }
        Player* pOwner = nullptr;
        if (found != entt::null)
        {
            const auto& cAt = cView.get<MovementComponent>(found).Position;
            pOwner = cView.get<OwnerComponent>(found).GetOwner();
            seen.IsLoaded = true;
            seen.IsElsewhere = cView.get<CellIdComponent>(found).WorldSpaceId != way.World;
            seen.IsGone = cView.get<CharacterComponent>(found).IsDead();
            seen.OwnerId = pOwner ? pOwner->GetId() : 0;
            seen.At = {cAt.x, cAt.y, cAt.z};
        }
        seen.IsGone = seen.IsGone || m_world.GetWorldMemoryService().GetFollowed(way.FormId);

        const auto cSpot = way.Journey.Spot();
        const CellIdComponent cThere(GameId{}, way.World, GridCellCoords::CalculateGridCellCoords(cSpot.X, cSpot.Y));
        std::set<uint32_t> nearby;
        for (Player* pPlayer : players)
        {
            if (pPlayer->GetCellComponent().IsInRange(cThere, false))
                nearby.insert(pPlayer->GetId());
        }

        const auto cDo = way.Journey.Step(cNow, players.empty() ? 0. : cSince, seen, nearby);
        if (cDo.What == NpcJourney::Act::kDone)
        {
            spdlog::info("{:X}'s long way is over", way.FormId.BaseId);
            it = m_journeys.erase(it);
            continue;
        }
        if (cDo.What == NpcJourney::Act::kPut)
        {
            const auto cTo = way.Journey.Spot();
            // Where a game left them before says nothing any more, what they carry stays
            std::string plugin;
            if (WorldFiles::ModIdToName(m_world, way.FormId.ModId, plugin))
            {
                std::transform(plugin.begin(), plugin.end(), plugin.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                m_world.GetWorldMemoryService().WentHome(plugin, way.FormId.BaseId);
            }
            NotifyActorTeleport notify{};
            notify.FormId = way.FormId;
            notify.WorldSpaceId = way.World;
            notify.Position = glm::vec3(cTo.X, cTo.Y, cTo.Z);
            for (Player* pPlayer : players)
            {
                if (!cDo.Who || pPlayer->GetId() == cDo.Who)
                    pPlayer->Send(notify);
            }
            spdlog::info("{:X} is on the road at {:.0f} {:.0f}, told {}", way.FormId.BaseId, cTo.X, cTo.Y, cDo.Who);
        }
        else if (cDo.What == NpcJourney::Act::kWalk && found != entt::null && pOwner && pOwner->GetCharacter())
        {
            const std::string cOrder = fmt::format("plan {} {}", static_cast<uint32_t>(static_cast<uint64_t>(cNow) % 90000 + 1), way.Journey.Steps);
            NotifyNpcTalk notify{};
            notify.ServerId = World::ToInteger(found);
            notify.PlayerServerId = World::ToInteger(*pOwner->GetCharacter());
            notify.Action = cOrder.c_str();
            pOwner->Send(notify);
            spdlog::info("{:X} walks on in the game of {}", way.FormId.BaseId, pOwner->GetUsername().c_str());
        }
        ++it;
    }
}

void NpcTalkService::OnUpdate(const UpdateEvent&) noexcept
{
    UpdateTrips();
    UpdateStrikes();
    UpdateChats();
    UpdateByes();
    UpdateIrons();
    UpdateRummages();
    UpdateJourneys();
    std::deque<Heard> lines;
    std::deque<Spoken> texts;
    {
        std::lock_guard _(m_inbox->Lock);
        lines.swap(m_inbox->Lines);
        texts.swap(m_inbox->Texts);
    }

    for (const auto& text : texts)
    {
        m_voices.erase(text.Player);
        if (Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(text.Player))
        {
            NotifyVoiceText notify{};
            notify.Id = text.Id;
            notify.Text = Cut(text.Text.c_str(), kMaxText).c_str();
            notify.HasFailed = text.HasFailed;
            pPlayer->Send(notify);
            // The Dragonborn hears it wherever he is. "~name~words" comes from an open microphone, "!rest" isn't said by anybody
            const std::string cSaid(text.Text.c_str());
            const size_t cWords = cSaid.size() > 1 && cSaid[0] == '~' ? cSaid.find('~', 1) : std::string::npos;
            if (!text.HasFailed && !cSaid.empty() && cSaid[0] != '!')
                m_world.ctx().at<DragonbornService>().Hear(pPlayer, cWords == std::string::npos ? cSaid : cSaid.substr(cWords + 1));
        }
    }

    for (const auto& line : lines)
    {
        Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(line.From.Player);
        const auto cEntity = static_cast<entt::entity>(line.From.ServerId);
        const bool cIsThere = IsAlive(line.From.ServerId);
        if (line.From.OtherId) // spoken one after the other, in UpdateChats. Gone when a player came in between.
        {
            if (auto it = m_chats.find(line.From.ServerId); it != m_chats.end() && it->second.OtherId == line.From.OtherId)
            {
                it->second.HasEnded |= line.IsEnd;
                if (!line.IsEnd && !line.Text.empty())
                    it->second.Lines.push_back(line.Text);
            }
            else if (cIsThere && line.Text.rfind("!got ", 0) == 0)
                GoesOnTo(line.From.ServerId, line.Text.substr(1));
            continue;
        }
        if (line.From.IsNote)
            continue;
        // They were hit since: no more of these words, and nobody walks off for them. What was paid or booked stays.
        const bool cIsFromBefore = line.From.Round != RoundOf(line.From.ServerId);
        if (cIsFromBefore)
        {
            static constexpr const char* s_gone[] = {"!follow", "!come", "!stay", "!lead ", "!smoke ", "!take ", "!work ", "!body ", "!order ", "!pickup ", "!fetch ", "!offer", "!play ", "!bye ", "!quiet"};
            if (line.IsEnd)
            {
                if (auto it = m_waiting.find(line.From.Player); it != m_waiting.end() && --it->second == 0)
                    m_waiting.erase(it);
                continue;
            }
            if (line.Text.empty() || (line.Text[0] != '!' && line.Text[0] != '#') || std::any_of(std::begin(s_gone), std::end(s_gone), [&](const char* acpWhat) { return line.Text.rfind(acpWhat, 0) == 0; }))
                continue;
        }
        std::string before;
        auto& answer = cIsFromBefore ? before : m_answers[line.From.ServerId];

        if (!line.IsEnd)
        {
            // The helper has booked this gold already: it goes straight to the player, wherever they or the NPC are by now
            static constexpr const char* s_forOne[] = {"!lend ", "!repay ", "!hire ", "!refund ", "!loot ", "!paid "};
            if (pPlayer && pPlayer->GetCharacter() && std::any_of(std::begin(s_forOne), std::end(s_forOne), [&](const char* acpWhat) { return line.Text.rfind(acpWhat, 0) == 0; }) &&
                IsAllowed(line.Text.substr(1), line.From.IsChild, line.From.IsGuard, line.From.IsAttacking))
            {
                spdlog::info("{} decides to {}", line.From.Name.c_str(), line.Text.substr(1));
                NotifyNpcTalk money{};
                money.ServerId = line.From.ServerId;
                money.PlayerServerId = World::ToInteger(*pPlayer->GetCharacter());
                money.Action = line.Text.substr(1).c_str();
                pPlayer->Send(money);
                continue;
            }
            if (!cIsThere || line.Text.empty())
                continue;
            NotifyNpcTalk notify{};
            notify.ServerId = line.From.ServerId;
            notify.PlayerServerId = pPlayer && pPlayer->GetCharacter() ? World::ToInteger(*pPlayer->GetCharacter()) : 0;
            if (line.Text[0] == '#') // for this player only: a job they got or finished
            {
                NotifyChatMessageBroadcast chat{};
                chat.MessageType = kSystemMessage;
                chat.PlayerName = "World";
                std::string text = line.Text.substr(1);
                Player* pReader = pPlayer;
                if (const auto cBar = text.find('|'); text[0] == '@' && cBar != std::string::npos) // the one who told them, wherever they are
                {
                    pReader = std::as_const(m_world.GetPlayerManager()).GetByUsername(String(text.substr(1, cBar - 1).c_str()));
                    text.erase(0, cBar + 1);
                }
                chat.ChatMessage = text.c_str();
                if (pReader)
                    pReader->Send(chat);
                continue;
            }
            if (line.Text[0] == '~') // how the next line sounds
            {
                if (!bVoices)
                    continue;
                SendVoice(line.From.ServerId, FromBase64(line.Text.substr(1)));
                continue;
            }
            if (line.Text[0] == '!') // what it does, not what it says
            {
                const std::string cAction = line.Text.substr(1);
                if (!IsAllowed(cAction, line.From.IsChild, line.From.IsGuard, line.From.IsAttacking))
                {
                    spdlog::warn("{} can't {}", line.From.Name.c_str(), cAction);
                    continue;
                }
                spdlog::info("{} decides to {}", line.From.Name.c_str(), cAction);
                if (pPlayer)
                    m_world.ctx().at<BattleService>().RivalDoes(cEntity, pPlayer, cAction);
                NoteJourney(cEntity, cAction);
                if (cAction.rfind("strike ", 0) == 0)
                {
                    const auto cSpace = cAction.rfind(' ');
                    LoadStrikes();
                    m_strikes.push_back({cAction.substr(7, cSpace - 7), line.From.Key, m_world.GetCalendarService().GetDays() + std::strtof(cAction.c_str() + cSpace, nullptr) / 24.f});
                    SaveStrikes();
                    continue;
                }
                if (cAction == "takehand" || cAction == "letgo")
                {
                    auto& hands = m_world.ctx().at<HandsService>();
                    if (cAction == "letgo")
                        hands.LetGo(cEntity);
                    else if (pPlayer && pPlayer->GetCharacter())
                        hands.Take(cEntity, *pPlayer->GetCharacter());
                    continue;
                }
                if (uint32_t hours = 0; std::sscanf(cAction.c_str(), "leave %u", &hours) == 1)
                {
                    if (bTrips)
                        Leave(line.From, hours);
                    continue;
                }
                if (cAction.rfind("bye ", 0) == 0)
                {
                    m_byes[line.From.ServerId] = {line.From.Player, cAction.substr(4), std::chrono::steady_clock::now(), false};
                    continue;
                }
                notify.Action = cAction.c_str();
                if (cAction == "steel hold")
                {
                    if (const auto cSide = m_world.ctx().at<BattleService>().ActsFor(cEntity); cSide && !m_steel.count(line.From.ServerId))
                        m_steel[line.From.ServerId] = {line.From.Player, std::chrono::steady_clock::now(), *cSide, false};
                }
                if (cAction == "steel free" || cAction == "steel jail")
                    EndSteel(line.From.ServerId, cAction == "steel jail");
                if (cAction == "irons")
                    m_irons[line.From.ServerId] = {line.From.Player, std::chrono::steady_clock::now()};
                if (cAction.rfind("question ", 0) == 0) // about someone else than who they talked to
                {
                    const Player* pAsked = m_world.GetPlayerManager().GetByUsername(String(cAction.substr(9).c_str()));
                    if (!pAsked || !pAsked->GetCharacter())
                        continue;
                    notify.PlayerServerId = World::ToInteger(*pAsked->GetCharacter());
                    notify.Action = "question";
                }
                else if (cAction.rfind("plan ", 0) == 0)
                    notify.Action = WithNumbers(m_world, cAction).c_str();
                GameServer::Get()->SendToPlayersInRange(notify, cEntity);
                continue;
            }
            notify.Text = line.Text.c_str();
            GameServer::Get()->SendToPlayersInRange(notify, cEntity);
            answer += (answer.empty() ? "" : " ") + line.Text;
            continue;
        }

        if (auto it = m_waiting.find(line.From.Player); it != m_waiting.end() && --it->second == 0)
            m_waiting.erase(it);

        NotifyChatMessageBroadcast chat{};
        if (line.HasFailed && pPlayer && !line.From.IsEvent)
        {
            chat.MessageType = kSystemMessage;
            chat.PlayerName = "World";
            chat.ChatMessage = line.From.Name + " has nothing to say right now.";
            pPlayer->Send(chat);
        }
        else if (!answer.empty() && cIsThere)
        {
            chat.MessageType = kLocalChat;
            chat.PlayerName = line.From.Name;
            chat.ChatMessage = answer.c_str();
            GameServer::Get()->SendToPlayersInRange(chat, cEntity);
        }
        m_answers.erase(line.From.ServerId);
    }
}
