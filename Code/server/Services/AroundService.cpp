#include <Services/AroundService.h>
#include <Services/CharacterService.h>
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyAround.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/NotifyRemoveCharacter.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/NotifyWeatherChange.h>
#include <Messages/RequestDeathStateChange.h>
#include <Setting.h>
#include <Structs/WorldMark.h>

#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
using namespace std::chrono_literals;

Console::Setting bOn{"Around:bOn", "Compare how the games of the players see the people around them", true};
Console::Setting bRepairs{"Around:bRepairs", "Repair what differs, not only write it down", true};
Console::Setting bFreeStuck{"Around:bFreeStuck", "People who hang on something and walk on the spot get on again, in the game that runs them", true};
Console::Setting bReload{"Around:bReload", "A game that stays wrong in many places gets the whole world anew, never in a fight", false};

constexpr auto kWatchEvery = 250ms;
constexpr auto kSettles = 3s;        // somebody whose game just changed: the word of it is still on its way
constexpr auto kSettlesHere = 10s;   // before the game that runs them is told that it doesn't have them
constexpr auto kFresh = 2500ms;      // a look of the other game that is good enough to compare with
constexpr float kAway = 600.f;       // somebody who runs is a little behind in the other games
constexpr float kAwayInFight = 1200.f, kBodyAway = 1500.f;
constexpr float kJump = 1500.f;
constexpr uint32_t kManyWrong = 8;
constexpr auto kWrongFor = 30s;
constexpr auto kReloadEvery = 30min;
constexpr float kClockOff = 6.f;      // minutes of the game's day
constexpr uint32_t kLooksOff = 7;     // in a row. Clocks are turned over 5 seconds, and clouds need a moment as well
constexpr uintmax_t kFileFull = 8 * 1024 * 1024;

// Around the player the game has everything loaded, further out it may still be missing
bool IsNear(const CellIdComponent& acCell, const GameId& acWorldSpaceId, const GameId& acCellId, const GridCellCoords& acCenter) noexcept
{
    if (!acWorldSpaceId)
        return !acCell.WorldSpaceId && acCell.Cell == acCellId;
    return acCell.WorldSpaceId == acWorldSpaceId && std::abs(acCell.CenterCoords.X - acCenter.X) <= 1 && std::abs(acCell.CenterCoords.Y - acCenter.Y) <= 1;
}

// The squares a game has loaded around its player. Whoever is beyond them can't be put anywhere, and nobody sees them
bool IsLoaded(const GameId& acWorldSpaceId, const GridCellCoords& acCenter, const float aX, const float aY) noexcept
{
    const auto cSquare = GridCellCoords::CalculateGridCellCoords(aX, aY);
    return !acWorldSpaceId || (std::abs(cSquare.X - acCenter.X) <= 2 && std::abs(cSquare.Y - acCenter.Y) <= 2);
}

bool IsSamePlace(const CellIdComponent& acCell, const GameId& acWorldSpaceId, const GameId& acCellId) noexcept
{
    return acWorldSpaceId ? acCell.WorldSpaceId == acWorldSpaceId : !acCell.WorldSpaceId && acCell.Cell == acCellId;
}

// Those who only have a body while the server needs them there, or who belong to one player
bool IsLeftAlone(const CharacterComponent& acCharacter) noexcept
{
    return acCharacter.IsPlayerSummon() || NotifySpawnEnemies::IsOurs(acCharacter.SpawnTag) || acCharacter.SpawnTag.ModId == NotifySpawnEnemies::kCartTag || acCharacter.SpawnTag.ModId == NotifySpawnEnemies::kThiefTag || acCharacter.SpawnTag.ModId == NotifySpawnEnemies::kPartnerTag;
}

std::string TimeText() noexcept
{
    const std::time_t cNow = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &cNow);
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local);
    return text;
}

const char* NameOf(const Player* apPlayer) noexcept
{
    return apPlayer ? apPlayer->GetUsername().c_str() : "nobody";
}
} // namespace

AroundService::AroundService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_aroundConnection = aDispatcher.sink<PacketEvent<RequestAround>>().connect<&AroundService::OnAround>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&AroundService::OnUpdate>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&AroundService::OnPlayerLeave>(this);
}

void AroundService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const uint32_t cId = acEvent.pPlayer->GetId();
    m_rules.Forget(cId);
    m_reports.erase(cId);
    m_trouble.erase(cId);
    m_sky.erase(cId);
}

void AroundService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Around::Clock::now();
    if (cNow >= m_nextWatch)
    {
        m_nextWatch = cNow + kWatchEvery;
        if (bOn && !m_reports.empty())
            WatchPeople(cNow);
    }
    if (cNow < m_nextWrite)
        return;
    m_nextWrite = cNow + 5s;
    AddToFile("differences", m_lines);
    AddToFile("hangs", m_hangLines);
}

