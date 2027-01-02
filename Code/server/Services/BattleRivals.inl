// Part of BattleService.cpp. Commanders of other sides whom players get to know (2/1/2027 08:52): who fights whom right now, what the
// commander calls out to that player, and what comes of it. The words and the memory are in Rivals.h, they're kept in battles.txt. What
// anybody can take or deal is never touched in here

namespace
{
constexpr float kRivalSees = 6000.f, kRivalGone = 4500.f;
constexpr double kDuelOver = 20.;      // seconds without a blow or a look at each other
constexpr double kRivalBreath = 6.;    // between two lines of the same man
constexpr double kRivalPeace = 13.;    // longer than the games remember a blow (kRivalBlow in the client)
constexpr double kSameMeeting = 600.;  // what comes within that time is still the same meeting
constexpr float kAtHisEnd = 0.35f;     // of his health: whoever stops there has let him live
} // namespace

// The number of a commander who isn't on this player's side, nor a friend of it. 0: nobody like that
uint32_t BattleService::RivalFor(const std::string& acAccount, const Someone& acWho) const noexcept
{
    const uint32_t cOfficer = acAccount.empty() || acWho.Side >= BattleSide::All().size() ? 0u : CommanderOf(acWho);
    const int cMine = m_table.SideOf(acAccount);
    return cMine >= 0 && (cMine == acWho.Side || m_war.GetRelation(static_cast<uint8_t>(cMine), acWho.Side) == War::Relation::kAlly) ? 0u : cOfficer;
}

// True the first time in a while: they meet again
bool BattleService::RivalMeets(uint32_t aOfficer, const std::string& acAccount) noexcept
{
    const auto [it, cIsNew] = m_rivalMet.try_emplace({aOfficer, acAccount}, Now());
    const bool cIsAnew = cIsNew || Now() - it->second > kSameMeeting;
    it->second = Now();
    return cIsAnew;
}

void BattleService::RivalSays(uint32_t aBody, uint32_t aOfficer, const Watcher& acPlayer, const char* acpKind, Rivals::Case aCase) noexcept
{
    const auto cBody = static_cast<entt::entity>(aBody);
    const auto cPlayer = acPlayer.pPlayer ? acPlayer.pPlayer->GetCharacter() : std::nullopt;
    if (!cPlayer || !m_world.valid(cBody))
        return;
    const std::string cName = m_war.OfficerName(aOfficer);
    const std::string cText = m_rivals.Say(aCase, acPlayer.Account, acPlayer.pPlayer->GetUsername().c_str(), static_cast<uint32_t>(Now() * 10.) + aBody);
    m_rivalSaid[aOfficer] = Now();
    NotifyNpcTalk talk{};
    talk.ServerId = aBody;
    talk.PlayerServerId = World::ToInteger(*cPlayer);
    talk.Action = fmt::format("rival {} {}", acpKind, cName).c_str(); // NpcTalkService::OnNpcTalk in the client
    talk.Text = cText.c_str();
    GameServer::Get()->SendToPlayersInRange(talk, cBody);
    spdlog::info("Rival: {} to {}, {}: {}", cName, acPlayer.Account, acpKind, cText);
}

// "<body of the commander> <body of the player, 0 for whoever says it>": they're at each other. The games say it every few seconds
void BattleService::RivalFights(const Player* apAsks, const std::string& acLine) noexcept
{
    uint32_t body = 0, whom = 0;
    if (std::sscanf(acLine.c_str(), "%u %u", &body, &whom) != 2 || !apAsks || !apAsks->GetCharacter())
        return;
    const Watcher* const pPlayer = PlayerWith(whom ? whom : World::ToInteger(*apAsks->GetCharacter()));
    const auto cFoe = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == body; });
    if (!pPlayer || cFoe == m_everybody.end() || cFoe->IsDead || cFoe->World != pPlayer->World || (!cFoe->World && cFoe->Cell != pPlayer->Cell) || Flat(cFoe->At, pPlayer->Here) > kRivalSees)
        return;
    const uint32_t cOfficer = RivalFor(pPlayer->Account, *cFoe);
    if (!cOfficer)
        return;
    if (const auto peace = m_rivalPeace.find({cOfficer, pPlayer->Account}); peace != m_rivalPeace.end() && Now() < peace->second)
        return; // just over, a blow from before that is still on its way
    const auto [it, cIsNew] = m_duels.try_emplace({cOfficer, pPlayer->Account});
    Duel& duel = it->second;
    duel.Body = body;
    duel.Last = Now();
    if (cIsNew)
        duel.At = cFoe->At;
}

