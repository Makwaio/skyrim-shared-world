#pragma once

#include "Message.h"
#include <Structs/GameId.h>

// How a battle goes in a player's game, every few seconds as long as they're in one or around a city
struct RequestBattle final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestBattle;

    RequestBattle()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestBattle& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && City == acRhs.City && Frames == acRhs.Frames && CityWorld == acRhs.CityWorld && Bird == acRhs.Bird; }

    uint8_t City{};     // which of BattleGround::All
    uint8_t Frames{};   // how many a second their game shows
    uint32_t Bird{};    // this player has shot that one, then the rest means nothing. 0: none
    GameId CityWorld{}; // where the city is in this game, the server has no way to know whether it's open
};
