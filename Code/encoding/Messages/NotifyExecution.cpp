#include <Messages/NotifyExecution.h>

#include <TiltedCore/Serialization.hpp>

#include <algorithm>

using TiltedPhoques::Serialization;

void NotifyExecution::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Blocks);
    const size_t cShows = std::min(Shows.size(), kMostShows);
    Serialization::WriteVarInt(aWriter, cShows);
    for (size_t i = 0; i < cShows; ++i)
    {
        const Show& show = Shows[i];
        Serialization::WriteVarInt(aWriter, show.City);
        Serialization::WriteVarInt(aWriter, show.Phase);
        Serialization::WriteVarInt(aWriter, show.Since);
        Serialization::WriteVarInt(aWriter, show.Victim);
        Serialization::WriteVarInt(aWriter, show.Headsman);
        Serialization::WriteVarInt(aWriter, show.Warden);
        const size_t cGuests = std::min(show.Guests.size(), kMostGuests);
        Serialization::WriteVarInt(aWriter, cGuests);
        for (size_t k = 0; k < cGuests; ++k)
            Serialization::WriteVarInt(aWriter, show.Guests[k]);
        const size_t cLine = std::min(show.Line.size(), kMostInLine);
        Serialization::WriteVarInt(aWriter, cLine);
        for (size_t k = 0; k < cLine; ++k)
        {
            Serialization::WriteVarInt(aWriter, show.Line[k].Id);
            Serialization::WriteVarInt(aWriter, show.Line[k].Is);
        }
        const size_t cStirs = std::min(show.Stirs.size(), kMostStirred);
        Serialization::WriteVarInt(aWriter, cStirs);
        for (size_t k = 0; k < cStirs; ++k)
        {
            Serialization::WriteVarInt(aWriter, show.Stirs[k].Id);
            Serialization::WriteVarInt(aWriter, show.Stirs[k].Does);
        }
        Serialization::WriteVarInt(aWriter, show.Left);
    }
}

void NotifyExecution::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Blocks = Serialization::ReadVarInt(aReader) & 0xFFFF;
    Shows.resize(std::min<size_t>(Serialization::ReadVarInt(aReader), kMostShows));
    for (Show& show : Shows)
    {
        show.City = Serialization::ReadVarInt(aReader) & 0xFF;
        show.Phase = Serialization::ReadVarInt(aReader) & 0xFF;
        show.Since = Serialization::ReadVarInt(aReader) & 0xFFFF;
        show.Victim = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        show.Headsman = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        show.Warden = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        show.Guests.resize(std::min<size_t>(Serialization::ReadVarInt(aReader), kMostGuests));
        for (uint32_t& guest : show.Guests)
            guest = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        show.Line.resize(std::min<size_t>(Serialization::ReadVarInt(aReader), kMostInLine));
        for (Waiting& waiting : show.Line)
        {
            waiting.Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
            waiting.Is = Serialization::ReadVarInt(aReader) & 0xFF;
        }
        show.Stirs.resize(std::min<size_t>(Serialization::ReadVarInt(aReader), kMostStirred));
        for (Stirred& stirred : show.Stirs)
        {
            stirred.Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
            stirred.Does = Serialization::ReadVarInt(aReader) & 0xFF;
        }
        show.Left = Serialization::ReadVarInt(aReader) & 0xFFFF;
    }
}
