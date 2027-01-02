#pragma once

#include <Messages/NotifyCaptivity.h>

#include <chrono>
#include <vector>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct TESObjectREFR;

/**
 * @brief This player in an enemy's jail or mine. It is the game's own jail: the cell, the bed, the lock and the chest with what they
 * carried. The mine is any mine of the game, with its veins of ore. PrisonService on the server has the time and a copy of
 * everything they carried, so whatever is missing in the end comes from there.
 */
struct PrisonService
{
    PrisonService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~PrisonService() noexcept = default;

    TP_NOCOPYMOVE(PrisonService);

    // On the game's thread. Whether this player is in ankle chains
    [[nodiscard]] static bool IsChained() noexcept;
    // Whether somebody drags them along, and where their chain lies when somebody has let it go away from the stake
    static void SetChain(bool aIsLed, float aStakeLength, float aX, float aY, float aZ) noexcept; // no stake: 0
    // They open the chest of a jail: only their own things ever come out of it. True: the game hears nothing of it
    [[nodiscard]] static bool OnActivate(TESObjectREFR* apRef) noexcept;

private:
    using Clock = std::chrono::steady_clock;

    enum class Step : uint8_t
    {
        kNone,
        kAsked,   // the server knows what they carry
        kJailed,  // the game was told to lock them up
        kIsIn,
        kLeaves,  // the game was told to let them go
        kGetsAll, // and gave back what it had
        kWaits,   // out by a break-out: what they carried waits in the jail's chest
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnNotify(const NotifyCaptivity& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    void GoIn() noexcept;
    void StayIn() noexcept;
    void GoOut() noexcept;
    void PutIntoCell() noexcept;
    void HandIn() noexcept;   // ore
    void GetAllBack(bool aAll = true) noexcept; // aAll: whatever is in the chest of that jail
    void LockAway() noexcept;
    void TakeMine() noexcept;
    void TellTime() noexcept;
    void Set(Step aStep, std::chrono::milliseconds aWait) noexcept;
    void HoldChain() noexcept; // walking only, and not past the chain's end
    void BarHall() noexcept;  // locks the way out of a hall that serves as a jail
    void OpenHall() noexcept; // and unlocks what BarHall locked
    std::vector<uint32_t> m_barred;
    bool m_isBarred{};
    // Whoever brought them in takes them into the cell, forces them to their knees, unties them and locks the door (1/1/2027)
    void CellScene() noexcept;
    void EndScene() noexcept;
    [[nodiscard]] bool IsAtWork() const noexcept { return static_cast<bool>(m_now.World); }
    [[nodiscard]] bool IsInCell() const noexcept;

    World& m_world;
    TransportService& m_transport;
    NotifyCaptivity m_now{};
    Step m_step{};
    Clock::time_point m_next{}, m_saidAt{}, m_nextWord{}, m_waitsSince{};
    bool m_wasJailed{};
    bool m_wasAtWork{}, m_isSlowed{};
    int m_tries{};
    uint32_t m_guard{}; // server id of who brought them in, 0: no scene
    int m_scene{};      // how far it is
    Clock::time_point m_sceneAt{};
    uint32_t m_guardCell{};
    float m_guardX{}, m_guardY{}, m_guardZ{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_notifyConnection;
    entt::scoped_connection m_disconnectedConnection;
};
