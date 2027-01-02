// Part of BattleService.cpp. Outposts where somebody is around to see them (31/12/2026 11:30): who builds, who is up there and who comes
// running when many of an enemy cross the border. WarOutposts.cpp has the rules, and everything where nobody looks
#include <Messages/NotifyOutposts.h>

namespace
{
constexpr float kOutpostShown = 16000.f; // the games of the players this close place the wood
constexpr float kOutpostHere = 5500.f;   // whoever is that close has the men there in their game: what they do counts
constexpr float kOutpostWork = 700.f;    // so close they're at it
constexpr float kOutpostServes = 1800.f; // and so far off one is still sent for
constexpr float kDeckAt = 318.f;         // over the ground under it
constexpr float kPlayerBuilds = 2600.f;  // a player's men build as long as he's that close
constexpr double kWatchTurn = 900.;      // seconds, then somebody else goes up
constexpr double kToldOutposts = 12.;    // the same once more after so long
constexpr float kRunsUp = 3500.f;        // a villager this close to a player of his side comes running
constexpr float kOutpostHack = 340.f;     // from its middle, so close they strike it
constexpr double kRazes = 45.;           // seconds after a player's last blow his men still help to tear it down
constexpr double kMendsLater = 15.;      // and nobody may have struck it for so long, then its own repair it
constexpr float kOutpostRing = 600.f;    // whoever stands in it counts when it's conquered, up there or below (NotifyBattle's rings are as large)
constexpr float kRingHigh = 1200.f;

bool IsArcher(uint8_t aKind) noexcept
{
    return aKind < 0x10 && ((aKind & ~BattleSide::kBetter) == BattleSide::kBow || aKind == BattleSide::kEliteBow);
}

bool IsUpThere(const War::Outpost& acPost, const Battle::Spot& acAt) noexcept
{
    const float cTurn = static_cast<float>(acPost.Turn) * 0.01745329f, cX = static_cast<float>(acAt.X) - acPost.X, cY = static_cast<float>(acAt.Y) - acPost.Y, cHigh = static_cast<float>(acAt.Z) - acPost.Z;
    const float cRight = cX * std::cos(cTurn) - cY * std::sin(cTurn), cAhead = cX * std::sin(cTurn) + cY * std::cos(cTurn);
    return std::abs(cRight) < 115.f && std::abs(cAhead) < 160.f && cHigh > kDeckAt - 45.f && cHigh < kDeckAt + 130.f;
}
} // namespace

// Those who can build there or go up: the men who were sent for it, or a player's
std::vector<const BattleService::Someone*> BattleService::MenOfOutpost(const War::Outpost& acPost, bool aIsWatch) const noexcept
{
    std::vector<const Someone*> men;
    const auto cBy = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return !acPost.By.empty() && acOne.Account == acPost.By; });
    const bool cIsHeThere = cBy != m_players.end() && std::hypot(cBy->Here.X - acPost.X, cBy->Here.Y - acPost.Y) < kPlayerBuilds;
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || someone.IsDead || someone.IsConjured || someone.IsLetGo || someone.IsLed || someone.Side != acPost.Side || !someone.World || std::hypot(someone.At.X - acPost.X, someone.At.Y - acPost.Y) > kOutpostServes)
            continue;
        if (someone.IsOfPlatoon)
        {
            const auto it = m_platoon.find(someone.Id);
            if (it == m_platoon.end())
                continue;
            // Whoever was told to stay there keeps watch, the others only lend a hand
            const bool cStays = it->second.Step && (it->second.Step->What == SquadStep::kHold || it->second.Step->What == SquadStep::kDefend || it->second.Step->What == SquadStep::kTake);
            if (aIsWatch ? cStays : cStays || (cIsHeThere && it->second.Account == acPost.By && !it->second.Step))
                men.push_back(&someone);
            continue;
        }
        if (const War::Army* const pArmy = aIsWatch || IsPatrol(someone.Tag) ? nullptr : ArmyOf(someone.Tag); pArmy && pArmy->IsWorking && !pArmy->Works.empty() && pArmy->Works.front().Tower == acPost.Place)
        {
            men.push_back(&someone);
            continue;
        }
        const Patrols::Patrol* const pPatrol = acPost.Squad && IsPatrol(someone.Tag) ? m_patrols.Find(ArmyIdOf(someone.Tag)) : nullptr;
        if (pPatrol && pPatrol->Squad == acPost.Squad)
            men.push_back(&someone);
    }
    std::sort(men.begin(), men.end(), [&](const Someone* apOne, const Someone* apOther) {
        const double cOne = std::hypot(apOne->At.X - acPost.X, apOne->At.Y - acPost.Y), cOther = std::hypot(apOther->At.X - acPost.X, apOther->At.Y - acPost.Y);
        return cOne != cOther ? cOne < cOther : apOne->Id < apOther->Id;
    });
    return men;
}

