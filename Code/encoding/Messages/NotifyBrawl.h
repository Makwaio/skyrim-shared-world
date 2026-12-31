#pragma once

#include "Message.h"

// Bare-hand martial arts (BrawlMoves.h) of somebody else
struct NotifyBrawl final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyBrawl;

    enum Kinds : uint8_t
    {
        kOn, // Amount 0: not on this server
        kStart,
        kStop,
        kStrike,
        kEffect,
        kHeld,  // By holds Target. Amount 1: from behind
        kFreed, // By holds Target no more. Amount 1: Target broke free
        kMax
    };

    NotifyBrawl()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyBrawl& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && Move == acRhs.Move && ById == acRhs.ById && TargetId == acRhs.TargetId && Amount == acRhs.Amount; }

    uint8_t Kind{};
    uint8_t Move{}; // BrawlMove::Kind
    uint32_t ById{};
    uint32_t TargetId{};
    uint32_t Amount{};
};
