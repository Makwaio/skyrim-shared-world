#include "BattleSide.h"
#include "BattleRoad.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <iterator>

namespace
{
enum Number : uint32_t
{
    kLegion,
    kArgonians,
    kSons,
    kWhiterun,
    kForsworn,
    kThalmor,
    kDarkElves,
    kRedguards,
    kOrcs,
    kVampires,
    kDawnguard,
    kVigil,
    kDragonborn,
    kPlaying, // the others help or raid, but want no city. Moving this behind them is all it takes to change that
    kCompanions = kPlaying,
    kCollege,
    kBandits,
    kEverybody,
};

constexpr uint32_t The(std::initializer_list<Number> aSides) noexcept
{
    uint32_t sides = 0;
    for (const Number side : aSides)
        sides |= 1u << side;
    return sides;
}

// Whom they keep as captives
constexpr uint8_t kPrisoners = BattleSide::kFighters, kTakesAll = BattleSide::kFighters | BattleSide::kPeople, kTakesAndBuys = kTakesAll | BattleSide::kBuys, kStrongOnes = BattleSide::kFighters | BattleSide::kTrades | BattleSide::kBuys;
constexpr BattleSide kSides[] = {
    // key, name, men, many, asleep, peaceful, mages, turns people, hides from the day, camp, has it, enemies, allies, rulers, captives, ready, close, decides
    {"imperials", "the Legion", "Imperials", false, false, false, false, false, false, BattleRoad::kShore, false, The({kArgonians, kSons, kForsworn, kWhiterun}), 0, 5, kTakesAll, 0, The({kDarkElves})},
    {"argonians", "the Argonian raiders", "Argonians", true, false, false, false, false, false, BattleRoad::kShore, true, The({kLegion, kSons, kDarkElves, kWhiterun}), 0, 9, kPrisoners, 0, The({kForsworn})},
    {"stormcloaks", "the Stormcloaks", "Stormcloaks", true, false, false, false, false, false, BattleRoad::kShore, false, The({kLegion, kArgonians, kForsworn, kThalmor}), 0, 5, kTakesAll, 0, The({kRedguards})},
    {"whiterun", "Whiterun", "Whiterun's men", false, true, true, false, false, false, BattleRoad::kShore, false, 0, 0, 8, kPrisoners, 25},
    {"forsworn", "the Forsworn", "Forsworn", true, false, false, false, false, false, BattleRoad::kReach, true, The({kLegion, kSons}), 0, 9, kTakesAndBuys},
    {"thalmor", "the Thalmor", "Thalmor", true, false, false, true, false, false, BattleRoad::kEmbassy, true, The({kSons, kRedguards}), 0, 9, kTakesAndBuys},
    {"darkelves", "the Dark Elves", "Dark Elves", true, false, false, false, false, false, BattleRoad::kDunmethPass, true, The({kArgonians}), 0, 9, kTakesAndBuys},
    {"redguards", "the Redguards", "Redguards", true, false, false, false, false, false, BattleRoad::kHammerfell, true, The({kThalmor}), 0, 9, kTakesAndBuys},
    {"orcs", "the Orcs", "Orcs", true, true, true, false, false, false, BattleRoad::kLargashbur, true, 0, 0, 8, kStrongOnes, 25},
    {"vampires", "the vampires", "vampires", true, true, true, true, true, true, BattleRoad::kIcewater, true, The({kDawnguard, kVigil}), 0, 9, kTakesAndBuys, 25},
    {"dawnguard", "the Dawnguard", "Dawnguard", false, true, true, false, false, false, BattleRoad::kDayspring, true, The({kVampires}), 0, 8, 0, 25},
    {"vigil", "the Vigil of Stendarr", "Vigilants", false, true, true, false, false, false, BattleRoad::kVigilHall, true, The({kVampires}), 0, 8, 0, 25},
    {"dragonborn", "the Dragonborn's Covenant", "the Covenant's guards", false, true, true, false, false, false, BattleRoad::kTown, true, 0, 0, 0, 0, 0, 0, true},
    {"companions", "the Companions", "Companions", true, true, false, false, false, false, 0, true, 0, 0, 0},
    {"college", "the College of Winterhold", "mages", false, true, false, true, false, false, 8, true, 0, 0, 0},
    {"bandits", "bandits", "bandits", true, false, false, false, false, false, BattleRoad::kValtheim, true, The({kLegion, kSons, kWhiterun, kDragonborn, kCompanions}), 0, 0},
};
static_assert(std::size(kSides) == kEverybody);
} // namespace

