#pragma once

#include <Messages/NotifyExecution.h>
#include <Structs/ExecutionGround.h>

#include <chrono>
#include <map>
#include <set>

struct Actor;
struct DisconnectedEvent;
struct TESForm;
struct TESObjectREFR;
struct TransportService;
struct UpdateEvent;
struct World;

/**
 * @brief The block of a city, whoever kneels at it, whoever has the axe, the line behind them, and the people who watch.
 *
 * The server says who and how far it is (NotifyExecution). Every game puts up the block and plays the same scene by itself,
 * the one Skyrim begins with. Whoever has somebody in their game also walks them to their place and holds them there.
 */
struct ExecutionService
{
    using Clock = std::chrono::steady_clock;

    ExecutionService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~ExecutionService() noexcept = default;

    TP_NOCOPYMOVE(ExecutionService);

    // One of our blocks. Using it is for OnBlock, the game would have the player sit down on it
    [[nodiscard]] static bool IsBlock(const TESObjectREFR* apThing) noexcept;
    void OnBlock() noexcept;
    // Somebody who is to die. Using them is for OnCondemned: they can be spared
    [[nodiscard]] static bool IsCondemned(const TESObjectREFR* apThing) noexcept;
    // A blow at one of them: nothing but the axe takes their life
    [[nodiscard]] static bool Refuses(const TESObjectREFR* apThing, const TESObjectREFR* apHitter) noexcept;
    void OnCondemned(uint32_t aFormId) noexcept;

    // For tests: server ids are found by the ids of this game
    void TestStart(uint32_t aVictimId, uint32_t aHeadsmanId) noexcept;
    void TestReport() const noexcept;

private:
    struct Body // of anybody who has a place here
    {
        uint32_t FormId{};
        bool IsHeld{}, IsWalking{}, IsThere{};
        Clock::time_point NextStep{}, NextPose{};
    };
    struct Guest : Body
    {
        bool IsOut{};
        uint32_t ReactedTo{}; // whose death
        uint8_t Does{};       // whoever doesn't just watch: NotifyExecution::How
        uint8_t Place{};
    };
    struct Waiting : Body // in the line, or let go
    {
        uint8_t Place{};
        bool IsFree{}, HasLeft{};
        Clock::time_point FreeSince{};
    };
    struct Lead : Body // whoever dies, whoever has the axe, and the guard who pushes
    {
        bool HasHood{}, IsLocked{}, IsReady{}; // ready: in the movement they wait in
        Clock::time_point ReadyAt{};
    };
    struct Show
    {
        NotifyExecution::Show What{};
        Clock::time_point Since{};
        Lead Victim{}, Headsman{}, Warden{};
        std::map<uint32_t, Waiting> Line; // by server id
        std::map<uint32_t, Guest> Guests, Stirs;
        uint32_t CutId{}, KilledId{}, AsideId{};
        Clock::time_point NextFight{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnNotify(const NotifyExecution& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    void KeepBlocks(Clock::time_point aNow) noexcept;
    void TakeAway(size_t aCity) noexcept;
    void Take(Show& aShow, const NotifyExecution::Show& acWhat, Clock::time_point aNow) noexcept;
    void Play(Show& aShow, Clock::time_point aNow) noexcept;
    void PlayLead(Show& aShow, Lead& aLead, uint32_t aServerId, ExecutionGround::Mark aMark, Clock::time_point aNow) noexcept;
    void PlayEnd(Show& aShow, Clock::time_point aNow) noexcept;
    void Wait(Show& aShow, uint32_t aServerId, Waiting& aWaiting, Clock::time_point aNow) noexcept;
    void Watch(Show& aShow, uint32_t aServerId, Guest& aGuest, const ExecutionGround::Place& acPlace, Clock::time_point aNow) noexcept;
    // Walks somebody of this game there and holds them. True once they stand there
    bool Send(Body& aBody, Actor* apActor, const ExecutionGround::Place& acPlace, float aNear, Clock::time_point aNow) noexcept;
    void Hold(Body& aBody, Actor* apActor, bool aIsHeld) noexcept;
    void LetGo(Body& aBody, Actor* apActor, bool aIsPosed) noexcept;
    void PutHood(Lead& aLead, Actor* apActor, bool aIsOn) noexcept;
    void Release(Lead& aLead) noexcept;
    void Release(Guest& aGuest) noexcept;
    void Finish(Show& aShow) noexcept;
    void Send(uint8_t aKind, uint8_t aCity, uint32_t aWho = 0, uint32_t aBy = 0) noexcept;

    World& m_world;
    TransportService& m_transport;
    uint16_t m_blocks{};
    std::map<uint8_t, Show> m_shows;     // by city
    std::map<size_t, uint32_t> m_refs;   // our own blocks, by city
    std::map<size_t, Clock::time_point> m_nextTry;
    Clock::time_point m_nextStep{}, m_nextUse{}, m_askedAt{};
    uint32_t m_asked{}; // whom this player may want to spare

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_notifyConnection;
    entt::scoped_connection m_disconnectedConnection;
};