void BattleService::WatchOutposts() noexcept
{
    const auto& posts = m_war.GetOutposts();
    std::erase_if(m_crews, [&](const auto& acOne) { return !m_war.OutpostOf(acOne.first); });
    struct Sight
    {
        uint32_t Id{}, Hands{}, Hacks{};
        uint8_t HacksFor{};
        std::optional<uint8_t> Inside;
        std::vector<Flagpole::Crowd> Around;
    };
    std::vector<Sight> sights; // SeeOutpost afterwards, posts is what it changes
    const double cPassed = std::clamp(Now() - std::exchange(m_outpostsAt, Now()), 0., 2.);
    std::erase_if(m_razers, [&](const auto& acOne) { return Now() > acOne.second.second; });
    const auto cIsRazer = [&](const std::string& acAccount, uint32_t aPost) {
        const auto it = m_razers.find(acAccount);
        return it != m_razers.end() && it->second.first == aPost;
    };
    // A player who strikes it with his men, and a group that was sent to tear it down (31/12/2026 14:05)
    const auto cTearsDown = [&](const Someone& acWho, const War::Outpost& acPost) {
        if (acWho.IsPlayer)
        {
            const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer && acOne.pPlayer->GetCharacter() == static_cast<entt::entity>(acWho.Id); });
            return it != m_players.end() && cIsRazer(it->Account, acPost.Id);
        }
        if (!acWho.IsSoldier || acWho.Side == acPost.Side)
            return false;
        if (acWho.IsOfPlatoon)
        {
            const auto it = m_platoon.find(acWho.Id);
            return it != m_platoon.end() && !it->second.Step && cIsRazer(it->second.Account, acPost.Id);
        }
        const Patrols::Patrol* const pPatrol = IsPatrol(acWho.Tag) ? m_patrols.Find(ArmyIdOf(acWho.Tag)) : nullptr;
        return pPatrol && pPatrol->Squad && m_war.IsRazing(pPatrol->Squad, acPost.Id);
    };
    for (const War::Outpost& post : posts)
    {
        const bool cIsNear = std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.World && std::hypot(acOne.At.X - post.X, acOne.At.Y - post.Y) < kOutpostHere; });
        if (!cIsNear || post.Burns > 0.)
        {
            m_crews.erase(post.Id);
            continue;
        }
        Sight sight{post.Id};
        OutpostCrew& crew = m_crews[post.Id];
        std::map<uint8_t, uint32_t> around; // by side
        std::vector<const Someone*> razers;
        for (const Someone& someone : m_everybody)
        {
            const bool cIsUpThere = IsUpThere(post, someone.At), cRazes = cTearsDown(someone, post);
            if (cRazes && someone.IsSoldier && !someone.IsDead && !someone.IsConjured && !someone.IsLetGo && !someone.IsLed && someone.World && std::hypot(someone.At.X - post.X, someone.At.Y - post.Y) < kOutpostServes)
                razers.push_back(&someone);
            const bool cIsInRing = std::hypot(someone.At.X - post.X, someone.At.Y - post.Y) < kOutpostRing && std::abs(someone.At.Z - post.Z) < kRingHigh;
            if (someone.IsDead || !someone.World || (!cIsUpThere && !cIsInRing))
                continue;
            std::optional<uint8_t> side;
            if (someone.IsPlayer)
            {
                const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.pPlayer && acPlayer.pPlayer->GetCharacter() == static_cast<entt::entity>(someone.Id); });
                if (const int cSworn = it == m_players.end() ? -1 : ServedSide(it->Account) >= 0 && m_table.SideOf(it->Account) != post.Side ? ServedSide(it->Account) : m_table.SideOf(it->Account); cSworn >= 0)
                    side = static_cast<uint8_t>(cSworn);
            }
            else if (someone.IsSoldier && someone.Side < BattleSide::All().size())
                side = someone.Side;
            if (cIsInRing && side && !cRazes && !someone.IsConjured && !someone.IsLetGo && !someone.IsLed) // whoever tears it down doesn't want it
                ++around[*side];
            // Somebody without a side sees for those it belongs to. Their own come first
            if (cIsUpThere && (!sight.Inside || side.value_or(post.Side) == post.Side))
                sight.Inside = side.value_or(post.Side);
        }
        // Those who hold it with their friends, and every enemy of theirs with his. Who is at peace with them only looks on
        for (const auto& [side, count] : around)
        {
            const bool cIsOurs = side == post.Side || m_war.GetRelation(post.Side, side) == War::Relation::kAlly;
            if (!cIsOurs && m_war.GetRelation(post.Side, side) != War::Relation::kEnemy)
                continue;
            const auto cWith = std::find_if(sight.Around.begin(), sight.Around.end(), [&, cSide = side](const Flagpole::Crowd& acOne) {
                return cIsOurs ? acOne.Side == post.Side : acOne.Side != post.Side && m_war.GetRelation(acOne.Side, cSide) == War::Relation::kAlly;
            });
            if (cWith != sight.Around.end())
                cWith->Men += count;
            else
                sight.Around.push_back({cIsOurs ? post.Side : side, count});
        }
        const auto cMen = MenOfOutpost(post, false);
        crew.Hands.clear();
        crew.IsRazed = !razers.empty() && !post.IsWreck && std::none_of(sight.Around.begin(), sight.Around.end(), [&](const Flagpole::Crowd& acOne) { return acOne.Side == post.Side && acOne.Men; });
        if (crew.IsRazed)
        {
            std::sort(razers.begin(), razers.end(), [&](const Someone* apOne, const Someone* apOther) { return std::hypot(apOne->At.X - post.X, apOne->At.Y - post.Y) < std::hypot(apOther->At.X - post.X, apOther->At.Y - post.Y); });
            razers.resize(std::min<size_t>(razers.size(), NotifyOutposts::kMostHands));
            sight.HacksFor = razers.front()->Side;
            for (const Someone* const pMan : razers)
            {
                crew.Hands.push_back(pMan->Id);
                sight.Hacks += std::hypot(pMan->At.X - post.X, pMan->At.Y - post.Y) < kOutpostHack;
            }
            std::sort(crew.Hands.begin(), crew.Hands.end());
            crew.Watch = 0;
        }
        else if (!post.IsBuilt())
        {
            for (const Someone* const pMan : cMen)
            {
                if (crew.Hands.size() < NotifyOutposts::kMostHands)
                    crew.Hands.push_back(pMan->Id);
                sight.Hands += std::hypot(pMan->At.X - post.X, pMan->At.Y - post.Y) < kOutpostWork;
            }
            std::sort(crew.Hands.begin(), crew.Hands.end()); // the same places as long as they're the same men
            crew.Watch = 0;
        }
        else
        {
            const auto cGoUp = MenOfOutpost(post, true);
            const bool cIsStill = std::any_of(cGoUp.begin(), cGoUp.end(), [&](const Someone* apMan) { return apMan->Id == crew.Watch; });
            if (!cIsStill || (Now() - crew.Since > kWatchTurn && cGoUp.size() > 1))
            {
                uint32_t next = 0;
                for (const Someone* const pMan : cGoUp) // whoever can shoot, if there's one, and not the same one again
                {
                    if (pMan->Id != crew.Watch && (!next || (IsArcher(pMan->Kind) && std::none_of(cGoUp.begin(), cGoUp.end(), [&](const Someone* apOther) { return apOther->Id == next && IsArcher(apOther->Kind); }))))
                        next = pMan->Id;
                }
                if (next && next != crew.Watch)
                    spdlog::info("Outpost: {:X} keeps watch in {}", next, m_war.OutpostName(post));
                crew.Watch = next;
                crew.Since = Now();
            }
            // The others repair what somebody has done to it
            for (const Someone* const pMan : post.Health < 1. && post.Hurt > kMendsLater ? cMen : std::vector<const Someone*>{})
            {
                // Somebody who is there alone climbs down for it
                if ((pMan->Id == crew.Watch && cMen.size() > 1) || crew.Hands.size() >= 4)
                    continue;
                if (pMan->Id == crew.Watch)
                    crew.Watch = 0;
                crew.Hands.push_back(pMan->Id);
                sight.Hands += std::hypot(pMan->At.X - post.X, pMan->At.Y - post.Y) < kOutpostWork;
            }
            std::sort(crew.Hands.begin(), crew.Hands.end());
        }
        sights.push_back(std::move(sight));
    }
    for (Sight& sight : sights)
    {
        m_war.SeeOutpost(sight.Id, sight.Inside, sight.Hands, std::move(sight.Around));
        if (sight.Hacks)
            m_war.HackOutpost(sight.Id, sight.HacksFor, sight.Hacks, cPassed);
    }
    TellBreaches();
    TellYells();
    for (const Watcher& player : m_players)
        TellOutposts(player);
    std::erase_if(m_outpostsTold, [&](const auto& acOne) { return std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Id == acOne.first; }); });
}

