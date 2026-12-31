#pragma once

#include <Events/PacketEvent.h>
#include <Services/Chains.h>
#include <Messages/NotifyShackles.h>
#include <Services/Prison.h>
#include <Structs/GameId.h>

#include <chrono>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>

struct World;
struct Player;
struct UpdateEvent;
struct RequestCaptivity;

/**
 * @brief Players who are locked up in an enemy's jail or have to dig in an enemy's mine. Prison has the rules.
 *
 * What they carried is saved with the world before their game takes it away, and they get it back however it ends. War knows who is
 * held where, so that their own side can come for them.
 */
struct PrisonService
{
    PrisonService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~PrisonService() noexcept = default;

    TP_NOCOPYMOVE(PrisonService);

    // aPlace: where they were brought, of BattleRoad. The closest city of that side has them then
    // aIsJail: a guard's arrest, into the jail of the city aPlace, never into a mine
    bool LockUp(entt::entity aPlayer, uint8_t aSide, size_t aPlace, bool aIsJail = false) noexcept;
    // For the next one of a side: a commander can say so. Until then those who keep slaves have a mine, the others a jail
    void SetKind(uint8_t aSide, Prison::Kind aKind) noexcept { m_kinds[aSide] = aKind; }
    // By the login, in small letters. Somebody broke them out, paid for them, or let them go
    bool Release(const std::string& acLogin, Prison::Ending aWhy) noexcept;
    [[nodiscard]] const Prison& Get() const noexcept { return m_prison; }
    // !ransom <name>
    void Ransom(Player* apPlayer, const std::string& acName) noexcept;

    // The L key by somebody who wants a lock open: the chains of the body aTarget, or with 0 whatever is here: their own, a
    // dead guard's key, the key in the jailhouse, somebody's chains next to them
    void Unlock(Player& aPlayer, uint32_t aTarget, uint32_t aSkill) noexcept;
    // Whether that body is in ankle chains: then nobody ties their hands, the lock is what matters
    [[nodiscard]] bool IsChained(uint32_t aBody) const noexcept;
    // Everybody in irons, and what each one's chain goes to
    void Links(NotifyShackles& aNotify) noexcept;
    // Somebody takes up the chain of aTarget's line and drags them along, or lets go of the one they have
    void Drag(Player& aPlayer, uint32_t aTarget) noexcept;
    void LetOut(Player& aPlayer, uint32_t aLength) noexcept; // the chain in their hand
    void Command(const std::string& acLine) noexcept; // the server window's /prison

  private:
    using Clock = std::chrono::steady_clock;

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnRequest(const PacketEvent<RequestCaptivity>& acMessage) noexcept;

    void Load() noexcept;
    void Watch(double aSeconds) noexcept;
    void WatchGuards(size_t aCity, uint8_t aSide, Player& aPlayer, const Prison::Held& acHeld, bool aIsGang, double aSeconds) noexcept;
    [[nodiscard]] bool IsDigging(size_t aCity) const noexcept; // that city has a patch, and it's the hours for it
    [[nodiscard]] std::optional<entt::entity> GuardOf(size_t aCity, uint32_t aWhich, bool aIsDead) const noexcept;
    void WatchGangs() noexcept; // guards at a patch where the war's slaves dig
    // A guard walks them between jail and diggings when the hours change. True while they're on the way
    [[nodiscard]] bool Walks(const Prison::Held& acHeld, Player& aPlayer, entt::entity aBody, bool aToWork, double aSeconds, bool aIsTime) noexcept;
    void TellWar() noexcept;
    void Send(Player& aPlayer, const Prison::Held& acHeld) const noexcept;
    void Say(Player& aPlayer, const std::string& acText) const noexcept;
    void SayAll(const std::string& acText) const noexcept;
    [[nodiscard]] std::string LoginOf(const Player& acPlayer) const noexcept;
    [[nodiscard]] Player* PlayerOf(const std::string& acLogin) const noexcept;
    [[nodiscard]] GameId IdOf(const char* acpPlugin, uint32_t aId) const noexcept;

    World& m_world;
    Prison m_prison;
    std::map<uint8_t, Prison::Kind> m_kinds;
    std::set<std::string> m_died;                    // in there: they wake up in there too
    Chains m_chains;
    std::map<std::string, bool> m_atWork;            // of those who dig: at the patch or in for the night
    struct Walk
    {
        bool ToWork{}, IsGoing{};
        double Since{};
        Clock::time_point Asked{};
    };
    std::map<std::string, Walk> m_walking;           // on the guard's chain just now
    std::map<size_t, uint32_t> m_escorts;            // by city: the number of the guard who walks them
    struct Lead // a chain that is in somebody's hand or on a horse
    {
        uint32_t By{}, Length{};
    };
    struct Stake // a chain tied off somewhere
    {
        glm::vec3 At{};
        uint32_t Length{};
    };
    std::map<uint32_t, Lead> m_leads;                // by the body of whoever is at the front of that chain
    std::map<uint32_t, Stake> m_stakes;              // the same, tied off
    std::set<uint32_t> m_led;                        // everybody who is dragged along, those behind as well
    std::mt19937 m_random{std::random_device{}()};
    std::map<std::string, Prison::Stage> m_told;     // to everybody
    std::map<uint32_t, Clock::time_point> m_asked;   // guards, by their tag
    std::map<uint32_t, Clock::time_point> m_attacks; // and when one was last told to
    bool m_isLoaded{};
    Clock::time_point m_last{}, m_nextTell{}, m_nextSave{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_requestConnection;
};
