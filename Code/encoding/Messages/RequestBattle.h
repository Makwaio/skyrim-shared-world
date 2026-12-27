#pragma once

#include "Message.h"
#include <Structs/GameId.h>

// A player told the Jarl that they're ready, or how a battle goes in their game
struct RequestBattle final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestBattle;

    enum Wish : uint8_t
    {
        kDefend,
        kAttack,
        kGiveUp,
        kFrames, // Kind is how many a second their game shows. Every few seconds in a battle, or in a city somebody else holds
    };

    RequestBattle()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestBattle& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && What == acRhs.What && City == acRhs.City && Kind == acRhs.Kind && CityWorld == acRhs.CityWorld; }

    uint8_t What{};
    uint8_t City{}; // which of BattleGround::All
    uint8_t Kind{}; // NotifyBattle::Enemies: who comes, or who goes with the players in an attack
    GameId CityWorld{}; // where the city is in this game, the server has no way to know whether it's open
};
