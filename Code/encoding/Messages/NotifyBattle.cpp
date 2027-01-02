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
        for (const uint32_t cNumber : {worth.People, worth.Captives, worth.GoldPerDay, worth.SoldiersPerDay, worth.Soldiers, worth.MostSoldiers, worth.Gear, worth.Flags, worth.PeopleMost})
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
        for (uint32_t* pNumber : {&worth.People, &worth.Captives, &worth.GoldPerDay, &worth.SoldiersPerDay, &worth.Soldiers, &worth.MostSoldiers, &worth.Gear, &worth.Flags, &worth.PeopleMost})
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
    for (const uint8_t cNumber : {From, Hold, AttackersMind, DefendersMind})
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
        Serialization::WriteBool(aWriter, army.Halts);
        Serialization::WriteBool(aWriter, army.Runs);
        Serialization::WriteVarInt(aWriter, army.Lurks);
        Serialization::WriteVarInt(aWriter, army.Via.size());
        for (const uint8_t cPlace : army.Via)
            Serialization::WriteVarInt(aWriter, cPlace);
        Serialization::WriteVarInt(aWriter, army.Rows.size());
        if (army.Rows.empty())
            continue;
        for (const uint32_t cNumber : {static_cast<uint32_t>(army.Height), static_cast<uint32_t>(army.Turn)})
            Serialization::WriteVarInt(aWriter, cNumber);
        for (const Army::Place& place : army.Rows)
        {
            for (const uint32_t cNumber : {place.Id, static_cast<uint32_t>(place.X), static_cast<uint32_t>(place.Y)})
                Serialization::WriteVarInt(aWriter, cNumber);
        }
    }
    Serialization::WriteVarInt(aWriter, Captives.size());
    for (const Captive& captive : Captives)
    {
        Serialization::WriteVarInt(aWriter, captive.Id);
        Serialization::WriteBool(aWriter, captive.Kneels);
    }
    Serialization::WriteVarInt(aWriter, Conjures.size());
    for (const Conjured& one : Conjures)
    {
        Serialization::WriteVarInt(aWriter, one.Id);
        Serialization::WriteBool(aWriter, one.Defends);
        Serialization::WriteVarInt(aWriter, one.Is);
    }
    Serialization::WriteVarInt(aWriter, Checks.size());
    for (const Check& check : Checks)
    {
        Serialization::WriteVarInt(aWriter, check.Number);
        Serialization::WriteVarInt(aWriter, check.Who);
        Serialization::WriteVarInt(aWriter, check.Side);
        Serialization::WriteVarInt(aWriter, check.Is);
    }
    Serialization::WriteVarInt(aWriter, Hunts.size());
    for (const Hunted& hunted : Hunts)
    {
        Serialization::WriteVarInt(aWriter, hunted.Who);
        Serialization::WriteVarInt(aWriter, hunted.Side);
    }
    Serialization::WriteVarInt(aWriter, Titles.size());
    for (const Titled& titled : Titles)
    {
        Serialization::WriteVarInt(aWriter, titled.Id);
        Serialization::WriteString(aWriter, titled.Name);
    }
    Serialization::WriteVarInt(aWriter, Soldiers.size());
    for (const Numbered& soldier : Soldiers)
    {
        Serialization::WriteVarInt(aWriter, soldier.Id);
        Serialization::WriteVarInt(aWriter, soldier.No);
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
        for (const uint8_t cNumber : {flag.Place, flag.Index, flag.Count, flag.Side, flag.Raises, flag.Up, flag.Takers, flag.Holders})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    Serialization::WriteVarInt(aWriter, Away);
    Serialization::WriteVarInt(aWriter, Trails.size());
    for (const Trail& trail : Trails)
    {
        Serialization::WriteVarInt(aWriter, trail.Side);
        Serialization::WriteVarInt(aWriter, trail.Done);
        WriteBytes(aWriter, trail.Places);
        WriteBytes(aWriter, trail.Ahead);
    }
    Serialization::WriteVarInt(aWriter, Calls.size());
    for (const Call& call : Calls)
    {
        for (const uint32_t cNumber : {call.Id, static_cast<uint32_t>(call.Is), static_cast<uint32_t>(call.State), static_cast<uint32_t>(call.Side), static_cast<uint32_t>(call.Place), call.Seconds})
            Serialization::WriteVarInt(aWriter, cNumber);
        Serialization::WriteString(aWriter, call.By);
    }
    Serialization::WriteVarInt(aWriter, Poles.size());
    for (const Flag& flag : Poles)
    {
        for (const uint8_t cNumber : {flag.Place, flag.Index, flag.Count, flag.Side, flag.Raises, flag.Up, flag.Takers, flag.Holders})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    Serialization::WriteVarInt(aWriter, Sworn);
    Serialization::WriteVarInt(aWriter, Wishes.size());
    for (const Wish& wish : Wishes)
    {
        for (const uint8_t cNumber : {wish.Side, wish.What, wish.Place})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    Serialization::WriteVarInt(aWriter, Leaders.size());
    for (const Leader& leader : Leaders)
    {
        for (const uint32_t cNumber : {static_cast<uint32_t>(leader.Side), static_cast<uint32_t>(leader.Is), static_cast<uint32_t>(leader.X), static_cast<uint32_t>(leader.Y), leader.Minutes})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    Serialization::WriteVarInt(aWriter, Captains.size());
    for (const Captain& captain : Captains)
    {
        for (const uint32_t cNumber : {static_cast<uint32_t>(captain.Is), static_cast<uint32_t>(captain.To), static_cast<uint32_t>(captain.X), static_cast<uint32_t>(captain.Y), captain.Men})
            Serialization::WriteVarInt(aWriter, cNumber);
        Serialization::WriteString(aWriter, captain.Name);
    }
    Serialization::WriteVarInt(aWriter, Carriers.size());
    for (const Carrier& carrier : Carriers)
    {
        for (const uint32_t cNumber : {carrier.Id, static_cast<uint32_t>(carrier.What), static_cast<uint32_t>(carrier.Side), static_cast<uint32_t>(carrier.Is), static_cast<uint32_t>(carrier.From), static_cast<uint32_t>(carrier.To), carrier.Seconds, carrier.All})
            Serialization::WriteVarInt(aWriter, cNumber);
        Serialization::WriteBool(aWriter, carrier.IsAround);
        if (carrier.What != Carrier::kBird)
            continue;
        for (const int32_t cNumber : {carrier.X, carrier.Y, carrier.Z, carrier.ToX, carrier.ToY, carrier.ToZ})
            Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(cNumber));
    }
    Serialization::WriteVarInt(aWriter, Commands);
    Serialization::WriteVarInt(aWriter, Casts.size());
    for (const Casting& cast : Casts)
    {
        for (const uint32_t cNumber : {cast.Number, cast.Caster, static_cast<uint32_t>(cast.Side), static_cast<uint32_t>(cast.Flags), static_cast<uint32_t>(cast.X), static_cast<uint32_t>(cast.Y)})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    Serialization::WriteVarInt(aWriter, Goals.size());
    for (const Goal& goal : Goals)
    {
        Serialization::WriteVarInt(aWriter, goal.Is);
        Serialization::WriteVarInt(aWriter, goal.Side);
        Serialization::WriteBool(aWriter, goal.IsLater);
        for (const uint32_t cNumber : {static_cast<uint32_t>(goal.X), static_cast<uint32_t>(goal.Y), goal.Men})
            Serialization::WriteVarInt(aWriter, cNumber);
        Serialization::WriteString(aWriter, goal.Place);
        Serialization::WriteString(aWriter, goal.By);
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
    for (uint8_t* pNumber : {&From, &Hold, &AttackersMind, &DefendersMind})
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
        army.Halts = Serialization::ReadBool(aReader);
        army.Runs = Serialization::ReadBool(aReader);
        army.Lurks = ReadNumber(aReader);
        const uint64_t cVia = ReadCount(aReader);
        for (uint64_t place = 0; place < cVia && place < kMost; ++place)
            army.Via.push_back(ReadByte(aReader));
        if (const uint64_t cRows = ReadCount(aReader))
        {
            army.Height = static_cast<int32_t>(ReadNumber(aReader));
            army.Turn = static_cast<int32_t>(ReadNumber(aReader));
            for (uint64_t row = 0; row < cRows && row < kMost; ++row)
            {
                Army::Place place;
                place.Id = ReadNumber(aReader);
                place.X = static_cast<int32_t>(ReadNumber(aReader));
                place.Y = static_cast<int32_t>(ReadNumber(aReader));
                army.Rows.push_back(place);
            }
        }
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
    count = ReadCount(aReader);
    Conjures.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Conjured one;
        one.Id = ReadNumber(aReader);
        one.Defends = Serialization::ReadBool(aReader);
        one.Is = ReadByte(aReader);
        Conjures.push_back(one);
    }
    count = ReadCount(aReader);
    Checks.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Check check;
        check.Number = ReadNumber(aReader);
        check.Who = ReadNumber(aReader);
        check.Side = ReadByte(aReader);
        check.Is = ReadByte(aReader);
        Checks.push_back(check);
    }
    count = ReadCount(aReader);
    Hunts.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Hunted hunted;
        hunted.Who = ReadNumber(aReader);
        hunted.Side = ReadByte(aReader);
        Hunts.push_back(hunted);
    }
    count = ReadCount(aReader);
    Titles.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Titled titled;
        titled.Id = ReadNumber(aReader);
        titled.Name = Serialization::ReadString(aReader);
        Titles.push_back(titled);
    }
    count = ReadCount(aReader);
    Soldiers.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Numbered soldier;
        soldier.Id = ReadNumber(aReader);
        soldier.No = ReadNumber(aReader);
        Soldiers.push_back(soldier);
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
        for (uint8_t* pNumber : {&flag.Place, &flag.Index, &flag.Count, &flag.Side, &flag.Raises, &flag.Up, &flag.Takers, &flag.Holders})
            *pNumber = ReadByte(aReader);
        Flags.push_back(flag);
    }
    Away = static_cast<uint16_t>(ReadNumber(aReader));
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
    Calls.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Call call;
        call.Id = ReadNumber(aReader);
        for (uint8_t* pNumber : {&call.Is, &call.State, &call.Side, &call.Place})
            *pNumber = ReadByte(aReader);
        call.Seconds = ReadNumber(aReader);
        call.By = Serialization::ReadString(aReader);
        Calls.push_back(std::move(call));
    }
    count = ReadCount(aReader);
    Poles.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Flag flag;
        for (uint8_t* pNumber : {&flag.Place, &flag.Index, &flag.Count, &flag.Side, &flag.Raises, &flag.Up, &flag.Takers, &flag.Holders})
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
    count = ReadCount(aReader);
    Leaders.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Leader leader;
        leader.Side = ReadByte(aReader);
        leader.Is = ReadByte(aReader);
        leader.X = static_cast<int32_t>(ReadNumber(aReader));
        leader.Y = static_cast<int32_t>(ReadNumber(aReader));
        leader.Minutes = ReadNumber(aReader);
        Leaders.push_back(leader);
    }
    count = ReadCount(aReader);
    Captains.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Captain captain;
        captain.Is = ReadByte(aReader);
        captain.To = ReadByte(aReader);
        captain.X = static_cast<int32_t>(ReadNumber(aReader));
        captain.Y = static_cast<int32_t>(ReadNumber(aReader));
        captain.Men = ReadNumber(aReader);
        captain.Name = Serialization::ReadString(aReader);
        Captains.push_back(std::move(captain));
    }
    count = ReadCount(aReader);
    Carriers.clear();
    for (uint64_t i = 0; i < count && i < kMost; ++i)
    {
        Carrier carrier;
        carrier.Id = ReadNumber(aReader);
        for (uint8_t* pNumber : {&carrier.What, &carrier.Side, &carrier.Is, &carrier.From, &carrier.To})
            *pNumber = ReadByte(aReader);
        carrier.Seconds = ReadNumber(aReader);
        carrier.All = ReadNumber(aReader);
        carrier.IsAround = Serialization::ReadBool(aReader);
        if (carrier.What == Carrier::kBird)
        {
            for (int32_t* pNumber : {&carrier.X, &carrier.Y, &carrier.Z, &carrier.ToX, &carrier.ToY, &carrier.ToZ})
                *pNumber = static_cast<int32_t>(ReadNumber(aReader));
        }
        Carriers.push_back(carrier);
    }
    Commands = ReadByte(aReader);
    const uint64_t cCasts = ReadCount(aReader);
    Casts.clear();
    for (uint64_t i = 0; i < cCasts && i < kMost; ++i)
    {
        Casting cast;
        cast.Number = ReadNumber(aReader);
        cast.Caster = ReadNumber(aReader);
        cast.Side = ReadByte(aReader);
        cast.Flags = ReadByte(aReader);
        cast.X = static_cast<int32_t>(ReadNumber(aReader));
        cast.Y = static_cast<int32_t>(ReadNumber(aReader));
        Casts.push_back(cast);
    }
    const uint64_t cGoals = ReadCount(aReader);
    Goals.clear();
    for (uint64_t i = 0; i < cGoals && i < kMost; ++i)
    {
        Goal goal;
        goal.Is = ReadByte(aReader);
        goal.Side = ReadByte(aReader);
        goal.IsLater = Serialization::ReadBool(aReader);
        goal.X = static_cast<int32_t>(ReadNumber(aReader));
        goal.Y = static_cast<int32_t>(ReadNumber(aReader));
        goal.Men = ReadNumber(aReader);
        goal.Place = Serialization::ReadString(aReader);
        goal.By = Serialization::ReadString(aReader);
        Goals.push_back(std::move(goal));
    }
}
