// Part of BattleService.cpp. Leaders, and players who command: soldiers bring them down and tie them up, and a cart takes them to the prison
// of whoever has them. Their own men cut the rope when they get there first. WarLeaders.cpp has the rules, and what happens where nobody
// looks (31/12/2026 11:06)
#include <Services/ShackleService.h>
#include <Structs/LeaderWords.h>

namespace
{
constexpr float kHeadReach = 700.f;    // so close one of theirs has him, once he's down
constexpr float kHeadStands = 420.f;   // nobody ties him up beside somebody who fights for him
constexpr float kHeadFrees = 260.f, kHeadGuards = 900.f;
constexpr float kHeadCart = 7000.f;    // so far they walk to it
constexpr float kHeadPlace = 9000.f;   // a player this close to a place is there, for whoever sees them
constexpr double kHeadDown = 6.;       // seconds that somebody is down after the blow
constexpr double kHeadWaits = 900.;    // for a cart. Then they went on foot
constexpr float kPlayerWeak = 0.12f;   // of their health
constexpr double kYields = 300.;       // seconds that a leader who gave up waits to be bound, then they're up again
constexpr double kYieldsToMen = 30.;   // with no player of the enemy around, their soldiers do it
constexpr double kLedWaits = 3600.;    // a player has this long to bring them in
constexpr float kHandsIn = 900.f;      // so close to the door of the jail the guards take them over
constexpr uint32_t kHealthValue = 24;
} // namespace

// Whose leader that body is
std::optional<uint8_t> BattleService::HeadOf(uint32_t aId) const noexcept
{
    for (size_t i = 0; i < m_leadersAt.size(); ++i)
    {
        if (aId && m_leadersAt[i].Body == aId && !m_leadersAt[i].IsDead && !BattleSide::All()[i].Decides)
            return static_cast<uint8_t>(i);
    }
    return std::nullopt;
}

void BattleService::HeadYields(uint32_t aId) noexcept
{
    const auto cSide = HeadOf(aId);
    if (!cSide || m_surrendered.count(aId) || m_surrendered.size() >= 32)
        return;
    m_surrendered[aId] = Now();
    m_war.Tell(fmt::format("{} is on their knees: \"{}\"", BattleLeader::All()[*cSide].cpName, LeaderWords::Of(*cSide).Yields[aId % LeaderWords::kYields]));
}

// A player binds one who gave up: theirs, to be brought to the home city of their side
bool BattleService::TakeSurrender(uint32_t aId, Player& aPlayer) noexcept
{
    const auto cSide = HeadOf(aId);
    const auto body = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == aId; });
    if (!m_surrendered.count(aId) || !cSide || body == m_everybody.end() || body->IsDead)
        return false;
    int mine = -1;
    for (const Watcher& player : m_players)
    {
        if (player.pPlayer == &aPlayer)
            mine = m_table.SideOf(player.Account);
    }
    const auto cMe = aPlayer.GetCharacter();
    if (!cMe || mine < 0 || mine >= static_cast<int>(BattleSide::All().size()) || mine == *cSide || m_war.GetRelation(static_cast<uint8_t>(mine), *cSide) != War::Relation::kEnemy)
        return false; // as anybody else is bound
    const auto cMine = static_cast<uint8_t>(mine);
    auto& shackles = m_world.ctx().at<ShackleService>();
    const auto cWho = static_cast<entt::entity>(aId);
    const Someone cHead = *body;
    if (shackles.HolderOf(cWho) || !shackles.Bind(cWho, *cMe, cMine))
        return true;
    std::string why;
    if (!m_war.SeizeHead(*cSide, cMine, m_war.SeatOf(cMine), why))
    {
        shackles.Untie(cWho);
        m_war.Tell(fmt::format("{} can't be taken: {}", BattleLeader::All()[*cSide].cpName, why));
        return true;
    }
    HeadTied tied{};
    tied.Side = *cSide;
    tied.By = cMine;
    tied.Id = aId;
    tied.Since = Now();
    tied.IsLed = true;
    tied.Key = m_war.LeaderHeld(*cSide) ? m_war.LeaderHeld(*cSide)->Key : std::string();
    shackles.Follow(cWho, *cMe);
    uint32_t number = 0;
    if (cHead.IsSoldier)
    {
        FallsOut(cHead);
        const std::string cKey = m_war.GetCaptives().NewKey();
        number = static_cast<uint32_t>(std::strtoul(cKey.c_str() + 7, nullptr, 10));
        if (auto* pCharacter = m_world.try_get<CharacterComponent>(cWho))
            pCharacter->SpawnTag = GameId(NotifySpawnEnemies::kCaptiveTag, number);
    }
    m_headsTied[number ? number : aId | 0x80000000u] = tied;
    m_surrendered.erase(aId);
    m_headsDown.erase(aId);
    const size_t cHome = m_war.HomeCityOf(cMine);
    if (cHome < BattleRoad::kPlaces)
        m_war.Tell(fmt::format("Bring {} to the jail at {}", BattleLeader::All()[*cSide].cpName, War::NameOf(cHome)));
    SaveIn(1.);
    return true;
}

