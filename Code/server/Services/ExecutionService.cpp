#include <Services/ExecutionService.h>

#include <Components.h>
#include <GameServer.h>
#include <Services/BattleService.h>
#include <Services/CalendarService.h>
#include <Services/GoreService.h>
#include <Services/WorldStoreService.h>
#if __has_include(<Services/ShackleService.h>)
#include <Events/BondEndedEvent.h>
#include <Services/ShackleService.h>
#define HAS_SHACKLES 1
#else
#define HAS_SHACKLES 0
#endif
#include <World.h>

#include <Events/CharacterRemoveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/RequestExecution.h>
#include <Structs/BattleGround.h>
#include <Structs/BattleSide.h>
#include <Structs/GoreCuts.h>
#include <ChatMessageTypes.h>

#include <console/Setting.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <sstream>

extern Console::Setting<bool> bGore;
extern Console::Setting<uint32_t> uExecutions;
extern Console::Setting<uint32_t> uExecutionMinutes;

namespace
{
constexpr auto kStep = 200ms;
constexpr auto kLook = 2s, kTellAgain = 2s, kInviteAgain = 4s;
constexpr auto kGathersFor = 25s;   // at least, people have a way to go
constexpr auto kWaitsFor = 75s;     // after the hour, for whoever has the axe and whoever is first
constexpr double kAhead = 150.;     // seconds before the hour people begin to come
constexpr double kAtOnce = 100.;    // when it's to be as soon as possible
constexpr double kUnseenFor = 60.;  // seconds after the hour, then it happened without anybody
constexpr auto kOpens = 7s;         // the first words to the people
constexpr auto kReads = 6s;         // what for
constexpr auto kPleads = 7s;
constexpr auto kWalksFor = 45s;     // from the line to the block
constexpr auto kHeldUp = 14s;       // by somebody in the way
constexpr auto kFightFor = 8s;      // without a blow, then it's over
constexpr auto kStands = 3500ms;    // on their marks before it begins
constexpr auto kAxeFalls = 11367ms; // into the scene, as its sound has it
constexpr auto kTooLate = 9500ms;   // the axe is up
constexpr auto kSceneEnds = 8800ms; // after that
constexpr auto kPeopleGo = 14s;
constexpr uint8_t kMostFights = 3;
constexpr float kOnMark = 110.f, kCloseEnough = 700.f; // whoever is that near is put on their mark in the end
constexpr float kUses = 450.f;     // a player the block, and whoever they lead is around it
constexpr float kLed = 900.f;
constexpr float kSeesBlock = 5000.f; // somebody on a rope this near: it's put out
constexpr float kHears = 6000.f;   // people come from so far
constexpr float kLost = 9000.f;
constexpr float kWatched = 7000.f; // when no player is that near nobody has to play it
constexpr float kNowhere = 1e9f;
constexpr uint32_t kComrades = 1u << 28; // of tags with kCartTag, no cart has such a number
constexpr int kStirs = 45, kRescues = 25; // of a hundred times
constexpr float kComesFrom = 1800.f, kComesNearest = 1200.f, kComesFarthest = 5000.f; // that far from players, and from the block
constexpr auto kComeAgain = 12s;          // when none of them got there
constexpr auto kComradesLeave = 150s;
constexpr double kFrom = 9., kTo = 17.; // o'clock, by themselves
constexpr double kPerHead = 45.;        // seconds, roughly

// What they're told at the block. For a "you" and for a "they"
constexpr const char* kCrimes[] = {
    "killed prisoners who had laid down their weapons",
    "set fire to a farm with the people still inside",
    "robbed the dead before they were cold",
    "cut down a messenger who came with empty hands",
    "burned the grain of a whole village before the winter",
    "beat old folk for their last bit of gold",
    "drove families out into the cold and took their homes",
    "hanged a farmer who had nothing to hide",
};
constexpr const char* kPleas[] = {
    "Please! I only did what I was told!",
    "I threw my sword down! You said we'd live!",
    "I'll work. I'll dig, I'll carry, anything. Don't do this.",
    "Get it over with. My brothers will remember this day.",
    "Not like this. Not on my knees...",
    "It wasn't me! I swear by the Nine, I wasn't even there!",
    "Somebody! Anybody! Tell them to stop!",
    "Look at me when you do it.",
};
constexpr const char* kThanks[] = {"You mean it? I can go? Thank you... thank you!", "I won't forget this. As long as I live.", "Gods... I can feel my hands again. Thank you."};
constexpr const char* kShouts[] = {"Get on with it!", "Justice!", "They deserve worse than that.", "Keep the little ones away from this.", "Make them pay!", "I came all the way from the farms for this.", "Look at them. Not so brave now."};
constexpr const char* kCheers[] = {"That's one less of them!", "Did you see that?", "Good riddance!", "Divines, the sound it makes...", "Next!"};
constexpr const char* kBegging[] = {"Please, don't do it! Please!", "Let them live, I beg you!", "No... no, no..."};
constexpr const char* kProtesting[] = {"This is murder, and you all know it!", "They laid down their weapons! Where is your honor?", "Shame on you! Shame on all of you!"};
constexpr const char* kKnows[] = {"Wait! I know them! We grew up together!", "That's my sister's boy up there! Please!", "No! They carried my father home from the war!"};
constexpr const char* kStorming[] = {"Cut them loose!", "Nobody dies on that block today!", "Hold on! We're getting you out of here!"};
constexpr const char* kBlocking[] = {"You'll have to go through me!", "Not while I'm standing here!"};

bool IsTest() noexcept
{
    return uExecutions.value_as<uint32_t>() == 2;
}

const char* NameOf(size_t aCity) noexcept
{
    return aCity < BattleGround::All().size() ? BattleGround::All()[aCity].cpName : "?";
}

const char* MenOf(uint8_t aSide) noexcept
{
    return aSide < BattleSide::All().size() ? BattleSide::All()[aSide].cpMen : "enemy";
}

std::string Lower(const char* acpText, size_t aLength) noexcept
{
    std::string text(acpText, aLength);
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
    return text;
}

std::string AccountOf(const Player& acPlayer) noexcept
{
    return Lower(acPlayer.GetUsername().c_str(), acPlayer.GetUsername().size());
}
} // namespace

ExecutionService::ExecutionService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&ExecutionService::OnUpdate>(this);
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestExecution>>().connect<&ExecutionService::OnRequest>(this);
#if HAS_SHACKLES
    m_bondConnection = aDispatcher.sink<BondEndedEvent>().connect<&ExecutionService::OnBondEnded>(this);
#endif
}

GameId ExecutionService::IdOf(uint32_t aId) const noexcept
{
    uint32_t modId = 0;
    return WorldFiles::ModNameToId(m_world, "Skyrim.esm", modId) ? GameId(modId, aId) : GameId{};
}

bool ExecutionService::IsAlive(entt::entity aWho) const noexcept
{
    const auto* pCharacter = m_world.valid(aWho) ? m_world.try_get<CharacterComponent>(aWho) : nullptr;
    return pCharacter && !pCharacter->IsDead();
}

float ExecutionService::AwayFrom(entt::entity aWho, const ExecutionGround::Place& acPlace) const noexcept
{
    const auto* pAt = m_world.valid(aWho) ? m_world.try_get<MovementComponent>(aWho) : nullptr;
    const auto* pCell = pAt ? m_world.try_get<CellIdComponent>(aWho) : nullptr;
    if (!pCell || !pCell->WorldSpaceId)
        return kNowhere;
    const float cHigh = std::abs(pAt->Position.z - acPlace.Z);
    return std::hypot(pAt->Position.x - acPlace.X, pAt->Position.y - acPlace.Y) + (cHigh > 1500.f ? kNowhere : 0.f);
}

float ExecutionService::AwayFrom(entt::entity aWho, size_t aCity) const noexcept
{
    return aCity < ExecutionGround::All().size() ? AwayFrom(aWho, ExecutionGround::All()[aCity].Middle()) : kNowhere;
}

bool ExecutionService::IsPartOfOne(entt::entity aWho) const noexcept
{
    return std::any_of(m_shows.begin(), m_shows.end(), [&](const Show& acShow) {
        return acShow.Headsman == aWho || acShow.Warden == aWho || std::any_of(acShow.Line.begin(), acShow.Line.end(), [&](const One& acOne) { return acOne.Who == aWho; }) || std::any_of(acShow.Stirs.begin(), acShow.Stirs.end(), [&](const Stir& acStir) { return acStir.Who == aWho; });
    });
}

bool ExecutionService::IsSeen(size_t aCity) const noexcept
{
    const auto cPlayers = m_world.view<CharacterComponent, MovementComponent>();
    return std::any_of(cPlayers.begin(), cPlayers.end(), [&](entt::entity aWho) { return m_world.get<CharacterComponent>(aWho).IsPlayer() && AwayFrom(aWho, aCity) < kWatched; });
}

double ExecutionService::Days() const noexcept
{
    return m_world.GetCalendarService().GetDaysPassed();
}

double ExecutionService::Left(const Set& acSet) const noexcept
{
    return (acSet.At - Days()) * 86400. / std::max(m_world.GetCalendarService().GetTimeScale(), 1.f);
}

