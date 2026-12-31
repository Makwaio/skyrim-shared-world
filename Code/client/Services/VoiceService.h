#pragma once

#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <Services/OpenEar.h>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyVoiceText;

/**
 * @brief Hold the talk key (V) and speak: the server's PC writes it out, and from there it is as if it was typed to the
 * NPC in front. What is said goes there in pieces while the key is down, so they can listen. The microphone stays
 * open for a minute after that, and nothing of it is kept.
 *
 * Or without a key, for whoever wants that (ModKeys::IsMicOpen): it is open all the time, OpenEar finds out when somebody
 * speaks, and only that is sent, with whom the player looked at. The helper decides whether it was meant for anybody here
 * (npcmic.py), everything else is forgotten there. The talk key mutes it then.
 */
struct VoiceService
{
    VoiceService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~VoiceService() noexcept;

    TP_NOCOPYMOVE(VoiceService);

    // Held down while the game itself gets the keys
    [[nodiscard]] static bool IsKeyDown(int aKey) noexcept;
    // The key the player talks with (ModKeys)
    [[nodiscard]] static int TalkKey() noexcept;

    // For tests: a wav file (16000 Hz, 16 bit, one channel) instead of the microphone
    void SendFile(const std::string& acPath) noexcept;
    // The same for the open one, with what the PC plays meanwhile or ""
    void OpenFile(const std::string& acPath, const std::string& acPlayed) noexcept;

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
        kNoHelper,
        kEnough // the open microphone had its answers for this hour
    };

    // Shared with the two threads that listen all the time
    struct Ear
    {
        std::atomic<bool> IsOn{true};
        std::atomic<bool> Takes{false}; // not in a menu or another window
        std::atomic<bool> HasFailed{false};
        std::atomic<bool> IsSpeaking{false};
        std::atomic<float> Played{0.f}; // how loud the PC is right now, whatever plays it
        std::mutex Lock;
        std::vector<OpenEar::Stretch> Done;
        std::vector<int16_t> File, FilePlayed; // for tests
    };
    struct Look
    {
        std::chrono::steady_clock::time_point At;
        uint32_t FormId;
        float Far;
        std::string Name;
    };

    // Shared with the thread that has the microphone open
    struct Recording
    {
        std::atomic<bool> IsHeld{true};
        std::atomic<bool> IsDone{false};
        bool HasFailed{};
        std::vector<int16_t> Samples; // never moves while somebody speaks
        std::atomic<size_t> Filled{}; // that many are there
        std::atomic<size_t> Before{}; // and so many of them are from before the key went down
    };

    static void Record(std::shared_ptr<Recording> apRecording) noexcept;
    void Send(const int16_t* apSamples, size_t aCount, bool aIsAll) noexcept;
    static void HearRoom(std::shared_ptr<Ear> apEar) noexcept;
    static void HearPc(std::shared_ptr<Ear> apEar) noexcept;
    static void HearFile(std::shared_ptr<Ear> apEar) noexcept;
    static void Take(Ear& aEar, OpenEar& aOpen, const int16_t* apFrame, float aPlayed) noexcept;
    void OpenUpdate() noexcept;
    void CloseEar() noexcept;
    void SendOpen(const OpenEar::Stretch& acStretch) noexcept;
    void OnOpenText(const NotifyVoiceText& acMessage) noexcept;
    void DrawOpen() noexcept;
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

    // The open microphone
    std::shared_ptr<Ear> m_ear;
    bool m_isMuted{};
    Clock::time_point m_earAgain{}, m_nextLook{}, m_openUntil{};
    std::deque<Look> m_looks;
    std::deque<OpenEar::Stretch> m_waiting;
    uint32_t m_openId{};                  // the one that is being written out, 0 for none
    uint32_t m_openLook{}, m_openTalk{};  // whom they looked at and talked with then
    std::string m_openLookName, m_openTalkName;
    enum class Sign
    {
        kNone,
        kMuted,
        kOpen,
        kHears
    };
    std::atomic<Sign> m_sign{Sign::kNone};
    std::mutex m_signLock;
    std::string m_signName; // who listens to them

    entt::scoped_connection m_drawConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_textConnection;
};