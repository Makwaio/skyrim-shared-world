#pragma once

#include <Structs/BrawlMoves.h>
#include <Games/Primitives.h>

#include <random>

struct Actor;
struct DisconnectedEvent;
struct InputEvent;
struct NotifyBrawl;
struct NiAVObject;
struct PlayerCharacter;
struct RequestBrawl;
struct TransportService;
struct UpdateEvent;
struct World;

/**
 * @brief Bare-hand martial arts: while both hands are empty and the fists are up, the attack buttons and a few keys belong to
 * this service. It plays our own animations (states 361 and up of the behavior files), strikes when a fist or a foot is there,
 * remembers the next press and lets it follow without a gap, and holds, throws and pins people down.
 *
 * martial-arts.txt next to the program changes the keys, or switches it off: see ReadKeys.
 */
struct BrawlService
{
    // What the buttons mean
    enum Press : uint8_t
    {
        kPunch,
        kPunchHeld, // only in the air, a punch on the ground doesn't wait
        kHookTap,
        kHookHeld,
        kKick,
        kUpperTap,
        kUpperHeld,
        kTurn,
        kGrip,
        kLow,
        kBodyTap,
        kBodyHeld,
        kFury,
        kOwn, // the claws' own special attack, the fists' for everything else
        kToAhead, // a walking key while one holds somebody
        kToBack,
        kToLeft,
        kToRight,
        kSwitch, // to the other style
        kPressMax
    };

    BrawlService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~BrawlService() noexcept = default;

    TP_NOCOPYMOVE(BrawlService);

    // On any thread. The fists are up, or claws or daggers: the keys belong to them. The attack buttons only while a movement of these runs
    [[nodiscard]] static bool Takes() noexcept;
    // One key for two things: the blows to the body with a tap, the command wheel when it's held. True as long as it may still be a tap
    [[nodiscard]] static bool IsWaitingFor(int aKey) noexcept;
    // While the command wheel is open all the keys are its own
    static void NoteWheel(bool aIsOpen) noexcept;
    // Somebody's blow or arrow arrived at this player
    static void NoteHit() noexcept;
    // The other style is on, and the hands are bare
    [[nodiscard]] static bool IsWrestling() noexcept;
    // On any thread. This one was just struck by this player's foot or fist, whatever is in the hands
    [[nodiscard]] static bool HasJustStruck(uint32_t aFormId) noexcept;
    // On any thread. In a movement that can't be left yet, or in somebody's hands
    [[nodiscard]] static bool IsBusy() noexcept;
    // On any thread. In somebody's hands, so where they are comes from here
    [[nodiscard]] static bool IsHeld(const Actor* apActor) noexcept;
    // How far this player can dash that way (aSide, aAhead as the keys have it) before an enemy stands there, at most aFar
    [[nodiscard]] static float RoomAhead(float aSide, float aAhead, float aFar) noexcept;
    // Whether somebody thrown with that movement has room to fly and lands on about the same ground
    [[nodiscard]] static bool HasRoom(const Actor* apBy, uint8_t aMove, float aYaw) noexcept;
    // Held, or this player sits on them
    [[nodiscard]] static bool IsInHands(const Actor* apActor) noexcept;
    // The form id of whoever lies under this player, 0 if nobody does. True until BoundUnderEvent is out
    [[nodiscard]] static uint32_t Pinned() noexcept;
    // One stab, or 40 % of their health and less. A player gives up in words, their server knows about that
    [[nodiscard]] static bool GaveUp() noexcept;
    // Somebody wanted to bind them, but they still fight
    static void Refuse() noexcept;
    // Their hands are bound: BoundUnderEvent comes when both are through with it. False if it can't begin now
    static bool Tie() noexcept;
    // A steps up behind B, takes both wrists, ties them behind the back and lets go: 2.6 s. BoundUpEvent when the rope is tight. False if
    // it can't be shown now: too far off, in somebody's hands, on a horse. A is this player or an NPC of this game
    static bool BindUp(Actor* apBy, Actor* apWhom, bool aKneels) noexcept;
    // Whoever is held begins nothing of their own
    [[nodiscard]] static bool IsStiff(const Actor* apActor, uint32_t aAction) noexcept;
    // Where a blow arrives, a HitData
    static void Weigh(const Actor* apVictim, void* apHit) noexcept;
    // The game's own input, before it gets to see it. Gives back what it may see, PutBack makes the list whole again
    static InputEvent* Sift(InputEvent* apFirst) noexcept;
    static void PutBack() noexcept;

