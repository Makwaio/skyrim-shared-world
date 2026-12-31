// Included at the end of BattleService.cpp: a player who marches with the commander of another side fights for that side as long as he's with
// him (31/12/2026 16:24: "You can capture points for other factions under their commanders too."). At every flag he counts as one
// of theirs, and their towers see for him. Nobody serves an enemy of his own side, and he keeps his own side all the while.

namespace
{
constexpr double kMarchesFor = 15.;     // seconds close to the commander until he takes them for one of his
constexpr double kServesOn = 60.;       // and without him, until they're on their own again
constexpr float kWalksWith = 1300.f;
constexpr float kStillWith = 7000.f;    // a fight goes over some ground
} // namespace

int BattleService::ServedSide(const std::string& acAccount) const noexcept
{
    const auto it = m_serves.find(acAccount);
    return it == m_serves.end() ? -1 : it->second.Side;
}

std::optional<uint8_t> BattleService::ServesUnder(const std::string& acAccount) const noexcept
{
    const int cSide = ServedSide(acAccount);
    return cSide < 0 ? std::nullopt : std::optional(static_cast<uint8_t>(cSide));
}

// For whom that player stands at the flags of a place, -1 for nobody
int BattleService::SideHere(const Watcher& acPlayer, size_t aPlace) const noexcept
{
    const int cOwn = m_table.SideOf(acPlayer.Account), cServes = ServedSide(acPlayer.Account);
    const auto cOwner = m_war.HolderOf(aPlace);
    const auto& armies = m_war.GetArmies();
    const auto cIsIn = [&](int aSide) {
        if (aSide < 0)
            return false;
        const Clash* const pClash = FindClash(static_cast<uint8_t>(aPlace));
        return (cOwner && *cOwner == aSide) || (pClash && pClash->Fight.IsOn() && pClash->Fight.GetRules().Attacks == aSide) ||
               std::any_of(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return acArmy.To == aPlace && acArmy.Is == War::State::kSiege && (acArmy.Side == aSide || acArmy.For == aSide); });
    };
    if (cIsIn(cOwn) || cServes < 0)
    {
        if (cOwn < 0 || cIsIn(cOwn) || !cOwner)
            return cOwn;
        // An ally of one of the two is on his side without a word
        const auto cIsAlly = [&](uint8_t aSide) { return m_war.GetRelation(static_cast<uint8_t>(cOwn), aSide) == War::Relation::kAlly; };
        const auto it = std::find_if(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return acArmy.To == aPlace && acArmy.Is == War::State::kSiege && cIsAlly(acArmy.For); });
        const bool cHelpsOwner = cIsAlly(*cOwner);
        return cHelpsOwner == (it != armies.end()) ? cOwn : cHelpsOwner ? static_cast<int>(*cOwner) : static_cast<int>(it->For);
    }
    return cServes;
}

void BattleService::WatchServices() noexcept
{
    const auto cName = [&](uint8_t aSide) { return std::string(BattleSide::All()[aSide].cpName); };
    std::erase_if(m_serves, [&](const auto& acOne) { return std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Account == acOne.first; }); });
    for (const Watcher& player : m_players)
    {
        if (player.Account.empty())
            continue;
        const int cOwn = m_table.SideOf(player.Account);
        const auto cMayServe = [&](uint8_t aSide) { return aSide != cOwn && (cOwn < 0 || m_war.GetRelation(static_cast<uint8_t>(cOwn), aSide) != War::Relation::kEnemy || m_war.HasTruce(static_cast<uint8_t>(cOwn), aSide)); };
        // The commanders of armies around them, by their bodies
        uint32_t beside = 0;
        float next = kWalksWith;
        bool isStillThere = false;
        const auto it = m_serves.find(player.Account);
        for (const Someone& someone : m_everybody)
        {
            if (!someone.IsSoldier || someone.IsDead || someone.IsConjured || someone.IsLetGo || someone.IsOfPlatoon || !IsMarcher(someone.Tag) || someone.World != player.World)
                continue;
            const float cAway = Flat(someone.At, player.At);
            if (it != m_serves.end() && ArmyIdOf(someone.Tag) == it->second.Army && cAway < kStillWith)
                isStillThere = true;
            if (cAway >= next || !BattleSide::IsCaptain(someone.Kind) || someone.Side >= BattleSide::All().size() || IsPatrol(someone.Tag))
                continue;
            if (const War::Army* const pArmy = m_war.Find(ArmyIdOf(someone.Tag)); pArmy && cMayServe(pArmy->Side))
                next = cAway, beside = pArmy->Id;
        }
        if (it != m_serves.end())
        {
            Service& service = it->second;
            const War::Army* const pArmy = m_war.Find(service.Army);
            // They have reached the place and fight for it: the bodies belong to the battle then
            if (pArmy && !isStillThere && pArmy->To < BattleRoad::kPlaces && pArmy->Is == War::State::kSiege && IsAround(player, static_cast<uint8_t>(pArmy->To)))
                isStillThere = true;
            if (isStillThere && cMayServe(service.Side))
                service.Seen = Now();
            if (!cMayServe(service.Side) || Now() - service.Seen > kServesOn)
            {
                TellPlatoonOwner(player, fmt::format("You are on your own again and no longer fight for {}.", cName(service.Side)));
                spdlog::info("Battle: {} no longer fights for {}", player.Name, cName(service.Side));
                m_serves.erase(it);
                m_walksWith.erase(player.Account);
            }
            continue;
        }
        auto& walks = m_walksWith[player.Account];
        if (!beside || walks.first != beside)
        {
            walks = {beside, Now()};
            continue;
        }
        if (Now() - walks.second < kMarchesFor)
            continue;
        const War::Army* const pArmy = m_war.Find(beside);
        m_serves[player.Account] = {pArmy->Side, beside, Now()};
        TellPlatoonOwner(player, fmt::format("You march with {} now. Where they take a flag you count as one of them, until you leave them.", cName(pArmy->Side)));
        spdlog::info("Battle: {} fights for {} with army {}", player.Name, cName(pArmy->Side), beside);
    }
}
