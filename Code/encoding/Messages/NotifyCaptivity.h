#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Inventory.h>
#include <Structs/Vector3_NetQuantize.h>

// Tells a player that they're locked up, how much of it is left, and that it's over. Every few seconds, and until their game has said
// that everything is back in their bag
struct NotifyCaptivity final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyCaptivity;

    enum Stage : uint8_t // as Prison::Stage
    {
        kAsks, // first their game says what they carry
        kIn,   // that is safe now. They're locked up
        kOut,  // and free, with all of it in Gear
    };

    NotifyCaptivity()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyCaptivity& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Now == acRhs.Now && IsMine == acRhs.IsMine && Why == acRhs.Why && Law == acRhs.Law && Cell == acRhs.Cell && At == acRhs.At && Seconds == acRhs.Seconds && OreLeft == acRhs.OreLeft && Ransom == acRhs.Ransom && Gear == acRhs.Gear && IsChained == acRhs.IsChained && World == acRhs.World && Post == acRhs.Post && Reach == acRhs.Reach && Partner == acRhs.Partner && IsHall == acRhs.IsHall;
    }

    uint8_t Now{};
    bool IsMine{};
    uint8_t Why{}; // Prison::Ending
    GameId Law{};  // the city's, it has a jail and a chest for what they carried
    GameId Cell{}; // where they are kept
    Vector3_NetQuantize At{};
    uint32_t Seconds{};
    uint32_t OreLeft{};
    uint32_t Ransom{};
    Inventory Gear{};
    bool IsHall{}; // no barred jail there: a hall of a new city, and its way out is locked on them
    // Ankle chains, see Chains.h on the server
    bool IsChained{};
    GameId World{};                // at work under the sky in this world: At is there, and Cell is nothing
    Vector3_NetQuantize Post{};    // the stake they can't get farther from than Reach
    uint32_t Reach{}, Partner{};   // and the body they're chained to, 0 for none
};