    void OnPress(Press aPress) noexcept;
    void HearFall(Actor* apActor) noexcept;
    void StandLater(const Actor* apActor, std::chrono::milliseconds aIn) noexcept;
    // The second jump of somebody whose fists are up, the keys as they are: a long flying kick, if there is somebody ahead to
    // land on. How high they have to jump for it, nothing if it's an ordinary second jump
    [[nodiscard]] std::optional<float> Soar(float aSide, float aAhead) noexcept;
    // For tests: a press by its name, "state", or a movement by its event
    void Test(const std::string& acWhat) noexcept;

private:
    using Clock = std::chrono::steady_clock;

    struct Running
    {
        uint8_t Move;
        Clock::time_point StartedAt;
        uint8_t Blow;
        float Factor;
        bool IsSure; // whoever is met goes down
        bool HasEnded; // the body is on its way back to standing
        uint32_t Whom{}; // it is meant for
        bool IsOnto{};   // and they are still getting up
        bool IsAimed{}; // once more, right before it lands
        Clock::time_point StruckAt{};
    };

    // Whoever somebody holds, in every game
    struct Grip
    {
        uint32_t By, Target; // form ids
        bool IsBehind;
        Clock::time_point Since;
        float Shaken;        // how much of it has been shaken off
        float Turn{};        // how they stood when it began
        float Slope{};       // how much higher the ground is, a unit further
        Clock::time_point NextStruggle{};
        uint8_t How{};       // see Hold
        bool IsPlaying{};    // they lie, and our animation has them, not the fall any more
        bool IsFelled{};     // they fall as they are drawn to, from here that way
        NiPoint3 From{};
        float Way{}, Climbs{};
        Clock::time_point TriedAt{};
        bool IsUnheard{};    // our animation has not taken them yet
    };

    enum Hold : uint8_t
    {
        kInFront,
        kBehind,
        kOnBack,  // lies there, somebody sits on them
        kOnFront,
        kHoldMax
    };

    struct Moving
    {
        uint32_t Actor;
        Clock::time_point Until;
        uint8_t Move{BrawlMove::kNone};
        Clock::time_point Since{};
        uint32_t Whom{};
    };

    // Somebody who falls: heard when they land
    struct Falling
    {
        uint32_t Actor;
        Clock::time_point Since;
        float Top, Last;
        Clock::time_point LastAt;
    };

    // How steady somebody stands against this player, 0 to 1
    struct Balance
    {
        float Left{1.f};
        Clock::time_point At{}, BrokenUntil{};
    };

    struct Pin
    {
        uint32_t Target{}; // 0: nobody
        Clock::time_point Since{}, DownAt{}, LastPunch{}, NextWord{};
        NiPoint3 From{};
        bool IsLeft{};
        float Looked{}; // up or down, before the view went to the two on the ground
        Clock::time_point NextTry{}; // to throw them off
        bool IsLimp{};  // our animation didn't take them, they stay a fallen body
        float Took{};   // the most one blow took from them
        bool IsStabbed{};
        Clock::time_point NextNo{}; // when they may struggle against the rope again
    };

    // This player on the ground, and somebody on top of them
    struct Under
    {
        Clock::time_point Since{}, Until{}, DownAt{};
        float Shaken{};
        bool IsSatOn{}; // before that they only lie long enough for it
    };

