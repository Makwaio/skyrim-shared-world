#pragma once

#include <Messages/NotifyDragonborn.h>

#include <chrono>
#include <map>
#include <mutex>
#include <set>

struct World;
struct NotifyLetter;
struct NotifyHome;
struct NotifyBlessing;
struct NotifyRemoveSpell;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct Actor;

/**
 * @brief The Dragonborn's body in this game. The server says where he is and what he does; his own packages follow a marker
 * that lies where he wants to go, so he walks the way every NPC walks. When he flies this game carries him itself, his wings
 * are shown by every game on its own. It also tells the server what he should know about this player.
 */
struct DragonbornService
{
    DragonbornService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~DragonbornService() noexcept = default;

    TP_NOCOPYMOVE(DragonbornService);

    // This service moves them through the air: no walking, no falling
    [[nodiscard]] static bool IsCarried(const Actor* apActor) noexcept;
    // Animals and he do nothing to each other. Any thread
    [[nodiscard]] static bool IsPeace(const Actor* apHitter, const Actor* apVictim) noexcept;
    // Before a blow counts. Any thread
    // What a blow with him in it is worth: a giant's club hits him harder than other men, in his seven days he hits harder himself
    [[nodiscard]] static float Weigh(const Actor* apHitter, const Actor* apVictim, float aDamage) noexcept;
    static void OnBlow(const Actor* apHitter, const Actor* apVictim) noexcept;
    // This player takes what isn't theirs, from somebody's pockets when there is a victim
    static void OnTheft(const Actor* apVictim) noexcept;

  protected:
    void OnDragonborn(const NotifyDragonborn& acMessage) noexcept;
    void OnLetter(const NotifyLetter& acMessage) noexcept;
    void OnHome(const NotifyHome& acMessage) noexcept;
    void OnBlessing(const NotifyBlessing& acMessage) noexcept;
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

