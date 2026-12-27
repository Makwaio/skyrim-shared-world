#pragma once

#include "Message.h"
#include <Structs/GameId.h>

#include <TiltedCore/Stl.hpp>

// A battle for a city, once a second while it lasts and once more when it's over (see BattleGround, and Battle on the server)
struct NotifyBattle final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyBattle;

    enum Enemies : uint8_t // who comes, or whose city it is
    {
        kImperials,
        kArgonians,
        kStormcloaks,
        kWhiterun, // the Jarl's own men
    };

    NotifyBattle()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyBattle& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && State == acRhs.State && City == acRhs.City && Kind == acRhs.Kind && AreWeAttacking == acRhs.AreWeAttacking && IsHost == acRhs.IsHost && CityWorld == acRhs.CityWorld && Attackers == acRhs.Attackers && AttackersLeft == acRhs.AttackersLeft && Defenders == acRhs.Defenders &&
               DefendersLeft == acRhs.DefendersLeft && Seconds == acRhs.Seconds && Gold == acRhs.Gold && People == acRhs.People && CanChildrenDie == acRhs.CanChildrenDie && Ally == acRhs.Ally && Holder == acRhs.Holder && From == acRhs.From && Hold == acRhs.Hold && DoesJarlStay == acRhs.DoesJarlStay;
    }

    uint8_t State{}; // Battle::State
    uint8_t City{};  // which of BattleGround::All
    uint8_t Kind{};  // of enemies
    bool AreWeAttacking{};
    bool IsHost{};     // this game brings the people out of their houses
    GameId CityWorld{}; // where the city is: a world of its own, or Tamriel when it's open
    uint32_t Attackers{}, AttackersLeft{};
    uint32_t Defenders{}, DefendersLeft{};
    uint32_t Seconds{}; // in this state
    uint32_t Gold{};    // what this player gets when it's over
    TiltedPhoques::Vector<uint8_t> People{}; // Battle::Fate of each, in the order of BattleGround::People
    bool CanChildrenDie{}; // in this raid
    uint8_t Ally{};        // who goes with the players in an attack
    uint8_t Holder{};      // whoever took the first city and has it since then, plus one. 0 while it's its own
    uint8_t From{};        // the side the attackers come from: 1 north, 2 north-east and so on, 0 for all of them
    uint8_t Hold{};        // how far they are with taking the city, in percent
    bool DoesJarlStay{};   // somebody needs him where he is
};
