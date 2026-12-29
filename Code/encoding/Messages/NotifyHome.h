#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

using TiltedPhoques::Vector;

// What the Dragonborn has made for his house and his garden. All of it is in the mod, switched off: this says what is there by now
// and which older pieces it replaces. Sent when it changes and at every login.
struct NotifyHome final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyHome;

    // Something of his that is in no mod: a campfire, a plant, a loaf on the table. The games put it there themselves
    struct Thing
    {
        bool operator==(const Thing& acRhs) const noexcept { return Base == acRhs.Base && At == acRhs.At && Turn == acRhs.Turn && Room == acRhs.Room; }

        GameId Base{};
        Vector3_NetQuantize At{};
        uint16_t Turn{}; // degrees
        GameId Room{};   // the cell, nothing: under the open sky of Skyrim
    };

    NotifyHome()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyHome& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Shown == acRhs.Shown && Hidden == acRhs.Hidden && Things == acRhs.Things; }

    Vector<GameId> Shown{};
    Vector<GameId> Hidden{};
    Vector<Thing> Things{};
};
