#pragma once

#include <Structs/SquadStep.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct ImDrawList;
struct ImFontAtlas;

/**
 * @brief The command wheel for whoever leads men, and the list of them at the edge of the screen. Nothing in here knows the game:
 * BattleService says what there is (Info), hands on what the mouse does, and gets back what was ordered.
 *
 * Point at a command and let go of the key: they do it. The wheel of the mouse says how many, the inner ring who. A click gives
 * the order as well, and the wheel stays open for the next part of them. The right button goes on to the next target.
 */
struct SquadWheel
{
    using Clock = std::chrono::steady_clock;

    enum Command : uint8_t
    {
        kAttack,
        kDefend,
        kTake,
        kHall,
        kPatrol,
        kHold,
        kFollow,
        kRegroup,
        kFallBack,
        kCalm,
        kRecruit,
        kDismiss,
        kPower, // the power of the side, for a player who commands
        kCommands,
    };
    enum Pool : uint8_t
    {
        kFree,  // whoever has no job
        kAll,
        kGroup,
    };
    struct Option // where to, or against whom
    {
        std::string Name;
        SquadStep Step;
    };
    struct Soldier
    {
        std::string Name;
        float Health{}; // 0 to 1, below 0 when they're out of sight
        uint32_t Kills{};
        uint8_t Group{};
        bool IsCalm{};
    };
    struct Job // of a group
    {
        uint8_t Id{};
        uint8_t Sign{kCommands}; // the command whose sign it has
        std::string Text;        // "Taking point B"
    };
    struct Info
    {
        std::vector<Soldier> Men;
        std::vector<Job> Jobs;
        uint32_t Near{}, Most{50}; // who would come along, and how many anybody can lead
        std::array<std::vector<Option>, kCommands> Options;
        std::array<std::string, kCommands> Why; // it can't be done here
    };
    struct Order
    {
        Command What{};
        Pool From{};
        uint8_t Group{};
        uint32_t Count{};
        bool IsAll{}; // of that pool
        std::optional<Option> Where;
    };

    static void AddFonts(ImFontAtlas& aFonts, float aHeight) noexcept;
    static const char* NameOf(Command aCommand) noexcept;

    void Set(Info aInfo) noexcept;
    [[nodiscard]] const Info& GetInfo() const noexcept { return m_info; }

    void Open() noexcept;
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return m_isOpen; }
    void Move(float aX, float aY) noexcept;  // in 720ths of the screen's height
    void Scroll(int aSteps) noexcept;        // up is more of them
    std::optional<Order> Click() noexcept;   // an order when a command was under it
    std::optional<Order> LetGo() noexcept;   // the same for the key
    void NextTarget() noexcept;
    // The key: its name to show. True from Click on the plate below until another one was pressed
    void SetKey(std::string aName, std::string aTold = {}) noexcept;
    [[nodiscard]] bool IsAskingForKey() const noexcept { return m_asksForKey; }

    void Draw(ImDrawList& aList, float aWidth, float aHeight) noexcept;
    // The men at the left edge: each with name, health and kills, or by groups when there are many
    void DrawParty(ImDrawList& aList, float aWidth, float aHeight) const noexcept;

private:
    enum class Over : uint8_t { kNothing, kCommand, kRing, kKey };
    struct Pointed
    {
        Over Is{};
        uint8_t At{};
    };
    struct Slice // of the inner ring
    {
        std::string Text;
        Pool From{};
        uint8_t Group{};
        uint8_t Part{1}; // of the pool, 1 for all of it
    };

    [[nodiscard]] Pointed Under(bool aWithKey = true) const noexcept;
    [[nodiscard]] std::vector<Slice> Slices() const noexcept;
    [[nodiscard]] uint32_t SizeOf(Pool aFrom, uint8_t aGroup) const noexcept;
    [[nodiscard]] uint32_t Count() const noexcept;
    [[nodiscard]] uint32_t RecruitCount() const noexcept;
    [[nodiscard]] bool CanDo(Command aCommand) const noexcept;
    [[nodiscard]] const Option* OptionOf(Command aCommand) const noexcept;
    std::optional<Order> Give(Command aCommand) noexcept;
    void Settle() noexcept; // on whoever is free, or on all of them

    Info m_info;
    bool m_isOpen{}, m_asksForKey{};
    float m_x{}, m_y{};
    Pool m_from{};
    uint8_t m_group{};
    uint32_t m_count{}, m_recruits{}; // 0: all of them
    std::array<size_t, kCommands> m_option{};
    std::string m_key, m_told;
    Clock::time_point m_openedAt{}, m_toldAt{};
};
