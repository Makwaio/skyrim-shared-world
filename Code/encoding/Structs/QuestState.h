#pragma once

#include <Structs/GameId.h>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

// Shared world: how far a quest is, to compare it between players once it has settled down
struct QuestState
{
    struct Objective
    {
        uint16_t Index{};
        uint8_t State{}; // like the game has it: 1 shown, 2 and 3 completed, 4 and 5 failed

        bool operator==(const Objective& acRhs) const noexcept { return Index == acRhs.Index && State == acRhs.State; }
        // Objectives only go forward
        [[nodiscard]] uint8_t GetRank() const noexcept { return State >= 4 ? 3 : State >= 2 ? 2 : State; }
    };

    // Who or what fills one of the quest's roles
    struct Role
    {
        uint16_t Index{};
        GameId Target{};

        bool operator==(const Role& acRhs) const noexcept { return Index == acRhs.Index && Target == acRhs.Target; }
    };

    GameId Id{};
    uint8_t QuestType{};
    bool Running{};
    bool Completed{};
    TiltedPhoques::Vector<uint16_t> Stages{};
    TiltedPhoques::Vector<Objective> Objectives{};
    TiltedPhoques::Vector<Role> Roles{};
    // The stages whose lines are in this game's journal, the last one is what the player reads
    TiltedPhoques::Vector<uint16_t> Journal{};

    bool operator==(const QuestState& acRhs) const noexcept
    {
        return Id == acRhs.Id && QuestType == acRhs.QuestType && Running == acRhs.Running && Completed == acRhs.Completed && Stages == acRhs.Stages && Objectives == acRhs.Objectives && Roles == acRhs.Roles && Journal == acRhs.Journal;
    }

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    static void SerializeRoles(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<Role>& acRoles) noexcept;
    static void DeserializeRoles(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<Role>& aRoles) noexcept;
};