// A game says a soldier's blow would have killed them
void BattleService::HeadDown(uint32_t aId) noexcept
{
    if (m_headsDown.size() < 64 || m_headsDown.count(aId))
        m_headsDown[aId] = Now();
}

std::optional<uint8_t> BattleService::WhoHasHead(const Someone& acHead, uint8_t aSide, uint32_t& aBy) const noexcept
{
    float nearest = kHeadReach;
    std::optional<uint8_t> by;
    for (const Someone& other : m_everybody)
    {
        if (other.Id == acHead.Id || other.IsDead || other.World != acHead.World || (!other.World && other.Cell != acHead.Cell) || std::abs(other.At.Z - acHead.At.Z) > 400.f)
            continue;
        const float cAway = Flat(other.At, acHead.At);
        if (cAway >= kHeadReach || other.IsConjured)
            continue;
        std::optional<uint8_t> side;
        if (other.IsSoldier && other.Side < BattleSide::All().size())
            side = other.Side;
        else if (other.IsPlayer)
        {
            const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.pPlayer && acPlayer.pPlayer->GetCharacter() == static_cast<entt::entity>(other.Id); });
            const int cSworn = it == m_players.end() ? -1 : m_table.SideOf(it->Account);
            side = cSworn < 0 ? std::nullopt : std::optional<uint8_t>{static_cast<uint8_t>(cSworn)};
        }
        if (!side)
            continue;
        const auto cRelation = *side == aSide ? War::Relation::kAlly : m_war.GetRelation(*side, aSide);
        if (cRelation == War::Relation::kAlly && cAway < kHeadStands)
            return std::nullopt; // not beside his own
        if (cRelation == War::Relation::kEnemy && other.IsSoldier && cAway < nearest && m_war.ArrestsHeads(*side, BattleRoad::kPlaces))
            nearest = cAway, by = side, aBy = other.Id;
    }
    return by;
}

