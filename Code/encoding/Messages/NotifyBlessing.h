#pragma once

#include "Message.h"
#include <Structs/GameId.h>

// What the Dragonborn does for this player: he heals them, or the sky does what he foretold
struct NotifyBlessing final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyBlessing;

    enum Kind : uint8_t
    {
        kVampire = 1 << 0,
        kWerewolf = 1 << 1,
        kDisease = 1 << 2,
        kWounds = 1 << 3,
    };

    NotifyBlessing()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyBlessing& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && What == acRhs.What && Weather == acRhs.Weather; }

    uint8_t What{};
    GameId Weather{}; // for the game that makes the weather for everybody
};
