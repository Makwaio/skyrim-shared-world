#include <Services/BattleService.h>

#include <Services/CalendarService.h>
#include <Services/CaptiveGround.h>
#include <Services/Chains.h>
#include <Services/NpcTalkService.h>
#include <Services/RealPeople.h>
#include <Services/ShackleService.h>
#include <Services/WorldStoreService.h>
#if __has_include(<Services/TakedownService.h>)
#include <console/Setting.h>
extern Console::Setting<bool> bTakedowns; // TakedownService.cpp
#endif
#include <Services/WorldMemoryService.h>

#include <Components.h>
#include <GameServer.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifySpawnEnemies.h>
#include <World.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <random>
#include <sstream>

// The captives of BattleService: who gives up in a battle, their bodies at work and in the jail, and what players do with them.
// Captives has the rules, CaptiveGround the places. Whoever has a name is moved there by NpcTalkService like a visitor, soldiers only
// have a body while a player is close by
namespace
{
const char* const kSkyrim = "Skyrim.esm";
constexpr uint32_t kTamriel = 0x3C;
constexpr float kFree = 2130.f; // a hundred feet
constexpr float kWatches = 9000.f, kNobodyLooks = 3500.f, kLost = 6000.f;
constexpr float kLedAway = 1500.f; // from a player, after the battle
constexpr double kAlone = 60.;        // seconds a captive waits for the player who took them along
constexpr double kComes = 45.;        // and that a game has to bring one in, also right after a loading screen
constexpr uint32_t kAtOnce = 8;       // with a body in one city
constexpr float kPartFrom = 10.f, kPartTo = 14.f; // a captive's hours of work, a slave's are those of the chain gang
constexpr double kToils = 120., kBegins = 6.; // seconds until they're told to go on, and after they came
constexpr float kAtTheirPlace = 200.f;
constexpr float kAroundThem = 900.f;
constexpr float kKeepsThem = 1400.f; // from their captain, as far as the shouts go: nobody gives up in front of him
constexpr uint32_t kFollowers = 5; // who go along with a player at once
constexpr double kOfTheChest = 0.25; // that a side pays for captives in a day at most
constexpr float kSeizes = 240.f, kStoreyOf = 220.f; // so close somebody of the attackers has them
constexpr float kStandsBy = 420.f;       // nobody is tied up beside somebody who fights for them
constexpr float kFrees = 260.f, kGuards = 900.f; // and with nobody guarding them those cut the rope
constexpr float kToTheCart = 7000.f;     // so far they are led to it
constexpr double kLongEnough = 900.;

float Flat(const Battle::Spot& acA, const Battle::Spot& acB) noexcept
{
    return std::hypot(acA.X - acB.X, acA.Y - acB.Y);
}

float Flat(const Battle::Spot& acA, const BattleGround::Point& acB) noexcept
{
    return std::hypot(acA.X - static_cast<float>(acB.X), acA.Y - static_cast<float>(acB.Y));
}

uint32_t NumberOf(const std::string& acKey) noexcept
{
    return acKey.starts_with("captive") ? static_cast<uint32_t>(std::strtoul(acKey.c_str() + 7, nullptr, 10)) : 0;
}

const char* NameOf(Captives::Reason aReason) noexcept
{
    static constexpr const char* s_reasons[] = {"fled", "home", "freed", "dead"};
    return s_reasons[static_cast<size_t>(aReason)];
}

bool HasName(const Captives::Captive& acCaptive) noexcept
{
    return acCaptive.Is <= Captives::Kind::kTrade && !acCaptive.Key.starts_with("captive"); // a name of the game's own
}

} // namespace

uint8_t BattleService::LooksOf(const Captives::Captive& acCaptive) noexcept
{
    return static_cast<uint8_t>(NumberOf(acCaptive.Key) % 4 | (acCaptive.Is == Captives::Kind::kElite ? BattleSide::kBetter : 0));
}

const CaptiveGround::Spot* BattleService::SpotOf(const Captives::Captive& acCaptive) noexcept
{
    if (acCaptive.City >= CaptiveGround::All().size())
    {
        // A leader in a headquarters that is no city: he kneels in the middle of it
        const BattleMuster* const pPlace = m_war.IsLeaderKey(acCaptive.Key) ? BattleMuster::At(acCaptive.City) : nullptr;
        if (!pPlace)
            return nullptr;
        static std::map<size_t, CaptiveGround::Spot> s_camps;
        auto& spot = s_camps[acCaptive.City];
        spot.At = pPlace->Middle;
        spot.At.X += 260.;
        return &spot;
    }
    if (const auto condemned = m_condemned.find(acCaptive.Key); condemned != m_condemned.end())
        return &condemned->second;
    const CaptiveGround& ground = CaptiveGround::All()[acCaptive.City];
    auto slot = m_slots.find(acCaptive.Key);
    if (slot == m_slots.end() || slot->second.first != acCaptive.City)
    {
        // The first place that nobody has
        size_t free = 0;
        while (std::any_of(m_slots.begin(), m_slots.end(), [&](const auto& acSlot) { return acSlot.first != acCaptive.Key && acSlot.second == std::pair{acCaptive.City, free}; }))
            ++free;
        m_slots[acCaptive.Key] = {acCaptive.City, free};
        slot = m_slots.find(acCaptive.Key);
    }
    const size_t cSlot = slot->second.second;
    if (acCaptive.As == Captives::Fate::kVillager) // nobody locks them in
        return ground.Work.empty() ? nullptr : &ground.Work[cSlot % ground.Work.size()];
    const float cHour = m_world.GetCalendarService().GetHour();
    // Slaves dig outside the walls, in irons, wherever a city has a patch for that
    if (const Chains::Patch& patch = Chains::PatchOf(acCaptive.City); acCaptive.As == Captives::Fate::kSlave && patch.IsSet() && Chains::IsWorkHour(cHour))
    {
        static std::map<std::pair<size_t, size_t>, CaptiveGround::Spot> s_patches;
        const Chains::Stand cStand = Chains::StandAt(patch, cSlot);
        auto& spot = s_patches[{acCaptive.City, cSlot % 15}];
        spot.At = {cStand.X, cStand.Y, cStand.Z};
        spot.Turn = cStand.Turn;
        return &spot;
    }
    const bool cIsSlave = acCaptive.As == Captives::Fate::kSlave; // out most of the day, a captive is mostly in jail
    if (cHour >= (cIsSlave ? Chains::kStarts : kPartFrom) && cHour < (cIsSlave ? Chains::kStops : kPartTo) && cSlot < ground.Work.size())
        return &ground.Work[cSlot];
    return &ground.Beds[cSlot % ground.Beds.size()];
}

const BattleService::Someone* BattleService::BodyOf(const Captives::Captive& acCaptive) const noexcept
{
    const auto cForm = HasName(acCaptive) ? FormOf(acCaptive.Key) : std::nullopt;
    const uint32_t cNumber = NumberOf(acCaptive.Key);
    const auto it = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acSomeone) { return cForm ? acSomeone.Form == *cForm : cNumber && acSomeone.Tag == GameId(NotifySpawnEnemies::kCaptiveTag, cNumber); });
    return it == m_everybody.end() ? nullptr : &*it;
}

std::string BattleService::CaptiveOf(const std::string& acKey) const noexcept
{
    if (!acKey.starts_with("temp"))
    {
        const auto cForm = acKey.starts_with("captive") ? std::nullopt : FormOf(acKey);
        return cForm ? KeyOf(*cForm) : acKey;
    }
    const auto cEntity = static_cast<entt::entity>(static_cast<uint32_t>(std::strtoul(acKey.c_str() + 4, nullptr, 16)));
    const Someone cWho = m_world.valid(cEntity) ? See(cEntity) : Someone{};
    return cWho.Tag.ModId == NotifySpawnEnemies::kCaptiveTag ? "captive" + std::to_string(cWho.Tag.BaseId) : std::string();
}

bool BattleService::IsWatched(const Someone& acWho, float aFrom) const noexcept
{
    return std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acWho.World ? acPlayer.World == acWho.World && Flat(acPlayer.At, acWho.At) < aFrom : !acPlayer.World && acPlayer.Cell == acWho.Cell; });
}

std::vector<BattleService::Prisoner> BattleService::PrisonersIn(size_t aCity) const noexcept
{
    std::vector<Prisoner> all;
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        if (captive.City != aCity || captive.How != Captives::State::kHeld)
            continue;
        const Someone* pBody = BodyOf(captive);
        all.push_back({captive.Key, captive.Side, captive.Holder, HasName(captive), pBody && !pBody->IsDead ? pBody->Id : 0u});
    }
    return all;
}

// Inside the walls, out of the way of whoever stands there, and a short walk from the block
void BattleService::Condemn(const std::string& acKey, size_t aCity, float aX, float aY, float aZ) noexcept
{
    if (aCity >= BattleGround::All().size() || !m_war.GetCaptives().Find(acKey))
        return;
    if (m_condemned.count(acKey) && m_asked.count(NumberOf(acKey)))
        return; // a game brings them in right now
    const BattleGround& ground = BattleGround::All()[aCity];
    std::vector<BattleGround::Point> points(ground.Goals.begin(), ground.Goals.end());
    points.insert(points.end(), ground.Posts.begin(), ground.Posts.end());
    const Battle::Spot cBlock{aX, aY, 0.f};
    const BattleGround::Point* pBest = nullptr;
    float best = 1e9f;
    for (const BattleGround::Point& point : points)
    {
        // Far below or above the block is outside the walls or up the stairs
        float worth = Flat(cBlock, point) + 6.f * std::max(0.f, std::abs(static_cast<float>(point.Z) - aZ) - 300.f);
        for (const Watcher& player : m_players)
            if (const float cAway = Flat(player.At, point); player.World && cAway < 2000.f)
                worth += 4.f * (2000.f - cAway);
        if (worth < best)
        {
            best = worth;
            pBest = &point;
        }
    }
    if (pBest)
        m_condemned[acKey] = {0, *pBest, 0};
}

