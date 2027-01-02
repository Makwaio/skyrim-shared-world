#pragma once

#include <Messages/NotifyDragonborn.h>
#include <Services/RoadWalk.h>

#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <set>

struct World;
struct NotifyLetter;
struct NotifyHome;
struct NotifyBlessing;
struct NotifyRemoveSpell;
struct NotifyStep;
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
    // He waits for what somebody has to say, with the sword in his hand: the game's own mind may not put it away
    [[nodiscard]] static bool HoldsSword(const Actor* apActor) noexcept;
    // He fights in his own way, whatever others do in a fight leaves him out. Any thread
    [[nodiscard]] static bool IsHim(const Actor* apActor) noexcept;
    // Animals and he do nothing to each other. Any thread
    [[nodiscard]] static bool IsPeace(const Actor* apHitter, const Actor* apVictim) noexcept;
    // Before a blow counts. Any thread
    // What a blow with him in it is worth: a giant's club hits him harder than other men, in his seven days he hits harder himself
    [[nodiscard]] static float Weigh(const Actor* apHitter, const Actor* apVictim, float aDamage) noexcept;
    static void OnBlow(const Actor* apHitter, const Actor* apVictim) noexcept;
    // This player takes what isn't theirs, from somebody's pockets when there is a victim
    static void OnTheft(const Actor* apVictim) noexcept;
    // Somebody he called back from the dead stands up: the light of the resurrection spell, without the servant
    static void OnRaised(Actor* apActor) noexcept;
    // The weather he has chosen for calm days over his land, 0 when it's the ordinary one
    [[nodiscard]] uint32_t SkyOfHisLand() const noexcept;

  protected:
    void OnDragonborn(const NotifyDragonborn& acMessage) noexcept;
    void OnLetter(const NotifyLetter& acMessage) noexcept;
    void OnHome(const NotifyHome& acMessage) noexcept;
    void OnBlessing(const NotifyBlessing& acMessage) noexcept;
    void OnStep(const NotifyStep& acMessage) noexcept;
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

  private:
    void BringIn(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void LayDown(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void TakeSides(Actor* apActor, bool aIsAlly) const noexcept;
    Actor* Rival(Actor* apActor, const Actor* apPrey) noexcept;
    void Equip(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void StayDressed(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void MakeStrong(Actor* apActor, const NotifyDragonborn& acMessage) noexcept;
    void TakeOff(Actor* apActor, const glm::vec3& acGoal, float aHeight, bool aIsFleeing) noexcept;
    void Fly(Actor* apActor, float aDelta) noexcept;
    void Circle(Actor* apActor, const Actor* apBelow, float aDelta) noexcept;
    void Aim(Actor* apActor, Actor* apBelow) noexcept;
    void HoldBow(Actor* apActor) noexcept;
    void Throw(Actor* apActor, Actor* apBelow, uint32_t aSpell) noexcept;
    void LetGo(Actor* apActor) noexcept;
    void Draws(Actor* apActor) noexcept;
    void Gather(Actor* apActor, uint32_t aSpell) noexcept;
    void HoldLegs(Actor* apActor, bool aHold) noexcept;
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
    void KeepGear(Actor* apActor) noexcept;
    void WatchBlows(Actor* apActor) noexcept;
    bool StepsFor(Actor* apActor, Actor* apAgainst, Actor* apFor) const noexcept;
    void StepBetween(Actor* apActor, Actor* apAgainst, Actor* apFor, uint8_t aHow) noexcept;
    void Stand(Actor* apActor, bool aIsMine) noexcept;
    bool IsToBeSpared(Actor* apActor, Actor* apWho) const noexcept;
    void CallBack(Actor* apActor) noexcept;
    void ShowCalled(Actor* apActor, uint8_t aHow) noexcept;
    void TryIt(Actor* apActor, bool aIsMine) noexcept;
    void HoldBack(Actor* apActor) noexcept;
    void Teach(Actor* apActor, bool aIsMine) noexcept;
    void TellStep(uint32_t aAgainst, uint32_t aFor, uint8_t aHow) noexcept;
    void OfferHand(Actor* apActor) noexcept;
    void BeginHand(Actor* apActor, Actor* apWho, uint8_t aLasts, bool aIsWilling, bool aIsMine) noexcept;
    void HoldHand(Actor* apActor, bool aIsMine) noexcept;
    void EndHand(Actor* apActor, bool aIsMine, bool aIsTaken) noexcept;
    void HideUnder(const glm::vec3& acAt) const noexcept;
    void Lull(Actor* apActor, bool aIsMine) noexcept;
    void FallAsleep(Actor* apAnimal, uint8_t aLasts) noexcept;
    void TendSleepers() noexcept;
    void WakeUp(Actor* apAnimal, const char* acpWhy) noexcept;
    uint32_t ThingOf(uint32_t aBase, const Actor* apActor) const noexcept;
    void Still(Actor* apActor) noexcept;
    void BreakFree(Actor* apActor) noexcept;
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
        uint32_t Room{}; // 0: under the open sky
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
        bool IsOn{}, IsStep{};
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
        bool IsFloating{};
        uint8_t Stage{};     // on the ground, leaping, in the air, feet first, touching down
        float InStage{};     // seconds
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
    uint8_t m_doing{};
    uint16_t m_looks{};
    bool m_isMover{}, m_isStrong{};
    float m_health{}; // all of it, as the server wants it
    bool m_isNew{}; // he was just brought in, his wounds come after his strength
    Flight m_flight{};
    struct
    {
        uint32_t Spell{}, Foe{};
        std::chrono::steady_clock::time_point Began{};
        bool IsBow{}, IsReleased{};
        uint32_t Arm{}; // his attack state a frame ago
    } m_shot{};
    struct
    {
        const char* pOut{}; // the event that ends it
        std::chrono::steady_clock::time_point Began{};
    } m_gathers{};         // in every game           // drawn, not let go yet
    bool m_hasStillLegs{}; // he doesn't walk in the air
    bool m_isAbove{};      // whoever he hunts, in every game
    uint32_t m_below{};                 // whom he circles above
    glm::vec3 m_heading{};              // how he flies above them, units a second
    glm::vec3 m_ahead{};                // the next place above them he makes for
    float m_side{1.f};                  // to their left or right
    bool m_hasFeetOut{};                // nearly down
    Clock::time_point m_turns{};
    Clock::time_point m_comesDown{};    // since when he is on his way down from there
    Whirlwind m_rush{};
    // Between a blow and whoever it was meant for
    uint8_t m_sure{};              // of a hundred, 0: he can't or won't
    std::vector<uint32_t> m_notFor; // form ids
    std::map<uint32_t, bool> m_arms; // whoever is near him, and whether they were about to strike a frame ago
    Clock::time_point m_nextStep{};
    struct
    {
        bool IsOn{}, HasMet{}, IsPaid{};
        uint8_t How{};
        uint32_t Against{}, For{};
        glm::vec3 From{}, To{};
        Clock::time_point Began{};
        const char* pOut{}; // the event that ends how he stands
    } m_step{};              // in every game
    struct
    {
        uint32_t Whom{};
        bool IsBraced{}, IsStill{};
        Clock::time_point Began{}, Until{};
    } m_holds{}; // whoever struck, in the game that has them
    struct
    {
        uint32_t With{};
        bool IsStill{};
        Clock::time_point Until{}, Next{}, Turns{};
    } m_drill{}; // in every game
    // A blow of his own, called back
    uint8_t m_calls{};             // of a hundred, 0: he hasn't learned it
    bool m_hasLooked{};            // one look for every blow
    Clock::time_point m_numb{};    // so long his sword arm hangs
    struct
    {
        bool IsOn{}, HasMet{}, HasDrawn{};
        uint8_t How{};
        uint32_t Turn{}; // degrees, from 360 on the way he stands
        Clock::time_point Began{}, Struck{};
    } m_try{}; // at his post, in every game
    // The empty hand
    struct
    {
        bool IsOn{}, IsWilling{}, HasStopped{}, IsShown{};
        uint32_t Who{};
        glm::vec3 From{}, To{};
        Clock::time_point Began{}, Until{}, Looks{};
    } m_hand{}; // in every game
    struct Calmed
    {
        float Aggression{};
        Clock::time_point Until{};
    };
    std::map<uint32_t, Calmed> m_calmed; // who stopped, in the game that has them
    std::set<uint32_t> m_offered;        // nobody gets it twice
    // Animals he has put to sleep, in every game
    struct Sleeper
    {
        Clock::time_point Until{}; // asleep, and after that at peace
        float Health{}, Aggression{};
        bool IsAwake{}, IsQuiet{}; // IsQuiet: this game keeps it from going for anybody
    };
    std::map<uint32_t, Sleeper> m_asleep;
    std::map<uint32_t, Clock::time_point> m_bared; // whom another game has seen going for him
    std::vector<uint32_t> m_lulls;                 // whom the wave is on its way to
    Clock::time_point m_lullsAt{}, m_nextLull{}, m_nextSleepers{};
    std::optional<Clock::time_point> m_raisesAt; // he has to stand before his hands come up
    int m_raises{};                              // how often he has tried it
    Clock::time_point m_standsUntil{};
    bool m_opens{};
    Clock::time_point m_nextOffer{};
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
    Clock::time_point m_nextStrike{}, m_nextDraw{}, m_nextBow{}, m_nextWreath{}, m_halfWay{};
    Clock::time_point m_shownLast{}; // when this game had him last, while another one runs him
    std::map<uint32_t, Clock::time_point> m_still; // who follows this player and lies stunned, and when it's cast again
    Clock::time_point m_stillUntil{};
    std::deque<std::pair<Clock::time_point, float>> m_falls; // his health in the last seconds
    Clock::time_point m_nextPush{}, m_nextCall{};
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
    Clock::time_point m_nextSoul{}, m_nextStruck{};
    bool m_isHere{};
    bool m_isHunting{};
    uint32_t m_rival{}, m_foe{};
    Clock::time_point m_rivalUntil{}, m_nextTurn{}, m_nextWeighed{};
    glm::vec3 m_goal{};
    // A goal far off: his marker goes ahead of him, one stretch of the way at a time
    void WalkFar(Actor* apActor) noexcept;
    RoadWalk m_road;
    glm::vec3 m_shows{}; // where the marker stands now
    uint32_t m_markerId{};
    Clock::time_point m_nextStretch{};
    std::map<uint32_t, uint8_t> m_worn; // what this game gave him already, and how finely it was worked
    std::map<uint32_t, int> m_putOn;    // what it took off him again, and how often he has put it on since
    std::chrono::steady_clock::time_point m_nextMirror{};
    std::set<uint32_t> m_spells;

    entt::scoped_connection m_dragonbornConnection;
    entt::scoped_connection m_letterConnection;
    entt::scoped_connection m_homeConnection;
    entt::scoped_connection m_blessingConnection;
    entt::scoped_connection m_stepConnection;
    entt::scoped_connection m_stillEndsConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
};