void BattleService::WatchHeads() noexcept
{
    m_war.ForgetHeads();
    std::erase_if(m_headsDown, [&](const auto& acOne) { return Now() - acOne.second > kHeadDown || Now() < acOne.second; });
    if (!ShackleService::IsOn())
        return;
    auto& shackles = m_world.ctx().at<ShackleService>();
    const auto cBodyOf = [&](uint32_t aId) { return std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == aId; }); };

    // ---- Players who command: who sees them where, and who has them
    for (const Watcher& player : m_players)
    {
        const auto cSide = m_war.SoughtAs(player.Account);
        if (!cSide || !player.pPlayer || !player.pPlayer->GetCharacter())
            continue;
        const auto cId = static_cast<uint32_t>(*player.pPlayer->GetCharacter());
        const auto body = cBodyOf(cId);
        if (body == m_everybody.end())
            continue;
        size_t place = BattleRoad::kPlaces;
        float nearest = kHeadPlace;
        for (size_t i = 0; i < BattleRoad::kPlaces && player.At.X < 1e8f; ++i)
        {
            const BattleMuster* const pPlace = BattleMuster::At(i);
            const float cAway = pPlace ? std::hypot(player.At.X - static_cast<float>(pPlace->Middle.X), player.At.Y - static_cast<float>(pPlace->Middle.Y)) : 1e9f;
            if (cAway < nearest)
                nearest = cAway, place = i;
        }
        for (const Someone& other : m_everybody)
        {
            if (place < BattleRoad::kPlaces && other.IsSoldier && !other.IsDead && other.Side < BattleSide::All().size() && other.Side != *cSide && other.World == body->World && Flat(other.At, body->At) < Leaders::kSees)
                m_war.SeeHead(other.Side, player.Account, place);
        }
        if (shackles.HolderOf(static_cast<entt::entity>(cId)))
            continue;
        const auto* pValues = m_world.try_get<ActorValuesComponent>(static_cast<entt::entity>(cId));
        const auto cValue = [&](const auto& acList) { const auto cAt = acList.find(kHealthValue); return cAt == acList.end() ? 0.f : cAt->second; };
        const float cMost = pValues ? cValue(pValues->CurrentActorValues.ActorMaxValuesList) : 0.f;
        const bool cIsWeak = cMost > 0.f && cValue(pValues->CurrentActorValues.ActorValuesList) < cMost * kPlayerWeak;
        if (!cIsWeak || !m_headsDown.count(cId))
            continue;
        uint32_t by = 0;
        const auto cBy = WhoHasHead(*body, *cSide, by);
        if (!cBy)
            continue;
        const char* const cpWhyNot = shackles.Arrest(static_cast<entt::entity>(cId), static_cast<entt::entity>(by), *cBy, false);
        spdlog::info("War: {} commands for {} and is brought down by {}: {}", player.Name, BattleSide::All()[*cSide].cpName, BattleSide::All()[*cBy].cpName, cpWhyNot ? cpWhyNot : "arrested");
        if (!cpWhyNot)
            m_war.Tell(fmt::format("{} is taken by {}, who bring them to their prison", player.Name, BattleSide::All()[*cBy].cpName));
        m_headsDown.erase(cId);
    }

    // ---- Leaders who gave up: a player of the enemy binds them. With none around, their soldiers do
    for (auto it = m_surrendered.begin(); it != m_surrendered.end();)
    {
        const auto body = cBodyOf(it->first);
        const auto cSide = HeadOf(it->first);
        if (!cSide || body == m_everybody.end() || body->IsDead || shackles.HolderOf(static_cast<entt::entity>(it->first)) || Now() - it->second > kYields)
        {
            it = m_surrendered.erase(it);
            continue;
        }
        const bool cPlayerNear = std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) {
            const int cSworn = m_table.SideOf(acPlayer.Account);
            return cSworn >= 0 && acPlayer.World == body->World && Flat(acPlayer.Here, body->At) < 4000.f && m_war.GetRelation(static_cast<uint8_t>(cSworn), *cSide) == War::Relation::kEnemy;
        });
        if (!cPlayerNear && Now() - it->second > kYieldsToMen)
            m_headsDown[it->first] = Now();
        ++it;
    }

    // ---- Leaders who are down
    std::vector<uint32_t> down;
    for (const auto& [id, when] : m_headsDown)
        down.push_back(id);
    for (const uint32_t cId : down)
    {
        const auto cSide = HeadOf(cId);
        const auto body = cBodyOf(cId);
        const auto cWho = static_cast<entt::entity>(cId);
        if (!cSide || body == m_everybody.end() || body->IsDead || shackles.HolderOf(cWho))
            continue;
        uint32_t by = 0;
        const auto cBy = WhoHasHead(*body, *cSide, by);
        if (!cBy || !shackles.Bind(cWho, entt::null, *cBy))
            continue;
        size_t place = BattleRoad::kPlaces;
        if (const auto cCity = CityOf(*body); cCity && !IsMarcher(body->Tag))
            place = *cCity;
        std::string why;
        const Someone cHead = *body;
        if (!m_war.SeizeHead(*cSide, *cBy, place < BattleRoad::kPlaces ? place : m_war.SeatOf(*cBy), why))
        {
            shackles.Untie(cWho);
            m_headsDown.erase(cId);
            spdlog::info("War: the leader of {} is down, {} can't take him: {}", BattleSide::All()[*cSide].cpName, BattleSide::All()[*cBy].cpName, why);
            continue;
        }
        HeadTied tied{};
        tied.Side = *cSide;
        tied.By = *cBy;
        tied.Id = cId;
        tied.Since = Now();
        tied.Key = m_war.LeaderHeld(*cSide) ? m_war.LeaderHeld(*cSide)->Key : std::string();
        shackles.Kneel(cWho);
        uint32_t number = 0;
        if (cHead.IsSoldier) // the body he has with his men: nobody's soldier any more
        {
            FallsOut(cHead);
            const std::string cKey = m_war.GetCaptives().NewKey();
            number = static_cast<uint32_t>(std::strtoul(cKey.c_str() + 7, nullptr, 10));
            if (auto* pCharacter = m_world.try_get<CharacterComponent>(cWho))
                pCharacter->SpawnTag = GameId(NotifySpawnEnemies::kCaptiveTag, number);
        }
        const bool cCart = cHead.World == IdOf(kSkyrim, kTamriel) && CallCarriage(*cBy, cHead.At.X, cHead.At.Y);
        m_headsTied[number ? number : cId | 0x80000000u] = tied;
        m_headsDown.erase(cId);
        spdlog::info("War: {:X}, the leader of {}, has his hands bound by {}, {}", cId, BattleSide::All()[*cSide].cpName, BattleSide::All()[*cBy].cpName, cCart ? "a cart comes for him" : "no cart can get there");
        SaveIn(1.);
    }

    // ---- Those with bound hands, until they're where they are brought to
    std::erase_if(m_headsTied, [&](auto& acEntry) {
        auto& [number, tied] = acEntry;
        const auto cWho = static_cast<entt::entity>(tied.Id);
        const auto body = cBodyOf(tied.Id);
        const auto cHeld = m_war.LeaderHeld(tied.Side);
        const bool cIsOurs = cHeld && cHeld->Key == tied.Key;
        if (!m_world.valid(cWho) || body == m_everybody.end())
            return true; // nobody looks any more, he gets there without a body
        if (body->IsDead)
        {
            if (cIsOurs)
                m_war.GetCaptives().Forget(tied.Key, Captives::Reason::kDied);
            return true;
        }
        if (!cIsOurs || Now() - tied.Since > (tied.IsLed ? kLedWaits : kHeadWaits))
        {
            shackles.Untie(cWho);
            if (body->Tag.ModId == NotifySpawnEnemies::kCaptiveTag && !IsWatched(*body, 1500.f))
                TakeAway(tied.Id);
            return true;
        }
        if (!shackles.HolderOf(cWho))
        {
            spdlog::info("War: {:X}, the leader of {}, is free, somebody cut the rope", tied.Id, BattleSide::All()[tied.Side].cpName);
            CreditFree(PlayerWith(shackles.TakeCutBy(tied.Id)), tied.Side, true);
            m_war.GetCaptives().Forget(tied.Key, Captives::Reason::kFreed);
            SaveIn(1.);
            return true;
        }
        // Brought to the jail door of the home city, by whoever: the guards there take them
        if (tied.IsLed && body->World == IdOf(kSkyrim, kTamriel))
        {
            const size_t cHome = m_war.HomeCityOf(tied.By);
            if (cHome < CaptiveGround::All().size())
            {
                const glm::vec3 cAt(body->At.X, body->At.Y, body->At.Z);
                const glm::vec3 cDoor = ShackleService::DoorOf(cHome, cAt);
                if (std::hypot(cDoor.x - cAt.x, cDoor.y - cAt.y) < kHandsIn && std::abs(cDoor.z - cAt.z) < 600.f)
                {
                    if (!m_war.MoveHeld(tied.Side, cHome))
                        return false;
                    m_war.Tell(fmt::format("{} is in the jail at {}", BattleLeader::All()[tied.Side].cpName, War::NameOf(cHome)));
                    shackles.Untie(cWho);
                    if (!(number & 0x80000000u))
                        TakeAway(tied.Id);
                    SaveIn(1.);
                    return true;
                }
            }
        }
        bool hasFriend = false, hasGuard = false;
        for (const Watcher& player : m_players) // a player of those who hold them guards them too
        {
            const int cSworn = m_table.SideOf(player.Account);
            hasGuard = hasGuard || (cSworn == tied.By && player.World == body->World && Flat(player.Here, body->At) < kHeadGuards);
        }
        for (const Someone& other : m_everybody)
        {
            if (!other.IsSoldier || other.IsDead || other.IsConjured || other.Side >= BattleSide::All().size() || other.World != body->World)
                continue;
            const float cAway = Flat(other.At, body->At);
            hasFriend = hasFriend || (cAway < kHeadFrees && (other.Side == tied.Side || m_war.GetRelation(other.Side, tied.Side) == War::Relation::kAlly));
            hasGuard = hasGuard || (cAway < kHeadGuards && (other.Side == tied.By || m_war.GetRelation(other.Side, tied.By) == War::Relation::kAlly));
        }
        tied.Near = hasFriend && !hasGuard ? tied.Near + 1 : 0;
        if (tied.Near >= 2)
        {
            shackles.Untie(cWho); // the next look finds him free
            return false;
        }
        for (const auto& [id, trip] : shackles.GetTrips())
        {
            if (!tied.IsLed && trip.Side == tied.By && trip.Is.Now == CartCall::Stage::kWaits && shackles.PutIn(cWho, id, kHeadCart)) // one a player leads stays with them
                break;
        }
        return false;
    });
}

