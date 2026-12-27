#include <Messages/NotifyQuestState.h>
#include <TiltedCore/Serialization.hpp>

void NotifyQuestState::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    State.Serialize(aWriter);
    TiltedPhoques::Serialization::WriteBool(aWriter, JournalOnly);
}

void NotifyQuestState::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    State.Deserialize(aReader);
    JournalOnly = TiltedPhoques::Serialization::ReadBool(aReader);
}
