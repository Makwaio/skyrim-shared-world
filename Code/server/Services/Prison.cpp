#include "Prison.h"

#include <Structs/BattleRoad.h>

#include <algorithm>
#include <charconv>
#include <iterator>
#include <sstream>
#include <utility>

namespace
{
constexpr size_t kCities = 9;
// The spots are where the miners themselves stand, the guard's is just behind the door
constexpr Prison::Mine kGoldenrock{0x13A8A, 409, 1672, -992, 1360, -768, 0, "Goldenrock Mine"};
constexpr Prison::Mine kLeftHand{0x161F5, 976, 534, -445, 320, -768, 9, "Left Hand Mine"};
constexpr Prison::Mine kMines[kCities] = {
    kGoldenrock,
    {0x13901, 2189, 4899, -1466, 1344, -128, -496, "Steamscorch Mine"},
    {0x13909, 2041, 1903, -252, 1446, -939, -232, "Sanuarach Mine"},
    kLeftHand,
    kGoldenrock,
    kLeftHand,
    {0x2E760, 647, -320, 77, -1098, 1455, 414, "Rockwallow Mine"},
    {0x2C778, 1190, 2768, -1455, 1280, 208, -512, "Iron-Breaker Mine"},
    {0x2C779, 2074, -2053, -408, -192, -1104, -112, "Quicksilver Mine"},
};
constexpr uint32_t kLaws[kCities] = {0x267EA, 0x267E3, 0x29DB0, 0x2816C, 0x2816B, 0x28170, 0x2816D, 0x2816E, 0x2816F};
// The city of the hold each of the four new cities lies in (Bromjunaar, Valdnhold, Stonecrest, Granite Hill), for its law and mine
constexpr size_t kNewHolds[] = {6, 8, 5, 5};

bool HasJail(size_t aPlace) noexcept
{
    return aPlace < kCities || (aPlace >= BattleRoad::kNewCities && aPlace < BattleRoad::kPlaces);
}

size_t HoldOf(size_t aPlace) noexcept
{
    return aPlace >= BattleRoad::kNewCities && aPlace < BattleRoad::kPlaces ? kNewHolds[aPlace - BattleRoad::kNewCities] : std::min(aPlace, kCities - 1);
}
} // namespace

const Prison::Mine& Prison::MineOf(size_t aCity) noexcept
{
    return kMines[HoldOf(aCity)];
}

uint32_t Prison::LawOf(size_t aCity) noexcept
{
    return kLaws[HoldOf(aCity)];
}

Prison::Held* Prison::Get(std::string_view aLogin) noexcept
{
    const auto it = std::find_if(m_all.begin(), m_all.end(), [&](const Held& acHeld) { return acHeld.Login == aLogin; });
    return it == m_all.end() ? nullptr : &*it;
}

const Prison::Held* Prison::Find(std::string_view aLogin) const noexcept
{
    return const_cast<Prison*>(this)->Get(aLogin);
}

bool Prison::Take(const std::string& acLogin, Kind aKind, uint8_t aHolder, uint8_t aSide, size_t aCity) noexcept
{
    if (acLogin.empty() || acLogin.find_first_of("\t\n") != std::string::npos || Get(acLogin) || !HasJail(aCity))
        return false;
    Held held;
    held.Login = acLogin;
    held.Is = aKind;
    held.Holder = aHolder;
    held.Side = aSide;
    held.City = aCity;
    held.Left = aKind == Kind::kMine ? m_rules.MineSeconds : m_rules.JailSeconds;
    held.Ore = aKind == Kind::kMine ? std::max(m_rules.Quota, 1u) : 0;
    if (held.IsKept())
    {
        held.Left = m_rules.KeptDays * 86400. / 20.;
        held.Ore = 0;
    }
    m_all.push_back(std::move(held));
    return m_hasChanged = true;
}

bool Prison::SetGear(std::string_view aLogin, std::string aGear) noexcept
{
    Held* pHeld = Get(aLogin);
    if (!pHeld || pHeld->Now != Stage::kAsks)
        return false;
    pHeld->Gear = std::move(aGear);
    pHeld->Now = Stage::kIn;
    return m_hasChanged = true;
}

bool Prison::Work(std::string_view aLogin, uint32_t aOre) noexcept
{
    Held* pHeld = Get(aLogin);
    if (!pHeld || pHeld->Now != Stage::kIn || pHeld->Is != Kind::kMine || !aOre)
        return false;
    if (pHeld->IsKept())
        return true;
    pHeld->Ore -= std::min(pHeld->Ore, aOre);
    m_hasChanged = true;
    return pHeld->Ore || End(aLogin, Ending::kWorked);
}

bool Prison::Unchain(std::string_view aLogin) noexcept
{
    Held* pHeld = Get(aLogin);
    if (!pHeld || pHeld->Now != Stage::kIn || pHeld->Is != Kind::kMine || pHeld->IsUnchained)
        return false;
    return m_hasChanged = pHeld->IsUnchained = true;
}

bool Prison::Chain(std::string_view aLogin) noexcept
{
    Held* pHeld = Get(aLogin);
    if (!pHeld || pHeld->Now != Stage::kIn || !pHeld->IsUnchained)
        return false;
    pHeld->IsUnchained = false;
    pHeld->Outside = 0.;
    return m_hasChanged = true;
}

