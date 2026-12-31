// Part of BattleService.cpp. What a player does for a side and against it, and what they think of him for it (31/12/2026 17:48). The
// points themselves are kept in War (GetStandings, -100 to 100). From kRepTrusts on a side's men come along with somebody who isn't one of
// theirs, from kRepHunts down they go for him wherever they see him

namespace
{
constexpr int kRepPoint = 3, kRepPlace = 5, kRepCity = 10;      // a flag, a place that falls or holds
constexpr int kRepPrisoner = 8, kRepFreedLeader = 20;
constexpr int kRepSoldier = -2, kRepCommander = -10, kRepLeader = -30; // whom he kills
constexpr int kRepTrusts = 50, kRepHunts = -75;
constexpr size_t kRepLends = 10;
} // namespace

const BattleService::Watcher* BattleService::PlayerWith(uint32_t aBody) const noexcept
{
    const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer && acOne.pPlayer->GetCharacter() == static_cast<entt::entity>(aBody); });
    return it == m_players.end() ? nullptr : &*it;
}

int BattleService::StandingWith(uint8_t aSide, const std::string& acAccount) const noexcept
{
    const auto it = m_war.GetStandings().find({aSide, acAccount});
    return it == m_war.GetStandings().end() ? 0 : it->second;
}

void BattleService::Credit(const std::string& acAccount, uint8_t aSide, int aBy, const std::string& acWhy) noexcept
{
    if (acAccount.empty() || aSide >= BattleSide::All().size() || !aBy)
        return;
    const int cWas = StandingWith(aSide, acAccount);
    m_war.AddStanding(aSide, acAccount, aBy);
    const int cNow = StandingWith(aSide, acAccount);
    spdlog::info("Standing: {} with {} {:+}, now {}, {}", acAccount, BattleSide::All()[aSide].cpKey, aBy, cNow, acWhy);
    SaveIn(1.);
    const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.Account == acAccount; });
    if (it == m_players.end() || !it->pPlayer || cNow == cWas)
        return;
    std::string name = m_war.CalledOf(aSide).Name;
    if (!name.empty())
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    std::string text = fmt::format("{}: {:+} reputation, now {}. {}", name, cNow - cWas, cNow, acWhy);
    const bool cIsOwn = m_table.SideOf(acAccount) == aSide;
    if (!cIsOwn && cWas < kRepTrusts && cNow >= kRepTrusts)
        text += fmt::format(" They trust you: up to {} of their soldiers come along when you ask them.", kRepLends);
    if (!cIsOwn && !BattleSide::All()[aSide].Decides && cWas > kRepHunts && cNow <= kRepHunts)
        text += " Their soldiers attack you on sight now.";
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.PlayerName = "World";
    chat.ChatMessage = text.c_str();
    it->pPlayer->Send(chat);
}

// Flags that have just changed hands: whoever stands there for those who raised it has helped them. Once for each flag and side in a battle
void BattleService::CreditFlags(Clash& aClash, const std::vector<Flagpole>& acRaised) noexcept
{
    const auto cSides = BattleSide::All().size();
    const auto cWere = m_war.FlagsAt(aClash.City);
    const auto cSpots = BattleMuster::FlagsAt(aClash.City, m_war.CountFlags(aClash.City));
    struct Did
    {
        std::string Account;
        uint8_t Side{};
        int By{};
    };
    std::vector<Did> did;
    for (size_t i = 0; i < acRaised.size() && i < cWere.size() && i < cSpots.size(); ++i)
    {
        const uint8_t cTo = acRaised[i].Side, cFrom = cWere[i].Side;
        if (cTo == cFrom || cTo >= cSides)
            continue;
        const Battle::Spot cAt{static_cast<float>(cSpots[i].X), static_cast<float>(cSpots[i].Y), static_cast<float>(cSpots[i].Z)};
        const float cReach = BattleMuster::ReachOf(cSpots, i);
        for (const Watcher& player : m_players)
        {
            const int cFor = SideHere(player, aClash.City);
            if (cFor < 0 || cFor == cFrom || (cFor != cTo && m_war.GetRelation(static_cast<uint8_t>(cFor), cTo) != War::Relation::kAlly))
                continue;
            if (Flat(player.At, cAt) >= cReach || std::abs(player.At.Z - cAt.Z) >= 2800.f || !aClash.Credited.insert({player.Account, i, cTo}).second)
                continue;
            did.push_back({player.Account, cTo, kRepPoint});
            if (cFor != cTo)
                did.push_back({player.Account, static_cast<uint8_t>(cFor), kRepPoint});
            if (cFrom < cSides)
                did.push_back({player.Account, cFrom, -kRepPoint});
        }
    }
    for (const Did& one : did)
        Credit(one.Account, one.Side, one.By, one.By > 0 ? "You helped them take a capture point." : "You took a capture point from them.");
}

// Who has been in that battle long enough, and for which half. Asked before the place changes hands
std::vector<BattleService::Stood> BattleService::WhoStood(const Clash& acClash) const noexcept
{
    std::vector<Stood> stood;
    const uint8_t cAttacks = static_cast<uint8_t>(acClash.Fight.GetRules().Attacks), cOwns = static_cast<uint8_t>(acClash.Fight.GetRules().Owns);
    const auto cSides = BattleSide::All().size();
    for (const Watcher& player : m_players)
    {
        const auto it = acClash.Present.find(player.Id);
        const int cFor = SideHere(player, acClash.City);
        if (it == acClash.Present.end() || it->second < kWasThere || cFor < 0 || cAttacks >= cSides || cOwns >= cSides || cAttacks == cOwns)
            continue;
        const auto cFights = [&](uint8_t aFor, uint8_t aAgainst) { return cFor == aFor || (cFor != aAgainst && m_war.GetRelation(static_cast<uint8_t>(cFor), aFor) == War::Relation::kAlly); };
        const bool cStorms = cFights(cAttacks, cOwns), cHolds = cFights(cOwns, cAttacks);
        if (cStorms != cHolds)
            stood.push_back({player.Account, static_cast<uint8_t>(cFor), cAttacks, cOwns, cStorms});
    }
    return stood;
}

