#pragma once

#include "Message.h"

// Bare-hand martial arts (BrawlMoves.h) of this player
struct RequestBrawl final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestBrawl;

    enum Kinds : uint8_t
    {
        kHello,  // is there such a thing on this server
        kStart,  // a movement begins. Target: whoever is held meanwhile
        kStop,   // back to standing
        kStrike, // it meets another player, their own game does the harm. Amount: hundredths of a point, before the armor
        kEffect, // it does something to an NPC. Amount: which BrawlMove::Effect
        kGrab,   // Amount 1: from behind
        kLetGo,  // whoever this player holds
        kBreakFree, // from whoever holds this player
        kMax
    };

    RequestBrawl()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestBrawl& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && Move == acRhs.Move && ById == acRhs.ById && TargetId == acRhs.TargetId && Amount == acRhs.Amount; }

    uint8_t Kind{};
    uint8_t Move{}; // BrawlMove::Kind
    uint32_t ById{};
    uint32_t TargetId{};
    uint32_t Amount{};
};
