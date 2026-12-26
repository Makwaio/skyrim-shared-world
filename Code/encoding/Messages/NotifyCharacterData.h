#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// Shared world: the character of a player who just logged in, sent in pieces after the world.
// Mode kStored: one piece of the stored character (Index of Count). kCreateNew: the account has no character yet,
// the player makes one. kKeepCurrent: no stored character and the world is this player's own game, so the character
// they're playing becomes theirs.
struct NotifyCharacterData final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyCharacterData;

    enum Mode : uint8_t
    {
        kStored = 0,
        kCreateNew = 1,
        kKeepCurrent = 2,
    };

    NotifyCharacterData()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyCharacterData& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && CharacterMode == acRhs.CharacterMode && Index == acRhs.Index && Count == acRhs.Count && Data == acRhs.Data;
    }

    uint8_t CharacterMode{kStored};
    uint32_t Index{};
    uint32_t Count{};
    TiltedPhoques::String Data{};
};
