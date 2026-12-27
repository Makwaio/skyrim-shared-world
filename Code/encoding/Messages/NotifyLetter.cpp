#include <Messages/NotifyLetter.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyLetter::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Book.Serialize(aWriter);
    Serialization::WriteString(aWriter, Title);
    Serialization::WriteString(aWriter, Text);
    Serialization::WriteBool(aWriter, IsNew);
}

void NotifyLetter::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Book.Deserialize(aReader);
    Title = Serialization::ReadString(aReader);
    Text = Serialization::ReadString(aReader);
    IsNew = Serialization::ReadBool(aReader);
}