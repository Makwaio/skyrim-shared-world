#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyVoiceText;

/**
 * @brief Hold the talk key (V) and speak: the server's PC writes it out, and from there it is as if it was typed to the
 * NPC in front. What is said goes there in pieces while the key is down, so they can listen. The microphone is only open
 * that long.
 */
struct VoiceService
{
    VoiceService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~VoiceService() noexcept;

    TP_NOCOPYMOVE(VoiceService);

    // Held down while the game itself gets the keys
    [[nodiscard]] static bool IsKeyDown(int aKey) noexcept;

    // For tests: a wav file (16000 Hz, 16 bit, one channel) instead of the microphone
    void SendFile(const std::string& acPath) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnText(const NotifyVoiceText& acMessage) noexcept;
    void OnDraw() noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    enum class State
    {
        kIdle,
        kListening,
        kWaiting,
        kNothing, // said nothing, or nobody understood
        kNobody,  // nobody close enough
        kNoMicrophone,
        kNoHelper
    };

    // Shared with the thread that has the microphone open
    struct Recording
    {
        std::atomic<bool> IsHeld{true};
        std::atomic<bool> IsDone{false};
        bool HasFailed{};
        std::vector<int16_t> Samples; // never moves while somebody speaks
        std::atomic<size_t> Filled{}; // that many are there
    };

    static void Record(std::shared_ptr<Recording> apRecording) noexcept;
    void Send(const int16_t* apSamples, size_t aCount, bool aIsAll) noexcept;
    void Show(State aState, std::chrono::milliseconds aFor) noexcept;

    World& m_world;
    TransportService& m_transport;

    std::shared_ptr<Recording> m_recording;
    bool m_wasDown{};
    uint32_t m_id{};
    size_t m_sent{};    // samples of this recording the server has
    uint32_t m_index{}; // and in how many pieces
    Clock::time_point m_until{};
    std::atomic<State> m_state{State::kIdle};

    entt::scoped_connection m_drawConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_textConnection;
};