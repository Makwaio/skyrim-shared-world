#pragma once
// Made by final.py of the fight simulator (project files balance/sim), don't edit by hand. Same numbers as balance54.json, which goes into the plugin.
// Sides in the order of the plugin: imperials, argonians, stormcloaks, whiterun, forsworn, thalmor, darkelves, redguards, orcs, vampires, dawnguard, vigil, dragonborn. Kinds: 0 soldier with a one-handed weapon and a shield, 1 archer on a horse since 64 (before that retired, was the sword; see Merge), 2 greatsword, 3 bow, 4 mage, 5 elite, 6 healer, 7 and 8 the side's two special units.
// Gear 0 to 3 = the four steps of the barracks (0 plain, 1 better set of the first step, 2 and 3 the steps after it).
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <type_traits>
#include "WarConjure.h"
namespace WarBalance
{
inline constexpr int kSides = 13, kKinds = 9, kGears = 4;
inline constexpr int kUsualGold = 155; // what WarMix::Price answers when nobody is in the mix
// Gold for one man with his gear. 0 = this side can't train the kind. Real gold while fBarracksPrice is 24 (multiply by fBarracksPrice / 24). The cheapest man costs 100, a usual one of all the sides about 155 (kUsualGold). The price of the gear is already in it.
inline constexpr std::int32_t kGold[kSides][kKinds][kGears] = {
    { {120, 130, 135, 170}, {185, 190, 200, 250}, {260, 275, 290, 300}, {115, 120, 125, 155}, {0, 0, 0, 0}, {140, 150, 160, 200}, {1500, 1550, 1650, 1900}, {225, 250, 290, 320}, {270, 285, 345, 375} } /* imperials */,
    { {150, 155, 185, 195}, {230, 240, 270, 290}, {245, 260, 275, 290}, {145, 150, 170, 180}, {0, 0, 0, 0}, {195, 205, 240, 250}, {1650, 1750, 2000, 2100}, {225, 255, 295, 340}, {280, 295, 300, 320} } /* argonians */,
    { {110, 115, 145, 150}, {170, 185, 230, 240}, {215, 235, 265, 280}, {105, 115, 145, 150}, {0, 0, 0, 0}, {140, 150, 190, 195}, {1300, 1400, 1700, 1750}, {240, 260, 300, 315}, {255, 295, 350, 355} } /* stormcloaks */,
    { {125, 150, 155, 165}, {185, 200, 210, 250}, {220, 250, 260, 275}, {115, 125, 130, 155}, {0, 0, 0, 0}, {180, 190, 200, 210}, {1400, 1600, 1700, 1800}, {325, 370, 425, 470}, {180, 205, 215, 230} } /* whiterun */,
    { {135, 140, 145, 155}, {210, 215, 240, 250}, {215, 230, 265, 280}, {130, 135, 150, 155}, {135, 150, 160, 165}, {150, 160, 165, 175}, {1450, 1550, 1700, 1800}, {275, 300, 350, 360}, {350, 355, 380, 390} } /* forsworn */,
    { {145, 150, 160, 165}, {225, 230, 250, 255}, {250, 265, 280, 290}, {140, 145, 155, 160}, {180, 185, 195, 205}, {160, 170, 180, 185}, {1700, 1750, 1850, 1950}, {240, 280, 310, 360}, {395, 400, 430, 435} } /* thalmor */,
    { {180, 200, 210, 225}, {255, 270, 290, 305}, {260, 275, 290, 305}, {160, 170, 180, 190}, {145, 150, 160, 165}, {240, 250, 265, 280}, {1900, 2000, 2100, 2250}, {250, 280, 315, 335}, {270, 275, 295, 300} } /* darkelves */,
    { {125, 135, 140, 160}, {170, 175, 185, 230}, {190, 205, 215, 245}, {105, 110, 115, 145}, {0, 0, 0, 0}, {160, 170, 180, 195}, {1300, 1400, 1500, 1700}, {235, 260, 280, 325}, {370, 445, 510, 575} } /* redguards */,
    { {130, 145, 185, 195}, {185, 215, 265, 280}, {290, 305, 340, 360}, {115, 135, 165, 175}, {0, 0, 0, 0}, {185, 195, 230, 245}, {1600, 1750, 2100, 2200}, {540, 570, 675, 750}, {510, 555, 645, 700} } /* orcs */,
    { {165, 180, 200, 210}, {225, 255, 270, 280}, {315, 350, 365, 385}, {140, 160, 170, 175}, {255, 270, 285, 300}, {235, 250, 260, 275}, {2100, 2300, 2450, 2550}, {650, 715, 765, 895}, {945, 970, 1125, 1275} } /* vampires */,
    { {115, 120, 125, 135}, {215, 225, 250, 265}, {225, 235, 245, 260}, {135, 140, 155, 165}, {0, 0, 0, 0}, {140, 150, 155, 165}, {1400, 1500, 1600, 1700}, {550, 605, 650, 905}, {175, 185, 200, 210} } /* dawnguard */,
    { {115, 120, 125, 155}, {160, 170, 175, 225}, {210, 220, 230, 245}, {100, 105, 110, 140}, {0, 0, 0, 0}, {140, 145, 150, 195}, {1300, 1350, 1400, 1700}, {175, 190, 220, 250}, {175, 190, 215, 245} } /* vigil */,
    { {160, 170, 180, 190}, {190, 200, 210, 240}, {270, 285, 300, 315}, {120, 125, 130, 150}, {0, 0, 0, 0}, {215, 225, 235, 245}, {1700, 1800, 1900, 2000}, {620, 665, 805, 820}, {310, 360, 430, 490} } /* dragonborn */ };
// How hard he hits and how long he stands in a fight nobody sees. The gear is already in it: these take the place of kHits, kStands and Treasury's Strength.
inline constexpr float kHits[kSides][kKinds][kGears] = {
    { {0.45f, 0.50f, 0.55f, 0.89f}, {1.08f, 1.19f, 1.32f, 1.94f}, {3.49f, 3.85f, 4.24f, 4.67f}, {0.49f, 0.54f, 0.60f, 0.88f}, {0.00f, 0.00f, 0.00f, 0.00f}, {0.83f, 0.91f, 1.03f, 1.63f}, {0.90f, 0.90f, 0.90f, 0.90f}, {2.11f, 2.64f, 3.54f, 4.37f}, {3.15f, 3.47f, 5.03f, 5.93f} } /* imperials */,
    { {0.68f, 0.75f, 1.07f, 1.18f}, {1.65f, 1.83f, 2.38f, 2.62f}, {3.13f, 3.45f, 3.90f, 4.29f}, {0.75f, 0.83f, 1.08f, 1.19f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.56f, 1.72f, 2.34f, 2.58f}, {0.90f, 0.90f, 0.90f, 0.90f}, {2.22f, 2.93f, 3.91f, 5.15f}, {3.47f, 3.86f, 4.05f, 4.52f} } /* argonians */,
    { {0.36f, 0.41f, 0.64f, 0.71f}, {0.92f, 1.03f, 1.67f, 1.85f}, {2.38f, 2.80f, 3.60f, 3.97f}, {0.42f, 0.47f, 0.76f, 0.84f}, {0.00f, 0.00f, 0.00f, 0.00f}, {0.81f, 0.91f, 1.45f, 1.60f}, {0.90f, 0.90f, 0.90f, 0.90f}, {2.44f, 2.76f, 3.77f, 4.06f}, {2.69f, 3.60f, 5.02f, 5.17f} } /* stormcloaks */,
    { {0.47f, 0.67f, 0.74f, 0.81f}, {1.12f, 1.28f, 1.41f, 1.91f}, {2.50f, 3.19f, 3.52f, 3.88f}, {0.51f, 0.58f, 0.64f, 0.87f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.34f, 1.48f, 1.63f, 1.80f}, {0.90f, 0.90f, 0.90f, 0.90f}, {7.18f, 9.26f, 12.24f, 14.88f}, {1.03f, 1.40f, 1.82f, 3.01f} } /* whiterun */,
    { {0.55f, 0.60f, 0.67f, 0.74f}, {1.34f, 1.47f, 1.83f, 2.00f}, {2.37f, 2.66f, 3.60f, 3.97f}, {0.61f, 0.67f, 0.83f, 0.91f}, {0.81f, 0.97f, 1.07f, 1.18f}, {0.94f, 1.04f, 1.14f, 1.26f}, {0.90f, 0.90f, 0.90f, 0.90f}, {6.04f, 7.18f, 9.77f, 10.21f}, {9.64f, 9.69f, 11.66f, 11.94f} } /* forsworn */,
    { {0.64f, 0.71f, 0.78f, 0.86f}, {1.61f, 1.76f, 1.94f, 2.13f}, {3.25f, 3.58f, 3.95f, 4.36f}, {0.73f, 0.80f, 0.88f, 0.97f}, {1.36f, 1.50f, 1.65f, 1.82f}, {1.06f, 1.18f, 1.30f, 1.43f}, {0.90f, 0.90f, 0.90f, 0.90f}, {2.85f, 3.92f, 4.80f, 6.46f}, {7.74f, 7.74f, 9.10f, 9.10f} } /* thalmor */,
    { {1.02f, 1.23f, 1.35f, 1.57f}, {2.13f, 2.35f, 2.57f, 2.88f}, {3.49f, 3.87f, 4.27f, 4.71f}, {0.97f, 1.07f, 1.17f, 1.31f}, {0.89f, 0.98f, 1.09f, 1.20f}, {2.37f, 2.61f, 2.88f, 3.17f}, {0.90f, 0.90f, 0.90f, 0.90f}, {3.96f, 4.97f, 6.36f, 7.18f}, {4.55f, 4.83f, 5.54f, 5.54f} } /* darkelves */,
    { {0.47f, 0.56f, 0.62f, 0.77f}, {0.86f, 1.01f, 1.10f, 1.69f}, {1.84f, 2.13f, 2.35f, 3.14f}, {0.39f, 0.46f, 0.50f, 0.77f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.07f, 1.18f, 1.30f, 1.54f}, {0.90f, 0.90f, 0.90f, 0.90f}, {2.14f, 2.65f, 3.06f, 4.13f}, {5.35f, 7.69f, 10.13f, 12.80f} } /* redguards */,
    { {0.54f, 0.65f, 1.03f, 1.15f}, {1.08f, 1.52f, 2.20f, 2.42f}, {4.37f, 4.82f, 5.95f, 6.56f}, {0.49f, 0.69f, 1.00f, 1.10f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.42f, 1.57f, 2.17f, 2.43f}, {0.90f, 0.90f, 0.90f, 0.90f}, {12.84f, 14.42f, 20.15f, 24.95f}, {11.53f, 13.69f, 18.59f, 21.64f} } /* orcs */,
    { {0.84f, 1.00f, 1.23f, 1.36f}, {1.58f, 2.09f, 2.29f, 2.53f}, {5.04f, 6.21f, 6.85f, 7.55f}, {0.72f, 0.95f, 1.04f, 1.15f}, {2.85f, 3.14f, 3.46f, 3.82f}, {2.28f, 2.52f, 2.78f, 3.06f}, {0.90f, 0.90f, 0.90f, 0.90f}, {20.25f, 24.23f, 27.84f, 38.12f}, {42.77f, 44.93f, 60.58f, 77.36f} } /* vampires */,
    { {0.40f, 0.45f, 0.49f, 0.54f}, {1.43f, 1.58f, 2.00f, 2.20f}, {2.57f, 2.83f, 3.12f, 3.44f}, {0.65f, 0.72f, 0.91f, 1.00f}, {0.00f, 0.00f, 0.00f, 0.00f}, {0.81f, 0.90f, 0.99f, 1.09f}, {0.90f, 0.90f, 0.90f, 0.90f}, {17.49f, 21.09f, 24.57f, 47.26f}, {1.04f, 1.21f, 1.92f, 2.16f} } /* dawnguard */,
    { {0.40f, 0.44f, 0.49f, 0.74f}, {0.81f, 0.90f, 0.99f, 1.61f}, {2.21f, 2.44f, 2.76f, 3.05f}, {0.37f, 0.41f, 0.45f, 0.73f}, {0.00f, 0.00f, 0.00f, 0.00f}, {0.78f, 0.86f, 0.95f, 1.53f}, {0.90f, 0.90f, 0.90f, 0.90f}, {1.69f, 1.99f, 2.74f, 3.48f}, {1.73f, 1.99f, 2.67f, 3.33f} } /* vigil */,
    { {0.81f, 0.89f, 0.98f, 1.08f}, {1.14f, 1.25f, 1.39f, 1.85f}, {3.74f, 4.12f, 4.55f, 5.01f}, {0.52f, 0.57f, 0.63f, 0.84f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.87f, 2.06f, 2.28f, 2.51f}, {0.90f, 0.90f, 0.90f, 0.90f}, {17.43f, 20.07f, 29.16f, 29.16f}, {4.35f, 5.81f, 8.33f, 10.92f} } /* dragonborn */ };
inline constexpr float kStands[kSides][kKinds][kGears] = {
    { {0.81f, 0.89f, 0.98f, 1.59f}, {1.83f, 2.01f, 2.22f, 3.24f}, {2.23f, 2.46f, 2.71f, 2.99f}, {0.61f, 0.67f, 0.74f, 1.08f}, {0.00f, 0.00f, 0.00f, 0.00f}, {0.83f, 0.91f, 1.03f, 1.63f}, {1.11f, 1.11f, 1.11f, 1.11f}, {2.11f, 2.64f, 3.54f, 4.37f}, {3.15f, 3.47f, 5.03f, 5.93f} } /* imperials */,
    { {1.21f, 1.33f, 1.90f, 2.09f}, {2.79f, 3.09f, 3.99f, 4.38f}, {2.00f, 2.21f, 2.49f, 2.75f}, {0.93f, 1.03f, 1.33f, 1.46f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.56f, 1.72f, 2.34f, 2.58f}, {1.11f, 1.11f, 1.11f, 1.11f}, {2.22f, 2.93f, 3.91f, 5.15f}, {3.47f, 3.86f, 4.05f, 4.52f} } /* argonians */,
    { {0.64f, 0.73f, 1.14f, 1.26f}, {1.56f, 1.74f, 2.82f, 3.09f}, {1.52f, 1.79f, 2.30f, 2.54f}, {0.52f, 0.58f, 0.94f, 1.03f}, {0.00f, 0.00f, 0.00f, 0.00f}, {0.81f, 0.91f, 1.45f, 1.60f}, {1.11f, 1.11f, 1.11f, 1.11f}, {2.44f, 2.76f, 3.77f, 4.06f}, {2.69f, 3.60f, 5.02f, 5.17f} } /* stormcloaks */,
    { {0.84f, 1.19f, 1.31f, 1.45f}, {1.86f, 2.16f, 2.37f, 3.21f}, {1.60f, 2.04f, 2.25f, 2.48f}, {0.62f, 0.72f, 0.79f, 1.07f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.34f, 1.48f, 1.63f, 1.80f}, {1.11f, 1.11f, 1.11f, 1.11f}, {7.18f, 9.26f, 12.24f, 14.88f}, {1.03f, 1.40f, 1.82f, 3.01f} } /* whiterun */,
    { {0.98f, 1.08f, 1.19f, 1.31f}, {2.25f, 2.49f, 3.06f, 3.36f}, {1.52f, 1.70f, 2.30f, 2.54f}, {0.75f, 0.83f, 1.02f, 1.12f}, {0.73f, 0.88f, 0.97f, 1.07f}, {0.94f, 1.04f, 1.14f, 1.26f}, {1.11f, 1.11f, 1.11f, 1.11f}, {6.04f, 7.18f, 9.77f, 10.21f}, {9.64f, 9.69f, 11.66f, 11.94f} } /* forsworn */,
    { {1.14f, 1.26f, 1.38f, 1.53f}, {2.70f, 2.97f, 3.27f, 3.60f}, {2.08f, 2.29f, 2.53f, 2.79f}, {0.90f, 0.99f, 1.09f, 1.20f}, {1.23f, 1.36f, 1.50f, 1.65f}, {1.06f, 1.18f, 1.30f, 1.43f}, {1.11f, 1.11f, 1.11f, 1.11f}, {2.85f, 3.92f, 4.80f, 6.46f}, {7.74f, 7.74f, 9.10f, 9.10f} } /* thalmor */,
    { {1.82f, 2.18f, 2.41f, 2.80f}, {3.57f, 3.96f, 4.35f, 4.86f}, {2.23f, 2.48f, 2.73f, 3.01f}, {1.19f, 1.32f, 1.45f, 1.62f}, {0.81f, 0.89f, 0.99f, 1.09f}, {2.37f, 2.61f, 2.88f, 3.17f}, {1.11f, 1.11f, 1.11f, 1.11f}, {3.96f, 4.97f, 6.36f, 7.18f}, {4.55f, 4.83f, 5.54f, 5.54f} } /* darkelves */,
    { {0.84f, 1.00f, 1.11f, 1.37f}, {1.44f, 1.68f, 1.86f, 2.85f}, {1.18f, 1.36f, 1.50f, 2.01f}, {0.48f, 0.56f, 0.62f, 0.95f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.07f, 1.18f, 1.30f, 1.54f}, {1.11f, 1.11f, 1.11f, 1.11f}, {2.14f, 2.65f, 3.06f, 4.13f}, {5.35f, 7.69f, 10.13f, 12.80f} } /* redguards */,
    { {0.95f, 1.16f, 1.84f, 2.05f}, {1.83f, 2.55f, 3.69f, 4.08f}, {2.80f, 3.08f, 3.81f, 4.20f}, {0.61f, 0.85f, 1.23f, 1.36f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.42f, 1.57f, 2.17f, 2.43f}, {1.11f, 1.11f, 1.11f, 1.11f}, {12.84f, 14.42f, 20.15f, 24.95f}, {11.53f, 13.69f, 18.59f, 21.64f} } /* orcs */,
    { {1.50f, 1.78f, 2.19f, 2.42f}, {2.67f, 3.51f, 3.87f, 4.26f}, {3.22f, 3.97f, 4.38f, 4.83f}, {0.89f, 1.17f, 1.29f, 1.42f}, {2.58f, 2.85f, 3.14f, 3.46f}, {2.28f, 2.52f, 2.78f, 3.06f}, {1.11f, 1.11f, 1.11f, 1.11f}, {20.25f, 24.23f, 27.84f, 38.12f}, {42.77f, 44.93f, 60.58f, 77.36f} } /* vampires */,
    { {0.72f, 0.79f, 0.87f, 0.96f}, {2.43f, 2.67f, 3.36f, 3.69f}, {1.64f, 1.81f, 2.00f, 2.20f}, {0.81f, 0.89f, 1.12f, 1.23f}, {0.00f, 0.00f, 0.00f, 0.00f}, {0.81f, 0.90f, 0.99f, 1.09f}, {1.11f, 1.11f, 1.11f, 1.11f}, {17.49f, 21.09f, 24.57f, 47.26f}, {1.04f, 1.21f, 1.92f, 2.16f} } /* dawnguard */,
    { {0.71f, 0.78f, 0.87f, 1.31f}, {1.38f, 1.50f, 1.65f, 2.70f}, {1.41f, 1.56f, 1.77f, 1.95f}, {0.46f, 0.50f, 0.55f, 0.90f}, {0.00f, 0.00f, 0.00f, 0.00f}, {0.78f, 0.86f, 0.95f, 1.53f}, {1.11f, 1.11f, 1.11f, 1.11f}, {1.69f, 1.99f, 2.74f, 3.48f}, {1.73f, 1.99f, 2.67f, 3.33f} } /* vigil */,
    { {1.44f, 1.58f, 1.74f, 1.92f}, {1.92f, 2.10f, 2.31f, 3.12f}, {2.39f, 2.64f, 2.91f, 3.21f}, {0.64f, 0.70f, 0.77f, 1.04f}, {0.00f, 0.00f, 0.00f, 0.00f}, {1.87f, 2.06f, 2.28f, 2.51f}, {1.11f, 1.11f, 1.11f, 1.11f}, {17.43f, 20.07f, 29.16f, 29.16f}, {4.35f, 5.81f, 8.33f, 10.92f} } /* dragonborn */ };
// Row fights column. Soldier beats bow and mage, greatsword beats soldier, bow beats greatsword and mage, mage beats greatsword.
inline constexpr float kCounter[kKinds][kKinds] = {
    { 1.00f, 1.18f, 0.69f, 1.45f, 1.45f, 1.00f, 1.15f, 1.00f, 1.00f },
    { 0.85f, 1.00f, 1.45f, 0.87f, 1.20f, 1.00f, 1.15f, 1.00f, 1.00f },
    { 1.45f, 0.69f, 1.00f, 0.69f, 0.69f, 1.00f, 1.15f, 1.00f, 1.00f },
    { 0.69f, 1.15f, 1.45f, 1.00f, 1.45f, 1.00f, 1.15f, 1.00f, 1.00f },
    { 0.69f, 0.83f, 1.45f, 0.69f, 1.00f, 1.00f, 1.15f, 1.00f, 1.00f },
    { 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.15f, 1.00f, 1.00f },
    { 0.30f, 0.30f, 0.30f, 0.30f, 0.30f, 0.30f, 0.30f, 0.30f, 0.30f },
    { 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.15f, 1.00f, 1.00f },
    { 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.15f, 1.00f, 1.00f } };
// Health a healer gives back in a second to each of the 4 most hurt men of the own side within 1000 units (15 m), himself not counted. Worth ten men.
inline constexpr float kHeals[kSides][kGears] = {
    { 6.7f, 6.7f, 6.7f, 9.2f } /* imperials */,
    { 8.2f, 8.2f, 11.4f, 11.4f } /* argonians */,
    { 12.1f, 13.2f, 17.5f, 17.5f } /* stormcloaks */,
    { 8.2f, 9.3f, 9.3f, 9.3f } /* whiterun */,
    { 17.7f, 19.7f, 19.7f, 19.7f } /* forsworn */,
    { 13.5f, 14.2f, 14.2f, 15.1f } /* thalmor */,
    { 10.2f, 11.3f, 12.5f, 13.5f } /* darkelves */,
    { 15.0f, 15.0f, 15.0f, 15.0f } /* redguards */,
    { 13.0f, 14.3f, 18.6f, 18.6f } /* orcs */,
    { 6.6f, 6.6f, 6.6f, 6.6f } /* vampires */,
    { 10.9f, 10.9f, 11.3f, 11.3f } /* dawnguard */,
    { 10.3f, 10.3f, 10.3f, 13.0f } /* vigil */,
    { 10.8f, 11.0f, 11.0f, 11.6f } /* dragonborn */ };
// An army with at least three of soldier, greatsword, bow and mage (kinds 0, 2, 3, 4), each at least one in ten men (healers and commanders not counted), hits so much harder and takes so much less.
// In seen fights: spell kMixedSpell on every man of such an army while it lasts, the plugin does the rest. kHomeSpell the same way for men who fight on their own land.
inline constexpr float kMixed = 0.07f;
inline constexpr std::uint32_t kMixedSpell = 0x2B41, kHomeSpell = 0x2B40; // TogetherBattles.esp
// ---- The two special units of every side ----
inline constexpr std::uint32_t kSpecialId[kSides] = { 0x1070, 0x10F0, 0x1170, 0x11F0, 0x1270, 0x12F0, 0x1370, 0x13F0, 0x1470, 0x14F0, 0x1570, 0x15F0, 0x1670 }; // first one, role 0; second + 4; role + role / 0x10; second gear step + 8; third and fourth + 0x800, + 0x1000
inline constexpr const char* kSpecialName[kSides][2] = {
    {"Penitus Oculatus Agent", "Standard-Bearer"},
    {"Shadowscale", "Venom Thrower"},
    {"Tongue", "Skald"},
    {"Companion", "Plains Rider"},
    {"Briarheart", "Hagraven"},
    {"Justiciar", "Storm Caller"},
    {"Morag Tong Assassin", "Ash Caller"},
    {"Alik'r Duelist", "Spirit Sword"},
    {"Gatebreaker", "Warchief's Guard"},
    {"Blood Knight", "Gargoyle"},
    {"Armored Troll", "Sun Crossbowman"},
    {"Exorcist", "Lightkeeper"},
    {"Lightning Bringer", "Oathshield"} };
inline constexpr const char* kSpecialText[kSides][2] = {
    {"Hunts the enemy commander and hits commanders 60% harder.", "Raises the banner: men near them take 12% less damage."},
    {"Strikes out of hiding: double damage against anyone still unhurt.", "Spits venom that eats away 8 health a second for 5 seconds."},
    {"Unrelenting Force: a shout that knocks down up to five men in front of them.", "Sings the war song: men near them hit 12% harder."},
    {"Breaks a line: every second blow of the Skyforge greatsword staggers.", "Quick archer of the plains: 30% faster on foot and arrows that hit 45% harder."},
    {"No armor, but far stronger than any other man: the briar heart heals them 5 health a second.", "Throws fire from behind the line and brings back one fallen Forsworn at a time."},
    {"Silences mages: every blow takes 50 magicka, and magic does half to them.", "Calls a storm atronach that fights for 45 seconds."},
    {"Goes for the throat: one blow in six does triple damage.", "Ash slows enemies near them by 35%, and an ancestor's ghost fights beside them."},
    {"Parries one blow in four and gives it back.", "A spirit blade that no armor stops."},
    {"Warhammer against gates (five times the damage) and shields (60% more).", "Rages below half health: 50% more damage dealt, 25% less taken."},
    {"Heavy blade: every blow drains 12 health, and they cross the field as a swarm of bats.", "A beast of stone: half damage from blades and arrows."},
    {"A tamed troll in plate: enormous strength, and its wounds close by themselves.", "Bolts of sunlight: 25 more damage to the undead, and raised men burn to ash."},
    {"Drops raised soldiers and summoned creatures on the spot, one every 3 seconds.", "Holy light: undead near them lose 5 health a second."},
    {"Every blow sends lightning into up to three men nearby.", "Sworn to the commander, who takes 40% less damage while they stand near."} };
// How many of a hundred men of an army may be of each kind
inline constexpr int kMost[kSides][kKinds] = {
    {100, 30, 100, 100, 0, 100, 5, 10, 5} /* imperials */,
    {100, 30, 100, 100, 0, 100, 5, 10, 10} /* argonians */,
    {100, 30, 100, 100, 0, 100, 5, 5, 5} /* stormcloaks */,
    {100, 30, 100, 100, 0, 100, 5, 10, 10} /* whiterun */,
    {100, 30, 100, 100, 10, 100, 5, 8, 5} /* forsworn */,
    {100, 30, 100, 100, 100, 100, 5, 10, 5} /* thalmor */,
    {100, 30, 100, 100, 10, 100, 5, 10, 5} /* darkelves */,
    {100, 30, 100, 100, 0, 100, 5, 10, 10} /* redguards */,
    {100, 30, 100, 100, 0, 100, 5, 10, 8} /* orcs */,
    {100, 30, 100, 100, 100, 100, 5, 8, 4} /* vampires */,
    {100, 30, 100, 100, 0, 100, 5, 4, 10} /* dawnguard */,
    {100, 30, 100, 100, 0, 100, 5, 5, 5} /* vigil */,
    {100, 30, 100, 100, 0, 100, 5, 8, 5} /* dragonborn */ };
inline constexpr float kGateDamage[kSides][2] = { {1.f, 1.f}, {1.f, 1.f}, {1.f, 1.f}, {1.f, 1.f}, {1.f, 1.f}, {1.f, 1.f}, {1.f, 1.f}, {1.f, 1.f}, {5.f, 1.f}, {1.f, 1.f}, {1.f, 1.f}, {1.f, 1.f}, {1.f, 1.f} };
// What a special does with the dead or with creatures (WarConjure.h); the vampires' mages raise too
inline constexpr WarConjure::Power PowerOf(int aSide, int aKind)
{
    using P = WarConjure::Power;
    if (aSide == 9 && aKind == 4) return P::kRaisesAnybody;
    if (aSide == 4 && aKind == 8) return P::kRaisesOwnSide;
    if (aSide == 5 && aKind == 8) return P::kCallsAtronach;
    if (aSide == 6 && aKind == 8) return P::kCallsGhost;
    if (aSide == 11 && aKind == 7) return P::kBanishes;
    return P::kNone;
}
inline constexpr std::uint32_t kSummoned[2] = { 0x2C00, 0x2C01 }; // storm atronach, ancestor's ghost
inline constexpr std::uint32_t kRaisedSpell = 0x2B54, kGhostSpell = 0x2B55;
// Auras, to go over in UpdateCaptains like the captains' spells. Who: 0 men of the own army, 1 enemies, 2 the own commander.
// Hurts: health a second taken from the undead and the raised among them (no spell then).
struct Aura { int Side, Kind; float Radius; int Who; std::uint32_t Spell; float Hurts; };
inline constexpr Aura kAuras[] = {
    {0, 8, 800.f, 0, 0x2B50, 0.f}, {2, 8, 800.f, 0, 0x2B51, 0.f}, {6, 8, 600.f, 1, 0x2B52, 0.f},
    {12, 8, 800.f, 2, 0x2B53, 0.f}, {11, 8, 600.f, 1, 0, 5.f} };
// Vampire magic of the fighters: swordsmen and the Blood Knight cross the last stretch as bats (kBatSpell for kBatSeconds when the enemy is
// kBatFrom to kBatTo away, once in kBatEvery), greatsword men are mist while under kMistUnder of their health.
inline constexpr std::uint32_t kBatSpell = 0x2B56, kMistSpell = 0x2B57;
inline constexpr float kBatFrom = 300.f, kBatTo = 1200.f, kBatSeconds = 1.5f, kBatEvery = 12.f, kMistUnder = .3f;
// The Penitus Oculatus Agent (imperials, kind 7) goes for an enemy commander he has within so many units
inline constexpr float kHuntsCommander = 2000.f;

inline constexpr int kHealsAtOnce = 4, kHealsWithin = 1000, kMenPerHealer = 20;
inline constexpr float kHealerWorth = 10.f; // men he makes up for in an unseen fight, at most one for every kMenPerHealer
// How many of a hundred men may be mages
inline constexpr int kMostMages[kSides] = { 0, 0, 0, 0, 10, 100, 10, 0, 0, 100, 0, 0, 0 };
// The healer of a side in the plugin, role 0. Other roles: + role / 0x10. Second gear step: + 8. Third and fourth: + 0x800, + 0x1000.
inline constexpr std::uint32_t kHealerId[kSides] = { 0x1060, 0x10E0, 0x1160, 0x11E0, 0x1260, 0x12E0, 0x1360, 0x13E0, 0x1460, 0x14E0, 0x1560, 0x15E0, 0x1660 };
// ---- Powers. Elites, commanders and leaders of a side cast its power, the two special units their own surge. The server decides the cast. ----
// The good moment: a melee man has an enemy within 2.6 m (archers and mages: within 23 m). Charge: enemy 3 to 13 m away. Night's Embrace: within 10 m.
// Stendarr's Mercy: below half health himself, or a commander with three men below half. An elite's works on himself, a commander's also on own men within
// kShareCommander units, a leader's within kShareLeader. Wait kPowerWait seconds between two casts. In the plugin: add spell for Seconds, then take it away.
struct Ability { const char* Name; const char* Text; std::uint32_t Spell; float Seconds; };
inline constexpr float kPowerWait = 60.f, kShareCommander = 700.f, kShareLeader = 1400.f;
inline constexpr Ability kPower[kSides] = {
    {"Shield Wall", "Arrows bounce off their shields and blades bite less.", 0x2C50, 10.f},
    {"Histskin", "Their wounds close fast.", 0x2C51, 10.f},
    {"Sovngarde Waits", "They can't die until it ends, and hit harder.", 0x2C52, 6.f},
    {"Charge", "They rush in and their blows knock men back.", 0x2C53, 6.f},
    {"Reach Frenzy", "They swing far faster.", 0x2C54, 10.f},
    {"Dominion Ward", "A ward that takes most of spells and arrows.", 0x2C55, 10.f},
    {"Ancestor's Wrath", "A cloak of fire burns enemies near them.", 0x2C56, 10.f},
    {"Adrenaline Rush", "Power attacks cost nothing and they hit harder.", 0x2C57, 10.f},
    {"Berserker Rage", "More damage, less taken.", 0x2C58, 10.f},
    {"Night's Embrace", "They go unseen and strike hard from the dark.", 0x2C59, 4.f},
    {"Burning Steel", "Their blades burn, and vampires burn worst.", 0x2C5A, 10.f},
    {"Stendarr's Mercy", "Part of their health comes back at once.", 0x2C5B, 1.f},
    {"Dragonhide", "Golden skin that shrugs off much of every blow.", 0x2C5C, 10.f} };
inline constexpr std::uint32_t kPowerSound[kSides] = { 0xF5FFD, 0xFF86A, 0xF5FFE, 0xFF86A, 0xFF86A, 0xFF86A, 0xFF86A, 0xFF86A, 0x1040DD, 0xFF86A, 0xFF86A, 0xFF86A, 0xFF86A }; // Skyrim.esm sound descriptors, played once when it's cast
inline constexpr std::uint32_t kSurgeSpell = 0x2C5D; // the special units, on themselves only: a quarter more damage, 15% less taken, shouts and summons twice as often
inline constexpr float kSurgeSeconds = 10.f;
// Two things the plugin can't do by itself:
inline constexpr int kNoDeathSide = 2;  // while this side's power is on a man stays at 1 health or more
inline constexpr float kWrathHurts = 3.f, kWrathRadius = 220.f; // health a second taken from enemies close to a man under Ancestor's Wrath (each only once)
inline constexpr int kWrathSide = 6;
// ---- Thieves (bought one by one like spies) ----
inline constexpr std::uint32_t kThiefId = 0x2C80; // + side
inline constexpr int kThiefGold = 300;

inline constexpr const char* kTrait[kSides] = {
    "Legion discipline: 8% less damage taken near their commander, but 8% less health.",
    "Hist blood: wounds close by themselves, no poison or disease. Frost hurts them 25% more.",
    "Fury of the north: 8% more damage dealt and taken, half damage from frost, 10% stronger in Skyrim's holds of their own.",
    "Shield of the hold: 15% less damage taken while defending their own land.",
    "Wild and unarmored: 20% more damage dealt and taken, 10% faster, 10% stronger in the Reach.",
    "Altmer magic: 10% more damage, 20% stronger spells, 25% less damage from magic. Expensive.",
    "Ash and fire: half damage from fire, but frost hurts them 25% more. Expensive.",
    "Desert warriors: 10% faster, power attacks cost 30% less stamina, poison does half.",
    "Orc strength: 25% more health, but they march 8% slower.",
    "Creatures of the night: 15% stronger at night, 15% weaker by day. They drain health, their mages raise the fallen, their fighters turn to bats and mist.",
    "Vampire hunters: 20% more damage against the undead.",
    "Vigilants: 20% more damage against undead and daedra, half as much disease.",
    "Covenant: 10% stronger while their commander lives and is near, 10% weaker without them." };

// Elites (kind 5) and the specials count for the hundred, not as kinds of their own; healers (kind 6) don't count
inline constexpr bool IsMixed(const float (&aMix)[kKinds])
{
    float all = 0.f; int kinds = 0;
    for (int i = 0; i < kKinds; ++i) if (i != 6) all += aMix[i];
    for (int i = 0; i < 5; ++i) if (i != 1) kinds += all > 0.f && (aMix[i] + (i == 3 ? aMix[1] : 0.f)) * 10.f >= all;
    return kinds >= 3;
}
inline constexpr bool CanTrain(int aSide, int aKind) { return aSide >= 0 && aSide < kSides && aKind >= 0 && aKind < kKinds && kGold[aSide][aKind][0] > 0; }
// Up to 63 this made swordsmen shield-bearers. Nobody has any left since 56, and the second kind rides now
template <class T> constexpr void Merge(std::array<T, kKinds>&) {}
inline constexpr std::int32_t Gold(int aSide, int aKind, int aGear) { return CanTrain(aSide, aKind) ? kGold[aSide][aKind][std::clamp(aGear, 0, kGears - 1)] : 0; }
// Strength of a mix (men per kind) against another mix, per man: the counters count as often as the two kinds meet
inline float Against(int aSide, int aGear, const float (&aMix)[kKinds], const float (&aFoe)[kKinds], bool aAttacks)
{
    const int gear = std::clamp(aGear, 0, kGears - 1);
    float all = 0.f, foes = 0.f, sum = 0.f;
    for (int i = 0; i < kKinds; ++i) if (i != 6) { all += aMix[i]; foes += aFoe[i]; }
    for (int i = 0; i < kKinds; ++i)
    {
        if (i == 6) continue;
        float edge = foes > 0.f ? 0.f : 1.f;
        for (int k = 0; foes > 0.f && k < kKinds; ++k) if (k != 6) edge += kCounter[i][k] * aFoe[k] / foes;
        sum += aMix[i] * edge * (aAttacks ? kHits : kStands)[aSide][i][gear];
    }
    if (all <= 0.f) return 0.f;
    const float healers = std::min(aMix[6], std::max(1.f, all / kMenPerHealer)), more = 1.f + healers * kHealerWorth / all;
    return sum / all * more * more * (IsMixed(aMix) ? 1.f + kMixed : 1.f);
}
}
