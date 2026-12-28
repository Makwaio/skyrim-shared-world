#pragma once

#include <DownloadPace.h>
#include <Messages/AuthenticationRequest.h>
#include <Messages/Message.h>
#include <World.h>

using TiltedPhoques::ConnectionId_t;
using TiltedPhoques::Server;
using TiltedPhoques::String;

struct AuthenticationRequest;
struct Player;
struct PartyComponent;

namespace Resources
{
struct ResourceCollection;
}

namespace Console
{
class ConsoleRegistry;
}

struct GameServer final : Server
{
    // TODO: eventually refactor this.
    struct Info
    {
        String name;
        String desc;
        String icon_url;
        String tagList;
        uint16_t tick_rate;
    };

    GameServer(Console::ConsoleRegistry& aConsole) noexcept;
    virtual ~GameServer();

    TP_NOCOPYMOVE(GameServer);

    static GameServer* Get() noexcept;

    void Initialize();
    void Kill();

    bool CheckMoPo();
    void BindMessageHandlers();
    void BindServerCommands();

    void UpdateInfo();
    void UpdateTimeScale();
    void UpdateSettings();
    void SendSettings(Player* apPlayer);

    // Packet dispatching
    void Send(ConnectionId_t aConnectionId, const ServerMessage& acServerMessage, TiltedPhoques::EPacketFlags aPacketFlags = TiltedPhoques::kReliable) const;
    void SendToLoaded(const ServerMessage& acServerMessage) const;
    void SendToPlayers(const ServerMessage& acServerMessage, const Player* apExcludeSender = nullptr) const;
    bool SendToPlayersInRange(const ServerMessage& acServerMessage, const entt::entity acOrigin, const Player* apExcludeSender = nullptr) const;
    void SendToParty(const ServerMessage& acServerMessage, const PartyComponent& acPartyComponent, const Player* apExcludeSender = nullptr) const;
    void SendToPartyInRange(const ServerMessage& acServerMessage, const PartyComponent& acPartyComponent, const entt::entity acOrigin, const Player* apExcludeSender = nullptr) const;

    const Info& GetInfo() const noexcept { return m_info; }

    bool IsRunning() const noexcept { return !m_requestStop; }
    bool IsPasswordProtected() const noexcept { return m_isPasswordProtected; }
    [[nodiscard]] bool IsPublicServer() const noexcept;
    [[nodiscard]] bool AllowsAutoPartyJoin() const noexcept;

    struct Uptime
    {
        int weeks;
        int days;
        int hours;
        int minutes;
    };
    Uptime GetUptime() const noexcept;

    World& GetWorld() const noexcept { return *m_pWorld; }

    [[nodiscard]] const TiltedPhoques::Set<ConnectionId_t>& GetAdminSessions() const noexcept { return m_adminSessions; }

    void AddAdminSession(ConnectionId_t acSession) noexcept { m_adminSessions.insert(acSession); }

    void RemoveAdminSession(ConnectionId_t acSession) noexcept { m_adminSessions.erase(acSession); }

    Player* GetAdminByUsername(const String& acUsername) const noexcept;
    Player const* GetAdminByUsername(const String& acUsername) noexcept;

protected:
    bool ValidateAuthParams(ConnectionId_t aConnectionId, const UniquePtr<AuthenticationRequest>& acRequest);
    void HandleAuthenticationRequest(ConnectionId_t aConnectionId, const UniquePtr<AuthenticationRequest>& acRequest);

    // Implement TiltedPhoques::Server
    void OnUpdate() override;
    void OnConsume(const void* apData, uint32_t aSize, ConnectionId_t aConnectionId) override;
    void OnConnection(ConnectionId_t aHandle) override;
    void OnDisconnection(ConnectionId_t aConnectionId, EDisconnectReason aReason) override;

private:
    void UpdateTitle() const;
    String SanitizeUsername(const String& acUsername) const noexcept;

private:
    std::chrono::high_resolution_clock::time_point m_startTime;
    std::chrono::high_resolution_clock::time_point m_lastFrameTime;
    std::function<void(UniquePtr<ClientMessage>&, ConnectionId_t)> m_messageHandlers[kClientOpcodeMax];

    bool m_isPasswordProtected{};

    Info m_info{};
    UniquePtr<Resources::ResourceCollection> m_pResources;
    Console::ConsoleRegistry& m_commands;

    TiltedPhoques::Set<ConnectionId_t> m_adminSessions;

    // Players with an older version, who are being sent this one
    struct UpdateDownload
    {
        std::shared_ptr<const std::string> Package;
        uint32_t NextIndex{};
        std::chrono::steady_clock::time_point Since{};
        uint64_t Sent{};
        DownloadPace Pace{};
        std::string Address;
        uint32_t First{};   // the piece this connection began with (fix26_resume)
        uint32_t Arrived{}; // pieces that are surely there
    };
    // A game that comes back by itself after a restart of the server closes the connection after 25 seconds and connects
    // again at once. It keeps the pieces it has and takes only the next one, so the download can go on there.
    struct UpdateBreak
    {
        uint32_t Arrived{};
        std::chrono::steady_clock::time_point At{};
    };
    std::map<std::string, UpdateBreak> m_updateBreaks;
    bool OfferUpdate(ConnectionId_t aConnectionId, const String& acVersion) noexcept;
    void SendUpdates() noexcept;
    std::map<ConnectionId_t, UpdateDownload> m_updates;

    // Players who don't have the other mods this server uses yet, and what their game said about that
    struct ModPackDownload
    {
        std::shared_ptr<std::ifstream> File;
        uint64_t Size{};
        uint32_t Number{};
        std::vector<uint32_t> Pieces; // the ones this game doesn't have
        size_t Next{};
        std::chrono::steady_clock::time_point Since{}; // the last piece
        uint64_t Sent{};
        DownloadPace Pace{};
    };
    struct ModPackState
    {
        uint32_t Number{};
        uint32_t PartNumber{};
        uint64_t PartSize{};
        std::vector<std::string> Have;
    };
    bool OfferModPack(ConnectionId_t aConnectionId) noexcept;
    void SendModPacks() noexcept;
    std::map<ConnectionId_t, ModPackDownload> m_modPacks;
    std::map<ConnectionId_t, ModPackState> m_modPackStates;
    TiltedPhoques::Map<ConnectionId_t, entt::entity> m_connectionToEntity;

    UniquePtr<World> m_pWorld;

    bool m_requestStop;

    static inline GameServer* s_pInstance = nullptr;
};
