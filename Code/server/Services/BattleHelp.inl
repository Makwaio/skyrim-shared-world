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
    // A brawl with our own townsfolk on our own land is no attack that soldiers answer
    if (fight.Foe == WarHelp::kNobody && fight.Owner != WarHelp::kNobody && fight.Owner == fight.Sworn)
    {
        // the factions of Skyrim.esm that townsfolk are in: every Town...Faction and the crime factions of the holds and the Orcs
        static constexpr uint32_t kTownsfolk[] = {0x267E3, 0x267EA, 0x2816B, 0x2816C, 0x2816D, 0x2816E, 0x2816F, 0x28170, 0x29DB0, 0x28713, 0x13481, 0x28172, 0x28173, 0x28174, 0x28176, 0x28177, 0x28178, 0x28179, 0x2817A, 0x2817B, 0x2817C, 0x2817D, 0x2817E, 0x2817F, 0x28181, 0x28182, 0x28183, 0x28184, 0x28185, 0x28186, 0x284AF, 0x284B0, 0x284B1, 0x284B2, 0x284B4, 0x284B5, 0x284B7, 0x284B8, 0x29DB1, 0x29DB2, 0x2A450, 0x2A451, 0x2A452, 0x2A453, 0x2A454, 0x2C005, 0x2C006, 0x3874C};
        const auto* pFoe = m_world.try_get<CharacterComponent>(static_cast<entt::entity>(cFoe->Id));
        const auto cLives = [&](const auto& acList) {
            return std::any_of(acList.begin(), acList.end(), [&](const auto& acOne) {
                return acOne.Rank >= 0 && std::any_of(std::begin(kTownsfolk), std::end(kTownsfolk), [&](uint32_t aId) { return acOne.Id == IdOf("Skyrim.esm", aId); });
            });
        };
        if (pFoe && (cLives(pFoe->FactionsContent.NpcFactions) || cLives(pFoe->FactionsContent.ExtraFactions)))
        {
            spdlog::info("War: {} fights their own townsfolk, {:X}: the soldiers stay out of it", cPlayer->pPlayer->GetUsername().c_str(), foe);
            return;
        }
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

// "<body of the player who struck> [killed]", said by the game of the one who was struck. "Your soldiers arrest people who attack you" goes for
// players too: a soldier of the side you serve, close by, binds them. Being sworn is enough, nobody has to command anybody, and how
// anybody fights stays as it is
void BattleService::HitBy(const Player* apAsks, const std::string& acLine) noexcept
{
    constexpr double kOneBlow = 0.8, kForgotten = 20., kBeganFor = 60.; // one swing is no attack, two are, and one that kills is
    constexpr float kSoldierSees = 2000.f;
    uint32_t by = 0;
    if (std::sscanf(acLine.c_str(), "%u", &by) != 1)
        return;
    const auto cWatcher = [&](const auto& acIs) { return std::find_if(m_players.begin(), m_players.end(), acIs); };
    const auto cStruck = cWatcher([&](const Watcher& acOne) { return acOne.pPlayer == apAsks; });
    const auto cBy = cWatcher([&](const Watcher& acOne) { return acOne.pPlayer && acOne.pPlayer->GetCharacter() == static_cast<entt::entity>(by); });
    if (cStruck == m_players.end() || cBy == m_players.end() || cStruck == cBy || cStruck->Account.empty() || cBy->Account.empty())
        return;
    const auto cIsWith = [&](const GameId& acWorld, const GameId& acCell, const Battle::Spot& acAt, float aReach) {
        return acWorld == cStruck->World && (cStruck->World || acCell == cStruck->Cell) && Flat(acAt, cStruck->Here) < aReach;
    };
    if (!cIsWith(cBy->World, cBy->Cell, cBy->Here, kAround))
        return;

    const double cNow = Now();
    Blows& blows = m_blows[{cBy->Account, cStruck->Account}];
    if (!blows.Count || cNow - blows.Last > kForgotten)
        blows = {cNow, cNow, 1};
    else if (cNow - blows.Last >= kOneBlow)
        blows.Last = cNow, ++blows.Count;
    // A blow that kills needs no second one (1/1/2027: a player was killed among their side's soldiers and nobody was arrested)
    const bool cKilled = acLine.ends_with(" killed");
    if (blows.Count < 2 && !cKilled)
        return;
    // Whoever struck first began it: hitting back gets nobody arrested
    const auto cBack = m_blows.find({cStruck->Account, cBy->Account});
    if (cBack != m_blows.end() && cNow - cBack->second.Last < kBeganFor && cBack->second.First < blows.First)
        return;

    const int cSide = m_table.SideOf(cStruck->Account);
    const int cHis = m_table.SideOf(cBy->Account);
    // Between sides at war it's the war, not a crime: the soldiers fight them as they always do
    if (cSide < 0 || (cHis >= 0 && m_war.GetRelation(static_cast<uint8_t>(cHis), static_cast<uint8_t>(cSide)) == War::Relation::kEnemy))
        return;
    auto& shackles = m_world.ctx().at<ShackleService>();
    if (shackles.HolderOf(static_cast<entt::entity>(by)))
        return;
    uint32_t soldier = 0;
    float nearest = kSoldierSees;
    for (const Someone& one : m_everybody)
    {
        if (!one.IsSoldier || one.IsDead || one.IsConjured || one.IsPlayer || one.Side != cSide || !cIsWith(one.World, one.Cell, one.At, kSoldierSees))
            continue;
        if (const float cAway = Flat(one.At, cBy->Here); cAway < nearest)
            nearest = cAway, soldier = one.Id;
    }
    if (!soldier)
        return;
    const char* const cpWhyNot = shackles.Arrest(static_cast<entt::entity>(by), static_cast<entt::entity>(soldier), static_cast<uint8_t>(cSide), false);
    spdlog::info("War: {} attacks {}, the men of {} arrest them: {}", cBy->Name, cStruck->Name, BattleSide::All()[static_cast<size_t>(cSide)].cpName, cpWhyNot ? cpWhyNot : "done");
    if (cpWhyNot)
        return;
    blows.Count = 0;
    TellPlatoonOwner(*cBy, std::string("You're arrested for attacking ") + cStruck->Name + ".");
    TellPlatoonOwner(*cStruck, std::string(BattleSide::All()[static_cast<size_t>(cSide)].cpName) + " soldiers arrest " + cBy->Name + " for attacking you.");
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
