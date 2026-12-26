#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// Shared world: Tells a player whether they are logged in and whether they hold the world (save and upload it on request).
struct NotifyAccountStatus final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyAccountStatus;

    NotifyAccountStatus()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyAccountStatus& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && LoggedIn == acRhs.LoggedIn && IsWorldHolder == acRhs.IsWorldHolder && AccountName == acRhs.AccountName && ResumeToken == acRhs.ResumeToken; }

    bool LoggedIn{};
    bool IsWorldHolder{};
    TiltedPhoques::String AccountName{};
    // One-time code to log back in without the password after reconnecting (!resume)
    TiltedPhoques::String ResumeToken{};
};
