#include <Messages/NotifyGates.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
constexpr uint32_t kMost = 256; // of each. There are never as many
} // namespace

void NotifyGates::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Gates.size());
    for (const Gate& gate : Gates)
    {
        for (const uint32_t cNumber : {uint32_t{gate.Index}, uint32_t{gate.Is}, uint32_t{gate.Flags}, gate.Health, gate.Holds})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    Serialization::WriteVarInt(aWriter, Rams.size());
    for (const Ram& ram : Rams)
    {
        for (const uint32_t cNumber : {ram.Id, uint32_t{ram.Gate}, uint32_t{ram.Side}, uint32_t{ram.Is}, ram.Health, ram.Way, ram.Speed, ram.Hands, ram.Blows, ram.House})
            Serialization::WriteVarInt(aWriter, cNumber);
        Serialization::WriteBool(aWriter, ram.IsBack);
    }
    Serialization::WriteVarInt(aWriter, Raised.size());
    for (const uint8_t cPlace : Raised)
        Serialization::WriteVarInt(aWriter, cPlace);
    Serialization::WriteVarInt(aWriter, Rung.size());
    for (const uint8_t cPlace : Rung)
        Serialization::WriteVarInt(aWriter, cPlace);
    Serialization::WriteVarInt(aWriter, Folk.size());
    for (const uint8_t cNumber : Folk)
        Serialization::WriteVarInt(aWriter, cNumber);
    Serialization::WriteVarInt(aWriter, Men.size());
    for (const Man& man : Men)
    {
        Serialization::WriteVarInt(aWriter, man.Number);
        Serialization::WriteVarInt(aWriter, man.Does);
        if (man.Does == Man::kHouse)
            Serialization::WriteString(aWriter, man.Door);
        else if (man.Does == Man::kFollows)
            Serialization::WriteVarInt(aWriter, man.After);
        else
        {
            for (const float cPart : {man.X, man.Y, man.Z})
                Serialization::WriteFloat(aWriter, cPart);
        }
    }
}

void NotifyGates::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    const auto cNumber = [&]() { return static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF); };
    Gates.clear();
    const uint32_t cGates = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cGates; ++i)
    {
        Gate gate{};
        for (uint8_t* pNumber : {&gate.Index, &gate.Is, &gate.Flags})
            *pNumber = cNumber() & 0xFF;
        for (uint32_t* pNumber : {&gate.Health, &gate.Holds})
            *pNumber = cNumber();
        Gates.push_back(gate);
    }
    Rams.clear();
    const uint32_t cRams = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cRams; ++i)
    {
        Ram ram{};
        ram.Id = cNumber();
        for (uint8_t* pNumber : {&ram.Gate, &ram.Side, &ram.Is})
            *pNumber = cNumber() & 0xFF;
        for (uint32_t* pNumber : {&ram.Health, &ram.Way, &ram.Speed, &ram.Hands, &ram.Blows, &ram.House})
            *pNumber = cNumber();
        ram.IsBack = Serialization::ReadBool(aReader);
        Rams.push_back(ram);
    }
    Raised.clear();
    const uint32_t cRaised = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cRaised; ++i)
        Raised.push_back(cNumber() & 0xFF);
    Rung.clear();
    const uint32_t cRung = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cRung; ++i)
        Rung.push_back(cNumber() & 0xFF);
    Folk.clear();
    const uint32_t cFolk = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cFolk; ++i)
        Folk.push_back(cNumber() & 0xFF);
    Men.clear();
    const uint32_t cMen = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cMen; ++i)
    {
        Man man{};
        man.Number = cNumber();
        man.Does = cNumber() & 0xFF;
        if (man.Does == Man::kHouse)
            man.Door = Serialization::ReadString(aReader);
        else if (man.Does == Man::kFollows)
            man.After = cNumber();
        else
        {
            for (float* pPart : {&man.X, &man.Y, &man.Z})
                *pPart = Serialization::ReadFloat(aReader);
        }
        Men.push_back(std::move(man));
    }
}
