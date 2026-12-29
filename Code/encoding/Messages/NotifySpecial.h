#pragma once

#include "Message.h"

// What a special attack (SpecialMoves.h) does, for everybody who sees it
struct NotifySpecial final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifySpecial;

    enum Kinds : uint8_t
    {
        kEnergy, // this player has Amount thousandths left
        kStart,  // By makes the movement
        kStrike, // By's blow meets this player
        kHeal,   // By gets Amount of health back, and More of magicka
        kFreeze, // Target can't go anywhere for Ms
        kBreak,  // Target takes Amount percent more damage for Ms
        kMark,   // Target has By's mark on it for Ms, 0: they got away
        kBleed,  // the mark takes Amount of health from Target. Only for the game that deals it
        kZap,    // lightning comes down on Target. From a sword of light: By's, Amount of harm, done by Target's own game if that's a player
        kKnock,  // By's heavy blow knocks Target about, Amount says how
        kMax
    };

    NotifySpecial()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifySpecial& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && Move == acRhs.Move && Blow == acRhs.Blow && ById == acRhs.ById && TargetId == acRhs.TargetId && Amount == acRhs.Amount && More == acRhs.More && Ms == acRhs.Ms;
    }

    uint8_t Kind{};
    uint8_t Move{};
    uint8_t Blow{};
    uint32_t ById{};
    uint32_t TargetId{};
    uint32_t Amount{};
    uint32_t More{};
    uint32_t Ms{};
};
