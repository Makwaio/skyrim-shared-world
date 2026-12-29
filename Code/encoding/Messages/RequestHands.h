#pragma once

#include "Message.h"

// This player holds out a hand to another one, or takes the one that is held out. Or somebody this game has lets go
struct RequestHands final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestHands;

    enum Which : uint8_t
    {
        kLetGo, // Who: whoever lets go, this player or somebody this game moves
        kOffer, // Who: the player it is held out to
    };

    RequestHands()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestHands& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && What == acRhs.What && Who == acRhs.Who; }

    uint8_t What{};
    uint32_t Who{}; // server id
};
