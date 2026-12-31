#pragma once

#include <Structs/WarBalance.h>
#include <Structs/WarRanks.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

/**
 * @brief When the powers of the war are cast (WarBalance::kPower, kSurgeSpell), who by and how far they reach. The server decides,
 * the games put the spells on their own soldiers. Nothing in here knows the game.
 *
 * Commanders, leaders and vampire lords cast their side's power on the men around them, the best soldiers on themselves only, and the
 * two special units of a side cast the surge on themselves. It comes at a good moment (IsGoodTime), and not while one of the same
 * side's is already on around them, so two who stand together take turns. Everybody waits kPowerWait between two.
 */
namespace WarPowers
{
// How close an enemy has to be (70 units are a metre): for one who fights hand to hand, with a bow or spells, a commander, a special unit
constexpr float kMeleeNear = 200.f, kRangedNear = 1600.f, kCommanderNear = WarBalance::kShareCommander, kSurgeFoeNear = 800.f;
constexpr float kChargeFrom = 210.f, kChargeTo = 910.f;         // Whiterun's Charge is for the run at them
constexpr float kNightNear = 700.f, kHurtNear = 2000.f;         // Night's Embrace, and how close a fight counts for Stendarr's Mercy
constexpr float kHurtUnder = 0.5f;                              // Mercy: below this part of their health
constexpr int kHurtMen = 3;                                     // or a commander with so many such men around him
constexpr uint8_t kChargeSide = 3, kNightSide = 9, kMercySide = 11; // in BattleSide::All
constexpr uint32_t kSoundForm = 0x2C72;                         // + side: what is heard at the cast (balance56.py)
constexpr float kGeneralCounts = 3000.f;                  // so far around a commander his side's men are counted for "general"
constexpr int kGeneralMen = WarRanks::kMany;              // with so many of his side around him he is a general and reaches kShareLeader

enum Flags : uint8_t
{
    kBig = 1,   // reaches kShareLeader
    kSelf = 2,  // the surge of a special unit, on itself
    kYours = 4, // set for whoever commands that side, by the one who tells them
    kAlone = 8, // the side's power of one of the best, on himself only
};

struct Man // a soldier with a body, or a player who commands
{
    uint32_t Id{};
    uint8_t Side{};
    float X{}, Y{};
    uint8_t Fight{0xFF}; // the fight he's in, and on which side of it
    bool Defends{};
    bool IsCommander{}, IsSpecial{}, IsLord{}; // IsLord: a ruler or a vampire lord
    bool IsElite{}, IsRanged{};
    float Health{1.f}; // the part that's left
    uint64_t World{};  // places in two worlds aren't close
};

struct Cast
{
    uint32_t Number{}, Caster{};
    uint8_t Side{}, Flags{};
    float X{}, Y{};
    double Until{}; // seconds
    uint64_t World{};
    [[nodiscard]] float Reach() const noexcept { return Flags & kBig ? WarBalance::kShareLeader : WarBalance::kShareCommander; }
};

[[nodiscard]] inline float Seconds(const Cast& acCast) noexcept { return acCast.Flags & kSelf ? WarBalance::kSurgeSeconds : WarBalance::kPower[acCast.Side].Seconds; }

class Caller
{
public:
    // aAreEnemies(one, other): do those two fight each other. aIsSeen(man): is a player close enough to see it
    template <class TEnemies, class TSeen> void Update(double aNow, const std::vector<Man>& acMen, TEnemies aAreEnemies, TSeen aIsSeen)
    {
        std::erase_if(m_casts, [&](const Cast& acCast) { return aNow >= acCast.Until + kKept; });
        std::erase_if(m_readyAt, [&](const auto& acEntry) { return aNow >= acEntry.second; });
        for (const Man& man : acMen)
        {
            const bool cCommands = man.IsCommander || man.IsLord;
            if ((!cCommands && !man.IsSpecial && !man.IsElite) || man.Side >= WarBalance::kSides || m_readyAt.count(man.Id) || !aIsSeen(man))
                continue;
            const auto cFoeIn = [&](float aFrom, float aTo) {
                return std::any_of(acMen.begin(), acMen.end(), [&](const Man& acOther) {
                    const float cAway = Far(man.X, man.Y, acOther.X, acOther.Y);
                    return acOther.World == man.World && cAway >= aFrom && cAway < aTo && aAreEnemies(man, acOther);
                });
            };
            uint8_t flags = 0;
            if (!cCommands && man.IsSpecial)
            {
                if (!cFoeIn(0.f, kSurgeFoeNear))
                    continue;
                flags = kSelf;
            }
            else
            {
                bool cIsTime = false;
                if (man.Side == kMercySide)
                {
                    const auto cHurt = [&](const Man& acOther) { return acOther.Side == man.Side && acOther.World == man.World && acOther.Health < kHurtUnder && Far(man.X, man.Y, acOther.X, acOther.Y) < WarBalance::kShareCommander; };
                    cIsTime = (man.Health < kHurtUnder || (cCommands && std::count_if(acMen.begin(), acMen.end(), cHurt) >= kHurtMen)) && cFoeIn(0.f, kHurtNear);
                }
                else if (man.Side == kChargeSide)
                    cIsTime = cFoeIn(kChargeFrom, kChargeTo);
                else if (man.Side == kNightSide)
                    cIsTime = cFoeIn(0.f, kNightNear);
                else
                    cIsTime = cFoeIn(0.f, man.IsRanged ? kRangedNear : cCommands ? kCommanderNear : kMeleeNear);
                if (!cIsTime || IsOn(aNow, man.Side, man.X, man.Y, man.World))
                    continue;
                if (!cCommands)
                    flags = kAlone;
                else if (man.IsLord || std::count_if(acMen.begin(), acMen.end(), [&](const Man& acOther) { return acOther.World == man.World && acOther.Side == man.Side && acOther.Defends == man.Defends && Far(man.X, man.Y, acOther.X, acOther.Y) < kGeneralCounts; }) >= kGeneralMen)
                    flags = kBig;
            }
            Add(aNow, man.Id, man.Side, flags, man.X, man.Y, man.World);
        }
    }

