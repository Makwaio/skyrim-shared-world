#include <Messages/NotifyBattle.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
constexpr uint64_t kMost = 256;

void WriteBytes(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<uint8_t>& acBytes) noexcept
{
    Serialization::WriteVarInt(aWriter, acBytes.size());
    for (const uint8_t cByte : acBytes)
        Serialization::WriteVarInt(aWriter, cByte);
}

uint8_t ReadByte(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    return Serialization::ReadVarInt(aReader) & 0xFF;
}

uint32_t ReadNumber(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    return Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}

void ReadBytes(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<uint8_t>& aBytes) noexcept
{
    const uint64_t cCount = ReadCount(aReader);
    aBytes.clear();
    for (uint64_t i = 0; i < cCount && i < kMost; ++i)
        aBytes.push_back(ReadByte(aReader));
}

void WriteWorth(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<NotifyBattle::Worth>& acAll) noexcept
{
    Serialization::WriteVarInt(aWriter, acAll.size());
    for (const NotifyBattle::Worth& worth : acAll)
    {
        for (const uint32_t cNumber : {worth.People, worth.Captives, worth.GoldPerDay, worth.SoldiersPerDay, worth.Soldiers, worth.MostSoldiers, worth.Gear, worth.Flags})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
}

void ReadWorth(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<NotifyBattle::Worth>& aAll) noexcept
{
    const uint64_t cCount = ReadCount(aReader);
    aAll.clear();
    for (uint64_t i = 0; i < cCount && i < kMost; ++i)
    {
        NotifyBattle::Worth worth;
        for (uint32_t* pNumber : {&worth.People, &worth.Captives, &worth.GoldPerDay, &worth.SoldiersPerDay, &worth.Soldiers, &worth.MostSoldiers, &worth.Gear, &worth.Flags})
            *pNumber = ReadNumber(aReader);
        aAll.push_back(worth);
    }
}
} // namespace

