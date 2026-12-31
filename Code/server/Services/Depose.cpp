// A coup: a faction's war council turns on whoever holds its seat, and its own men lock them up. Members of War, like Thieves.cpp.
// Who sits in the seat afterwards is the War Table's business, this only jails and says when somebody is loose again
#include <Services/War.h>

#include <Services/CaptiveGround.h>

#include <Structs/BattleRoad.h>

#include <algorithm>

bool War::Depose(uint8_t aSide, const std::string& acAccount, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size())
        return cNo("nobody knows that side");
    const std::string cName = BattleSide::All()[aSide].cpName;
    if (IsDeposed(aSide, acAccount))
        return cNo("they're locked up already");
    // Their own jail: where their lord sits if that's a city, else the first city they have
    const size_t cCities = std::min(m_cities.size(), CaptiveGround::All().size());
    size_t place = SeatOf(aSide);
    if (place >= cCities || m_cities[place].Owner != aSide)
    {
        place = 0;
        while (place < cCities && m_cities[place].Owner != aSide)
            ++place;
    }
    if (place >= cCities)
        return cNo(cName + " hold no city with a jail");

    if (!acAccount.empty())
    {
        if (HeldAt(acAccount))
            return cNo(acAccount + " is locked up already");
        m_lockUps.push_back({acAccount, aSide, place}); // PrisonService takes them
        m_deposed[{aSide, acAccount}] = {place, false};
        m_played.insert(aSide);
        m_news.push_back(acAccount + " is arrested by their own " + cName + " and locked up in " + NameOf(place));
        return true;
    }

    Lead& lead = m_leads[aSide];
    if (lead.Is == Seat::State::kDead)
        return cNo("they have no lord right now");
    if (lead.Is == Seat::State::kHeld || m_leadersHeld.count(aSide))
        return cNo(TitleOf(aSide) + " is locked up already");
    const std::string cKey = m_rules.LeaderKey ? m_rules.LeaderKey(aSide) : std::string();
    if (cKey.empty() || m_captives.Find(cKey))
        return cNo(TitleOf(aSide) + " can't be had right now");
    Captives::Captive lord;
    lord.Key = cKey;
    lord.Is = Captives::Kind::kPerson;
    lord.Side = lord.Holder = aSide;
    lord.City = place;
    lord.Home = BattleRoad::kPlaces;
    lord.As = Captives::Fate::kJail;
    m_captives.LockLeader(std::move(lord));
    m_leadersHeld[aSide] = cKey;
    m_captives.Keep(cKey, true);
    lead.Is = Seat::State::kHeld;
    lead.Army = 0;
    m_deposed[{aSide, std::string()}] = {place, true};
    m_played.insert(aSide);
    m_news.push_back(TitleOf(aSide) + " is arrested by their own men and locked up in " + NameOf(place));
    return true;
}

bool War::IsDeposedKey(const std::string& acKey) const noexcept
{
    for (const auto& [side, key] : m_leadersHeld)
    {
        if (key == acKey)
            return IsDeposed(side);
    }
    return false;
}

std::vector<War::Loose> War::TakeLoose() noexcept
{
    // The lord is told of where they get free (LeaderEnded). A player is loose once they've been behind bars and aren't any more
    for (auto it = m_deposed.begin(); it != m_deposed.end();)
    {
        const auto& [side, account] = it->first;
        if (!account.empty())
        {
            if (HeldAt(account))
                it->second.IsSeen = true;
            else if (it->second.IsSeen)
            {
                m_loose.push_back({side, account, false});
                it = m_deposed.erase(it);
                continue;
            }
        }
        ++it;
    }
    return std::exchange(m_loose, {});
}
