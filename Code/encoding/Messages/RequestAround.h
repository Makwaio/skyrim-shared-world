#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/GridCellCoords.h>
#include <Structs/Vector3_NetQuantize.h>

using TiltedPhoques::Vector;

// How this game sees everybody around its player, once a second. The server compares it with what it knows and with the other games
struct RequestAround final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestAround;
    static constexpr size_t kMost = 384, kMostHangs = 32, kMostThings = 32;

    static constexpr uint16_t kNoClock = 1440;

    struct Seen
    {
        enum : uint32_t
        {
            kMine = 1 << 0,      // this game runs them
            kDead = 1 << 1,
            kBody = 1 << 2,      // there is something to be seen of them
            kBuilding = 1 << 3,  // not yet, but soon
            kBusy = 1 << 4,      // on the ground: nobody moves them now
            kSits = 1 << 5,
            kDrawn = 1 << 6,
            kOff = 1 << 7,       // switched off
            kElsewhere = 1 << 8, // not in the place the player is in
            kFights = 1 << 9,
            kStartsDead = 1 << 10, // a body the game put there, nobody ever saw them alive
        };

        bool operator==(const Seen& acRhs) const noexcept
        {
            return Id == acRhs.Id && Epoch == acRhs.Epoch && Flags == acRhs.Flags && Position == acRhs.Position && Wears == acRhs.Wears && Odd == acRhs.Odd && Head == acRhs.Head && Hips == acRhs.Hips;
        }

        uint32_t Id{}; // server id
        uint32_t Epoch{};
        uint32_t Flags{};
        Vector3_NetQuantize Position{};
        uint16_t Wears{}; // the same number for the same clothes in every game, 0 when it didn't look
        uint8_t Odd{};    // Around::Odd on the server
        uint8_t Head{}, Hips{}; // how high over the feet, 0 when it didn't look or they have none
    };

    // Somebody this game runs walked on the spot
    struct Hang
    {
        bool operator==(const Hang& acRhs) const noexcept { return FormId == acRhs.FormId && Position == acRhs.Position && Step == acRhs.Step && End == acRhs.End && Took == acRhs.Took; }

        GameId FormId{};
        Vector3_NetQuantize Position{};
        uint8_t Step{};  // the last thing that was tried, see NpcHangs.inl
        uint8_t End{};   // 0 free again, 1 doesn't want to go on, 2 still hangs
        uint16_t Took{}; // tenths of a second
    };

    // A door or a plant that wasn't as it is for everybody, and was put right by this game itself
    struct Thing
    {
        bool operator==(const Thing& acRhs) const noexcept { return FormId == acRhs.FormId && Kind == acRhs.Kind && Tries == acRhs.Tries && Took == acRhs.Took; }

        GameId FormId{};
        uint8_t Kind{};  // WorldMark::Type, how it should be
        uint8_t Tries{}; // 1 and more. The fourth: it doesn't stay that way
        uint16_t Took{}; // tenths of a second
    };

    RequestAround()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestAround& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && CellId == acRhs.CellId && WorldSpaceId == acRhs.WorldSpaceId && Center == acRhs.Center && IsInFight == acRhs.IsInFight && IsAll == acRhs.IsAll && People == acRhs.People && Hangs == acRhs.Hangs && Things == acRhs.Things && Minutes == acRhs.Minutes && Weather == acRhs.Weather;
    }

    GameId CellId{};       // indoors
    GameId WorldSpaceId{}; // outdoors, and the middle of what is loaded
    GridCellCoords Center{};
    bool IsInFight{};
    bool IsAll{}; // nobody was left out
    Vector<Seen> People{};
    Vector<Hang> Hangs{};
    Vector<Thing> Things{};
    uint16_t Minutes{kNoClock}; // what the clock says here, kNoClock while the player sleeps or waits
    GameId Weather{};           // outdoors
};
