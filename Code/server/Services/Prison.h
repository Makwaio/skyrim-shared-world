#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * @brief Players who are locked up: where, for how long, and what they carried. Nothing but the rules, PrisonService does the rest.
 *
 * It always ends, whatever happens: the time runs on while they're out of the game. What they carried is kept here until their game
 * has said that it's back in their bag, so nothing is lost with a crash or a restart.
 */
struct Prison
{
    enum class Kind : uint8_t
    {
        kJail,
        kMine,
    };
    enum class Stage : uint8_t
    {
        kAsks, // what they carry isn't known yet, so nothing is taken from them
        kIn,
        kOut, // free, but they haven't got it all back
    };
    enum class Ending : uint8_t
    {
        kServed,
        kWorked, // enough ore
        kRansomed,
        kEscaped, // or friends broke in
        kLet,     // whoever held them lets them go, or lost the place
    };
    struct Rules
    {
        double JailSeconds{900.}, MineSeconds{1200.};
        uint32_t Quota{9};
        double OutAfter{6.}; // under the sky, and they're gone
        double KeptDays{30.}; // days of the world for whoever is of a side: their own have that long to come
    };
    struct Held
    {
        std::string Login; // small letters
        Kind Is{};
        Stage Now{};
        uint8_t Holder{}, Side{0xFF}; // whose side they're on, if any
        size_t City{};                // of BattleGround
        double Left{};                // seconds
        uint32_t Ore{};               // still to bring
        Ending Why{};
        bool HasArrived{};
        bool IsUnchained{}; // the key or a pick has opened their shackles
        double Outside{}, Waits{};
        std::string Gear; // lines, as WorldMemoryService writes them
        double Until{};   // of the world's days, for whoever is kept
        // Of another side than whoever has them: not let go for time or ore, only bought, broken out, or after KeptDays
        [[nodiscard]] bool IsKept() const noexcept { return Side != 0xFF && Side != Holder; }
    };
    struct Mine
    {
        uint32_t CellId{}; // of Skyrim.esm
        int32_t X{}, Y{}, Z{};   // where they're put
        int32_t GuardX{}, GuardY{}, GuardZ{}; // by the way out
        const char* cpName{};
    };

    // Of the nine cities. None of them is part of a quest for most players, and all have at least four veins of ore
    [[nodiscard]] static const Mine& MineOf(size_t aCity) noexcept;
    // The faction whose jail that city has, of Skyrim.esm
    [[nodiscard]] static uint32_t LawOf(size_t aCity) noexcept;

    void SetRules(const Rules& acRules) noexcept { m_rules = acRules; }
    [[nodiscard]] const std::vector<Held>& All() const noexcept { return m_all; }
    [[nodiscard]] const Held* Find(std::string_view aLogin) const noexcept;

    bool Take(const std::string& acLogin, Kind aKind, uint8_t aHolder, uint8_t aSide, size_t aCity) noexcept;
    bool SetGear(std::string_view aLogin, std::string aGear) noexcept; // only once
    bool Work(std::string_view aLogin, uint32_t aOre) noexcept;
    bool Unchain(std::string_view aLogin) noexcept; // only who digs
    bool Chain(std::string_view aLogin) noexcept;
    void Moved(std::string_view aLogin) noexcept; // taken to another place: they have to get there first
    bool End(std::string_view aLogin, Ending aWhy) noexcept;
    bool IsBack(std::string_view aLogin) noexcept; // they have it all, and are forgotten here
    // Where they are now. aIsThere: in the jail or the mine, aIsOutside: under the sky
    void See(std::string_view aLogin, double aSeconds, bool aIsThere, bool aIsOutside) noexcept;
    void Tick(double aSeconds, double aDay = 0., double aScale = 20.) noexcept;
    // Whether anything is different since the last time this was asked
    [[nodiscard]] bool TakeChanged() noexcept;

    [[nodiscard]] std::string Write() const noexcept;
    void Read(const std::string& acText) noexcept;

  private:
    Held* Get(std::string_view aLogin) noexcept;

    Rules m_rules;
    std::vector<Held> m_all;
    bool m_hasChanged{};
};