void ExecutionService::Say(Player& aPlayer, const std::string& acText) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.ChatMessage = acText.c_str();
    aPlayer.Send(chat);
}

void ExecutionService::SayAll(const std::string& acText) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.ChatMessage = acText.c_str();
    GameServer::Get()->SendToPlayers(chat);
}

void ExecutionService::Speak(entt::entity aWho, const std::string& acText) const noexcept
{
    if (!IsAlive(aWho) || m_world.get<CharacterComponent>(aWho).IsPlayer())
        return;
    // To whichever player is the closest, they'd look at somebody else of the people otherwise
    const auto& at = m_world.get<MovementComponent>(aWho).Position;
    entt::entity to{entt::null};
    float nearest = kNowhere;
    const auto cView = m_world.view<CharacterComponent, MovementComponent>();
    for (const auto cEntity : cView)
    {
        if (!cView.get<CharacterComponent>(cEntity).IsPlayer())
            continue;
        if (const float cFar = glm::distance(at, cView.get<MovementComponent>(cEntity).Position); cFar < nearest)
        {
            nearest = cFar;
            to = cEntity;
        }
    }
    if (nearest > kSeesBlock)
        return;
    NotifyNpcTalk talk{};
    talk.ServerId = World::ToInteger(aWho);
    talk.PlayerServerId = World::ToInteger(to);
    talk.Text = acText.c_str();
    GameServer::Get()->SendToPlayersInRange(talk, aWho);
}

std::string ExecutionService::WhyOf(const One& acOne, uint8_t, size_t) const noexcept
{
    return acOne.Side == kAnySide ? std::string("-") : std::string(kCrimes[acOne.Crime % std::size(kCrimes)]);
}

bool ExecutionService::MaySpare(const Show& acShow, const std::string& acAccount) const noexcept
{
    if (acAccount.empty())
        return false;
    return acShow.By == acAccount || (acShow.Side != kAnySide && m_world.ctx().at<BattleService>().CommandsFor(acAccount) == acShow.Side);
}

// ---- Who ---------------------------------------------------------------------------------------------------------------------

// One of the city's guards, the nearest one. If none is around, somebody who lives there takes the axe
entt::entity ExecutionService::FindGuard(const Show& acShow, bool aIsWarden) const noexcept
{
    const BattleGround& ground = BattleGround::All()[acShow.City];
    entt::entity best{entt::null};
    float nearest = kNowhere;
    const auto cView = m_world.view<FormIdComponent, CharacterComponent, MovementComponent>();
    for (const auto cEntity : cView)
    {
        const auto& character = cView.get<CharacterComponent>(cEntity);
        if (character.IsDead() || character.IsPlayer() || character.IsDragon() || character.IsMount() || acShow.NotThem.count(cEntity) || IsPartOfOne(cEntity) || acShow.Headsman == cEntity || acShow.Warden == cEntity)
            continue;
        if (std::any_of(acShow.Line.begin(), acShow.Line.end(), [&](const One& acOne) { return acOne.Who == cEntity; }))
            continue;
        const GameId& id = cView.get<FormIdComponent>(cEntity).Id;
        const bool cIsGuard = std::any_of(ground.Guards.begin(), ground.Guards.end(), [&](uint32_t aGuard) { return id == IdOf(aGuard); });
        const bool cLivesHere = !aIsWarden && std::any_of(ground.People.begin(), ground.People.end(), [&](const BattleGround::Person& acPerson) { return !acPerson.IsChild && id == IdOf(acPerson.Id); });
        if (!cIsGuard && !cLivesHere)
            continue;
        const float cFar = AwayFrom(cEntity, acShow.City) + (cIsGuard ? 0.f : 2.f * kHears);
        if (cFar < nearest && cFar < 3.f * kHears)
        {
            nearest = cFar;
            best = cEntity;
        }
    }
    return best;
}

// Whoever a player leads, close to the block, the nearest one first
std::vector<entt::entity> ExecutionService::LedBy(entt::entity aPlayer, size_t aCity) const noexcept
{
    std::vector<std::pair<float, entt::entity>> led;
#if HAS_SHACKLES
    const auto& shackles = m_world.ctx().at<ShackleService>();
    for (const auto cEntity : m_world.view<CharacterComponent, MovementComponent>())
    {
        const auto cHolder = shackles.HolderOf(cEntity);
        if (!cHolder || cHolder->Player != aPlayer || !IsAlive(cEntity) || IsPartOfOne(cEntity))
            continue;
        if (const float cFar = AwayFrom(cEntity, aCity); cFar < kLed)
            led.emplace_back(cFar, cEntity);
    }
#endif
    std::sort(led.begin(), led.end());
    std::vector<entt::entity> all;
    for (const auto& [away, who] : led)
        if (all.size() < ExecutionGround::kInLine)
            all.push_back(who);
    return all;
}

// Those who live there first, then whoever else is around. The game that has somebody says when it can't be them
void ExecutionService::Invite(Show& aShow) noexcept
{
    const BattleGround& ground = BattleGround::All()[aShow.City];
    aShow.Guests.resize(ExecutionGround::kOnlookers, entt::entity{entt::null});
    for (entt::entity& guest : aShow.Guests)
    {
        if (guest != entt::entity{entt::null} && (!IsAlive(guest) || guest == aShow.Headsman || guest == aShow.Warden || aShow.NotThem.count(guest) || AwayFrom(guest, aShow.City) > 2.f * kHears))
            guest = entt::null;
    }
    std::vector<std::pair<float, entt::entity>> people;
    const auto cView = m_world.view<FormIdComponent, CharacterComponent, MovementComponent>();
    for (const auto cEntity : cView)
    {
        const auto& character = cView.get<CharacterComponent>(cEntity);
        if (character.IsDead() || character.IsPlayer() || character.IsDragon() || character.IsMount() || character.IsPlayerSummon() || character.IsWeaponDrawn() || character.SpawnTag)
            continue;
        if (cEntity == aShow.Headsman || cEntity == aShow.Warden || aShow.NotThem.count(cEntity) || IsPartOfOne(cEntity) || std::any_of(aShow.Line.begin(), aShow.Line.end(), [&](const One& acOne) { return acOne.Who == cEntity; }) || std::any_of(m_shows.begin(), m_shows.end(), [&](const Show& acShow) { return std::find(acShow.Guests.begin(), acShow.Guests.end(), cEntity) != acShow.Guests.end(); }))
            continue;
#if HAS_SHACKLES
        if (m_world.ctx().at<ShackleService>().HolderOf(cEntity))
            continue;
#endif
        const float cFar = AwayFrom(cEntity, aShow.City);
        if (cFar > kHears)
            continue;
        const GameId& id = cView.get<FormIdComponent>(cEntity).Id;
        const auto cPerson = std::find_if(ground.People.begin(), ground.People.end(), [&](const BattleGround::Person& acPerson) { return id == IdOf(acPerson.Id); });
        if (cPerson != ground.People.end() && cPerson->IsChild)
            continue;
        people.emplace_back(cFar + (cPerson != ground.People.end() ? 0.f : kHears), cEntity);
    }
    std::sort(people.begin(), people.end());
    auto next = people.begin();
    for (entt::entity& guest : aShow.Guests)
    {
        if (guest != entt::entity{entt::null})
            continue;
        if (next == people.end())
            break;
        guest = next++->second;
        m_isChanged = true;
    }
}

// The captives of the war come out where nobody sees it, and everybody in the line has bound hands and is ours to walk
void ExecutionService::Bring(Show& aShow) noexcept
{
    auto& battles = m_world.ctx().at<BattleService>();
    const ExecutionGround& ground = ExecutionGround::All()[aShow.City];
    for (One& one : aShow.Line)
    {
        if (one.IsDead || one.IsFree)
            continue;
        if (!one.Key.empty() && !IsAlive(one.Who))
        {
            const auto cBody = battles.FindBody(one.Key);
            // Somebody at work outside the walls wouldn't get here on foot, they're brought anew
            if (cBody && IsAlive(static_cast<entt::entity>(*cBody)) && AwayFrom(static_cast<entt::entity>(*cBody), aShow.City) < 4500.f)
            {
                one.Who = static_cast<entt::entity>(*cBody);
                one.IsLent = one.IsTied = false;
                m_isChanged = true;
                spdlog::info("Execution: {} is {:X}", one.Key, *cBody);
            }
            else
                battles.Condemn(one.Key, aShow.City, static_cast<float>(ground.Line[0].X), static_cast<float>(ground.Line[0].Y), static_cast<float>(ground.Line[0].Z));
        }
#if HAS_SHACKLES
        if (!IsAlive(one.Who) || one.IsLent)
            continue;
        auto& shackles = m_world.ctx().at<ShackleService>();
        // First their hands are bound, and the next time they're ours to walk
        if (!shackles.HolderOf(one.Who))
            one.IsTied = shackles.Bind(one.Who, entt::null, aShow.Side);
        else
            one.IsLent = shackles.Hand(one.Who, true);
#endif
    }
}

// ---- Set for later -----------------------------------------------------------------------------------------------------------