// Men who only march past don't stop it
bool BattleService::IsFoughtOver(size_t aCity) const noexcept
{
    const auto& grounds = BattleGround::All();
    if (aCity >= grounds.size())
        return false;
    if (const auto it = m_clashes.find(static_cast<uint8_t>(aCity)); it != m_clashes.end() && it->second.Fight.IsOn())
        return true;
    return std::any_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) {
        if (acArmy.To != aCity || acArmy.Why != War::Purpose::kAttack)
            return false;
        if (acArmy.Is == War::State::kSiege)
            return true;
        if (acArmy.Is != War::State::kMarch || acArmy.Waits > 0. || !acArmy.Walk.IsOn())
            return false;
        const auto cHead = acArmy.Walk.GetRoad().At(acArmy.Walk.GetWay());
        return std::hypot(cHead.X - grounds[aCity].Middle.X, cHead.Y - grounds[aCity].Middle.Y) < grounds[0].Reach;
    });
}

void BattleService::Reprieve(const std::string& acKey, bool aIsFree) noexcept
{
    m_condemned.erase(acKey);
    if (aIsFree)
        LetGo(acKey);
}

void BattleService::CarryOut(const std::string& acKey) noexcept
{
    m_condemned.erase(acKey);
    m_war.GetCaptives().Forget(acKey, Captives::Reason::kDied);
}

std::optional<uint32_t> BattleService::FindBody(const std::string& acKey) const noexcept
{
    if (const std::string cKey = CaptiveOf(acKey); cKey.starts_with("captive"))
    {
        const uint32_t cNumber = NumberOf(cKey);
        for (const Someone& someone : m_everybody)
            if (cNumber && !someone.IsDead && someone.Tag == GameId(NotifySpawnEnemies::kCaptiveTag, cNumber))
                return someone.Id;
        return std::nullopt;
    }
    if (acKey.starts_with("temp"))
        return static_cast<uint32_t>(std::strtoul(acKey.c_str() + 4, nullptr, 16));
    const auto cForm = FormOf(acKey);
    for (const Someone& someone : m_everybody)
        if (cForm && !someone.IsDead && someone.Form == *cForm)
            return someone.Id;
    return std::nullopt;
}

std::string BattleService::KeyOfBody(uint32_t aId) const noexcept
{
    for (const Someone& someone : m_everybody)
    {
        if (someone.Id != aId)
            continue;
        if (someone.Tag.ModId == NotifySpawnEnemies::kCaptiveTag)
            return "captive" + std::to_string(someone.Tag.BaseId);
        const std::string cKey = KeyOf(someone.Form);
        return cKey.empty() ? fmt::format("temp{:x}", aId) : cKey;
    }
    return {};
}

std::optional<uint8_t> BattleService::SideOfBody(uint32_t aId) const noexcept
{
    const auto cEntity = static_cast<entt::entity>(aId);
    const auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
    const auto cWho = pCharacter && pCharacter->BaseId.Id.ModId == IdOf("TogetherBattles.esp", 0).ModId ? BattleSide::WhoIs(pCharacter->BaseId.Id.BaseId) : std::nullopt;
    return cWho ? std::optional(cWho->Side) : std::nullopt;
}

// Under the sky, and away from everything that belongs to the city
bool BattleService::IsOut(size_t aCity, const Someone& acWho) const noexcept
{
    if (!acWho.World || aCity >= CaptiveGround::All().size())
        return false;
    const BattleGround& ground = BattleGround::Of(aCity);
    if (acWho.World != IdOf(kSkyrim, kTamriel))
        return acWho.World != IdOf(kSkyrim, ground.WorldId);
    const auto cIsFar = [&](const BattleGround::Point& acPoint) { return Flat(acWho.At, acPoint) > kFree; };
    const auto& work = CaptiveGround::All()[aCity].Work;
    return std::all_of(ground.Goals.begin(), ground.Goals.end(), cIsFar) && std::all_of(ground.Posts.begin(), ground.Posts.end(), cIsFar) && std::all_of(ground.Yard.begin(), ground.Yard.end(), cIsFar) && std::all_of(work.begin(), work.end(), [&](const CaptiveGround::Spot& acSpot) { return acSpot.CellId || cIsFar(acSpot.At); });
}

// ---- Every second ----------------------------------------------------------------------------------------------------------

// Whoever's running quest needs somebody who is held: who has them and where, once, again when that changes, and when they're free
void BattleService::TellWhoNeeds() noexcept
{
    if (Now() < m_needsAt)
        return;
    m_needsAt = Now() + 10.;
    const auto cPlace = [](size_t aPlace) { return aPlace < BattleRoad::kPlaces ? std::string(War::NameOf(aPlace)) : std::string("a camp"); };
    std::map<std::string, std::pair<GameId, std::string>> held; // by key: who, and what there is to say
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        const auto cForm = HasName(captive) ? FormOf(captive.Key) : std::nullopt;
        if (!cForm || captive.Holder >= BattleSide::All().size())
            continue;
        const std::string cBy = BattleSide::All()[captive.Holder].cpName;
        const bool cIsGoing = captive.How == Captives::State::kLed || captive.How == Captives::State::kWalks;
        held[captive.Key] = {*cForm, cIsGoing ? "is being taken to " + cPlace(captive.City) + " by " + cBy + "." : captive.As == Captives::Fate::kSlave ? "works as a slave of " + cBy + " in " + cPlace(captive.City) + "." : "is held by " + cBy + " in " + cPlace(captive.City) + "."};
    }
    for (const auto& [who, city] : m_world.ctx().at<ShackleService>().JailedPeople())
    {
        const std::string cKey = KeyOf(who);
        if (!cKey.empty())
            held.try_emplace(cKey, who, "is locked up in the jail of " + cPlace(city) + ".");
    }
    for (const Watcher& player : m_players)
    {
        if (!player.pPlayer)
            continue;
        const ConnectionId_t cOf = player.pPlayer->GetConnectionId();
        std::vector<std::string> say;
        for (const auto& [key, one] : held)
        {
            if (!m_world.GetWorldStoreService().Needs(cOf, one.first))
                continue;
            std::string& told = m_toldNeeds[{cOf, key}];
            if (told != one.second)
                say.push_back(m_war.CalledByKey(key) + ", whom a quest of yours needs, " + (told = one.second) + " Free them to go on with it.");
        }
        for (auto it = m_toldNeeds.lower_bound({cOf, {}}); it != m_toldNeeds.end() && it->first.first == cOf;)
        {
            if (held.count(it->first.second))
                ++it;
            else
            {
                say.push_back(m_war.CalledByKey(it->first.second) + " is free again, your quest can go on.");
                it = m_toldNeeds.erase(it);
            }
        }
        for (const std::string& text : say)
        {
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = kSystemMessage;
            chat.ChatMessage = text.c_str();
            player.pPlayer->Send(chat);
        }
    }
}

void BattleService::KeepCaptives() noexcept
{
    KeepFates();
    TellWhoNeeds();
    Captives& captives = m_war.GetCaptives();
    auto& talk = m_world.ctx().at<NpcTalkService>();
    const auto& sides = BattleSide::All();
    const auto cPlaceName = [&](size_t aPlace) { return aPlace < BattleRoad::kPlaces ? std::string(War::NameOf(aPlace)) : std::string("-"); };

    std::vector<std::pair<std::string, Captives::Reason>> gone;
    for (const Captives::Captive& captive : captives.All())
    {
        const Someone* pBody = BodyOf(captive);
        const bool cIsHere = captive.How != Captives::State::kWalks;
        if (m_knownCaptives.emplace(captive.Key, captive.Holder).second)
            AddFact("taken", fmt::format("{}\t{}\t{}\t{}\t{}", captive.Key, sides[captive.Holder].cpKey, cPlaceName(captive.City), sides[captive.Side].cpKey, cPlaceName(captive.Home)));
        if ((pBody && pBody->IsDead) || (HasName(captive) && captive.Key.starts_with("skyrim.esm_") && m_world.GetWorldMemoryService().IsKilled("skyrim.esm", static_cast<uint32_t>(std::strtoul(captive.Key.c_str() + 11, nullptr, 16)))))
        {
            gone.emplace_back(captive.Key, Captives::Reason::kDied);
            continue;
        }
        if (captive.How == Captives::State::kFollows || !HasName(captive))
            continue;
        // Whoever has a name goes there when nobody sees it
        const CaptiveGround::Spot* pSpot = cIsHere ? SpotOf(captive) : nullptr;
        if (m_placed.count(captive.Key) && m_placed[captive.Key] == std::pair{captive.City, pSpot})
            continue;
        if (pBody && IsWatched(*pBody, kNobodyLooks))
            continue;
        const std::string cPlace = pSpot ? fmt::format("Skyrim.esm|{:x}", pSpot->CellId ? pSpot->CellId : kTamriel) : std::string();
        const float cBeside = pSpot && pSpot->CellId ? 70.f * static_cast<float>(m_slots[captive.Key].second / CaptiveGround::All()[captive.City].Beds.size()) : 0.f; // only a city has rooms
        const glm::vec3 cAt = pSpot ? glm::vec3(static_cast<float>(pSpot->At.X) + cBeside, static_cast<float>(pSpot->At.Y), static_cast<float>(pSpot->At.Z)) : glm::vec3{};
        if (talk.Visit(captive.Key, captive.Key, pSpot && pSpot->CellId ? cPlace : std::string(), pSpot && !pSpot->CellId ? cPlace : std::string(), cAt, pSpot ? pSpot->Turn : 0.f, true))
            m_placed[captive.Key] = {captive.City, pSpot};
        else if (NpcTalkService::CanVisit() && !m_placed.count(captive.Key))
            gone.emplace_back(captive.Key, Captives::Reason::kFreed); // they're out with a player
    }
    for (const auto& [key, why] : gone)
        captives.Forget(key, why);

    for (const Captives::Release& release : m_war.TakeReleased())
    {
        m_war.OnArrestEnded(release.Who.Key, release.Why == Captives::Reason::kDied);
        if (HasName(release.Who))
            talk.EndVisit(release.Who.Key, false, true);
        m_placed.erase(release.Who.Key);
        m_slots.erase(release.Who.Key);
        m_condemned.erase(release.Who.Key);
        m_knownCaptives.erase(release.Who.Key);
        AddFact("released", fmt::format("{}\t{}\t{}\t{}\t{}", release.Who.Key, sides[release.Who.Side].cpKey, sides[release.Who.Holder].cpKey, cPlaceName(release.Who.City), NameOf(release.Why)));
        spdlog::info("War: {} is no captive of {} any more, {}", release.Who.Key, sides[release.Who.Holder].cpName, NameOf(release.Why));
        SaveIn(1.);
    }
    WatchFollowers();
    ShowCaptives();
    PutToWork();
    LoadPeople();
    KeepThieves();
}

