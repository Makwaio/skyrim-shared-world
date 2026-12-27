#include "BattleGround.h"

#include <iterator>

// Made by makeground.py (docs/CityBattles.md) from the land and the walkways in the game's own files. Not by hand.
namespace
{
// Out in the open on every side the city can be reached from, all with a way to its gate
constexpr BattleGround::Point kWhiterunFields[] = {
    {10341, -10842, -4648}, {30703, -16999, -4407}, {14583, 4540, -4384}, {18816, -19712, -4275},
    {23418, -12501, -4354}, {9685, -2219, -4969}, {17954, -1995, -3389}, {16769, -13236, -4748},
    {25180, -19990, -3778}, {29077, -10987, -4137}, {13760, -6336, -4791}, {12459, -15275, -4793},
    {13718, 128, -4328}, {22283, -16688, -4355}, {26539, -15445, -4648}, {18382, 2262, -4343},
    {9721, -6410, -4586}, {16009, -17036, -4582}, {14165, -10261, -4667}, {20049, -13115, -4472},
};
// The hill makes them long: from the west and the north they go around it. Nobody gets through a piece that isn't loaded
constexpr BattleGround::Box kWhiterunFieldWays[] = {
    {2, -3, 5, -2}, {3, -5, 7, -2}, {2, -3, 5, 1}, {3, -5, 5, -2}, {3, -4, 5, -2}, {2, -3, 5, -1}, {2, -3, 5, -1}, {3, -4, 5, -2}, {3, -5, 6, -2}, {3, -4, 7, -2},
    {3, -3, 5, -2}, {3, -4, 5, -2}, {2, -3, 5, 0}, {3, -5, 5, -2}, {3, -4, 6, -2}, {2, -3, 5, 0}, {2, -3, 5, -2}, {3, -5, 5, -2}, {3, -3, 5, -2}, {3, -4, 5, -2},
};
static_assert(std::size(kWhiterunFieldWays) == std::size(kWhiterunFields));
// Where nobody else can come from while the city has walls around it that no army fits through
constexpr BattleGround::Point kWhiterunWalls[] = {
    {19730, -8815, -3552}, {21603, -9906, -3645}, {24490, -10594, -3385}, {26676, -8982, -3239},
    {20118, -5171, -2756}, {19662, -3968, -2899}, {21117, -1638, -2606}, {27124, -6869, -3222},
};
constexpr BattleGround::Point kWhiterunYard[] = {
    {18641, -6283, -3847}, {18886, -6891, -3677}, {18395, -5956, -3901}, {18900, -6504, -3749},
};
constexpr BattleGround::Point kWhiterunPosts[] = {
    {20109, -7355, -3629}, {20294, -7554, -3644}, {20645, -7295, -3637}, {20683, -7684, -3628},
    {21328, -7447, -3591}, {22252, -7431, -3532}, {23784, -7514, -3352}, {24012, -7887, -3413},
    {25333, -7931, -3398}, {25294, -6760, -3384}, {24774, -6194, -3191}, {24780, -4854, -2994},
    {24191, -4531, -3006}, {21081, -5537, -3111}, {21084, -6306, -3486}, {23368, -3897, -3000},
    {25272, -3992, -3001}, {26219, -4273, -2877}, {24667, -2474, -2863}, {25188, -954, -2262},
};
// From the gate up to the last stairs before Dragonsreach
constexpr BattleGround::Point kWhiterunGoals[] = {
    {20596, -7392, -3637}, {23919, -7528, -3386}, {22600, -8906, -3580}, {25434, -9428, -3360},
    {24027, -4350, -3007}, {21852, -3599, -2888}, {26586, -4020, -2812}, {24784, -1054, -2407},
};
// Who lives in the town and has no sword, and the way out of their house. Dragonsreach is where they run to
constexpr BattleGround::Person kWhiterunPeople[] = {
    {0x1A66A, {21894, -3859, -2908}, false}, // Amren
    {0x1A66B, {21894, -3859, -2908}, true}, // Braith
    {0x1A66C, {21894, -3859, -2908}, false}, // Saffir
    {0x1A66D, {24918, -8404, -3360}, false}, // Arcadia
    {0x1A66E, {25650, -7675, -3248}, false}, // Hulda
    {0x1A671, {25650, -7675, -3248}, false}, // Mikael
    {0x1A672, {24318, -8145, -3387}, false}, // Belethor
    {0x1A675, {20847, -4496, -2982}, false}, // Carlotta Valentia
    {0x1A676, {20847, -4496, -2982}, true}, // Mila Valentia
    {0x1A67C, {20800, -8053, -3592}, false}, // Adrianne Avenicci
    {0x1A680, {21674, -6768, -3347}, false}, // Anoriath
    {0x1A681, {21674, -6768, -3347}, false}, // Elrindir
    {0x1A682, {25573, -4792, -3002}, false}, // Heimskr
    {0x1A683, {22849, -4824, -2967}, false}, // Eorlund Gray-Mane
    {0x1A684, {22849, -4824, -2967}, false}, // Fralia Gray-Mane
    {0x1A685, {22849, -4824, -2967}, false}, // Olfina Gray-Mane
    {0x1A687, {21581, -3059, -2718}, false}, // Olfrid Battle-Born
    {0x1A688, {21581, -3059, -2718}, false}, // Bergritte Battle-Born
    {0x1A689, {21581, -3059, -2718}, false}, // Idolaf Battle-Born
    {0x1A68A, {21581, -3059, -2718}, false}, // Jon Battle-Born
    {0x1A68B, {21581, -3059, -2718}, false}, // Alfhild Battle-Born
    {0x1A68C, {21581, -3059, -2718}, true}, // Lars Battle-Born
    {0x1A699, {22190, -9275, -3608}, false}, // Olava the Feeble
    {0x1A69A, {24757, -9736, -3368}, false}, // Ysolda
    {0x1A69F, {23218, -3420, -2962}, false}, // Danica Pure-Spring
    {0x1A6A1, {27431, -4008, -2565}, false}, // Vignar Gray-Mane
    {0x1A6A3, {27431, -4008, -2565}, false}, // Brill
    {0x1A6A4, {21674, -6768, -3347}, false}, // Nazeem
    {0x1A6A5, {21674, -6768, -3347}, false}, // Ahlam
    {0x2C90F, {25650, -7675, -3248}, false}, // Brenuin
    {0x2C927, {23534, -7051, -3191}, false}, // Severio Pelagia
    {0x813BA, {25650, -7675, -3248}, false}, // Sinmir
    {0xCDD73, {24318, -8145, -3387}, false}, // Sigurd
    {0xD15B0, {20800, -8053, -3592}, false}, // Ulfberth War-Bear
    {0xD3E7A, {23218, -3420, -2962}, false}, // Acolyte Jenssen
    {0xD74FB, {23218, -3420, -2962}, false}, // Sickly Farmer
    {0xD7505, {25650, -7675, -3248}, false}, // Saadia
};

// Windhelm: the road and the hills on the other side of its bridge
constexpr BattleGround::Point kWindhelmFields[] = {
    {133931, 22485, -13039}, {144021, 27307, -12275}, {127093, 26555, -13593}, {137836, 27298, -12862},
    {141212, 22315, -10995}, {136107, 18368, -12091}, {132025, 18553, -13595}, {133419, 26560, -13879},
    {137631, 23422, -12316}, {129899, 21504, -13827}, {130311, 25330, -13317}, {141342, 25340, -12848},
    {135364, 24979, -12762}, {137174, 20801, -11719}, {135309, 27366, -12565}, {132203, 23936, -13837},
    {140331, 27456, -13174}, {132331, 20864, -13613}, {139023, 25196, -12734}, {129173, 27040, -13880},
};
// Other ways in than the gate: the docks and the ends of the streets
constexpr BattleGround::Point kWindhelmWalls[] = {
    {138090, 37594, -12648}, {139899, 39490, -13089}, {130721, 41683, -11890},
};
// The bridge
constexpr BattleGround::Point kWindhelmYard[] = {
    {135015, 33697, -12565}, {135000, 32670, -12563}, {134832, 31478, -12563}, {135348, 30612, -12565},
    {135237, 29597, -12804}, {134992, 28351, -12564},
};
constexpr BattleGround::Point kWindhelmPosts[] = {
    {134640, 39203, -12070}, {140460, 38678, -12962}, {129337, 40885, -11911}, {130492, 35714, -12271},
    {137238, 35016, -12302}, {135060, 42664, -11865}, {133866, 35596, -12439}, {137608, 39756, -12874},
    {131101, 38638, -12290}, {132600, 41195, -11905}, {136729, 37520, -12129}, {133098, 37811, -12605},
    {138647, 38183, -12665}, {130695, 42151, -11907}, {136072, 40362, -11921}, {135554, 36128, -12367},
    {131017, 40362, -12172}, {134281, 40887, -11926}, {132178, 35752, -12271}, {139209, 39665, -13305},
    {129924, 37664, -12323}, {131713, 37202, -12274}, {134342, 37009, -12168}, {136045, 38815, -12341},
    {134969, 34883, -12433}, {137184, 36370, -12422},
};
// From the gate up to the Palace of the Kings
constexpr BattleGround::Point kWindhelmGoals[] = {
    {135102, 35452, -12458}, {134912, 38912, -12118}, {131571, 35742, -12263}, {136796, 35622, -12281},
    {134753, 40588, -11939}, {136720, 38046, -12092}, {131338, 38348, -12607}, {134874, 42331, -11865},
};

// Balgruuf, and Vignar after the Stormcloaks won the war there
constexpr uint32_t kWhiterunJarls[] = {0x1A677, 0x1A6A1};
constexpr uint32_t kWhiterunGarrisons[] = {0x37049, 0x7877E, 0x3704A, 0x7877F};
constexpr uint32_t kWhiterunGuards[] = {
    0x590E0, 0x590E1, 0x590DF, 0x10E2C2, 0x10E2C1, 0x1000F7, 0x1000EE, 0x1000ED, 0xD0FF9, 0xD0FF8, 0xD0FF7, 0xD0FF6, 0xD0FF5, 0xD0FF4, 0x37081, 0x37080,
    0x3707C, 0x3707B, 0x37070, 0x3706E, 0x3706A, 0x37058, 0x37057, 0x37056, 0x3704E, 0x3704B, 0xDC9E5, 0xDC9E4, 0x78783, 0x78782, 0x78781, 0x78780,
};

constexpr BattleGround kGrounds[] = {
    {"Whiterun", 0x1A26F, {23500, -6000, -3200}, 16000.f, 0x1A6F4, kWhiterunFields, kWhiterunWalls, kWhiterunYard, kWhiterunPosts, kWhiterunGoals, {27062, 534, -1753}, {0x165A3, {-281, -285, -318}}, kWhiterunPeople, "Dragonsreach", kWhiterunJarls, {0x133C6, {-360, 159, 0}}, "the Sleeping Giant Inn in Riverwood", kWhiterunGarrisons, kWhiterunGuards, kWhiterunFieldWays},
    {"Windhelm", 0x1691D, {134900, 33000, -12500}, 15000.f, 0x16963, kWindhelmFields, kWindhelmWalls, kWindhelmYard, kWindhelmPosts, kWindhelmGoals, {134822, 42625, -11867}, {}, {}, "the Palace of the Kings"},
};
} // namespace

std::span<const BattleGround> BattleGround::All() noexcept
{
    return kGrounds;
}