const char* ExecutionService::Plan(uint8_t aSide, size_t aCity, uint8_t aOf, uint32_t aCount, int aHour, const std::string& acBy) noexcept
{
    if (!uExecutions.value_as<uint32_t>())
        return "Nobody is executed on this server.";
    if (aCity >= ExecutionGround::All().size() || aCity >= BattleGround::All().size() || aSide >= BattleSide::All().size() || !aCount || aHour > 23)
        return "That can't be done.";
    if (std::any_of(m_sets.begin(), m_sets.end(), [&](const Set& acSet) { return acSet.City == aCity; }) || std::any_of(m_shows.begin(), m_shows.end(), [&](const Show& acShow) { return acShow.City == aCity; }))
        return "There's an execution set in that city already.";
    Set set{};
    for (const auto& prisoner : m_world.ctx().at<BattleService>().PrisonersIn(aCity))
    {
        // Soldiers only. Whoever has a name has to be brought by somebody
        if (prisoner.Holder != aSide || prisoner.HasName || (aOf != kAnySide && prisoner.Side != aOf) || set.Who.size() >= std::min<size_t>(aCount, ExecutionGround::kInLine))
            continue;
        One one{};
        one.Id = ++m_lastId;
        one.Key = prisoner.Key;
        one.Side = prisoner.Side;
        one.Crime = static_cast<uint8_t>(std::hash<std::string>{}(prisoner.Key) % std::size(kCrimes));
        // Two of them in a row for the same thing sounds odd
        while (std::any_of(set.Who.begin(), set.Who.end(), [&](const One& acOne) { return acOne.Crime == one.Crime; }) && set.Who.size() < std::size(kCrimes))
            one.Crime = static_cast<uint8_t>((one.Crime + 1) % std::size(kCrimes));
        set.Who.push_back(std::move(one));
    }
    if (set.Who.empty())
        return "There are no such captives in that city.";
    const auto& calendar = m_world.GetCalendarService();
    const double cHour = calendar.GetHour();
    double hours = aHour < 0 ? kAtOnce * std::max(calendar.GetTimeScale(), 1.f) / 3600. : static_cast<double>(aHour) - cHour;
    if (hours <= 0.)
        hours += 24.;
    set.Id = ++m_lastId;
    set.Side = aSide;
    set.Of = std::all_of(set.Who.begin(), set.Who.end(), [&](const One& acOne) { return acOne.Side == set.Who[0].Side; }) ? set.Who[0].Side : kAnySide;
    set.City = aCity;
    set.At = Days() + hours / 24.;
    set.Hour = aHour < 0 ? static_cast<int>(std::floor(cHour + hours)) % 24 : aHour;
    set.By = acBy;
    const size_t cCount = set.Who.size();
    const std::string cWho = fmt::format("{} {}", cCount, set.Of == kAnySide ? std::string(cCount == 1 ? "captive" : "captives") : fmt::format("of {}", BattleSide::TheMen(set.Of)));
    SayAll(aHour < 0 ? fmt::format("In {}, {} will lose their heads on the block in a moment. The people are called to come and watch.", NameOf(aCity), cWho) : fmt::format("In {}, {} will lose their heads on the block at {} o'clock. The people are called to come and watch.", NameOf(aCity), cWho, aHour));
    spdlog::info("Execution: {} in {} at {} o'clock, in {:.0f} seconds, by {}", cWho, NameOf(aCity), set.Hour, Left(set), acBy.empty() ? "their leader" : acBy);
    m_sets.push_back(std::move(set));
    m_isChanged = true;
    return nullptr;
}

void ExecutionService::WatchPlans() noexcept
{
    auto& battles = m_world.ctx().at<BattleService>();
    std::erase_if(m_sets, [&](Set& aSet) {
        // Some flee, some are freed, and a city can fall
        const auto cHeld = battles.PrisonersIn(aSet.City);
        std::erase_if(aSet.Who, [&](const One& acOne) { return std::none_of(cHeld.begin(), cHeld.end(), [&](const auto& acPrisoner) { return acPrisoner.Key == acOne.Key && acPrisoner.Holder == aSet.Side; }); });
        if (aSet.Who.empty())
        {
            SayAll(fmt::format("There will be no execution in {}: nobody is left to stand on the block.", NameOf(aSet.City)));
            return true;
        }
        const double cLeft = Left(aSet);
        if (cLeft > kAhead)
            return false;
        if (IsSeen(aSet.City))
        {
            Show show{};
            show.Id = aSet.Id;
            show.City = aSet.City;
            show.Side = aSet.Side;
            show.By = aSet.By;
            show.Line = aSet.Who;
            show.Starts = Clock::now() + std::max<Clock::duration>(kGathersFor, std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(cLeft)));
            const char* pWhy = Begin(std::move(show));
            if (pWhy && !aSet.Told)
            {
                aSet.Told = 1;
                spdlog::info("Execution: {} has to wait, {}", NameOf(aSet.City), pWhy);
            }
            return !pWhy;
        }
        if (cLeft > -kUnseenFor)
            return false;
        SayAll(fmt::format("In {}, {} lost {} on the block. None of you was there to see it.", NameOf(aSet.City), aSet.Of == kAnySide ? fmt::format("{} captives", aSet.Who.size()) : fmt::format("{} of {}", aSet.Who.size(), BattleSide::TheMen(aSet.Of)), aSet.Who.size() == 1 ? "their head" : "their heads"));
        for (const One& one : aSet.Who)
            battles.CarryOut(one.Key);
        return true;
    });
}

std::vector<ExecutionService::Listed> ExecutionService::List() const noexcept
{
    std::vector<Listed> all;
    const auto cAdd = [&](Listed aListed, const std::vector<One>& acWho) {
        for (const One& one : acWho)
        {
            if (one.IsDead || one.IsFree)
                continue;
            ++aListed.Count;
            aListed.Of = aListed.Count == 1 || aListed.Of == one.Side ? one.Side : kAnySide;
            aListed.Who.push_back({one.Id, one.Side, WhyOf(one, aListed.Side, aListed.City)});
        }
        all.push_back(std::move(aListed));
    };
    for (const Set& set : m_sets)
        cAdd({set.Id, set.Side, set.City, kAnySide, 0, set.Hour, static_cast<uint32_t>(std::max(Left(set), 0.)), 0, 0, {}}, set.Who);
    const auto cNow = Clock::now();
    for (const Show& show : m_shows)
    {
        if (show.Is >= NotifyExecution::kLeave)
            continue;
        const auto cLeft = std::chrono::duration_cast<std::chrono::seconds>(show.Starts - cNow).count();
        cAdd({show.Id, show.Side, show.City, kAnySide, 0, static_cast<int>(m_world.GetCalendarService().GetHour()), static_cast<uint32_t>(std::max<int64_t>(cLeft, 0)), static_cast<uint32_t>(std::count_if(show.Guests.begin(), show.Guests.end(), [&](entt::entity aWho) { return IsAlive(aWho); })), static_cast<uint8_t>(show.Is == NotifyExecution::kGather ? 1 : 2), {}}, show.Line);
    }
    return all;
}

bool ExecutionService::Spare(uint32_t aId, uint8_t aSide, const std::string& acBy) noexcept
{
    for (Show& show : m_shows)
    {
        if (show.Side != aSide || show.Is >= NotifyExecution::kLeave)
            continue;
        if (show.Id == aId)
        {
            for (One& one : show.Line)
                Free(show, one, acBy.c_str());
            return true;
        }
        for (One& one : show.Line)
        {
            if (one.Id != aId)
                continue;
            Free(show, one, acBy.c_str());
            return one.IsFree;
        }
    }
    for (Set& set : m_sets)
    {
        if (set.Side != aSide || (set.Id != aId && std::none_of(set.Who.begin(), set.Who.end(), [&](const One& acOne) { return acOne.Id == aId; })))
            continue;
        // They stay captives, only their heads stay on too
        if (set.Id == aId)
            set.Who.clear();
        else
            std::erase_if(set.Who, [&](const One& acOne) { return acOne.Id == aId; });
        spdlog::info("Execution: {} spares {} in {}", acBy, aId, NameOf(set.City));
        return true;
    }
    return false;
}

// ---- From the first step to the last -----------------------------------------------------------------------------------------

