#pragma once

#include <Messages/NotifyShackles.h>
#include <Structs/PrisonerCart.h>

#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct Actor;
struct NiPoint3;
struct DisconnectedEvent;
struct BoundUnderEvent;
struct BoundUpEvent;
struct RequestShackle;
struct TESObjectREFR;
struct TransportService;
struct UpdateEvent;
struct World;

/**
 * @brief Bound hands and prisoner carts, as this game shows them. The server says who is bound, who has them and where they sit;
 * every game puts them there by itself. Whoever has an NPC in their game also walks them behind the one with the rope.
 *
 * The cart is a picture that is moved along the road, not something with weight: the road and how far it is come from the
 * server, and whoever sits in it is set on their seat with every picture. So it can't be somewhere else for somebody else.
 */
struct ShackleService
{
    ShackleService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~ShackleService() noexcept = default;

    TP_NOCOPYMOVE(ShackleService);

    // On any thread. On a cart or in front of it: nothing else may move them, what comes from the other games neither
    [[nodiscard]] static bool IsSeated(const Actor* apActor) noexcept;
    // On any thread. No blow, no shot and no spell with bound hands
    [[nodiscard]] static bool IsBound(uint32_t aFormId) noexcept;
    // Whether they're taking somebody to a cart. Nobody sends them anywhere else then
    [[nodiscard]] bool IsLeading(const Actor* apActor) const noexcept;

    // What this player says or types. True when it was an order to somebody they have on the rope
    bool OnWords(const std::string& acText) noexcept;
    // For whoever is spoken to: "cart:12," a cart that stands so many meters away, "bound:follows," their hands are tied and what they do
    [[nodiscard]] std::string TraitsOf(const Actor* apListener) const noexcept;
    // The L key: a tap, or held down
    void OnKey(bool aIsHeld) noexcept;
    // The server id of whoever of the game's people had this player on the rope in the last two minutes, 0: nobody
    [[nodiscard]] static uint32_t LedInBy() noexcept;
    // Nothing is left on this player: no cuffs, no pose, no rope. After a sentence, also one that was slept off
    void CutMeLoose() noexcept;
    // For tests: moves a seat, and what is known in the log
    void TestSeat(uint32_t aSeat, float aRight, float aAhead, float aUp, float aTurn) noexcept;
    void TestReport() noexcept;
    // The mouse wheel, from the input hook
    static void OnWheel(int aDelta) noexcept;

private:
    using Clock = std::chrono::steady_clock;

    struct Person // bound
    {
        NotifyShackles::Bond What{};
        uint8_t Shown{0xFF}; // Shackles::How their body does now
        uint32_t FormId{};
        Clock::time_point NextPose{}, LostSince{};
        bool IsSteered{};
        bool IsToTie{};                 // new: the movement of the two is still to be shown
        bool IsPulled{};                // off their horse, before anything else
        Clock::time_point PulledAt{};
        Clock::time_point HeldUntil{};  // no bound pose before that, the hands are being tied
        Clock::time_point SheatheBy{};  // waiting for the weapon to leave their hand
        Clock::time_point SayAgain{};   // the pose once more, when they've stopped getting up
    };
    struct Seat
    {
        uint32_t Cart{};
        uint8_t Place{};
        uint32_t FormId{};
        Clock::time_point NextPose{};
        Clock::time_point HopAt{};   // getting on: since when
        float FromX{}, FromY{}, FromZ{}, FromTurn{}; // and where from
    };
    struct Cart
    {
        NotifyShackles::Cart What{};
        Clock::time_point SaidAt{};
        double Way{};
        PrisonerCart::Pose Shown{}, HorseShown{}; // softly round the road's corners
        bool HasWay{}, IsReady{}, WasMoving{};
        uint32_t RefId{};
        Clock::time_point NextMove{}, NextTry{};
    };

