#pragma once

#include <Events/PacketEvent.h>

#include <deque>
#include <map>
#include <memory>
#include <mutex>

struct World;
struct UpdateEvent;
struct RequestNpcTalk;
struct RequestVoice;

/**
 * @brief Players talk to NPCs in their own words. A helper program on this PC (npchelper.py) thinks of the answers and
 * keeps what every NPC remembers in world/npcs, the server decides who hears them.
 */
struct NpcTalkService
{
    NpcTalkService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~NpcTalkService() noexcept = default;

    TP_NOCOPYMOVE(NpcTalkService);

  protected:
    void OnTalk(const PacketEvent<RequestNpcTalk>& acMessage) noexcept;
    void OnVoice(const PacketEvent<RequestVoice>& acMessage) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;

  private:
    struct Talk
    {
        uint32_t ServerId{};
        ConnectionId_t Player{};
        String Name;
        bool IsChild{};
        bool IsGuard{};
        bool IsEvent{};
    };
    struct Heard
    {
        Talk From;
        std::string Text;
        bool IsEnd{};
        bool HasFailed{};
    };
    struct Spoken
    {
        ConnectionId_t Player{};
        uint32_t Id{};
        std::string Text;
        bool HasFailed{};
    };
    // Shared with the threads that wait for the helper, they may still be there when the server goes
    struct Inbox
    {
        std::mutex Lock;
        std::deque<Heard> Lines;
        std::deque<Spoken> Texts;
    };
    // Speech that is still coming in
    struct Voice
    {
        uint32_t Id{};
        uint32_t Next{};
        std::string Data;
        std::string Names;
        bool IsBusy{}; // being written out
    };

    static void Ask(std::shared_ptr<Inbox> apInbox, Talk aTalk, uint16_t aPort, std::string aBody) noexcept;

    static void Hear(std::shared_ptr<Inbox> apInbox, Spoken aSpoken, uint16_t aPort, std::string aData, std::string aNames) noexcept;

    World& m_world;
    std::shared_ptr<Inbox> m_inbox{std::make_shared<Inbox>()};
    std::map<ConnectionId_t, uint32_t> m_waiting; // questions of each player without an answer yet
    std::map<uint32_t, std::string> m_answers;    // what each NPC said so far, for the chat

    std::map<ConnectionId_t, Voice> m_voices;

    entt::scoped_connection m_talkConnection;
    entt::scoped_connection m_voiceConnection;
    entt::scoped_connection m_updateConnection;
};
