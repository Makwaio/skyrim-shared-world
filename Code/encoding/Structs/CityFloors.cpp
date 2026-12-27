#include <Structs/CityFloors.h>

#include <cmath>
#include <string>

namespace
{
constexpr float kBelowGround = 150.f; // they sink into slopes a little
constexpr size_t kMost = 500000;

bool Fits(int32_t aValue, int32_t aMost) noexcept
{
    return aValue >= -aMost && aValue <= aMost;
}
} // namespace

bool CityFloors::Read(std::istream& aFile) noexcept
{
    m_squares.clear();
    std::string name;
    size_t count{};
    if (!(aFile >> name >> m_size >> m_gap >> count) || name != "CityFloors1" || !(m_size >= 16.f) || !(m_gap >= 50.f) || count > kMost)
        return false;

    m_squares.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        int32_t x{}, y{}, ground{}, lowest{}, toX{}, toY{}, floor{};
        if (!(aFile >> x >> y >> ground >> lowest >> toX >> toY >> floor) || !Fits(x, 32767) || !Fits(y, 32767) || !Fits(ground, 32767) || !Fits(lowest, 32767) || !Fits(toX, 8) || !Fits(toY, 8) || !Fits(floor, 32767))
        {
            m_squares.clear();
            return false;
        }
        m_squares[KeyOf(x, y)] = {static_cast<int16_t>(ground), static_cast<int16_t>(lowest), static_cast<int8_t>(toX), static_cast<int8_t>(toY), static_cast<int16_t>(floor)};
    }
    return true;
}

std::optional<CityFloors::Spot> CityFloors::WhereFrom(float aX, float aY, float aZ) const noexcept
{
    if (m_squares.empty() || !std::isfinite(aX) || !std::isfinite(aY) || !std::isfinite(aZ))
        return std::nullopt;
    const float cX = std::floor(aX / m_size), cY = std::floor(aY / m_size);
    if (std::abs(cX) > 32767.f || std::abs(cY) > 32767.f)
        return std::nullopt;
    const auto cFound = m_squares.find(KeyOf(static_cast<int32_t>(cX), static_cast<int32_t>(cY)));
    if (cFound == m_squares.end())
        return std::nullopt;
    const Square& cSquare = cFound->second;
    if (aZ < cSquare.Ground - kBelowGround || aZ > cSquare.Lowest - m_gap + 20.f)
        return std::nullopt;

    // Straight up when there is a walkway above them, otherwise the middle of the closest square that has one
    const bool cIsAbove = cSquare.ToX == 0 && cSquare.ToY == 0;
    return Spot{cIsAbove ? aX : (cX + cSquare.ToX + 0.5f) * m_size, cIsAbove ? aY : (cY + cSquare.ToY + 0.5f) * m_size, static_cast<float>(cSquare.Floor)};
}