void Prison::Moved(std::string_view aLogin) noexcept
{
    if (Held* pHeld = Get(aLogin))
    {
        pHeld->HasArrived = false;
        pHeld->Outside = 0.;
        m_hasChanged = true;
    }
}

bool Prison::End(std::string_view aLogin, Ending aWhy) noexcept
{
    Held* pHeld = Get(aLogin);
    if (!pHeld || pHeld->Now == Stage::kOut)
        return false;
    // Nothing was taken from them yet, so there's nothing to give back
    if (pHeld->Now == Stage::kAsks)
        m_all.erase(m_all.begin() + (pHeld - m_all.data()));
    else
    {
        pHeld->Now = Stage::kOut;
        pHeld->Why = aWhy;
    }
    return m_hasChanged = true;
}

bool Prison::IsBack(std::string_view aLogin) noexcept
{
    const Held* pHeld = Get(aLogin);
    if (!pHeld || pHeld->Now != Stage::kOut)
        return false;
    m_all.erase(m_all.begin() + (pHeld - m_all.data()));
    return m_hasChanged = true;
}

void Prison::See(std::string_view aLogin, double aSeconds, bool aIsThere, bool aIsOutside) noexcept
{
    Held* pHeld = Get(aLogin);
    if (!pHeld || pHeld->Now != Stage::kIn)
        return;
    pHeld->HasArrived |= aIsThere;
    pHeld->Outside = pHeld->HasArrived && aIsOutside ? pHeld->Outside + aSeconds : 0.;
    if (pHeld->Outside >= m_rules.OutAfter)
        End(aLogin, Ending::kEscaped);
}

void Prison::Tick(double aSeconds, double aDay, double aScale) noexcept
{
    std::vector<std::string> over;
    for (Held& held : m_all)
    {
        held.Waits += aSeconds;
        if (held.Now == Stage::kOut)
            continue;
        if (held.IsKept())
        {
            if (aDay <= 0.)
                continue;
            if (held.Until <= 0. || held.Until > aDay + m_rules.KeptDays)
                held.Until = aDay + m_rules.KeptDays;
            held.Left = std::max(0., held.Until - aDay) * 86400. / std::max(aScale, 1.);
            if (aDay >= held.Until)
                over.push_back(held.Login);
            continue;
        }
        held.Left = std::max(0., held.Left - aSeconds);
        if (held.Left <= 0.)
            over.push_back(held.Login);
    }
    for (const std::string& login : over)
        End(login, Get(login)->IsKept() ? Ending::kLet : Ending::kServed);
}

bool Prison::TakeChanged() noexcept
{
    return std::exchange(m_hasChanged, false);
}

// One line for each of them, then as many lines as it says with what they carried
std::string Prison::Write() const noexcept
{
    std::ostringstream text;
    for (const Held& held : m_all)
    {
        const auto cLines = std::count(held.Gear.begin(), held.Gear.end(), '\n') + (!held.Gear.empty() && held.Gear.back() != '\n' ? 1 : 0);
        text << "held\t" << held.Login << '\t' << int(held.Is) << '\t' << int(held.Now) << '\t' << int(held.Holder) << '\t' << int(held.Side) << '\t' << held.City << '\t' << static_cast<int64_t>(held.Left) << '\t' << held.Ore << '\t' << int(held.Why) << '\t' << held.HasArrived << '\t' << cLines << '\t' << held.IsUnchained << '\t' << static_cast<int64_t>(held.Until * 1000.) << '\n'
             << held.Gear;
        if (!held.Gear.empty() && held.Gear.back() != '\n')
            text << '\n';
    }
    return text.str();
}

void Prison::Read(const std::string& acText) noexcept
{
    m_all.clear();
    std::istringstream lines(acText);
    for (std::string line; std::getline(lines, line);)
    {
        if (!line.starts_with("held\t"))
            continue;
        std::vector<std::string> parts;
        std::istringstream fields(line);
        for (std::string field; std::getline(fields, field, '\t');)
            parts.push_back(field);
        if (parts.size() < 12)
            continue;
        const auto cNumber = [&](size_t aField)
        {
            int64_t number = 0;
            std::from_chars(parts[aField].data(), parts[aField].data() + parts[aField].size(), number);
            return std::max<int64_t>(number, 0);
        };
        Held held;
        held.Login = parts[1];
        held.Is = cNumber(2) == 1 ? Kind::kMine : Kind::kJail;
        held.Now = static_cast<Stage>(std::min<int64_t>(cNumber(3), 2));
        held.Holder = static_cast<uint8_t>(cNumber(4));
        held.Side = static_cast<uint8_t>(cNumber(5));
        const auto cCity = static_cast<size_t>(cNumber(6));
        held.City = HasJail(cCity) ? cCity : kCities - 1;
        held.Left = static_cast<double>(cNumber(7));
        held.Ore = static_cast<uint32_t>(cNumber(8));
        held.Why = static_cast<Ending>(std::min<int64_t>(cNumber(9), 4));
        held.HasArrived = cNumber(10) != 0;
        held.IsUnchained = parts.size() > 12 && cNumber(12) != 0;
        held.Until = parts.size() > 13 ? static_cast<double>(cNumber(13)) / 1000. : 0.;
        for (int64_t i = cNumber(11); i > 0 && std::getline(lines, line); --i)
            held.Gear += line + '\n';
        if (!held.Login.empty() && !Get(held.Login))
            m_all.push_back(std::move(held));
    }
    m_hasChanged = false;
}
