#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <unordered_map>

struct World;
struct TransportService;
struct NotifyMount;
struct UpdateEvent;
struct DisconnectedEvent;
struct ActorRemovedEvent;
struct Actor;
struct NiPoint3;

/**
 * @brief Soldiers who come on a horse and fight from the saddle.
 *
 * The game has everything for it, swings and hits from the saddle work for anybody and whatever way a rider wants to go, the
 * horse takes. It only makes its people get off before they do anything else. So here they don't, until the horse is dead or
 * they get nowhere with it. The game that runs the rider decides, the others put their copies in the saddle as well.
 */
struct RiderService
{
    using Clock = std::chrono::steady_clock;

    enum class Way : uint8_t
    {
        kFight,    // the game's own fighting, only that they stay up
        kRidePast, // no fighting of the game's: they ride where they're sent and swing at whoever is beside them
        kHunt,     // the same, but after the nearest enemy
    };

    RiderService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~RiderService() noexcept = default;

    TP_NOCOPYMOVE(RiderService);

    // Just made by this game, they get on as soon as both are there
    void Pair(uint32_t aRiderId, uint32_t aHorseId) noexcept;
    void GetOff(uint32_t aRiderId, const char* acpWhy) noexcept;
    void SetWay(Way aWay) noexcept;
    [[nodiscard]] std::string Report() noexcept;

    // On any thread
    [[nodiscard]] static bool StaysUp(const Actor* apActor) noexcept;
    // Still on the way into the saddle. Any other order now, and they leave the horse standing
    [[nodiscard]] static bool IsGettingOn(const Actor* apActor) noexcept;
    // Up there, and nobody else should tell them to fight
    [[nodiscard]] static bool IsRidingPast(uint32_t aFormId) noexcept;
    // Rides around somebody and shoots at them, so nobody else should send them anywhere
    [[nodiscard]] static bool IsCircling(uint32_t aFormId) noexcept;
    // Where an arrow of theirs has to go from there, so that it meets whoever they shoot at. False: it's nobody's of ours
    static bool Aim(const Actor* apRider, const NiPoint3& acFrom, float& arHeading, float& arPitch) noexcept;
    // A blow from close by at the horse of an enemy: the one in the saddle, whom it hits instead. Nullptr: the horse has it
    static Actor* StruckInstead(Actor* apHorse, void* apHit) noexcept;

private:
    struct Rider
    {
        uint32_t HorseId{};
        Clock::time_point Since{}, NextTry{}, NextTold{}, NextSwing{}, NextDraw{}, NextHunt{}, SwungAt{}, MovedAt{}, NextShot{}, LetsGoAt{};
        float LastX{}, LastY{};
        bool IsUp{};
        bool IsLoose{}; // up there without the walk, and not tied to the horse yet
        Clock::time_point NextSit{}, DrawsSince{}, TornSince{};
        uint32_t Sits{}; // how often they stood on the horse
        uint32_t PreyId{};
        bool IsCircling{}, GoesLeft{};
        float BodyTurn{}, BodyTilt{}; // against the horse, to the left and up
        Clock::time_point NextCircle{}, NextSide{}, NextPlace{}, DrawsBy{};
        float PlaceX{}, PlaceY{}; // the next one on the way around
        bool IsCharging{}, WasClose{}; // past the enemy with the sword
        float ChargeBest{}; // the closest they came in this charge
        Clock::time_point NextCharge{}, ChargeEnds{}, CrowdedSince{};
        uint32_t BowId{}; // back into the hand afterwards
        size_t Spot{};            // of the two each of them has in turns, see BattleService::LeadTo
        uint32_t Tries{}, Swings{}, Shots{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnNotifyMount(const NotifyMount& acMessage) noexcept;
    void OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    // Why they should get off, nullptr when all is well
    [[nodiscard]] static bool IsTorn(Rider& aRider, Actor* apRider, Actor* apHorse, Clock::time_point aNow) noexcept;
    [[nodiscard]] const char* Ride(Rider& aRider, Actor* apRider, Actor* apHorse, bool aIsOwn, Clock::time_point aNow) noexcept;
    void Fight(Rider& aRider, Actor* apRider, Clock::time_point aNow) noexcept;
    [[nodiscard]] bool Circles(Rider& aRider, Actor* apRider, Clock::time_point aNow) noexcept;
    void SetCircling(Rider& aRider, Actor* apRider, const Actor* apTarget, Clock::time_point aNow) noexcept; // no target: not any more
    void RideAround(Rider& aRider, Actor* apRider, Actor* apTarget, Clock::time_point aNow) noexcept;
    [[nodiscard]] bool Charge(Rider& aRider, Actor* apRider, Actor* apTarget, Clock::time_point aNow) noexcept; // false: on around them
    void EndCharge(Rider& aRider, Actor* apRider, Clock::time_point aNow) noexcept;
    void TurnBodies(float aSeconds) noexcept;
    void Shoot(Rider& aRider, Actor* apRider, Actor* apTarget, Clock::time_point aNow) noexcept;
    void Tell(uint32_t aRiderId, uint32_t aHorseId, uint8_t aKind) noexcept;
    void ClearHorses(Clock::time_point aNow) noexcept;
    void Remember() noexcept;

    World& m_world;
    TransportService& m_transport;
    std::unordered_map<uint32_t, Rider> m_riders;            // by their form id here
    std::unordered_map<uint32_t, Clock::time_point> m_loose; // horses nobody sits on any more, and since when
    Clock::time_point m_nextStep{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_mountConnection;
    entt::scoped_connection m_removedConnection;
    entt::scoped_connection m_disconnectedConnection;
};