void AroundService::AddToFile(const char* acpName, std::string& aLines) const noexcept
{
    if (aLines.empty())
        return;
    std::error_code error;
    const auto cPath = m_world.GetWorldStoreService().WorldDir() / (std::string(acpName) + ".txt");
    const auto cSize = std::filesystem::file_size(cPath, error);
    if (!error && cSize > kFileFull)
    {
        // Nothing of it is thrown away
        const auto cOld = cPath.parent_path() / fmt::format("{}-{}.txt", acpName, static_cast<long long>(std::time(nullptr)));
        std::filesystem::rename(cPath, cOld, error);
    }
    std::ofstream file(cPath, std::ios::binary | std::ios::app);
    file << aLines;
    aLines.clear();
}

// Tells a game whether to free those who hang on something
void AroundService::TellHangs(const Player* apPlayer) const noexcept
{
    NotifyAround notify{};
    notify.What = NotifyAround::kHangs;
    notify.ServerId = bFreeStuck ? 1 : 0;
    apPlayer->Send(notify);
}

// Where people hung on something. Places where that happens again and again have a hole or a thing too much in the walk map
void AroundService::KeepHangs(const Player* apPlayer, const RequestAround& acMessage) noexcept
{
    static constexpr const char* s_ends[] = {"free again", "doesn't want to go on", "STILL HANGS"};
    static constexpr const char* s_steps[] = {"nothing", "a new way", "a step aside", "around it", "put on free ground", "sent home"};
    const GameId& cPlace = acMessage.WorldSpaceId ? acMessage.WorldSpaceId : acMessage.CellId;
    std::string place;
    if (!cPlace || !WorldFiles::ModIdToName(m_world, cPlace.ModId, place))
        return;
    place = fmt::format("{:06X} {}", cPlace.BaseId, place);
    for (const auto& cHang : acMessage.Hangs)
    {
        std::string who;
        who = cHang.FormId && WorldFiles::ModIdToName(m_world, cHang.FormId.ModId, who) ? fmt::format("{:06X} {}", cHang.FormId.BaseId, who) : "somebody without a number";
        const auto& cAt = cHang.Position;
        m_hangLines += fmt::format(
            "{} | {} | {} | {:.0f} {:.0f} {:.0f} | {} after {:.1f} s, last {} | {}\r\n", TimeText(), who, place, cAt.x, cAt.y, cAt.z, s_ends[std::min<size_t>(cHang.End, 2)], cHang.Took / 10., s_steps[std::min<size_t>(cHang.Step, 5)],
            NameOf(apPlayer));
        Spot& spot = m_spots[fmt::format("{} {} {} {}", place, std::lround(cAt.x / 150.f), std::lround(cAt.y / 150.f), std::lround(cAt.z / 300.f))];
        ++spot.Times;
        spot.Stays += cHang.End == 2 ? 1 : 0;
        spot.Text = fmt::format("{} at {:.0f} {:.0f} {:.0f}, last {}", place, cAt.x, cAt.y, cAt.z, who);
    }
}

// Doors and plants a game had to put right by itself
void AroundService::KeepThings(const Player* apPlayer, const RequestAround& acMessage) noexcept
{
    for (const auto& cThing : acMessage.Things)
    {
        std::string plugin;
        if (!cThing.FormId || !WorldFiles::ModIdToName(m_world, cThing.FormId.ModId, plugin))
            continue;
        const char* pKind = cThing.Kind == WorldMark::kOpen ? "door should be open" : cThing.Kind == WorldMark::kClosed ? "door should be closed" : "plant should be picked";
        const std::string cTook = fmt::format("{:.1f} s", cThing.Took / 10.);
        m_lines += fmt::format(
            "{} | thing | {} | {:06X} {} | in the game of {} | {} |\r\n", TimeText(), pKind, cThing.FormId.BaseId, plugin, NameOf(apPlayer),
            cThing.Tries > 3 ? "OPEN, it doesn't stay that way" : fmt::format("repaired after {}, tries {}, gone after {}", cTook, cThing.Tries, cTook));
    }
}