// Who is on the way to the block isn't sold any more. And when somebody with a name dies of the work, they're dead for everybody
void BattleService::KeepFates() noexcept
{
    Captives& captives = m_war.GetCaptives();
    std::set<std::string> busy;
    [&](auto& aMe) {
        if constexpr (requires { aMe.m_condemned; })
        {
            for (const auto& [key, _] : aMe.m_condemned)
                busy.insert(key);
        }
    }(*this);
    captives.SetBusy(std::move(busy));
    std::vector<std::string> dead;
    for (const Captives::Captive& captive : captives.All())
    {
        if (!captive.IsDying)
            continue;
        const auto cBar = captive.Key.rfind('_');
        const Someone* pBody = BodyOf(captive);
        const bool cIsInAQuest = std::any_of(std::begin(RealPeople::kQuest), std::end(RealPeople::kQuest), [&](const RealPeople::Who& acWho) {
            return cBar != std::string::npos && std::string_view(acWho.cpPlugin).size() == cBar && std::equal(captive.Key.begin(), captive.Key.begin() + cBar, acWho.cpPlugin, [](char aOne, char aOther) { return std::tolower(static_cast<unsigned char>(aOne)) == aOther; }) &&
                   std::strtoul(captive.Key.c_str() + cBar + 1, nullptr, 16) == acWho.Id;
        });
        if (!cIsInAQuest && cBar != std::string::npos && !(pBody && IsWatched(*pBody, kNobodyLooks)) && m_world.GetWorldMemoryService().KillFar(captive.Key.substr(0, cBar), static_cast<uint32_t>(std::strtoul(captive.Key.c_str() + cBar + 1, nullptr, 16))))
            dead.push_back(captive.Key);
        else
        {
            // They're in a quest, or somebody looks: they get better
            Captives::Captive& one = *captives.Find(captive.Key);
            one.IsDying = false;
            one.Slaved = std::max(0., captives.GetRules().WearsOut - 24.);
        }
    }
    for (const std::string& key : dead)
        captives.Forget(key, Captives::Reason::kDied);
}

std::vector<WarTable::Wagon> BattleService::SeeWagons() noexcept
{
    std::vector<WarTable::Wagon> all;
    for (const auto& [city, wagons] : m_war.GetWagons())
    {
        const BattleMuster* pNew = city >= BattleRoad::kNewCities ? BattleMuster::At(city) : nullptr;
        const auto cMiddle = pNew ? std::optional(pNew->Middle) : city < BattleGround::All().size() ? std::optional(BattleGround::All()[city].Middle) : std::nullopt;
        for (uint32_t i = 0; cMiddle && i < wagons.Ready; ++i)
            all.push_back({"c" + std::to_string(city), wagons.Side, static_cast<double>(cMiddle->X), static_cast<double>(cMiddle->Y), city, 0, false});
    }
    const auto& shackles = m_world.ctx().at<ShackleService>();
    for (const auto& [id, trip] : shackles.GetTrips())
    {
        if (const auto cAt = shackles.TripAt(id); cAt && trip.Is.Now != CartCall::Stage::kIsHome)
            all.push_back({std::to_string(id), trip.Side, cAt->x, cAt->y, BattleRoad::kPlaces, static_cast<uint32_t>(shackles.InCart(id).size()), trip.IsBroken});
    }
    return all;
}

std::vector<WarTable::Carriage> BattleService::SeeCarriages() noexcept
{
    std::vector<WarTable::Carriage> all;
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        const Captives::Captive* pFirst = patrol.Captives.empty() || !patrol.Walk.IsOn() ? nullptr : m_war.GetCaptives().Find(patrol.Captives.front());
        if (pFirst)
            all.push_back({patrol.Id, patrol.Side, pFirst->Side, patrol.To, patrol.City, static_cast<uint32_t>(patrol.Captives.size()), m_patrols.TimeOf(patrol)});
    }
    return all;
}

// "sentence: number, key or all, jail|slave|market|free|soldier|villager, side, city, @login": a player who commands that side said so in a talk
void BattleService::HearSentence(const std::vector<std::string>& acLine) noexcept
{
    const auto cNumber = static_cast<uint32_t>(std::strtoul(acLine[1].c_str(), nullptr, 10));
    auto& answers = m_answers["sentenced"];
    if (answers.count(cNumber))
        return;
    const auto cAnswer = [&](const std::string& acWhyNot) {
        answers[cNumber] = acWhyNot.empty() ? std::string("\tyes") : "\tno\t" + acWhyNot;
        while (answers.size() > 60)
            answers.erase(answers.begin());
        SaveIn(1.);
    };
    std::string name = acLine[6].starts_with('@') ? acLine[6].substr(1) : acLine[6];
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
    const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Name == name || acPlayer.Account == name; });
    const size_t cSide = BattleSide::Find(acLine[4]);
    if (cSide >= BattleSide::All().size() || cWatcher == m_players.end() || m_table.SideOf(cWatcher->Account) != static_cast<int>(cSide))
        return cAnswer("you don't command that side");
    size_t place = BattleRoad::kPlaces;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        if (acLine[5] == War::NameOf(i))
            place = i;
    }
    if (acLine[2] == "all" && place >= BattleRoad::kPlaces)
        return cAnswer("nobody knows which place you mean");
    const std::string cKey = acLine[2] == "all" ? acLine[2] : CaptiveOf(acLine[2]);
    if (acLine[3] == "free")
    {
        std::vector<std::string> keys;
        for (const Captives::Captive& captive : m_war.GetCaptives().All())
        {
            if (captive.Holder == cSide && m_war.IsForUse(captive) && (cKey == "all" ? captive.City == place : captive.Key == cKey))
                keys.push_back(captive.Key);
        }
        for (const std::string& key : keys)
            LetGo(key);
        return cAnswer(keys.empty() ? "they're no captive of yours" : "");
    }
    static const std::map<std::string, War::CaptiveUse> s_uses{{"jail", War::CaptiveUse::kJail}, {"slave", War::CaptiveUse::kSlave}, {"market", War::CaptiveUse::kMarket}, {"soldier", War::CaptiveUse::kSoldier}, {"villager", War::CaptiveUse::kFree}};
    const auto cUse = s_uses.find(acLine[3]);
    std::string why;
    if (cUse == s_uses.end() || !m_war.JudgeOne(static_cast<uint8_t>(cSide), cKey, place, cUse->second, cWatcher->Account, why))
        return cAnswer(why.empty() ? "that can't be done" : why);
    cAnswer("");
}

// Whoever stands at a work place does something there: a hoe in the open, a broom under a roof and for every third
void BattleService::PutToWork() noexcept
{
    auto& talk = m_world.ctx().at<NpcTalkService>();
    std::map<std::string, std::pair<uint32_t, double>> now;
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        const Someone* pBody = captive.How == Captives::State::kHeld ? BodyOf(captive) : nullptr;
        const CaptiveGround::Spot* pSpot = pBody && !pBody->IsDead ? SpotOf(captive) : nullptr;
        if (!pSpot)
            continue;
        const auto& work = CaptiveGround::All()[captive.City].Work;
        const size_t cSlot = m_slots[captive.Key].second;
        const bool cAtPatch = captive.As == Captives::Fate::kSlave && Chains::PatchOf(captive.City).IsSet() && Chains::IsWorkHour(m_world.GetCalendarService().GetHour());
        if ((!cAtPatch && (cSlot >= work.size() || pSpot != &work[cSlot])) || Flat(pBody->At, pSpot->At) > kAtTheirPlace || !IsWatched(*pBody, kWatches))
            continue;
        const auto it = m_works.find(captive.Key);
        auto& [id, at] = now[captive.Key] = it != m_works.end() && it->second.first == pBody->Id ? it->second : std::pair{pBody->Id, Now() - kToils + kBegins};
        if (Now() - at < kToils)
            continue;
        at = Now();
        talk.Gesture(static_cast<entt::entity>(id), pSpot->CellId || cSlot % 3 == 2 ? "play sweep 150" : "play hoe 150", 0);
    }
    m_works = std::move(now);
}

void BattleService::WatchFollowers() noexcept
{
    Captives& captives = m_war.GetCaptives();
    std::vector<std::string> back, free;
    for (const Captives::Captive& captive : captives.All())
    {
        if (captive.How != Captives::State::kFollows)
        {
            m_alone.erase(captive.Key);
            continue;
        }
        const Someone* pBody = BodyOf(captive);
        const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Name == captive.Player; });
        const bool cIsWithThem = pBody && it != m_players.end() && AreTogether(*pBody, *it);
        double& since = m_alone.try_emplace(captive.Key, Now()).first->second;
        if (cIsWithThem)
            since = Now();
        if (Now() - since > kAlone)
            back.push_back(captive.Key);
        else if (cIsWithThem && !m_bound.count(captive.Key) && IsOut(captive.City, *pBody))
            free.push_back(captive.Key);
    }
    for (const std::string& key : back)
    {
        // One of those who only have a body here is caught again somewhere, and so is somebody who stands around alone
        captives.Return(key);
        m_placed.erase(key);
        m_bound.erase(key);
        spdlog::info("War: {} was left alone and is brought back", key);
    }
    for (const std::string& key : free)
        LetGo(key);
}

