#pragma once

#include "Message.h"

using TiltedPhoques::String;

// How the next line of an NPC (NotifyNpcTalk) sounds, in pieces (VoiceCodec.h)
struct NotifyNpcVoice final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyNpcVoice;

    NotifyNpcVoice()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyNpcVoice& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && ServerId == acRhs.ServerId && Index == acRhs.Index && Count == acRhs.Count && Data == acRhs.Data; }

    uint32_t ServerId{};
    uint32_t Index{};
    uint32_t Count{};
    String Data{};
};