const char* ExecutionService::Order(const std::vector<entt::entity>& acWho, entt::entity aBy, size_t aCity) noexcept
{
    if (aCity >= ExecutionGround::All().size() || aCity >= BattleGround::All().size() || acWho.empty())
        return "That can't be done.";
    const BattleGround& ground = BattleGround::All()[aCity];
    Show show{};
    show.Id = ++m_lastId;
    show.City = aCity;
    show.IsByPlayer = IsAlive(aBy) && m_world.get<CharacterComponent>(aBy).IsPlayer();
    show.Headsman = aBy;
    if (const auto* pOwner = show.IsByPlayer ? m_world.try_get<OwnerComponent>(aBy) : nullptr; pOwner && pOwner->GetOwner())
        show.By = AccountOf(*pOwner->GetOwner());
    const char* pWhy = "That can't be done.";
    for (const auto cWho : acWho)
    {
        if (!IsAlive(cWho) || cWho == aBy || show.Line.size() >= ExecutionGround::kInLine)
            continue;
        const auto& character = m_world.get<CharacterComponent>(cWho);
        const auto* pForm = m_world.try_get<FormIdComponent>(cWho);
        if (character.IsDragon() || character.IsMount() || (pForm && std::any_of(ground.People.begin(), ground.People.end(), [&](const BattleGround::Person& acPerson) { return acPerson.IsChild && pForm->Id == IdOf(acPerson.Id); })))
            pWhy = "Not them.";
        else if (pForm && !character.IsPlayer() && m_world.GetWorldStoreService().IsInQuest(pForm->Id))
            pWhy = "Somebody's quest needs them, they have to live.";
        else if (IsPartOfOne(cWho))
            pWhy = "The block is being used.";
        else if (AwayFrom(cWho, aCity) > kLost)
            pWhy = "They're too far away from the block.";
        else
        {
            One one{};
            one.Id = ++m_lastId;
            one.Who = cWho;
            one.Side = m_world.ctx().at<BattleService>().SideOfBody(World::ToInteger(cWho)).value_or(kAnySide);
            one.Crime = static_cast<uint8_t>(World::ToInteger(cWho) % std::size(kCrimes));
            show.Line.push_back(std::move(one));
        }
    }
    if (show.Line.empty())
        return pWhy;
    show.Starts = Clock::now() + kGathersFor;
    return Begin(std::move(show));
}

const char* ExecutionService::Begin(Show aShow) noexcept
{
    if (!uExecutions.value_as<uint32_t>())
        return "Nobody is executed on this server.";
    if (m_world.ctx().at<BattleService>().IsFoughtOver(aShow.City))
        return "Not while there's a battle.";
    if (std::any_of(m_shows.begin(), m_shows.end(), [&](const Show& acShow) { return acShow.City == aShow.City; }))
        return "The block is being used.";
    if (!IsAlive(aShow.Headsman))
        aShow.Headsman = FindGuard(aShow, false);
    if (!IsAlive(aShow.Headsman))
        return "There's nobody who would hold the axe.";
    aShow.Warden = FindGuard(aShow, true);
    aShow.Began = aShow.Since = Clock::now();
    Bring(aShow);
    Invite(aShow);
    spdlog::info("Execution: {} in the line in {}, {:X} has the axe{}, {:X} reads", aShow.Line.size(), NameOf(aShow.City), World::ToInteger(aShow.Headsman), aShow.IsByPlayer ? ", a player" : "", IsAlive(aShow.Warden) ? World::ToInteger(aShow.Warden) : 0);
    m_shows.push_back(std::move(aShow));
    m_isChanged = true;
    return nullptr;
}

void ExecutionService::Go(Show& aShow, Phase aPhase, Clock::time_point aNow) noexcept
{
    aShow.Is = aPhase;
    aShow.Since = aNow;
    m_isChanged = true;
    spdlog::info("Execution: {}, now {}, number {} of the line", NameOf(aShow.City), static_cast<uint32_t>(aPhase), aShow.Now);
}

void ExecutionService::CallOff(size_t aCity, const char* acpWhy) noexcept
{
    auto& battles = m_world.ctx().at<BattleService>();
    for (Show& show : m_shows)
    {
        if (show.City != aCity || show.Is >= NotifyExecution::kLeave)
            continue;
        spdlog::info("Execution: {} is called off, {}", NameOf(aCity), acpWhy);
        for (One& one : show.Line)
        {
            if (one.IsDead || one.IsFree)
                continue;
#if HAS_SHACKLES
            if (std::exchange(one.IsLent, false) && m_world.valid(one.Who))
                m_world.ctx().at<ShackleService>().Hand(one.Who, false);
            if (std::exchange(one.IsTied, false) && m_world.valid(one.Who))
                m_world.ctx().at<ShackleService>().Untie(one.Who);
#endif
            if (!one.Key.empty())
                battles.Reprieve(one.Key, false);
        }
        Go(show, NotifyExecution::kCalledOff, Clock::now());
    }
}

void ExecutionService::Free(Show& aShow, One& aOne, const char* acpWhy) noexcept
{
    const auto cNow = Clock::now();
    const bool cIsNext = aShow.Next() == &aOne;
    if (aOne.IsDead || aOne.IsFree || aShow.Is >= NotifyExecution::kLeave || (cIsNext && (aShow.Is == NotifyExecution::kBlow || (aShow.Is == NotifyExecution::kChop && cNow - aShow.Since > kTooLate))))
        return;
    aOne.IsFree = true; // before the ropes come off, OnBondEnded hears of it
    spdlog::info("Execution: {:X} in {} goes free, {}", m_world.valid(aOne.Who) ? World::ToInteger(aOne.Who) : 0, NameOf(aShow.City), acpWhy);
#if HAS_SHACKLES
    if (m_world.valid(aOne.Who))
    {
        auto& shackles = m_world.ctx().at<ShackleService>();
        if (std::exchange(aOne.IsLent, false))
            shackles.Hand(aOne.Who, false);
        if (shackles.HolderOf(aOne.Who))
            shackles.Untie(aOne.Who);
    }
#endif
    if (!aOne.Key.empty())
        m_world.ctx().at<BattleService>().Reprieve(aOne.Key, true);
    Speak(aOne.Who, kThanks[aOne.Id % std::size(kThanks)]);
    m_isChanged = true;
    // With the axe in the air it comes down on the empty block, the next one waits for that
    if (cIsNext && (aShow.Is == NotifyExecution::kRead || aShow.Is == NotifyExecution::kReady))
        GoOn(aShow, cNow);
}

// Whoever is next and still there, or everybody goes home
void ExecutionService::GoOn(Show& aShow, Clock::time_point aNow) noexcept
{
    for (aShow.Now = 0; aShow.Now < aShow.Line.size(); ++aShow.Now)
    {
        const One& one = aShow.Line[aShow.Now];
        if (!one.IsDead && !one.IsFree && IsAlive(one.Who) && AwayFrom(one.Who, aShow.City) < kLost)
            break;
    }
    if (aShow.Now < aShow.Line.size())
    {
        // Their own side hears of it, sometimes
        if (aShow.Is == NotifyExecution::kGather && aShow.RescueAt == Clock::time_point{} && !aShow.IsByPlayer && aShow.Line[aShow.Now].Side != kAnySide && std::uniform_int_distribution<int>(0, 99)(m_random) < kRescues)
            aShow.RescueAt = aNow + std::chrono::seconds(std::uniform_int_distribution<int>(12, 45)(m_random));
        aShow.Said = aShow.Done || std::any_of(aShow.Line.begin(), aShow.Line.end(), [](const One& acOne) { return acOne.IsFree; }) ? 1 : 0;
        aShow.HeldUntil = {};
        return Go(aShow, NotifyExecution::kRead, aNow);
    }
    const auto cFree = std::count_if(aShow.Line.begin(), aShow.Line.end(), [](const One& acOne) { return acOne.IsFree; });
    SayAll(fmt::format("In {}, {} lost their {} on the block{}.", NameOf(aShow.City), aShow.Done == 0 ? std::string("nobody") : std::to_string(aShow.Done), aShow.Done > 1 ? "heads" : "head", cFree ? fmt::format(" and {} went free", cFree) : std::string()));
    for (One& one : aShow.Line) // who never got there
        if (!one.IsDead && !one.IsFree && !one.Key.empty())
            m_world.ctx().at<BattleService>().Reprieve(one.Key, false);
    Go(aShow, NotifyExecution::kLeave, aNow);
}

void ExecutionService::Blow(Show& aShow) noexcept
{
    One* pOne = aShow.Next();
    if (!pOne || pOne->IsFree)
        return;
    pOne->IsDead = true;
    pOne->IsLent = false; // dying ends the bond
    ++aShow.Done;
    // The axe comes from the right of whoever kneels, the head falls forward
    const float cTurn = ExecutionGround::All()[aShow.City].Turn;
    const auto cWay = static_cast<uint8_t>(static_cast<int>(std::lround(cTurn / 6.2831853f * 256.f)) & 0xFF);
    if (bGore)
        m_world.ctx().at<GoreService>().Cut(pOne->Who, GoreCut::Bit(GoreCut::kHead), cWay, 40);
}

