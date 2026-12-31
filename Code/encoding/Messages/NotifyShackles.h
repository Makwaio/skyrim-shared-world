#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

#include <TiltedCore/Stl.hpp>

// Everybody whose hands are bound and every prisoner cart on the roads. All of it each time, so nobody can miss a part of it: once
// when something changes, once a second while a cart is close, and every few seconds otherwise
struct NotifyShackles final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyShackles;

    struct Bond
    {
        bool operator==(const Bond& acRhs) const noexcept { return Who == acRhs.Who && By == acRhs.By && How == acRhs.How && Seat == acRhs.Seat && Cart == acRhs.Cart && IsLent == acRhs.IsLent; }

        uint32_t Who{}, By{}; // server ids
        uint8_t How{};        // Shackles::How
        uint8_t Seat{};       // PrisonerCart::Seat
        uint32_t Cart{};
        bool IsLent{};
    };
    struct Cart
    {
        bool operator==(const Cart& acRhs) const noexcept
        {
            return Id == acRhs.Id && World == acRhs.World && From == acRhs.From && To == acRhs.To && IsAround == acRhs.IsAround && Way == acRhs.Way && Speed == acRhs.Speed && Side == acRhs.Side && HorseId == acRhs.HorseId && DriverId == acRhs.DriverId && Guests == acRhs.Guests;
        }

        uint32_t Id{};
        GameId World{};
        uint32_t From{}, To{}; // of BattleRoad
        bool IsAround{};
        uint32_t Way{};   // on it, in tenths
        uint32_t Speed{}; // in tenths. 0: it stands
        uint32_t Side{};
        uint32_t HorseId{}, DriverId{};
        TiltedPhoques::Vector<uint32_t> Guests{}; // players who aren't bound, by seat, 0 for nobody
    };

    struct Walk // whoever holds a player leads them there, to the cart
    {
        bool operator==(const Walk& acRhs) const noexcept { return Who == acRhs.Who && At == acRhs.At && Victim == acRhs.Victim; }

        uint32_t Who{};
        Vector3_NetQuantize At{};
        uint32_t Victim{}; // of a thief: whom they are to take down
    };

    struct Link // somebody in irons, and what their chain goes to
    {
        bool operator==(const Link& acRhs) const noexcept { return Who == acRhs.Who && Partner == acRhs.Partner && Holder == acRhs.Holder && Length == acRhs.Length && World == acRhs.World && Post == acRhs.Post; }

        uint32_t Who{}, Partner{}; // server ids, no partner: 0
        uint32_t Holder{};         // whoever they are dragged along by: who has the chain, or the one in front of them
        uint32_t Length{};         // how far it's let out, when somebody has had it in their hand. 0: as it was
        GameId World{};
        Vector3_NetQuantize Post{}; // the stake, all zero for none
    };

    struct Place // an NPC who is put somewhere: onto a bed in a jail, or out in front of its door again
    {
        bool operator==(const Place& acRhs) const noexcept { return Who == acRhs.Who && Where == acRhs.Where && At == acRhs.At; }

        uint32_t Who{};
        GameId Where{}; // a cell, or the world they stand in under the sky
        Vector3_NetQuantize At{};
    };

    NotifyShackles()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyShackles& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Bonds == acRhs.Bonds && Carts == acRhs.Carts && Walks == acRhs.Walks && Links == acRhs.Links && Places == acRhs.Places && Irons == acRhs.Irons && Piece == acRhs.Piece; }

    TiltedPhoques::Vector<Bond> Bonds{};
    TiltedPhoques::Vector<Cart> Carts{};
    TiltedPhoques::Vector<Walk> Walks{};
    TiltedPhoques::Vector<Link> Links{};
    TiltedPhoques::Vector<Place> Places{};
    GameId Irons{}, Piece{}; // of TogetherChains.esp
};
