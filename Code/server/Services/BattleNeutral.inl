// Part of BattleService.cpp. Whom the soldiers go for among the players: those who serve an enemy of theirs, and whoever has struck them and
// meant it. Everybody else walks past. The games decide it with what they are told here

// "<side>": this player strikes the men of that side, and it was no blow that went astray
void BattleService::Struck(const Player* apAsks, const std::string& acLine) noexcept
{
    uint32_t side = 0xFF;
    if (std::sscanf(acLine.c_str(), "%u", &side) != 1 || side >= BattleSide::All().size() || !apAsks || !apAsks->GetCharacter())
        return;
    const auto cSide = static_cast<uint8_t>(side);
    const auto cPlayer = static_cast<uint32_t>(*apAsks->GetCharacter());
    Betrays(apAsks, cPlayer, cSide);
    // capture65: striking the soldiers of a place one stands in declares war on it (31/12 22:20)
    const auto cWho = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == apAsks; });
    for (uint8_t place = 0; cWho != m_players.end() && place < BattleRoad::kPlaces; ++place)
    {
        const Watcher& player = *cWho;
        if (!BattleGround::Has(place) || !m_war.TownAt(place))
            continue;
        const BattleGround& ground = BattleGround::Of(place);
        const Battle::Spot cMiddle{static_cast<float>(ground.Middle.X), static_cast<float>(ground.Middle.Y), 0.f};
        if ((player.World != IdOf(kSkyrim, kTamriel) && player.World != IdOf(kSkyrim, ground.WorldId)) || Flat(player.At, cMiddle) >= ground.Reach)
            continue;
        const auto cOwner = m_war.HolderOf(place);
        const int cMine = SideHere(player, place);
        if (!cOwner || *cOwner != cSide || cMine < 0 || cMine == cSide || m_war.IsStormed(place))
            continue;
        const auto cMen = static_cast<uint32_t>(std::count_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acWho) { return acWho.IsSoldier && !acWho.IsDead && !acWho.IsConjured && !acWho.IsLetGo && acWho.Side == cMine && Flat(acWho.At, player.At) < ground.Reach; }));
        std::string why;
        if (m_war.StormByHand(static_cast<uint8_t>(cMine), place, cMen, player.Name, why))
        {
            spdlog::info("Battle: {} declares war on {} by striking, with {} men", player.Name, War::NameOf(place), cMen);
            TellPlatoonOwner(player, std::string("War is declared on ") + War::NameOf(place) + "! It is on your War Table as your attack.");
            SaveIn(1.);
        }
        else if (double& until = m_ringTold[{player.Id, place}]; until <= Now())
        {
            until = Now() + 90.;
            TellPlatoonOwner(player, why);
        }
        break;
    }
    const auto it = std::find_if(m_angers.begin(), m_angers.end(), [&](const Anger& acOne) { return acOne.Player == cPlayer && acOne.Side == cSide; });
    if (it != m_angers.end())
    {
        it->Until = Now() + kAngerLasts;
        return;
    }
    if (m_angers.size() >= 60)
        return;
    m_angers.push_back({cPlayer, cSide, Now() + kAngerLasts});
    spdlog::info("War: {} fights the men of {}", apAsks->GetUsername().c_str(), BattleSide::All()[cSide].cpName);
}

bool BattleService::MindsColors(Player* apPlayer, uint8_t aSide, uint8_t aWhose) const noexcept
{
    const size_t cSides = BattleSide::All().size();
    if (!bEnemyColors || aSide >= cSides || aWhose >= cSides || aSide == aWhose || m_war.GetRelation(aSide, aWhose) != War::Relation::kEnemy)
        return false;
    const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == apPlayer; });
    const int cTheirs = it == m_players.end() ? -1 : m_table.SideOf(it->Account);
    if (const Guest* pGuest = it != m_players.end() ? HostedOf(it->Account) : nullptr; pGuest && IsSparing(aSide, pGuest->Side))
        return false; // a guest may wear what he likes
    return cTheirs != aSide && (cTheirs < 0 || m_war.GetRelation(static_cast<uint8_t>(cTheirs), aSide) != War::Relation::kAlly); // their own know who it is
}

void BattleService::SawColors(Player* apPlayer, uint8_t aSide, uint8_t aWhose) noexcept
{
    constexpr double kStaysAfter = 25.;
    const auto cBody = apPlayer->GetCharacter();
    if (!cBody || !MindsColors(apPlayer, aSide, aWhose))
        return;
    auto& until = m_threats[{static_cast<uint32_t>(*cBody), aSide}];
    if (until <= Now())
        spdlog::info("Battle: {} take {} for one of the {}, by the clothes", BattleSide::All()[aSide].cpKey, apPlayer->GetUsername().c_str(), BattleSide::All()[aWhose].cpKey);
    until = std::max(until, Now() + kStaysAfter);
}

