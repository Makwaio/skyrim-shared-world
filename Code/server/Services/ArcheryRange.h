#pragma once

#include <Structs/BattleGround.h>

#include <cstdint>
#include <cstdlib>

/**
 * @brief The archery range beside the main gate of a city or a town (TogetherRanges.esp): where its archers stand and which way they shoot.
 * Made by range65.py, new places only through ranges65.json.
 */
struct ArcheryRange
{
    size_t Hold{}; // the place
    BattleGround::Point At;
    int16_t Turn{}; // degrees, toward the targets
};

inline constexpr ArcheryRange kArcheryRanges[] = {
    {0, {18599, -6419, -3827}, 180}, // Whiterun
    {1, {133815, 23072, -13009}, 240}, // Windhelm
    {2, {-68884, 103472, -8970}, 300}, // Solitude
    {3, {-169120, 5959, -4087}, 0}, // Markarth
    {4, {176010, -91809, 11212}, 240}, // Riften
    {5, {-36546, -90720, -2926}, 210}, // Falkreath
    {6, {-39352, 72973, -13591}, 90}, // Morthal
    {7, {24570, 99570, -12992}, 210}, // Dawnstar
    {8, {103738, 97372, -6844}, 270}, // Winterhold
    {20, {23040, -48576, 108}, 330}, // Riverwood
    {21, {-80121, 5002, -4752}, 210}, // Rorikstead
    {22, {134904, 6705, -11238}, 180}, // Kynesgrove
    {23, {119867, -32670, -9572}, 0}, // Darkwater Crossing
    {24, {-98401, 76175, -12584}, 150}, // Dragon Bridge
    {25, {-125886, 37567, -7768}, 90}, // Karthwasten
    {26, {79701, -69760, 10882}, 240}, // Ivarstead
    {27, {164065, -66004, 8094}, 210}, // Shor's Stone
    {28, {-9920, 64554, -11578}, 0}, // Stonehills
    {57, {133354, 74837, -8909}, 210}, // Amol
    {58, {-21077, 6400, -7498}, 90}, // Blackmoor
    {59, {-64466, 46058, -12205}, 120}, // Dunstad Grove
    {60, {80041, -42575, 5984}, 120}, // Nimalten
    {61, {-47045, -56305, 1285}, 180}, // North Keep
    {62, {-98410, -20330, -5898}, 330}, // Granite Hall
    {63, {114432, -2752, -13248}, 270}, // Pargran
    {64, {163388, -22311, -6874}, 240}, // Vernim Wood
    {67, {-73430, 8107, -4658}, 0}, // Lampstair
    {69, {-89941, 7893, -2621}, 300}, // Harkfall
    {70, {694, 115280, -13884}, 90}, // Keelhome
    {71, {116624, -18142, -10145}, 345}, // Steamholt
    {72, {147904, 60949, -10040}, 210}, // Askwell
    {73, {36638, 21158, -7151}, 270}, // Emberward
    {76, {-56853, 87755, -13766}, 0}, // Reedhaven
    {78, {-76529, 126448, -13083}, 60}, // Saltrime
    {79, {-167194, 103786, -13705}, 90}, // Ropehold
    {80, {142431, -78146, 10828}, 210}, // Birchwater
    {81, {-61056, -75861, -602}, 150}, // Rainbough
    {82, {14346, 45529, -545}, 90}, // Lambsrest
    {114, {-14293, 39648, -6679}, 330}, // Bromjunaar
    {115, {106709, 86101, -5488}, 270}, // Valdnhold
    {116, {-6149, -52511, 1471}, 270}, // Stonecrest
    {117, {-49301, -32576, -3954}, 30}, // Granite Hill
};

// nullptr for a place that has none
[[nodiscard]] inline const ArcheryRange* ArcheryRangeAt(size_t aPlace) noexcept
{
    for (const ArcheryRange& range : kArcheryRanges)
    {
        if (range.Hold == aPlace)
            return &range;
    }
    return nullptr;
}
