// Part of BattleService.cpp. A player who joins a commander's platoon, of any side and whatever he is to them (31/12/2026 16:24):
// that side and its friends leave him alone while he marches with it. Walking off or saying he leaves ends it and nobody minds, he never
// was one of theirs. Striking them or their friends while he's in it makes them go for him

namespace
{
// How near a commander one has to be to ask, how far off counts as gone and for how long (seconds), and how long they stay after a turncoat
constexpr float kAsksWithin = 1200.f, kWalkedAway = 6000.f;
constexpr double kGoneAfter = 20., kGrudge = 600.;
} // namespace

uint32_t BattleService::PlatoonChiefOf(const std::string& acAccount) const noexcept
{
    const auto it = std::find_if(m_guests.begin(), m_guests.end(), [&](const Guest& acOne) { return acOne.Account == acAccount; });
    return it == m_guests.end() ? 0u : it->Officer;
}

const BattleService::Guest* BattleService::HostedOf(const std::string& acAccount) const noexcept
{
    const auto it = std::find_if(m_guests.begin(), m_guests.end(), [&](const Guest& acOne) { return acOne.Account == acAccount; });
    return it == m_guests.end() ? nullptr : &*it;
}

// Whether a guest of aGuestOf is safe from aSide
bool BattleService::IsSparing(uint8_t aSide, uint8_t aGuestOf) const noexcept
{
    const auto cSides = BattleSide::All().size();
    return aSide < cSides && aGuestOf < cSides && (aSide == aGuestOf || m_war.GetRelation(aSide, aGuestOf) == War::Relation::kAlly);
}

// "!war guest 1": asks the nearest commander. "!war guest 0": leaves
void BattleService::Guesting(Player* apAsks, const std::string& acAccount, const std::string& acLine) noexcept
{
    const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == apAsks; });
    const auto cBody = apAsks ? apAsks->GetCharacter() : std::nullopt;
    spdlog::info("Guest: {} says \"{}\"", acAccount, acLine.substr(0, 4));
    if (cWatcher == m_players.end() || !cBody)
        return;
    const auto cMine = std::find_if(m_guests.begin(), m_guests.end(), [&](const Guest& acOne) { return acOne.Account == acAccount; });
    if (acLine.starts_with("0"))
    {
        if (cMine == m_guests.end())
            return;
        TellPlatoonOwner(*cWatcher, fmt::format("You left {}'s platoon. Nobody minds, you were never one of theirs.", cMine->Name));
        spdlog::info("Guest: {} leaves the platoon of {}", acAccount, cMine->Name);
        m_guests.erase(cMine);
        return;
    }
    const Someone* pChief = nullptr;
    float nearest = kAsksWithin;
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || someone.IsDead || someone.IsConjured || !BattleSide::IsCaptain(someone.Kind) || someone.Side >= BattleSide::All().size() || someone.World != cWatcher->World || (!someone.World && someone.Cell != cWatcher->Cell))
            continue;
        if (const float cFar = Flat(someone.At, cWatcher->Here); cFar < nearest)
            nearest = cFar, pChief = &someone;
    }
    if (!pChief)
    {
        size_t captains = 0;
        for (const Someone& someone : m_everybody)
            captains += someone.IsSoldier && !someone.IsDead && BattleSide::IsCaptain(someone.Kind) && someone.World == cWatcher->World && Flat(someone.At, cWatcher->Here) < 6000.f;
        spdlog::info("Guest: {} asks and no commander is within reach, {} within sight", acAccount, captains);
        TellPlatoonOwner(*cWatcher, "No commander is close enough to ask. Stand beside one.");
        return;
    }
    const uint32_t cOfficer = CommanderOf(*pChief);
    const std::string cName = cOfficer ? std::string(m_war.OfficerName(cOfficer)) : std::string("the commander");
    const auto cPlayer = static_cast<uint32_t>(*cBody);
    const uint8_t cSide = pChief->Side;
    // Not somebody who has just raised a hand against them
    const bool cIsAngry = std::any_of(m_angers.begin(), m_angers.end(), [&](const Anger& acOne) { return acOne.Player == cPlayer && acOne.Until > Now() && IsSparing(acOne.Side, cSide); }) ||
                          std::any_of(m_threats.begin(), m_threats.end(), [&](const auto& acOne) { return acOne.first.first == cPlayer && acOne.second > Now() && IsSparing(acOne.first.second, cSide); });
    if (cIsAngry)
    {
        TellPlatoonOwner(*cWatcher, fmt::format("{} won't have you. Not after what they've seen of you: put your weapon away and give it time.", cName));
        return;
    }
    if (cMine != m_guests.end())
        m_guests.erase(cMine);
    m_guests.push_back({acAccount, pChief->Id, cOfficer, cSide, cName, pChief->At});
    TellPlatoonOwner(*cWatcher, fmt::format("{} takes you along. {} and their friends leave you alone while you march with this platoon. Strike them and it's over.", cName, BattleSide::All()[cSide].cpName));
    spdlog::info("Guest: {} joins the platoon of {} of {}", acAccount, cName, BattleSide::All()[cSide].cpName);
}

