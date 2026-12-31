// Part of BattleService.cpp. A player is in a fight outside of a battle: their game says who with, here it's decided who comes

// "<body> <1 when that one began it> <their side, 255 for none> <body of the player>"
void BattleService::Aid(const Player* apAsks, const std::string& acLine) noexcept
{
    uint32_t foe = 0, whom = 0, began = 0, side = 0xFF;
    if (std::sscanf(acLine.c_str(), "%u %u %u %u", &foe, &began, &side, &whom) != 4)
        return;
    const auto cWatcher = [&](const auto& acIs) { return std::find_if(m_players.begin(), m_players.end(), acIs); };
    const auto cAsks = cWatcher([&](const Watcher& acOne) { return acOne.pPlayer == apAsks; });
    const auto cPlayer = cWatcher([&](const Watcher& acOne) { return acOne.pPlayer && acOne.pPlayer->GetCharacter() == static_cast<entt::entity>(whom); });
    const auto cFoe = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == foe; });
    if (cAsks == m_players.end() || cPlayer == m_players.end() || cFoe == m_everybody.end() || cFoe->IsDead || cFoe->IsPlayer)
        return;
    if (cAsks->World != cPlayer->World || Flat(cAsks->Here, cPlayer->Here) > kAround || cFoe->World != cPlayer->World || Flat(cFoe->At, cPlayer->Here) > 6000.f)
        return;
    const auto cSides = static_cast<uint32_t>(BattleSide::All().size());
    size_t place = BattleRoad::kPlaces;
    float nearest = 0.f;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        const BattleMuster* pPost = BattleMuster::At(i);
        const float cAway = pPost ? std::hypot(static_cast<float>(pPost->Middle.X) - cPlayer->At.X, static_cast<float>(pPost->Middle.Y) - cPlayer->At.Y) : 0.f;
        if (pPost && (place == BattleRoad::kPlaces || cAway < nearest))
            place = i, nearest = cAway;
    }
    const size_t cPlace = place;
    WarHelp::Fight fight;
    fight.Sworn = m_table.SideOf(cPlayer->Account);
    fight.Owner = cPlace == BattleRoad::kTown ? static_cast<int>(BattleSide::Find("dragonborn")) : cPlace < BattleRoad::kPlaces && m_war.TownAt(cPlace) ? m_war.TownAt(cPlace)->Owner : WarHelp::kNobody;
    fight.Foe = cFoe->IsSoldier && cFoe->Side < cSides ? cFoe->Side : side < cSides ? static_cast<int>(side) : WarHelp::kNobody;
    fight.Began = began != 0;
    if (fight.Owner >= static_cast<int>(cSides))
        fight.Owner = WarHelp::kNobody;
    if (fight.Owner != WarHelp::kNobody)
    {
        const auto cFeels = m_war.GetStandings().find({static_cast<uint8_t>(fight.Owner), cPlayer->Account});
        fight.Feels = cFeels == m_war.GetStandings().end() ? 0 : cFeels->second;
    }
    const auto cIs = [&](War::Relation aIs) { return [this, aIs](int aOne, int aOther) { return m_war.GetRelation(static_cast<uint8_t>(aOne), static_cast<uint8_t>(aOther)) == aIs; }; };
    for (const uint8_t cSide : WarHelp::Who(fight, cIs(War::Relation::kAlly), cIs(War::Relation::kEnemy)))
    {
        const auto it = std::find_if(m_cries.begin(), m_cries.end(), [&](const Cry& acOne) { return acOne.Foe == foe && acOne.Side == cSide; });
        if (it != m_cries.end())
        {
            it->Until = Now() + kCryLasts;
            continue;
        }
        if (m_cries.size() >= 40)
            continue;
        m_cries.push_back({foe, cSide, Now() + kCryLasts});
        spdlog::info("War: the men of {} at {} help {} against {:X} of {}, {}", BattleSide::All()[cSide].cpName, War::NameOf(cPlace), cPlayer->Name, foe, fight.Foe == WarHelp::kNobody ? "no side" : BattleSide::All()[static_cast<size_t>(fight.Foe)].cpName, fight.Began ? "who attacked" : "whom the player attacked");
    }
}

void BattleService::TellCries(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept
{
    std::erase_if(m_cries, [&](const Cry& acOne) { return acOne.Until <= Now(); });
    for (const Cry& cry : m_cries)
    {
        const auto cFoe = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == cry.Foe; });
        if (cFoe != m_everybody.end() && !cFoe->IsDead && cFoe->World == acPlayer.World && Flat(cFoe->At, acPlayer.Here) < kAround)
            aNotify.Hunts.push_back({cry.Foe, static_cast<uint8_t>(cry.Side | NotifyBattle::Hunted::kHelps)});
    }
}