    struct Chain // as it lies in this game
    {
        std::vector<uint32_t> Pieces;
        Clock::time_point NextMove{};
        bool IsRope{};
    };
    void KeepIrons(Clock::time_point aNow) noexcept;
    void KeepChains(Clock::time_point aNow) noexcept;
    [[nodiscard]] uint32_t RopeId() const noexcept; // a piece of rope, where the mod has one: else 0 and the chain is drawn
    void LayChain(Chain& aChain, const NiPoint3& acFrom, const NiPoint3& acTo, float aEndHeight, Clock::time_point aNow, float aStartHeight = 0.f) noexcept;
    void KeepPlaces(Clock::time_point aNow) noexcept;
    void KeepLed(Clock::time_point aNow) noexcept;
    [[nodiscard]] bool HoldsChain() const noexcept;
    [[nodiscard]] uint32_t HorseToTie(Actor* apAimed, uint32_t aAimedId) const noexcept; // server id, 0: tie it off here
    void WatchWheel() noexcept;
    void WatchUse(Clock::time_point aNow) noexcept; // E on a chain, F to tie
    void OnActivate(const struct ActivateEvent& acEvent) noexcept;
    // Sitting on somebody after a pounce: the key, and the tying clips of BrawlService are through
    void TieUnder(uint32_t aFormId) noexcept;
    void OnBoundUnder(const BoundUnderEvent& acEvent) noexcept;
    [[nodiscard]] uint32_t ServerIdOf(const Actor* apActor) const noexcept;
    void ShowTying(Person& aPerson, Actor* apActor, Clock::time_point aNow) noexcept;
    void OnBoundUp(const BoundUpEvent& acEvent) noexcept;
    [[nodiscard]] uint32_t LookedAtChain() const noexcept; // whose, 0: none
    void TakeUp(uint32_t aRefId) noexcept;
    void TakeUpAll() noexcept;

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnNotify(const NotifyShackles& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    void Send(uint8_t aWhat, uint32_t aTarget = 0, uint32_t aCart = 0, uint8_t aHow = 0, uint8_t aFacts = 0) noexcept;
    void WatchKey() noexcept;
    void Pose(Person& aPerson, Actor* apActor, Clock::time_point aNow) noexcept;
    void Steer(Person& aPerson, Actor* apActor, int aPlace, Clock::time_point aNow) noexcept;
    void StopSteering(Person& aPerson, Actor* apActor) noexcept;
    void HoldMe(const Person& aMe) noexcept;
    void Free(Person& aPerson) noexcept;
    void MoveCart(Cart& aCart, double aSeconds, Clock::time_point aNow) noexcept;
    void TakeAway(Cart& aCart) noexcept;
    void KeepSeats(Clock::time_point aNow) noexcept;
    void GetsOff(const Seat& acSeat) noexcept;
    [[nodiscard]] std::optional<PrisonerCart::Pose> PoseOf(const Cart& acCart) const noexcept;
    [[nodiscard]] uint32_t NearestCart(float aReach) const noexcept;
    [[nodiscard]] Actor* InFront(float aReach) const noexcept;
    [[nodiscard]] uint32_t Me() const noexcept; // server id

    World& m_world;
    TransportService& m_transport;
    std::map<uint32_t, Person> m_people; // by server id
    std::vector<Person> m_toFree;        // let go while their body wasn't there to be freed
    std::map<uint32_t, Cart> m_carts;    // by their number
    std::map<uint32_t, Seat> m_seats;    // who sits where, by server id
    struct Spot
    {
        float X, Y, Z;
    };
    std::map<uint32_t, uint32_t> m_marks; // thieves: whom they go for
    std::map<uint32_t, Spot> m_walks;    // whoever leads a player to a cart, and where to
    uint32_t m_stepsOf{};      // whose footsteps this player is led along
    std::vector<Spot> m_steps; // the oldest first
    Spot m_stood{};            // where this player was when they last got on
    Clock::time_point m_stoodSince{};
    TiltedPhoques::Vector<NotifyShackles::Link> m_links; // everybody in irons
    TiltedPhoques::Vector<NotifyShackles::Place> m_places; // NPCs who are put into a jail, or out of it
    Clock::time_point m_nextPlace{};
    std::map<uint32_t, Chain> m_chains;                   // by whose it is
    std::set<uint32_t> m_ironed;                          // wear irons this game put on them
    std::set<uint32_t> m_dragged;                         // walk or are dragged behind a chain in this game
    Clock::time_point m_nextDrag{};
    int m_length{250}; // of the chain in this player's hand
    uint32_t m_sawF{}, m_sawE{}, m_take{}, m_activations{}, m_activationsBefore{}, m_activationsAtE{};
    Clock::time_point m_takeAt{}, m_nextHint{};
    entt::scoped_connection m_activateConnection;
    GameId m_irons{}, m_piece{};
    Clock::time_point m_nextIrons{};
    Clock::time_point m_last{}, m_nextStep{}, m_downSince{}, m_nextPeace{};
    bool m_isDown{}, m_wasHeld{}, m_drives{};
    bool m_isViewTurned{}; // this player was looking out of their own eyes before they sat on a cart

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_notifyConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_boundUnderConnection;
    entt::scoped_connection m_boundUpConnection;
    uint32_t m_tiedUnder{}; // form id: tied where they lay after a pounce, shown already
};
