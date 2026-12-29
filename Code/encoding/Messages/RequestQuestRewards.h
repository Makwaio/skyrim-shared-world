#pragma once

#include "Message.h"
#include <Structs/GameId.h>

#include <TiltedCore/Stl.hpp>

// Shared world: a quest reward (an item or gold, a spell or power, or a shout). The server writes down every reward
// anyone's game gets and gives each account the ones it doesn't have yet, also while they were offline.
struct QuestReward
{
    enum Kind : uint8_t
    {
        kItem = 0,
        kSpell = 1,
        kShout = 2,
        // An item a quest marks as its own (can't be dropped). A report says which of the quest's items it is (the alias id)
        // in Stage; from the server, Stage is how many of them the player should hold by now, and Count how many to add.
        kQuestItem = 3,
        // Only from the server, the Dragonborn takes back what was stolen from him: a spell out of their head, a thing out of their bag
        kUnlearn = 4,
        kTakeBack = 5,
        // Only from the server: he puts an enchantment into a piece they carry. Which one and for what stands in QuestName
        kImbue = 6,
        // Only from the server: a piece of theirs he worked on (dyed) comes back as fine as it was. Count is how fine, in hundredths
        kFine = 7,
    };

    uint32_t Id{}; // the server's reward id (0 in a player's report)
    uint8_t RewardKind{kItem};
    GameId Quest{}; // none for shouts (word walls)
    uint16_t Stage{};
    GameId Form{};
    int32_t Count{1};
    TiltedPhoques::String QuestName{};

    bool operator==(const QuestReward& acRhs) const noexcept
    {
        return Id == acRhs.Id && RewardKind == acRhs.RewardKind && Quest == acRhs.Quest && Stage == acRhs.Stage && Form == acRhs.Form && Count == acRhs.Count &&
               QuestName == acRhs.QuestName;
    }

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
};

// Found: rewards this player's game just got. Received: server reward ids this game has now given its player.
struct RequestQuestRewards final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestQuestRewards;

    RequestQuestRewards()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestQuestRewards& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Found == acRhs.Found && Received == acRhs.Received; }

    TiltedPhoques::Vector<QuestReward> Found{};
    TiltedPhoques::Vector<uint32_t> Received{};
};