void BattleService::TellOutposts(const Watcher& acPlayer) noexcept
{
    NotifyOutposts notify{};
    for (const War::Outpost& post : m_war.GetOutposts())
    {
        if (!acPlayer.World || acPlayer.World != IdOf(kSkyrim, kTamriel) || std::hypot(acPlayer.At.X - post.X, acPlayer.At.Y - post.Y) > kOutpostShown || notify.Posts.size() >= NotifyOutposts::kMost)
            continue;
        NotifyOutposts::Post& tells = notify.Posts.emplace_back();
        tells.Id = post.Id;
        tells.Side = post.Side;
        tells.X = static_cast<int32_t>(post.X), tells.Y = static_cast<int32_t>(post.Y), tells.Z = static_cast<int32_t>(post.Z);
        tells.Turn = static_cast<uint16_t>((post.Turn % 360 + 360) % 360);
        tells.Work = static_cast<uint8_t>(post.IsBuilt() ? 100 : std::clamp(static_cast<int>(post.Work * 100.), 0, 99));
        tells.IsUp = post.IsUp;
        tells.Burns = post.Burns > 0.;
        tells.Health = static_cast<uint8_t>(std::ceil(std::clamp(post.Health, 0.01, 1.) * 100.));
        tells.Raises = post.Point.Up > 0. ? post.Point.Raises : Flagpole::kNobody;
        tells.Up = static_cast<uint8_t>(std::clamp(post.Point.Up * 100., 0., 100.));
        for (const Flagpole::Crowd& crowd : post.Around)
        {
            uint8_t& count = crowd.Side == post.Side ? tells.Holders : tells.Takers;
            count = static_cast<uint8_t>(std::min<uint32_t>(count + crowd.Men, 255));
        }
        if (const auto it = m_crews.find(post.Id); it != m_crews.end())
        {
            tells.Watch = it->second.Watch;
            tells.IsRazed = it->second.IsRazed;
            for (const uint32_t cId : it->second.Hands)
                tells.Hands.push_back(cId);
        }
    }
    for (const auto& [to, shout] : m_shouts)
    {
        if (to == acPlayer.Id)
            notify.Shouts.push_back(shout);
    }
    for (const auto& [id, spot] : m_repairs) // see BattleRepairs.inl
    {
        if (!acPlayer.World || std::hypot(acPlayer.At.X - spot.At.X, acPlayer.At.Y - spot.At.Y) > kOutpostShown || notify.Jobs.size() >= NotifyOutposts::kMostJobs)
            continue;
        notify.Jobs.push_back({id, static_cast<int32_t>(spot.At.X), static_cast<int32_t>(spot.At.Y), static_cast<int32_t>(spot.At.Z), spot.Turn, spot.Does});
    }
    for (const auto& [id, spot] : m_smashers) // see BattleSmash.inl
    {
        if (!acPlayer.World || std::hypot(acPlayer.At.X - spot.At.X, acPlayer.At.Y - spot.At.Y) > kOutpostShown || notify.Jobs.size() >= NotifyOutposts::kMostJobs)
            continue;
        notify.Jobs.push_back({id, static_cast<int32_t>(spot.At.X), static_cast<int32_t>(spot.At.Y), static_cast<int32_t>(spot.At.Z), spot.Turn, spot.IsThrough ? NotifyOutposts::Job::kThrough : NotifyOutposts::Job::kSmash});
    }
    ToldOutposts& told = m_outpostsTold[acPlayer.Id];
    const bool cIsNew = notify.Posts != told.Posts || notify.Jobs != told.Jobs || !notify.Shouts.empty();
    if (!cIsNew && ((notify.Posts.empty() && notify.Jobs.empty()) || Now() - told.At < kToldOutposts))
        return;
    told.Posts = notify.Posts;
    told.Jobs = notify.Jobs;
    told.At = Now();
    acPlayer.pPlayer->Send(notify);
}

