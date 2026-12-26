#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Inventory.h>

#include <TiltedCore/Stl.hpp>

// Shared world: NPCs this player's game still has alive, but someone killed them already
struct NotifyActorsKilled final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyActorsKilled;

    struct Entry
    {
        GameId Id{};
        bool Strip{}; // empty the body too: it was looted when they were killed
        bool HasBody{}; // what was left on it is known, that's what it gets
        Inventory Body{};
        bool Alive{}; // the other way round: dead in this game, but somebody brought them back

        bool operator==(const Entry& acRhs) const noexcept { return Id == acRhs.Id && Strip == acRhs.Strip && HasBody == acRhs.HasBody && Body == acRhs.Body && Alive == acRhs.Alive; }
    };

    NotifyActorsKilled()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyActorsKilled& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Actors == acRhs.Actors; }

    TiltedPhoques::Vector<Entry> Actors{};
};
