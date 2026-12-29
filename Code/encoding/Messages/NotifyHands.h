#pragma once

#include "Message.h"

// Two hold hands, or one of them holds out a hand to the other. Every game that has them shows it
struct NotifyHands final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyHands;
    static constexpr uint32_t kOfferSeconds = 20;

    enum Which : uint8_t
    {
        kLetGo, // Who has let go of whoever it was
        kOffer, // Who holds out a hand to Whom
        kHold,  // both walk by themselves, as two players do
        kLed,   // Who goes along wherever Whom goes
    };

    NotifyHands()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyHands& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && What == acRhs.What && Who == acRhs.Who && Whom == acRhs.Whom; }

    uint8_t What{};
    uint32_t Who{}; // server ids
    uint32_t Whom{};
};
