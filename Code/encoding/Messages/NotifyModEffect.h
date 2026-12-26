#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <TiltedCore/Stl.hpp>

using TiltedPhoques::String;

// Somebody else's game played this on their actor (RequestModEffect)
struct NotifyModEffect final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyModEffect;

    // The same on both ends
    enum Kind : uint8_t
    {
        kAnimation,   // Event
        kVisualPlay,  // Form, Time
        kVisualStop,  // Form
        kShaderPlay,  // Form, Time
        kShaderStop,  // Form
        kKindMax
    };

    NotifyModEffect()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyModEffect& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && ActorId == acRhs.ActorId && What == acRhs.What && Form == acRhs.Form && Event == acRhs.Event && Time == acRhs.Time; }

    uint32_t ActorId{};
    uint8_t What{};
    GameId Form{};
    String Event{};
    float Time{};
};
