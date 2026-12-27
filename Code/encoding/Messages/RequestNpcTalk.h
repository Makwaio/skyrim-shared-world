#pragma once

#include "Message.h"

using TiltedPhoques::String;

// A player says something to an NPC in front of them. What their game knows about it goes along, the server doesn't.
struct RequestNpcTalk final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestNpcTalk;

    RequestNpcTalk()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestNpcTalk& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && ServerId == acRhs.ServerId && Text == acRhs.Text && Name == acRhs.Name && Race == acRhs.Race && IsFemale == acRhs.IsFemale && IsFighting == acRhs.IsFighting && PlayerRace == acRhs.PlayerRace &&
               IsPlayerFemale == acRhs.IsPlayerFemale && Place == acRhs.Place && Nearby == acRhs.Nearby && Traits == acRhs.Traits && Carries == acRhs.Carries && IsEvent == acRhs.IsEvent && Has == acRhs.Has && Places == acRhs.Places && IsFirst == acRhs.IsFirst &&
               OtherId == acRhs.OtherId && OtherName == acRhs.OtherName && OtherRace == acRhs.OtherRace && IsOtherFemale == acRhs.IsOtherFemale && OtherTraits == acRhs.OtherTraits;
    }

    uint32_t ServerId{};
    String Text{};
    String Name{};
    String Race{};
    bool IsFemale{};
    bool IsFighting{};
    String PlayerRace{};
    bool IsPlayerFemale{};
    String Place{};
    String Nearby{}; // names of others close by
    String Traits{}; // what kind of person it is, words with commas: child, guard, wizard, imperial, follows, busy, ...
    String Carries{}; // what the player has with them to smoke, words with commas
    bool IsEvent{};  // the text is what the player did, not what they said
    String Has{}; // what else is in the player's bag, from Skyrim.esm: number:count, with commas
    String Places{}; // where they could bring the player: form ids of doors with commas, and quiet:id
    bool IsFirst{}; // nobody said or did anything, the NPC starts
    // Two NPCs talk to each other while the player is close by
    uint32_t OtherId{};
    String OtherName{};
    String OtherRace{};
    bool IsOtherFemale{};
    String OtherTraits{};
};