// How it ended goes into what he remembers
void BattleService::EndDuel(uint32_t aOfficer, const std::string& acAccount, Rivals::Last aHow) noexcept
{
    const auto cOfficer = m_war.FindOfficer(aOfficer);
    if (!cOfficer)
        return;
    m_rivalPeace[{aOfficer, acAccount}] = Now() + kRivalPeace;
    Rivals::Record& record = m_rivals.Of(aOfficer, acAccount, cOfficer->Name);
    record.Was = aHow;
    switch (aHow)
    {
    case Rivals::Last::kLostToHim: ++record.Lost, Rivals::Feel(record, 1); break;
    case Rivals::Last::kBeatHim: ++record.Beaten, Rivals::Feel(record, -8); break;
    case Rivals::Last::kSparedHim: ++record.Spared, Rivals::Feel(record, 20); break;
    case Rivals::Last::kFledHim: ++record.Fled, Rivals::Feel(record, -3); break;
    case Rivals::Last::kTruce: ++record.Truces, Rivals::Feel(record, 6); break;
    default: break;
    }
    spdlog::info("Rival: the fight of {} and {} is over ({}), bond {}", cOfficer->Name, acAccount, static_cast<uint32_t>(aHow), record.Bond);
    SaveIn(5.);
}

// Once a second
void BattleService::WatchRivals() noexcept
{
    for (auto it = m_duels.begin(); it != m_duels.end();)
    {
        const uint32_t cOfficer = it->first.first;
        const std::string cAccount = it->first.second;
        Duel& duel = it->second;
        const auto cOver = [&](Rivals::Last aHow) {
            if (duel.IsOpened)
                EndDuel(cOfficer, cAccount, aHow);
            it = m_duels.erase(it);
        };
        const auto cNamed = m_war.FindOfficer(cOfficer);
        const auto cBodyAt = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == duel.Body; });
        const auto cPlayerAt = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.Account == cAccount; });
        const Someone* const pBody = cBodyAt == m_everybody.end() ? nullptr : &*cBodyAt;
        const Watcher* const pPlayer = cPlayerAt == m_players.end() ? nullptr : &*cPlayerAt;
        if (!cNamed || (pBody && pBody->IsDead)) // RivalFell has seen to it, or nobody did
        {
            it = m_duels.erase(it);
            continue;
        }
        if (!pPlayer) // left the game
        {
            cOver(duel.Low <= kAtHisEnd ? Rivals::Last::kBeatHim : Rivals::Last::kDrawn);
            continue;
        }
        Rivals::Record& record = m_rivals.Of(cOfficer, cAccount, cNamed->Name);
        const auto cMe = pPlayer->pPlayer->GetCharacter();
        const auto* pMe = cMe && m_world.valid(*cMe) ? m_world.try_get<CharacterComponent>(*cMe) : nullptr;
        if (pMe && pMe->IsDead())
        {
            cOver(Rivals::Last::kLostToHim);
            continue;
        }
        if (pBody)
        {
            duel.At = pBody->At;
            const auto cRests = [&] {
                const auto said = m_rivalSaid.find(cOfficer);
                return said == m_rivalSaid.end() || Now() - said->second >= kRivalBreath;
            };
            if (!duel.IsOpened && cRests())
            {
                RivalSays(duel.Body, cOfficer, *pPlayer, "fight", Rivals::Opening(record)); // by what was before this
                duel.IsOpened = true;
                if (RivalMeets(cOfficer, cAccount))
                    ++record.Met;
                ++record.Fought;
                Rivals::Feel(record, -4);
                SaveIn(5.);
            }
            const auto cWho = static_cast<entt::entity>(duel.Body);
            if (const auto* pValues = m_world.valid(cWho) ? m_world.try_get<ActorValuesComponent>(cWho) : nullptr)
            {
                const auto& values = pValues->CurrentActorValues;
                const auto cHas = values.ActorValuesList.find(24), cMost = values.ActorMaxValuesList.find(24); // health
                if (cHas != values.ActorValuesList.end() && cMost != values.ActorMaxValuesList.end() && cMost->second > 0.f && cHas->second > 0.f)
                    duel.Part = std::clamp(cHas->second / cMost->second, 0.f, 1.f), duel.Low = std::min(duel.Low, duel.Part);
            }
            if (duel.IsOpened && !duel.HasHalf && duel.Part <= 0.5f && Now() - duel.Last < kDuelOver && cRests())
            {
                duel.HasHalf = true;
                RivalSays(duel.Body, cOfficer, *pPlayer, "half", Rivals::Half(record));
            }
            // His hands are tied: that's how a commander gives up, he never does by himself
            if (duel.IsOpened && m_world.ctx().at<ShackleService>().HolderOf(cWho))
            {
                RivalSays(duel.Body, cOfficer, *pPlayer, "yields", Rivals::Case::kYields);
                cOver(Rivals::Last::kBeatHim);
                continue;
            }
        }
        if (Now() - duel.Last > kDuelOver)
        {
            const bool cIsApart = !pBody || pBody->World != pPlayer->World || Flat(duel.At, pPlayer->Here) > kRivalGone;
            if (duel.Low <= kAtHisEnd)
                cOver(cIsApart ? Rivals::Last::kBeatHim : Rivals::Last::kSparedHim); // he got away, or they stand there and let him be
            else
                cOver(pBody && cIsApart ? Rivals::Last::kFledHim : Rivals::Last::kDrawn);
            continue;
        }
        ++it;
    }
    if (m_rivalMet.size() > 500)
        std::erase_if(m_rivalMet, [&](const auto& acOne) { return Now() - acOne.second > kSameMeeting; });
    std::erase_if(m_rivalPeace, [&](const auto& acOne) { return Now() >= acOne.second; });
    if (m_rivalSaid.size() > 500)
        std::erase_if(m_rivalSaid, [&](const auto& acOne) { return Now() - acOne.second > kRivalBreath; });
}

