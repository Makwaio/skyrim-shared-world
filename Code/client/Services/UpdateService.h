#pragma once

#include <atomic>
#include <chrono>
#include <fstream>
#include <string>

struct ImguiService;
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
    UpdateService(entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~UpdateService() noexcept = default;

    TP_NOCOPYMOVE(UpdateService);

    // Which pack this game has, so that the server knows if it has to send one
    void SendModPackState() noexcept;

    // Connecting again would throw away the download that's running, so it says how far that is instead
    bool IsBusy() const noexcept;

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
    void OnDraw() noexcept;
    void Restart() noexcept;

    TransportService& m_transport;
    std::string m_package;
    uint32_t m_nextIndex{};
    std::fstream m_part; // of a mod pack, straight to the disk
    uint32_t m_packNumber{};
    uint32_t m_total{};
    uint32_t m_lastShown{};
    uint32_t m_left{}; // pieces of the mod pack
    std::chrono::steady_clock::time_point m_lastPiece{};
    bool m_close{};
    std::atomic<bool> m_isModPack{};
    std::atomic<State> m_state{State::Idle};
    std::chrono::steady_clock::time_point m_restartAt{};

    // For the bar on the screen, which is drawn on another thread
    std::atomic<uint64_t> m_barDone{}; // bytes
    std::atomic<uint64_t> m_barTotal{};
    std::atomic<uint64_t> m_barStart{}; // GetTickCount64
    std::atomic<uint64_t> m_barLast{};

    entt::scoped_connection m_drawConnection;
    entt::scoped_connection m_chunkConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_modPackConnection;
};