void ExecutionService::Gather(Show& aShow, Clock::time_point aNow) noexcept
{
    if (aNow >= aShow.NextGuests)
    {
        aShow.NextGuests = aNow + kInviteAgain;
        Invite(aShow);
        Bring(aShow);
        if (!IsAlive(aShow.Warden))
            aShow.Warden = FindGuard(aShow, true);
    }
    if (std::all_of(aShow.Line.begin(), aShow.Line.end(), [](const One& acOne) { return acOne.IsFree || acOne.IsDead; }))
        return GoOn(aShow, aNow);
    if (aNow < aShow.Starts)
        return;
    const ExecutionGround& ground = ExecutionGround::All()[aShow.City];
    const float cHeadsman = AwayFrom(aShow.Headsman, ground.At(ExecutionGround::kHeadsman));
    const bool cIsLate = aNow - aShow.Starts > kWaitsFor;
    const bool cHasHeadsman = cHeadsman < (aShow.IsByPlayer ? kUses : cIsLate ? kCloseEnough : kOnMark);
    // The first one in the line stands there, or it's late and one of them does
    const auto cIsThere = [&](const One& acOne) { return !acOne.IsFree && IsAlive(acOne.Who) && AwayFrom(acOne.Who, aShow.City) < kCloseEnough; };
    const bool cHasFirst = !aShow.Line.empty() && cIsThere(aShow.Line[0]);
    if (cHasHeadsman && (cHasFirst || (cIsLate && std::any_of(aShow.Line.begin(), aShow.Line.end(), cIsThere))))
    {
        // Whoever was to read them out is still on the way: the headsman does it
        if (IsAlive(aShow.Warden) && AwayFrom(aShow.Warden, ground.At(ExecutionGround::kWarden)) > kCloseEnough)
        {
            aShow.Warden = entt::null;
            m_isChanged = true;
        }
        return GoOn(aShow, aNow);
    }
    if (cIsLate)
        CallOff(aShow.City, "they didn't get there");
}

void ExecutionService::ReadOut(Show& aShow, Clock::time_point aNow) noexcept
{
    const One& one = *aShow.Next();
    const auto cFor = aNow - aShow.Since;
    const auto cReader = IsAlive(aShow.Warden) ? aShow.Warden : aShow.Headsman;
    const bool cIsOnMark = AwayFrom(one.Who, ExecutionGround::All()[aShow.City].At(ExecutionGround::kVictim)) < (m_world.get<CharacterComponent>(one.Who).IsPlayer() ? kUses : kOnMark);
    const auto cNext = [&]() { ++aShow.Said; aShow.Since = aNow; m_isChanged = true; };
    switch (aShow.Said)
    {
    case 0: // to the people
        if (cFor < 1s)
            return;
        if (aShow.Side != kAnySide)
            Speak(cReader, fmt::format("People of {}! {} here before you, taken with a weapon in their hands. Hear what they did, and see what comes of it.", NameOf(aShow.City), aShow.Line.size() == 1 ? std::string("One enemy stands") : fmt::format("{} of {} stand", aShow.Line.size(), BattleSide::TheMen(one.Side))));
        else
            Speak(cReader, fmt::format("People of {}! Somebody dies here today. If anybody has a word to say for them, now is the time.", NameOf(aShow.City)));
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            const auto cMe = pPlayer->GetCharacter();
            if (cMe && m_world.valid(*cMe) && !aShow.IsByPlayer && MaySpare(aShow, AccountOf(*pPlayer)) && AwayFrom(*cMe, aShow.City) < kWatched)
                Say(*pPlayer, "It's up to you: press E on one of them to let them live, or say that they're pardoned.");
        }
        return cNext();
    case 1: // to the next one
        if (cFor < (aShow.Done || aShow.Now ? 1s : kOpens))
            return;
        if (one.Side != kAnySide)
            Speak(cReader, fmt::format("You there, of {}. You {}. For that you lose your head.", BattleSide::TheMen(one.Side), WhyOf(one, aShow.Side, aShow.City)));
        else
            Speak(cReader, "You. To the block.");
        WhoKnowsThem(aShow);
        return cNext();
    case 2: // who walks up, and has something to say about it
        if (cFor < kReads || (!cIsOnMark && cFor < kWalksFor))
            return;
        if (!cIsOnMark && AwayFrom(one.Who, aShow.City) > kCloseEnough)
        {
            spdlog::info("Execution: {:X} doesn't get to the block", World::ToInteger(one.Who));
            One& gone = *aShow.Next();
            gone.IsDead = true; // for this here
            if (!gone.Key.empty())
                m_world.ctx().at<BattleService>().Reprieve(gone.Key, false);
            return GoOn(aShow, aNow);
        }
        Speak(one.Who, kPleas[one.Id % std::size(kPleas)]);
        for (Stir& stir : aShow.Stirs)
        {
            if (stir.Does != NotifyExecution::kBlocks || !IsAlive(stir.Who))
                continue;
            aShow.HeldUntil = aNow + kHeldUp;
            stir.NextWord = aNow + 2s;
        }
        return cNext();
    default:
        if (cFor < kPleads || aNow < aShow.HeldUntil)
        {
            if (aShow.Said == 3 && aShow.HeldUntil > aNow && cFor > 6s)
            {
                aShow.Said = 4;
                Speak(cReader, "Out of the way, or you kneel there next.");
            }
            return;
        }
        // They're pushed back, and can only shout now
        for (Stir& stir : aShow.Stirs)
            if (stir.Does == NotifyExecution::kBlocks)
                stir.Does = NotifyExecution::kProtests;
        return Go(aShow, NotifyExecution::kReady, aNow);
    }
}

// The people, and those who can't just watch
void ExecutionService::Shout(Show& aShow, Clock::time_point aNow) noexcept
{
    std::uniform_int_distribution<int> dice(0, 1000);
    const auto cPick = [&](const auto& acLines) { return acLines[static_cast<size_t>(dice(m_random)) % std::size(acLines)]; };
    std::erase_if(aShow.Stirs, [&](const Stir& acStir) { return !IsAlive(acStir.Who) || AwayFrom(acStir.Who, aShow.City) > kHears; });
    if (aShow.Is < NotifyExecution::kRead || aShow.Is > NotifyExecution::kBlow)
        return;
    for (Stir& stir : aShow.Stirs)
    {
        if (aNow < stir.NextWord)
            continue;
        stir.NextWord = aNow + std::chrono::milliseconds(9000 + dice(m_random) * 5);
        Speak(stir.Who, stir.Does == NotifyExecution::kAttacks ? cPick(kStorming) : stir.Does == NotifyExecution::kBegs ? cPick(kBegging) : stir.Does == NotifyExecution::kBlocks ? cPick(kBlocking) : cPick(kProtesting));
    }
    if (aNow < aShow.NextShout || aShow.Guests.empty())
        return;
    aShow.NextShout = aNow + std::chrono::milliseconds(5000 + dice(m_random) * 4);
    const auto cWho = aShow.Guests[static_cast<size_t>(dice(m_random)) % aShow.Guests.size()];
    if (IsAlive(cWho) && AwayFrom(cWho, aShow.City) < kCloseEnough)
        Speak(cWho, aShow.Is == NotifyExecution::kBlow ? cPick(kCheers) : cPick(kShouts));
}

void ExecutionService::AddStir(Show& aShow, entt::entity aWho, uint8_t aHow) noexcept
{
    if (!IsAlive(aWho) || m_world.get<CharacterComponent>(aWho).IsPlayer() || IsPartOfOne(aWho) || aShow.Stirs.size() >= NotifyExecution::kMostStirred || aShow.Is >= NotifyExecution::kLeave || AwayFrom(aWho, aShow.City) > kHears)
        return;
    std::replace(aShow.Guests.begin(), aShow.Guests.end(), aWho, entt::entity{entt::null});
    const auto cNow = Clock::now();
    aShow.Stirs.push_back({aWho, aHow, cNow, cNow + 6s});
    m_isChanged = true;
    spdlog::info("Execution: {:X} can't just watch in {}, {}", World::ToInteger(aWho), NameOf(aShow.City), aHow);
}

// Those who live in the city have friends everywhere. The helper knows better who they are, when it's there
void ExecutionService::WhoKnowsThem(Show& aShow) noexcept
{
    if (std::exchange(aShow.HasStirred, true) || !aShow.Stirs.empty())
        return;
    std::uniform_int_distribution<int> dice(0, 99);
    if (dice(m_random) >= kStirs)
        return;
    const BattleGround& ground = BattleGround::All()[aShow.City];
    std::vector<entt::entity> all;
    for (const auto cGuest : aShow.Guests)
    {
        const auto* pForm = IsAlive(cGuest) ? m_world.try_get<FormIdComponent>(cGuest) : nullptr;
        const GameId cId = pForm ? pForm->Id : GameId{};
        if (pForm && AwayFrom(cGuest, aShow.City) < kCloseEnough && std::any_of(ground.People.begin(), ground.People.end(), [&](const BattleGround::Person& acPerson) { return !acPerson.IsChild && cId == IdOf(acPerson.Id); }))
            all.push_back(cGuest);
    }
    if (all.empty())
        return;
    const auto cWho = all[static_cast<size_t>(dice(m_random)) % all.size()];
    const int cRoll = dice(m_random);
    Speak(cWho, kKnows[static_cast<size_t>(dice(m_random)) % std::size(kKnows)]);
    AddStir(aShow, cWho, cRoll < 40 ? NotifyExecution::kBegs : cRoll < 70 ? NotifyExecution::kProtests : NotifyExecution::kBlocks);
}

