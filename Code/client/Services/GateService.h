#pragma once

#include <Messages/NotifyGates.h>
#include <Structs/CityGate.h>

#include <array>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct DisconnectedEvent;
struct Actor;
struct TESObjectREFR;
struct TESForm;
struct NiPoint3;

/**
 * @brief The gates of cities and settlements, and the battering rams in front of them, as the server says they stand.
 *
 * Nobody opens or shuts such a gate by hand. When it's shut, a guard lets people through a small door: everybody out, and in
 * whoever the server says. Hits on a gate or a ram only go to the server, which has their health.
 */
struct GateService
{
    using Clock = std::chrono::steady_clock;

    enum class Answer : uint8_t
    {
        kNoGate,
        kDone, // the game has nothing left to do
        kGame, // the game goes on, but nobody else has to hear of it
    };
    enum class State : uint8_t // Gates::State on the server
    {
        kOpen,
        kShut,
        kBroken,
    };
    enum class Hit : uint8_t // Gates::Hit
    {
        kBlade,
        kGreatsword,
        kAxe,
        kBlunt,
        kArrow,
        kSpell,
        kFire,
        kHand,
    };

    GateService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~GateService() noexcept;

    TP_NOCOPYMOVE(GateService);

    // On any thread: somebody uses the door
    [[nodiscard]] static Answer OnActivate(const TESObjectREFR* apDoor, const Actor* apActor) noexcept;
    [[nodiscard]] static bool IsGate(uint32_t aFormId) noexcept;

    // The shut gate somebody who comes from outside stands in front of. Nullptr: the way is open, or they're inside
    [[nodiscard]] const CityGate* InTheWay(size_t aPlace, const NiPoint3& acAt) const noexcept;
    [[nodiscard]] bool IsShutIn(size_t aPlace) const noexcept; // every gate of it, and no hole in the wall
    // Which of the shut gates a group goes for: where their ram is, one group in four draws them off at another one. Without a ram they
    // spread over those that aren't far, the weaker one first. apLast: where they were sent before, they stay with it
    [[nodiscard]] const CityGate* GapNear(size_t aPlace, const NiPoint3& acAt) const noexcept; // the closest way in that isn't shut: a gate, or a hole in the wall
    [[nodiscard]] const CityGate* PickGate(size_t aPlace, const NiPoint3& acAt, uint32_t aGroup, uint32_t aSides, const CityGate* apLast, uint32_t aNoWay = 0) const noexcept; // aNoWay: a bit for the number of each gate he gets nowhere to
    // One of them is inside and the other isn't, and nobody gets through
    [[nodiscard]] bool AreApart(size_t aPlace, const NiPoint3& acA, const NiPoint3& acB) const noexcept;
    // A ram on its way to that gate or in front of it, that needs men
    struct Pick
    {
        uint32_t Id{};
        NiPoint3 At{};
        size_t Number{}; // which one at this gate, everybody counts them alike
        bool IsFull{};   // eight others are at it
    };
    // The one of theirs he's already at, or the closest. aSides: a bit for each side whose rams are theirs
    [[nodiscard]] std::optional<Pick> RamFor(const CityGate& acGate, const Actor& acActor, uint32_t aSides) const noexcept;

    // Behind the open gate: one that this soldier pushes on to the barracks, or could, because it needs men and he's close by
    [[nodiscard]] const CityGate* GoesOn(size_t aPlace, const Actor& acActor, uint32_t aSides) const noexcept;

    // ---- The men at a ram. Those this game moves walk with it: one leads, the others keep their places beside and behind them
    // One of their rams at that place that isn't there yet still needs him: he has a place at it, or there's one left and it isn't far
    [[nodiscard]] bool NeedsHim(size_t aPlace, const Actor& acActor, uint32_t aSides) const noexcept;
    enum class Crew : uint8_t
    {
        kNone,   // no ram, or it has its men
        kLeads,  // goes to aLead, the battle takes them there
        kWalks,  // is seen to from here
    };
    Crew Push(Actor* apActor, const CityGate& acGate, uint32_t aRamId, NiPoint3& aLead, float& aTurn) noexcept;
    void Leave(uint32_t aActorId) noexcept;
    // Before a picture is drawn: whoever stands at a ram has their hands on it, and goes with the log as it swings
    void Pose() noexcept;
    struct Winch // where one of the two men of a trebuchet stands
    {
        NiPoint3 At{};
        float Turn{};
        size_t Slot{};
    };
    // Two men stay with a trebuchet of those sides. Where he stands when he's one of them, nothing for everybody else
    [[nodiscard]] std::optional<Winch> WinchFor(Actor* apActor, uint32_t aSides) noexcept;

