#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

/**
 * @brief A cart that was called to a place: the road that takes it closest, and what it does then. No world, ShackleService shows it.
 *
 * It comes from one of the side's own places, fast and empty, waits there, and goes back the same way at a walk.
 */
struct CartCall
{
    enum class Stage : uint8_t
    {
        kComes,
        kWaits,
        kGoesHome,
        kIsHome,
    };
    struct Rules
    {
        double Comes{300.};    // units a second
        double ComesWithin{90.}; // seconds. It sets off so far up the road
        double Waits{240.};
        double FullWaits{8.};  // once all are in it
        double HomeWithin{180.}; // seconds, the rest of the way nobody has to sit through
        double Stays{60.};     // at home, until it's gone
        float MostOff{4500.f}; // the road from the place
    };
    struct Spot
    {
        size_t From{}, To{}; // a place of BattleRoad and where that road leads
        double Way{};
        float Off{}, X{}, Y{}, Z{};
    };

    // aOwn: places the side has
    [[nodiscard]] static std::optional<Spot> Find(float aX, float aY, std::span<const size_t> aOwn, float aMostOff) noexcept;

    CartCall() = default;
    CartCall(const Spot& acSpot, const Rules& acRules) noexcept;

    // aIsReady: whoever should get in has done so, aIsStopped: nobody holds the reins
    void Tick(double aSeconds, bool aIsReady, bool aIsStopped) noexcept;
    void Go() noexcept; // home, now
    [[nodiscard]] bool IsGone() const noexcept { return Now == Stage::kIsHome && In >= m_rules.Stays; }

    [[nodiscard]] size_t GetFrom() const noexcept { return Now < Stage::kGoesHome ? Where.From : Where.To; }
    [[nodiscard]] size_t GetTo() const noexcept { return Now < Stage::kGoesHome ? Where.To : Where.From; }

    Spot Where;
    Stage Now{};
    double Way{}, In{}; // on the road it is on now, and seconds in this stage
    float Speed{};

  private:
    void Set(Stage aStage) noexcept;

    Rules m_rules;
    double m_ready{}, m_length{};
};
