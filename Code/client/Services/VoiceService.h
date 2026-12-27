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
 * NPC in front. The microphone is only open while the key is down.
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
        std::vector<int16_t> Samples; // to be read after IsDone
    };

    static void Record(std::shared_ptr<Recording> apRecording) noexcept;
    void Send(const std::vector<int16_t>& acSamples) noexcept;
    void Show(State aState, std::chrono::milliseconds aFor) noexcept;

    World& m_world;
    TransportService& m_transport;

    std::shared_ptr<Recording> m_recording;
    bool m_wasDown{};
    uint32_t m_id{};
    Clock::time_point m_until{};
    std::atomic<State> m_state{State::kIdle};

    entt::scoped_connection m_drawConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_textConnection;
};