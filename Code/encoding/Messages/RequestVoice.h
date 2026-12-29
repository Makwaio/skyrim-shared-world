#pragma once

#include "Message.h"

using TiltedPhoques::String;

// What a player says while holding the talk key, in pieces that are sent while they speak (VoiceCodec.h, each by itself)
struct RequestVoice final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestVoice;

    RequestVoice()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestVoice& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Id == acRhs.Id && Index == acRhs.Index && Count == acRhs.Count && Data == acRhs.Data && Names == acRhs.Names; }

    uint32_t Id{};
    uint32_t Index{};
    uint32_t Count{}; // 0 while they still speak, with the last piece how many there were
    String Data{};
    String Names{}; // who and what is around, so those names are written right
};