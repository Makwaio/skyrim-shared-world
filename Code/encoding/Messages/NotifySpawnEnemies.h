#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

#include <TiltedCore/Stl.hpp>

// Shared world: enemies the server adds. The player it goes to makes them in their game and then owns them like any NPC.
struct NotifySpawnEnemies final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifySpawnEnemies;
    static constexpr uint32_t kBattleTag = 0xFFFFFFF1; // Tag.ModId of those who fight for a city, Tag.BaseId is their side
    static constexpr uint32_t kThiefTag = 0xFFFFFFE0; // a thief of the war, Tag.BaseId is his number. See BattleService::KeepThieves
    static constexpr uint32_t kCartTag = 0xFFFFFFE1; // the horse and the driver of a prisoner cart, Tag.BaseId is its number and which of them. See ShackleService
    static constexpr uint32_t kCaptiveTag = 0xFFFFFFF2; // and of a captive, Tag.BaseId is their number
    static constexpr uint32_t kPartnerTag = 0xFFFFFFE3; // a player's training partner: only while that player wants them. See TrainingPartner in the client
    // Those only have a body while the server needs them there
    [[nodiscard]] static bool IsOurs(const GameId& acTag) noexcept { return acTag.ModId == kBattleTag || acTag.ModId == kCaptiveTag; }

    struct Member
    {
        GameId BaseId{};
        uint32_t Count{};
        bool OnHorse{}; // they come riding

        bool operator==(const Member& acRhs) const noexcept { return BaseId == acRhs.BaseId && Count == acRhs.Count && OnHorse == acRhs.OnHorse; }
    };

    NotifySpawnEnemies()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifySpawnEnemies& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Tag == acRhs.Tag && NearId == acRhs.NearId && WorldSpaceId == acRhs.WorldSpaceId && Position == acRhs.Position && WaitForCombat == acRhs.WaitForCombat && Members == acRhs.Members; }

    GameId Tag{};          // comes back in AssignCharacterRequest::SpawnTag
    GameId NearId{};       // next to this NPC, or
    GameId WorldSpaceId{}; // at this spot outdoors, or in this room
    Vector3_NetQuantize Position{};
    bool WaitForCombat{}; // it's asleep in a coffin or a wall: only once it got up and fights
    TiltedPhoques::Vector<Member> Members{};
};
