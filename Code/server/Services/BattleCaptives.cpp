#include <Services/BattleService.h>

#include <Services/CalendarService.h>
#include <Services/CaptiveGround.h>
#include <Services/NpcTalkService.h>
#include <Services/WorldMemoryService.h>

#include <Components.h>
#include <GameServer.h>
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
constexpr double kStarts = 8., kStops = 18.; // work, o'clock
constexpr double kToils = 120., kBegins = 6.; // seconds until they're told to go on, and after they came
constexpr float kAtTheirPlace = 200.f;
constexpr float kAroundThem = 900.f;
constexpr double kLastQuarter = 0.25;
constexpr uint32_t kTooMany = 3; // enemies around somebody who gives up
constexpr float kKeepsThem = 1400.f; // from their captain, as far as the shouts go: nobody gives up in front of him
constexpr double kGivesUp = 0.33, kBestGivesUp = 0.1;
constexpr uint32_t kFollowers = 5; // who go along with a player at once
constexpr double kOfTheChest = 0.25; // that a side pays for captives in a day at most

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
    return acCaptive.Is <= Captives::Kind::kTrade;
}

} // namespace

uint8_t BattleService::LooksOf(const Captives::Captive& acCaptive) noexcept
{
    return static_cast<uint8_t>(NumberOf(acCaptive.Key) % 4 | (acCaptive.Is == Captives::Kind::kElite ? BattleSide::kBetter : 0));
}