// They come from the doors and the gate, where no player stands, and go for the axe
void ExecutionService::Rescue(Show& aShow, Clock::time_point aNow) noexcept
{
    if (aShow.RescueAt == Clock::time_point{} || aNow < aShow.RescueAt || aShow.Is >= NotifyExecution::kLeave)
        return;
    const GameId cTag(NotifySpawnEnemies::kCartTag, kComrades | (aShow.Id & (kComrades - 1)));
    bool isAny = false;
    std::vector<entt::entity> come;
    for (const auto cEntity : m_world.view<CharacterComponent, MovementComponent>())
    {
        if (m_world.get<CharacterComponent>(cEntity).SpawnTag != cTag)
            continue;
        isAny = true;
        if (IsAlive(cEntity) && !IsPartOfOne(cEntity))
            come.push_back(cEntity);
    }
    for (const auto cEntity : come)
        AddStir(aShow, cEntity, NotifyExecution::kAttacks);
    if (isAny)
    {
        aShow.RescueAt = aNow + 1s; // the others are on their way
        return;
    }
    const One* pOne = aShow.Next();
    const auto* pCell = m_world.valid(aShow.Headsman) ? m_world.try_get<CellIdComponent>(aShow.Headsman) : nullptr;
    if (aShow.Comrades >= 2 || !pOne || pOne->Side >= BattleSide::All().size() || !pCell || !pCell->WorldSpaceId)
    {
        aShow.RescueAt = {};
        return;
    }
    ++aShow.Comrades;
    aShow.RescueAt = aNow + kComeAgain;
    // The game of whoever is the closest has them
    Player* pNearest = nullptr;
    float nearest = kWatched;
    std::vector<glm::vec3> players;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cMe = pPlayer->GetCharacter();
        const auto* pAt = cMe && m_world.valid(*cMe) ? m_world.try_get<MovementComponent>(*cMe) : nullptr;
        if (!pAt)
            continue;
        players.push_back(pAt->Position);
        const auto* pTheirs = m_world.try_get<CellIdComponent>(*cMe);
        if (const float cFar = AwayFrom(*cMe, aShow.City); cFar < nearest && pTheirs && pTheirs->WorldSpaceId == pCell->WorldSpaceId)
        {
            nearest = cFar;
            pNearest = pPlayer;
        }
    }
    const BattleGround& ground = BattleGround::All()[aShow.City];
    const auto cMiddle = ExecutionGround::All()[aShow.City].Middle();
    const BattleGround::Point* pFrom = nullptr;
    float best = kComesFarthest;
    const auto cLookAt = [&](const BattleGround::Point& acPoint) {
        const glm::vec3 cAt(static_cast<float>(acPoint.X), static_cast<float>(acPoint.Y), static_cast<float>(acPoint.Z));
        const float cFar = std::hypot(cAt.x - cMiddle.X, cAt.y - cMiddle.Y);
        if (cFar < kComesNearest || cFar >= best || std::any_of(players.begin(), players.end(), [&](const glm::vec3& acPlayer) { return glm::distance(acPlayer, cAt) < kComesFrom; }))
            return;
        best = cFar;
        pFrom = &acPoint;
    };
    for (const auto& point : ground.Yard)
        cLookAt(point);
    for (const auto& person : ground.People)
        cLookAt(person.Door);
    uint32_t battles = 0;
    if (!pNearest || !pFrom || !WorldFiles::ModNameToId(m_world, "TogetherBattles.esp", battles))
        return;
    NotifySpawnEnemies notify{};
    notify.Tag = cTag;
    notify.WorldSpaceId = pCell->WorldSpaceId;
    notify.Position = glm::vec3(static_cast<float>(pFrom->X), static_cast<float>(pFrom->Y), static_cast<float>(pFrom->Z));
    const uint32_t cCount = std::uniform_int_distribution<uint32_t>(2, 4)(m_random);
    for (uint32_t i = 0; i < cCount; ++i)
        notify.Members.push_back({GameId(battles, BattleSide::IdOf(pOne->Side, BattleSide::kRaider, BattleSide::KindOf(m_random(), false))), 1, false});
    pNearest->Send(notify);
    spdlog::info("Execution: {} {} come to {} to free their own, from {} {}, {:.0f} away", cCount, MenOf(pOne->Side), NameOf(aShow.City), pFrom->X, pFrom->Y, best);
}

// When it's over nobody sees them go
void ExecutionService::SendComradesHome() noexcept
{
    const auto cNow = Clock::now();
    std::vector<uint32_t> gone;
    std::map<uint32_t, Clock::time_point> comrades;
    const auto cPlayers = m_world.view<CharacterComponent, MovementComponent>();
    for (const auto cEntity : cPlayers)
    {
        const GameId cTag = cPlayers.get<CharacterComponent>(cEntity).SpawnTag;
        if (cTag.ModId != NotifySpawnEnemies::kCartTag || cTag.BaseId >> 28 != 1 || std::any_of(m_shows.begin(), m_shows.end(), [&](const Show& acShow) { return (acShow.Id & (kComrades - 1)) == (cTag.BaseId & (kComrades - 1)); }))
            continue;
        const uint32_t cId = World::ToInteger(cEntity);
        const auto it = m_comrades.find(cId);
        const auto cSince = it == m_comrades.end() ? cNow : it->second;
        const auto& at = cPlayers.get<MovementComponent>(cEntity).Position;
        const bool cIsWatched = std::any_of(cPlayers.begin(), cPlayers.end(), [&](entt::entity aWho) { return cPlayers.get<CharacterComponent>(aWho).IsPlayer() && glm::distance(cPlayers.get<MovementComponent>(aWho).Position, at) < kSeesBlock; });
        if (!cIsWatched || cNow - cSince > kComradesLeave)
            gone.push_back(cId);
        else
            comrades.emplace(cId, cSince);
    }
    m_comrades = std::move(comrades);
    for (const uint32_t cId : gone)
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(cId));
}

void ExecutionService::Step(Show& aShow, Clock::time_point aNow) noexcept
{
    const auto cFor = aNow - aShow.Since;
    if (aShow.Is < NotifyExecution::kLeave)
    {
        if (!IsAlive(aShow.Headsman) || AwayFrom(aShow.Headsman, aShow.City) > 3.f * kHears)
        {
            const bool cWasKilled = m_world.valid(aShow.Headsman) && !IsAlive(aShow.Headsman);
            const auto cOther = aShow.IsByPlayer || (aShow.Is != NotifyExecution::kGather && aShow.Is != NotifyExecution::kFight) || aShow.Fights >= kMostFights ? entt::entity{entt::null} : FindGuard(aShow, false);
            if (!IsAlive(cOther) || (cWasKilled && aShow.Is == NotifyExecution::kFight))
            {
                // With the headsman dead everybody runs
                if (cWasKilled)
                    for (One& one : aShow.Line)
                        Free(aShow, one, "whoever had the axe is dead");
                return CallOff(aShow.City, "nobody has the axe");
            }
            aShow.Headsman = cOther;
            m_isChanged = true;
        }
    }
    if (aShow.Is > NotifyExecution::kGather && aShow.Is < NotifyExecution::kBlow)
    {
        const One* pOne = aShow.Next();
        if (!pOne)
            return GoOn(aShow, aNow);
        // Some drop as they go down on the block: the axe is up by then, and finishes what it came for
        const bool cIsUnderTheAxe = aShow.Is == NotifyExecution::kChop && m_world.valid(pOne->Who) && !IsAlive(pOne->Who) && AwayFrom(pOne->Who, aShow.City) <= kLost;
        if (!pOne->IsFree && !cIsUnderTheAxe && (!IsAlive(pOne->Who) || AwayFrom(pOne->Who, aShow.City) > kLost))
        {
            aShow.Next()->IsDead = true; // somebody else was quicker
            return GoOn(aShow, aNow);
        }
    }
    Shout(aShow, aNow);
    Rescue(aShow, aNow);
    switch (aShow.Is)
    {
    case NotifyExecution::kGather: return Gather(aShow, aNow);
    case NotifyExecution::kRead: return ReadOut(aShow, aNow);
    case NotifyExecution::kReady:
        if (cFor > kStands)
            Go(aShow, NotifyExecution::kChop, aNow);
        return;
    case NotifyExecution::kChop:
        if (cFor < kAxeFalls)
            return;
        Go(aShow, NotifyExecution::kBlow, aNow);
        return Blow(aShow);
    case NotifyExecution::kBlow:
        if (cFor > kSceneEnds)
            GoOn(aShow, aNow);
        return;
    case NotifyExecution::kFight:
        if (aNow > aShow.HeldUntil)
        {
            Speak(IsAlive(aShow.Warden) ? aShow.Warden : aShow.Headsman, "Back to your places. This isn't over.");
            GoOn(aShow, aNow);
        }
        return;
    default: return;
    }
}

