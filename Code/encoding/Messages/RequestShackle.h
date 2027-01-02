#pragma once

#include "Message.h"

// A player ties somebody's hands, cuts them loose or tells somebody bound what to do (see Shackles on the server)
struct RequestShackle final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestShackle;

    enum Wish : uint8_t
    {
        kBind,
        kUntie,
        kTell,   // How
        kGetIn,  // the bound person, into CartId
        kIsIn,   // they sit now, says the game that has them
        kRide,   // the player, who isn't bound, takes a seat in CartId, the driver's when nobody drives and How is 1
        kGetOff, // and leaves it
        kGiveUp, // the player would let somebody tie them
        kDrive,  // the player on the driver's seat: How is 1 to go on along the road, 0 to stop
        kChains, // a lock: TargetId's chains, or whatever is here when it's 0. How is the lockpicking skill
        kDrag,   // take up the chain of TargetId's line. With one in the hand: tie it to TargetId (a horse), or with 0 off right here
        kLength, // let the chain in the hand out or take it in: How is the length in tens
        kDown,   // a leader, or the player: a soldier's blow would have killed them, and left them their last health
        kSubdue, // the same for whoever attacked a player: CartId is the soldier who struck
        kYield,  // a leader is down to their last strength and gives up
        kMax,
    };
    enum Fact : uint8_t // what only the player's game can see
    {
        kIsWilling = 1 << 0, // asleep, on the ground, gave up, or goes along with this player
        kIsNeeded = 1 << 1,  // by a quest somebody is on
        kIsChild = 1 << 2,
        kIsNobody = 1 << 3, // an animal, a dragon, something dead that walks
        kIsPinned = 1 << 4, // lies under this player, who sits on them: there is no "behind them" then
    };

    RequestShackle()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestShackle& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && What == acRhs.What && How == acRhs.How && Facts == acRhs.Facts && TargetId == acRhs.TargetId && CartId == acRhs.CartId; }

    uint8_t What{};
    uint8_t How{}; // Shackles::How
    uint8_t Facts{};
    uint32_t TargetId{};
    uint32_t CartId{};
};