    // A player who commands asks for it. false: aWait says how long until they can
    bool Ask(double aNow, uint32_t aCaster, uint8_t aSide, bool aIsBig, float aX, float aY, uint64_t aWorld, double& aWait)
    {
        aWait = 0.;
        if (aSide >= WarBalance::kSides)
            return false;
        if (const auto it = m_readyAt.find(aCaster); it != m_readyAt.end() && aNow < it->second)
        {
            aWait = it->second - aNow;
            return false;
        }
        Add(aNow, aCaster, aSide, aIsBig ? kBig : 0, aX, aY, aWorld);
        return true;
    }

    [[nodiscard]] const std::vector<Cast>& GetCasts() const noexcept { return m_casts; }

private:
    static constexpr double kKept = 2.; // a game that hears of it late still gets the end of it

    static float Far(float aX, float aY, float aToX, float aToY) noexcept { return std::hypot(aX - aToX, aY - aToY); }
    bool IsOn(double aNow, uint8_t aSide, float aX, float aY, uint64_t aWorld) const noexcept
    {
        return std::any_of(m_casts.begin(), m_casts.end(), [&](const Cast& acCast) { return !(acCast.Flags & (kSelf | kAlone)) && acCast.World == aWorld && acCast.Side == aSide && aNow < acCast.Until && Far(aX, aY, acCast.X, acCast.Y) < acCast.Reach(); });
    }
    void Add(double aNow, uint32_t aCaster, uint8_t aSide, uint8_t aFlags, float aX, float aY, uint64_t aWorld)
    {
        Cast cast{++m_number, aCaster, aSide, aFlags, aX, aY, 0., aWorld};
        cast.Until = aNow + Seconds(cast);
        m_casts.push_back(cast);
        m_readyAt[aCaster] = aNow + WarBalance::kPowerWait;
    }

    std::vector<Cast> m_casts;
    std::map<uint32_t, double> m_readyAt;
    uint32_t m_number{};
};
} // namespace WarPowers
