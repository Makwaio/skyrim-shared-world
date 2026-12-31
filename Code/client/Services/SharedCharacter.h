#pragma once

#include <Structs/Inventory.h>
#include <Services/OwnNature.h>

struct World;

/**
 * Shared world, client side: a player's own character, kept by the server apart from the world.
 *
 * The world save the server hands out carries whoever saved it last. After it loads, the player's own character is put
 * on top of it: looks and name, level and skills, perks, spells and shouts, inventory and equipment, and where they
 * stood. Characters are stored as a small versioned blob ("STRC"). Forms are stored by plugin name and id so a
 * character survives the server restarting.
 */
namespace SharedCharacter
{
struct Tint
{
    std::string Name;
    float Alpha{};
    uint32_t Color{};
    uint32_t Type{};
};

struct SkillProgress
{
    float Level{};
    float Xp{};
    float Threshold{};
    uint32_t Legendary{};
};

struct Data
{
    // Looks, name, race, sex and level: the player's base NPC as the game saves it
    uint32_t NpcChangeFlags{};
    std::string NpcBuffer;
    uint32_t RaceId{};
    Vector<Tint> Tints;

    float Xp{};
    float XpThreshold{};
    std::array<SkillProgress, 18> Skills{};
    Vector<std::pair<uint32_t, float>> BaseValues; // actor value, base value
    float DragonSouls{};
    uint8_t PerkPoints{};

    Vector<uint32_t> Perks;
    Vector<uint32_t> Spells;
    Vector<uint32_t> Shouts;

    Inventory Items;

    bool HasPosition{};
    uint32_t CellId{};       // interiors
    uint32_t WorldSpaceId{}; // exteriors
    float Position[3]{};
    float RotationZ{};

    uint32_t ComplexionId{}; // v2: face complexion texture set

    // v3: what they owe each hold. Every player answers for their own crimes; without any on record it's a clean slate.
    struct Bounty
    {
        uint32_t FactionId{};
        int32_t Violent{};
        int32_t NonViolent{};
    };
    Vector<Bounty> Bounties;

    // v4: how much they can carry (0 when it's not on record), the race they were made as (not the same for a vampire),
    // and their favorites with the hotkeys 0 to 7, or -1
    float CarryWeight{};
    uint32_t CharGenRaceId{};
    struct FavoriteItem
    {
        uint32_t FormId{};
        int8_t Hotkey{-1};
        float Health{}; // upgrade
        bool Enchanted{};
    };
    struct FavoriteSpell
    {
        uint32_t FormId{};
        int8_t Hotkey{-1};
    };
    bool HasFavorites{};
    Vector<FavoriteItem> FavoriteItems;
    Vector<FavoriteSpell> FavoriteMagic;

    // v6: who follows them: a person and an animal, 0 for nobody
    uint32_t Followers[2]{};

    // v8: vampire or werewolf, see OwnNature
    OwnNature::State Nature;
};

// True when the player is in the game, in their own body and in no menu that changes them
[[nodiscard]] bool CanCapture() noexcept;
[[nodiscard]] bool IsLoadingScreenUp() noexcept;
// A werewolf or vampire lord right now
[[nodiscard]] bool IsInBeastForm() noexcept;
[[nodiscard]] bool IsRaceMenuOpen() noexcept;

[[nodiscard]] std::string Capture(World& aWorld) noexcept;
[[nodiscard]] bool Parse(World& aWorld, const std::string& acBlob, Data& aOut) noexcept;

// Applied in this order, a few frames apart: race (the game switches it over a few frames), looks, the rest, the move.
// Both looks steps return true when they changed something. The game only builds the player's head from the character's
// data when a save loads, so then the caller saves and reloads its local copy of the world.
bool ApplyRace(World& aWorld, const Data& acData) noexcept;
bool ApplyAppearance(World& aWorld, const Data& acData) noexcept;
void RebuildBody() noexcept;
void ApplyState(World& aWorld, const Data& acData) noexcept;
void ApplyFollowers(const Data& acData) noexcept;
// Who follows this player: slot 0 a person, 1 an animal
[[nodiscard]] uint32_t GetFollower(uint32_t aSlot) noexcept;
// Makes an NPC choose what to do again
void Reconsider(Actor* apActor) noexcept;
void TakeBackGifts() noexcept;
void ApplyPosition(World& aWorld, const Data& acData) noexcept;
// The bounty in each hold is part of the world save, so the world holder's would end up on everybody
void ApplyBounties(const Data& acData) noexcept;

// A new account: strip the character the world came with back to a level 1 nobody, then open the race menu
void StartWithNewFace() noexcept;
void ResetForNewCharacter(World& aWorld) noexcept;
// Their new helmet, once the race menu is closed
void PutOnStartHelm() noexcept;
void OpenRaceMenu() noexcept;
// After the race menu: skills and attributes from the chosen race, starting clothes
void FinishNewCharacter(World& aWorld) noexcept;
// Quest rewards (shared with every account, see SharedWorldService)
// Spells, powers and abilities the player was given (by AddSpell: not the race's or a disease)
void ListGivenSpells(Vector<uint32_t>& aOut) noexcept;
void ListShouts(Vector<uint32_t>& aOut) noexcept;
// A quest object in the player's inventory (can't be dropped): those aren't shared
[[nodiscard]] bool IsQuestItem(World& aWorld, uint32_t aFormId) noexcept;

// The quest items the player holds: whose they are, and which of that quest's items (an alias of it)
struct QuestItem
{
    uint32_t QuestId{};
    uint32_t AliasId{};
    uint32_t FormId{};
};
void ListQuestItems(Vector<QuestItem>& aOut) noexcept;
[[nodiscard]] int32_t CountItem(uint32_t aFormId) noexcept;
// Kind as QuestReward::Kind: 0 item, 1 spell, 2 shout
bool GiveReward(uint8_t aKind, uint32_t aFormId, int32_t aCount) noexcept;
// The Dragonborn enchants one such piece in the player's bag, see QuestReward::kImbue. Returns what to tell them.
std::string Imbue(uint32_t aFormId, const std::string& acHow) noexcept;
// Spells on their way out of the player's head, every update
void UpdateUnlearning() noexcept;
// Something is taken back from the player: everybody at this screen sees it
void ShowTaken() noexcept;
[[nodiscard]] bool IsMenuOpen(const char* acpName) noexcept;
} // namespace SharedCharacter
