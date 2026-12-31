#pragma once

// Commanders who ask a player for help, offer theirs, warn them and answer when they're asked (31/12/2026). War holds one as
// m_asks and calls Tick once a second. What a player hears and who has to ride with it is taken by BattleService. Nothing is saved:
// after a new start of the server the commanders ask again.

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

struct War;

struct WarAsks
{
    enum class What : uint8_t
    {
        kAttack,  // join us on our front
        kRelieve, // come to our aid, we're losing
        kDefend,  // fall back and defend that place
        kOffer,   // their men would join yours
    };
    enum class State : uint8_t
    {
        kRides,    // a courier is on his way with it
        kOpen,     // they have heard it and not answered
        kAccepted, // it's marked on their map
    };

    static constexpr double kNear = 5000.;      // whoever is that close says it himself
    static constexpr double kAnswers = 300.;    // seconds a player has to say yes or no
    static constexpr double kHolds = 1500.;     // and that somebody waits for them who said yes, at the most
    static constexpr double kRest = 300.;       // until the same player is asked again
    static constexpr double kSame = 900.;       // and about the same place
    static constexpr size_t kMostAccepted = 2;  // so many at once

    struct Player // one who has sworn to a side and plays right now
    {
        std::string Account, Name;
        uint8_t Side{};
        double X{}, Y{};
        uint32_t Men{};    // of their platoon
        bool IsOutside{};  // under the sky
    };
    struct Ask
    {
        uint32_t Id{};
        std::string To;
        uint8_t Side{};           // of the commander who asks
        uint32_t Officer{}, Army{}; // who asks, and the men they're out with
        std::string By;           // their rank and name
        What Is{};
        State Now{};
        size_t Place{}, From{};   // what it is about, and the place they are at or closest to
        std::string Text;
        double Seconds{};         // kRides: until it is there at the latest, then: until it's over
        bool Came{};
        double Due{};             // until then somebody who said yes may still be on their way
        double Waits{}; // accepted: their men stay outside for this player until then
    };
    struct Say // in a player's own game
    {
        std::string To, By, Text;
    };
    struct Courier // somebody rides with it: BattleService sends them and tells with Arrived how it went
    {
        uint32_t Ask{};
        uint8_t Side{};
        size_t From{}, To{};
    };
    struct Mark // what a player's map shows
    {
        uint32_t Id{};
        What Is{};
        State Now{};
        uint8_t Side{};
        size_t Place{};
        uint32_t Seconds{};
        std::string By;
    };

    void Tick(War& aWar, double aSeconds, const std::vector<Player>& acPlayers) noexcept;
    void Arrived(War& aWar, uint32_t aAsk, bool aIsThere) noexcept;
    // Yes or no to the one with that number, with 0 to the oldest that waits. What the player is told
    std::string Answer(War& aWar, const std::string& acAccount, uint32_t aAsk, bool aIsYes) noexcept;
    // The player asks for men where they are. Who comes, or why nobody does
    std::string Backup(War& aWar, const std::string& acAccount) noexcept;
    [[nodiscard]] std::vector<Say> TakeSays() noexcept { return std::exchange(m_says, {}); }
    [[nodiscard]] std::vector<Courier> TakeCouriers() noexcept { return std::exchange(m_couriers, {}); }
    [[nodiscard]] std::vector<Mark> MarksOf(const std::string& acAccount) const noexcept;
    [[nodiscard]] const std::vector<Ask>& GetAsks() const noexcept { return m_asks; }

    // ---- What War::HoldsBack keeps about men who stand outside and look ------------------------------------------------
    std::map<uint32_t, double> Since; // army, when they stopped there first

    double Now{}; // seconds the war has run since the start, War::Tick counts them

  private:
    void Look(War& aWar, const Player& acPlayer) noexcept;
    void Watch(War& aWar) noexcept;
    void Among(War& aWar) noexcept; // commanders ask each other
    void Put(War& aWar, const Player& acPlayer, Ask aAsk) noexcept;
    void Hear(War& aWar, Ask& aAsk) noexcept; // it has reached them
    void Tell(const std::string& acTo, const std::string& acBy, const std::string& acText) noexcept { m_says.push_back({acTo, acBy, acText}); }
    [[nodiscard]] const Player* Find(const std::string& acAccount) const noexcept;

    std::vector<Ask> m_asks;
    std::vector<Say> m_says;
    std::vector<Courier> m_couriers;
    std::vector<Player> m_players;
    std::map<std::string, double> m_next, m_backupAt;       // account
    std::map<std::pair<std::string, size_t>, double> m_told; // account and place
    std::set<std::pair<std::string, uint32_t>> m_warned;     // account and army
    std::map<std::pair<uint8_t, size_t>, double> m_helped;   // side and place: when its commander asked the neighbors last
    double m_lookIn{}, m_amongIn{};
    uint32_t m_last{};
};
