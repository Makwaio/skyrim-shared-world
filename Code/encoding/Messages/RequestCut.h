#pragma once

#include "Message.h"

// Somebody was just killed with a blade or an axe, seen in the game where the blow counts. The server picks what comes off
struct RequestCut final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestCut;

    RequestCut()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestCut& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && ActorId == acRhs.ActorId && ById == acRhs.ById && Weapon == acRhs.Weapon && IsPower == acRhs.IsPower && Parts == acRhs.Parts && Armor == acRhs.Armor && Height == acRhs.Height && Side == acRhs.Side && Way == acRhs.Way;
    }

    uint32_t ActorId{};
    uint32_t ById{};    // who struck, 0 if nobody knows
    uint8_t Weapon{};   // GoreCut::Weapon
    bool IsPower{};
    uint16_t Parts{};   // that this body has, a bit for each GoreCut::Part
    uint16_t Armor{};
    uint8_t Height{50}; // of the blow, 0 at the feet and 100 at the top
    uint8_t Side{};     // 0 no telling, 1 on their left, 2 on their right
    uint8_t Way{};      // where the blow went, 256 for all around
};
