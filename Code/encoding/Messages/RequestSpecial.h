#pragma once

#include "Message.h"

// A special attack of this player (SpecialMoves.h), or what one of them did to somebody
struct RequestSpecial final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestSpecial;

    enum Kinds : uint8_t
    {
        kEnergy, // how much is there
        kStart,
        kStrike, // it meets another player, their own game decides what it does
        kLanded, // it did Amount of damage to Target. From the game of whoever was hit if that's a player, By is the one who struck then
        kBled,   // the mark took Amount of health from Target
        kZap,    // By's sword of light called lightning onto Target, for Amount
        kKnock,  // By's heavy blow knocked Target about, Amount says how
        kMax
    };

    RequestSpecial()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestSpecial& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && Move == acRhs.Move && Blow == acRhs.Blow && ById == acRhs.ById && TargetId == acRhs.TargetId && Amount == acRhs.Amount; }

    uint8_t Kind{};
    uint8_t Move{}; // SpecialMove::Kind
    uint8_t Blow{}; // which one of the movement's
    uint32_t ById{}; // 0 for this player
    uint32_t TargetId{};
    uint32_t Amount{};
};
