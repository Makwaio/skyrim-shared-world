#pragma once

#include <Events/PacketEvent.h>
#include <DateTime.h>
#include <Structs/GameId.h>

struct World;
struct UpdateEvent;
struct PlayerJoinEvent;
struct PlayerLeaveEvent;
struct RequestTimeSkip;
struct Player;

/**
 * @brief Manages time and date of the world.
 */
class CalendarService
{
public:
    CalendarService(World& aWorld, entt::dispatcher& aDispatcher);

    // we use these types for SOL
    // this is done this way because SOL
    // provides direct support for these
    using TTime = std::pair<int, int>;
    using TDate = std::tuple<int, int, int>;

    bool SetTime(int aHour, int aMinutes, float aScale) noexcept;
    bool SetDate(int aDay, int aMonth, float aYear) noexcept;

    // returns hours, minutes
    TTime GetTime() const noexcept;
    static TTime GetRealTime() noexcept;

    // returns dd/mm/yy
    TDate GetDate() const noexcept;

    [[nodiscard]] float GetDays() const noexcept { return m_dateTime.GetTimeInDays(); }
    // Whether that is the shared world's date yet: the server starts with one of its own
    [[nodiscard]] bool HasDate() const noexcept { return m_daysPassed > 0.0; }
    // How old it is, and the same after a restart
    [[nodiscard]] double GetDaysPassed() const noexcept { return m_daysPassed; }
    [[nodiscard]] float GetHour() const noexcept { return m_dateTime.m_timeModel.Time; }
    // One player whose clock says something else
    void SendTime(const Player* apPlayer) const noexcept;
    float GetTimeScale() const noexcept { return m_dateTime.m_timeModel.TimeScale; }
    bool SetTimeScale(float aScale) noexcept;
    // Shared world: a player has loaded it. The one furthest along is right, it only goes forward.
    void OnWorldTime(double aDaysPassed, uint32_t aDay, uint32_t aMonth, uint32_t aYear) noexcept;

private:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnPlayerJoin(const PlayerJoinEvent&) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent&) noexcept;
    void OnTimeSkipRequest(const PacketEvent<RequestTimeSkip>&) noexcept;
    void UpdateTimeSkip() noexcept;
    void SendTimeResync() noexcept;
    // Shared world: the clock goes on where the server stopped, and not where the last player saved
    void ReadClock() noexcept;
    void WriteClock() noexcept;

    DateTime m_dateTime;
    uint64_t m_lastTick = 0;
    double m_daysPassed = 0.0;
    uint64_t m_clockAt = 0;
    bool m_clockRead = false;
    bool m_isClockFromFile = false; // and no player has brought their world yet
    bool m_timeSetFromFirstPlayer = false;
    TiltedPhoques::Map<Player*, float> m_timeSkipRequests;

    World& m_world;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_joinConnection;
    entt::scoped_connection m_leaveConnection;
    entt::scoped_connection m_timeSkipConnection;
};
