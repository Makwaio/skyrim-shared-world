#include <Messages/NotifySight.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

#include <algorithm>

using TiltedPhoques::Serialization;

namespace
{
constexpr int kHalf = 1 << 15; // so that no number is below 0
}

void NotifySight::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    const size_t cCount = std::min<size_t>(Units.size(), kMost);
    Serialization::WriteVarInt(aWriter, cCount);
    for (size_t i = 0; i < cCount; ++i)
    {
        const Unit& unit = Units[i];
        for (const uint32_t cNumber : {uint32_t{unit.Is}, uint32_t{unit.Side}, static_cast<uint32_t>(unit.X + kHalf), static_cast<uint32_t>(unit.Y + kHalf), uint32_t{unit.Men}, uint32_t{unit.What}})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    const size_t cPosts = std::min<size_t>(Posts.size(), kMostPosts);
    Serialization::WriteVarInt(aWriter, cPosts);
    for (size_t i = 0; i < cPosts; ++i)
    {
        const Post& post = Posts[i];
        for (const uint32_t cNumber : {uint32_t{post.Side}, static_cast<uint32_t>(post.X + kHalf), static_cast<uint32_t>(post.Y + kHalf), uint32_t{post.Place}})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    const auto cPoint = [&](int16_t aX, int16_t aY) {
        Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(aX + kHalf));
        Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(aY + kHalf));
    };
    const size_t cLeaders = std::min<size_t>(Leaders.size(), kMostLeaders);
    Serialization::WriteVarInt(aWriter, cLeaders);
    for (size_t i = 0; i < cLeaders; ++i)
    {
        const Leader& leader = Leaders[i];
        Serialization::WriteVarInt(aWriter, leader.Side);
        cPoint(leader.X, leader.Y);
        Serialization::WriteVarInt(aWriter, leader.Men);
        for (const auto* pPoints : {&leader.Path, &leader.Been})
        {
            const size_t cPoints = std::min<size_t>(pPoints->size(), kMostPath);
            Serialization::WriteVarInt(aWriter, cPoints);
            for (size_t k = 0; k < cPoints; ++k)
                cPoint((*pPoints)[k].X, (*pPoints)[k].Y);
        }
    }
    Serialization::WriteVarInt(aWriter, Open);
    const size_t cPlans = std::min<size_t>(Plans.size(), kMostPlans);
    Serialization::WriteVarInt(aWriter, cPlans);
    for (size_t i = 0; i < cPlans; ++i)
    {
        const Plan& plan = Plans[i];
        Serialization::WriteVarInt(aWriter, plan.Side);
        Serialization::WriteVarInt(aWriter, plan.Is);
        cPoint(plan.From.X, plan.From.Y);
        cPoint(plan.To.X, plan.To.Y);
        Serialization::WriteVarInt(aWriter, plan.Men);
        Serialization::WriteVarInt(aWriter, plan.Minutes);
        Serialization::WriteString(aWriter, plan.Goal);
    }
    Serialization::WriteVarInt(aWriter, Place);
    if (Place == 255)
        return;
    Serialization::WriteString(aWriter, Soldiers);
    const size_t cLines = std::min<size_t>(Lines.size(), kMostLines);
    Serialization::WriteVarInt(aWriter, cLines);
    for (size_t i = 0; i < cLines; ++i)
    {
        Serialization::WriteString(aWriter, Lines[i].What);
        Serialization::WriteString(aWriter, Lines[i].Says);
        Serialization::WriteVarInt(aWriter, Lines[i].Tone);
    }
}

void NotifySight::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    const auto cNumber = [&]() { return static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFF); };
    Units.clear();
    const uint32_t cCount = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cCount; ++i)
    {
        Unit unit{};
        unit.Is = cNumber() & 0xFF;
        unit.Side = cNumber() & 0xFF;
        unit.X = static_cast<int16_t>(static_cast<int>(cNumber()) - kHalf);
        unit.Y = static_cast<int16_t>(static_cast<int>(cNumber()) - kHalf);
        unit.Men = static_cast<uint16_t>(cNumber());
        unit.What = cNumber() & 0xFF;
        Units.push_back(unit);
    }
    Posts.clear();
    const uint32_t cPosts = std::min(ReadCount(aReader), kMostPosts);
    for (uint32_t i = 0; i < cPosts; ++i)
    {
        Post post{};
        post.Side = cNumber() & 0xFF;
        post.X = static_cast<int16_t>(static_cast<int>(cNumber()) - kHalf);
        post.Y = static_cast<int16_t>(static_cast<int>(cNumber()) - kHalf);
        post.Place = static_cast<uint8_t>(cNumber());
        Posts.push_back(post);
    }
    const auto cPoint = [&]() {
        const uint32_t cX = cNumber(), cY = cNumber();
        return Point{static_cast<int16_t>(static_cast<int>(cX) - kHalf), static_cast<int16_t>(static_cast<int>(cY) - kHalf)};
    };
    Leaders.clear();
    const uint32_t cLeaders = std::min(ReadCount(aReader), kMostLeaders);
    for (uint32_t i = 0; i < cLeaders; ++i)
    {
        Leader& leader = Leaders.emplace_back();
        leader.Side = cNumber() & 0xFF;
        const Point cAt = cPoint();
        leader.X = cAt.X, leader.Y = cAt.Y;
        leader.Men = static_cast<uint16_t>(cNumber());
        for (auto* pPoints : {&leader.Path, &leader.Been})
        {
            const uint32_t cPoints = std::min(ReadCount(aReader), kMostPath);
            for (uint32_t k = 0; k < cPoints; ++k)
                pPoints->push_back(cPoint());
        }
    }
    Open = Serialization::ReadVarInt(aReader);
    Plans.clear();
    const uint32_t cPlans = std::min(ReadCount(aReader), kMostPlans);
    for (uint32_t i = 0; i < cPlans; ++i)
    {
        Plan& plan = Plans.emplace_back();
        plan.Side = cNumber() & 0xFF;
        plan.Is = cNumber() & 0xFF;
        plan.From = cPoint();
        plan.To = cPoint();
        plan.Men = static_cast<uint16_t>(cNumber());
        plan.Minutes = static_cast<uint16_t>(cNumber());
        plan.Goal = Serialization::ReadString(aReader);
    }
    Lines.clear();
    Place = cNumber() & 0xFF;
    if (Place == 255)
        return;
    Soldiers = Serialization::ReadString(aReader);
    const uint32_t cLines = std::min(ReadCount(aReader), kMostLines);
    for (uint32_t i = 0; i < cLines; ++i)
    {
        Line& line = Lines.emplace_back();
        line.What = Serialization::ReadString(aReader);
        line.Says = Serialization::ReadString(aReader);
        line.Tone = cNumber() & 0xFF;
    }
}