// Before the war hears of it: after that he has no name any more
void BattleService::RivalFell(const Someone& acWho, uint32_t aKiller) noexcept
{
    const Watcher* pBy = nullptr; // whoever brought him down, or else the one who fought him last
    uint32_t officer = 0;
    double last = -1.;
    for (const auto& [key, duel] : m_duels)
    {
        if (duel.Body != acWho.Id || !duel.IsOpened)
            continue;
        const auto cPlayer = std::find_if(m_players.begin(), m_players.end(), [&, cAccount = key.second](const Watcher& acOne) { return acOne.Account == cAccount; });
        if (cPlayer == m_players.end())
            continue;
        const double cRank = PlayerWith(aKiller) == &*cPlayer && aKiller ? 1e300 : duel.Last;
        if (cRank > last)
            last = cRank, pBy = &*cPlayer, officer = key.first;
    }
    if (const auto cNamed = officer ? m_war.FindOfficer(officer) : std::nullopt; cNamed && pBy)
        RivalSays(acWho.Id, officer, *pBy, "falls", Rivals::Falling(m_rivals.Of(officer, pBy->Account, cNamed->Name)));
    for (auto it = m_duels.begin(); it != m_duels.end();)
    {
        if (it->second.Body != acWho.Id)
        {
            ++it;
            continue;
        }
        if (it->second.IsOpened) // in case he was only thought dead
            EndDuel(it->first.first, it->first.second, Rivals::Last::kBeatHim);
        it = m_duels.erase(it);
    }
}

// ---- Away from the fight ------------------------------------------------------------------------------------------------------------

