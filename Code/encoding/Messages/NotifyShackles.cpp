#include <Messages/NotifyShackles.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
constexpr uint32_t kMost = 512; // of each. There are never as many
} // namespace

void NotifyShackles::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Bonds.size());
    for (const Bond& bond : Bonds)
    {
        for (const uint32_t cNumber : {bond.Who, bond.By, uint32_t{bond.How}, uint32_t{bond.Seat}, bond.Cart})
            Serialization::WriteVarInt(aWriter, cNumber);
        Serialization::WriteBool(aWriter, bond.IsLent);
    }
    Serialization::WriteVarInt(aWriter, Carts.size());
    for (const Cart& cart : Carts)
    {
        cart.World.Serialize(aWriter);
        for (const uint32_t cNumber : {cart.Id, cart.From, cart.To, cart.Way, cart.Speed, cart.Side, cart.HorseId, cart.DriverId})
            Serialization::WriteVarInt(aWriter, cNumber);
        Serialization::WriteBool(aWriter, cart.IsAround);
        Serialization::WriteVarInt(aWriter, cart.Guests.size());
        for (const uint32_t cGuest : cart.Guests)
            Serialization::WriteVarInt(aWriter, cGuest);
    }
    Serialization::WriteVarInt(aWriter, Walks.size());
    for (const Walk& walk : Walks)
    {
        Serialization::WriteVarInt(aWriter, walk.Who);
        Serialization::WriteVarInt(aWriter, walk.Victim);
        walk.At.Serialize(aWriter);
    }
    Irons.Serialize(aWriter);
    Piece.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Links.size());
    for (const Link& link : Links)
    {
        Serialization::WriteVarInt(aWriter, link.Who);
        Serialization::WriteVarInt(aWriter, link.Partner);
        Serialization::WriteVarInt(aWriter, link.Holder);
        Serialization::WriteVarInt(aWriter, link.Length);
        link.World.Serialize(aWriter);
        link.Post.Serialize(aWriter);
    }
    Serialization::WriteVarInt(aWriter, Places.size());
    for (const Place& place : Places)
    {
        Serialization::WriteVarInt(aWriter, place.Who);
        place.Where.Serialize(aWriter);
        place.At.Serialize(aWriter);
    }
}

void NotifyShackles::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    const auto cNumber = [&]() { return static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF); };
    Bonds.clear();
    const uint32_t cBonds = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cBonds; ++i)
    {
        Bond bond{};
        bond.Who = cNumber();
        bond.By = cNumber();
        bond.How = cNumber() & 0xFF;
        bond.Seat = cNumber() & 0xFF;
        bond.Cart = cNumber();
        bond.IsLent = Serialization::ReadBool(aReader);
        Bonds.push_back(bond);
    }
    Carts.clear();
    const uint32_t cCarts = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cCarts; ++i)
    {
        Cart cart{};
        cart.World.Deserialize(aReader);
        for (uint32_t* pNumber : {&cart.Id, &cart.From, &cart.To, &cart.Way, &cart.Speed, &cart.Side, &cart.HorseId, &cart.DriverId})
            *pNumber = cNumber();
        cart.IsAround = Serialization::ReadBool(aReader);
        const uint32_t cGuests = std::min(ReadCount(aReader), 16u);
        for (uint32_t j = 0; j < cGuests; ++j)
            cart.Guests.push_back(cNumber());
        Carts.push_back(std::move(cart));
    }
    Walks.clear();
    const uint32_t cWalks = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cWalks; ++i)
    {
        Walk walk{};
        walk.Who = cNumber();
        walk.Victim = cNumber();
        walk.At.Deserialize(aReader);
        Walks.push_back(walk);
    }
    Irons.Deserialize(aReader);
    Piece.Deserialize(aReader);
    Links.clear();
    const uint32_t cLinks = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cLinks; ++i)
    {
        Link link{};
        link.Who = cNumber();
        link.Partner = cNumber();
        link.Holder = cNumber();
        link.Length = cNumber();
        link.World.Deserialize(aReader);
        link.Post.Deserialize(aReader);
        Links.push_back(link);
    }
    Places.clear();
    const uint32_t cPlaces = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cPlaces; ++i)
    {
        Place place{};
        place.Who = cNumber();
        place.Where.Deserialize(aReader);
        place.At.Deserialize(aReader);
        Places.push_back(place);
    }
}