void BattleService::LetGo(const std::string& acKey) noexcept
{
    Captives& captives = m_war.GetCaptives();
    const Captives::Captive* pCaptive = captives.Find(acKey);
    if (!pCaptive || pCaptive->How == Captives::State::kWalks)
        return;
    const std::string cPlayer = pCaptive->Player;
    AddFact("free", fmt::format("{}\t{}\t{}\t{}", acKey, BattleSide::All()[pCaptive->Holder].cpKey, War::NameOf(pCaptive->City), cPlayer.empty() ? std::string("-") : cPlayer));
    spdlog::info("War: {} is free{}", acKey, cPlayer.empty() ? "" : ", thanks to " + cPlayer);
    BroughtHome(*pCaptive, cPlayer);
    if (const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return !cPlayer.empty() && acOne.Name == cPlayer; }); it != m_players.end())
        CreditFree(&*it, pCaptive->Side, m_war.IsLeaderKey(acKey));
    captives.Free(acKey, pCaptive->Home < BattleRoad::kPlaces ? m_war.HoursTo(pCaptive->City, pCaptive->Home) : 24.);
    m_bound.erase(acKey);
    m_placed.erase(acKey);
    SaveIn(1.);
}

bool BattleService::AreTogether(const Someone& acWho, const Watcher& acPlayer) noexcept
{
    return acWho.World ? acPlayer.World == acWho.World && Flat(acPlayer.At, acWho.At) < kLost : !acPlayer.World && acPlayer.Cell == acWho.Cell;
}

// The games walk a soldier behind a player but not through a door: whoever stayed behind it comes out next to the player, as somebody new
void BattleService::BringAlong() noexcept
{
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        const uint32_t cNumber = NumberOf(captive.Key);
        if (!cNumber || captive.How != Captives::State::kFollows)
            continue;
        const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Name == captive.Player; });
        if (it == m_players.end())
            continue;
        // Through one more door in the meantime: their game has forgotten what it was asked there
        const GameId cPlace = it->World ? it->World : it->Cell;
        if (const auto asked = m_askedIn.find(cNumber); m_asked.count(cNumber) && asked != m_askedIn.end() && asked->second == cPlace)
            continue;
        if (const Someone* pBody = BodyOf(captive))
        {
            if (pBody->IsDead || AreTogether(*pBody, *it) || IsWatched(*pBody, kNobodyLooks) || !m_world.valid(static_cast<entt::entity>(pBody->Id)))
                continue;
            TakeAway(pBody->Id);
        }
        BringIn(it->Id, it->Here, cPlace, GameId(NotifySpawnEnemies::kCaptiveTag, cNumber), {{BattleSide::IdOf(captive.Side, BattleSide::kPrisoner, LooksOf(captive)), false}});
        m_asked[cNumber] = Now();
        m_askedIn[cNumber] = cPlace;
    }
}

// The soldiers among them, around the players
void BattleService::ShowCaptives() noexcept
{
    Captives& captives = m_war.GetCaptives();
    std::map<size_t, uint32_t> bodies;
    std::set<uint32_t> seen;
    for (const Someone& someone : m_everybody)
    {
        if (someone.Tag.ModId != NotifySpawnEnemies::kCaptiveTag)
            continue;
        const Captives::Captive* pCaptive = captives.Find("captive" + std::to_string(someone.Tag.BaseId));
        const CaptiveGround::Spot* pSpot = pCaptive && pCaptive->How == Captives::State::kHeld ? SpotOf(*pCaptive) : nullptr;
        const bool cIsDouble = !someone.IsDead && !seen.insert(someone.Tag.BaseId).second; // a slow game was asked twice
        const auto condemned = pCaptive ? m_condemned.find(pCaptive->Key) : m_condemned.end(); // on the way to the block, or in the line
        const bool cIsCondemned = condemned != m_condemned.end() && someone.World && Flat(someone.At, condemned->second.At) < 5000.f; // one who stands far off is brought anew
        const bool cBelongs = !cIsDouble && (cIsCondemned || (pSpot ? pSpot->CellId ? !someone.World && someone.Cell == IdOf(kSkyrim, pSpot->CellId) : someone.World && Flat(someone.At, pSpot->At) < kNobodyLooks : pCaptive && pCaptive->How == Captives::State::kFollows));
        const bool cIsSubdued = std::any_of(m_subdued.begin(), m_subdued.end(), [&](const auto& acOne) { return acOne.second.Number == someone.Tag.BaseId; });
        if (!someone.IsDead && !cBelongs && !cIsSubdued && !m_yielded.count(someone.Tag.BaseId) && !m_headsTied.count(someone.Tag.BaseId) && (cIsDouble || !IsWatched(someone, someone.Fought ? kLedAway : kNobodyLooks)) && m_world.valid(static_cast<entt::entity>(someone.Id)))
            TakeAway(someone.Id);
        else if (pCaptive)
            ++bodies[pCaptive->City];
    }
    std::erase_if(m_asked, [&](const auto& acAsked) { return Now() - acAsked.second > kComes; });
    for (const Captives::Captive& captive : captives.All())
    {
        const uint32_t cNumber = NumberOf(captive.Key);
        if (!cNumber || captive.As == Captives::Fate::kVillager || captive.How != Captives::State::kHeld || captive.City >= CaptiveGround::All().size() || (bodies[captive.City] >= kAtOnce && !m_condemned.count(captive.Key)) || m_asked.count(cNumber) || BodyOf(captive))
            continue;
        if (const Clash* pClash = FindClash(static_cast<uint8_t>(captive.City)); pClash && (pClash->Fight.IsOn() || Now() - pClash->Ended < kAlone))
            continue;
        const CaptiveGround::Spot* pSpot = SpotOf(captive);
        if (!pSpot)
            continue;
        const Watcher* pWatcher = nullptr;
        bool isInSight = false;
        for (const Watcher& player : m_players)
        {
            if (pSpot->CellId)
            {
                if (!player.World && player.Cell == IdOf(kSkyrim, pSpot->CellId))
                    pWatcher = &player;
                continue;
            }
            const float cAway = player.World == IdOf(kSkyrim, kTamriel) ? Flat(player.At, pSpot->At) : kWatches;
            isInSight = isInSight || cAway < (m_condemned.count(captive.Key) ? 700.f : kNobodyLooks); // when their turn has come they are brought, whoever looks
            if (cAway < kWatches)
                pWatcher = &player;
        }
        if (!pWatcher || isInSight)
            continue;
        const float cBeside = pSpot->CellId ? 70.f * static_cast<float>(m_slots[captive.Key].second / CaptiveGround::All()[captive.City].Beds.size()) : 0.f;
        BringIn(pWatcher->Id, {static_cast<float>(pSpot->At.X) + cBeside, static_cast<float>(pSpot->At.Y), static_cast<float>(pSpot->At.Z)}, IdOf(kSkyrim, pSpot->CellId ? pSpot->CellId : kTamriel), GameId(NotifySpawnEnemies::kCaptiveTag, cNumber), {{BattleSide::IdOf(captive.Side, BattleSide::kPrisoner, LooksOf(captive)), false}});
        m_asked[cNumber] = Now();
        ++bodies[captive.City];
    }
    BringAlong();
}

// ---- Giving up in a battle -------------------------------------------------------------------------------------------------

bool BattleService::Surrenders(const Someone& acWho, uint8_t aCity, const std::string& acPlayer) noexcept
{
    Clash* pClash = nullptr;
    if (const auto it = m_clashes.find(aCity); it != m_clashes.end() && it->second.Fight.IsOn())
        pClash = &it->second;
    auto* pCharacter = m_world.try_get<CharacterComponent>(static_cast<entt::entity>(acWho.Id));
    const auto cWho = pCharacter ? BattleSide::WhoIs(pCharacter->BaseId.Id.BaseId) : std::nullopt;
    if (!pClash || !cWho || !m_war.GetRules().Prison.IsOn || !acWho.IsSoldier || acWho.IsDead || acWho.IsOfPlatoon || BattleSide::IsCaptain(acWho.Kind) || acWho.Kind == BattleSide::kLord || pClash->Before.count(acWho.Id) || pClash->Yielded >= m_war.GetRules().Prison.InBattle * std::max(1., War::YieldsTo(m_war.MindAt(aCity, IsDefender(acWho.Tag) ? pClash->Fight.GetRules().Attacks : m_war.At(aCity).Owner)).Most))
        return false;
    ++pClash->Yielded;
    FallsOut(acWho);
    const std::string cKey = m_war.GetCaptives().NewKey();
    Yielded& yielded = m_yielded[NumberOf(cKey)];
    yielded.City = aCity;
    yielded.Side = cWho->Side;
    yielded.IsAttacker = !IsDefender(acWho.Tag);
    yielded.IsElite = (acWho.Kind & ~BattleSide::kBetter) >= BattleSide::kElite;
    yielded.Player = acPlayer;
    pCharacter->SpawnTag = GameId(NotifySpawnEnemies::kCaptiveTag, NumberOf(cKey));
    spdlog::info("Battle: {:X}, one of the {} at {}, gives up{}", acWho.Id, BattleSide::All()[cWho->Side].cpMen, BattleGround::Of(aCity).cpName, acPlayer.empty() ? "" : " to " + acPlayer);
    return true;
}

