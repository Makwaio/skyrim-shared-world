#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

#include <TiltedCore/Stl.hpp>

// NPCs that a player sent off to do something: nobody sees them until they're back
struct NotifyNpcsAway final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyNpcsAway;

    struct Entry
    {
        GameId Id{};
        bool IsAway{}; // or back again
        bool IsVisit{};  // not hidden everywhere: they are at somebody's house, or have been
        GameId Cell{};   // there, indoors
        GameId World{};  // or outdoors. Neither: nobody can see them right now
        Vector3_NetQuantize Position{};
        uint16_t Turn{}; // degrees

        bool operator==(const Entry& acRhs) const noexcept { return Id == acRhs.Id && IsAway == acRhs.IsAway && IsVisit == acRhs.IsVisit && Cell == acRhs.Cell && World == acRhs.World && Position == acRhs.Position && Turn == acRhs.Turn; }
    };

    // What the server has switched on, so a part that causes trouble can go off without a new version
    enum Part : uint32_t
    {
        kQuietPlaces = 1,
        kTrips = 2,
        kSmokeAgain = 4,
        kVoices = 8,
        kBraveFollowers = 16,
        kStartTalks = 32,
        kTalkTogether = 64,
        kSmokeTogether = 128,
        kKillableChildren = 256,
        kLeadTheWay = 512,
        kGuardsGoBack = 1024,
        kBribes = 2048,
        kDailyLife = 4096,
        kJoints = 8192,
        kReports = 16384, // guards question players who were accused of something
        kPlans = 32768,
        kMortals = 65536, // everybody can be killed, except by a quest they are needed for
        kHires = 131072,  // players can pay NPCs to follow, rob, stab or kill someone
        kFightTalk = 16777216, // a hit or a fight breaks off what they are saying
        kShelter = 33554432, // out of the rain
        kVisits = 67108864, // friends drop by each other
        kGrief = 134217728,  // the dead are missed
        kHandOver = 536870912, // they pick up what players tell them to, and take and give things
        kRefuses = 268435456, // who turns a player away for being rude doesn't sell them anything in the game's menu either
        kFarTalk = 1073741824, // out in the open, where hardly anybody is, voices carry a lot further
        kOwnWords = 2147483648u, // the game's own greetings don't talk over what somebody just said
        kTies = 4194304, // NPCs like or hate each other, gossip, and sometimes it comes to blows
        kTowns = 8388608, // neighbours stand together against dragons and bandits
        kSleepers = 262144, // nobody talks in bed, players can wake them
        kOrders = 524288,   // whoever follows a player does what they say: wait, sneak, search, attack
        kDebts = 2097152, // haggling, loans, and coming to get the money back
        kReacts = 1048576   // NPCs say something about how a player looks and what they just did
    };

    // The first 32 are used up
    enum More : uint32_t
    {
        kParley = 1, // whoever attacks a player hears them out once
        kHeard = 2,  // the helper learns what was said in the game's own dialogue
        kStaysWith = 4, // an answer goes to whoever the player was just talking with
        kWalksAlong = 8, // a companion who stays behind is steered to the player
        kCarriesDead = 16, // the dead in town are carried to one place
        kGestures = 32, // the hands and the head take part in a talk, and a player can talk over somebody
        kLeavesWithWords = 128, // whoever goes along with a player says so before they leave
        kOddThings = 64, // people notice what's wrong with somebody close by, and it's written down
        kMeleeTurns = 256, // room between bodies in a fight, everybody has an enemy, at most eight on one
        kWatcher = 1024 // what looks wrong with somebody is put right, and the helper hears what they said and did outside of a talk (NpcWatchService)
    };

    NotifyNpcsAway()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyNpcsAway& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Npcs == acRhs.Npcs && Parts == acRhs.Parts && MoreParts == acRhs.MoreParts && TalkDistance == acRhs.TalkDistance; }

    TiltedPhoques::Vector<Entry> Npcs{};
    uint32_t Parts{};
    uint32_t MoreParts{};
    uint32_t TalkDistance{}; // in meters, to someone the player looks at or calls
};