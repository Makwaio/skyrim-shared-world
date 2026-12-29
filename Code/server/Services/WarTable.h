#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

struct Player;
struct War;

/**
 * @brief The players' door to the War Table: who is sworn to which side, what they may order, and what their screen is told.
 *
 * War does the fighting and knows nothing about this. A player asks with a "!war ..." chat command and is answered with the whole
 * state of the war as JSON, in a chat message from "WarTable" that their game hands to the screen. While the screen is open the
 * state is sent again every two seconds. A side's own leader gives the same orders through War itself.
 */
struct WarTable
{
    // One line after "!war ", from a player who is logged in as acAccount
    void Hear(War& aWar, Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept;
    // Once a second
    void Tick(War& aWar, const std::vector<Player*>& acPlayers) noexcept;

    void Load(const std::filesystem::path& acFile) noexcept;

    // The side somebody is sworn to, or -1
    [[nodiscard]] int SideOf(const std::string& acAccount) const noexcept;

  private:
    struct Viewer
    {
        std::string Account;
        uint32_t Wait{};
    };
    struct News
    {
        uint8_t Side{}; // who gets to read it
        std::string Tag, Text;
    };

    void Join(War& aWar, const std::string& acAccount, uint8_t aSide) noexcept;
    bool Order(War& aWar, const std::string& acAccount, const std::string& acKind, size_t aFrom, size_t aTo, uint32_t aCount, const std::string& acLed = {}) noexcept;
    void Courier(War& aWar, const std::string& acAccount, const std::string& acWhat, uint8_t aOther) noexcept;
    void Trade(War& aWar, uint8_t aSide, uint8_t aOther) noexcept;
    void Leaders(War& aWar) noexcept;
    void CallAllies(War& aWar, const std::string& acAccount, size_t aPlace, size_t aOnly) noexcept; // aOnly: that side, or anything past the sides for all
    // Why an ally stays at home. Empty: they come
    [[nodiscard]] std::string WhyNot(War& aWar, uint8_t aSide, uint8_t aAlly, size_t aPlace) const noexcept;
    // Of the last ones that were sent from here: "28 men leave Solitude for Morthal, there in 6:10."
    [[nodiscard]] std::string LastSent(War& aWar) const noexcept;
    // From the panel of the world map. Says in words what comes of it
    void Ask(War& aWar, Player* apPlayer, const std::string& acAccount, const std::string& acWhat, const std::string& acWho, const std::string& acPlace) noexcept;
    void Stance(War& aWar, const std::string& acAccount, size_t aPlace, const std::string& acStance) noexcept;
    // Players who signed up as commanders hear in their chat what they are told, with the table shut too
    void Tell(War& aWar, const std::vector<Player*>& acPlayers) noexcept;
    void Say(uint8_t aSide, const std::string& acTag, const std::string& acText) noexcept;
    void Send(War& aWar, Player* apPlayer, const std::string& acAccount) const noexcept;
    [[nodiscard]] std::string State(War& aWar, const std::string& acAccount) const noexcept;
    void Save() const noexcept;

    std::filesystem::path m_file;
    std::map<std::string, uint8_t> m_members;   // by account
    std::map<size_t, std::string> m_stances;    // by place, "hold" is not kept
    std::map<size_t, std::vector<int>> m_wants; // the mix that was asked for, by place
    std::map<size_t, bool> m_paused;
    std::map<uint32_t, Viewer> m_viewers;       // by player, whose screen is open
    std::deque<News> m_news;
    uint32_t m_envoy{1000000};                  // numbers for what is proposed from here, away from everybody else's
    std::map<uint32_t, std::string> m_asked;     // orders given from here, by their number: whose
    std::set<std::string> m_online;              // accounts of everybody who plays
    std::map<uint32_t, int> m_told;              // orders to players, by their number: what they last heard of it
    uint32_t m_leaders{};                       // seconds since the leaders last dealt with each other
};