  private:
    void BringIn(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void LayDown(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void TakeSides(Actor* apActor, bool aIsAlly) const noexcept;
    Actor* Rival(Actor* apActor, const Actor* apPrey) noexcept;
    void Equip(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void MakeStrong(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void TakeOff(Actor* apActor, const glm::vec3& acGoal, float aHeight, bool aIsFleeing) noexcept;
    void Fly(Actor* apActor, float aDelta) noexcept;
    void Circle(Actor* apActor, const Actor* apBelow, float aDelta) noexcept;
    void Shoot(Actor* apActor, const Actor* apBelow) noexcept;
    void Rush(Actor* apActor, float aDelta, bool aIsMine) noexcept;
    void Land(Actor* apActor) noexcept;
    void ShowWings(Actor* apActor, float aDelta) noexcept;
    void ShowHalo(Actor* apActor) noexcept;
    void ShowGlory(Actor* apActor) noexcept;
    void HangShield(Actor* apActor) noexcept;
    void SpareTheFallen(Actor* apActor) noexcept;
    void BringBack(Actor* apActor) noexcept;
    void Strike(Actor* apActor) noexcept;
    void Still(Actor* apActor) noexcept;
    void OnStillEnds(const NotifyRemoveSpell& acMessage) noexcept;
    void ShowBolts() noexcept;
    void CountSwings(const Actor* apActor) const noexcept;
    void UseHands(Actor* apActor, bool aIsMine) noexcept;
    void FreeHim(Actor* apActor, bool aIsMine) noexcept;
    void LeaveWork(Actor* apActor, bool aIsMine) noexcept;
    void ShowAs(Actor* apActor, int aLook) noexcept;
    void TellSoul() noexcept;
    void Furnish() noexcept;
    struct Thing
    {
        uint32_t Base{};
        glm::vec3 At{};
        uint16_t Turn{};
        uint32_t Ref{}; // 0 while this ground isn't loaded
    };
    void TendThings() noexcept;
    static void TakeAway(Thing& aThing) noexcept;
    std::vector<Thing> m_things;
    std::chrono::steady_clock::time_point m_nextThings{};

    using Clock = std::chrono::steady_clock;
    struct Flight
    {
        bool IsOn{};
        bool IsClimbing{};
        bool IsFleeing{}; // his own idea, until the server says where to
        glm::vec3 Goal{};
        float Height{};
        float Speed{};
        Clock::time_point Since{};
    };
    struct Whirlwind
    {
        bool IsOn{};
        glm::vec3 From{}, To{};
        float Far{}, Done{}, High{}, Speed{};
    };
    struct Wings
    {
        const void* pBody{}; // the model they hang on, a new one has none
        int Look{-1};        // which of the four moves is shown
        float InAir{};       // seconds
        float LastZ{};
        float Climbs{};      // units a second
        float Measured{};
    };

    // What he works at: the game of the player who has him lets him walk up to it and use it, the others show him the moves his body doesn't bring along
    struct Hands
    {
        uint32_t Thing{};
        uint8_t Task{};
        bool IsBusy{}, IsPlaying{}, HasPicked{};
        uint8_t Tries{};
        glm::vec3 Stood{};
        Clock::time_point Began{}, Moved{};
    };

    World& m_world;
    TransportService& m_transport;
    uint32_t m_bodyId{};
    uint8_t m_doing{}, m_looks{};
    bool m_isMover{}, m_isStrong{};
    float m_health{}; // all of it, as the server wants it
    bool m_isNew{}; // he was just brought in, his wounds come after his strength
    Flight m_flight{};
    uint32_t m_below{};                 // whom he circles above
    float m_round{};                    // where on the circle he is
    Clock::time_point m_comesDown{};    // since when he is on his way down from there
    Whirlwind m_rush{};
    glm::vec3 m_stoodAt{};
    std::chrono::steady_clock::time_point m_stoodSince{};
    Clock::time_point m_nextRush{};
    Wings m_wings{};
    struct
    {
        const void* pBody{};
        int Stage{}; // see ShowGlory
    } m_glory{}; // white, with red eyes
    const void* m_pHaloOn{}; // the model that has the halo, a new one has none
    const void* m_pHung{};   // the model of the shield on his back
    struct Mercy
    {
        Clock::time_point Until{};
        float Aggression{};
        bool IsCalmed{};
    };
    std::map<uint32_t, Mercy> m_mercy; // who gave up in a fight with him
    Clock::time_point m_nextStrike{}, m_nextDraw{};
    Clock::time_point m_shownLast{}; // when this game had him last, while another one runs him
    std::map<uint32_t, Clock::time_point> m_still; // who follows this player and lies stunned, and when it's cast again
    Clock::time_point m_stillUntil{};
    uint32_t m_spot{};        // where the next bolt comes down
    bool m_wasHit[2]{};       // by a bolt, by the three of the judgement
    const void* m_pStyleOf{}; // the fight that has his own way to fight already
    uint32_t m_thing{}, m_givenUp{}; // what he should work at, and what he couldn't get to
    uint8_t m_task{};
    Hands m_hands{};
    bool m_isHeld{}; // may not take a step
    uint32_t m_life{}; // his life state as the game counts it, see FreeHim
    Clock::time_point m_lifeSince{};
    Clock::time_point m_nextWork{};
    std::map<uint32_t, bool> m_home; // pieces of his house and garden: whether they are there
    Clock::time_point m_nextHome{};
    int m_nature{-1}; // as the server knows it
    Clock::time_point m_nextSoul{};
    bool m_isHere{};
    bool m_isHunting{};
    uint32_t m_rival{}, m_foe{};
    Clock::time_point m_rivalUntil{}, m_nextTurn{}, m_nextWeighed{};
    glm::vec3 m_goal{};
    std::map<uint32_t, uint8_t> m_worn; // what this game gave him already, and how finely it was worked
    std::set<uint32_t> m_spells;

    entt::scoped_connection m_dragonbornConnection;
    entt::scoped_connection m_letterConnection;
    entt::scoped_connection m_homeConnection;
    entt::scoped_connection m_blessingConnection;
    entt::scoped_connection m_stillEndsConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
};