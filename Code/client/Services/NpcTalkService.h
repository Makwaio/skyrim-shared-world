#pragma once

#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyNpcTalk;
struct NotifyNpcVoice;
struct Actor;

/**
 * @brief What a player types while standing in front of an NPC goes to that NPC too, and what it answers shows as a
 * subtitle for everyone nearby.
 */
struct NpcTalkService
{
    NpcTalkService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~NpcTalkService() noexcept = default;

    TP_NOCOPYMOVE(NpcTalkService);

    // On the main thread. True when there was someone to hear it.
    bool Say(const std::string& acText) noexcept;
    // Names worth knowing for whoever writes out what the player says
    [[nodiscard]] std::string NamesAround() const noexcept;
    // This player smokes something: someone nearby may have an opinion
    void OnSmoked(const std::string& acEvent) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNpcTalk(const NotifyNpcTalk& acMessage) noexcept;
    void OnNpcVoice(const NotifyNpcVoice& acMessage) noexcept;

    void OnDraw() noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    struct Line
    {
        std::string Text;
        std::string Voice; // as it came, VoiceCodec.h
    };

    // The mouth of someone who is speaking
    struct Mouth
    {
        std::vector<float> Loudness; // 0 to 1, for every kMouthStep
        Clock::time_point Started{};
    };

    struct Speaker    {
        std::deque<Line> Lines;
        bool IsShowing{};
        Clock::time_point Until{};
    };

    // An NPC that smokes, the way the mod's own scripts do it
    struct Smoke
    {
        const struct SmokeKind* pKind{};
        Clock::time_point Started{}; // this puff
        Clock::time_point Until{};   // no new puff after this
        float X{}, Y{};              // where they stand
        bool HasLit{};
        bool IsExhaling{};
        bool IsPlaying{}; // the game says the animation runs
        int Interrupted{};
    };

    // Someone who came along to smoke where nobody sees it
    struct Outing
    {
        uint32_t FormId{};
        Clock::time_point Since{};
        Clock::time_point QuietSince{};
        Clock::time_point There{}; // told them that this is the place
        Clock::time_point NextLook{};
        Clock::time_point Leaves{};
        float FromX{}, FromY{}; // where they were asked
        float LastX{}, LastY{}; // of the player
        bool HasSmoked{};
    };
    void UpdateOuting() noexcept;

    [[nodiscard]] Actor* FindListener(const std::string& acText) noexcept;
    bool Tell(Actor* apListener, const std::string& acText, bool aIsEvent) noexcept;
    void Act(Actor* apActor, uint32_t aPlayerServerId, const std::string& acAction) noexcept;
    void StartSmoking(Actor* apActor, const std::string& acKind) noexcept;
    void StopSmoking(uint32_t aFormId) noexcept;
    void UpdateSmoking() noexcept;
    void HideSubtitle(uint32_t aFormId) noexcept;
    // How long it takes, 0 when there is nothing to hear
    std::chrono::milliseconds Speak(Actor* apActor, const std::string& acVoice) noexcept;
    void UpdateMouths() noexcept;

    World& m_world;
    TransportService& m_transport;

    std::unordered_map<uint32_t, Speaker> m_speakers; // by form id
    std::map<uint32_t, std::string> m_subtitles; // what is on the screen now, drawn by another thread
    std::mutex m_drawLock;
    uint32_t m_lastListener{};
    Clock::time_point m_lastTalk{};
    std::unordered_map<uint32_t, Smoke> m_smoking; // by form id
    Outing m_outing;
    std::unordered_map<uint32_t, Clock::time_point> m_reacted; // who said something about smoking, and when
    Clock::time_point m_lastReaction{};

    std::unordered_map<uint32_t, std::string> m_voices; // by server id, waiting for the words
    std::unordered_map<uint32_t, Mouth> m_mouths;       // by form id
    uint32_t m_soundNumber{};

    entt::scoped_connection m_drawConnection;
    entt::scoped_connection m_voiceConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_talkConnection;
};
