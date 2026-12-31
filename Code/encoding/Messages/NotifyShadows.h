#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// Spies and couriers on the roads around a player, the thieves who are after them and the soldiers who have noticed one: what each of them
// does right now. Whoever runs somebody of them sees to it (31/12/2026 10:51 and 11:57). Once a second as long as there is anybody
struct NotifyShadows final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyShadows;
    static constexpr uint32_t kMost = 40;

    struct One
    {
        enum Kind : uint8_t
        {
            kWalks,  // there, as anybody on the road
            kHides,  // there, and sits down on his toes to watch
            kCreeps, // up behind Whom, to take them down
            kRuns,   // there, and minds nobody who hits him
            kFights, // with Whom
        };

        bool operator==(const One& acRhs) const noexcept { return Who == acRhs.Who && Whom == acRhs.Whom && X == acRhs.X && Y == acRhs.Y && Z == acRhs.Z && Does == acRhs.Does && Name == acRhs.Name; }

        uint32_t Who{}, Whom{}; // server ids
        int32_t X{}, Y{}, Z{};  // 0 0 0: his own way, as he goes already
        uint8_t Does{};
        uint8_t Name{}; // what people see over him, 0: nothing else than before
    };

    NotifyShadows()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyShadows& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && All == acRhs.All; }

    TiltedPhoques::Vector<One> All{};
};
