#pragma once

#include "Message.h"

using TiltedPhoques::String;

// What the server understood of a RequestVoice. Empty: nothing.
struct NotifyVoiceText final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyVoiceText;

    NotifyVoiceText()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyVoiceText& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Id == acRhs.Id && Text == acRhs.Text && HasFailed == acRhs.HasFailed; }

    uint32_t Id{};
    String Text{};
    bool HasFailed{}; // nobody there to write it out, not a matter of what was said
};