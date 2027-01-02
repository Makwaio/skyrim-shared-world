// Auto patrol (31/12/2026 14:26): a side that doesn't want to draw every patrol by hand leaves it to its officers. Whoever sits in the
// barracks without an order goes out without a commander and fills every post there is, for every leader as long as no player switches it off (14:32): the roads into their land, a round about each of
// their places, the towers. Whoever is lost or called away is replaced. Members of War, like Strategy.cpp
#include <Services/War.h>

#include <Structs/BattleRoad.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
constexpr double kLooks = 6.;                  // seconds between two looks
constexpr size_t kAtOnce = 3;                  // groups that leave at each of them
constexpr double kAgain = 1., kNoWay = 6.;     // hours until somebody is sent to the same post once more, and when nobody could get there
constexpr double kLeast = 5., kMostAtRoad = 10., kMostOnRound = 10.; // men in a group
constexpr double kPart = 0.5;                  // of all who can leave their places, on their posts together
constexpr double kFarHome = 160000.;           // the longest way from their barracks to a post
constexpr float kOneSpot = 2500.f;             // two roads that are watched from the same place
constexpr uint32_t kHolesMost = 4;             // posts a barracks fills before anybody goes to its gather point
constexpr size_t kBow = 3;                     // of War::Kinds

double Way(size_t aFrom, size_t aTo) noexcept
{
    const BattleRoad* pRoad = aFrom == aTo ? nullptr : BattleRoad::Of(aFrom, aTo);
    return aFrom == aTo ? 0. : pRoad ? pRoad->GetLength() : 1e18;
}

// So many men of the first six kinds: healers and the dear ones stay with the army
War::Kinds Whole(const WarMix::Men& acEach, uint32_t aMen) noexcept
{
    War::Kinds kinds{};
    uint32_t sum = 0;
    for (size_t i = 0; i < 6; ++i)
        sum += kinds[i] = static_cast<uint16_t>(std::max(0., std::floor(acEach[i])));
    for (; sum < aMen; ++sum)
    {
        size_t most = 0;
        for (size_t i = 1; i < 6; ++i)
        {
            if (acEach[i] - kinds[i] > acEach[most] - kinds[most])
                most = i;
        }
        ++kinds[most];
    }
    return kinds;
}
} // namespace

std::vector<War::AutoPost> War::AutoPostsOf(uint8_t aSide) const noexcept
{
    std::vector<AutoPost> posts;
    const auto cIsOurs = [&](size_t aPlace) { return aPlace < BattleRoad::kPlaces && HolderOf(aPlace) == aSide; };
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cMiddle = cIsOurs(place) && !IsHeld(place) && !IsStormed(place) ? MiddleOf(place) : std::nullopt;
        if (!cMiddle)
            continue;
        for (const CheckSpot& spot : CheckSpotsOf(place))
        {
            // Between two places of theirs nobody has to be stopped
            if (cIsOurs(spot.Past) || std::any_of(posts.begin(), posts.end(), [&](const AutoPost& acOne) { return acOne.Order.Does == Duty::kCheckpoint && std::hypot(acOne.Order.X - spot.X, acOne.Order.Y - spot.Y) < kOneSpot; }))
                continue;
            AutoPost post{};
            post.Order.Does = Duty::kCheckpoint;
            post.Order.Place = static_cast<uint8_t>(place), post.Order.Past = spot.Past;
            post.Order.X = spot.X, post.Order.Y = spot.Y;
            const auto cPast = HolderOf(spot.Past);
            const Relation cIs = cPast ? GetRelation(aSide, *cPast) : Relation::kNeutral;
            // Where an enemy is closest first, a road to a friend last
            post.Worth = (cIs == Relation::kEnemy ? 4. : cIs == Relation::kAlly ? 0.5 : 1.5) + 20000. / std::max(Way(spot.Past, place), 20000.) + (place < m_cities.size() ? 0.5 : 0.);
            for (const auto& [_, squad] : m_squads)
            {
                const SquadOrder& order = squad.Squad::Order;
                post.IsFilled |= squad.Side == aSide && squad.Count && order.Does == Duty::kCheckpoint && ((order.Place == place && order.Past == spot.Past) || std::hypot(order.X - spot.X, order.Y - spot.Y) < kOneSpot);
            }
            posts.push_back(post);
        }
        AutoPost round{};
        round.Order.Does = Duty::kPatrol;
        round.Order.Place = static_cast<uint8_t>(place), round.Order.Past = static_cast<uint8_t>(BattleRoad::kPlaces);
        round.Worth = 3. + (place < m_cities.size() ? 0.5 : 0.);
        for (const auto& [_, squad] : m_squads)
            round.IsFilled |= squad.Side == aSide && squad.Count && squad.Squad::Order.Does == Duty::kPatrol && squad.Squad::Order.Place == place;
        posts.push_back(round);
    }
    for (const Outpost& tower : m_outposts)
    {
        if (tower.Side != aSide || tower.Burns > 0. || !tower.IsBuilt())
            continue;
        AutoPost post{};
        post.Order.Does = Duty::kWait;
        post.Order.Past = static_cast<uint8_t>(BattleRoad::kPlaces);
        post.Order.X = tower.X, post.Order.Y = tower.Y;
        post.Order.Builds = true;
        post.Worth = 5.;
        post.Tower = tower.Id;
        post.IsFilled = tower.Men || tower.Watched > 0.;
        for (const auto& [id, squad] : m_squads)
        {
            const SquadOrder& order = squad.Squad::Order;
            post.IsFilled |= squad.Side == aSide && squad.Count && order.Builds && (tower.Squad == id || std::hypot(order.X - tower.X, order.Y - tower.Y) < kOneSpot);
        }
        posts.push_back(post);
    }
    std::stable_sort(posts.begin(), posts.end(), [](const AutoPost& acOne, const AutoPost& acOther) { return acOne.Worth > acOther.Worth; });
    return posts;
}

