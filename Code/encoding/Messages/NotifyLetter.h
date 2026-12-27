#pragma once

#include "Message.h"
#include <Structs/GameId.h>

using TiltedPhoques::String;

// What stands in a letter: the book itself is in the mod, its text only on the server. Sent when it's written and at every login.
struct NotifyLetter final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyLetter;

    NotifyLetter()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyLetter& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Book == acRhs.Book && Title == acRhs.Title && Text == acRhs.Text && IsNew == acRhs.IsNew; }

    GameId Book{};
    String Title{};
    String Text{};
    bool IsNew{};
};