#pragma once

#include "Message.h"

// The Dragonborn steps between a blow and whoever it was meant for. The game that moves him has seen it, the others show it and do their part
struct NotifyStep final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyStep;

    enum Way : uint8_t
    {
        kRight,
        kLate,  // the blow is there before his arm is
        kHard,  // he gives too much of it back
        kDrill, // nothing has happened yet: for so many seconds Against strikes at him to teach him, and it hurts nobody
        kOpenHand, // he puts his weapon away, steps back and holds out his empty hand to Against, for so many seconds. For is Against once more when they are going to stop
        kTaken,    // they stopped
        kRefused,  // they struck all the same
        kSits,     // Against is his guest and sits down on the next free chair
        kLulls,    // Against is an animal and falls asleep by his hand, for so many seconds
        kBares,    // only to the game that moves him: another one sees Against, an animal, go for him or for somebody beside him
        kCalled,   // a blow of his was on its way to Against, and he called it back
        kTries,    // he strikes at his post to learn that. Against is he himself, For which way he looks, in degrees, Lasts how it goes: 0 it holds, 1 too late, 2 it throws him back
    };

    static constexpr uint8_t kSleeps = 150; // seconds

    NotifyStep()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyStep& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Against == acRhs.Against && For == acRhs.For && How == acRhs.How && Lasts == acRhs.Lasts; }

    uint32_t Against{}; // server id of whoever strikes
    uint32_t For{};     // and of whoever stands behind him, 0 in a drill
    uint8_t How{};
    uint8_t Lasts{}; // seconds, of a drill
};
