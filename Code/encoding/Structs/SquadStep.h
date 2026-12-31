#pragma once

#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

#include <cstdint>

/**
 * @brief One thing a player tells some of their men to do. Every game gets it, whoever runs a man there sees to it.
 */
struct SquadStep
{
    enum Kind : uint8_t
    {
        kFollow,   // behind their player, fights whoever is close
        kHold,     // each one stays where he stands now
        kDefend,   // around X, Y, Z, and out against whoever comes near
        kAttack,   // Target, then whoever is around there. Afterwards they come back
        kTake,     // to X, Y, Z, a flag when there's one, and they keep it
        kPatrol,   // round after round through Place, or around X, Y, Z without one
        kFallBack, // to their player without a fight, then they follow
        kLineUp,   // in ranks in front of X, Y, Z, facing it
        kKinds,
    };
    static constexpr uint32_t kNobody = 0xFFFFFFFF;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
    bool operator==(const SquadStep&) const noexcept = default;

    uint8_t What{};
    uint32_t Target{kNobody};     // server id
    int32_t Place{-1}, Flag{-1};  // of BattleRoad, and which of its flags
    int32_t X{}, Y{}, Z{};
    int32_t Angle{};              // where their player looked, in thousandths
    TiltedPhoques::String Name;   // "point B"
};