    struct Whoosh
    {
        uint32_t Actor;
        Clock::time_point At;
        uint8_t Sound;
        bool IsBlow{}; // of somebody else: only if there is a body in front of them
        uint8_t Move{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnNotify(const NotifyBrawl& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    void WatchKeys() noexcept;
    void WatchSlash() noexcept;
    // The weapon in their hands strikes by itself, as if the button had just been pressed
    void Slash(bool aIsLeft) noexcept;
    [[nodiscard]] bool IsFree() noexcept; // no slash and no special attack in the way
    void WatchRunning(float aPassed) noexcept;
    void WatchGrips() noexcept;
    void WatchPin() noexcept;
    void WatchUnder() noexcept;
    void WatchOthers() noexcept;
    void WatchView() noexcept;
    void WatchFalling() noexcept;
    void WatchTouches() noexcept;
    void WatchBinds() noexcept;
    void WatchWays() noexcept;   // the walking keys while one holds somebody
    void WatchThrown() noexcept; // whoever flies knocks others over
    void WatchStance() noexcept; // how they stand, here and in the other games
    void WatchOwnDeath() noexcept; // this player has no health left: nobody holds them, and they stay down
    void WatchDrops() noexcept; // whoever still lies there after somebody got off them

    [[nodiscard]] bool IsReady(PlayerCharacter* apPlayer) const noexcept;
    [[nodiscard]] uint8_t Resolve(Press aPress, bool& aIsSure) noexcept;
    bool Begin(uint8_t aMove, bool aIsSure) noexcept;
    void Finish() noexcept; // back to standing
    void Strike(uint8_t aBlow) noexcept;
    void StrikeHeld(uint8_t aBlow) noexcept;
    float Harm(Actor* apVictim, uint8_t aMove, float aFactor, bool aIsLeft) noexcept;
    void Affect(Actor* apVictim, uint8_t aEffect) noexcept; // in every game
    [[nodiscard]] bool FallsFrom(uint8_t aMove) noexcept; // this player, from another one's blow
    void Fall(const Actor* apBy, uint8_t aEffect = 0) noexcept;
    [[nodiscard]] uint8_t Unbalance(Actor* apVictim, uint8_t aMove, uint8_t aEffect, bool aIsSure) noexcept;
    uint32_t Step(uint8_t aMove) noexcept; // whom it's meant for
    void HearBlow(Actor* apAt, uint8_t aMove, uint8_t aBlow) noexcept;
    [[nodiscard]] Actor* FindAhead(Actor* apOf, uint8_t aMove) const noexcept;
    void FaceView() noexcept;
    void TryGrab() noexcept;
    void TakeHold(Actor* apBy, Actor* apTarget, uint8_t aHow) noexcept;
    void Fell(Actor* apBy, Actor* apTarget, uint8_t aHow) noexcept;
    [[nodiscard]] bool WatchLying(size_t aGrip, Actor* apBy, Actor* apTarget) noexcept; // false: nothing more to do with this one now
    void Buck(size_t aGrip, uint8_t aMove = 0xFF) noexcept; // 0xFF: out from under somebody
    void BreakOff(bool aIsHit) noexcept; // out of this player's hands, shoved or because this player was hit
    [[nodiscard]] uint8_t Kick(bool& aIsSure) noexcept;
    void TossOff(Actor* apTarget) noexcept;
    uint32_t DropOnto(uint8_t aMove) noexcept;
    void LetGo(size_t aGrip) noexcept;
    void EndOwnGrip(bool aTell) noexcept;
    void Fly(float aX, float aY, float aSeconds) noexcept;
    void WatchFlying() noexcept;
    [[nodiscard]] Grip* OwnGrip() noexcept;
    void StartPin(Actor* apTarget) noexcept;
    void EndPin() noexcept;
    void GiveUp(Actor* apTarget) noexcept;
    bool Play(Actor* apActor, uint8_t aMove, bool aIsLoop) noexcept;
    void Sounds(const Actor* apActor, uint8_t aMove) noexcept;
    void Send(uint8_t aKind, uint8_t aMove = 0, const Actor* apTarget = nullptr, uint32_t aAmount = 0) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::optional<Running> m_running;
    std::optional<std::pair<Press, Clock::time_point>> m_next; // the press that waits
    std::vector<Grip> m_grips;
    std::vector<Moving> m_moving;
    std::vector<Whoosh> m_sounds;
    std::vector<Falling> m_falling;
    std::vector<std::pair<uint32_t, Clock::time_point>> m_outs; // whose movement of ours is ended when
    std::unordered_map<uint32_t, Balance> m_balance;
    Pin m_pin;
    Under m_under;
    Moving m_follow{}; // another player a tackle met, to get on top of once they lie
    uint8_t m_kicks{}; // where the kicks are
    Press m_after{kPressMax}; // what follows once they are held
    [[nodiscard]] uint8_t Wrestle(Press aPress, bool& aIsSure) noexcept;
    void Switch() noexcept;
    Clock::time_point m_aheadSince{};
    uint8_t m_chain{}, m_punches{};       // where the punches are, and how many came right before
    uint8_t m_lastMove{BrawlMove::kNone};
    bool m_kneeNext{true};
    Clock::time_point m_lastEnd{}, m_airSince{}, m_lastFrame{}, m_viewSince{}, m_nextSqueeze{}, m_nextHello{}, m_standsUntil{}, m_freeUntil{};
    float m_turnLeft{};
    // On the way through the air: a push only works on the ground, so they are carried
    struct Flying
    {
        float X{}, Y{}; // units a second
        NiPoint3 From{};
        Clock::time_point Since{}, Until{}, Last{};
        bool IsCarried{};
    };
    Flying m_flying{};
    std::optional<std::pair<Press, Clock::time_point>> m_early; // pressed while they were still staggered
    uint32_t m_slash{}; // the action that comes as soon as the body takes it
    Clock::time_point m_slashBy{};
    uint32_t m_soarAt{};
    Clock::time_point m_soarUntil{};
    bool m_isOn{}, m_wasFirstPerson{}, m_isOutOfDash{};
    std::minstd_rand m_random{std::random_device{}()};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_notifyConnection;
    entt::scoped_connection m_disconnectedConnection;
};
