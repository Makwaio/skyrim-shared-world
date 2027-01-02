#pragma once

#include "Message.h"
#include <Structs/GameId.h>

#include <TiltedCore/Stl.hpp>

// The war for the cities, for every player on their own: the battle around them, once a second while it lasts and once more when it's
// over (see BattleGround, and Battle on the server), the armies on the road next to them (see March), and who owns what. That last
// part comes when they join, every ten seconds, and at once when it changes. A side is always its number in BattleSide::All
struct NotifyBattle final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyBattle;

    struct Threat // an army they know of
    {
        uint8_t City{}, Side{};
        uint32_t Seconds{}; // until it's there, 0 when it is

        bool operator==(const Threat& acRhs) const noexcept { return City == acRhs.City && Side == acRhs.Side && Seconds == acRhs.Seconds; }
    };
    struct Army // one that walks past here. BattleRoad::Along(From, Via, To) is the road
    {
        enum Column : uint8_t // at most one of each
        {
            kEnemies, // BattleSide::kRaider
            kFriends, // BattleSide::kFriend
            kPatrol,  // BattleSide::kHolder, those who watch the roads around their city
            kPatrolToo,
            kMore, // whoever else is around, enemies and friends too. They have no marks on the road
            kColumns = kMore + 6,
        };
        uint8_t Side{}, Which{}, From{}, To{};
        uint32_t Count{};
        TiltedPhoques::Vector<uint32_t> Members{}; // of a patrol: who that is, by their number on the server
        bool Halts{}; // they stay where they are, their commander was told to wait
        TiltedPhoques::Vector<uint8_t> Via{}; // the places they were told to go over, in this order
        struct Place // of one of them while they wait in a formation
        {
            uint32_t Id{}; // on the server
            int32_t X{}, Y{};

            bool operator==(const Place& acRhs) const noexcept { return Id == acRhs.Id && X == acRhs.X && Y == acRhs.Y; }
        };
        int32_t Height{}, Turn{}; // of all of them, and the way they look in thousandths
        TiltedPhoques::Vector<Place> Rows{};
        uint32_t Lurks{}; // the one of them who crouches at his place, by his number on the server. 0: nobody
        bool Runs{};      // scouts and couriers: they run, they don't walk

        bool operator==(const Army& acRhs) const noexcept { return Height == acRhs.Height && Turn == acRhs.Turn && Rows == acRhs.Rows && Lurks == acRhs.Lurks && Runs == acRhs.Runs && Halts == acRhs.Halts && Via == acRhs.Via && Side == acRhs.Side && Which == acRhs.Which && From == acRhs.From && To == acRhs.To && Count == acRhs.Count && Members == acRhs.Members; }
    };
    struct Volunteer // one of the people who fights for the city, with their own weapon or this one
    {
        GameId Who{}, Weapon{};

        bool operator==(const Volunteer& acRhs) const noexcept { return Who == acRhs.Who && Weapon == acRhs.Weapon; }
    };

    struct Captive // a soldier who gave up, with the body they fought in
    {
        uint32_t Id{}; // on the server
        bool Kneels{}; // until the battle is decided

        bool operator==(const Captive& acRhs) const noexcept { return Id == acRhs.Id && Kneels == acRhs.Kneels; }
    };

    struct Casting // a power of the war that is on (WarPowers.h)
    {
        uint32_t Number{}, Caster{}; // the caster's server id
        uint8_t Side{}, Flags{};
        int32_t X{}, Y{};

        bool operator==(const Casting& acRhs) const noexcept { return Number == acRhs.Number && Caster == acRhs.Caster && Side == acRhs.Side && Flags == acRhs.Flags && X == acRhs.X && Y == acRhs.Y; }
    };

    struct Titled // a commander close by, by his own name
    {
        uint32_t Id{}; // of his body, on the server
        TiltedPhoques::String Name{};

        bool operator==(const Titled& acRhs) const noexcept { return Id == acRhs.Id && Name == acRhs.Name; }
    };

    struct Numbered // a soldier close by: the number his name and nature are made of (SoldierNames)
    {
        uint32_t Id{}; // of his body, on the server
        uint32_t No{};

        bool operator==(const Numbered& acRhs) const noexcept { return Id == acRhs.Id && No == acRhs.No; }
    };

    struct Conjured // somebody who got up again, or a creature that somebody called
    {
        enum Kind : uint8_t
        {
            kRaised,
            kAtronach,
            kGhost,
        };
        uint32_t Id{}; // on the server
        bool Defends{}; // whom they fight for
        uint8_t Is{};

        bool operator==(const Conjured& acRhs) const noexcept { return Id == acRhs.Id && Defends == acRhs.Defends && Is == acRhs.Is; }
    };

    struct Check // what men at a checkpoint call to a player of their enemies who comes by
    {
        enum Word : uint8_t
        {
            kHalt,
            kPass,
            kCaught,
        };
        uint32_t Number{}; // never the same twice, it's told for a few seconds
        uint32_t Who{};    // the player's body, on the server
        uint8_t Side{};    // whose men they are
        uint8_t Is{};

        bool operator==(const Check& acRhs) const noexcept { return Number == acRhs.Number && Who == acRhs.Who && Side == acRhs.Side && Is == acRhs.Is; }
    };
    struct Hunted // a player they found out: everybody of that side who is close goes for them
    {
        static constexpr uint8_t kServes = 0x40, kStruck = 0x20; // with the side: this player serves it, or has struck its men and meant it
        static constexpr uint8_t kCommands = kServes | kStruck; // both: this player commands for that side, its enemies want them alive
        static constexpr uint8_t kHelps = 0x80; // with the side: this one is in a fight with a player whom that side helps
        static constexpr uint8_t kFlees = 0x10; // alone with their own side: a leader who lost their city and is on the way home
        static constexpr uint8_t kGuest = kServes | kStruck | kHelps; // all three: a guest in a platoon of that side, its men and its friends' leave him be
        uint32_t Who{};
        uint8_t Side{};

        bool operator==(const Hunted& acRhs) const noexcept { return Who == acRhs.Who && Side == acRhs.Side; }
    };

    struct Worth // of a city, or everything a side has
    {
        uint32_t People{}, Captives{}; // these are part of them
        uint32_t GoldPerDay{};         // a day of the game
        uint32_t SoldiersPerDay{};
        uint32_t Soldiers{}, MostSoldiers{};
        uint32_t Gear{}; // of a side: how good it is, 1 to 4. 0 when there's nothing to say about it
        uint32_t Flags{}; // of a place: how many have to be taken
        uint32_t PeopleMost{}; // so many live there when nobody is dead. 0: nobody has counted them

        bool operator==(const Worth& acRhs) const noexcept
        {
            return People == acRhs.People && Captives == acRhs.Captives && GoldPerDay == acRhs.GoldPerDay && SoldiersPerDay == acRhs.SoldiersPerDay && Soldiers == acRhs.Soldiers && MostSoldiers == acRhs.MostSoldiers && Gear == acRhs.Gear && Flags == acRhs.Flags && PeopleMost == acRhs.PeopleMost;
        }
    };

    struct Called // a side that chose its own name
    {
        uint8_t Side{};
        TiltedPhoques::String Name{}, People{};

        bool operator==(const Called& acRhs) const noexcept { return Side == acRhs.Side && Name == acRhs.Name && People == acRhs.People; }
    };
    struct Standing // of this player with a side, from -100 to 100
    {
        uint8_t Side{};
        int8_t Value{};

        bool operator==(const Standing& acRhs) const noexcept { return Side == acRhs.Side && Value == acRhs.Value; }
    };

    struct Troop // everybody of one side in a fight, on one side of it
    {
        uint8_t Side{};
        bool IsAttacking{};
        uint32_t Soldiers{}, Sent{}; // alive, and at the beginning. 0 when that says nothing
        uint32_t Seconds{};          // until they're there, 0 when they are

        bool operator==(const Troop& acRhs) const noexcept { return Side == acRhs.Side && IsAttacking == acRhs.IsAttacking && Soldiers == acRhs.Soldiers && Sent == acRhs.Sent && Seconds == acRhs.Seconds; }
    };
    struct Fight // or only a city that nobody attacks, with those who defend it
    {
        static constexpr uint8_t kOnTheRoad = 0xFF;

        uint8_t City{};
        int32_t X{}, Y{}, Z{}; // on the road, where that is
        TiltedPhoques::Vector<Troop> Troops{}; // whoever attacks, who joined them, whose city it is, who joined those

        bool operator==(const Fight& acRhs) const noexcept { return City == acRhs.City && X == acRhs.X && Y == acRhs.Y && Z == acRhs.Z && Troops == acRhs.Troops; }
    };

    struct Flag // at a place close to this player
    {
        static constexpr uint8_t kShow = 0xFF; // as Place: a row of all of them around the player, to look at

        uint8_t Place{}, Index{}, Count{}; // of BattleMuster::FlagsAt
        uint8_t Side{}, Raises{};          // Flagpole::kNobody for none
        uint8_t Up{};                      // how far the other one is, in percent: first this one comes down, then that one goes up
        uint8_t Takers{}, Holders{};       // who stands in its ring in a fight: of those who come, and of those whose place it is

        bool operator==(const Flag& acRhs) const noexcept { return Place == acRhs.Place && Index == acRhs.Index && Count == acRhs.Count && Side == acRhs.Side && Raises == acRhs.Raises && Up == acRhs.Up && Takers == acRhs.Takers && Holders == acRhs.Holders; }
    };

    struct Wish // what the leader of a side is after
    {
        enum Kind : uint8_t
        {
            kHold,
            kTake,
            kGold,
        };
        uint8_t Side{}, What{}, Place{}; // 0xFF when it's about no place

        bool operator==(const Wish& acRhs) const noexcept { return Side == acRhs.Side && What == acRhs.What && Place == acRhs.Place; }
    };

    struct Carrier // somebody who brings a message: on a horse on the roads, or a bird in the air
    {
        enum Kind : uint8_t
        {
            kLetter, // to another ruler
            kOrders, // to the commander of an army or a place
            kBird,   // from a commander to his ruler
        };
        enum State : uint8_t
        {
            kFlies,
            kThere,
            kShot,
        };
        uint32_t Id{};
        uint8_t What{}, Side{}, Is{};
        uint8_t From{0xFF}, To{0xFF}; // on the roads, as BattleRoad counts them
        bool IsAround{};              // he took the other road
        uint32_t Seconds{}, All{};    // until he's there, and for the whole way
        int32_t X{}, Y{}, Z{}, ToX{}, ToY{}, ToZ{}; // of a bird: where it was let go, and where it's awaited

        bool operator==(const Carrier& acRhs) const noexcept
        {
            return Id == acRhs.Id && What == acRhs.What && Side == acRhs.Side && Is == acRhs.Is && From == acRhs.From && To == acRhs.To && IsAround == acRhs.IsAround && Seconds == acRhs.Seconds && All == acRhs.All && X == acRhs.X && Y == acRhs.Y && Z == acRhs.Z && ToX == acRhs.ToX &&
                   ToY == acRhs.ToY && ToZ == acRhs.ToZ;
        }
    };

    struct Captain // a commander of this player's side, with the men he has left
    {
        enum State : uint8_t
        {
            kMarches,
            kFights,
            kPatrols,
            kLeads, // a player
        };
        uint8_t Is{}, To{0xFF}; // To: the place he goes to or fights for
        int32_t X{}, Y{};
        uint32_t Men{};
        TiltedPhoques::String Name{}; // of a player. Empty: one of their own

        bool operator==(const Captain& acRhs) const noexcept { return Is == acRhs.Is && To == acRhs.To && X == acRhs.X && Y == acRhs.Y && Men == acRhs.Men && Name == acRhs.Name; }
    };

    struct Leader // of a side, where this player's side believes him to be
    {
        enum State : uint8_t
        {
            kHome, // nobody has seen him, that's where he lives
            kSeen, // not any more
            kHere, // somebody sees him right now
            kDead,
        };
        uint8_t Side{}, Is{};
        int32_t X{}, Y{};
        uint32_t Minutes{}; // since then

        bool operator==(const Leader& acRhs) const noexcept { return Side == acRhs.Side && Is == acRhs.Is && X == acRhs.X && Y == acRhs.Y && Minutes == acRhs.Minutes; }
    };

    struct Trail // where an army has walked, as long as there is one
    {
        static constexpr uint8_t kTaken = 0x80; // on a place: this army took it

        uint8_t Side{};
        uint32_t Done{}; // of the last leg, in thousandths
        // In the order they were reached, as BattleRoad counts them. The last two are where it walks now
        TiltedPhoques::Vector<uint8_t> Places{};
        // Where it goes on to after the last two, in order, the last one its goal
        TiltedPhoques::Vector<uint8_t> Ahead{};

        bool operator==(const Trail& acRhs) const noexcept { return Side == acRhs.Side && Done == acRhs.Done && Places == acRhs.Places && Ahead == acRhs.Ahead; }
    };

    NotifyBattle()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyBattle& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && State == acRhs.State && City == acRhs.City && Side == acRhs.Side && AreWeAttacking == acRhs.AreWeAttacking && IsHost == acRhs.IsHost && CityWorld == acRhs.CityWorld && Attackers == acRhs.Attackers && AttackersLeft == acRhs.AttackersLeft && Defenders == acRhs.Defenders &&
               DefendersLeft == acRhs.DefendersLeft && Seconds == acRhs.Seconds && Gold == acRhs.Gold && People == acRhs.People && CanChildrenDie == acRhs.CanChildrenDie && From == acRhs.From && Hold == acRhs.Hold && Owners == acRhs.Owners && Contested == acRhs.Contested && Threats == acRhs.Threats &&
               Relations == acRhs.Relations && CityWorth == acRhs.CityWorth && SideWorth == acRhs.SideWorth && Treasury == acRhs.Treasury && Feelings == acRhs.Feelings && Names == acRhs.Names && Standings == acRhs.Standings && Flags == acRhs.Flags && Poles == acRhs.Poles && Sworn == acRhs.Sworn && Carriers == acRhs.Carriers && Captains == acRhs.Captains && Leaders == acRhs.Leaders && Away == acRhs.Away && Wishes == acRhs.Wishes && Trails == acRhs.Trails && Calls == acRhs.Calls && Goals == acRhs.Goals && Fights == acRhs.Fights && Armies == acRhs.Armies && Volunteers == acRhs.Volunteers && Captives == acRhs.Captives && Conjures == acRhs.Conjures && Casts == acRhs.Casts && Commands == acRhs.Commands && Checks == acRhs.Checks && Hunts == acRhs.Hunts && Titles == acRhs.Titles && Soldiers == acRhs.Soldiers && AttackersMind == acRhs.AttackersMind && DefendersMind == acRhs.DefendersMind;
    }

    uint8_t State{}; // Battle::State. The next ones are only about a battle
    uint8_t City{};  // which of BattleGround::All
    uint8_t Side{};  // who attacks it
    bool AreWeAttacking{}; // the players are with those
    bool IsHost{};     // this game brings the people out of their houses
    GameId CityWorld{}; // where the city is: a world of its own, or Tamriel when it's open
    uint32_t Attackers{}, AttackersLeft{};
    uint32_t Defenders{}, DefendersLeft{};
    uint32_t Seconds{}; // in this state
    uint32_t Gold{};    // what this player gets when it's over
    TiltedPhoques::Vector<uint8_t> People{}; // Battle::Fate of each, in the order of BattleGround::People
    bool CanChildrenDie{}; // in this raid
    uint8_t From{};        // the direction the attackers come from: 1 north, 2 north-east and so on
    uint8_t Hold{};        // how far they are with taking the city, in percent
    // What each side cares for in it, two bits each. First 1 the points, 2 whoever fights them, 3 as many alive as they can. Then whoever
    // gives up: 1 is spared, 2 nobody is. Then the people: 1 left alone, 2 taken along, 3 nobody is spared
    uint8_t AttackersMind{}, DefendersMind{};
    TiltedPhoques::Vector<Volunteer> Volunteers{};

    TiltedPhoques::Vector<Army> Armies{};
    TiltedPhoques::Vector<Captive> Captives{};
    TiltedPhoques::Vector<Conjured> Conjures{}; // all of those close by, every time
    TiltedPhoques::Vector<Casting> Casts{};     // the powers that are on close by
    uint8_t Commands{0xFF};                     // the side this player commands, whose power they can cast
    TiltedPhoques::Vector<Check> Checks{};      // the same, and the next ones
    TiltedPhoques::Vector<Hunted> Hunts{};
    TiltedPhoques::Vector<Titled> Titles{};
    TiltedPhoques::Vector<Numbered> Soldiers{};

    TiltedPhoques::Vector<uint8_t> Owners{}; // of each city, in the order of BattleGround::All. A later version can have more
    uint16_t Contested{};                    // a bit for every city somebody fights for right now, as far as this player can know
    TiltedPhoques::Vector<Threat> Threats{}; // only what this player has seen or was told
    // How any two sides stand to each other: 0 enemies, 1 neutral, 2 allies, first 0 and 1, then 0 and 2 up to the last two. Only there
    // when somebody joins and when it changes, otherwise it's empty and nothing is new
    TiltedPhoques::Vector<uint8_t> Relations{};
    // The same goes for these, they're also there once a minute. Of a city, in the order of BattleGround::All, Soldiers are its guards.
    // Of a side, in the order of BattleSide::All, they're all it has. Behind the cities come the villages, as in Owners
    TiltedPhoques::Vector<Worth> CityWorth{}, SideWorth{};
    TiltedPhoques::Vector<Wish> Wishes{}; // of every leader, they come together with these
    TiltedPhoques::Vector<uint32_t> Treasury{}; // the gold of each side
    // These come together with Relations. What any two think of each other, from -100 to 100 and in the same order, then every side
    // with a name of its own, and how this player stands to those who count that
    TiltedPhoques::Vector<int8_t> Feelings{};
    TiltedPhoques::Vector<Called> Names{};
    TiltedPhoques::Vector<Standing> Standings{};
    // Who fights whom, as far as this player can know, and who guards the other cities. Empty when nothing is new
    TiltedPhoques::Vector<Fight> Fights{};
    TiltedPhoques::Vector<Flag> Flags{}; // all of those close by, every time
    TiltedPhoques::Vector<Flag> Poles{}; // and those far away that somebody is taking, as far as this player can know
    uint8_t Sworn{0xFF};                 // the side this player serves, at the War Table
    TiltedPhoques::Vector<Leader> Leaders{};
    uint16_t Away{}; // a bit for every leader who is not in his hall
    TiltedPhoques::Vector<Captain> Captains{};
    TiltedPhoques::Vector<Carrier> Carriers{}; // those of this player's side, and every bird that is near
    TiltedPhoques::Vector<Trail> Trails{}; // of the armies this player can know of, every time
    struct Call // a commander who asks this player for help, or waits for them (WarAsks.h)
    {
        uint32_t Id{};
        uint8_t Is{}, State{}, Side{}, Place{};
        uint32_t Seconds{};
        TiltedPhoques::String By{};

        bool operator==(const Call& acRhs) const noexcept { return Id == acRhs.Id && Is == acRhs.Is && State == acRhs.State && Side == acRhs.Side && Place == acRhs.Place && Seconds == acRhs.Seconds && By == acRhs.By; }
    };
    TiltedPhoques::Vector<Call> Calls{};
    struct Goal // where a commander has sent this player: on their compass and their map (BattleGoals.inl). The first one comes first
    {
        enum : uint8_t
        {
            kAttack,
            kDefend,
            kReinforce,
            kPatrol,
            kHold,
            kMeet, // the men they are to lead wait there
            kHelp, // they said yes to a commander who asked, see Calls
            kStay, // with the commander they have joined
        };
        uint8_t Is{}, Side{};
        bool IsLater{}; // after the one before it
        int32_t X{}, Y{};
        uint32_t Men{};
        TiltedPhoques::String Place{}, By{};

        bool operator==(const Goal& acRhs) const noexcept { return Is == acRhs.Is && Side == acRhs.Side && IsLater == acRhs.IsLater && X == acRhs.X && Y == acRhs.Y && Men == acRhs.Men && Place == acRhs.Place && By == acRhs.By; }
    };
    TiltedPhoques::Vector<Goal> Goals{};
};
