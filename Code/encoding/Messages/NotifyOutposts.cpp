#include <Messages/NotifyOutposts.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

#include <algorithm>

using TiltedPhoques::Serialization;

namespace
{
constexpr int32_t kHalf = 1 << 20; // so that no number is below 0
constexpr uint32_t kMostShouts = 8;
} // namespace

void NotifyOutposts::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    const size_t cPosts = std::min<size_t>(Posts.size(), kMost);
    Serialization::WriteVarInt(aWriter, cPosts);
    for (size_t i = 0; i < cPosts; ++i)
    {
        const Post& post = Posts[i];
        for (const int32_t cAt : {post.X, post.Y, post.Z})
            Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(std::clamp(cAt, -kHalf, kHalf) + kHalf));
        for (const uint32_t cNumber : {post.Id, uint32_t{post.Side}, uint32_t{post.Turn}, uint32_t{post.Work}, uint32_t{post.IsUp} | uint32_t{post.Burns} << 1 | uint32_t{post.IsRazed} << 2, uint32_t{post.Health}, uint32_t{post.Raises}, uint32_t{post.Up}, uint32_t{post.Takers}, uint32_t{post.Holders}, post.Watch})
            Serialization::WriteVarInt(aWriter, cNumber);
        const size_t cHands = std::min<size_t>(post.Hands.size(), kMostHands);
        Serialization::WriteVarInt(aWriter, cHands);
        for (size_t n = 0; n < cHands; ++n)
            Serialization::WriteVarInt(aWriter, post.Hands[n]);
    }
    const size_t cJobs = std::min<size_t>(Jobs.size(), kMostJobs);
    Serialization::WriteVarInt(aWriter, cJobs);
    for (size_t i = 0; i < cJobs; ++i)
    {
        for (const int32_t cAt : {Jobs[i].X, Jobs[i].Y, Jobs[i].Z})
            Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(std::clamp(cAt, -kHalf, kHalf) + kHalf));
        for (const uint32_t cNumber : {Jobs[i].Who, uint32_t{Jobs[i].Turn}, uint32_t{Jobs[i].Does}})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
    const size_t cShouts = std::min<size_t>(Shouts.size(), kMostShouts);
    Serialization::WriteVarInt(aWriter, cShouts);
    for (size_t i = 0; i < cShouts; ++i)
    {
        Serialization::WriteVarInt(aWriter, Shouts[i].Who);
        Serialization::WriteVarInt(aWriter, Shouts[i].To);
        Serialization::WriteString(aWriter, Shouts[i].Says);
    }
}

void NotifyOutposts::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    const auto cNumber = [&]() { return static_cast<uint32_t>(Serialization::ReadVarInt(aReader)); };
    Posts.clear();
    const uint32_t cPosts = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cPosts; ++i)
    {
        Post& post = Posts.emplace_back();
        for (int32_t* pAt : {&post.X, &post.Y, &post.Z})
            *pAt = static_cast<int32_t>(std::min<uint32_t>(cNumber(), 2 * kHalf)) - kHalf;
        post.Id = cNumber();
        post.Side = static_cast<uint8_t>(cNumber());
        post.Turn = static_cast<uint16_t>(cNumber() % 360);
        post.Work = static_cast<uint8_t>(std::min<uint32_t>(cNumber(), 100));
        const uint32_t cIs = cNumber();
        post.IsUp = cIs & 1;
        post.Burns = cIs >> 1 & 1;
        post.IsRazed = cIs >> 2 & 1;
        post.Health = static_cast<uint8_t>(std::min<uint32_t>(cNumber(), 100));
        post.Raises = static_cast<uint8_t>(cNumber());
        post.Up = static_cast<uint8_t>(std::min<uint32_t>(cNumber(), 100));
        post.Takers = static_cast<uint8_t>(cNumber());
        post.Holders = static_cast<uint8_t>(cNumber());
        post.Watch = cNumber();
        const uint32_t cHands = std::min(ReadCount(aReader), kMostHands);
        for (uint32_t n = 0; n < cHands; ++n)
            post.Hands.push_back(cNumber());
    }
    Jobs.clear();
    const uint32_t cJobs = std::min(ReadCount(aReader), kMostJobs);
    for (uint32_t i = 0; i < cJobs; ++i)
    {
        Job& job = Jobs.emplace_back();
        for (int32_t* pAt : {&job.X, &job.Y, &job.Z})
            *pAt = static_cast<int32_t>(std::min<uint32_t>(cNumber(), 2 * kHalf)) - kHalf;
        job.Who = cNumber();
        job.Turn = static_cast<uint16_t>(cNumber() % 360);
        job.Does = static_cast<uint8_t>(std::min<uint32_t>(cNumber(), Job::kThrough));
    }
    Shouts.clear();
    const uint32_t cShouts = std::min(ReadCount(aReader), kMostShouts);
    for (uint32_t i = 0; i < cShouts; ++i)
    {
        Shout& shout = Shouts.emplace_back();
        shout.Who = cNumber();
        shout.To = cNumber();
        shout.Says = Serialization::ReadString(aReader);
    }
}