// Which enemy sides see a threat in which player: a weapon in hand, four or more with him, or their place is under siege or expects an attack
void BattleService::SeeThreats() noexcept
{
    constexpr size_t kTooMany = 4;
    constexpr double kWithThem = 2000., kStaysWary = 20., kStaysAlarmed = 3.;
    std::erase_if(m_threats, [&](const auto& acOne) { return acOne.second <= Now(); });
    for (const Watcher& player : m_players)
    {
        const auto cBody = player.pPlayer ? player.pPlayer->GetCharacter() : std::nullopt;
        const auto* pCharacter = cBody && m_world.valid(*cBody) ? m_world.try_get<CharacterComponent>(*cBody) : nullptr;
        const int cHis = m_table.SideOf(player.Account);
        if (!pCharacter || pCharacter->IsDead() || cHis < 0)
            continue;
        const auto cIsEnemy = [&](uint8_t aSide) { return m_war.GetRelation(aSide, static_cast<uint8_t>(cHis)) == War::Relation::kEnemy; };
        size_t others = 0;
        if (const NotifySquad* pSquad = m_world.ctx().at<SquadService>().GetSquads().Get(player.Id))
            others = std::count_if(pSquad->Men.begin(), pSquad->Men.end(), [](const auto& acMan) { return acMan.Group == 0; });
        for (const Watcher& other : m_players)
        {
            const int cTheirs = m_table.SideOf(other.Account);
            others += &other != &player && other.World == player.World && other.Cell == player.Cell && Flat(other.Here, player.Here) < kWithThem && !(cTheirs >= 0 && cIsEnemy(static_cast<uint8_t>(cTheirs)));
        }
        const bool cIsLoud = !bFoesTalk || pCharacter->IsWeaponDrawn() || others >= kTooMany;
        const size_t cPlace = TerritoryAt(player.At.X, player.At.Y);
        const War::City* pTown = cPlace < BattleRoad::kPlaces ? m_war.TownAt(cPlace) : nullptr;
        const auto cHeld = cPlace < BattleRoad::kPlaces ? m_war.HolderOf(cPlace) : std::nullopt;
        const bool cIsAlarmed = pTown && (pTown->Warned >= 0. || std::any_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) {
            return acArmy.To == cPlace && acArmy.Why == War::Purpose::kAttack && acArmy.Is == War::State::kSiege;
        }));
        for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
        {
            // On their own land, with a war running between the two, nobody is left be (1/1)
            const bool cIsAtWar = cHeld && *cHeld == side && !m_war.HasTruce(side, static_cast<uint8_t>(cHis));
            if (!cIsEnemy(side) || !(cIsLoud || cIsAtWar || (cIsAlarmed && pTown->Owner == side)))
                continue;
            const auto cKey = std::make_pair(static_cast<uint32_t>(*cBody), side);
            if (!m_threats.count(cKey))
                spdlog::info("Battle: {} see a threat in {}: {}", BattleSide::All()[side].cpKey, player.Name, !cIsLoud ? (cIsAtWar ? "at war, on their land" : "their place expects an attack") : pCharacter->IsWeaponDrawn() ? "weapon in hand" : fmt::format("{} with them", others));
            m_threats[cKey] = std::max(m_threats[cKey], Now() + (cIsLoud || cIsAtWar ? kStaysWary : kStaysAlarmed));
        }
    }
}

void BattleService::TellWhoServes(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept
{
    std::erase_if(m_angers, [&](const Anger& acOne) { return acOne.Until <= Now(); });
    for (const Watcher& other : m_players)
    {
        if (!other.pPlayer || !other.pPlayer->GetCharacter() || other.World != acPlayer.World || Flat(other.Here, acPlayer.Here) >= kAround)
            continue;
        const auto cBody = static_cast<uint32_t>(*other.pPlayer->GetCharacter());
        if (const int cSide = m_table.SideOf(other.Account); cSide >= 0)
            aNotify.Hunts.push_back({cBody, static_cast<uint8_t>(cSide | NotifyBattle::Hunted::kServes)});
        const Guest* pGuest = HostedOf(other.Account);
        if (pGuest)
            aNotify.Hunts.push_back({cBody, static_cast<uint8_t>(pGuest->Side | NotifyBattle::Hunted::kGuest)});
        for (const auto& [who, _] : m_threats)
        {
            if (who.first == cBody && !(pGuest && IsSparing(who.second, pGuest->Side)))
                aNotify.Hunts.push_back({cBody, who.second});
        }
        for (const Anger& anger : m_angers)
        {
            if (anger.Player == cBody && !(pGuest && IsSparing(anger.Side, pGuest->Side)))
                aNotify.Hunts.push_back({cBody, static_cast<uint8_t>(anger.Side | NotifyBattle::Hunted::kStruck)});
        }
    }
}
