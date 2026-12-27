#include <Messages/NotifyBattle.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyBattle::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, State);
    Serialization::WriteVarInt(aWriter, City);
    Serialization::WriteVarInt(aWriter, Kind);
    Serialization::WriteBool(aWriter, AreWeAttacking);
    Serialization::WriteBool(aWriter, IsHost);
    CityWorld.Serialize(aWriter);
    for (const uint32_t cNumber : {Attackers, AttackersLeft, Defenders, DefendersLeft, Seconds, Gold})
        Serialization::WriteVarInt(aWriter, cNumber);
    Serialization::WriteVarInt(aWriter, People.size());
    for (const uint8_t cFate : People)
        Serialization::WriteVarInt(aWriter, cFate);
    Serialization::WriteBool(aWriter, CanChildrenDie);
    for (const uint8_t cNumber : {Ally, Holder, From, Hold})
        Serialization::WriteVarInt(aWriter, cNumber);
    Serialization::WriteBool(aWriter, DoesJarlStay);
}

void NotifyBattle::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    State = Serialization::ReadVarInt(aReader) & 0xFF;
    City = Serialization::ReadVarInt(aReader) & 0xFF;
    Kind = Serialization::ReadVarInt(aReader) & 0xFF;
    AreWeAttacking = Serialization::ReadBool(aReader);
    IsHost = Serialization::ReadBool(aReader);
    CityWorld.Deserialize(aReader);
    for (uint32_t* pNumber : {&Attackers, &AttackersLeft, &Defenders, &DefendersLeft, &Seconds, &Gold})
        *pNumber = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    const uint64_t cCount = ReadCount(aReader);
    People.clear();
    for (uint64_t i = 0; i < cCount && i < 256; ++i)
        People.push_back(Serialization::ReadVarInt(aReader) & 0xFF);
    CanChildrenDie = Serialization::ReadBool(aReader);
    for (uint8_t* pNumber : {&Ally, &Holder, &From, &Hold})
        *pNumber = Serialization::ReadVarInt(aReader) & 0xFF;
    DoesJarlStay = Serialization::ReadBool(aReader);
}
