#pragma once

#include <Structs/SpecialMoves.h>

#include <random>

struct Actor;
struct DisconnectedEvent;
struct ImguiService;
struct NotifySpecial;
struct RequestSpecial;
struct SpellCastEvent;
struct TransportService;
struct UpdateEvent;
struct World;

/**
 * @brief The special attacks of the relics (TogetherRelics.esp), on the Y key or the middle mouse button.
 *
 * This game makes the movement at once and tells the server, which shows it to everybody else. The game of whoever strikes
 * deals the damage to NPCs, a player's own game what is done to them. The server says who freezes, bleeds or heals.
 */
struct SpecialAttackService
{
    SpecialAttackService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~SpecialAttackService() noexcept = default;

    TP_NOCOPYMOVE(SpecialAttackService);

    // On any thread. Held by ice
    [[nodiscard]] static bool IsFrozen(const Actor* apActor) noexcept;
    // An NPC in the ice begins nothing: no blow, no jump, no step
    [[nodiscard]] static bool IsStiff(const Actor* apActor, uint32_t aAction) noexcept;
    // On any thread. This player can't dodge, jump or sprint: held by ice, or in the middle of a special attack
    [[nodiscard]] static bool IsHeld() noexcept;
    // Where a blow or an arrow arrives, a HitData. Makes it as hard as it has to be
    static void Weigh(const Actor* apVictim, void* apHit) noexcept;
    // On any thread. The form id of whoever strikes with a maul or a warhammer into somebody without a guard, 0: it's no such blow
    [[nodiscard]] static uint32_t ThrownBy(const void* apHit) noexcept;
    // Who stands beside them with such a weapon in their hands, null if nobody
    [[nodiscard]] static const Actor* HammerBeside(const Actor* apActor) noexcept;
    // Somebody this game runs lets go of the string. Whether a second arrow follows, and if both are dragons, null if not
    static bool OnShot(Actor* apShooter, const TESForm* apWeapon, TESForm* apArrow, TESForm*& arDragon) noexcept;
    // On any thread. Something was shot, by this game or shown for another player: a dragon goes out where it lands
    static void OnFlight(const TESObjectREFR* apProjectile, uint32_t aHandle) noexcept;

    // For tests: as if the key was pressed. The hands need a relic
    void OnKey() noexcept;
    // The dragon claws
    [[nodiscard]] static bool IsClaws(const TESForm* apWeapon) noexcept;
    // On any thread: one of the weapons' special attacks runs
    [[nodiscard]] static bool IsInMove() noexcept;
    // Whether this one makes the movement of a special attack, here or shown for another player
    [[nodiscard]] static bool IsMoving(uint32_t aActor) noexcept;
    // The slam out of a jump, with any two-hander: drawn back in the air, once all the way round, one strike, then the ground
    // bursts. Called once while in the air. True: it runs, and does everything to the end itself. False: not possible now
    bool StartJumpSlam() noexcept;
    // On any thread: that slam runs, no other blow may begin
    [[nodiscard]] static bool IsJumpSlam() noexcept;
    // Bare hands have their own movements, only the energy is the same. False: there isn't enough
    [[nodiscard]] bool Spend(uint8_t aMove) noexcept;
    void TestFill() noexcept;
    void TestReport() noexcept;
    // The leaping slash lands: everybody within reach and ahead takes a blow of the weapon, times the factor
    void Cleave(float aReach, float aCos, float aFactor) noexcept;
    // Whether somebody stands within reach right ahead: the leap stops in front of them
    bool IsFoeAhead(float aReach, float aCos) noexcept;
    // The heavy swing of a two-handed sword is heard from them
    void Swish(Actor* apActor) noexcept;
    // Where this player last stood
    [[nodiscard]] float GroundHeight() const noexcept { return m_groundZ; }

private:
    using Clock = std::chrono::steady_clock;

    struct Running
    {
        uint8_t Move;
        Clock::time_point StartedAt;
        uint8_t Next; // blow
        uint32_t Target; // form id, 0 until somebody is there
        bool WasFirstPerson;
    };

    struct Light
    {
        uint32_t Actor;
        uint8_t Effect;
        Clock::time_point Until;
    };

    // What a blow does to the ground: it goes along with whoever strikes until it falls, from then on it stays there
    struct Broken
    {
        void* pEffect; // counted
        uint32_t Actor;
        Clock::time_point StaysAt, Until;
        bool HasStayed, IsMoving, IsShown; // IsMoving: its model is there and plays
    };

    // Somebody in a movement of ours, whose body is told when it's over
    struct Moving
    {
        uint32_t Actor;
        Clock::time_point Until;
    };