// A cart is home with him in it. The jail has him already, this was only the body he had on the road
bool BattleService::HeadDelivered(uint32_t aId) noexcept
{
    const auto it = std::find_if(m_headsTied.begin(), m_headsTied.end(), [&](const auto& acOne) { return acOne.second.Id == aId; });
    if (it == m_headsTied.end())
        return false;
    spdlog::info("War: {:X}, the leader of {}, is in the prison of {}", aId, BattleSide::All()[it->second.Side].cpName, BattleSide::All()[it->second.By].cpName);
    m_world.ctx().at<ShackleService>().Untie(static_cast<entt::entity>(aId));
    const bool cIsSpawned = !(it->first & 0x80000000u);
    m_headsTied.erase(it);
    if (cIsSpawned)
        TakeAway(aId);
    return true;
}

// Whom the games let their soldiers go for: leaders where somebody was sent for him, or came by him. And players who command
void BattleService::TellHeads(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept
{
    for (size_t i = 0; i < m_leadersAt.size() && aNotify.Hunts.size() < 60; ++i)
    {
        const auto cSide = static_cast<uint8_t>(i);
        if (!m_war.FleeingFrom(cSide) || !HeadOf(m_leadersAt[i].Body))
            continue;
        const auto body = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == m_leadersAt[i].Body; });
        if (body != m_everybody.end() && body->World == acPlayer.World && Flat(body->At, acPlayer.Here) < kAround)
            aNotify.Hunts.push_back({body->Id, static_cast<uint8_t>(cSide | NotifyBattle::Hunted::kFlees)});
    }
    for (size_t i = 0; i < m_leadersAt.size(); ++i)
    {
        const auto cSide = static_cast<uint8_t>(i);
        const auto body = m_leadersAt[i].Body && HeadOf(m_leadersAt[i].Body) ? std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == m_leadersAt[i].Body; }) : m_everybody.end();
        if (body == m_everybody.end() || body->World != acPlayer.World || Flat(body->At, acPlayer.Here) >= kAround || m_world.ctx().at<ShackleService>().HolderOf(static_cast<entt::entity>(body->Id)))
            continue;
        const auto cCity = CityOf(*body);
        for (uint8_t side = 0; side < BattleSide::All().size() && aNotify.Hunts.size() < 60; ++side)
        {
            if (side != cSide && m_war.GetRelation(side, cSide) == War::Relation::kEnemy && (m_war.FleeingFrom(cSide) == side || m_war.SeeksHead(side, cCity ? *cCity : BattleRoad::kPlaces)))
                aNotify.Hunts.push_back({body->Id, side});
        }
    }
    if (const auto cSought = m_war.SoughtAs(acPlayer.Account); cSought && acPlayer.pPlayer && acPlayer.pPlayer->GetCharacter())
        aNotify.Hunts.push_back({static_cast<uint32_t>(*acPlayer.pPlayer->GetCharacter()), static_cast<uint8_t>(*cSought | NotifyBattle::Hunted::kCommands)});
}
