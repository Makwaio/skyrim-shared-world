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
    struct Army // one that walks past here. BattleRoad::Of(From, To) is the road
    {
        enum Column : uint8_t // at most one of each
        {
            kEnemies, // BattleSide::kRaider
            kFriends, // BattleSide::kFriend
            kPatrol,  // BattleSide::kHolder, those who watch the roads around their city
            kPatrolToo,
            kColumns,
        };
        uint8_t Side{}, Which{}, From{}, To{};
        uint32_t Count{};
        TiltedPhoques::Vector<uint32_t> Members{}; // of a patrol: who that is, by their number on the server

        bool operator==(const Army& acRhs) const noexcept { return Side == acRhs.Side && Which == acRhs.Which && From == acRhs.From && To == acRhs.To && Count == acRhs.Count && Members == acRhs.Members; }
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

    struct Worth // of a city, or everything a side has
    {
        uint32_t People{}, Captives{}; // these are part of them
        uint32_t GoldPerDay{};         // a day of the game
        uint32_t SoldiersPerDay{};
        uint32_t Soldiers{}, MostSoldiers{};
        uint32_t Gear{}; // of a side: how good it is, 1 to 4. 0 when there's nothing to say about it
        uint32_t Flags{}; // of a place: how many have to be taken

        bool operator==(const Worth& acRhs) const noexcept
        {
            return People == acRhs.People && Captives == acRhs.Captives && GoldPerDay == acRhs.GoldPerDay && SoldiersPerDay == acRhs.SoldiersPerDay && Soldiers == acRhs.Soldiers && MostSoldiers == acRhs.MostSoldiers && Gear == acRhs.Gear && Flags == acRhs.Flags;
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

        bool operator==(const Flag& acRhs) const noexcept { return Place == acRhs.Place && Index == acRhs.Index && Count == acRhs.Count && Side == acRhs.Side && Raises == acRhs.Raises && Up == acRhs.Up; }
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
               Relations == acRhs.Relations && CityWorth == acRhs.CityWorth && SideWorth == acRhs.SideWorth && Treasury == acRhs.Treasury && Feelings == acRhs.Feelings && Names == acRhs.Names && Standings == acRhs.Standings && Flags == acRhs.Flags && Poles == acRhs.Poles && Sworn == acRhs.Sworn && Wishes == acRhs.Wishes && Trails == acRhs.Trails && Fights == acRhs.Fights && Armies == acRhs.Armies && Volunteers == acRhs.Volunteers && Captives == acRhs.Captives;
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
    TiltedPhoques::Vector<Volunteer> Volunteers{};

    TiltedPhoques::Vector<Army> Armies{};
    TiltedPhoques::Vector<Captive> Captives{};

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
    TiltedPhoques::Vector<Trail> Trails{}; // of the armies this player can know of, every time
};
