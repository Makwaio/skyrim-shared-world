#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>

/**
 * @brief Ankle chains: slaves dig at a patch outside the city by day and sleep in its jail. Nothing but the rules.
 *
 * Whoever is chained can't get away from the stake at the patch or from the one they're chained to. The shackles open with the key,
 * which the guard at the patch usually carries and which also hangs in that city's jailhouse, or with a lockpick. The time they're held
 * runs out as ever (Prison), so nobody stays in chains for good, also when nobody comes or they're not in the game.
 */
struct Chains
{
    static constexpr float kStarts = 6.f, kStops = 20.f; // o'clock, the hours the captives of the war work
    static constexpr float kPost = 700.f;                // from the stake at the patch
    static constexpr float kLink = 300.f;                // between two who are chained together
    static constexpr float kGone = 2500.f;               // so far from the patch, out of the chains, and they got away
    static constexpr float kCatches = 220.f;             // a guard chains whoever stands this close again
    static constexpr double kCatchesAfter = 6.;          // seconds
    static constexpr double kKeyKept = 3600.;            // seconds somebody has a key they took
    static constexpr double kPickAgain = 4.;

    // Outside the city, in Tamriel. All zero: that city has none yet, its people dig in the mine as before
    struct Patch
    {
        int32_t X{}, Y{}, Z{};
        int32_t GuardX{}, GuardY{}, GuardZ{};
        struct Vein
        {
            int32_t X{}, Y{}, Z{};
        };
        std::array<Vein, 5> Veins{};
        [[nodiscard]] bool IsSet() const noexcept { return X || Y; }
    };

    // Of the nine cities: the settlements thread's patches, their veins are in TogetherMines.esp
    [[nodiscard]] static const Patch& PatchOf(size_t aCity) noexcept
    {
        static constexpr Patch s_patches[9]{
            {20010, -11978, -4550, 19946, -11563, -4497, {{{20340, -11980, -4580}, {20242, -12213, -4587}, {20060, -12304, -4578}, {19859, -12271, -4549}, {19696, -12079, -4508}}}}, // Whiterun
            {145860, 31237, -13309, 145460, 31366, -13354, {{{146009, 31532, -13362}, {146173, 31340, -13332}, {146174, 31136, -13305}, {146054, 30971, -13265}, {145809, 30911, -13310}}}}, // Windhelm
            {-57565, 91614, -13736, -57794, 91966, -13752, {{{-57264, 91747, -13755}, {-57258, 91495, -13734}, {-57386, 91337, -13728}, {-57583, 91284, -13722}, {-57811, 91393, -13720}}}}, // Solitude
            {-170822, 5791, -4015, -171238, 5732, -3965, {{{-170817, 6121, -4003}, {-170585, 6021, -4044}, {-170495, 5838, -4056}, {-170530, 5637, -4058}, {-170725, 5476, -4027}}}}, // Markarth
            {175540, -84804, 9340, 175229, -85087, 9400, {{{175359, -84528, 9339}, {175607, -84481, 9306}, {175785, -84582, 9310}, {175867, -84768, 9319}, {175797, -85010, 9335}}}}, // Riften
            {-28751, -82828, -3208, -29009, -83160, -3243, {{{-28977, -82587, -3213}, {-28740, -82498, -3173}, {-28548, -82568, -3138}, {-28434, -82736, -3144}, {-28462, -82987, -3179}}}}, // Falkreath
            {-43757, 72246, -13549, -43688, 72660, -13540, {{{-43444, 72141, -13566}, {-43610, 71951, -13596}, {-43812, 71921, -13596}, {-43992, 72014, -13564}, {-44087, 72249, -13551}}}}, // Morthal
            {22972, 99428, -12789, 23332, 99644, -12855, {{{23095, 99122, -12724}, {22843, 99124, -12707}, {22689, 99258, -12752}, {22643, 99457, -12810}, {22760, 99681, -12842}}}}, // Dawnstar
            {110393, 111679, -13755, 110416, 111260, -13736, {{{110065, 111713, -13721}, {110185, 111935, -13756}, {110375, 112009, -13818}, {110572, 111956, -13831}, {110716, 111748, -13801}}}}, // Winterhold
        };
        static constexpr Patch s_none{};
        return aCity < 9 ? s_patches[aCity] : s_none;
    }
    // Where the aSlot'th slave of a patch stands: at a vein, turned to it (degrees, clockwise from north), the sixth and on behind
    struct Stand
    {
        int32_t X{}, Y{}, Z{};
        uint16_t Turn{};
    };
    [[nodiscard]] static Stand StandAt(const Patch& acPatch, size_t aSlot) noexcept
    {
        const auto& vein = acPatch.Veins[aSlot % acPatch.Veins.size()];
        const float cX = static_cast<float>(acPatch.X - vein.X), cY = static_cast<float>(acPatch.Y - vein.Y);
        const float cFar = std::max(std::hypot(cX, cY), 1.f), cBack = 90.f + 90.f * static_cast<float>(aSlot / acPatch.Veins.size() % 3);
        const float cTurn = std::atan2(-cX, -cY) * 57.29578f;
        return {vein.X + static_cast<int32_t>(cX / cFar * cBack), vein.Y + static_cast<int32_t>(cY / cFar * cBack), vein.Z, static_cast<uint16_t>(cTurn < 0.f ? cTurn + 360.f : cTurn)};
    }
    [[nodiscard]] static bool IsWorkHour(float aHour) noexcept { return aHour >= kStarts && aHour < kStops; }
    // Of one try, by the lockpicking of whoever tries, 0 to 100
    [[nodiscard]] static double PickChance(uint32_t aSkill) noexcept { return 0.15 + 0.006 * std::min(aSkill, 100u); }
    // Of the tag of a guard at a city's patch, with NotifySpawnEnemies::kCartTag. The first of the two (aWhich 0) has the key
    [[nodiscard]] static constexpr uint32_t GuardNumber(size_t aCity, uint32_t aWhich) noexcept { return 1u << 29 | static_cast<uint32_t>(aCity) << 1 | aWhich; }
    // Whether the guard carries the key that day: 17 of 20
    [[nodiscard]] static bool GuardHasKey(size_t aCity, uint32_t aDay) noexcept { return (aCity * 7 + aDay * 13 + 5) % 20 >= 3; }

    void GiveKey(const std::string& acWho, size_t aCity) noexcept { m_keys[{acWho, aCity}] = kKeyKept; }
    [[nodiscard]] bool HasKey(const std::string& acWho, size_t aCity) const noexcept { return m_keys.count({acWho, aCity}) != 0; }
    // Whether they may try the lock now
    [[nodiscard]] bool MayPick(const std::string& acWho) noexcept { return m_picks.try_emplace(acWho, kPickAgain).second; }

    void Tick(double aSeconds) noexcept
    {
        std::erase_if(m_keys, [&](auto& aOne) { return (aOne.second -= aSeconds) <= 0.; });
        std::erase_if(m_picks, [&](auto& aOne) { return (aOne.second -= aSeconds) <= 0.; });
    }

    // Somebody who's out of their chains and whether a guard is next to them. True once that has been so for long enough
    [[nodiscard]] bool Catches(const std::string& acWho, bool aIsClose, double aSeconds) noexcept
    {
        if (!aIsClose)
        {
            m_close.erase(acWho);
            return false;
        }
        if ((m_close[acWho] += aSeconds) < kCatchesAfter)
            return false;
        m_close.erase(acWho);
        return true;
    }

  private:
    std::map<std::pair<std::string, size_t>, double> m_keys; // seconds left
    std::map<std::string, double> m_picks, m_close;
};
