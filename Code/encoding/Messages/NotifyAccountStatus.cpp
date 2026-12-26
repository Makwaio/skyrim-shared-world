#include "NotifyAccountStatus.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyAccountStatus::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteBool(aWriter, LoggedIn);
    Serialization::WriteBool(aWriter, IsWorldHolder);
    Serialization::WriteString(aWriter, AccountName);
    Serialization::WriteString(aWriter, ResumeToken);
}

void NotifyAccountStatus::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    LoggedIn = Serialization::ReadBool(aReader);
    IsWorldHolder = Serialization::ReadBool(aReader);
    AccountName = Serialization::ReadString(aReader);
    ResumeToken = Serialization::ReadString(aReader);
}