void ExecutionService::LookAround(Clock::time_point aNow) noexcept
{
    const auto& grounds = ExecutionGround::All();
    uint16_t blocks = 0;
    for (const Show& show : m_shows)
        blocks |= static_cast<uint16_t>(1u << show.City);
    for (const Set& set : m_sets)
        blocks |= static_cast<uint16_t>(1u << set.City);
#if HAS_SHACKLES
    const auto& shackles = m_world.ctx().at<ShackleService>();
    for (const auto cEntity : m_world.view<CharacterComponent, MovementComponent>())
    {
        const auto cHolder = shackles.HolderOf(cEntity);
        if (!cHolder || cHolder->Player == entt::entity{entt::null})
            continue;
        for (size_t i = 0; i < grounds.size(); ++i)
            if (AwayFrom(cEntity, i) < kSeesBlock)
                blocks |= static_cast<uint16_t>(1u << i);
    }
#endif
    if (IsTest())
        blocks = static_cast<uint16_t>((1u << grounds.size()) - 1);
    m_isChanged = m_isChanged || std::exchange(m_blocks, blocks) != blocks;
    WatchPlans();
    SendComradesHome();
    std::erase_if(m_answers, [&](const auto& acAnswer) { return aNow - acAnswer.second.first > 60s; });

    // Now and then a city does it by itself. Only by day, in peace, and when a player is around
    const uint32_t cMinutes = uExecutionMinutes.value_as<uint32_t>();
    const double cHour = m_world.GetCalendarService().GetHour();
    if (!cMinutes || cHour < kFrom || cHour > kTo)
        return;
    std::uniform_real_distribution<double> luck(0.5, 1.5);
    const auto cLater = [&]() { return aNow + std::chrono::seconds(static_cast<int64_t>(60. * cMinutes * luck(m_random))); };
    for (size_t i = 0; i < grounds.size(); ++i)
    {
        const auto cNext = m_next.try_emplace(i, cLater()).first;
        if (aNow < cNext->second || !m_shows.empty() || !m_sets.empty() || !IsSeen(i))
            continue;
        cNext->second = cLater();
        // Those of whom there are the most
        std::map<uint8_t, uint32_t> sides;
        uint8_t holder = kAnySide;
        for (const auto& prisoner : m_world.ctx().at<BattleService>().PrisonersIn(i))
        {
            if (prisoner.HasName)
                continue;
            ++sides[prisoner.Side];
            holder = prisoner.Holder;
        }
        if (sides.empty())
            continue;
        const auto cMost = std::max_element(sides.begin(), sides.end(), [](const auto& acA, const auto& acB) { return acA.second < acB.second; });
        const uint32_t cCount = std::uniform_int_distribution<uint32_t>(1, std::min<uint32_t>(cMost->second, 4))(m_random);
        if (const char* pWhy = Plan(holder, i, cMost->first, cCount, -1, {}))
            spdlog::info("Execution: not in {}: {}", NameOf(i), pWhy);
    }
}

void ExecutionService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextStep || !uExecutions.value_as<uint32_t>())
        return;
    m_nextStep = cNow + kStep;
    for (Show& show : m_shows)
        Step(show, cNow);
    std::erase_if(m_shows, [&](const Show& acShow) {
        const bool cIsOver = acShow.Is >= NotifyExecution::kLeave && cNow - acShow.Since > kPeopleGo;
        m_isChanged = m_isChanged || cIsOver;
        return cIsOver;
    });
    if (cNow >= m_nextLook)
    {
        m_nextLook = cNow + kLook;
        LookAround(cNow);
    }
    if (std::exchange(m_isChanged, false) || ((!m_shows.empty() || m_blocks) && cNow >= m_nextTell))
        Tell();
}

void ExecutionService::Tell() noexcept
{
    const auto cNow = Clock::now();
    m_nextTell = cNow + kTellAgain;
    NotifyExecution notify{};
    notify.Blocks = m_blocks;
    const auto cId = [&](entt::entity aWho) { return m_world.valid(aWho) ? World::ToInteger(aWho) : 0u; };
    for (const Show& show : m_shows)
    {
        NotifyExecution::Show& told = notify.Shows.emplace_back();
        told.City = static_cast<uint8_t>(show.City);
        told.Phase = show.Is;
        told.Since = static_cast<uint16_t>(std::clamp<int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(cNow - show.Since).count() / 10, 0, 0xFFFF));
        const One* pOne = show.Is > NotifyExecution::kGather && show.Is < NotifyExecution::kLeave ? show.Next() : nullptr;
        told.Victim = pOne && !pOne->IsFree ? cId(pOne->Who) : 0;
        told.Headsman = cId(show.Headsman);
        told.Warden = cId(show.Warden);
        told.Left = static_cast<uint16_t>(std::clamp<int64_t>(std::chrono::duration_cast<std::chrono::seconds>(show.Starts - cNow).count(), 0, 0xFFFF));
        for (const auto cGuest : show.Guests)
            told.Guests.push_back(cId(cGuest));
        for (const One& one : show.Line)
            told.Line.push_back({one.IsDead || (&one == pOne && !one.IsFree) ? 0u : cId(one.Who), static_cast<uint8_t>(one.IsFree ? NotifyExecution::kIsFree : NotifyExecution::kWaits)});
        for (const Stir& stir : show.Stirs)
            told.Stirs.push_back({cId(stir.Who), stir.Does});
    }
    GameServer::Get()->SendToPlayers(notify);
}

// ---- What the games say ------------------------------------------------------------------------------------------------------

void ExecutionService::OnRequest(const PacketEvent<RequestExecution>& acMessage) noexcept
{
    const RequestExecution& cMessage = acMessage.Packet;
    const auto cMe = acMessage.pPlayer->GetCharacter();
    if (!cMe || !m_world.valid(*cMe) || cMessage.Kind >= RequestExecution::kMax || cMessage.City >= ExecutionGround::All().size())
        return;
    const auto cWho = static_cast<entt::entity>(cMessage.Who);
    const auto cIt = std::find_if(m_shows.begin(), m_shows.end(), [&](const Show& acShow) { return acShow.City == cMessage.City; });
    const auto cIsTheirs = [&](entt::entity aWho) {
        const auto* pOwner = m_world.valid(aWho) ? m_world.try_get<OwnerComponent>(aWho) : nullptr;
        return pOwner && pOwner->GetOwner() == acMessage.pPlayer;
    };
    switch (cMessage.Kind)
    {
    case RequestExecution::kUseBlock:
    {
        if (AwayFrom(*cMe, cMessage.City) > kUses)
            return;
        const auto cLed = LedBy(*cMe, cMessage.City);
        if (cLed.empty())
            return Say(*acMessage.pPlayer, "Bring somebody here whose hands are bound.");
        if (const char* pWhy = Order(cLed, *cMe, cMessage.City))
            Say(*acMessage.pPlayer, pWhy);
        return;
    }
    case RequestExecution::kNotThem:
    {
        if (cIt == m_shows.end() || !cIsTheirs(cWho) || cIt->Is >= NotifyExecution::kLeave)
            return;
        // Of course they're busy: they're fighting off whoever came
        if (cIt->Is == NotifyExecution::kFight && (cWho == cIt->Headsman || cWho == cIt->Warden))
            return;
        spdlog::info("Execution: {}, not {:X}", NameOf(cMessage.City), cMessage.Who);
        cIt->NotThem.insert(cWho);
        for (One& one : cIt->Line)
            if (one.Who == cWho && !one.IsDead)
                Free(*cIt, one, "it can't be them");
        if (cWho == cIt->Headsman)
            cIt->Headsman = entt::null;
        if (cWho == cIt->Warden)
            cIt->Warden = entt::null;
        std::erase_if(cIt->Stirs, [&](const Stir& acStir) { return acStir.Who == cWho; });
        cIt->NextGuests = {};
        return;
    }
    case RequestExecution::kFight:
    {
        if (cIt == m_shows.end() || (!cIsTheirs(cIt->Headsman) && !cIsTheirs(cIt->Warden)) || cIt->Is >= NotifyExecution::kLeave || cIt->Is == NotifyExecution::kGather || cIt->Is == NotifyExecution::kBlow)
            return;
        const auto cNow = Clock::now();
        cIt->HeldUntil = cNow + kFightFor;
        if (cIt->Is == NotifyExecution::kFight)
            return;
        if (++cIt->Fights > kMostFights || cIt->IsByPlayer)
            return CallOff(cMessage.City, "there's a fight");
        return Go(*cIt, NotifyExecution::kFight, cNow);
    }
    case RequestExecution::kSpare:
    {
        if (cIt == m_shows.end())
            return;
        const auto cOne = std::find_if(cIt->Line.begin(), cIt->Line.end(), [&](const One& acOne) { return acOne.Who == cWho && !acOne.IsDead && !acOne.IsFree; });
        if (cOne == cIt->Line.end())
            return;
        if (!IsTest() && !MaySpare(*cIt, AccountOf(*acMessage.pPlayer)))
            return Say(*acMessage.pPlayer, cIt->Side == kAnySide ? std::string("That's up to whoever brought them here.") : fmt::format("Only somebody who commands for {} can let them go.", BattleSide::All()[cIt->Side].cpName));
        Free(*cIt, *cOne, AccountOf(*acMessage.pPlayer).c_str());
        if (!cOne->IsFree)
            Say(*acMessage.pPlayer, "Too late.");
        return;
    }
    case RequestExecution::kTest:
        if (!IsTest())
            return;
        // Others while people still come: they stand in the line too
        if (cIt != m_shows.end() && cIt->Is == NotifyExecution::kGather && cIt->Line.size() < ExecutionGround::kInLine && IsAlive(cWho) && !IsPartOfOne(cWho))
        {
            One one{};
            one.Id = ++m_lastId;
            one.Who = cWho;
            one.Side = static_cast<uint8_t>(one.Id % 2);
            one.Crime = static_cast<uint8_t>(one.Id % std::size(kCrimes));
            cIt->Line.push_back(std::move(one));
            Bring(*cIt);
            m_isChanged = true;
            return;
        }
        if (const char* pWhy = Order({cWho}, cMessage.By ? static_cast<entt::entity>(cMessage.By) : entt::entity{entt::null}, cMessage.City))
            Say(*acMessage.pPlayer, pWhy);
        return;
    default: return;
    }
}