// True when it's time to tell that game once more
bool AroundService::IsOff(Off& aOff, const char* acpWhat, const Player* apPlayer, const bool aIsOff, const std::string& acText, const Around::Time aNow) noexcept
{
    const auto cWrite = [&](const std::string& acEnd) { m_lines += fmt::format("{} | {} | nothing | {} | in the game of {} | {} |\r\n", TimeText(), acpWhat, aOff.Text, NameOf(apPlayer), acEnd); };
    if (!aIsOff)
    {
        if (aOff.Tries && aOff.Tries <= Around::kTries)
            cWrite(fmt::format("repaired, tries {}, gone after {}", aOff.Tries, Around::Seconds(aNow - aOff.Since)));
        aOff = {};
        return false;
    }
    if (!aOff.Looks++)
        aOff.Since = aNow;
    if (aOff.Looks < kLooksOff || aOff.Tries > Around::kTries)
        return false;
    aOff.Looks = 1;
    aOff.Text = acText;
    if (++aOff.Tries > Around::kTries)
    {
        cWrite(fmt::format("OPEN after {}", Around::Seconds(aNow - aOff.Since)));
        return false;
    }
    spdlog::info("Around: {} {} in the game of {}, repair {}", acpWhat, acText, NameOf(apPlayer), aOff.Tries);
    return bRepairs;
}

// The time of day, and the weather of the one who leads. Two who stand next to each other see the same sky
void AroundService::LookUp(Player* apPlayer, const RequestAround& acMessage, const Around::Time aNow) noexcept
{
    auto& [clock, weather] = m_sky[apPlayer->GetId()];
    const auto& cCalendar = m_world.GetCalendarService();
    if (acMessage.Minutes < RequestAround::kNoClock)
    {
        const float cHere = cCalendar.GetHour() * 60.f;
        float apart = std::abs(cHere - acMessage.Minutes);
        apart = std::min(apart, 1440.f - apart);
        if (IsOff(clock, "clock", apPlayer, apart > kClockOff, fmt::format("{:02}:{:02} instead of {:02}:{:02}", acMessage.Minutes / 60, acMessage.Minutes % 60, static_cast<int>(cHere) / 60, static_cast<int>(cHere) % 60), aNow))
            cCalendar.SendTime(apPlayer);
    }
    else
        clock.Looks = 0;

    auto* pParty = m_world.GetPartyService().GetPlayerParty(apPlayer);
    const auto cLeader = pParty && pParty->LeaderPlayerId != apPlayer->GetId() ? m_reports.find(pParty->LeaderPlayerId) : m_reports.end();
    if (cLeader == m_reports.end() || !acMessage.Weather || !cLeader->second.Weather || aNow - cLeader->second.At > kFresh || cLeader->second.WorldSpaceId != acMessage.WorldSpaceId ||
        std::abs(cLeader->second.Center.X - acMessage.Center.X) > 1 || std::abs(cLeader->second.Center.Y - acMessage.Center.Y) > 1)
    {
        weather.Looks = 0;
        return;
    }
    const GameId cRight = cLeader->second.Weather;
    if (IsOff(weather, "weather", apPlayer, acMessage.Weather != cRight, fmt::format("{:X} instead of {:X}", acMessage.Weather.BaseId, cRight.BaseId), aNow))
    {
        pParty->CachedWeather = cRight;
        NotifyWeatherChange notify{};
        notify.Id = cRight;
        apPlayer->Send(notify);
    }
}

// What changes with somebody on the server, for the causes. By looking, so that nothing that does it has to know about this
void AroundService::WatchPeople(const Around::Time aNow) noexcept
{
    const bool cIsFirst = m_known.empty();
    const auto view = m_world.view<CharacterComponent, OwnerComponent, CellIdComponent, MovementComponent>();
    for (const auto entity : view)
    {
        const uint32_t cId = World::ToInteger(entity);
        const auto& cCharacter = view.get<CharacterComponent>(entity);
        const auto& cOwner = view.get<OwnerComponent>(entity);
        const auto& cCell = view.get<CellIdComponent>(entity);
        const auto& cPosition = view.get<MovementComponent>(entity).Position;
        const uint32_t cOwnerId = cOwner.GetOwner() ? cOwner.GetOwner()->GetId() : 0;
        const GameId cPlace = cCell.WorldSpaceId ? cCell.WorldSpaceId : cCell.Cell;

        auto [it, isNew] = m_known.try_emplace(cId);
        Known& known = it->second;
        known.Checked = aNow;
        if (isNew)
        {
            if (!cIsFirst)
                m_rules.NotePerson(cId, aNow, "new", fmt::format("in the game of {}", NameOf(cOwner.GetOwner())));
            known.Changed = cIsFirst ? Around::Time{} : aNow;
        }
        else
        {
            if (known.OwnerId != cOwnerId)
            {
                const auto* pOld = m_world.GetPlayerManager().GetById(known.OwnerId);
                m_rules.NotePerson(cId, aNow, "handover", fmt::format("{} to {}", NameOf(pOld), NameOf(cOwner.GetOwner())));
                known.Changed = aNow;
            }
            else if (known.Epoch != cOwner.OwnershipEpoch)
            {
                m_rules.NotePerson(cId, aNow, "renewed");
                known.Changed = aNow;
            }
            if (known.IsDead != cCharacter.IsDead())
            {
                m_rules.NotePerson(cId, aNow, cCharacter.IsDead() ? "death" : "revival");
                known.Changed = aNow;
            }
            if (known.Place != cPlace)
                m_rules.NotePerson(cId, aNow, "door");
            else if (glm::distance(known.Position, cPosition) > kJump)
                m_rules.NotePerson(cId, aNow, "jump", fmt::format("{:.0f} units", glm::distance(known.Position, cPosition)));
        }
        known.OwnerId = cOwnerId;
        known.Epoch = cOwner.OwnershipEpoch;
        known.IsDead = cCharacter.IsDead();
        known.Place = cPlace;
        known.Position = cPosition;
    }
    std::erase_if(
        m_known,
        [&](const auto& acEntry)
        {
            if (acEntry.second.Checked == aNow)
                return false;
            m_rules.ForgetPerson(acEntry.first);
            return true;
        });
}