// Many of an enemy on somebody's land: everybody of that side hears it, from a lookout or from somebody who lives there and comes running
void BattleService::TellBreaches() noexcept
{
    m_shouts.clear();
    for (const War::Breach& breach : m_war.TakeBreaches())
    {
        spdlog::info("Outpost: {}: {}", BattleSide::All()[breach.Side].cpKey, breach.Says);
        for (const Watcher& player : m_players)
        {
            const int cSide = m_table.SideOf(player.Account);
            if (cSide < 0 || !player.pPlayer || (cSide != breach.Side && m_war.GetRelation(static_cast<uint8_t>(cSide), breach.Side) != War::Relation::kAlly))
                continue;
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = kSystemMessage;
            chat.PlayerName = breach.Outpost ? "Lookout" : "Villager";
            chat.ChatMessage = breach.Says.c_str();
            player.pPlayer->Send(chat);
            if (!player.World || !player.pPlayer->GetCharacter())
                continue;
            // The one up there calls it out, if they can hear him. Else somebody of the place comes running to them, or a soldier of theirs
            NotifyOutposts::Shout shout{};
            const War::Outpost* const pPost = breach.Outpost ? m_war.OutpostOf(breach.Outpost) : nullptr;
            const auto cCrew = pPost && std::hypot(player.Here.X - pPost->X, player.Here.Y - pPost->Y) < kRunsUp ? m_crews.find(pPost->Id) : m_crews.end();
            if (cCrew != m_crews.end())
                shout.Who = cCrew->second.Watch;
            double nearest = kRunsUp;
            for (const Someone& someone : shout.Who ? std::vector<Someone>{} : m_everybody)
            {
                const double cAway = std::hypot(someone.At.X - player.Here.X, someone.At.Y - player.Here.Y) + (someone.IsSoldier ? 1500. : 0.);
                const bool cIsOurs = someone.IsSoldier ? someone.Side == cSide && !someone.IsOfPlatoon && !someone.IsConjured && !someone.IsLed : IsVillager(someone, static_cast<uint8_t>(cSide));
                if (someone.IsDead || someone.IsPlayer || !cIsOurs || someone.World != player.World || cAway >= nearest)
                    continue;
                nearest = cAway;
                shout.Who = someone.Id;
                shout.To = static_cast<uint32_t>(entt::to_integral(*player.pPlayer->GetCharacter()));
            }
            if (!shout.Who)
                continue;
            shout.Says = breach.Says.c_str();
            // His game may be another player's
            for (const Watcher& other : m_players)
            {
                if (other.World == player.World && std::hypot(other.Here.X - player.Here.X, other.Here.Y - player.Here.Y) < 8000.)
                    m_shouts.emplace_back(other.Id, shout);
            }
        }
    }
}

