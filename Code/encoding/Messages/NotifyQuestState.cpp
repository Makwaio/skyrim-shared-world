#include <Messages/NotifyQuestState.h>

void NotifyQuestState::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    State.Serialize(aWriter);
}

void NotifyQuestState::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    State.Deserialize(aReader);
}
