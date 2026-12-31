#pragma once

#include "Message.h"

#include <vector>

// All executions there are right now, and where a block stands. Whatever isn't in it is over
struct NotifyExecution final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyExecution;
    static constexpr size_t kMostShows = 9, kMostGuests = 16, kMostInLine = 6, kMostStirred = 6;

    enum Phase : uint8_t
    {
        kGather, // people come, and those who are to die stand in a line
        kRead,   // the next one walks up to the block, while it's read out what for
        kReady,  // whoever dies and whoever has the axe stand on their marks
        kChop,   // pushed to their knees, and the axe goes up
        kBlow,   // it's done
        kFight,  // somebody attacks: whoever has the axe has other things to do, and the line waits
        kLeave,  // people go
        kCalledOff,
    };
    enum Fate : uint8_t
    {
        kWaits, // in the line
        kIsFree,
    };
    struct Waiting
    {
        uint32_t Id{};
        uint8_t Is{};

        bool operator==(const Waiting& acRhs) const noexcept = default;
    };
    enum How : uint8_t
    {
        kBegs,
        kProtests,
        kBlocks, // steps in front of the axe
        kAttacks,
    };
    struct Stirred // somebody who doesn't just watch
    {
        uint32_t Id{};
        uint8_t Does{};

        bool operator==(const Stirred& acRhs) const noexcept = default;
    };
    struct Show
    {
        uint8_t City{};
        uint8_t Phase{};
        uint16_t Since{}; // hundredths of a second in this phase
        uint32_t Victim{}, Headsman{}, Warden{}; // server ids. The last one may be 0
        std::vector<uint32_t> Guests; // one for each place of ExecutionGround, 0: nobody
        std::vector<Waiting> Line;    // one for each place in the line, the next one first. Id 0: nobody
        std::vector<Stirred> Stirs;   // in the order of ExecutionGround::Before
        uint16_t Left{};              // seconds until it begins, only while they gather

        bool operator==(const Show& acRhs) const noexcept = default;
    };

    NotifyExecution()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyExecution& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Blocks == acRhs.Blocks && Shows == acRhs.Shows; }

    uint16_t Blocks{}; // a bit for each city
    std::vector<Show> Shows;
};