// The last quarter of a side, without a captain beside them and with enemies all around. Everybody thinks about it once
void BattleService::WatchWhoYields(Clash& aClash, const Battle::View& acView) noexcept
{
    if (!m_war.GetRules().Prison.IsOn)
        return;
    std::uniform_real_distribution<double> luck(0., 1.);
    for (const Battle::Side cSide : {Battle::Side::kAttacker, Battle::Side::kDefender})
    {
        // Whom they'd give up to, and what that one is known for
        const War::Yields cYields = War::YieldsTo(m_war.MindAt(aClash.City, cSide == Battle::Side::kAttacker ? m_war.At(aClash.City).Owner : aClash.Fight.GetRules().Attacks));
        const bool cIsAttacker = cSide == Battle::Side::kAttacker;
        const uint32_t cAll = cIsAttacker ? aClash.Fight.GetRules().Attackers : aClash.Fight.GetRules().Defenders;
        if (aClash.Fight.GetLeft(cSide) > cAll * cYields.From)
            continue;
        // Nobody gives up to somebody who takes no captives
        const uint8_t cWinner = cIsAttacker ? m_war.At(aClash.City).Owner : aClash.Side;
        if (!Captives::Holds(cWinner, Captives::Kind::kSoldier))
            continue;
        for (const Battle::Fighter& fighter : acView.Fighters)
        {
            if (fighter.Which != cSide || fighter.IsDead || aClash.HasThought.count(fighter.Id))
                continue;
            const auto cEnemies = std::count_if(acView.Fighters.begin(), acView.Fighters.end(), [&](const Battle::Fighter& acOther) { return acOther.Which != cSide && !acOther.IsDead && Flat(acOther.At, fighter.At) < kAroundThem; }) +
                                  std::count_if(acView.Players.begin(), acView.Players.end(), [&](const Battle::Player& acPlayer) { return aClash.Fight.GetRules().GetEnemy() == cSide && acPlayer.IsOutdoors && Flat(acPlayer.At, fighter.At) < kAroundThem; });
            const auto it = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acSomeone) { return acSomeone.Id == fighter.Id; });
            const bool cIsLed = std::any_of(m_everybody.begin(), m_everybody.end(), [&](const Someone& acSomeone) { return acSomeone.IsSoldier && !acSomeone.IsDead && (BattleSide::IsCaptain(acSomeone.Kind) || acSomeone.Kind == BattleSide::kLord) && IsDefender(acSomeone.Tag) == !cIsAttacker && Flat(acSomeone.At, fighter.At) < kKeepsThem; });
            if (cEnemies < cYields.Around || cIsLed || it == m_everybody.end())
                continue;
            aClash.HasThought.insert(fighter.Id);
            if (luck(m_random) < ((it->Kind & ~BattleSide::kBetter) >= BattleSide::kElite ? cYields.Best : cYields.Chance))
                Surrenders(*it, aClash.City, {});
        }
    }
}

// Whoever wants the people alive ties up those they catch. They are free again when somebody of their own side gets to them
void BattleService::SeizePeople(Clash& aClash, const Battle::View& acView) noexcept
{
    const Battle::Rules& rules = aClash.Fight.GetRules();
    if (aClash.Fight.GetState() != Battle::State::kFight || (rules.AreWeAttacking && !rules.ArePeopleIn))
        return;
    const bool cTakes = m_war.GetRules().Prison.IsOn && m_war.MindAt(aClash.City, rules.Attacks).People == War::Mind::Folk::kTake;
    if (!cTakes && aClash.People.empty())
        return;
    auto& shackles = m_world.ctx().at<ShackleService>();
    const BattleGround& ground = BattleGround::Of(aClash.City);
    const auto cIsNear = [](const Battle::Spot& acA, const Battle::Spot& acB, float aFrom) { return Flat(acA, acB) < aFrom && std::abs(acA.Z - acB.Z) < kStoreyOf; };
    const auto cIsBeside = [&](Battle::Side aSide, const Battle::Spot& acAt, float aFrom) {
        return std::any_of(acView.Fighters.begin(), acView.Fighters.end(), [&](const Battle::Fighter& acFighter) { return acFighter.Which == aSide && !acFighter.IsDead && cIsNear(acFighter.At, acAt, aFrom); }) ||
               (rules.GetEnemy() != aSide && std::any_of(acView.Players.begin(), acView.Players.end(), [&](const Battle::Player& acPlayer) { return acPlayer.IsOutdoors && cIsNear(acPlayer.At, acAt, aFrom); }));
    };
    const auto cMay = m_mayTake.find(aClash.City);
    const auto fates = aClash.Fight.GetPeople();
    for (size_t i = 0; i < ground.People.size() && i < acView.People.size() && i < fates.size(); ++i)
    {
        const Battle::Dweller& dweller = acView.People[i];
        const auto known = aClash.People.find(i);
        if (known != aClash.People.end() && known->second.IsTaken)
        {
            Clash::Folk& folk = known->second;
            const auto cWho = static_cast<entt::entity>(folk.Id);
            if (dweller.IsDead || fates[i] != Battle::Fate::kTaken || !m_world.valid(cWho)) // or nobody's game has them any more
                continue;
            const bool cIsFree = !shackles.HolderOf(cWho); // a player cut the rope
            folk.Near = cIsBeside(Battle::Side::kDefender, dweller.At, kFrees) && !cIsBeside(Battle::Side::kAttacker, dweller.At, kGuards) ? folk.Near + 1 : 0;
            if (!cIsFree && folk.Near < 2)
                continue;
            if (!cIsFree)
                shackles.Untie(cWho);
            aClash.Fight.SetFree(i, Now());
            spdlog::info("Battle: {:X} of {} is free again{}", folk.Id, ground.cpName, cIsFree ? "" : ", the defenders cut the rope");
            aClash.People.erase(known);
            continue;
        }
        if (!cTakes || ground.People[i].IsChild || !dweller.IsHere || dweller.IsDead || !dweller.IsOutdoors || (fates[i] != Battle::Fate::kHome && fates[i] != Battle::Fate::kRunning))
            continue;
        if (!cIsBeside(Battle::Side::kAttacker, dweller.At, kSeizes) || cIsBeside(Battle::Side::kDefender, dweller.At, kStandsBy))
        {
            if (known != aClash.People.end())
                aClash.People.erase(known);
            continue;
        }
        const GameId cForm = IdOf(ground.People[i]);
        const std::string cKey = KeyOf(cForm);
        if (cMay != m_mayTake.end() && std::none_of(cMay->second.begin(), cMay->second.end(), [&](const Captives::Captive& acPerson) { return acPerson.Key == cKey; }))
            continue; // the others aren't for it: a quest needs them, or they're somebody's friend on the road
        const auto body = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acSomeone) { return acSomeone.Form == cForm && !acSomeone.IsDead; });
        if (body == m_everybody.end())
            continue;
        Clash::Folk& folk = aClash.People[i];
        folk.Id = body->Id;
        if (++folk.Near < 2)
            continue;
        const auto cWho = static_cast<entt::entity>(body->Id);
        if (!shackles.Bind(cWho, entt::null, rules.Attacks) || !aClash.Fight.Seize(i))
            continue;
        shackles.Kneel(cWho);
        folk.IsTaken = true;
        folk.Near = 0;
        spdlog::info("Battle: {} of {} is caught by {} and has their hands bound, {} by now", cKey, ground.cpName, BattleSide::All()[rules.Attacks].cpName, aClash.Fight.Count(Battle::Fate::kTaken));
    }
}

// The place has fallen: a cart comes for them, and they're captives. It has held: they're free
void BattleService::JudgePeople(Clash& aClash, bool aHasFallen) noexcept
{
    auto& shackles = m_world.ctx().at<ShackleService>();
    const BattleGround& ground = BattleGround::Of(aClash.City);
    const uint8_t cWinner = m_war.At(aClash.City).Owner, cLoser = aClash.Defenders.empty() ? ground.Side : aClash.Defenders.front().Side;
    const auto cMay = m_mayTake.find(aClash.City);
    uint32_t kept = 0;
    std::optional<Battle::Spot> cart;
    for (const auto& [i, folk] : aClash.People)
    {
        if (!folk.IsTaken || i >= ground.People.size())
            continue;
        const auto cWho = static_cast<entt::entity>(folk.Id);
        Captives::Captive person;
        person.Key = KeyOf(IdOf(ground.People[i]));
        if (cMay != m_mayTake.end())
        {
            if (const auto it = std::find_if(cMay->second.begin(), cMay->second.end(), [&](const Captives::Captive& acPerson) { return acPerson.Key == person.Key; }); it != cMay->second.end())
                person.Is = it->Is;
        }
        const std::string cKey = person.Key;
        const auto it = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acSomeone) { return acSomeone.Id == folk.Id; });
        const bool cIsHere = it != m_everybody.end() && !it->IsDead;
        if (!aHasFallen || cWinner == cLoser || !cIsHere || m_war.TakeOne(std::move(person), aClash.City, cWinner, cLoser) >= BattleRoad::kPlaces)
        {
            if (m_world.valid(cWho))
                shackles.Untie(cWho);
            continue;
        }
        ++kept;
        m_tiedUp[cKey] = TiedUp{folk.Id, cWinner, Now()};
        if (it->World == IdOf(kSkyrim, kTamriel))
            cart = it->At;
    }
    aClash.People.clear();
    if (!aHasFallen || cWinner == cLoser)
        return;
    if (kept)
    {
        m_war.Tell(fmt::format("{} people of {} were tied up in the fight and are captives of {}", kept, ground.cpName, BattleSide::All()[cWinner].cpName));
        const bool cCart = cart && CallCarriage(cWinner, cart->X, cart->Y);
        spdlog::info("Battle: {} people of {} are captives of {}, {}", kept, ground.cpName, BattleSide::All()[cWinner].cpName, cCart ? "a cart comes for them" : "no cart can get there");
    }
    // Whoever was in the safe house: see War::TakeSlaves, the place's new side has had its pick there
    SaveIn(1.);
}

// Those with bound hands, until the cart has them or nobody looks
void BattleService::LoadPeople() noexcept
{
    if (m_tiedUp.empty())
        return;
    auto& shackles = m_world.ctx().at<ShackleService>();
    std::erase_if(m_tiedUp, [&](const auto& acEntry) {
        const auto& [key, bound] = acEntry;
        const auto cWho = static_cast<entt::entity>(bound.Id);
        if (!m_world.valid(cWho))
            return true;
        const Captives::Captive* pCaptive = m_war.GetCaptives().Find(key);
        if (!shackles.HolderOf(cWho))
        {
            // Somebody cut the rope, that's as good as a rescue
            if (pCaptive && !m_placed.count(key))
            {
                CreditFree(PlayerWith(shackles.TakeCutBy(bound.Id)), pCaptive->Side, false);
                m_war.GetCaptives().Forget(key, Captives::Reason::kFreed);
            }
            return true;
        }
        if (!pCaptive || m_placed.count(key) || Now() - bound.Since > kLongEnough)
        {
            shackles.Untie(cWho);
            return true;
        }
        for (const auto& [id, trip] : shackles.GetTrips())
        {
            if (trip.Side == bound.Side && trip.Is.Now == CartCall::Stage::kWaits && shackles.PutIn(cWho, id, kToTheCart))
                break;
        }
        return false;
    });
}