    // The game's own hit, with what and by whom. From its event
    void OnHit(TESObjectREFR* apHit, const TESObjectREFR* apHitter, uint32_t aSource, uint32_t aProjectile) noexcept;
    [[nodiscard]] std::string Report() const noexcept;
    [[nodiscard]] const std::map<uint8_t, uint8_t>& FolkOrders() const noexcept { return m_folk; } // NotifyGates::Folk, for NpcFolk.inl
    [[nodiscard]] const std::set<uint8_t>& HallPlaces() const noexcept { return m_hall; } // where the bell sends the villagers in
    [[nodiscard]] const std::map<uint8_t, uint8_t>& Garrisons() const noexcept { return m_garrisons; } // and the soldiers: place, side
    [[nodiscard]] const std::map<uint32_t, NotifyGates::Man>& FolkSingles() const noexcept { return m_folkMen; }
    [[nodiscard]] bool RingsNear() const noexcept { return !m_rung.empty(); } // a bell: a good reason for a weapon (NpcSteel.inl)

private:
    struct Known
    {
        std::optional<NotifyGates::Gate> Is;
        Clock::time_point NextTry{};
        uint32_t Tries{}; // a door far away doesn't move at all
    };
    struct Ram
    {
        NotifyGates::Ram Is{};
        Clock::time_point SaidAt{};
        double Way{-1.};
        uint32_t FrameId{}, LogId{}; // the references of its picture
        bool IsReady{};
        uint32_t Blows{};
        Clock::time_point NextTry{}, NextMove{}, SwingAt{};
        bool HasHit{};
        bool IsInAir{}, IsReloaded{true}; // a trebuchet: the stone it threw (LogId)
    };
    struct Mine // one of this game's men at a ram
    {
        uint32_t RamId{}, Slot{};
        Clock::time_point Seen{}, NextOrder{};
        Clock::time_point Late{}; // since when he hasn't been at his place
        float Off{1e9f};          // how far he is from it
    };
    struct Hands // somebody who is drawn holding a ram
    {
        uint32_t ActorId{}, RamId{}, Slot{};
        float How{};               // 0 to 1
        std::array<float, 3> Left{}; // where their body was left: still there means nothing has moved since
    };
    struct Pass
    {
        uint32_t ActorId{};
        size_t Gate{};
        bool IsOut{};
        Clock::time_point At{};
    };
    struct Label // for the display
    {
        std::string Name, Detail;
        float Part{};
        bool IsBig{}, IsMending{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnGates(const NotifyGates& acMessage) noexcept;
    void OnDraw() noexcept;

    [[nodiscard]] TESObjectREFR* DoorOf(size_t aGate) const noexcept;
    void KeepDoor(size_t aGate, Clock::time_point aNow) noexcept;
    // The walls of villages are all there, hidden. Those the server says are raised are shown
    void KeepWalls(Clock::time_point aNow) noexcept;
    void AskedAt(size_t aGate, uint32_t aActorId) noexcept;
    void Let(const Pass& acPass) noexcept;
    void WatchSwing(Clock::time_point aNow) noexcept;
    void Strike(size_t aGate, uint32_t aRam, Hit aWith, uint32_t aDamage) noexcept;
    void MoveRam(Ram& aRam, double aSeconds, Clock::time_point aNow) noexcept;
    [[nodiscard]] double EndOf(const Ram& acRam) const noexcept; // how far it can roll now
    TESObjectREFR* KeepPiece(uint32_t& aRefId, uint32_t aBase, const NiPoint3& acAt) noexcept;
    void TakeAway(Ram& aRam) noexcept;
    void WriteLabels() noexcept;
    void Toll(Clock::time_point aNow) noexcept;
    void WatchCrews(Clock::time_point aNow) noexcept;
    // What lies in the way of a broken gate
    void KeepDebris(size_t aGate) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::vector<Known> m_gates;
    std::array<bool, 256> m_raised{}; // by place
    bool m_isTold{};                  // the server has said which
    Clock::time_point m_nextWalls{};
    std::unordered_map<uint32_t, Ram> m_rams;
    std::unordered_map<size_t, uint32_t> m_debris; // the reference, by gate
    std::vector<Pass> m_passes;
    std::unordered_map<uint32_t, Mine> m_mine; // by actor
    struct WinchMan
    {
        uint32_t Who{};
        Clock::time_point Heard{}, CloserAt{};
        float Closest{};
        bool IsThere{};
        uint32_t Bidder{}; // who would be there first, of those asked in the last second
        float Bid{};
        Clock::time_point BidSince{};
    };
    std::unordered_map<uint32_t, std::array<WinchMan, 2>> m_winches; // by trebuchet: who is on each side of it
    std::unordered_map<uint32_t, Clock::time_point> m_noWinch;       // who got nowhere to one, and until when he is not asked again
    std::unordered_map<uint32_t, uint32_t> m_leads; // by ram, the one the others keep their distance to
    std::unordered_map<uint32_t, Clock::time_point> m_tooLate; // who didn't get to his place, until when somebody else has it
    std::vector<Hands> m_hands;
    Clock::time_point m_nextCrews{}, m_lastPose{};
    std::unordered_map<uint32_t, Clock::time_point> m_passed; // so that nobody goes in and out all the time
    Clock::time_point m_nextLook{}, m_heardHit{}, m_nextSaid{}, m_nextSent{};
    Clock::time_point m_nextToll{};
    std::map<uint8_t, uint8_t> m_folk{}; // by place, where its villagers have to be
    std::set<uint8_t> m_hall{};
    std::map<uint8_t, uint8_t> m_garrisons{};
    std::map<uint32_t, NotifyGates::Man> m_folkMen{};
    std::vector<uint8_t> m_rung{}; // the places near by whose bell rings
    void Pull(size_t aBell) noexcept; // this player pulls it
    void MoveTrebuchet(Ram& aRam, Clock::time_point aNow) noexcept;
    void Play(TESObjectREFR* apThing, const char* acpAnimation) const noexcept;
    uint32_t m_swing{};

    std::mutex m_drawLock;
    std::vector<Label> m_labels;

    entt::scoped_connection m_updateConnection, m_disconnectConnection, m_gatesConnection, m_drawConnection;
};