void War::SetAuto(uint8_t aSide, bool aIsOn, const std::string& acPlayer) noexcept
{
    if (aSide >= BattleSide::All().size())
        return;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    if (aIsOn)
    {
        m_autoOff.erase(aSide);
        m_autos.erase(aSide); // they look around right away
        return;
    }
    m_autoOff.insert(aSide);
    std::string why;
    for (const auto& [id, squad] : m_squads)
    {
        if (squad.Side == aSide && squad.Squad::Order.IsAuto)
            EndSquad(id, {}, why);
    }
}

War::AutoState War::AutoOf(uint8_t aSide) const noexcept
{
    AutoState state{};
    const auto it = m_autos.find(aSide);
    state.IsOn = IsAutoOn(aSide);
    for (const auto& [_, squad] : m_squads)
    {
        if (squad.Side == aSide && squad.Squad::Order.IsAuto)
            state.Men += squad.Count, ++state.Groups;
    }
    if (it != m_autos.end())
        state.Posts = it->second.Posts, state.Filled = it->second.Filled;
    return state;
}

void War::FillPosts(double aSeconds) noexcept
{
    if (!m_rules.Posts.IsOn)
        return;
    m_fillsPosts = true; // WhoCanGo
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        const uint8_t cSide = side;
        const auto [it, isNew] = m_autos.try_emplace(cSide);
        Auto& state = it->second;
        state.In = isNew ? 0.3 * cSide : state.In - aSeconds; // not all of them in the same second
        if (state.In > 0. || IsBeaten(cSide))
            continue;
        state.In = kLooks;
        const std::vector<AutoPost> cPosts = AutoPostsOf(cSide);
        state.Posts = static_cast<uint32_t>(cPosts.size());
        state.Filled = static_cast<uint32_t>(std::count_if(cPosts.begin(), cPosts.end(), [](const AutoPost& acOne) { return acOne.IsFilled; }));
        if (!IsAutoOn(cSide))
            continue;
        size_t out = 0;
        double all = 0., away = 0.;
        for (const auto& [_, squad] : m_squads)
        {
            if (squad.Side == cSide && squad.Squad::Order.IsAuto)
                ++out, away += squad.Count;
        }
        std::map<size_t, double> can;
        double fresh = 0.; // who would go to a gather point otherwise
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (HolderOf(place) != cSide || IsHeld(place) || IsStormed(place) || IsRung(place) || IsThreatened(place) || IsCalledTo(cSide, place))
                continue;
            // Whoever is trained for a place that is attacked goes there, not to a post
            const double cNew = NewAt(place), cAway = IsWantedAway(place) ? cNew : 0.;
            if (const double cMen = WhoCanGo(cSide, place) - cAway; cMen >= 1.)
                can[place] = cMen, all += cMen, fresh += std::min(cMen, cNew - cAway);
        }
        // Some have to be left for an attack and for the walls. Many posts and few men: small groups. Enough men: bigger ones
        double may = std::max((all - fresh + away) * kPart - away, 0.) + fresh;
        state.Holes.clear();
        if (out < kMostAuto)
        {
            for (const AutoPost& post : cPosts)
            {
                const auto cKey = std::tuple{static_cast<int>(post.Order.Does), post.Tower ? static_cast<int>(post.Tower) : static_cast<int>(post.Order.Place), static_cast<int>(post.Order.Past)};
                if (const auto cLast = state.Sent.find(cKey); post.IsFilled || (cLast != state.Sent.end() && m_hours < cLast->second))
                    continue;
                const auto cPosted = BattleMuster::All();
                size_t next = BattleRoad::kPlaces;
                double least = kFarHome;
                for (const auto& barracks : cPosted)
                {
                    const auto cMiddle = post.Tower ? MiddleOf(barracks.Hold) : std::nullopt;
                    const double cAway = HolderOf(barracks.Hold) != cSide ? 1e18 : !post.Tower ? Way(barracks.Hold, post.Order.Place) : cMiddle ? std::hypot(cMiddle->X - post.Order.X, cMiddle->Y - post.Order.Y) : 1e18;
                    if (cAway < least)
                        least = cAway, next = barracks.Hold;
                }
                if (next < BattleRoad::kPlaces && state.Holes[next] < kHolesMost)
                    ++state.Holes[next];
            }
        }
        const double cShare = may / std::max<uint32_t>(state.Posts - state.Filled, 1);
        size_t sent = 0;
        for (const AutoPost& post : cPosts)
        {
            if (sent >= kAtOnce || out >= kMostAuto || may < 1.)
                break;
            const auto cKey = std::tuple{static_cast<int>(post.Order.Does), post.Tower ? static_cast<int>(post.Tower) : static_cast<int>(post.Order.Place), static_cast<int>(post.Order.Past)};
            if (const auto cLast = state.Sent.find(cKey); post.IsFilled || (cLast != state.Sent.end() && m_hours < cLast->second))
                continue;
            const double cNeeds = post.Tower ? 1. : kLeast;
            if (may < cNeeds)
                continue;
            size_t from = BattleRoad::kPlaces;
            double best = kFarHome;
            for (const auto& [place, men] : can)
            {
                const auto cMiddle = post.Tower ? MiddleOf(place) : std::nullopt;
                const double cAway = !post.Tower ? Way(place, post.Order.Place) : cMiddle ? std::hypot(cMiddle->X - post.Order.X, cMiddle->Y - post.Order.Y) : 1e18;
                if (men >= cNeeds && cAway < best)
                    best = cAway, from = place;
            }
            if (from >= BattleRoad::kPlaces)
                continue;
            const double cMost = post.Tower ? 1. : post.Order.Does == Duty::kPatrol ? kMostOnRound : kMostAtRoad;
            const auto cMen = static_cast<uint32_t>(std::min(std::clamp(std::floor(cShare), std::min(cNeeds, cMost), cMost), can[from]));
            Kinds kinds{};
            if (post.Tower)
            {
                kinds[kBow] = 1;
                kinds = PickMen(cSide, from, kinds, 1.);
            }
            if (!kinds[kBow] || !post.Tower)
                kinds = Whole(WarMix::Of(StockAt(from), static_cast<double>(cMen)), cMen);
            SquadOrder order = post.Order;
            order.IsAuto = true;
            if (post.Tower)
                order.Place = static_cast<uint8_t>(from);
            std::string why;
            const bool cGoes = SendMen(cSide, static_cast<uint8_t>(from), kinds, order, {}, "everybody without an order fills a post", why) != 0;
            state.Sent[cKey] = m_hours + (cGoes ? kAgain : kNoWay);
            if (!cGoes)
                continue;
            ++sent, ++out, ++state.Filled;
            can[from] -= cMen, may -= cMen;
            if (const auto cHole = state.Holes.find(from); cHole != state.Holes.end() && --cHole->second == 0)
                state.Holes.erase(cHole);
            if (!IsWantedAway(from))
                TakeNew(from, can[from]);
        }
    }
    m_fillsPosts = false;
}

std::string War::WriteAuto() const noexcept
{
    std::string text;
    for (const uint8_t cSide : m_autoOff)
        text += std::string("byhand ") + BattleSide::All()[cSide].cpKey + "\n";
    for (const auto& [side, habits] : m_habitsOff)
        text += habits ? std::string("habits ") + BattleSide::All()[side].cpKey + " " + std::to_string(habits) + "\n" : std::string{};
    return text;
}