// On the road, and not to attack anybody: he has an ear for whoever stops him, an enemy too
bool BattleService::HearsRival(entt::entity aBody) const noexcept
{
    if (!m_world.valid(aBody))
        return false;
    const Someone cWho = See(aBody);
    const War::Army* const pArmy = ArmyOf(cWho.Tag);
    if (!pArmy || pArmy->Is != War::State::kMarch || pArmy->Why == War::Purpose::kAttack || pArmy->Why == War::Purpose::kMeet || !CommanderOf(cWho))
        return false;
    const auto cCity = CityOf(cWho);
    const Clash* const pClash = cCity ? FindClash(*cCity) : nullptr;
    return !(pClash && pClash->Fight.IsOn()) && std::none_of(m_duels.begin(), m_duels.end(), [&](const auto& acOne) { return acOne.second.Body == cWho.Id; });
}

// "rival:<what was between them>,", for his next answer. Empty: he's no such commander
std::string BattleService::RivalTraitOf(entt::entity aBody, const Player* apPlayer) const noexcept
{
    const auto cPlayer = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == apPlayer; });
    if (cPlayer == m_players.end() || !m_world.valid(aBody))
        return {};
    const Someone cWho = See(aBody);
    const uint32_t cOfficer = RivalFor(cPlayer->Account, cWho);
    const auto cNamed = cOfficer ? m_war.FindOfficer(cOfficer) : std::nullopt;
    if (!cNamed)
        return {};
    const int cMine = m_table.SideOf(cPlayer->Account);
    const bool cIsAtWar = cMine >= 0 && m_war.GetRelation(static_cast<uint8_t>(cMine), cWho.Side) == War::Relation::kEnemy;
    return "rival:" + Rivals::Words(m_rivals.Find(cOfficer, cPlayer->Account, cNamed->Name), cIsAtWar) + ",";
}

// A player said something to him ("talk"), or he did that: "play drink" with them, "truce <gold>" in the middle of a fight
void BattleService::RivalDoes(entt::entity aBody, const Player* apPlayer, const std::string& acWhat) noexcept
{
    const bool cIsTalk = acWhat == "talk", cIsDrink = acWhat == "play drink" || acWhat.rfind("play drink ", 0) == 0, cIsTruce = acWhat.rfind("truce ", 0) == 0;
    const auto cPlayer = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == apPlayer; });
    if ((!cIsTalk && !cIsDrink && !cIsTruce) || cPlayer == m_players.end() || !m_world.valid(aBody))
        return;
    const uint32_t cOfficer = RivalFor(cPlayer->Account, See(aBody));
    const auto cNamed = cOfficer ? m_war.FindOfficer(cOfficer) : std::nullopt;
    if (!cNamed)
        return;
    const auto duel = m_duels.find({cOfficer, cPlayer->Account});
    if (cIsTruce)
    {
        EndDuel(cOfficer, cPlayer->Account, Rivals::Last::kTruce);
        if (duel != m_duels.end())
            m_duels.erase(duel);
        return;
    }
    if (duel != m_duels.end())
        return; // words in a fight make nobody a friend
    Rivals::Record& record = m_rivals.Of(cOfficer, cPlayer->Account, cNamed->Name);
    if (cIsDrink)
    {
        auto& last = m_rivalDrank.try_emplace({cOfficer, cPlayer->Account}, -1e9).first->second;
        if (Now() - last < kSameMeeting)
            return;
        last = Now();
        ++record.Drank;
        Rivals::Feel(record, 8);
    }
    else
    {
        const bool cIsAnew = RivalMeets(cOfficer, cPlayer->Account);
        if (!cIsAnew && record.Talked)
            return; // one talk, however long
        record.Met += cIsAnew ? 1 : 0;
        ++record.Talked;
        Rivals::Feel(record, 3, Rivals::kMostByTalk);
    }
    spdlog::info("Rival: {} and {}, {}, bond {}", cNamed->Name, cPlayer->Account, acWhat, record.Bond);
    SaveIn(5.);
}
