#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

using TiltedPhoques::Vector;

// This game stands still (the world map, the journal, a book), or goes on again
struct RequestGamePause final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestGamePause;
    static constexpr size_t kMost = 512;

    RequestGamePause()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestGamePause& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && IsPaused == acRhs.IsPaused && Idle == acRhs.Idle; }

    bool IsPaused{};
    Vector<uint32_t> Idle{}; // server ids: who this game runs and can do without it meanwhile
};
