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
    // Somebody this game runs lets go of the string. Whether a second arrow follows, and if both are dragons, null if not
    static bool OnShot(Actor* apShooter, const TESForm* apWeapon, TESForm* apArrow, TESForm*& arDragon) noexcept;

    // For tests: as if the key was pressed. The hands need a relic
    void OnKey() noexcept;
    void TestFill() noexcept;
    void TestReport() noexcept;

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
    void CutOn(Actor* apBy, Actor* apFirst, bool aIsPower) noexcept;
    void KnockAll(Actor* apBy, Actor* apVictim, uint8_t aHow) noexcept; // in every game
    void End() noexcept;
    void Send(RequestSpecial aRequest) noexcept;
    void Show(Actor* apActor, uint8_t aEffect) noexcept;
    void Hide(uint32_t aActor, uint8_t aEffect) noexcept;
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
    std::vector<Light> m_lights;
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
