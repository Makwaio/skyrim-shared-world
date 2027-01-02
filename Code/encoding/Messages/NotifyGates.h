#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// The gates of cities and settlements that the server keeps, and the rams in front of them. All that this player should know of each
// time: when something changes, once a second while a ram rolls close by, and every few seconds otherwise
struct NotifyGates final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyGates;

    enum : uint8_t
    {
        kLetsIn = 1 << 0, // the guards let this player through the small door
        kRings = 1 << 1,  // the bell of the place
    };
    struct Gate
    {
        bool operator==(const Gate& acRhs) const noexcept { return Index == acRhs.Index && Is == acRhs.Is && Flags == acRhs.Flags && Health == acRhs.Health && Holds == acRhs.Holds; }

        uint8_t Index{}; // in CityGate::All()
        uint8_t Is{};    // Gates::State
        uint8_t Flags{};
        uint32_t Health{}; // in thousandths. Of a broken one: how far they are with the new one
        uint32_t Holds{};  // what a whole one does
    };
    static constexpr uint32_t kCampIds = 0x40000000; // the numbers of those that wait in their camp
    static constexpr uint8_t kInCamp = 4;            // Is of those. Others are Gates::Ram::Is
    // A trebuchet goes as a ram too: Gate is its place, Blows the stones it has thrown, Way, Speed and House where the last one went
    static constexpr uint8_t kTrebuchet = 5;
    static constexpr uint32_t kTrebIds = 0x20000000; // and the army's number. In a camp: kYardIds and the place
    static constexpr uint32_t kYardIds = kCampIds + 0x10000;
    static constexpr uint32_t kPostIds = 0x60000000; // an outpost that somebody strikes (RequestGate), and its number

    struct Ram
    {
        bool operator==(const Ram& acRhs) const noexcept { return Id == acRhs.Id && Gate == acRhs.Gate && Side == acRhs.Side && Is == acRhs.Is && Health == acRhs.Health && Way == acRhs.Way && Speed == acRhs.Speed && IsBack == acRhs.IsBack && Hands == acRhs.Hands && Blows == acRhs.Blows && House == acRhs.House; }

        uint32_t Id{};
        uint8_t Gate{}, Side{}, Is{}; // Gates::Ram::Doing
        uint32_t Health{};
        uint32_t Way{};   // on CityGate::Way, and on On behind it
        uint32_t Speed{}; // a second
        bool IsBack{};    // it rolls away from the gate
        uint32_t Hands{}, Blows{};
        uint32_t House{}; // what the barracks it goes on to still holds, in thousandths. 0: it has nothing to do behind the gate
    };

    struct Man // a villager who was told something alone
    {
        enum : uint8_t { kGoes, kStays, kHouse, kFollows };
        static constexpr uint32_t kPlayers = 0x10000; // After: a player and their number, below that a villager
        bool operator==(const Man& acRhs) const noexcept { return Number == acRhs.Number && Does == acRhs.Does && X == acRhs.X && Y == acRhs.Y && Z == acRhs.Z && After == acRhs.After && Door == acRhs.Door; }

        uint32_t Number{}; // in FolkList.inl
        uint8_t Does{};
        float X{}, Y{}, Z{};
        uint32_t After{};
        TiltedPhoques::String Door{}; // "1a6f4:Skyrim.esm"
    };

    NotifyGates()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyGates& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Gates == acRhs.Gates && Rams == acRhs.Rams && Raised == acRhs.Raised && Rung == acRhs.Rung && Folk == acRhs.Folk && Men == acRhs.Men; }

    TiltedPhoques::Vector<Gate> Gates{};
    TiltedPhoques::Vector<Ram> Rams{};
    TiltedPhoques::Vector<uint8_t> Raised{}; // the places whose walls stand, wherever the player is
    TiltedPhoques::Vector<uint8_t> Rung{};   // the places near the player whose bell rings
    // Where the villagers of a place have to be: always the place and behind it the other place, or one of these. For everybody
    static constexpr uint8_t kFolkIn = 0xFF, kFolkBack = 0xFE; // at home behind their doors; they were away and are on their way home
    // While the bell is in force, beside those above: the villagers go into the town hall (NpcHall.inl), and the soldiers of the side
    // that holds the place come in behind the walls (kGarrison + that side, BattleGarrison.inl)
    static constexpr uint8_t kFolkHall = 0xFD, kGarrison = 0xC0;
    TiltedPhoques::Vector<uint8_t> Folk{};
    TiltedPhoques::Vector<Man> Men{};
};
