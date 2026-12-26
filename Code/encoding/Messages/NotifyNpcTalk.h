#pragma once

#include "Message.h"

using TiltedPhoques::String;

// An NPC answers a player, one sentence at a time. Without text: it heard them and is thinking, or it does something.
struct NotifyNpcTalk final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyNpcTalk;

    NotifyNpcTalk()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyNpcTalk& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && ServerId == acRhs.ServerId && PlayerServerId == acRhs.PlayerServerId && Text == acRhs.Text && Action == acRhs.Action; }

    uint32_t ServerId{};
    uint32_t PlayerServerId{}; // the character it talks to
    String Text{};
    String Action{}; // smoke, follow, stay, fight or arrest, and with smoke: whose and what ("smoke theirs bong")
};
