#pragma once

#include "Census.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <utility>

// Villagers who were killed come back one by one: a place that lost everybody is full again after so many days (31/12).
// 7 who live there: one a day for 7 days, 28: four a day. Nobody is back before they were dead for a day, so the first day's share
// is there after 24 hours (31/12)
// Everybody of FolkList.inl belongs to one place. Whoever dies there gets a turn: the days divided by all who live there, after
// the turn of the one who died before them
struct SlowReturn
{
    // Where they live, and nothing for everybody who is no villager
    static std::optional<uint8_t> Home(const std::string& acPlugin, uint32_t aId) noexcept
    {
        static const std::map<std::pair<std::string, uint32_t>, uint8_t> s_homes = []() {
            std::map<std::pair<std::string, uint32_t>, uint8_t> homes;
            for (const Census::Soul& soul : Census::Souls())
                homes.emplace(std::pair{std::string(soul.cpPlugin), soul.Id}, soul.Place);
            return homes;
        }();
        const auto it = s_homes.find({acPlugin, aId});
        return it == s_homes.end() ? std::nullopt : std::optional<uint8_t>(it->second);
    }

    // Days between two who come back
    static double Step(uint8_t aPlace, double aDays) noexcept
    {
        static const std::map<uint8_t, uint32_t> s_counts = []() {
            std::map<uint8_t, uint32_t> counts;
            for (const Census::Soul& soul : Census::Souls())
                ++counts[soul.Place];
            return counts;
        }();
        const auto it = s_counts.find(aPlace);
        return aDays / (it == s_counts.end() ? 1u : it->second);
    }

    // aLast: the latest turn anybody of that place has, 0 for none
    static double Turn(uint8_t aPlace, double aNow, double aLast, double aDays) noexcept { return std::max(aNow, aLast) + Step(aPlace, aDays); }

    static bool IsDue(double aNow, double aTurn, double aDied, double aLeast) noexcept
    {
        constexpr double cHair = 1e-3; // the file keeps four digits
        return aNow + cHair >= std::max(aTurn, aDied + aLeast);
    }
};