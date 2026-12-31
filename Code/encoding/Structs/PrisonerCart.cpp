#include <Structs/PrisonerCart.h>

#include <Structs/BattleRoad.h>

#include <algorithm>
#include <cmath>

namespace
{
constexpr double kRound = 110.; // so far around each axle the road counts: it has corners, a cart takes them in a bow
constexpr int kLooks = 4;       // on either side of it
constexpr double kJump = 400.;  // further away than this it isn't driven there any more
constexpr double kHurry = 0.35; // of its speed, to make up for a difference

BattleRoad::Place Around(const BattleRoad& acRoad, double aWay) noexcept
{
    double x = 0., y = 0., z = 0., all = 0.;
    for (int i = -kLooks; i <= kLooks; ++i)
    {
        const double cWeight = kLooks + 1 - std::abs(i);
        const auto cAt = acRoad.At(std::clamp(aWay + kRound * i / kLooks, 0., acRoad.GetLength()));
        x += cAt.X * cWeight;
        y += cAt.Y * cWeight;
        z += cAt.Z * cWeight;
        all += cWeight;
    }
    return {static_cast<float>(x / all), static_cast<float>(y / all), static_cast<float>(z / all)};
}

PrisonerCart::Pose Between(const BattleRoad& acRoad, double aWay, double aHalf) noexcept
{
    // At both ends it stands as it would a little further in: there has to be road under both axles
    const double cWay = std::clamp(aWay, std::min(aHalf + kRound, acRoad.GetLength() / 2.), std::max(acRoad.GetLength() - aHalf - kRound, acRoad.GetLength() / 2.));
    const auto cBack = Around(acRoad, cWay - aHalf), cFront = Around(acRoad, cWay + aHalf);
    const float cX = cFront.X - cBack.X, cY = cFront.Y - cBack.Y, cZ = cFront.Z - cBack.Z, cFlat = std::hypot(cX, cY);
    PrisonerCart::Pose pose{(cFront.X + cBack.X) / 2.f, (cFront.Y + cBack.Y) / 2.f, (cFront.Z + cBack.Z) / 2.f};
    if (cFlat > 1.f)
    {
        pose.Turn = std::atan2(cX, cY);
        pose.Pitch = std::clamp(-std::atan2(cZ, cFlat), -PrisonerCart::kSteepest, PrisonerCart::kSteepest);
    }
    return pose;
}
} // namespace

PrisonerCart::Pose PrisonerCart::On(const BattleRoad& acRoad, double aWay) noexcept
{
    return Between(acRoad, aWay, kHalfBase);
}

PrisonerCart::Pose PrisonerCart::HorseOn(const BattleRoad& acRoad, double aWay) noexcept
{
    return Between(acRoad, aWay + kHorseAhead, kHalfBase / 2.);
}

PrisonerCart::Pose PrisonerCart::Beside(const Pose& acCart, float aRight, float aAhead, float aUp, float aTurn) noexcept
{
    const float cSin = std::sin(acCart.Turn), cCos = std::cos(acCart.Turn), cUp = std::sin(-acCart.Pitch), cFlat = std::cos(acCart.Pitch);
    const float cAhead = aAhead * cFlat - aUp * cUp; // leaning back moves what is above to the back
    return {acCart.X + aRight * cCos + cAhead * cSin, acCart.Y - aRight * cSin + cAhead * cCos, acCart.Z + aAhead * cUp + aUp * cFlat, acCart.Pitch, acCart.Turn + aTurn};
}

double PrisonerCart::WayAfter(double aWay, float aSpeed, double aSeconds, double aLength) noexcept
{
    return std::clamp(aWay + aSpeed * std::max(aSeconds, 0.), 0., aLength);
}

PrisonerCart::Pose PrisonerCart::Ease(const Pose& acWas, const Pose& acRoad, float aMost) noexcept
{
    constexpr float cRound = 6.2831853f;
    Pose pose = acRoad;
    pose.Turn = std::remainder(acWas.Turn + std::clamp(std::remainder(acRoad.Turn - acWas.Turn, cRound), -aMost, aMost), cRound);
    pose.Pitch = acWas.Pitch + std::clamp(acRoad.Pitch - acWas.Pitch, -aMost, aMost);
    return pose;
}

double PrisonerCart::Follow(double aShown, double aReal, float aSpeed, double aSeconds) noexcept
{
    const double cOff = aReal - aShown;
    if (std::abs(cOff) > kJump)
        return aReal;
    // Never backwards, a horse doesn't do that: it waits instead
    const double cStep = std::max(aSpeed, 0.f) * aSeconds, cMore = std::max<double>(aSpeed, kWalks) * kHurry * aSeconds;
    return aShown + std::max(0., std::clamp(cOff, cStep - cMore, cStep + cMore) > cOff && cOff >= 0. ? cOff : std::clamp(cOff, cStep - cMore, cStep + cMore));
}