// Thieves get bodies where somebody can see them: they creep to their own and get them out. Elsewhere War decides it in one go
void BattleService::KeepThieves() noexcept
{
    constexpr float kSeesThem = 7000.f, kReaches = 170.f, kStartsWithin = 3500.f;
    constexpr double kGiveUp = 240., kGone = 30., kWalksOff = 25.;
    constexpr float kOutOfTown = 6000.f;
    constexpr double kEscort = 420.;
    const auto& grounds = BattleGround::All();
    std::map<uint32_t, std::vector<War::Thief>> squads;
    for (size_t city = 0; city < grounds.size(); ++city)
    {
        for (const War::Thief& thief : m_war.ThievesAt(city))
            squads[thief.Squad].push_back(thief);
    }
    std::map<uint32_t, glm::vec3> walks;
    std::map<uint32_t, uint32_t> marks; // a thief's body, and the guard's they are to take down (TakedownService)
#if __has_include(<Services/TakedownService.h>)
    const bool cTakesDown = bTakedowns;
#else
    const bool cTakesDown = false;
#endif
    const auto cBody = [&](uint32_t aThief) -> const Someone* {
        const auto it = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Tag == GameId(NotifySpawnEnemies::kThiefTag, aThief); });
        return it == m_everybody.end() ? nullptr : &*it;
    };
    const auto cTakeAll = [&](ThiefRun& aRun) {
        for (const auto& [thief, _] : aRun.Asked)
        {
            if (const Someone* pBody = cBody(thief); pBody && !pBody->IsDead && m_world.valid(static_cast<entt::entity>(pBody->Id)))
                TakeAway(pBody->Id);
        }
    };
    for (const auto& [squad, thieves] : squads)
    {
        const size_t cCity = thieves.front().Place;
        const BattleGround& ground = grounds[cCity];
        const auto cIsHere = [&](const Watcher& acPlayer) {
            return (acPlayer.World == IdOf(kSkyrim, ground.WorldId) || acPlayer.World == IdOf(kSkyrim, kTamriel)) && Flat(acPlayer.At, ground.Middle) < kSeesThem;
        };
        const auto pWatcher = std::find_if(m_players.begin(), m_players.end(), cIsHere);
        const auto known = m_thiefRuns.find(squad);
        if (pWatcher == m_players.end())
        {
            // Nobody looks any more: the dice take over
            if (known != m_thiefRuns.end() && Now() - known->second.Watched > kGone)
            {
                cTakeAll(known->second);
                m_war.ShowThieves(squad, false);
                m_thiefRuns.erase(known);
            }
            continue;
        }
        // Whom they came for, and where that one is right now
        std::vector<std::pair<std::string, glm::vec3>> targets;
        for (const War::Jailed& one : m_war.HeldOf(thieves.front().Side))
        {
            if (one.Place != cCity)
                continue;
            if (one.IsPlayer)
            {
                const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return "@" + acPlayer.Account == one.Key; });
                if (it != m_players.end() && it->World)
                    targets.emplace_back(one.Key, glm::vec3(it->At.X, it->At.Y, it->At.Z));
                continue;
            }
            const Captives::Captive* pCaptive = m_war.GetCaptives().Find(one.Key);
            const Someone* pBody = pCaptive ? BodyOf(*pCaptive) : nullptr;
            if (pBody && !pBody->IsDead && pBody->World)
                targets.emplace_back(one.Key, glm::vec3(pBody->At.X, pBody->At.Y, pBody->At.Z));
        }
        if (known == m_thiefRuns.end())
        {
            if (targets.empty())
                continue; // behind doors: War decides
            const Battle::Spot cTo{targets.front().second.x, targets.front().second.y, targets.front().second.z};
            std::vector<BattleGround::Point> points(ground.Goals.begin(), ground.Goals.end());
            points.insert(points.end(), ground.Posts.begin(), ground.Posts.end());
            points.insert(points.end(), ground.Yard.begin(), ground.Yard.end());
            const BattleGround::Point* pBest = nullptr;
            float best = -1.f;
            for (const BattleGround::Point& point : points)
            {
                if (Flat(cTo, point) > kStartsWithin)
                    continue;
                float nearest = 1e9f;
                for (const Watcher& player : m_players)
                    nearest = player.World ? std::min(nearest, Flat(player.At, point)) : nearest;
                if (nearest > best)
                    best = nearest, pBest = &point;
            }
            if (!pBest)
                continue;
            ThiefRun& run = m_thiefRuns[squad];
            run.From = {static_cast<float>(pBest->X), static_cast<float>(pBest->Y), static_cast<float>(pBest->Z)};
            run.Began = run.Watched = Now();
            m_war.ShowThieves(squad, true);
        }
        ThiefRun& run = m_thiefRuns[squad];
        run.Watched = Now();
        const Watcher* pEscorted = nullptr;
        if (!run.Escort.empty())
        {
            const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Account == run.Escort; });
            if (it != m_players.end() && cIsHere(*it) && Flat(it->At, ground.Middle) < kOutOfTown && Now() - run.EscortSince < kEscort)
                pEscorted = &*it;
            else
                run.Escort.clear();
        }
        // The guards: whoever is a soldier of those who hold theirs, a commander of that side too
        std::vector<const Someone*> guards;
        std::set<uint32_t> taken;
        uint32_t hunters = 0;
        if (cTakesDown && (!targets.empty() || pEscorted))
        {
            std::set<uint8_t> theirs;
            if (const auto cHolder = m_war.HolderOf(cCity))
                theirs.insert(*cHolder);
            for (const War::Jailed& one : m_war.HeldOf(thieves.front().Side))
            {
                if (one.Place == cCity)
                    theirs.insert(one.Holder);
            }
            if (pEscorted)
                theirs.insert(run.EscortFrom);
            theirs.erase(thieves.front().Side);
            for (const Someone& one : m_everybody)
            {
                if (one.IsDead || one.IsPlayer || one.IsConjured || one.Tag.ModId == NotifySpawnEnemies::kCaptiveTag || one.Tag.ModId == NotifySpawnEnemies::kThiefTag)
                    continue;
                if (const auto cSide = SideOfBody(one.Id); cSide && theirs.count(*cSide))
                    guards.push_back(&one);
            }
            for (const Watcher& player : m_players)
            {
                const auto it = m_war.GetCommanders().find(player.Account);
                const auto cHis = it != m_war.GetCommanders().end() && theirs.count(it->second) && player.pPlayer ? player.pPlayer->GetCharacter() : std::nullopt;
                for (const Someone& one : m_everybody)
                {
                    if (cHis && one.Id == static_cast<uint32_t>(*cHis) && !one.IsDead)
                        guards.push_back(&one);
                }
            }
            for (const War::Thief& thief : thieves)
            {
                const Someone* pBody = cBody(thief.Id);
                hunters += pBody && !pBody->IsDead;
            }
        }
        const auto cTogether = [](const Someone& acA, const Someone& acB) { return acA.World == acB.World && (acA.World || acA.Cell == acB.Cell) && std::abs(acA.At.Z - acB.At.Z) < 200.f; };
        uint32_t alive = 0;
        float beside = 0.f;
        for (const War::Thief& thief : thieves)
        {
            const Someone* pBody = cBody(thief.Id);
            if (pBody && pBody->IsDead)
            {
                m_war.ThiefFell(thief.Id);
                continue;
            }
            ++alive;
            if (!pBody)
            {
                if (const auto it = run.Asked.find(thief.Id); it == run.Asked.end() || Now() - it->second > kComes)
                {
                    BringIn(pWatcher->Id, {run.From.X + beside, run.From.Y, run.From.Z}, pWatcher->World, GameId(NotifySpawnEnemies::kThiefTag, thief.Id), {{0x2C80u + thief.Side, false}});
                    run.Asked[thief.Id] = Now();
                }
                beside += 90.f;
                continue;
            }
            if (pEscorted && m_world.valid(static_cast<entt::entity>(pBody->Id)))
            {
                // Whoever of the guards comes near the one they got out is theirs, else they stay at their side
                const Someone* pFoe = nullptr;
                float close = 1500.f;
                for (const Someone* pGuard : guards)
                {
                    const float cFar = Flat(pEscorted->At, pGuard->At);
                    if (cFar < close && !taken.count(pGuard->Id) && cTogether(*pBody, *pGuard))
                        pFoe = pGuard, close = cFar;
                }
                if (pFoe)
                {
                    taken.insert(pFoe->Id);
                    marks[pBody->Id] = pFoe->Id;
                    walks[pBody->Id] = glm::vec3(pFoe->At.X, pFoe->At.Y, pFoe->At.Z);
                }
                else
                    walks[pBody->Id] = glm::vec3(pEscorted->At.X + 110.f, pEscorted->At.Y, pEscorted->At.Z);
                continue;
            }
            if (targets.empty() || !m_world.valid(static_cast<entt::entity>(pBody->Id)))
                continue;
            // First the nearest guard they can get: one who is alone, or one of no more than there are thieves to take them
            const Someone* pMark = nullptr;
            float nearest = m_war.IsStormed(cCity) ? 300.f : 1200.f; // in a raid they make for the jail
            for (const Someone* pGuard : guards)
            {
                const float cFar = Flat(pBody->At, pGuard->At);
                if (cFar >= nearest || taken.count(pGuard->Id) || run.Passed.count(pGuard->Id) || !cTogether(*pBody, *pGuard))
                    continue;
                const auto cGroup = std::count_if(guards.begin(), guards.end(), [&](const Someone* apOther) { return cTogether(*pGuard, *apOther) && Flat(pGuard->At, apOther->At) < 600.f; });
                if (static_cast<uint32_t>(cGroup) > hunters)
                    continue;
                pMark = pGuard;
                nearest = cFar;
            }
            if (pMark)
            {
                auto& [whom, seconds] = run.Hunts[thief.Id];
                if (whom != pMark->Id)
                    whom = pMark->Id, seconds = 0;
                if (++seconds > 20)
                    run.Passed.insert(pMark->Id);
                else
                {
                    taken.insert(pMark->Id);
                    walks[pBody->Id] = glm::vec3(pMark->At.X, pMark->At.Y, pMark->At.Z);
                    marks[pBody->Id] = pMark->Id;
                    run.Near[thief.Id] = 0;
                    continue;
                }
            }
            const auto& [key, at] = targets.front();
            walks[pBody->Id] = at;
            const bool cIsThere = Flat(pBody->At, Battle::Spot{at.x, at.y, at.z}) < kReaches && std::abs(pBody->At.Z - at.z) < 150.f;
            int& stood = run.Near[thief.Id];
            stood = cIsThere ? stood + 1 : 0;
            const auto cPlayerHeld = key.starts_with("@") ? m_war.HeldAt(key.substr(1)) : std::nullopt;
            if (stood >= 3 && m_war.ThiefFrees(thief.Id, key))
            {
                if (cPlayerHeld)
                    run.Escort = key.substr(1), run.EscortSince = Now(), run.EscortFrom = cPlayerHeld->Holder;
                spdlog::info("War: a thief gets {} out at {}", key, ground.cpName);
                run.Near.clear();
                targets.erase(targets.begin());
            }
        }
        if (!alive || (run.Escort.empty() && (targets.empty() || Now() - run.Began > kGiveUp)))
        {
            run.Done = Now();
            m_war.ThievesLeave(squad);
        }
    }
    // Those who are on their way out, however it came to that: back to where they came from, and gone
    std::erase_if(m_thiefRuns, [&](auto& aEntry) {
        auto& [squad, run] = aEntry;
        if (squads.count(squad) && !run.Done)
            return false;
        if (!run.Done)
            run.Done = Now();
        bool isThere = true;
        for (const auto& [thief, _] : run.Asked)
        {
            const Someone* pBody = cBody(thief);
            if (!pBody || pBody->IsDead)
                continue;
            walks[pBody->Id] = glm::vec3(run.From.X, run.From.Y, run.From.Z);
            isThere = isThere && Flat(pBody->At, run.From) < 250.f;
        }
        if (!isThere && Now() - run.Done < kWalksOff)
            return false;
        cTakeAll(run);
        return true;
    });
    // Whoever was set free in front of somebody doesn't go on digging: down the road towards home, until nobody sees them any more.
    // So do those who go with the ones who have the key now
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        const bool cIsFree = captive.How == Captives::State::kWalks;
        if (HasName(captive) || captive.City >= BattleRoad::kPlaces || (!cIsFree && captive.How != Captives::State::kHeld))
            continue;
        const Someone* pBody = BodyOf(captive);
        if (!pBody || pBody->IsDead || pBody->World != IdOf(kSkyrim, kTamriel))
            continue;
        const auto cAway = [&](size_t aPlace) {
            const Chains::Patch& patch = Chains::PatchOf(aPlace);
            return patch.IsSet() ? std::hypot(pBody->At.X - patch.X, pBody->At.Y - patch.Y) : 1e9;
        };
        size_t from = captive.City, to = captive.Home < BattleRoad::kPlaces ? captive.Home : m_war.SeatOf(captive.Side);
        if (!cIsFree)
        {
            to = captive.City;
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
                from = cAway(place) < cAway(from) ? place : from;
            if (from == to || cAway(from) > 8000.)
                continue;
        }
        const BattleRoad* pRoad = to < BattleRoad::kPlaces && to != from ? BattleRoad::Of(from, to) : nullptr;
        for (size_t place = 0; place < BattleRoad::kPlaces && !pRoad; ++place)
            pRoad = place == from ? nullptr : BattleRoad::Of(from, place);
        if (!pRoad)
            continue;
        double way = 0., closest = 1e9;
        for (double at = 0.; at < std::min(pRoad->GetLength(), 40000.); at += 500.)
        {
            const auto cOn = pRoad->At(at);
            if (const double cOff = std::hypot(cOn.X - pBody->At.X, cOn.Y - pBody->At.Y); cOff < closest)
            {
                closest = cOff;
                way = at;
            }
        }
        // The same spot for a while, else they'd set out anew every second
        const auto cGoal = pRoad->At(std::min((std::floor(way / 2500.) + 2.) * 2500., pRoad->GetLength()));
        walks[pBody->Id] = glm::vec3(static_cast<float>(cGoal.X), static_cast<float>(cGoal.Y), static_cast<float>(cGoal.Z));
    }
    m_world.ctx().at<ShackleService>().SetThiefWalks(std::move(walks), std::move(marks));
}