// A courier brought orders: every commander of theirs yells them to his men, one after the other, and somebody answers. For whoever is
// close enough to hear it (1/1/2027 13:34). What comes after the "!" is a word of WarWords.h in the client, and where they go
void BattleService::TellYells() noexcept
{
    constexpr float kHearsYell = 4500.f;
    constexpr size_t kMostYell = 2; // of each army: no more than eight fit in a message
    for (const War::Yell& yell : m_war.TakeYells())
    {
        std::vector<const Someone*> who;
        const Someone* pMan = nullptr;
        for (const Someone& someone : m_everybody)
        {
            if (!someone.IsSoldier || someone.IsDead || someone.IsPlayer || someone.IsConjured || !IsMarcher(someone.Tag) || IsPatrol(someone.Tag) || (ArmyIdOf(someone.Tag) != yell.Army && (!yell.Was || ArmyIdOf(someone.Tag) != yell.Was)))
                continue;
            if (!BattleSide::IsCaptain(someone.Kind) && someone.Kind != BattleSide::kLord)
                pMan = pMan ? pMan : &someone;
            else if (who.size() < kMostYell)
                who.push_back(&someone);
        }
        if (who.empty() && pMan) // their commander isn't here: whoever goes first
            who.push_back(pMan);
        for (const Someone* pWho : who)
        {
            NotifyOutposts::Shout shout{};
            shout.Who = pWho->Id;
            shout.Says = ("!" + yell.Word + " " + yell.More).c_str();
            for (const Watcher& player : m_players)
            {
                if (player.pPlayer && player.World == pWho->World && Flat(player.Here, pWho->At) < kHearsYell)
                    m_shouts.emplace_back(player.Id, shout);
            }
        }
        if (!who.empty())
            spdlog::info("War: {} commanders of army {} yell: {} {}", who.size(), yell.Army, yell.Word, yell.More);
    }
}

