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
    // The road from that city that takes it closest, for a carriage that drives the whole way from there
    [[nodiscard]] static std::optional<Spot> FindFrom(size_t aCity, float aX, float aY, float aMostOff) noexcept;

    // Of all the roads that end in aCity the one that goes by closest to there, and of those the shortest way left: where it begins
    // and how far along it one is. For a carriage that is sent on to another city
    struct Onto
    {
        size_t From{};
        double Way{};
        float Off{}; // from there to that road
    };
    [[nodiscard]] static std::optional<Onto> Towards(float aX, float aY, size_t aCity) noexcept;
    static constexpr float kJoins = 600.f; // so far beside it a road still counts as the one it's on
    // Turns for aCity from aHere: straight onto a road there when one goes by, else first back or on to an end of the road it's on,
    // where every other road of that place begins. Call again when it's home until it's in aCity
    bool Head(float aX, float aY, size_t aCity, float aSpeed, double aWithin = 1e9) noexcept;

    CartCall() = default;
    CartCall(const Spot& acSpot, const Rules& acRules) noexcept;

    // aIsReady: whoever should get in has done so, aIsStopped: nobody holds the reins
    void Tick(double aSeconds, bool aIsReady, bool aIsStopped) noexcept;
    void Go() noexcept; // home, now
    // Off the road it's on: from aWay of the road aFrom to aTo, on to aTo. aWithin: seconds after which the rest is skipped, for a
    // player who sits in it
    void Turn(size_t aFrom, size_t aTo, double aWay, float aSpeed, double aWithin = 1e9) noexcept;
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
