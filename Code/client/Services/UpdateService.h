#pragma once

#include <atomic>
#include <chrono>
#include <fstream>
#include <string>

struct TransportService;
struct NotifyUpdateChunk;
struct NotifyModPackChunk;
struct UpdateEvent;

/**
 * @brief Takes a newer version of the mod from the server, checks that it's signed, installs it and starts the game again.
 * The same for the pack of other mods the server uses (common/ModPack.h).
 */
struct UpdateService
{
    UpdateService(entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~UpdateService() noexcept = default;

    TP_NOCOPYMOVE(UpdateService);

    // Which pack this game has, so that the server knows if it has to send one
    void SendModPackState() noexcept;

private:
    enum class State
    {
        Idle,
        Installing,
        Installed,
        Restarting,
        Failed
    };

    void OnChunk(const NotifyUpdateChunk& acMessage) noexcept;
    void OnModPackChunk(const NotifyModPackChunk& acMessage) noexcept;
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void Restart() noexcept;

    TransportService& m_transport;
    std::string m_package;
    uint32_t m_nextIndex{};
    std::fstream m_part; // of a mod pack, straight to the disk
    uint32_t m_packNumber{};
    uint32_t m_total{};
    uint32_t m_lastShown{};
    bool m_close{};
    std::atomic<bool> m_isModPack{};
    std::atomic<State> m_state{State::Idle};
    std::chrono::steady_clock::time_point m_restartAt{};

    entt::scoped_connection m_chunkConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_modPackConnection;
};