// Somebody who lives in a place of that side, and is no soldier
bool BattleService::IsVillager(const Someone& acWho, uint8_t aSide) const noexcept
{
    if (acWho.IsSoldier || acWho.IsPlayer || acWho.Fought || !acWho.Form)
        return false;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = m_war.HolderOf(place);
        if (!BattleGround::Has(place) || !cHolder || *cHolder != aSide || std::hypot(BattleGround::Of(place).Middle.X - acWho.At.X, BattleGround::Of(place).Middle.Y - acWho.At.Y) > 9000.)
            continue;
        const auto& people = BattleGround::Of(place).People;
        if (std::any_of(people.begin(), people.end(), [&](const auto& acPerson) { return acPerson.Id == acWho.Form.BaseId && IdOf(acPerson) == acWho.Form; }))
            return true;
    }
    return false;
}

// A player has struck the wood of one
void BattleService::OnTowerHit(const Watcher& acPlayer, uint32_t aId, Gates::Hit aWith, double aDamage, float aReach) noexcept
{
    const War::Outpost* const pPost = m_war.OutpostOf(aId);
    if (!pPost || std::hypot(acPlayer.Here.X - pPost->X, acPlayer.Here.Y - pPost->Y) > aReach + 260.f)
        return;
    const std::string cName = m_war.OutpostName(*pPost);
    const bool cWasStanding = !pPost->IsWreck;
    if (m_war.StrikeOutpost(aId, acPlayer.Account, m_table.SideOf(acPlayer.Account), aWith, aDamage) <= 0.)
        return;
    m_razers[acPlayer.Account] = {aId, Now() + kRazes};
    pPost->IsWreck && cWasStanding ? spdlog::info("Outpost: {} has brought down {}", acPlayer.Name, cName) : (void)0;
}

// A player has their men put one up, where they stand
void BattleService::OnBuildOutpost(const Watcher& acPlayer) noexcept
{
    const int cSide = m_table.SideOf(acPlayer.Account);
    if (cSide < 0)
        return TellPlatoonOwner(acPlayer, "Swear in to a side first, an outpost belongs to one.");
    if (!acPlayer.World || acPlayer.World != IdOf(kSkyrim, kTamriel))
        return TellPlatoonOwner(acPlayer, "Not in here. It stands beside a road.");
    const auto cMen = std::count_if(m_platoon.begin(), m_platoon.end(), [&](const auto& acOne) { return acOne.second.Account == acPlayer.Account && !acOne.second.IsBack && std::hypot(acOne.second.At.X - acPlayer.Here.X, acOne.second.At.Y - acPlayer.Here.Y) < kPlayerBuilds; });
    if (cMen < 2)
        return TellPlatoonOwner(acPlayer, "It takes at least two of your men to put up an outpost.");
    std::string why;
    const uint32_t cId = m_war.BeginOutpost(static_cast<uint8_t>(cSide), static_cast<float>(acPlayer.Here.X), static_cast<float>(acPlayer.Here.Y), 0, acPlayer.Account, why);
    if (!cId)
        return TellPlatoonOwner(acPlayer, "No outpost here: " + why + ".");
    const War::Outpost& post = *m_war.OutpostOf(cId);
    const auto cAway = static_cast<int>(std::hypot(post.X - acPlayer.Here.X, post.Y - acPlayer.Here.Y) / 70.);
    TellPlatoonOwner(acPlayer, "Your men put up " + m_war.OutpostName(post) + (cAway > 12 ? ", on open ground " + std::to_string(cAway) + " steps from here" : "") + ". It takes about " + std::to_string(std::max<long>(1, std::lround(16. / static_cast<double>(std::min<long>(static_cast<long>(cMen), 6))))) +
                                  " minutes. Stay close, and tell somebody to hold there afterwards: he keeps watch from the top.");
    SaveIn(1.);
}