std::span<const BattleSide> BattleSide::All() noexcept
{
    return std::span<const BattleSide>(kSides).first<kPlaying>();
}

size_t BattleSide::Find(std::string_view aKey) noexcept
{
    const auto cIsSame = [](char aA, char aB) { return std::tolower(static_cast<unsigned char>(aA)) == std::tolower(static_cast<unsigned char>(aB)); };
    const auto cSides = All();
    return std::find_if(cSides.begin(), cSides.end(), [&](const BattleSide& acSide) { return std::ranges::equal(std::string_view(acSide.cpKey), aKey, cIsSame); }) - cSides.begin();
}

std::optional<BattleSide::Who> BattleSide::WhoIs(uint32_t aId) noexcept
{
    const uint32_t cStep = (aId - kFirstId) / kGear, cSide = (aId - kFirstId) % kGear / kRoles, cNumber = (aId - kFirstId) % kRoles;
    if (aId < kFirstId || cStep > 2 || cSide >= std::size(kSides))
        return std::nullopt;
    if (cNumber >= 0x60) // healers and the special ones
    {
        const uint8_t cIs = cNumber < 0x70 ? kHealer : cNumber & 4 ? kOther : kSpecial;
        return Who{static_cast<uint8_t>(cSide), static_cast<Role>((cNumber & 3) * 0x10), static_cast<uint8_t>(cIs | (cNumber & kBetter)), static_cast<uint8_t>(cStep ? cStep + 1 : 0)};
    }
    const Role cRole = static_cast<Role>(std::min<uint32_t>(cNumber & 0x70, kPrisoner));
    return Who{static_cast<uint8_t>(cSide), cRole, static_cast<uint8_t>(cNumber - cRole), static_cast<uint8_t>(cStep ? cStep + 1 : 0)};
}

namespace
{
uint32_t Mixed(uint32_t aRoll) noexcept
{
    aRoll = (aRoll ^ aRoll >> 16) * 0x45D9F3Bu;
    return aRoll ^ aRoll >> 16;
}
} // namespace

uint8_t BattleSide::EliteOf(uint32_t aRoll) noexcept
{
    static constexpr uint8_t s_kinds[] = {kElite, kElite | kBetter, kEliteBow};
    return s_kinds[Mixed(aRoll) % std::size(s_kinds)];
}

uint8_t BattleSide::KindOf(uint32_t aRoll, const Mix& acMix, float aBetter) noexcept
{
    static constexpr Mix kOf{kShield, kSword, kGreatsword, kBow, kMage, kElite, kHealer, kSpecial, kOther};
    uint32_t all = 0;
    for (const uint8_t cOne : acMix)
        all += cOne;
    if (!all)
        return KindOf(aRoll, false, aBetter);
    const uint32_t cRoll = Mixed(aRoll);
    size_t is = 0;
    for (uint32_t left = cRoll % all; left >= acMix[is]; ++is)
        left -= acMix[is];
    if (kOf[is] == kElite)
        return EliteOf(aRoll / 7);
    return static_cast<uint8_t>(kOf[is] | (static_cast<float>(cRoll / 1000 % 100) < aBetter * 100.f ? kBetter : 0));
}

uint8_t BattleSide::KindOf(uint32_t aRoll, bool aHasMages, float aBetter) noexcept
{
    aRoll = Mixed(aRoll);
    const uint32_t cRoll = aRoll % 100;
    const Kind cKind = cRoll < 50 ? kShield : cRoll < 70 ? kGreatsword : kBow;
    const Kind cIs = aHasMages && aRoll / 100 % 3 == 0 ? kMage : cKind;
    return static_cast<float>(aRoll / 300 % 100) < aBetter * 100.f ? static_cast<uint8_t>(cIs | kBetter) : static_cast<uint8_t>(cIs);
}
