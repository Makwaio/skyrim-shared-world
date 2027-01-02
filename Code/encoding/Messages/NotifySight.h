#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// Soldiers of the war on the world map: this player's own platoon, their side and its friends, and whoever of the others somebody of those sees
struct NotifySight final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifySight;
    static constexpr uint32_t kMost = 700;
    static constexpr float kStep = 16.f; // of the world, for the numbers below

    struct Unit
    {
        enum : uint8_t
        {
            kMine,  // led by this player
            kOwn,   // of their side
            kAlly,
            kEnemy,
            kOther, // no friend and no enemy
            kPost,  // added to one of these: they hold the place they stand at
        };
        bool operator==(const Unit& acRhs) const noexcept { return Is == acRhs.Is && Side == acRhs.Side && X == acRhs.X && Y == acRhs.Y && Men == acRhs.Men && What == acRhs.What; }

        enum : uint8_t // What
        {
            kSoldiers,
            kCommander, // and those with him
            kCourier,
            kSpy,
            kThief,
            kWagon,
            kRam,
            kTrebuchet,
            kPatrol,
            kCheckpoint, // from here on: the icon of what a commander keeps to, where he was told to. They aren't counted there (01/01/2027)
            kGuard,
            kRounds,
            kAmbush, // and those who are in that cave
        };
        [[nodiscard]] uint8_t Bond() const noexcept { return Is % 5; }
        [[nodiscard]] bool IsPost() const noexcept { return Is >= kPost; }

        uint8_t Is{}, Side{};
        int16_t X{}, Y{}; // in kStep of the world
        uint16_t Men{};
        uint8_t What{};
    };

    // An outpost somebody has built, with somebody in it
    struct Post
    {
        bool operator==(const Post& acRhs) const noexcept { return Side == acRhs.Side && X == acRhs.X && Y == acRhs.Y && Place == acRhs.Place; }

        uint8_t Side{};
        int16_t X{}, Y{}; // in kStep
        static constexpr uint8_t kEmpty = 0x80;
        uint8_t Place{}; // the Id of its LookoutPlace, and kEmpty: nobody is in it

        [[nodiscard]] uint8_t GetPlace() const noexcept { return Place & 0x7F; }
        [[nodiscard]] bool IsEmpty() const noexcept { return Place & kEmpty; }
    };
    static constexpr uint32_t kMostPosts = 60;

    // The leader of a side who is seen right now, and his way: where he goes next, and where he has been
    struct Point
    {
        bool operator==(const Point& acRhs) const noexcept { return X == acRhs.X && Y == acRhs.Y; }

        int16_t X{}, Y{}; // in kStep
    };
    struct Leader
    {
        bool operator==(const Leader& acRhs) const noexcept { return Side == acRhs.Side && X == acRhs.X && Y == acRhs.Y && Men == acRhs.Men && Path == acRhs.Path && Been == acRhs.Been; }

        uint8_t Side{};
        int16_t X{}, Y{};
        uint16_t Men{}; // the army he is with
        TiltedPhoques::Vector<Point> Path{}, Been{};
    };
    static constexpr uint32_t kMostPath = 24, kMostLeaders = 32;

    // What a side is up to whose leader has a spy beside him
    struct Plan
    {
        enum : uint8_t
        {
            kAttack,
            kHelp, // men for a place of their own or of a friend
        };
        static constexpr uint16_t kUnknown = 0xFFFF;
        bool operator==(const Plan& acRhs) const noexcept { return Side == acRhs.Side && Is == acRhs.Is && From == acRhs.From && To == acRhs.To && Men == acRhs.Men && Minutes == acRhs.Minutes && Goal == acRhs.Goal; }

        uint8_t Side{}, Is{};
        Point From{}, To{};
        uint16_t Men{}, Minutes{kUnknown}; // until they set out
        TiltedPhoques::String Goal{};
    };
    static constexpr uint32_t kMostPlans = 40;

    // What they know of the place they've clicked on, as it is written there
    struct Line
    {
        enum : uint8_t
        {
            kWhite,
            kGold,
            kGreen,
            kRed,
            kGrey,
            kHead, // begins a part of its own
            kHeadGrey,
        };
        bool operator==(const Line& acRhs) const noexcept { return What == acRhs.What && Says == acRhs.Says && Tone == acRhs.Tone; }

        TiltedPhoques::String What{}, Says{};
        uint8_t Tone{};
    };
    static constexpr uint32_t kMostLines = 24;

    NotifySight()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifySight& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Units == acRhs.Units && Posts == acRhs.Posts && Leaders == acRhs.Leaders && Open == acRhs.Open && Plans == acRhs.Plans && Place == acRhs.Place && Soldiers == acRhs.Soldiers && Lines == acRhs.Lines; }

    TiltedPhoques::Vector<Unit> Units{};
    TiltedPhoques::Vector<Post> Posts{}; // their own and their friends'
    TiltedPhoques::Vector<Leader> Leaders{};
    uint64_t Open{}; // a bit for every side of which they see everything, because a spy of theirs is with its leader
    TiltedPhoques::Vector<Plan> Plans{};
    uint8_t Place{255}; // whose lines these are, 255: nobody asked
    TiltedPhoques::String Soldiers{}; // "43/120", "~40", "?"
    TiltedPhoques::Vector<Line> Lines{};
};
