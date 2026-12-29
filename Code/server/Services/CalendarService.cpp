#include <Services/CalendarService.h>

#include <GameServer.h>
#include <World.h>

#include <Events/PlayerJoinEvent.h>
#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyTimeSkip.h>
#include <Messages/RequestTimeSkip.h>
#include <Messages/ServerTimeSettings.h>

#include <sstream>

#include "Game/Player.h"

CalendarService::CalendarService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&CalendarService::OnUpdate>(this);
    m_joinConnection = aDispatcher.sink<PlayerJoinEvent>().connect<&CalendarService::OnPlayerJoin>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&CalendarService::OnPlayerLeave>(this);
    m_timeSkipConnection = aDispatcher.sink<PacketEvent<RequestTimeSkip>>().connect<&CalendarService::OnTimeSkipRequest>(this);
}

void CalendarService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_lastTick)
        m_lastTick = GameServer::Get()->GetTick();
    if (!m_clockRead)
    {
        m_clockRead = true;
        ReadClock();
    }

    auto now = GameServer::Get()->GetTick();

    // client got ahead, we wait
    if (now < m_lastTick)
        return;

    auto delta = now - m_lastTick;
    m_lastTick = now;
    m_dateTime.Update(delta);
    if (m_daysPassed > 0.0)
        m_daysPassed += m_dateTime.GetDeltaTime(delta) / 24.0;
    if (now - m_clockAt >= 15000)
    {
        m_clockAt = now;
        WriteClock();
    }
}

void CalendarService::ReadClock() noexcept
{
    const auto& store = m_world.GetWorldStoreService();
    std::error_code ec;
    std::string text;
    if (!store.IsEnabled() || !std::filesystem::exists(store.WorldDir() / "world.ess", ec) || !WorldFiles::Read(store.WorldDir() / "clock.txt", text))
        return;

    std::istringstream file(text);
    double days = 0.0;
    float time = -1.f;
    uint32_t day = 0, month = 12, year = 0;
    if (!(file >> days >> time >> day >> month >> year) || !(days > 0.0 && days < 1000000.0) || !(time >= 0.f && time < 24.f) || day < 1 || month > 11 || year > 9999 || day > DateTime::GetNumberOfDaysByMonthIndex(month))
    {
        spdlog::warn("Shared world: clock.txt makes no sense, the first player brings the date");
        return;
    }
    m_daysPassed = days;
    m_dateTime.m_timeModel.Time = time;
    m_dateTime.m_timeModel.Day = day;
    m_dateTime.m_timeModel.Month = month;
    m_dateTime.m_timeModel.Year = year;
    m_timeSetFromFirstPlayer = true;
    m_isClockFromFile = true;
    spdlog::info("Shared world: the clock goes on at {:.2f} days", days);
}

void CalendarService::WriteClock() noexcept
{
    const auto& store = m_world.GetWorldStoreService();
    if (m_daysPassed <= 0.0 || !store.IsEnabled())
        return;
    const auto& time = m_dateTime.m_timeModel;
    WorldFiles::Write(store.WorldDir() / "clock.txt", fmt::format("{:.6f} {:.5f} {} {} {}\n", m_daysPassed, time.Time, time.Day, time.Month, time.Year));
}

void CalendarService::OnPlayerJoin(const PlayerJoinEvent& acEvent) noexcept
{
    ServerTimeSettings timeMsg;
    // the player with the furthest date is used
    // Not once the shared world has its date: this is still the one of their own save
    bool playerHasFurthestTime = m_daysPassed == 0.0 && acEvent.PlayerTime.GetTimeInDays() > m_dateTime.GetTimeInDays();

    if (playerHasFurthestTime)
    {
        // Note that this doesn't set timescale because the server config should set that.
        if (!m_timeSetFromFirstPlayer)
        {
            m_dateTime.m_timeModel.Time = acEvent.PlayerTime.m_timeModel.Time;
            m_timeSetFromFirstPlayer = true;
        }
        m_dateTime.m_timeModel.Day = acEvent.PlayerTime.m_timeModel.Day;
        m_dateTime.m_timeModel.Month = acEvent.PlayerTime.m_timeModel.Month;
        m_dateTime.m_timeModel.Year = acEvent.PlayerTime.m_timeModel.Year;
    }
    timeMsg.timeModel.TimeScale = m_dateTime.m_timeModel.TimeScale;
    timeMsg.timeModel.Time = m_dateTime.m_timeModel.Time;
    timeMsg.timeModel.Day = m_dateTime.m_timeModel.Day;
    timeMsg.timeModel.Month = m_dateTime.m_timeModel.Month;
    timeMsg.timeModel.Year = m_dateTime.m_timeModel.Year;
    timeMsg.DaysPassed = static_cast<float>(m_daysPassed);

    if (playerHasFurthestTime)
        GameServer::Get()->SendToPlayers(timeMsg);
    else
        acEvent.pPlayer->Send(timeMsg);
}

bool CalendarService::SetTime(int aHours, int aMinutes, float aScale) noexcept
{
    m_dateTime.m_timeModel.TimeScale = aScale;

    if (aHours >= 0 && aHours <= 23 && aMinutes >= 0 && aMinutes <= 59)
    {
        // encode time as skyrim time
        auto minutes = static_cast<float>(aMinutes) * 0.17f;
        minutes = floor(minutes * 100) / 1000;
        m_dateTime.m_timeModel.Time = static_cast<float>(aHours) + minutes;

        SendTimeResync();

        GameServer::Get()->GetWorld().GetScriptService().HandleSetTime(aHours, aMinutes, aScale);
        return true;
    }
    return false;
}

