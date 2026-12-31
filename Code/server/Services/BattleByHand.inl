// Included at the end of BattleService.cpp: players and soldiers of a side who stand in a ring of somebody else's place attack it, four of them at
// least, and only a place on a route their side has picked (31/12 08:04). And why a flag doesn't move, and where an army has gone that somebody waits for.

namespace
{
constexpr double kStandFor = 3.;        // seconds all of them stand there until it's an attack
constexpr double kLooksOn = 8.;         // and with too few of them until the game says how it's done
constexpr double kTellsAgain = 90.;
constexpr float kRingHeight = 2800.f;   // as in Battle.cpp
constexpr float kWaitsForThem = 14000.f;
} // namespace

void BattleService::WatchRings() noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    std::erase_if(m_ringTold, [&](const auto& acEntry) { return acEntry.second < Now(); });
    std::erase_if(m_inRing, [&](const auto& acEntry) { return std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Id == acEntry.first; }); });
    for (const Watcher& player : m_players)
    {
        std::optional<size_t> place;
        Battle::Spot ringAt;
        float reach = 0.f;
        for (uint8_t i = 0; i < BattleRoad::kPlaces && !place && player.World == cTamriel; ++i)
        {
            if (!BattleGround::Has(i) || !m_war.TownAt(i) || !IsAround(player, i))
                continue;
            const auto cFlags = BattleMuster::FlagsAt(i, m_war.CountFlags(i));
            for (size_t flag = 0; flag < cFlags.size() && !place; ++flag)
            {
                const Battle::Spot cAt{static_cast<float>(cFlags[flag].X), static_cast<float>(cFlags[flag].Y), static_cast<float>(cFlags[flag].Z)};
                const float cReach = BattleMuster::ReachOf(cFlags, flag);
                if (Flat(player.At, cAt) < cReach && std::abs(player.At.Z - cAt.Z) < kRingHeight)
                    place = i, ringAt = cAt, reach = cReach;
            }
        }
        const auto cOwner = place ? m_war.HolderOf(*place) : std::nullopt;
        const int cSide = place ? SideHere(player, *place) : m_table.SideOf(player.Account);
        if (!cOwner || *cOwner == cSide || m_war.IsStormed(*place) || (FindClash(static_cast<uint8_t>(*place)) && FindClash(static_cast<uint8_t>(*place))->Fight.IsOn()))
        {
            m_inRing.erase(player.Id);
            continue;
        }
        InRing& ring = m_inRing[player.Id];
        if (ring.Since <= 0. || ring.Place != *place)
            ring = InRing{*place, Now()};
        const auto cTell = [&](const std::string& acText) {
            double& until = m_ringTold[{player.Id, *place}];
            if (until > Now())
                return;
            until = Now() + kTellsAgain;
            TellPlatoonOwner(player, acText);
        };
        const std::string cName = War::NameOf(*place);
        const double cStays = Now() - ring.Since;
        if (cSide < 0)
        {
            if (cStays > kLooksOn)
                cTell(fmt::format("You serve nobody, so the flag of {} doesn't move for you. Swear yourself to a leader first.", cName));
            continue;
        }
        const auto cMine = static_cast<uint8_t>(cSide);
        const auto cIsIn = [&](const Battle::Spot& acWho) { return Flat(acWho, ringAt) < reach && std::abs(acWho.Z - ringAt.Z) < kRingHeight; };
        const auto cPlayers = static_cast<uint32_t>(std::count_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.World == cTamriel && SideHere(acOne, *place) == cSide && cIsIn(acOne.At); }));
        const auto cMen = static_cast<uint32_t>(std::count_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acWho) { return acWho.IsSoldier && !acWho.IsDead && !acWho.IsConjured && !acWho.IsLetGo && acWho.Side == cMine && cIsIn(acWho.At); }));
        const uint32_t cNeeds = m_war.GetRules().Battles.Flags.Least;
        if (cPlayers + cMen < cNeeds)
        {
            ring.Stood = 0.;
            const bool cIsHostile = !m_war.HasSworn(cMine, *cOwner) && m_war.GetRelation(cMine, *cOwner) != War::Relation::kAlly;
            if (cStays > kLooksOn && cIsHostile && (m_war.IsOnPath(cMine, *place) || m_war.GetRelation(cMine, *cOwner) == War::Relation::kEnemy))
                cTell(fmt::format("It takes {} of your side in this ring to take {}, here you are {}. Bring soldiers.", cNeeds, cName, cPlayers + cMen));
            continue;
        }
        ring.Stood = ring.Stood > 0. ? ring.Stood : Now();
        if (Now() - ring.Stood < kStandFor)
            continue;
        ring.Stood = Now(); // the next try takes as long
        std::string why;
        if (!m_war.StormByHand(cMine, *place, cMen, player.Name, why))
        {
            cTell(why);
            continue;
        }
        spdlog::info("Battle: {} attacks {} with {} players and {} men in the ring", player.Name, cName, cPlayers, cMen);
        for (const Watcher& other : m_players)
        {
            if (SideHere(other, *place) == cSide && (other.Id == player.Id || IsAround(other, static_cast<uint8_t>(*place))))
                TellPlatoonOwner(other, fmt::format("{} {}! {} of you in a ring and more than they have there, then its flag comes down. Its people are warned.", other.Id == player.Id ? std::string("You attack") : std::string(player.pPlayer->GetUsername().c_str()) + " attacks", cName, cNeeds));
        }
        m_inRing.erase(player.Id);
        SaveIn(1.);
    }
}

// Somebody has sent them somewhere else than where a player waits for them. The War Table shows the same list to the others
void BattleService::WatchTurns() noexcept
{
    for (const War::Turned& turned : m_war.GetTurned())
    {
        if (turned.Number <= m_toldTurned)
            continue;
        m_toldTurned = turned.Number;
        if (!BattleGround::Has(turned.Was) || turned.Seconds > 60. || turned.Why.starts_with("they are done"))
            continue;
        const auto& middle = BattleGround::Of(turned.Was).Middle;
        const std::string cWas = War::NameOf(turned.Was), cNow = turned.Now < BattleRoad::kPlaces ? War::NameOf(turned.Now) : "";
        for (const Watcher& player : m_players)
        {
            if (m_table.SideOf(player.Account) != turned.Side || Flat(player.At, {static_cast<float>(middle.X), static_cast<float>(middle.Y), 0.f}) > kWaitsForThem)
                continue;
            TellPlatoonOwner(player, cNow.empty()                             ? fmt::format("The {} men on the way to {} don't come: {}.", turned.Men, cWas, turned.Why)
                                     : turned.Is == War::Purpose::kHome ? fmt::format("The {} men on the way to {} are called back to {}.", turned.Men, cWas, cNow)
                                                                        : fmt::format("The {} men on the way to {} turn to {} now: {}.", turned.Men, cWas, cNow, turned.Why));
        }
    }
}
