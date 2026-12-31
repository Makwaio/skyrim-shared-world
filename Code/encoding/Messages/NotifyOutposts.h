#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// The outposts close to a player, the towers that soldiers put up beside the roads: every game places the wood by itself. With whoever
// builds one, who keeps watch up there, and what somebody comes running to say. And who repairs gates and houses, and where (31/12 12:30)
struct NotifyOutposts final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyOutposts;
    static constexpr uint32_t kMost = 24, kMostHands = 6, kMostJobs = 192;

    struct Post
    {
        bool operator==(const Post& acRhs) const noexcept
        {
            return Id == acRhs.Id && Side == acRhs.Side && X == acRhs.X && Y == acRhs.Y && Z == acRhs.Z && Turn == acRhs.Turn && Work == acRhs.Work && IsUp == acRhs.IsUp && Burns == acRhs.Burns && Raises == acRhs.Raises && Up == acRhs.Up && Takers == acRhs.Takers && Holders == acRhs.Holders && Watch == acRhs.Watch && Health == acRhs.Health && IsRazed == acRhs.IsRazed && Hands == acRhs.Hands;
        }

        uint32_t Id{};
        uint8_t Side{};
        int32_t X{}, Y{}, Z{}; // the ground under it
        uint16_t Turn{};       // degrees, the ladder is behind it
        uint8_t Work{};        // in a hundred
        bool IsUp{};           // somebody looks out from there
        bool Burns{};
        uint8_t Raises{0xFF}, Up{};  // who is taking it (0xFF nobody), and how far they are, in percent
        uint8_t Takers{}, Holders{}; // who stands around it, in the ring
        uint8_t Health{100};   // in a hundred
        bool IsRazed{};        // those at it tear it down
        uint32_t Watch{};      // server id of the soldier who belongs up there
        TiltedPhoques::Vector<uint32_t> Hands{}; // and of those who build, repair or tear it down
    };
    struct Job // of a soldier or guard who mends something
    {
        enum Kind : uint8_t
        {
            kHammer,
            kPick,
            kBucket, // it burns
            kSmash,  // with his weapon
            kThrough, // on foot through a gap in a wall
        };

        bool operator==(const Job& acRhs) const noexcept { return Who == acRhs.Who && X == acRhs.X && Y == acRhs.Y && Z == acRhs.Z && Turn == acRhs.Turn && Does == acRhs.Does; }

        uint32_t Who{}; // server id
        int32_t X{}, Y{}, Z{};
        uint16_t Turn{}; // degrees, where he looks
        uint8_t Does{};
    };
    struct Shout
    {
        bool operator==(const Shout& acRhs) const noexcept { return Who == acRhs.Who && To == acRhs.To && Says == acRhs.Says; }

        uint32_t Who{}, To{}; // server ids. To: the player he runs to first, 0: he calls it out where he is
        TiltedPhoques::String Says{};
    };

    NotifyOutposts()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyOutposts& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Posts == acRhs.Posts && Jobs == acRhs.Jobs && Shouts == acRhs.Shouts; }

    TiltedPhoques::Vector<Post> Posts{};
    TiltedPhoques::Vector<Job> Jobs{};
    TiltedPhoques::Vector<Shout> Shouts{};
};
