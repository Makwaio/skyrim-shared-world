#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <TiltedCore/Stl.hpp>

using TiltedPhoques::String;

// Something a mod from the server's pack plays on an actor of this game: an animation, smoke, a glow
struct RequestModEffect final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestModEffect;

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

    RequestModEffect()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestModEffect& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && ActorId == acRhs.ActorId && What == acRhs.What && Form == acRhs.Form && Event == acRhs.Event && Time == acRhs.Time; }

    uint32_t ActorId{};
    uint8_t What{};
    GameId Form{};
    String Event{};
    float Time{};
};