void NotifyBattle::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    for (const uint8_t cNumber : {State, City, Side})
        Serialization::WriteVarInt(aWriter, cNumber);
    Serialization::WriteBool(aWriter, AreWeAttacking);
    Serialization::WriteBool(aWriter, IsHost);
    CityWorld.Serialize(aWriter);
    for (const uint32_t cNumber : {Attackers, AttackersLeft, Defenders, DefendersLeft, Seconds, Gold})
        Serialization::WriteVarInt(aWriter, cNumber);
    WriteBytes(aWriter, People);
    Serialization::WriteBool(aWriter, CanChildrenDie);
    for (const uint8_t cNumber : {From, Hold})
        Serialization::WriteVarInt(aWriter, cNumber);
    Serialization::WriteVarInt(aWriter, Volunteers.size());
    for (const Volunteer& volunteer : Volunteers)
    {
        volunteer.Who.Serialize(aWriter);
        volunteer.Weapon.Serialize(aWriter);
    }
    Serialization::WriteVarInt(aWriter, Armies.size());
    for (const Army& army : Armies)
    {
        for (const uint8_t cNumber : {army.Side, army.Which, army.From, army.To})
            Serialization::WriteVarInt(aWriter, cNumber);
        Serialization::WriteVarInt(aWriter, army.Count);
        Serialization::WriteVarInt(aWriter, army.Members.size());
        for (const uint32_t cMember : army.Members)
            Serialization::WriteVarInt(aWriter, cMember);
    }
    Serialization::WriteVarInt(aWriter, Captives.size());
    for (const Captive& captive : Captives)
    {
        Serialization::WriteVarInt(aWriter, captive.Id);
        Serialization::WriteBool(aWriter, captive.Kneels);
    }
    WriteBytes(aWriter, Owners);
    Serialization::WriteVarInt(aWriter, Contested);
    Serialization::WriteVarInt(aWriter, Threats.size());
    for (const Threat& threat : Threats)
    {
        Serialization::WriteVarInt(aWriter, threat.City);
        Serialization::WriteVarInt(aWriter, threat.Side);
        Serialization::WriteVarInt(aWriter, threat.Seconds);
    }
    WriteBytes(aWriter, Relations);
    WriteWorth(aWriter, CityWorth);
    WriteWorth(aWriter, SideWorth);
    Serialization::WriteVarInt(aWriter, Treasury.size());
    for (const uint32_t cGold : Treasury)
        Serialization::WriteVarInt(aWriter, cGold);
    Serialization::WriteVarInt(aWriter, Feelings.size());
    for (const int8_t cFeeling : Feelings)
        Serialization::WriteVarInt(aWriter, static_cast<uint8_t>(cFeeling));
    Serialization::WriteVarInt(aWriter, Names.size());
    for (const Called& called : Names)
    {
        Serialization::WriteVarInt(aWriter, called.Side);
        Serialization::WriteString(aWriter, called.Name);
        Serialization::WriteString(aWriter, called.People);
    }
    Serialization::WriteVarInt(aWriter, Standings.size());
    for (const Standing& standing : Standings)
    {
        Serialization::WriteVarInt(aWriter, standing.Side);
        Serialization::WriteVarInt(aWriter, static_cast<uint8_t>(standing.Value));
    }
    Serialization::WriteVarInt(aWriter, Fights.size());
    for (const Fight& fight : Fights)
    {
        Serialization::WriteVarInt(aWriter, fight.City);
        if (fight.City == Fight::kOnTheRoad)
        {
            for (const int32_t cNumber : {fight.X, fight.Y, fight.Z})
                Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(cNumber));
        }
        Serialization::WriteVarInt(aWriter, fight.Troops.size());
        for (const Troop& troop : fight.Troops)
        {
            Serialization::WriteVarInt(aWriter, troop.Side);
            Serialization::WriteBool(aWriter, troop.IsAttacking);
            for (const uint32_t cNumber : {troop.Soldiers, troop.Sent, troop.Seconds})
                Serialization::WriteVarInt(aWriter, cNumber);
        }
    }
    Serialization::WriteVarInt(aWriter, Flags.size());
    for (const Flag& flag : Flags)
    {
        for (const uint8_t cNumber : {flag.Place, flag.Index, flag.Count, flag.Side, flag.Raises, flag.Up})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    Serialization::WriteVarInt(aWriter, Trails.size());
    for (const Trail& trail : Trails)
    {
        Serialization::WriteVarInt(aWriter, trail.Side);
        Serialization::WriteVarInt(aWriter, trail.Done);
        WriteBytes(aWriter, trail.Places);
        WriteBytes(aWriter, trail.Ahead);
    }
    Serialization::WriteVarInt(aWriter, Poles.size());
    for (const Flag& flag : Poles)
    {
        for (const uint8_t cNumber : {flag.Place, flag.Index, flag.Count, flag.Side, flag.Raises, flag.Up})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    Serialization::WriteVarInt(aWriter, Sworn);
    Serialization::WriteVarInt(aWriter, Wishes.size());
    for (const Wish& wish : Wishes)
    {
        for (const uint8_t cNumber : {wish.Side, wish.What, wish.Place})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
}

void NotifyBattle::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    for (uint8_t* pNumber : {&State, &City, &Side})
        *pNumber = ReadByte(aReader);
    AreWeAttacking = Serialization::ReadBool(aReader);
    IsHost = Serialization::ReadBool(aReader);
    CityWorld.Deserialize(aReader);
    for (uint32_t* pNumber : {&Attackers, &AttackersLeft, &Defenders, &DefendersLeft, &Seconds, &Gold})
        *pNumber = ReadNumber(aReader);
    ReadBytes(aReader, People);
    CanChildrenDie = Serialization::ReadBool(aReader);
    for (uint8_t* pNumber : {&From, &Hold})
        *pNumber = ReadByte(aReader);
    uint64_t count = ReadCount(aReader);
    Volunteers.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Volunteer volunteer;
        volunteer.Who.Deserialize(aReader);
        volunteer.Weapon.Deserialize(aReader);
        Volunteers.push_back(volunteer);
    }
    count = ReadCount(aReader);
    Armies.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Army army;
        for (uint8_t* pNumber : {&army.Side, &army.Which, &army.From, &army.To})
            *pNumber = ReadByte(aReader);
        army.Count = ReadNumber(aReader);
        const uint64_t cMembers = ReadCount(aReader);
        for (uint64_t member = 0; member < cMembers && member < kMost; ++member)
            army.Members.push_back(ReadNumber(aReader));
        Armies.push_back(army);
    }
    count = ReadCount(aReader);
    Captives.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Captive captive;
        captive.Id = ReadNumber(aReader);
        captive.Kneels = Serialization::ReadBool(aReader);
        Captives.push_back(captive);
    }
    ReadBytes(aReader, Owners);
    Contested = Serialization::ReadVarInt(aReader) & 0xFFFF;
    count = ReadCount(aReader);
    Threats.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Threat threat;
        threat.City = ReadByte(aReader);
        threat.Side = ReadByte(aReader);
        threat.Seconds = ReadNumber(aReader);
        Threats.push_back(threat);
    }
    ReadBytes(aReader, Relations);
    ReadWorth(aReader, CityWorth);
    ReadWorth(aReader, SideWorth);
    count = ReadCount(aReader);
    Treasury.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
        Treasury.push_back(ReadNumber(aReader));
    count = ReadCount(aReader);
    Feelings.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
        Feelings.push_back(static_cast<int8_t>(ReadByte(aReader)));
    count = ReadCount(aReader);
    Names.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Called called;
        called.Side = ReadByte(aReader);
        called.Name = Serialization::ReadString(aReader);
        called.People = Serialization::ReadString(aReader);
        Names.push_back(std::move(called));
    }
    count = ReadCount(aReader);
    Standings.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Standing standing;
        standing.Side = ReadByte(aReader);
        standing.Value = static_cast<int8_t>(ReadByte(aReader));
        Standings.push_back(standing);
    }
    count = ReadCount(aReader);
    Fights.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Fight fight;
        fight.City = ReadByte(aReader);
        if (fight.City == Fight::kOnTheRoad)
        {
            for (int32_t* pNumber : {&fight.X, &fight.Y, &fight.Z})
                *pNumber = static_cast<int32_t>(ReadNumber(aReader));
        }
        const uint64_t cTroops = ReadCount(aReader);
        for (uint64_t troops = 0; troops < cTroops && troops < kMost; ++troops)
        {
            Troop troop;
            troop.Side = ReadByte(aReader);
            troop.IsAttacking = Serialization::ReadBool(aReader);
            for (uint32_t* pNumber : {&troop.Soldiers, &troop.Sent, &troop.Seconds})
                *pNumber = ReadNumber(aReader);
            fight.Troops.push_back(troop);
        }
        Fights.push_back(std::move(fight));
    }
    count = ReadCount(aReader);
    Flags.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Flag flag;
        for (uint8_t* pNumber : {&flag.Place, &flag.Index, &flag.Count, &flag.Side, &flag.Raises, &flag.Up})
            *pNumber = ReadByte(aReader);
        Flags.push_back(flag);
    }
    count = ReadCount(aReader);
    Trails.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Trail trail;
        trail.Side = ReadByte(aReader);
        trail.Done = ReadNumber(aReader);
        ReadBytes(aReader, trail.Places);
        ReadBytes(aReader, trail.Ahead);
        Trails.push_back(std::move(trail));
    }
    count = ReadCount(aReader);
    Poles.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Flag flag;
        for (uint8_t* pNumber : {&flag.Place, &flag.Index, &flag.Count, &flag.Side, &flag.Raises, &flag.Up})
            *pNumber = ReadByte(aReader);
        Poles.push_back(flag);
    }
    Sworn = ReadByte(aReader);
    count = ReadCount(aReader);
    Wishes.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Wish wish;
        for (uint8_t* pNumber : {&wish.Side, &wish.What, &wish.Place})
            *pNumber = ReadByte(aReader);
        Wishes.push_back(wish);
    }
}
