#pragma once

#include <Messages/RequestModEffect.h>

#include <chrono>
#include <mutex>

struct World;
struct TransportService;
struct NotifyModEffect;
struct UpdateEvent;
struct Actor;

/**
 * @brief Shows the others what the mods from the server's pack play on this game's actors.
 *
 * Scripts play animations, smoke and glows with functions the game doesn't tell anybody about, only for the one who uses
 * the thing. Only what belongs to a mod in the pack is sent: the game's own scripts often run in every game already.
 */
struct ModEffectService
{
    ModEffectService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~ModEffectService() noexcept = default;

    TP_NOCOPYMOVE(ModEffectService);

    // Only in this game, the others aren't told
    static void PlayHere(TESForm* apVisualEffect, TESObjectREFR* apActor, bool aStart) noexcept;
    // This player's own animation, weapon away first and the others see it too. On the main thread
    void PlayOnMe(const char* apEvent) noexcept;
    // From the hooks, on a script thread. False: another game's actor already got this one from its owner.
    bool OnPlayed(uint32_t aActorId, uint8_t aWhat, uint32_t aFormId, const char* apEvent, float aTime) noexcept;
    // From the hook, on a script thread. The game loses track of a weapon that is out when such an animation starts: it could
    // never be put away again. True: it goes away first, the animation follows.
    bool PutWeaponAwayFirst(const TESObjectREFR* apReference, const char* apEvent) noexcept;

private:
    struct Played
    {
        uint32_t ActorId;
        uint8_t What;
        uint32_t FormId;
        String Event;
        std::chrono::steady_clock::time_point At;
        bool IsFromNetwork;
    };

    struct Waiting
    {
        String Event;
        std::chrono::steady_clock::time_point Until;
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnNotify(const NotifyModEffect& acMessage) noexcept;
    bool IsFromPack(uint32_t aFormId, const char* apEvent) noexcept;
    // Played there by the other side a moment ago, otherwise it's remembered
    bool WasPlayed(Played aPlayed) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::once_flag m_isRead;
    std::vector<std::string> m_plugins;
    std::vector<std::string> m_events; // small letters
    std::mutex m_lock;
    Vector<Played> m_played;
    Vector<Waiting> m_waiting;

    entt::scoped_connection m_notifyConnection;
    entt::scoped_connection m_updateConnection;
};
