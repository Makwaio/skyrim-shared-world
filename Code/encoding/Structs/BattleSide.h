#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

/**
 * @brief Whoever can own a city: what they're called, how they stand to the others at first, and where they come from.
 *
 * All of it is a line in a table, so a new side needs no code: that line, its soldiers in TogetherBattles.esp (tools/battles/plugin.py)
 * and the roads from its camp (tools/battles/roads.py).
 */
struct BattleSide
{
    // What they have in their hands. Those with kBetter wear the better armor of their side, and the best ones a big sword
    enum Kind : uint8_t
    {
        kShield, // and a sword
        kSword, // since 64 the archer on a horse, he has a bow and a sword
        kGreatsword,
        kBow,
        kMage,
        kCaptain, // one for every kPlatoon, whoever is close to them fights better
        kElite,
        kEliteBow,
        kBetter = 8,
        kLord = kEliteBow | kBetter, // a vampire lord, one goes with every army of theirs. Of any other side their leader in person
        // These have numbers of their own in the plugin, see WarBalance.h
        kHealer = 0x10,
        kSpecial = 0x11, // the two that only this side has
        kOther = 0x12,
    };
    // How many of each: shield, archer on a horse, greatsword, bow, mage, elite, healer and the two special ones of the side. All 0: as it comes
    using Mix = std::array<uint8_t, 9>;
    static constexpr uint32_t kPlatoon = 20; // and so many have one who commands them, he counts among them
    static constexpr uint32_t kBattalion = 50, kElites = 5; // and so many of the best in each
    // Who of them it is in TogetherBattles.esp: they look the same, but the game has to know whose enemies they are
    enum Role : uint8_t
    {
        kRaider = 0,    // storms a city, everybody's enemy
        kFriend = 0x10, // on the players' side: helpers, and an army that a player asked for
        kHolder = 0x20, // stands guard in a city that was taken, nobody's enemy
        kFoe = 0x30,    // defends the own city against the players
        kRuler = 0x40,  // sits in a Jarl's place, instead of a kind there's a number
        kPrisoner = 0x50, // a captive without a name, in rags. The kind is only what they look like
        kRoles = 0x80,
    };

    enum Captive : uint8_t // whom a side keeps when they give up, or takes along from the road
    {
        kFighters = 1,
        kPeople = 2,
        kTrades = 4, // of the people only those who have learned one: miners and smiths
        kBuys = 8,
    };

    const char* cpKey{};  // in the server window, in the saved world and for the NPCs
    const char* cpName{}; // "the Legion"
    const char* cpMen{};  // "Imperials"
    bool IsMany{};        // whether the name is a plural: "Argonian raiders are coming"
    bool IsAsleep{};      // neutral: they train nobody until somebody convinces them that they'll be attacked, or until they are, or for a deal
    bool IsPeaceful{};    // even then they never start a war by themselves, somebody has to make a deal with them
    bool HasMages{};      // the others fight without magic
    bool TurnsPeople{};   // whoever lives in a city of theirs is one of them
    bool IsNocturnal{};   // they hide from the day: no step on the road and no attack. And they have lords
    uint8_t Camp{};       // the place they come from, as in BattleRoad: a city or one of the camps there
    bool HasCamp{};       // of their own, so they come from there at any time. The others are beaten without a city
    uint32_t Enemies{}, Allies{}; // a bit for each side, only on the first day: War on the server knows how it went on
    uint8_t Rulers{};             // how many of them can sit in a Jarl's place, as in TogetherBattles.esp
    uint8_t Holds{};              // whom they keep as captives, and whether they pay for them
    uint8_t Ready{};              // so many of them are always at home, even while they train nobody. Somebody can hire those
    uint32_t Close{};             // as Enemies: they have no quarrel and the same enemies
    bool Decides{};               // somebody speaks for them: friends and peace only when he says so, and he can change what they're called

    // The numbers are saved with the world and sent to the games, new ones go to the end. The first four are NotifyBattle::Enemies
    [[nodiscard]] static std::span<const BattleSide> All() noexcept;
    // "the Imperials", but "Whiterun's men": whose name says who they are needs no article
    static std::string TheMen(size_t aSide, bool aIsStart = false)
    {
        const std::string cMen = All()[aSide].cpMen;
        if (cMen.starts_with("the ") || cMen.starts_with("Whiterun's"))
            return aIsStart && cMen[0] == 't' ? "T" + cMen.substr(1) : cMen;
        return (aIsStart ? "The " : "the ") + cMen;
    }
    // By its key, any case. All().size() when there's no such side
    [[nodiscard]] static size_t Find(std::string_view aKey) noexcept;

    // The number of somebody in the plugin, and back. A ruler's number is their kind. The gear is a step from 0 to 3: in the first two
    // it's the better armor that makes the difference, after that all of them wear something else
    [[nodiscard]] static constexpr uint32_t IdOf(size_t aSide, Role aRole, uint8_t aKind = kShield, uint8_t aGear = 0) noexcept
    {
        if (aKind & kHealer)
        {
            const uint32_t cOne = aKind & 7 ? 0x70u + ((aKind & 7u) - 1u) * 4u : 0x60u;
            return kFirstId + static_cast<uint32_t>(aSide) * kRoles + cOne + aRole / 0x10u + (aGear < 2 ? aKind & kBetter : (aGear < 3 ? 1u : 2u) * kGear);
        }
        const uint32_t cId = kFirstId + static_cast<uint32_t>(aSide) * kRoles + aRole;
        if (aGear < 2 || aRole >= kRuler || aKind == kLord)
            return cId + aKind;
        return cId + (aGear < 3 ? 1u : 2u) * kGear + ((aKind & ~kBetter) > kCaptain ? aKind : aKind & ~kBetter);
    }
    // The body of a ruler, there's one of each and they wait in a room of their own until they're needed
    [[nodiscard]] static constexpr uint32_t RefOf(size_t aSide, uint8_t aRuler) noexcept { return IdOf(aSide, kRuler, aRuler) + kReference; }
    struct Who
    {
        uint8_t Side{};
        Role Is{};
        uint8_t Kind{};
        uint8_t Gear{}; // 0 for both of the first steps
    };
    [[nodiscard]] static std::optional<Who> WhoIs(uint32_t aId) noexcept;
    // Any number makes a soldier of it, the same one always the same: three of ten with a sword and a shield or with a bow, two with
    // a sword or a big one, and that part of them in the better armor. A third of those who know magic use nothing else
    [[nodiscard]] static uint8_t KindOf(uint32_t aRoll, bool aHasMages, float aBetter = 0.5f) noexcept;
    // The same, of what their leader had trained
    [[nodiscard]] static uint8_t KindOf(uint32_t aRoll, const Mix& acMix, float aBetter = 0.5f) noexcept;
    // One of the best
    [[nodiscard]] static uint8_t EliteOf(uint32_t aRoll) noexcept;
    [[nodiscard]] static constexpr bool IsCaptain(uint8_t aKind) noexcept { return (aKind & ~kBetter) == kCaptain; }

  private:
    static constexpr uint32_t kFirstId = 0x1000, kReference = 0x1000, kGear = 0x800;
};
