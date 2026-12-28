#pragma once

#include "Message.h"
#include <Structs/GameId.h>

using TiltedPhoques::Vector;

// What the Dragonborn has made for his house and his garden. All of it is in the mod, switched off: this says what is there by now
// and which older pieces it replaces. Sent when it changes and at every login.
struct NotifyHome final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyHome;

    NotifyHome()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyHome& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Shown == acRhs.Shown && Hidden == acRhs.Hidden; }

    Vector<GameId> Shown{};
    Vector<GameId> Hidden{};
};