bool CalendarService::SetDate(int aDay, int aMonth, float aYear) noexcept
{
    if (aMonth >= 0 && aMonth < 12 && aYear >= 0 && aYear <= 999)
    {
        auto maxDays = m_dateTime.GetNumberOfDaysByMonthIndex(aMonth);
        if (aDay >= 0 && aDay < maxDays)
        {
            m_dateTime.m_timeModel.Day = aDay;
            m_dateTime.m_timeModel.Month = aMonth;
            m_dateTime.m_timeModel.Year = aYear;
            SendTimeResync();
            return true;
        }
    }
    return false;
}

void CalendarService::OnWorldTime(double aDaysPassed, uint32_t aDay, uint32_t aMonth, uint32_t aYear) noexcept
{
    if (!(aDaysPassed > 0.0 && aDaysPassed < 1000000.0) || aMonth > 11 || aDay < 1 || aDay > 31 || aYear > 9999)
        return;
    if (aDaysPassed > m_daysPassed)
    {
        const bool cFirst = m_daysPassed == 0.0 || (m_isClockFromFile && aDaysPassed - m_daysPassed > 0.5); // or a world from elsewhere, further along than the clock
        spdlog::info("Shared world: {} days old, was {} here", aDaysPassed, m_daysPassed);
        m_daysPassed = aDaysPassed;
        if (cFirst)
        {
            m_dateTime.m_timeModel.Day = aDay;
            m_dateTime.m_timeModel.Month = aMonth;
            m_dateTime.m_timeModel.Year = aYear;
        }
    }
    m_isClockFromFile = false;
    SendTimeResync();
}

void CalendarService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    m_timeSkipRequests.erase(acEvent.pPlayer);

    if (!m_timeSkipRequests.empty())
        UpdateTimeSkip();
}

void CalendarService::OnTimeSkipRequest(const PacketEvent<RequestTimeSkip>& acMessage) noexcept
{
    const float hours = acMessage.Packet.Hours;

    if (hours > 0.f && hours <= 24.f)
        m_timeSkipRequests[acMessage.pPlayer] = hours;
    else if (!m_timeSkipRequests.erase(acMessage.pPlayer))
        return;

    UpdateTimeSkip();
}

void CalendarService::UpdateTimeSkip() noexcept
{
    NotifyTimeSkip notify;
    notify.Hours = 24.f;
    notify.ReadyCount = m_timeSkipRequests.size();

    for (const auto& [pPlayer, hours] : m_timeSkipRequests)
        notify.Hours = std::min(notify.Hours, hours);

    uint32_t playerCount = 0;
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer->GetCellComponent())
            ++playerCount;
    }

    // On public servers one player who never waits shouldn't block everyone, so a majority is enough.
    notify.RequiredCount = GameServer::Get()->IsPublicServer() ? playerCount / 2 + 1 : playerCount;

    GameServer::Get()->SendToLoaded(notify);

    if (notify.ReadyCount == 0 || notify.ReadyCount < notify.RequiredCount)
        return;

    m_timeSkipRequests.clear();
    m_dateTime.AddHours(notify.Hours);
    if (m_daysPassed > 0.0)
        m_daysPassed += notify.Hours / 24.0;
    SendTimeResync();
}

void CalendarService::SendTime(const Player* apPlayer) const noexcept
{
    ServerTimeSettings timeMsg;
    timeMsg.timeModel = m_dateTime.m_timeModel;
    timeMsg.DaysPassed = static_cast<float>(m_daysPassed);
    apPlayer->Send(timeMsg);
}

void CalendarService::SendTimeResync() noexcept
{
    ServerTimeSettings timeMsg;
    timeMsg.timeModel.TimeScale = m_dateTime.m_timeModel.TimeScale;
    timeMsg.timeModel.Time = m_dateTime.m_timeModel.Time;
    timeMsg.timeModel.Day = m_dateTime.m_timeModel.Day;
    timeMsg.timeModel.Month = m_dateTime.m_timeModel.Month;
    timeMsg.timeModel.Year = m_dateTime.m_timeModel.Year;
    timeMsg.DaysPassed = static_cast<float>(m_daysPassed);
    GameServer::Get()->SendToLoaded(timeMsg);
}

CalendarService::TTime CalendarService::GetTime() const noexcept
{
    const auto hour = floor(m_dateTime.m_timeModel.Time);
    const auto minutes = (m_dateTime.m_timeModel.Time - hour) / 17.f;

    const auto flatMinutes = static_cast<int>(ceil((minutes * 100.f) * 10.f));
    return {static_cast<int>(hour), flatMinutes};
}

CalendarService::TTime CalendarService::GetRealTime() noexcept
{
    const auto t = std::time(nullptr);
    int h = (t / 3600) % 24;
    int m = (t / 60) % 60;
    return {h, m};
}

CalendarService::TDate CalendarService::GetDate() const noexcept
{
    return {m_dateTime.m_timeModel.Day, m_dateTime.m_timeModel.Month, m_dateTime.m_timeModel.Year};
}

bool CalendarService::SetTimeScale(float aScale) noexcept
{
    if (aScale >= 0.f && aScale <= 1000.f)
    {
        m_dateTime.m_timeModel.TimeScale = aScale;

        ServerTimeSettings timeMsg;
        timeMsg.timeModel.TimeScale = m_dateTime.m_timeModel.TimeScale;
        timeMsg.timeModel.Time = m_dateTime.m_timeModel.Time;
        timeMsg.timeModel.Day = m_dateTime.m_timeModel.Day;
        timeMsg.timeModel.Month = m_dateTime.m_timeModel.Month;
        timeMsg.timeModel.Year = m_dateTime.m_timeModel.Year;
    timeMsg.DaysPassed = static_cast<float>(m_daysPassed);
        GameServer::Get()->SendToPlayers(timeMsg);
        return true;
    }

    return false;
}
