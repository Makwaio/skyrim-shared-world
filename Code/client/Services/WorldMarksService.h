#pragma once

#include <Structs/WorldMark.h>

#include <map>
#include <vector>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct ActivateEvent;
struct LockChangeEvent;
struct NotifyWorldMarks;
struct TESObjectREFR;

/**
 * Shared world, things: what one player takes from a table, picks, unlocks or leaves open is taken, picked, unlocked and
 * open for the others too, whenever they get there. The server keeps the list, this applies it as places load.
 */
struct WorldMarksService
{
    WorldMarksService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~WorldMarksService() noexcept = default;

    TP_NOCOPYMOVE(WorldMarksService);

    // While this service pulls a lever someone else had pulled: not something to pass on
    static bool IsApplying() noexcept;
    // The player opened a book in the world: they may take it
    void OnBookOpened(uint32_t aFormId) noexcept;

    // A world save was loaded: whatever was turned is turned in there
    void ForgetTurns() noexcept { m_pillars.clear(); }

    // Doors and plants this game had different from everybody else, and put right. For AroundService
    struct Mended
    {
        uint32_t FormId{};
        uint8_t Kind{}, Tries{};
        float Took{};
    };
    [[nodiscard]] std::vector<Mended> TakeMended() noexcept { return std::exchange(m_mended, {}); }

    // This player's doing
    void Report(const TESObjectREFR* apObject, uint8_t aKind, bool aMoved = false) noexcept;

    // Runs a function without arguments of the scripts on this thing, those that have it
    // For tests: what the scripts of traps and coffins say, a line for each
    static std::string DescribeScripts() noexcept;
    static void RunScript(const TESObjectREFR* apObject, const char* apFunction) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnActivate(const ActivateEvent& acEvent) noexcept;
    void OnLockChange(const LockChangeEvent& acEvent) noexcept;
    void OnMarks(const NotifyWorldMarks& acMessage) noexcept;

  private:
    using TimePoint = std::chrono::steady_clock::time_point;

    struct Mark
    {
        uint8_t Kind{};
        bool Applied{}; // since the place loaded
        TimePoint Due{}; // levers wait until what they move is there too
        bool Moved{}; // by a button. Looked at last, a lever may have done it already
        TimePoint Off{}; // since when it isn't like that in this game
        uint8_t Tries{}; // how often it was put right since the place loaded
    };

    // Puzzle pillars have three sides, and only say whether they turned an odd or an even number of times
    struct Pillar
    {
        bool Known{};
        bool Open{};
        uint8_t Turns{};  // in this game, 0 to 2
        uint8_t Wanted{}; // in the shared world
        TimePoint LastTurn{};
        TimePoint WantedAt{};
        TimePoint Used{}; // by this player
        TimePoint Loaded{};
    };

    void Look(uint32_t aFormId) noexcept;
    [[nodiscard]] bool IsOff(TESObjectREFR* apObject, const Mark& acMark) const noexcept;
    void ReportMoved(uint32_t aButton, bool aSprangBack, bool aDoorsOnly) noexcept;
    void UpdatePillars() noexcept;
    void UpdateValues() noexcept;
    void UpdateScripts() noexcept;
    void UpdateNpcDoors() noexcept;
    [[nodiscard]] bool IsScripted(uint32_t aFormId) const noexcept;
    void UpdateRolled() noexcept;
    void CompareRolled(const Vector<std::pair<uint32_t, uint32_t>>& acLoaded, bool aInterior) noexcept;
    void UpdateFollowers() noexcept;
    void LetGo(uint32_t aFormId) noexcept;
    static void Apply(TESObjectREFR* apObject, uint8_t aKind, bool aAgain = false, bool aMoved = false) noexcept;

    World& m_world;
    TransportService& m_transport;

    std::map<uint32_t, Mark> m_marks;     // form id in this game
    std::vector<Mended> m_mended;
    std::map<uint32_t, TimePoint> m_look; // just used by the player: see what became of it
    struct Used
    {
        bool Open;
        bool Lever;
    };
    std::map<uint32_t, Used> m_levers;    // of those, everything Skyrim calls open or closed: which it was before, and is it a lever
    // Doors that people of this game went through. They close them behind them, so it only counts once the door is at rest
    struct NpcDoor
    {
        TimePoint Used{};
        TimePoint Since{};
        bool Open{};
    };
    std::map<uint32_t, NpcDoor> m_npcDoors;
    std::map<uint32_t, std::vector<std::pair<uint32_t, bool>>> m_before; // the gates and doors around when a button was used, open or not
    std::map<uint32_t, Pillar> m_pillars;
    std::map<uint32_t, uint32_t> m_rolled; // loose things the game picks from a list, and what they are for everyone
    // Global variables. Changed: what this game made of it and since when, it only goes to the server once it stays
    struct Value
    {
        float Known{};
        float Changed{};
        TimePoint Since{};
    };
    std::map<uint32_t, Value> m_values;
    // Traps and coffins around, and gates that something else than a player moves
    struct Script
    {
        std::string Known;
        std::string State; // as it is, and since when
        float KnownCount{};
        float Count{};
        TimePoint Since{};
        TimePoint Seen{};
        bool Gate{};
        bool Moved{};       // since the place loaded
        uint8_t PoseTries{}; // coffin lids: how often the picture was put right, and when
        TimePoint PoseAt{};
    };
    std::map<uint32_t, Script> m_scripts;
    std::map<uint32_t, std::pair<std::string, float>> m_scriptsFromServer;
    TimePoint m_lastScripts{};
    std::map<uint32_t, float> m_valuesFromServer;
    TimePoint m_lastValues{};
    uint32_t m_nextCell{};
    TimePoint m_lastRolled{};
    uint32_t m_followers[2]{};            // as the server knows them
    uint32_t m_lastActivated{};
    TimePoint m_lastActivatedAt{};
    TimePoint m_lastLockpicking{};
    TimePoint m_lastCheck{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_activateConnection;
    entt::scoped_connection m_lockConnection;
    entt::scoped_connection m_marksConnection;
};