// Bound people whom a carriage or somebody's word brought to a place
void BattleService::Delivered(const std::vector<entt::entity>& acPeople, uint8_t aSide, size_t aPlace) noexcept
{
    if (aSide >= BattleSide::All().size() || aPlace >= BattleRoad::kPlaces)
        return;
    auto& shackles = m_world.ctx().at<ShackleService>();
    for (const auto cWho : acPeople)
    {
        // Somebody who attacked a player: into that city's jail for a day
        if (m_riding.erase(World::ToInteger(cWho)))
        {
            shackles.SendToJail(cWho, aPlace, 1);
            continue;
        }
        const auto cId = static_cast<uint32_t>(cWho);
        if (HeadDelivered(cId))
            continue;
        const auto body = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acSomeone) { return acSomeone.Id == cId && !acSomeone.IsDead; });
        if (body == m_everybody.end() || !body->Form)
            continue;
        const std::string cKey = KeyOf(body->Form);
        std::optional<uint8_t> leads;
        for (size_t i = 0; i < BattleLeader::All().size() && i < BattleSide::All().size(); ++i)
        {
            const BattleLeader& leader = BattleLeader::All()[i];
            if (body->Form == IdOf(leader.cpPlugin, leader.Id))
                leads = static_cast<uint8_t>(i);
        }
        std::string why;
        if (leads)
        {
            const size_t cJail = aPlace < BattleGround::All().size() ? aPlace : m_war.SeatOf(aSide);
            if (!m_war.CaptureLeader(*leads, aSide, cJail, cKey, why))
            {
                spdlog::info("War: {} isn't locked up, {}", cKey, why);
                continue;
            }
        }
        else
        {
            Captives::Captive person;
            person.Key = cKey;
            person.Is = Captives::Kind::kPerson;
            const auto cTheirs = SideOfBody(cId);
            if (cTheirs == std::optional<uint8_t>{aSide} || m_war.TakeOne(std::move(person), aPlace, aSide, cTheirs.value_or(aSide)) >= BattleRoad::kPlaces)
                continue;
        }
        shackles.Untie(cWho);
        SaveIn(1.);
    }
}

// It's decided: whoever gave up to the winner is a captive now, the others are free
void BattleService::Judge(uint8_t aCity, bool aHasFallen) noexcept
{
    const uint8_t cWinner = m_war.At(aCity).Owner;
    std::erase_if(m_yielded, [&](const auto& acEntry) {
        const auto& [number, yielded] = acEntry;
        if (yielded.City != aCity)
            return false;
        Captives::Captive soldier;
        soldier.Key = "captive" + std::to_string(number);
        soldier.Is = yielded.IsElite ? Captives::Kind::kElite : Captives::Kind::kSoldier;
        soldier.Side = yielded.Side;
        soldier.Holder = cWinner;
        soldier.Home = m_war.HomeOf(yielded.Side);
        if (yielded.IsAttacker == aHasFallen || yielded.Side == cWinner || m_war.LockUp(std::move(soldier), aCity) >= BattleRoad::kPlaces)
            m_war.GoHome(yielded.Side, 1.);
        return true;
    });
}

// ---- What the helper says --------------------------------------------------------------------------------------------------