void BattleService::CreditPlace(size_t aPlace, const std::vector<Stood>& acStood, bool aHasFallen) noexcept
{
    const int cWorth = War::SizeOf(aPlace) == War::Size::kCity ? kRepCity : kRepPlace;
    const std::string cName = War::NameOf(aPlace);
    for (const Stood& one : acStood)
    {
        if (one.IsAttacker != aHasFallen)
            continue;
        const uint8_t cFor = aHasFallen ? one.Attacks : one.Owns;
        const std::string cWhy = aHasFallen ? "You helped them take " + cName + "." : "You helped them hold " + cName + ".";
        Credit(one.Account, cFor, cWorth, cWhy);
        if (one.Side != cFor)
            Credit(one.Account, one.Side, cWorth, cWhy);
        if (aHasFallen)
            Credit(one.Account, one.Owns, -cWorth, "You helped to take " + cName + " from them.");
    }
}

// A soldier who was killed by a player. In a battle nobody counts the common men
void BattleService::CreditKill(const Someone& acWho, uint32_t aKiller) noexcept
{
    const Watcher* const pPlayer = aKiller ? PlayerWith(aKiller) : nullptr;
    if (!pPlayer || acWho.IsConjured || acWho.IsOfPlatoon || acWho.IsLed || acWho.Side >= BattleSide::All().size())
        return;
    const auto cCity = CityOf(acWho);
    const Clash* const pClash = cCity ? FindClash(*cCity) : nullptr;
    if (acWho.Kind == BattleSide::kLord)
    {
        const War::Army* const pArmy = IsMarcher(acWho.Tag) && !IsPatrol(acWho.Tag) ? m_war.Find(ArmyIdOf(acWho.Tag)) : nullptr;
        const bool cIsLeader = HeadOf(acWho.Id).has_value() || (pArmy && m_war.IsLed(*pArmy));
        Credit(pPlayer->Account, acWho.Side, cIsLeader ? kRepLeader : kRepCommander, cIsLeader ? "You killed their leader." : "You killed one of their lords.");
    }
    else if (BattleSide::IsCaptain(acWho.Kind))
        Credit(pPlayer->Account, acWho.Side, kRepCommander, "You killed one of their commanders.");
    else if (!pClash || !pClash->Fight.IsOn())
        Credit(pPlayer->Account, acWho.Side, kRepSoldier, "You killed one of their soldiers.");
}

// apPlayer: whoever cut the rope or led them out, nobody when it was no player
void BattleService::CreditFree(const Watcher* apPlayer, uint8_t aSide, bool aIsLeader) noexcept
{
    if (apPlayer)
        Credit(apPlayer->Account, aSide, aIsLeader ? kRepFreedLeader : kRepPrisoner, aIsLeader ? "You freed their leader." : "You freed one of their people.");
}

// Men of another side who are with that player, those who come after him too
size_t BattleService::CountLent(const std::string& acAccount, int aOwn) const noexcept
{
    const auto cIsLent = [&](const auto& acMan) { return acMan.Account == acAccount && acMan.Side != aOwn; };
    return static_cast<size_t>(std::count_if(m_platoon.begin(), m_platoon.end(), [&](const auto& acOne) { return !acOne.second.IsBack && cIsLent(acOne.second); }) + std::count_if(m_trailers.begin(), m_trailers.end(), cIsLent));
}

bool BattleService::Lends(const std::string& acAccount, uint8_t aSide, uint8_t aOwn, size_t aMore) const noexcept
{
    return StandingWith(aSide, acAccount) >= kRepTrusts && m_war.GetRelation(aSide, aOwn) != War::Relation::kEnemy && CountLent(acAccount, aOwn) + aMore < kRepLends;
}

// Once a second: who is hunted for what they did. The Dragonborn decides himself what he does about somebody
void BattleService::WatchStandings() noexcept
{
    for (const Watcher& player : m_players)
    {
        if (player.Account.empty())
            continue;
        const int cOwn = m_table.SideOf(player.Account);
        if (cOwn >= 0 && !m_war.GetStandings().count({static_cast<uint8_t>(cOwn), player.Account})) // sworn before anybody counted
            m_war.SetStanding(static_cast<uint8_t>(cOwn), player.Account, 80);
        const auto cBody = player.pPlayer ? player.pPlayer->GetCharacter() : std::nullopt;
        const auto* pCharacter = cBody && m_world.valid(*cBody) ? m_world.try_get<CharacterComponent>(*cBody) : nullptr;
        if (!pCharacter || pCharacter->IsDead())
            continue;
        for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
        {
            if (side == cOwn || BattleSide::All()[side].Decides || StandingWith(side, player.Account) > kRepHunts)
                continue;
            double& until = m_threats[std::make_pair(static_cast<uint32_t>(*cBody), side)];
            if (until <= Now())
                spdlog::info("Standing: {} go for {} on sight", BattleSide::All()[side].cpKey, player.Name);
            until = std::max(until, Now() + 3.);
        }
    }
}