void AroundService::OnAround(const PacketEvent<RequestAround>& acMessage) noexcept
{
    Player* const pPlayer = acMessage.pPlayer;
    if (!bOn || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
        return;

    const auto cNow = Around::Clock::now();
    const RequestAround& cMessage = acMessage.Packet;
    const uint32_t cId = pPlayer->GetId();
    auto [it, isNew] = m_reports.try_emplace(cId);
    Report& report = it->second;

    m_rules.Begin(cId, cNow);
    if (isNew)
    {
        m_rules.NoteGame(cId, cNow, "login");
        TellHangs(pPlayer);
    }
    else if (report.WorldSpaceId != cMessage.WorldSpaceId || (!cMessage.WorldSpaceId && report.CellId != cMessage.CellId))
        m_rules.NoteGame(cId, cNow, "door");
    else if (std::abs(report.Center.X - cMessage.Center.X) > 2 || std::abs(report.Center.Y - cMessage.Center.Y) > 2)
        m_rules.NoteGame(cId, cNow, "travel");
    else if (report.Center != cMessage.Center)
        m_rules.NoteGame(cId, cNow, "square"); // the game loads the next row of squares

    report.At = cNow;
    report.CellId = cMessage.CellId;
    report.WorldSpaceId = cMessage.WorldSpaceId;
    report.Center = cMessage.Center;
    report.Weather = cMessage.Weather;
    report.People.clear();
    for (const Seen& cSeen : cMessage.People)
        report.People[cSeen.Id] = cSeen;

    KeepHangs(pPlayer, cMessage);
    KeepThings(pPlayer, cMessage);
    LookUp(pPlayer, cMessage, cNow);
    Look(pPlayer, cMessage, report, cNow);
    LastResort(pPlayer, cMessage.IsInFight, cNow);
}

void AroundService::Look(Player* apPlayer, const RequestAround& acMessage, const Report& acReport, const Around::Time aNow) noexcept
{
    using Kind = Around::Kind;
    const uint32_t cPlayerId = apPlayer->GetId();

    std::string more; // for the text of the next one that is found
    const auto cFound = [&](const entt::entity aEntity, const uint32_t aId, const Kind aKind, const Seen* apSeen, const Around::Odd aHow = Around::kFine)
    {
        Around::Case* pCase = m_rules.Found(cPlayerId, aId, aKind, aHow, aNow);
        if (!pCase)
            return;
        pCase->Text = Describe(apPlayer, aEntity, apSeen) + more;
        if (!Around::RuleOf(aKind, aHow).IsMended)
            return; // written down once it's over
        if (!pCase->Tries)
        {
            m_rules.CountOpen(*pCase);
            Write(*pCase, fmt::format("OPEN after {} and {} repairs that didn't help", Around::Seconds(aNow - pCase->First), Around::kTries));
            spdlog::warn("Around: {} {} can't be repaired, {}. Before: {}", Around::Label(*pCase), pCase->Text, Around::Seconds(aNow - pCase->First), pCase->Before);
            return;
        }
        if (!bRepairs)
            return;
        spdlog::info("Around: {} {}, repair {} after {}. Before: {}", Around::Label(*pCase), pCase->Text, pCase->Tries, Around::Seconds(aNow - pCase->First), pCase->Before);
        Mend(apPlayer, aEntity, *pCase, apSeen);
    };

    for (const Seen& cSeen : acMessage.People)
    {
        const auto cEntity = static_cast<entt::entity>(cSeen.Id);
        const auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
        const auto* pOwner = pCharacter ? m_world.try_get<OwnerComponent>(cEntity) : nullptr;
        const auto* pCell = pCharacter ? m_world.try_get<CellIdComponent>(cEntity) : nullptr;
        const auto* pMovement = pCharacter ? m_world.try_get<MovementComponent>(cEntity) : nullptr;
        if (!pCharacter)
        {
            cFound(cEntity, cSeen.Id, Kind::kUnknown, &cSeen);
            continue;
        }
        if (!pOwner || !pCell || !pMovement || !pOwner->GetOwner() || pCharacter->IsPlayer() || IsLeftAlone(*pCharacter))
            continue;
        const auto cKnown = m_known.find(cSeen.Id);
        if (cKnown == m_known.end() || aNow - cKnown->second.Changed < kSettles)
            continue;

        const auto cHas = [&](const uint32_t aFlag) { return (cSeen.Flags & aFlag) != 0; };
        const bool cIsOwner = pOwner->GetOwner() == apPlayer;
        const bool cIsMounted = pCharacter->IsMount() || pCharacter->RidesOn;
        const bool cIsNear = IsNear(*pCell, acReport.WorldSpaceId, acReport.CellId, acReport.Center);
        const bool cIsHereForUs = IsSamePlace(*pCell, acReport.WorldSpaceId, acReport.CellId);

        if (cHas(Seen::kMine) != cIsOwner)
        {
            cFound(cEntity, cSeen.Id, Kind::kOwner, &cSeen);
            continue;
        }
        if (cSeen.Epoch != pOwner->OwnershipEpoch)
        {
            cFound(cEntity, cSeen.Id, Kind::kStale, &cSeen);
            continue;
        }
        if (cHas(Seen::kBuilding))
            continue;
        if (cHas(Seen::kDead) != pCharacter->IsDead())
        {
            cFound(cEntity, cSeen.Id, pCharacter->IsDead() ? Kind::kStands : cIsOwner ? Kind::kDied : Kind::kLies, &cSeen);
            continue;
        }

        // How the game that runs them sees them, for what the server itself doesn't know
        const Seen* pTheirs = nullptr;
        if (!cIsOwner && pOwner->GetOwner())
        {
            const auto cReport = m_reports.find(pOwner->GetOwner()->GetId());
            if (cReport != m_reports.end() && aNow - cReport->second.At < kFresh)
            {
                const auto cIt = cReport->second.People.find(cSeen.Id);
                pTheirs = cIt != cReport->second.People.end() && cIt->second.Flags & Seen::kBody ? &cIt->second : nullptr;
            }
        }

        if (cHas(Seen::kOff))
        {
            if (pTheirs && !(pTheirs->Flags & Seen::kOff) && cIsNear)
                cFound(cEntity, cSeen.Id, Kind::kOff, &cSeen);
            continue;
        }
        if (!cIsOwner && !cIsMounted && !pCharacter->IsDragon() && !cHas(Seen::kBusy) && aNow - cKnown->second.Checked < 1s)
        {
            // In that place for the server and somewhere else there, or the other way round. Or too far off
            const bool cIsHereForThem = !cHas(Seen::kElsewhere);
            const float cLimit = pCharacter->IsDead() ? kBodyAway : cHas(Seen::kFights) ? kAwayInFight : kAway;
            const bool cIsThere = IsLoaded(acReport.WorldSpaceId, acReport.Center, pMovement->Position.x, pMovement->Position.y) || IsLoaded(acReport.WorldSpaceId, acReport.Center, cSeen.Position.x, cSeen.Position.y);
            const bool cIsOff = cIsThere && cHas(Seen::kBody) && cIsHereForUs && cIsHereForThem && glm::distance(pMovement->Position, glm::vec3(cSeen.Position.x, cSeen.Position.y, cSeen.Position.z)) > cLimit;
            if (cIsOff || (cIsNear && !cIsHereForThem) || (!cIsHereForUs && cIsHereForThem && cHas(Seen::kBody)))
            {
                cFound(cEntity, cSeen.Id, Kind::kPlace, &cSeen);
                continue;
            }
        }
        if (cIsNear && !cHas(Seen::kBody) && !cHas(Seen::kElsewhere) && !cIsMounted)
        {
            cFound(cEntity, cSeen.Id, Kind::kNoBody, &cSeen);
            continue;
        }
        if (cSeen.Odd && cSeen.Odd < Around::kOddCount && !cHas(Seen::kBusy) && !cHas(Seen::kFights) && !cIsMounted)
        {
            // The floor is only looked at by the game that runs them, the others get them where that one has them
            if (cIsOwner || (cSeen.Odd != Around::kFloats && cSeen.Odd != Around::kSunk))
            {
                cFound(cEntity, cSeen.Id, Kind::kOdd, &cSeen, static_cast<Around::Odd>(cSeen.Odd));
                continue;
            }
        }
        // Whoever has a body in both games can be seen in both, also two squares away (Bjorlam beside his carriage, 29/12)
        if (!pTheirs || !cHas(Seen::kBody) || pCharacter->IsDead() || (!cIsNear && (!cIsHereForUs || !IsLoaded(acReport.WorldSpaceId, acReport.Center, pMovement->Position.x, pMovement->Position.y))))
            continue;
        if (cIsNear && cSeen.Wears && pTheirs->Wears && cSeen.Wears != pTheirs->Wears)
            cFound(cEntity, cSeen.Id, Kind::kWears, &cSeen);
        // One sits and the other stands. What the games note about it doesn't count, only what can be seen
        constexpr int kHipsOff = 14, kHeadOff = 22;
        if (cSeen.Hips && pTheirs->Hips && !((cSeen.Flags | pTheirs->Flags) & (Seen::kFights | Seen::kBusy)) && (std::abs(cSeen.Hips - pTheirs->Hips) > kHipsOff || std::abs(cSeen.Head - pTheirs->Head) > kHeadOff))
        {
            more = fmt::format(", head {} and hips {} there, {} and {} in the game that runs them, sits {} and {}", cSeen.Head, cSeen.Hips, pTheirs->Head, pTheirs->Hips, cHas(Seen::kSits), (pTheirs->Flags & Seen::kSits) != 0);
            cFound(cEntity, cSeen.Id, Kind::kSits, &cSeen);
            more.clear();
        }
        if (cIsNear && (cSeen.Flags ^ pTheirs->Flags) & Seen::kDrawn)
            cFound(cEntity, cSeen.Id, Kind::kDrawn, &cSeen);
    }

    // Who should be there and isn't
    if (acMessage.IsAll)
    {
        const auto view = m_world.view<CharacterComponent, OwnerComponent, CellIdComponent, MovementComponent>();
        for (const auto entity : view)
        {
            const uint32_t cId = World::ToInteger(entity);
            const auto& cCharacter = view.get<CharacterComponent>(entity);
            const auto& cOwner = view.get<OwnerComponent>(entity);
            const auto& cCell = view.get<CellIdComponent>(entity);
            const Player* pOwner = cOwner.GetOwner();
            if (!pOwner || acReport.People.count(cId) || IsLeftAlone(cCharacter) || (cCharacter.IsPlayer() && pOwner == apPlayer) || m_world.GetCharacterService().HasTakenAway(apPlayer, entity))
                continue;
            if (!IsNear(cCell, acReport.WorldSpaceId, acReport.CellId, acReport.Center) || !cCell.IsInRange(apPlayer->GetCellComponent(), cCharacter.IsDragon()))
                continue;
            const auto cKnown = m_known.find(cId);
            if (cKnown == m_known.end() || aNow - cKnown->second.Changed < (pOwner == apPlayer ? std::chrono::seconds(kSettlesHere) : std::chrono::seconds(kSettles)))
                continue;
            cFound(entity, cId, Kind::kMissing, nullptr);
        }
    }

    for (const Around::Case& cDone : m_rules.End(cPlayerId, aNow))
    {
        const std::string cTook = Around::Seconds(aNow - cDone.First);
        std::string end = cDone.Mended == Around::Time{} ? "gone after " + cTook + " without a repair"
                                                         : fmt::format("repaired after {}, tries {}, gone after {}", Around::Seconds(cDone.Mended - cDone.First), cDone.IsOpen ? "many" : std::to_string(cDone.Tries), cTook);
        if (cDone.Mended != Around::Time{} && m_rules.KeepsComing(cDone.Id, cDone.What, aNow))
        {
            end += ", KEEPS COMING BACK";
            spdlog::warn("Around: {} {} keeps coming back. Before: {}", Around::Label(cDone), cDone.Text, cDone.Before);
        }
        Write(cDone, end);
    }
}

void AroundService::Mend(Player* apPlayer, const entt::entity aEntity, const Around::Case& acCase, const Seen* apSeen) noexcept
{
    using Kind = Around::Kind;
    auto& characters = m_world.GetCharacterService();
    if (acCase.What == Kind::kUnknown)
    {
        NotifyRemoveCharacter remove{};
        remove.ServerId = acCase.Id;
        apPlayer->Send(remove);
        return;
    }

    const auto& cOwner = m_world.get<OwnerComponent>(aEntity);
    Player* const pOwner = cOwner.GetOwner();
    const bool cIsOwner = pOwner == apPlayer;
    const auto cTellDeath = [&](const bool aIsDead)
    {
        NotifyDeathStateChange notify{};
        notify.Id = acCase.Id;
        notify.OwnershipEpoch = cOwner.OwnershipEpoch;
        notify.IsDead = aIsDead;
        apPlayer->Send(notify);
    };
    const auto cTell = [&](const uint8_t aWhat)
    {
        NotifyAround notify{};
        notify.ServerId = acCase.Id;
        notify.What = aWhat;
        const auto& cCell = m_world.get<CellIdComponent>(aEntity);
        notify.WorldSpaceId = cCell.WorldSpaceId;
        notify.CellId = cCell.Cell;
        notify.Position = m_world.get<MovementComponent>(aEntity).Position;
        apPlayer->Send(notify);
    };

    switch (acCase.What)
    {
    case Kind::kMissing:
        if (!cIsOwner)
            characters.SendOnceMore(apPlayer, aEntity);
        else
        {
            // Not to a game that doesn't have them either, they'd only go back and forth. That one gets them sent first
            bool isElsewhere = false, isNowhere = false;
            const auto& cCell = m_world.get<CellIdComponent>(aEntity);
            for (const auto& [playerId, report] : m_reports)
            {
                if (playerId == apPlayer->GetId() || Around::Clock::now() - report.At > kFresh || !IsNear(cCell, report.WorldSpaceId, report.CellId, report.Center))
                    continue;
                (report.People.count(acCase.Id) ? isElsewhere : isNowhere) = true;
            }
            if (isElsewhere || !isNowhere)
                characters.PassOn(aEntity);
        }
        break;
    case Kind::kStale:
        if (!cIsOwner && apSeen && apSeen->Epoch < cOwner.OwnershipEpoch)
            characters.SendOnceMore(apPlayer, aEntity);
        else
            characters.CorrectOwner(pOwner, aEntity);
        break;
    case Kind::kOwner: characters.CorrectOwner(pOwner, aEntity); break;
    case Kind::kStands:
        if (cIsOwner)
            characters.CorrectOwner(pOwner, aEntity); // that also tells it what the body has on it
        else
            cTellDeath(true);
        break;
    case Kind::kLies: cTellDeath(false); break;
    case Kind::kDied:
        // Brought back, and that game didn't get it. Otherwise they died there, as if it had said so in time
        if (apSeen && apSeen->Flags & Seen::kStartsDead)
            m_world.GetWorldMemoryService().LiesFromStart(aEntity);
        if (!m_world.GetWorldMemoryService().TellRevived(apPlayer, aEntity))
        {
            RequestDeathStateChange request{};
            request.Id = acCase.Id;
            request.OwnershipEpoch = cOwner.OwnershipEpoch;
            request.IsDead = true;
            m_world.GetDispatcher().trigger(PacketEvent<RequestDeathStateChange>(&request, apPlayer));
        }
        break;
    case Kind::kNoBody:
        if (cIsOwner)
            cTell(NotifyAround::kAnew);
        else
        {
            NotifyRemoveCharacter remove{};
            remove.ServerId = acCase.Id;
            apPlayer->Send(remove);
            characters.SendOnceMore(apPlayer, aEntity);
        }
        break;
    case Kind::kPlace: cTell(NotifyAround::kPlace); break;
    case Kind::kSits:
    {
        const auto cReport = pOwner ? m_reports.find(pOwner->GetId()) : m_reports.end();
        if (cIsOwner || cReport == m_reports.end())
            break;
        const auto cTheirs = cReport->second.People.find(acCase.Id);
        if (cTheirs == cReport->second.People.end())
            break;
        const auto cIsDown = [](const Seen& acSeen) { return acSeen.Hips * 2 < acSeen.Head || acSeen.Head < 40; }; // sits or lies, by what can be seen
        const bool cSits = cIsDown(cTheirs->second);
        if (!cSits)
            characters.ForgetPose(aEntity); // nobody said that they got up
        if (!cSits || (apSeen && cIsDown(*apSeen)))
            cTell(NotifyAround::kStandUp); // also before they sit down another way
        const bool cIsKnown = cSits && characters.PlayPose(apPlayer, aEntity);
        if (cSits && (!cIsKnown || acCase.Tries > 1))
        {
            // The answer goes to everybody there, like any other move
            NotifyAround ask{};
            ask.ServerId = acCase.Id;
            ask.What = NotifyAround::kSayPose;
            pOwner->Send(ask);
            spdlog::info("Around: {} {:X} sits, asking {}", cIsKnown ? "it didn't help to say how" : "nobody said how", acCase.Id, NameOf(pOwner));
        }
        break;
    }
    case Kind::kOdd: cTell(acCase.How == Around::kFloats || acCase.How == Around::kSunk ? NotifyAround::kFloor : NotifyAround::kAnew); break;
    default: break;
    }
}

// Too much is wrong in one game and stays wrong: it loads the world anew, once in a while at most and never in a fight
void AroundService::LastResort(Player* apPlayer, const bool aIsInFight, const Around::Time aNow) noexcept
{
    Trouble& trouble = m_trouble[apPlayer->GetId()];
    const uint32_t cStuck = m_rules.CountStuck(apPlayer->GetId());
    if (cStuck < kManyWrong)
    {
        trouble.Since = {};
        return;
    }
    if (trouble.Since == Around::Time{})
        trouble.Since = aNow;
    if (aNow - trouble.Since < kWrongFor || aIsInFight || (trouble.Reloaded != Around::Time{} && aNow - trouble.Reloaded < kReloadEvery))
        return;
    trouble.Reloaded = aNow;
    trouble.Since = {};
    const bool cIsDone = bReload && bRepairs && m_world.GetWorldStoreService().Reload(apPlayer);
    spdlog::warn("Around: {} things stay wrong in the game of {}, {}", cStuck, NameOf(apPlayer), cIsDone ? "it loads the world anew" : "it should load the world anew");
    m_lines += fmt::format("{} | reload | | | {} things stay wrong in the game of {} | {} |\r\n", TimeText(), cStuck, NameOf(apPlayer), cIsDone ? "world loaded anew" : "world NOT loaded anew");
}

std::string AroundService::Describe(const Player* apPlayer, const entt::entity aEntity, const Seen* apSeen) const noexcept
{
    std::string who = "somebody";
    std::string where;
    const Player* pOwner = nullptr;
    if (m_world.valid(aEntity))
    {
        const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
        const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
        const auto* pOwnerComponent = m_world.try_get<OwnerComponent>(aEntity);
        pOwner = pOwnerComponent ? pOwnerComponent->GetOwner() : nullptr;
        const bool cHasForm = pForm && pForm->Id;
        const GameId cId = cHasForm ? pForm->Id : pCharacter ? pCharacter->BaseId.Id : GameId{};
        std::string plugin;
        if (cId && WorldFiles::ModIdToName(m_world, cId.ModId, plugin))
            who = fmt::format("{:06X} {}{}", cId.BaseId, plugin, cHasForm ? "" : " (made by the server)");
        if (pCharacter && pCharacter->IsPlayer())
            who = fmt::format("the player {}", NameOf(pOwner));
        if (const auto* pMovement = m_world.try_get<MovementComponent>(aEntity))
        {
            where = fmt::format(" at {:.0f} {:.0f} {:.0f}", pMovement->Position.x, pMovement->Position.y, pMovement->Position.z);
            if (apSeen && apSeen->Flags & Seen::kBody && !(apSeen->Flags & Seen::kElsewhere))
                where += fmt::format(", there {:.0f} units away", glm::distance(pMovement->Position, glm::vec3(apSeen->Position.x, apSeen->Position.y, apSeen->Position.z)));
        }
    }
    return fmt::format("{} ({:X}){} | in the game of {}, run by {}, flags {:X}", who, World::ToInteger(aEntity), where, NameOf(apPlayer), NameOf(pOwner), apSeen ? apSeen->Flags : 0);
}

void AroundService::Write(const Around::Case& acCase, const std::string& acEnd) noexcept
{
    m_lines += fmt::format("{} | {} | {} | {} | {} | {}\r\n", TimeText(), Around::Label(acCase), acCase.Cause, acCase.Text, acEnd, acCase.Before);
}

void AroundService::Command(const std::string& acLine) noexcept
{
    const auto out = spdlog::get("ConOut");
    std::istringstream line(acLine);
    std::string wish, value;
    line >> wish >> value;
    if (wish == "repair" && (value == "on" || value == "off"))
        bRepairs = value == "on";
    else if (wish == "reload" && (value == "on" || value == "off"))
        bReload = value == "on";
    else if (wish == "free" && (value == "on" || value == "off"))
    {
        bFreeStuck = value == "on";
        for (const Player* pPlayer : m_world.GetPlayerManager())
        {
            if (m_reports.count(pPlayer->GetId()))
                TellHangs(pPlayer);
        }
    }
    else if (wish == "hangs")
    {
        std::vector<const Spot*> spots;
        for (const auto& [key, spot] : m_spots)
            spots.push_back(&spot);
        std::stable_sort(spots.begin(), spots.end(), [](const Spot* apA, const Spot* apB) { return apA->Times > apB->Times; });
        for (size_t i = 0; i < std::min<size_t>(spots.size(), 30); ++i)
            out->info("{} times, {} of them for good: {}", spots[i]->Times, spots[i]->Stays, spots[i]->Text);
    }
    else if (wish == "now")
    {
        for (const auto& [key, found] : m_rules.GetCases())
        {
            if (!found.Cause.empty())
                out->info("{} {}, since {}, repairs {}{}", Around::Label(found), found.Text, Around::Seconds(Around::Clock::now() - found.First), found.Tries, found.IsOpen ? ", OPEN" : "");
        }
    }
    else
    {
        for (const std::string& cLine : m_rules.Summary())
            out->info("{}", cLine);
    }
    out->info("{} games are compared, repairs {}, freeing those who hang {}, loading the world anew {}. {} differences were gone at the next look", m_reports.size(), bRepairs ? "on" : "off", bFreeStuck ? "on" : "off", bReload ? "on" : "off", m_rules.GetBlinks());
}