// Once a second: whether each is still with his commander
void BattleService::TickGuests() noexcept
{
    for (size_t i = 0; i < m_guests.size();)
    {
        Guest& guest = m_guests[i];
        const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.Account == guest.Account; });
        const auto cBody = cWatcher != m_players.end() && cWatcher->pPlayer ? cWatcher->pPlayer->GetCharacter() : std::nullopt;
        const auto* pCharacter = cBody && m_world.valid(*cBody) ? m_world.try_get<CharacterComponent>(*cBody) : nullptr;
        if (cWatcher == m_players.end())
        {
            m_guests.erase(m_guests.begin() + static_cast<std::ptrdiff_t>(i)); // logged out
            continue;
        }
        if (!pCharacter) // between two places
        {
            ++i;
            continue;
        }
        const auto cChief = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == guest.Body && acOne.IsSoldier && BattleSide::IsCaptain(acOne.Kind) && acOne.Side == guest.Side; });
        const char* cpWhy = nullptr;
        if (pCharacter->IsDead())
            cpWhy = "You fell, and the platoon went on without you.";
        else if (cChief != m_everybody.end() && cChief->IsDead)
            cpWhy = "Your commander has fallen. Nobody there vouches for you now.";
        else
        {
            if (cChief != m_everybody.end())
                guest.At = cChief->At;
            else // the same man in a new body: he was out of everybody's sight, or went through a door
            {
                for (const Someone& someone : m_everybody)
                {
                    if (someone.IsSoldier && !someone.IsDead && BattleSide::IsCaptain(someone.Kind) && someone.Side == guest.Side && (guest.Officer ? CommanderOf(someone) == guest.Officer : Flat(someone.At, guest.At) < kAsksWithin))
                    {
                        guest.Body = someone.Id, guest.At = someone.At;
                        break;
                    }
                }
            }
            // Indoors nothing is measured
            if (!cWatcher->World || Flat(cWatcher->Here, guest.At) < kWalkedAway)
                guest.FarSince = -1.;
            else if (guest.FarSince < 0.)
                guest.FarSince = Now();
            else if (Now() - guest.FarSince > kGoneAfter)
                cpWhy = "You have walked away from your platoon. Nobody minds, you were never one of theirs.";
        }
        if (!cpWhy)
        {
            ++i;
            continue;
        }
        TellPlatoonOwner(*cWatcher, cpWhy);
        spdlog::info("Guest: {} is out of the platoon of {}: {}", guest.Account, guest.Name, cpWhy);
        m_guests.erase(m_guests.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

// A guest who strikes his hosts or their friends
void BattleService::Betrays(const Player* apWho, uint32_t aBody, uint8_t aStruck) noexcept
{
    const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == apWho; });
    if (cWatcher == m_players.end())
        return;
    const auto cMine = std::find_if(m_guests.begin(), m_guests.end(), [&](const Guest& acOne) { return acOne.Account == cWatcher->Account; });
    if (cMine == m_guests.end() || !IsSparing(aStruck, cMine->Side))
        return;
    auto& until = m_threats[std::make_pair(aBody, cMine->Side)];
    until = std::max(until, Now() + kGrudge);
    TellPlatoonOwner(*cWatcher, fmt::format("You turned on them. {}'s platoon wants you dead.", cMine->Name));
    spdlog::info("Guest: {} turned on the platoon of {}", cMine->Account, cMine->Name);
    m_guests.erase(cMine);
}