void BattleService::ReportCaptives(Facts& aFacts) noexcept
{
    for (const War::HeldPlayer& held : m_war.GetHeld()) // players: login, city, jail or mine, who has them, their own side, seconds left
    {
        std::string name = held.Account; // the helper knows players who are here by their name in the game
        for (const Watcher& player : m_players)
        {
            if (player.pPlayer && m_world.GetWorldStoreService().AccountOf(player.pPlayer) == held.Account)
                name = player.Name;
        }
        aFacts.emplace("held", fmt::format("@{}\t{}\t{}\t{}\t{}\t{:.0f}", name, War::NameOf(held.Place), held.IsMine ? "mine" : "jail", held.Holder < BattleSide::All().size() ? BattleSide::All()[held.Holder].cpKey : "-", held.Side < BattleSide::All().size() ? BattleSide::All()[held.Side].cpKey : "-", held.Left));
    }
    const Captives& captives = m_war.GetCaptives();
    if (!captives.GetRules().IsOn)
        return;
    static constexpr const char* s_states[] = {"held", "follows", "walks", "led"};
    static constexpr const char* s_kinds[] = {"person", "trade", "soldier", "elite"};
    const auto& sides = BattleSide::All();
    aFacts.emplace("captives", "1");
    if (captives.GetRules().HasMarket)
    {
        // Lines for npcfate.py: what becomes of whom, and which player may say so
        aFacts.emplace("fates", "1");
        for (const Watcher& player : m_players)
        {
            if (const int cSide = m_table.SideOf(player.Account); cSide >= 0)
                aFacts.emplace("commands", fmt::format("@{}\t{}", player.Name, sides[cSide].cpKey));
        }
        for (const Captives::Captive& captive : captives.All())
        {
            const bool cIsSold = captive.How == Captives::State::kLed && captive.Paid > 0.;
            if ((captive.As == Captives::Fate::kNew && !cIsSold) || captive.How == Captives::State::kWalks || (!HasName(captive) && !BodyOf(captive)))
                continue;
            const char* cpWhat = cIsSold ? "sold" : captive.How == Captives::State::kLed ? "driven" : captive.Offer ? "market" : m_war.IsRecruited(captive.Key) ? "soldier" : Captives::NameOf(captive.As);
            aFacts.emplace("fate", fmt::format("{}\t{}\t{}\t{}\t{:.1f}\t{:.0f}\t{}\t{}", captive.Key, cpWhat, sides[captive.Holder].cpKey, War::NameOf(captive.City), captive.Waits / 24., captive.Paid, captive.Before < sides.size() ? sides[captive.Before].cpKey : "-", captive.By.empty() ? std::string("-") : "@" + captive.By));
        }
    }
    for (const Captives::Captive& captive : captives.All())
    {
        if (captive.As == Captives::Fate::kVillager) // no captive any more, only fate tells of them
            continue;
        const Someone* pBody = BodyOf(captive);
        if (!HasName(captive) && !pBody) // nobody can meet that one
            continue;
        aFacts.emplace("captive", fmt::format("{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{:.0f}", captive.Key, sides[captive.Holder].cpKey, War::NameOf(captive.City), s_states[static_cast<size_t>(captive.How)], captive.Player.empty() ? std::string("-") : captive.Player, captive.Home < BattleRoad::kPlaces ? War::NameOf(captive.Home) : "-", sides[captive.Side].cpKey,
                                              s_kinds[static_cast<size_t>(captive.Is)], !HasName(captive) ? fmt::format("temp{:x}", pBody->Id) : std::string("-"), captive.Since));
    }
    for (const auto& [who, city] : m_world.ctx().at<ShackleService>().JailedPeople())
    {
        if (const std::string cKey = KeyOf(who); !cKey.empty() && std::none_of(captives.All().begin(), captives.All().end(), [&](const Captives::Captive& acOne) { return acOne.Key == cKey; }))
            aFacts.emplace("lockedup", fmt::format("{}	{}", cKey, War::NameOf(city)));
    }
    for (const Someone& someone : m_everybody)
    {
        if (const auto it = m_yielded.find(someone.Tag.BaseId); someone.Tag.ModId == NotifySpawnEnemies::kCaptiveTag && it != m_yielded.end() && !someone.IsDead)
            aFacts.emplace("kneels", fmt::format("temp{:x}\t{}\t{}", someone.Id, sides[it->second.Side].cpKey, War::NameOf(it->second.City)));
    }
    for (size_t city = 0; city < CaptiveGround::All().size(); ++city)
    {
        const uint32_t cCount = captives.CountAt(city);
        if (!cCount)
            continue;
        std::map<uint8_t, uint32_t> soldiers; // of which sides, for people who only see some of them
        for (const Captives::Captive& captive : captives.All())
        {
            if (captive.City == city && captive.How == Captives::State::kHeld && !HasName(captive))
                ++soldiers[captive.Side];
        }
        std::string whose;
        for (const auto& [side, count] : soldiers)
            whose += fmt::format("{}{}:{}", whose.empty() ? "" : " ", sides[side].cpKey, count);
        aFacts.emplace("jail", fmt::format("{}\t{}\t{}\t{}\t{}\t{}", War::NameOf(city), sides[m_war.At(city).Owner].cpKey, cCount, Captives::RoomOf(city), CaptiveGround::All()[city].cpJail, whose.empty() ? "-" : whose));
    }
}

// Whoever is no soldier acts for the side that has the place, bandits and the like for nobody. (IsAskedAgain)
std::optional<uint8_t> BattleService::ActsFor(entt::entity aWho) const noexcept
{
    auto side = SideOfSoldier(aWho);
    const Someone cBy = See(aWho);
    for (size_t city = 0; !side && city < BattleGround::All().size(); ++city)
    {
        if (Flat(cBy.At, BattleGround::All()[city].Middle) < 3.f * BattleGround::All()[city].Reach)
            side = m_war.HolderOf(city);
    }
    return side;
}

// The answers are "yes" or "no" and why
void BattleService::HearOfCaptives(const std::vector<std::string>& acLine) noexcept
{
    const std::string& what = acLine[0];
    Captives& captives = m_war.GetCaptives();
    if (what == "mayTake")
    {
        const size_t cCity = BattleGround::Find(acLine[1]);
        if (cCity >= BattleGround::All().size())
            return;
        auto& people = m_mayTake[cCity];
        people.clear();
        std::istringstream keys(acLine.size() > 2 ? acLine[2] : std::string()); // nobody, when it's empty
        for (std::string key; keys >> key;)
        {
            // Whoever has learned a trade has a star
            const bool cHasTrade = key.ends_with('*');
            const auto cForm = FormOf(cHasTrade ? key.substr(0, key.size() - 1) : key);
            if (!cForm)
                continue;
            Captives::Captive person;
            person.Key = KeyOf(*cForm);
            person.Is = cHasTrade ? Captives::Kind::kTrade : Captives::Kind::kPerson;
            people.push_back(std::move(person));
        }
        return;
    }
    const auto cNumber = static_cast<uint32_t>(std::strtoul(acLine[1].c_str(), nullptr, 10));
    auto& answers = m_answers["caught"];
    if (answers.count(cNumber))
        return;
    const auto cAnswer = [&](const char* acpWhyNot) {
        answers[cNumber] = acpWhyNot ? std::string("\tno\t") + acpWhyNot : "\tyes";
        while (answers.size() > 60)
            answers.erase(answers.begin());
        if (acpWhyNot)
            spdlog::info("War: {} {} isn't possible, {}", what, acLine[2], acpWhyNot);
    };
    std::string player = acLine.back().starts_with('@') ? acLine.back().substr(1) : std::string();
    std::transform(player.begin(), player.end(), player.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
    if (what == "spares")
    {
        const auto cForm = acLine[2].starts_with("temp") ? std::nullopt : FormOf(acLine[2]);
        const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Name == player; });
        const auto cBody = cWatcher != m_players.end() && cWatcher->pPlayer ? cWatcher->pPlayer->GetCharacter() : std::nullopt;
        entt::entity by = acLine[2].starts_with("temp") ? static_cast<entt::entity>(static_cast<uint32_t>(std::strtoul(acLine[2].c_str() + 4, nullptr, 16))) : entt::entity{entt::null};
        for (const Someone& someone : m_everybody)
        {
            if (cForm && someone.Form == *cForm)
                by = static_cast<entt::entity>(someone.Id);
        }
        if (!cBody || !m_world.valid(by))
            return cAnswer("nobody is there");
        const auto side = ActsFor(by);
        if (!side)
            return cAnswer("they belong to no side");
        return cAnswer(m_world.ctx().at<ShackleService>().Arrest(*cBody, by, *side));
    }
    if (what == "yields")
    {
        const auto cEntity = static_cast<entt::entity>(acLine[2].starts_with("temp") ? static_cast<uint32_t>(std::strtoul(acLine[2].c_str() + 4, nullptr, 16)) : ~0u);
        const Someone cWho = m_world.valid(cEntity) ? See(cEntity) : Someone{};
        const auto cCity = cWho.IsSoldier ? CityOf(cWho) : std::nullopt;
        return cAnswer(cCity && Surrenders(cWho, *cCity, player) ? nullptr : "they fight on");
    }
    const std::string cKey = CaptiveOf(acLine[2]);
    const Captives::Captive* pCaptive = captives.Find(cKey);
    if (!pCaptive || pCaptive->How == Captives::State::kWalks)
        return cAnswer("they're no captive");
    if (what == "lets")
    {
        LetGo(cKey);
        return cAnswer(nullptr);
    }
    if (what == "frees")
    {
        // With "bound" at the end of it they stay a captive, whoever takes them along
        if (std::count_if(captives.All().begin(), captives.All().end(), [&](const Captives::Captive& acCaptive) { return acCaptive.How == Captives::State::kFollows && acCaptive.Player == player; }) >= kFollowers)
            return cAnswer("five are enough at once");
        if (pCaptive->How == Captives::State::kFollows && pCaptive->Player != player)
            return cAnswer("somebody else takes them along");
        const Someone* pBody = BodyOf(*pCaptive);
        const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Name == player; });
        if (pBody && cWatcher != m_players.end() && pCaptive->How != Captives::State::kFollows)
        {
            // Whether a guard sees it only their own game knows
            NotifyNpcTalk crime{};
            crime.ServerId = pBody->Id;
            crime.PlayerServerId = cWatcher->Id;
            crime.Action = "takes 100";
            cWatcher->pPlayer->Send(crime);
        }
        if (HasName(*pCaptive))
            m_world.ctx().at<NpcTalkService>().EndVisit(cKey, true, true);
        captives.Follow(cKey, player);
        m_alone[cKey] = Now();
        if (acLine[3] == "bound")
            m_bound.insert(cKey);
        else
            m_bound.erase(cKey);
        SaveIn(1.);
        return cAnswer(nullptr);
    }
    // They go to somebody else
    if (acLine.size() < 7)
        return cAnswer("nobody knows to whom");
    const size_t cSide = BattleSide::Find(acLine[3]), cCity = BattleGround::Find(acLine[4]);
    const double cGold = std::strtod(acLine[5].c_str(), nullptr);
    if (cSide >= BattleSide::All().size() || cCity >= BattleGround::All().size() || m_war.At(cCity).Owner != cSide || cGold < 0.)
        return cAnswer("they don't have that city");
    if (cGold > 0. && !(BattleSide::All()[cSide].Holds & BattleSide::kBuys))
        return cAnswer("they don't pay for people");
    double& chest = m_war.GetTreasury().Of(cSide).Chest;
    auto& bought = m_bought[static_cast<uint8_t>(cSide)];
    if (Now() - bought.first > 24. * 3600. / std::max(m_world.GetCalendarService().GetTimeScale(), 1.f))
        bought = {Now(), 0.};
    if (bought.second + cGold > (chest + bought.second) * kOfTheChest)
        return cAnswer("they don't have that much gold for it today");
    if (!captives.Hand(cKey, static_cast<uint8_t>(cSide), cCity))
        return cAnswer("there's no room for them");
    m_bound.erase(cKey);
    m_placed.erase(cKey);
    m_knownCaptives[cKey] = static_cast<uint8_t>(cSide);
    chest -= cGold; // whoever talked it over with the player hands it to them
    bought.second += cGold;
    spdlog::info("War: {} belongs to {} now, in {}, for {:.0f} gold", cKey, BattleSide::All()[cSide].cpName, War::NameOf(cCity), cGold);
    SaveIn(1.);
    cAnswer(nullptr);
}