const CaptiveGround::Spot* BattleService::SpotOf(const Captives::Captive& acCaptive) noexcept
{
    if (acCaptive.City >= CaptiveGround::All().size())
        return nullptr;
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
    const float cHour = m_world.GetCalendarService().GetHour();
    if (cHour >= kStarts && cHour < kStops && cSlot < ground.Work.size())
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

// Under the sky, and away from everything that belongs to the city
bool BattleService::IsOut(size_t aCity, const Someone& acWho) const noexcept
{
    if (!acWho.World || aCity >= CaptiveGround::All().size())
        return false;
    const BattleGround& ground = BattleGround::All()[aCity];
    if (acWho.World != IdOf(kSkyrim, kTamriel))
        return acWho.World != IdOf(kSkyrim, ground.WorldId);
    const auto cIsFar = [&](const BattleGround::Point& acPoint) { return Flat(acWho.At, acPoint) > kFree; };
    const auto& work = CaptiveGround::All()[aCity].Work;
    return std::all_of(ground.Goals.begin(), ground.Goals.end(), cIsFar) && std::all_of(ground.Posts.begin(), ground.Posts.end(), cIsFar) && std::all_of(ground.Yard.begin(), ground.Yard.end(), cIsFar) && std::all_of(work.begin(), work.end(), [&](const CaptiveGround::Spot& acSpot) { return acSpot.CellId || cIsFar(acSpot.At); });
}

// ---- Every second ----------------------------------------------------------------------------------------------------------

void BattleService::KeepCaptives() noexcept
{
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
        const float cBeside = pSpot && pSpot->CellId ? 70.f * static_cast<float>(m_slots[captive.Key].second / CaptiveGround::All()[captive.City].Beds.size()) : 0.f;
        const glm::vec3 cAt = pSpot ? glm::vec3(static_cast<float>(pSpot->At.X) + cBeside, static_cast<float>(pSpot->At.Y), static_cast<float>(pSpot->At.Z)) : glm::vec3{};
        if (talk.Visit(captive.Key, captive.Key, pSpot && pSpot->CellId ? cPlace : std::string(), pSpot && !pSpot->CellId ? cPlace : std::string(), cAt, pSpot ? pSpot->Turn : 0.f))
            m_placed[captive.Key] = {captive.City, pSpot};
        else if (NpcTalkService::CanVisit() && !m_placed.count(captive.Key))
            gone.emplace_back(captive.Key, Captives::Reason::kFreed); // somebody needs them, or they're out with a player
    }
    for (const auto& [key, why] : gone)
        captives.Forget(key, why);

    for (const Captives::Release& release : m_war.TakeReleased())
    {
        m_war.OnArrestEnded(release.Who.Key, release.Why == Captives::Reason::kDied);
        if (HasName(release.Who))
            talk.EndVisit(release.Who.Key);
        m_placed.erase(release.Who.Key);
        m_slots.erase(release.Who.Key);
        m_knownCaptives.erase(release.Who.Key);
        AddFact("released", fmt::format("{}\t{}\t{}\t{}\t{}", release.Who.Key, sides[release.Who.Side].cpKey, sides[release.Who.Holder].cpKey, cPlaceName(release.Who.City), NameOf(release.Why)));
        spdlog::info("War: {} is no captive of {} any more, {}", release.Who.Key, sides[release.Who.Holder].cpName, NameOf(release.Why));
        SaveIn(1.);
    }
    WatchFollowers();
    ShowCaptives();
    PutToWork();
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
        if (cSlot >= work.size() || pSpot != &work[cSlot] || Flat(pBody->At, pSpot->At) > kAtTheirPlace || !IsWatched(*pBody, kWatches))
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
        const bool cBelongs = !cIsDouble && (pSpot ? pSpot->CellId ? !someone.World && someone.Cell == IdOf(kSkyrim, pSpot->CellId) : someone.World && Flat(someone.At, pSpot->At) < kNobodyLooks : pCaptive && pCaptive->How == Captives::State::kFollows);
        if (!someone.IsDead && !cBelongs && !m_yielded.count(someone.Tag.BaseId) && (cIsDouble || !IsWatched(someone, someone.Fought ? kLedAway : kNobodyLooks)) && m_world.valid(static_cast<entt::entity>(someone.Id)))
            TakeAway(someone.Id);
        else if (pCaptive)
            ++bodies[pCaptive->City];
    }
    std::erase_if(m_asked, [&](const auto& acAsked) { return Now() - acAsked.second > kComes; });
    for (const Captives::Captive& captive : captives.All())
    {
        const uint32_t cNumber = NumberOf(captive.Key);
        if (!cNumber || captive.How != Captives::State::kHeld || captive.City >= CaptiveGround::All().size() || bodies[captive.City] >= kAtOnce || m_asked.count(cNumber) || BodyOf(captive))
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
            isInSight = isInSight || cAway < kNobodyLooks;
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
    if (!pClash || !cWho || !m_war.GetRules().Prison.IsOn || !acWho.IsSoldier || acWho.IsDead || BattleSide::IsCaptain(acWho.Kind) || acWho.Kind == BattleSide::kLord || pClash->Before.count(acWho.Id) || pClash->Yielded >= m_war.GetRules().Prison.InBattle)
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
    spdlog::info("Battle: {:X}, one of the {} at {}, gives up{}", acWho.Id, BattleSide::All()[cWho->Side].cpMen, BattleGround::All()[aCity].cpName, acPlayer.empty() ? "" : " to " + acPlayer);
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
        const bool cIsAttacker = cSide == Battle::Side::kAttacker;
        const uint32_t cAll = cIsAttacker ? aClash.Fight.GetRules().Attackers : aClash.Fight.GetRules().Defenders;
        if (aClash.Fight.GetLeft(cSide) > cAll * kLastQuarter)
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
            if (cEnemies < kTooMany || cIsLed || it == m_everybody.end())
                continue;
            aClash.HasThought.insert(fighter.Id);
            if (luck(m_random) < ((it->Kind & ~BattleSide::kBetter) >= BattleSide::kElite ? kBestGivesUp : kGivesUp))
                Surrenders(*it, aClash.City, {});
        }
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
    const Captives& captives = m_war.GetCaptives();
    if (!captives.GetRules().IsOn)
        return;
    static constexpr const char* s_states[] = {"held", "follows", "walks", "led"};
    static constexpr const char* s_kinds[] = {"person", "trade", "soldier", "elite"};
    const auto& sides = BattleSide::All();
    aFacts.emplace("captives", "1");
    for (const Captives::Captive& captive : captives.All())
    {
        const Someone* pBody = BodyOf(captive);
        if (!HasName(captive) && !pBody) // nobody can meet that one
            continue;
        aFacts.emplace("captive", fmt::format("{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{:.0f}", captive.Key, sides[captive.Holder].cpKey, War::NameOf(captive.City), s_states[static_cast<size_t>(captive.How)], captive.Player.empty() ? std::string("-") : captive.Player, captive.Home < BattleRoad::kPlaces ? War::NameOf(captive.Home) : "-", sides[captive.Side].cpKey,
                                              s_kinds[static_cast<size_t>(captive.Is)], !HasName(captive) ? fmt::format("temp{:x}", pBody->Id) : std::string("-"), captive.Since));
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
            m_world.ctx().at<NpcTalkService>().EndVisit(cKey, true);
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
