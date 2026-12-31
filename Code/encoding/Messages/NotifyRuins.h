#pragma once

#include "Message.h"

// How houses and walls stand that aren't whole, see Building and Ruin
struct NotifyRuins final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyRuins;

    struct Entry
    {
        uint16_t Building{}; // in Building::All()
        uint8_t Look{};
        uint8_t Fire{}; // 0 none, 1 small, 2 big
        bool Smokes{}, IsWorkedOn{};
        uint8_t Health{}; // in percent
        bool operator==(const Entry&) const noexcept = default;
    };

    NotifyRuins()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyRuins& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && IsAll == acRhs.IsAll && Entries == acRhs.Entries; }

    bool IsAll{}; // the others are whole
    TiltedPhoques::Vector<Entry> Entries{};
};
