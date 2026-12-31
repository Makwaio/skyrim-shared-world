#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

struct ImDrawList;
struct ImFontAtlas;

// What the display shows besides the battle itself: whose color is whose, and who else is on the way. Apart from the board, so that the board keeps its
// layout and nothing else has to change with it
struct BoardExtra
{
    struct Army
    {
        uint8_t Side{};
        std::string Name;
        uint32_t Soldiers{}; // 0 when nobody says
        std::chrono::steady_clock::time_point Arrives{};
    };
    uint8_t Enemy{0xFF}, Ally{0xFF};
    std::string Place, Holder; // without a battle: where they are headed, and whose it is
    uint8_t HolderSide{0xFF};
    std::vector<Army> Coming; // whoever arrives first in front
};

/**
 * @brief How a battle stands, in the upper right corner of the screen in the look of Skyrim's own display: its health bar for how many
 * of the enemy are left, thin letters without a box behind them. Nothing else of the game or of this mod is drawn there.
 */
struct BattleBoard
{
    // The letters and the shapes of the bar are one small font. aHeight is the window's, so that nothing is scaled up
    static void AddFonts(ImFontAtlas& aFonts, float aHeight) noexcept;

    // Over a flag post that a player stands close to, half see-through, aX and aY its foot in pixels, aUnit one of 720 of the screen's height: the point's letter, the banner of whoever
    // has it, and while somebody takes it (aRaises) their small banner with a bar that fills in their color
    static void DrawCapture(ImDrawList& aList, float aX, float aY, float aUnit, uint8_t aSide, uint8_t aRaises, uint8_t aUp, char aLetter, uint8_t aTakers = 0, uint8_t aHolders = 0) noexcept;

    // The health of a gate or a ram, in the middle of the screen. aTop is one of 720 of its height, what comes back is where the next one goes
    static float DrawGate(ImDrawList& aList, float aMiddle, float aHeight, float aTop, const std::string& acName, const std::string& acDetail, float aPart, bool aIsBig, bool aIsMending) noexcept;

    // Without a battle (not IsShown) only who is on the way, and nothing when nobody is
    void Draw(ImDrawList& aList, float aWidth, float aHeight, const BoardExtra& acExtra) noexcept;

    bool IsShown{}, IsOver{}, IsWon{}, AreWeAttacking{};
    bool IsFar{}; // whoever looks at it is somewhere else in Skyrim
    std::string Title, Detail; // the detail goes away after a while, unless the battle is over
    std::string Enemies, Allies, Taking;
    uint32_t Attackers{}, AttackersLeft{}, Defenders{}, DefendersLeft{}, Saved{}, Running{}, Dead{}, Hold{}, Taken{};
    bool HasPeople{}; // some of those who live there are in it

  private:
    std::string m_told;
    std::chrono::steady_clock::time_point m_toldAt{};
};
