#pragma once

#include "Message.h"

// Parts come off somebody's body (RequestCut), the same ones in every game
struct NotifyCut final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyCut;

    NotifyCut()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyCut& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && ActorId == acRhs.ActorId && Parts == acRhs.Parts && IsOld == acRhs.IsOld && Way == acRhs.Way && Force == acRhs.Force && Seed == acRhs.Seed; }

    uint32_t ActorId{};
    uint16_t Parts{}; // a bit for each GoreCut::Part. None: they're in one piece again
    bool IsOld{};     // that was a while ago, nothing flies any more
    uint8_t Way{};    // 256 for all around
    uint8_t Force{};  // of 255
    uint32_t Seed{};  // for everything that isn't said here
};