    // A sound of a special attack, at its time, and how hard the ground shakes with it
    struct Cue
    {
        uint32_t Actor;
        Clock::time_point At;
        uint8_t Sound;
        float Shake;
    };

    // On the way down with a two-hander
    struct Fall
    {
        Clock::time_point StartedAt;
        float X, Y; // how they fly, units a second
        bool WasFirstPerson;
        bool IsComing{}; // the weapon comes round, the ground is close
    };

    // The ground has been struck and is about to burst
    struct Burst
    {
        Clock::time_point At;
        float X, Y;
        uint8_t Move;
    };

    struct Bar
    {
        bool IsShown{}, IsArmed{};
        float Part{}, Cost{};
        Clock::time_point RefusedAt{};
        const char* cpName{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnNotify(const NotifySpecial& acMessage) noexcept;
    void OnSpellCast(const SpellCastEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnDraw() noexcept;

    [[nodiscard]] bool IsOn() const noexcept;
    [[nodiscard]] float Energy() const noexcept;
    void Begin(uint8_t aMove) noexcept;
    void Strike(const Running& acRunning, uint8_t aBlow) noexcept;
    void Shatter(const Running& acRunning) noexcept; // Ice Barrage reaches them
    void WatchStruck() noexcept;                     // what the swords of light landed on
    void WatchSwung() noexcept;                      // what the heavy weapons landed on
    void WatchSlam() noexcept;                       // a jumping blow of theirs comes down
    void WatchBurst(Clock::duration aPaused) noexcept; // and the ground answers
    void WatchFall(Clock::duration aPaused) noexcept;  // the slam out of a jump, until it lands
    void Crack(Actor* apActor) noexcept;               // the ground under a slam, to be seen and heard, here
    void CrackAll(PlayerCharacter* apPlayer) noexcept; // and in every game
    void CutOn(Actor* apBy, Actor* apFirst, bool aIsPower, bool aIsHammer) noexcept;
    void KnockAll(Actor* apBy, Actor* apVictim, uint8_t aHow) noexcept; // in every game
    void End() noexcept;
    void Send(RequestSpecial aRequest) noexcept;
    void Show(Actor* apActor, uint8_t aEffect) noexcept;
    void Hide(uint32_t aActor, uint8_t aEffect) noexcept;
    [[nodiscard]] bool Break(Actor* apActor, uint8_t aEffect) noexcept; // the light stands in the world, not on them
    void WatchBroken() noexcept;
    static void KeepGround(const char* acpModel) noexcept;
    static void KeepGrounds() noexcept; // their models stay loaded, or the first one of a kind comes too late
    [[nodiscard]] bool Move(Actor* apActor, uint8_t aMove) noexcept; // the body starts, false if it doesn't know how
    void Sounds(const Actor* apActor, uint8_t aMove) noexcept; // of a special attack, each when it's due
    void Hush(uint32_t aActor) noexcept;                       // nothing more of theirs is heard
    int32_t Hear(Actor* apActor, uint8_t aSound) noexcept;  // the number of the playing sound
    void Damp(uint32_t aActor, uint8_t aHow) noexcept;
    void WatchCues(Clock::duration aPaused) noexcept;
    void WatchLooks() noexcept; // the claws on the hips, the second arrow on the string
    void WatchIce() noexcept;
    void WatchKey() noexcept;
    void WatchBar() noexcept;

    World& m_world;
    TransportService& m_transport;
    std::optional<Running> m_running;
    std::optional<Fall> m_fall;
    std::optional<Burst> m_burst;
    float m_groundZ{}; // where they last stood
    std::vector<Light> m_lights;
    std::vector<Broken> m_broken;
    std::vector<Moving> m_moving;
    std::unordered_map<uint32_t, int32_t> m_long; // the long boom that still plays, by whose it is
    std::unordered_map<uint32_t, Clock::time_point> m_zapAt; // from when on whoever it is can call the lightning again
    std::minstd_rand m_random{std::random_device{}()};
    std::unordered_map<uint32_t, Clock::time_point> m_knockedAt, m_hitAt, m_cutAt;
    Clock::time_point m_slamAt{};
    bool m_isAirSwing{};
    std::vector<Cue> m_cues;
    Clock::time_point m_iceAt{}; // the last time ice was heard closing: nine at once would be noise
    float m_energy{100.f};
    Clock::time_point m_energyAt{};
    bool m_isEnergyKnown{};
    bool m_wasDown{};
    Clock::time_point m_lastUpdate{};
    std::mutex m_drawLock;
    Bar m_bar;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_notifyConnection;
    entt::scoped_connection m_spellConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_drawConnection;
};