void ExecutionService::OnBondEnded(const BondEndedEvent& acEvent) noexcept
{
#if HAS_SHACKLES
    // Somebody cut them loose
    for (Show& show : m_shows)
        for (One& one : show.Line)
            if (one.Who == acEvent.Who && !one.IsDead && !one.IsFree && IsAlive(one.Who))
            {
                one.IsLent = false;
                return Free(show, one, "their hands are free");
            }
#else
    (void)acEvent;
#endif
}

// ---- The helper of the talking NPCs ------------------------------------------------------------------------------------------

void ExecutionService::Report(Facts& aFacts) noexcept
{
    if (!uExecutions.value_as<uint32_t>())
        return;
    aFacts.emplace("executions", "1");
    const auto& battles = m_world.ctx().at<BattleService>();
    const auto cTell = [&](const One& acOne, size_t aCity, uint8_t aSide, const char* acpStage, double aLeft, const std::string& acBy) {
        const std::string cKey = !acOne.Key.empty() ? acOne.Key : IsAlive(acOne.Who) ? battles.KeyOfBody(World::ToInteger(acOne.Who)) : std::string();
        if (cKey.empty())
            return;
        const std::string cBy = acBy.empty() ? std::string("-") : "@" + acBy;
        aFacts.emplace("condemned", fmt::format("{}\t{}\t{}\t{}\t{:.0f}\t{}\t{}\t{}\t-", cKey, NameOf(aCity), aSide < BattleSide::All().size() ? BattleSide::All()[aSide].cpKey : "-", acpStage, std::max(aLeft, 0.) / 60., WhyOf(acOne, aSide, aCity), cBy, cBy));
    };
    for (const Set& set : m_sets)
    {
        double left = Left(set);
        for (const One& one : set.Who)
        {
            cTell(one, set.City, set.Side, "waits", left, set.By);
            left += kPerHead;
        }
    }
    const auto cNow = Clock::now();
    for (const Show& show : m_shows)
    {
        double left = std::chrono::duration<double>(show.Starts - cNow).count();
        for (const One& one : show.Line)
        {
            if (one.IsDead || one.IsFree || show.Is >= NotifyExecution::kLeave)
                continue;
            const bool cIsNext = show.Is > NotifyExecution::kGather && show.Next() == &one;
            cTell(one, show.City, show.Side, !cIsNext ? "waits" : show.Is == NotifyExecution::kRead && show.Said < 3 ? "walk" : "block", left, show.By);
            left = std::max(left, 0.) + kPerHead;
        }
    }
    for (const auto& [number, answer] : m_answers)
        aFacts.emplace("pardoned", fmt::format("{}\t{}", number, answer.second ? "yes" : "no"));
}

bool ExecutionService::Hear(const std::vector<std::string>& acLine) noexcept
{
    if (acLine.empty() || (acLine[0] != "pardon" && acLine[0] != "stirs"))
        return false;
    if (acLine.size() < 4 || !uExecutions.value_as<uint32_t>())
        return true;
    const auto& battles = m_world.ctx().at<BattleService>();
    const auto cIsThem = [&](const One& acOne, const std::string& acKey) {
        if (!acOne.Key.empty())
            return acOne.Key == battles.CaptiveKeyOf(acKey);
        const auto cBody = battles.FindBody(acKey);
        return cBody && acOne.Who == static_cast<entt::entity>(*cBody);
    };
    if (acLine[0] == "stirs")
    {
        const auto cWho = battles.FindBody(acLine[1]);
        const uint8_t cHow = acLine[3] == "beg" ? NotifyExecution::kBegs : acLine[3] == "block" ? NotifyExecution::kBlocks : NotifyExecution::kProtests;
        for (Show& show : m_shows)
            if (cWho && std::any_of(show.Line.begin(), show.Line.end(), [&](const One& acOne) { return cIsThem(acOne, acLine[2]); }))
            {
                show.HasStirred = true;
                AddStir(show, static_cast<entt::entity>(*cWho), cHow);
            }
        return true;
    }
    const auto cNumber = static_cast<uint32_t>(std::strtoul(acLine[1].c_str(), nullptr, 10));
    if (m_answers.count(cNumber))
        return true;
    const std::string cAccount = acLine[3].starts_with('@') ? Lower(acLine[3].c_str() + 1, acLine[3].size() - 1) : std::string();
    bool isDone = false;
    for (Show& show : m_shows)
        for (One& one : show.Line)
            if (!isDone && !one.IsDead && !one.IsFree && cIsThem(one, acLine[2]) && MaySpare(show, cAccount))
            {
                Free(show, one, cAccount.c_str());
                isDone = one.IsFree;
            }
    for (size_t i = 0; !isDone && i < m_sets.size(); ++i)
        for (const One& one : m_sets[i].Who)
            if (cIsThem(one, acLine[2]) && (m_sets[i].By == cAccount || battles.CommandsFor(cAccount) == m_sets[i].Side))
            {
                isDone = Spare(one.Id, m_sets[i].Side, cAccount);
                break;
            }
    m_answers[cNumber] = {Clock::now(), isDone};
    return true;
}

void ExecutionService::Command(const std::string& acLine) noexcept
{
    std::istringstream in(acLine);
    std::string what, city;
    in >> what >> city;
    const size_t cCity = BattleGround::Find(city);
    const bool cIsCity = cCity < BattleGround::All().size();
    if (what == "now" && cIsCity) // <count> <hour>, of whoever is held there
    {
        uint32_t count = 3;
        int hour = -1;
        in >> count >> hour;
        const auto cHeld = m_world.ctx().at<BattleService>().PrisonersIn(cCity);
        const char* pWhy = cHeld.empty() ? "nobody is held there" : Plan(cHeld[0].Holder, cCity, kAnySide, count, in.fail() ? -1 : hour, {});
        if (pWhy)
            spdlog::info("Execution: not in {}: {}", NameOf(cCity), pWhy);
    }
    else if (what == "stop" && cIsCity)
    {
        std::erase_if(m_sets, [&](const Set& acSet) { return acSet.City == cCity; });
        CallOff(cCity, "somebody said so");
    }
    else if (what == "spare" && cIsCity) // the next one
    {
        for (Show& show : m_shows)
            if (One* pOne = show.City == cCity ? show.Next() : nullptr)
                Free(show, *pOne, "somebody said so");
    }
    else if (what == "stir" && cIsCity) // beg|protest|block: one of those who watch
    {
        std::string how;
        in >> how;
        for (Show& show : m_shows)
            for (const auto cGuest : std::vector<entt::entity>(show.Guests))
                if (show.City == cCity && IsAlive(cGuest))
                {
                    AddStir(show, cGuest, how == "beg" ? NotifyExecution::kBegs : how == "block" ? NotifyExecution::kBlocks : NotifyExecution::kProtests);
                    break;
                }
    }
    else if (what == "rescue" && cIsCity) // their comrades come now
    {
        for (Show& show : m_shows)
            if (show.City == cCity)
                show.RescueAt = Clock::now();
    }
    for (const Set& set : m_sets)
        spdlog::info("Execution: number {}, {} in {} at {} o'clock, in {:.0f} seconds", set.Id, set.Who.size(), NameOf(set.City), set.Hour, Left(set));
    for (const Show& show : m_shows)
    {
        spdlog::info("Execution: number {}, {} phase {} said {}, {:X} has the axe ({:.0f} away), {:X} reads, {} watch, {} can't", show.Id, NameOf(show.City), static_cast<uint32_t>(show.Is), show.Said, World::ToInteger(show.Headsman), AwayFrom(show.Headsman, ExecutionGround::All()[show.City].At(ExecutionGround::kHeadsman)), World::ToInteger(show.Warden), std::count_if(show.Guests.begin(), show.Guests.end(), [&](entt::entity aWho) { return m_world.valid(aWho); }), show.Stirs.size());
        for (const One& one : show.Line)
            spdlog::info("Execution:   {} {} {:X}, {}{}{:.0f} away", one.Id, one.Key, m_world.valid(one.Who) ? World::ToInteger(one.Who) : 0, one.IsDead ? "dead, " : "", one.IsFree ? "free, " : "", AwayFrom(one.Who, show.City));
    }
    spdlog::info("Execution: {} going on, {} set, blocks {:X}. /execution now <city> [count] [hour], stop <city>, spare <city>, stir <city> beg|protest|block, rescue <city>", m_shows.size(), m_sets.size(), m_blocks);
}
