#include "BattleGround.h"

#include <Structs/BattleRoad.h>
#include <Structs/BattleMuster.h>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <vector>

// Made by makeground.py and makecities.py (docs/CityBattles.md) from the land and the walkways in the game's own files. Not by hand.
namespace
{
// Out in the open on every side the city can be reached from, all with a way to its gate
constexpr BattleGround::Point kWhiterunFields[] = {
    {10341, -10842, -4648}, {30703, -16999, -4407}, {18816, -19712, -4275}, {23418, -12501, -4354}, {9752, -2408, -5013}, {17954, -1995, -3389},
    {16769, -13236, -4748}, {25180, -19990, -3778}, {29077, -10987, -4137}, {13760, -6336, -4791}, {12459, -15275, -4793}, {22283, -16688, -4355},
    {26539, -15445, -4648}, {9721, -6410, -4586}, {16009, -17036, -4582}, {14165, -10261, -4667}, {20049, -13115, -4472},
};
// The hill makes them long: from the west and the north they go around it. Nobody gets through a piece that isn't loaded
constexpr BattleGround::Box kWhiterunFieldWays[] = {
    {2, -3, 5, -2}, {3, -5, 7, -2}, {3, -5, 5, -2}, {3, -4, 5, -2}, {2, -3, 5, -1}, {2, -3, 5, -1}, {3, -4, 5, -2}, {3, -5, 6, -2}, {3, -4, 7, -2}, {3, -3, 5, -2},
    {3, -4, 5, -2}, {3, -5, 5, -2}, {3, -4, 6, -2}, {2, -3, 5, -2}, {3, -5, 5, -2}, {3, -3, 5, -2}, {3, -4, 5, -2},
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
// From the gate up to the doors of Dragonsreach: whoever holds those has the city
constexpr BattleGround::Point kWhiterunGoals[] = {
    {20596, -7392, -3637}, {23919, -7528, -3386}, {22600, -8906, -3580}, {25434, -9428, -3360},
    {24027, -4350, -3007}, {21852, -3599, -2888}, {26586, -4020, -2812}, {27062, 534, -1753},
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
    {133931, 22485, -13039}, {144021, 27307, -12275}, {127093, 26555, -13593}, {137836, 27298, -12862}, {141212, 22315, -10995}, {136107, 18368, -12091},
    {132025, 18553, -13595}, {133419, 26560, -13879}, {137631, 23422, -12316}, {130311, 25330, -13317}, {141342, 25340, -12848}, {135364, 24979, -12762},
    {137174, 20801, -11719}, {135309, 27366, -12565}, {140331, 27456, -13174}, {132331, 20864, -13613}, {139023, 25196, -12734}, {129173, 27040, -13880},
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

constexpr BattleGround::Box kWindhelmFieldWays[] = {
    {32, 5, 33, 8}, {32, 6, 35, 8}, {31, 6, 33, 8}, {32, 6, 33, 8}, {32, 5, 34, 8}, {32, 4, 33, 8},
    {32, 4, 33, 8}, {32, 6, 33, 8}, {32, 5, 33, 8}, {31, 6, 33, 8}, {32, 6, 34, 8}, {32, 6, 33, 8},
    {32, 5, 33, 8}, {32, 6, 33, 8}, {32, 6, 34, 8}, {32, 5, 33, 8}, {32, 6, 33, 8}, {31, 6, 33, 8},
};
static_assert(std::size(kWindhelmFieldWays) == std::size(kWindhelmFields));
constexpr BattleGround::Person kWindhelmPeople[] = {
    {0x1B12B, {130672, 39497, -12174}, false}, // Torbjorn Shatter-Shield
    {0x1B12A, {130672, 39497, -12174}, false}, // Nilsine Shatter-Shield
    {0x1B12C, {130672, 39497, -12174}, false}, // Tova Shatter-Shield
    {0x1B11C, {136642, 35284, -12290}, false}, // Niranye
    {0x1B129, {140269, 39779, -13092}, false}, // Malthyr Elenil
    {0x1B128, {140269, 39779, -13092}, false}, // Ambarys Rendar
    {0x1B138, {135104, 36652, -12260}, false}, // Angrenor Once-Honored
    {0x3EFED, {135104, 36652, -12260}, false}, // Rolff Stone-Fist
    {0x1B11A, {135104, 36652, -12260}, false}, // Nils
    {0x1B118, {135104, 36652, -12260}, false}, // Elda Early-Dawn
    {0x1B122, {135104, 36652, -12260}, false}, // Silda the Unseen
    {0x47CB2, {135104, 36652, -12260}, false}, // Luaffyn
    {0xB998C, {135104, 36652, -12260}, false}, // Stenvar
    {0x1B11B, {135104, 36652, -12260}, false}, // Susanna the Wicked
    {0x1B119, {135104, 36652, -12260}, false}, // Adonato Leotelli
    {0x1B136, {132080, 36253, -12196}, false}, // Hermir Strong-Heart
    {0x1B135, {132080, 36253, -12196}, false}, // Oengul War-Anvil
    {0x1B127, {138671, 39982, -13050}, false}, // Belyn Hlaalu
    {0x1B124, {139367, 39339, -13315}, false}, // Aval Atheron
    {0x1B126, {139367, 39339, -13315}, false}, // Suvaris Atheron
    {0x1B125, {139367, 39339, -13315}, false}, // Faryl Atheron
    {0x1B117, {136616, 36221, -12212}, false}, // Brunwulf Free-Winter
    {0x1B123, {140460, 38677, -12962}, false}, // Revyn Sadri
    {0x1B116, {130992, 36628, -12269}, false}, // Quintus Navale
    {0x1B115, {130992, 36628, -12269}, false}, // Nurelion
    {0x1B13C, {131636, 39575, -12098}, false}, // Viola Giordano
    {0x1B121, {136467, 38089, -12071}, true}, // Aventus Aretino
    {0x1B120, {133974, 38770, -12205}, false}, // Lortheim
    {0x1B11F, {133974, 38770, -12205}, false}, // Jora
    {0x1B12F, {131617, 41271, -11863}, false}, // Idesa Sadri
    {0x1B12D, {131617, 41271, -11863}, true}, // Grimvar Cruel-Sea
    {0x1B130, {131617, 41271, -11863}, false}, // Torsten Cruel-Sea
    {0x1B12E, {131617, 41271, -11863}, false}, // Hillevi Cruel-Sea
    {0x1B11D, {137644, 35764, -12283}, false}, // Calixto Corrium
};
constexpr uint32_t kWindhelmJarls[] = {0x1B131, 0x1B117};
constexpr uint32_t kWindhelmGarrisons[] = {0x45C10, 0x77E14, 0x77E0C, 0};
constexpr uint32_t kWindhelmGuards[] = {
    0x9A9, 0x9AA, 0x9AB, 0x9AC, 0x3EE7F, 0x3EEA1, 0x45C11, 0x45C12, 0x45C13, 0x45C17, 0x45C18, 0x45C20, 0x45C21, 0x45C24, 0x45C25, 0x45C29, 0x45C2B, 0x45C2E, 0x45C2F,
    0xA24DD, 0xA3906, 0xD3C11, 0xD3C12, 0xD3C13, 0xFCEA5, 0xFCEA6, 0xFCEA7,
};

// Solitude
constexpr BattleGround::Point kSolitudeFields[] = {
    {-70970, 102525, -9692}, {-70736, 101084, -9953},
};
constexpr BattleGround::Box kSolitudeFieldWays[] = {
    {-18, 24, -16, 25}, {-18, 24, -16, 25},
};
static_assert(std::size(kSolitudeFieldWays) == std::size(kSolitudeFields));
constexpr BattleGround::Point kSolitudeWalls[] = {
    {-56702, 103455, -8805}, {-57742, 110552, -7134}, {-61005, 104421, -8336}, {-57564, 107090, -8558}, {-60691, 111193, -7131}, {-64327, 107150, -7434},
};
constexpr BattleGround::Point kSolitudeYard[] = {
    {-66199, 104253, -8453}, {-66553, 103932, -8522}, {-67190, 103613, -8672}, {-68189, 103779, -8849}, {-69132, 102872, -9102}, {-70123, 102891, -9164},
};
constexpr BattleGround::Point kSolitudePosts[] = {
    {-65107, 104377, -8410}, {-57742, 110552, -7134}, {-56882, 103398, -8778}, {-62756, 108873, -7128}, {-60646, 105368, -8376}, {-56554, 107323, -8567},
    {-59337, 107928, -7134}, {-60691, 111193, -7131}, {-64699, 106860, -7442}, {-58267, 105657, -8493}, {-62667, 106550, -8397}, {-60824, 109110, -7936},
    {-61362, 107503, -7192}, {-59091, 109666, -7936}, {-56552, 105528, -8683}, {-57966, 108231, -8276}, {-63694, 105237, -8412}, {-62063, 104547, -8341},
    {-59495, 106538, -8157}, {-58983, 111453, -7132}, {-65773, 105473, -7576}, {-63408, 107549, -7256}, {-59125, 104467, -8423}, {-61842, 109957, -7128},
};
constexpr BattleGround::Point kSolitudeGoals[] = {
    {-65107, 104377, -8410}, {-63409, 106410, -8390}, {-56545, 104343, -8703}, {-57185, 107387, -8598}, {-60661, 110447, -7272}, {-58042, 110469, -7134},
    {-60339, 108064, -7933}, {-61891, 108002, -7936},
};
constexpr BattleGround::Person kSolitudePeople[] = {
    {0x198B2, {-62511, 107565, -7936}, false}, // Jawanan
    {0x198B1, {-62511, 107565, -7936}, false}, // Fihada
    {0x198B4, {-56145, 104964, -8527}, false}, // Octieve San
    {0x198B3, {-56145, 104964, -8527}, false}, // Evette San
    {0x1A638, {-54500, 103167, -9007}, false}, // Melaran
    {0x198A9, {-54500, 103167, -9007}, false}, // Erikur
    {0x198B5, {-54500, 103167, -9007}, false}, // Gisli
    {0x198BF, {-53396, 103343, -8843}, false}, // Bryling
    {0x198C0, {-53396, 103343, -8843}, false}, // Irnskar Ironhand
    {0x198DC, {-58725, 110622, -7936}, false}, // Dervenin
    {0x198A5, {-58725, 110622, -7936}, false}, // Rorlund
    {0x198A7, {-58725, 110622, -7936}, false}, // Silana Petreia
    {0x198A6, {-58725, 110622, -7936}, false}, // Freir
    {0x1F14D, {-54534, 104742, -8602}, false}, // Ataf
    {0x198D0, {-54534, 104742, -8602}, false}, // Aia Arria
    {0x198CD, {-54534, 104742, -8602}, false}, // Inge Six Fingers
    {0x198CC, {-54534, 104742, -8602}, false}, // Pantea Ateia
    {0x198CE, {-54534, 104742, -8602}, false}, // Giraud Gemane
    {0x1027DB, {-54534, 104742, -8602}, false}, // Bendt
    {0x198CF, {-54534, 104742, -8602}, false}, // Jorn
    {0x198CB, {-54534, 104742, -8602}, false}, // Viarmo
    {0x198D1, {-54534, 104742, -8602}, false}, // Illdi
    {0x1A636, {-56659, 105274, -8601}, true}, // Svari
    {0x1A637, {-56659, 105274, -8601}, false}, // Greta
    {0x198D4, {-56659, 105274, -8601}, false}, // Addvar
    {0x198BD, {-64541, 105535, -8387}, false}, // Noster Eagle-Eye
    {0x198A3, {-64541, 105535, -8387}, false}, // Sorex Vinius
    {0x198A0, {-64541, 105535, -8387}, false}, // Corpulus Vinius
    {0x198B7, {-64541, 105535, -8387}, false}, // Gulum-Ei
    {0x198A4, {-64541, 105535, -8387}, true}, // Minette Vinius
    {0x198A2, {-64541, 105535, -8387}, false}, // Lisette
    {0xB9988, {-64541, 105535, -8387}, false}, // Belrand
    {0x198B0, {-55892, 104225, -8739}, false}, // Ahtar
    {0x198AF, {-55892, 104225, -8739}, false}, // Jala
    {0x198AC, {-63759, 104651, -8366}, false}, // Taarie
    {0x198AD, {-63759, 104651, -8366}, false}, // Endarie
    {0x198D8, {-62959, 105619, -8402}, false}, // Beirand
    {0x198C9, {-62959, 105619, -8402}, false}, // Sayma
    {0x198CA, {-62959, 105619, -8402}, true}, // Kayd
    {0x198C4, {-61780, 107035, -7921}, false}, // Heimvar
    {0x198B6, {-57092, 107486, -8601}, false}, // Vittoria Vici
    {0xD6AD9, {-57092, 107486, -8601}, false}, // Aquillius Aeresius
    {0x198B9, {-63409, 106410, -8390}, false}, // Jaree-Ra
    {0x198D3, {-63409, 106410, -8390}, false}, // Vivienne Onis
    {0x198D2, {-63409, 106410, -8390}, false}, // Angeline Morrard
};
constexpr uint32_t kSolitudeJarls[] = {0x198C1, 0x198BF, 0x198A9};
constexpr uint32_t kSolitudeGarrisons[] = {0x2E1AE, 0x7E14E, 0x7E14C, 0x7E14F};
constexpr uint32_t kSolitudeGuards[] = {
    0x2A2C4, 0x2A308, 0x2A309, 0x2E1B4, 0x2E1B5, 0x2E1B6, 0x2E1BA, 0x2E1BB, 0x2E1BC, 0x2E1D1, 0x2E1D2, 0x2E1D3, 0x2E1DE, 0x2E1DF, 0x2E1E0, 0x2E1EB, 0x2E1EC, 0x74DF1,
    0x74DF2, 0x99D1E, 0xC5885, 0xC5886, 0xE8264, 0xE8265, 0xE8266, 0xE8267, 0xFF11F, 0x10C06C, 0x10C06D,
};

// Markarth
constexpr BattleGround::Point kMarkarthFields[] = {
    {-164348, 5465, -4502}, {-166187, -1024, -4214}, {-163925, 1882, -4446}, {-165760, 917, -4448}, {-164582, 3656, -4551}, {-165248, 2223, -4525},
};
constexpr BattleGround::Box kMarkarthFieldWays[] = {
    {-43, 1, -41, 1}, {-43, -1, -41, 1}, {-43, 0, -41, 1}, {-43, 0, -41, 1}, {-43, 0, -41, 1}, {-43, 0, -41, 1},
};
static_assert(std::size(kMarkarthFieldWays) == std::size(kMarkarthFields));
constexpr BattleGround::Point kMarkarthWalls[] = {
    {-174071, 44, -3841}, {-176929, 6727, -1940}, {-175783, 3065, -3312}, {-172687, 2767, -3846}, {-177588, 580, -2197}, {-174618, 7421, -1940},
};
constexpr BattleGround::Point kMarkarthYard[] = {
    {-173222, 5487, -3342}, {-172862, 4861, -2978}, {-172819, 5202, -2953}, {-171937, 5598, -3727}, {-170855, 5392, -4006}, {-171820, 8076, -3549},
};
constexpr BattleGround::Point kMarkarthPosts[] = {
    {-173620, 5604, -3367}, {-177632, 655, -2222}, {-178412, 5512, -2158}, {-174071, 44, -3841}, {-176024, 3459, -3059}, {-172687, 2767, -3846},
    {-175721, 6705, -1940}, {-178761, 2975, -2181}, {-174709, 4637, -1818}, {-175905, 1424, -3248}, {-176598, 5399, -3028}, {-174238, 7338, -3023},
    {-174633, 2783, -4102}, {-177344, 2223, -3527}, {-177519, 4011, -2653}, {-177268, 6578, -1940}, {-173955, 4031, -3559}, {-175116, 5811, -3324},
    {-174476, 1435, -3612}, {-179106, 4343, -2178}, {-176352, 4380, -2274}, {-173213, 1757, -3458}, {-176950, 1593, -2522}, {-177376, 2834, -2486},
};
constexpr BattleGround::Point kMarkarthGoals[] = {
    {-173620, 5604, -3367}, {-174733, 3663, -3980}, {-174919, 7479, -1891}, {-174162, 91, -3812}, {-175890, 4773, -2725}, {-177067, 6466, -2743},
    {-177654, 577, -2197}, {-178431, 3592, -2182},
};
constexpr BattleGround::Person kMarkarthPeople[] = {
    {0x198F5, {-175648, 7009, -1913}, false}, // Nepos the Nose
    {0x1F31B, {-175648, 7009, -1913}, false}, // Uaile
    {0xD671B, {-175648, 7009, -1913}, false}, // Tynan
    {0xD671A, {-175648, 7009, -1913}, false}, // Morven
    {0x198F4, {-174899, 6382, -2786}, false}, // Ogmund
    {0x263CD, {-176861, 4513, -1767}, false}, // Senna
    {0x1E766, {-176861, 4513, -1767}, false}, // Hamal
    {0x19902, {-176861, 4513, -1767}, false}, // Anwen
    {0x19901, {-176861, 4513, -1767}, false}, // Orla
    {0x1F306, {-175947, 6501, -2732}, true}, // Adara
    {0x198F1, {-175947, 6501, -2732}, false}, // Endon
    {0x198F2, {-175947, 6501, -2732}, false}, // Kerah
    {0xD6702, {-174733, 3663, -3980}, false}, // Cairine
    {0x198FB, {-174733, 3663, -3980}, false}, // Hathrasil
    {0x1F325, {-174733, 3663, -3980}, false}, // Degaine
    {0x9C8AB, {-174733, 3663, -3980}, false}, // Weylin
    {0x198FD, {-174733, 3663, -3980}, false}, // Eltrys
    {0x198FA, {-174733, 3663, -3980}, false}, // Cosnach
    {0x198FC, {-174733, 3663, -3980}, false}, // Omluag
    {0xD6704, {-174733, 3663, -3980}, false}, // Garvey
    {0x198ED, {-174550, 4992, -3319}, false}, // Frabbi
    {0x198EC, {-174550, 4992, -3319}, false}, // Kleppr
    {0x9C8A9, {-174550, 4992, -3319}, false}, // Margret
    {0x198EE, {-174550, 4992, -3319}, true}, // Hroki
    {0xB9984, {-174550, 4992, -3319}, false}, // Vorstag
    {0x284AD, {-174550, 4992, -3319}, false}, // Hogni Red-Arm
    {0x198EF, {-174550, 4992, -3319}, false}, // Hreinn
    {0x198FF, {-173213, 1757, -3458}, false}, // Mulush gro-Shugurz
    {0x198EB, {-174656, 6017, -3296}, false}, // Imedhnain
    {0x198EA, {-174656, 6017, -3296}, false}, // Lisbet
    {0x198F8, {-176248, 904, -3001}, false}, // Muiri
    {0x198F7, {-176248, 904, -3001}, false}, // Bothela
    {0x198E6, {-177067, 6466, -2743}, false}, // Thonar Silver-Blood
    {0x198E4, {-177067, 6466, -2743}, false}, // Reburrus Quintilius
    {0x198E5, {-177067, 6466, -2743}, false}, // Yngvar the Singer
    {0x198E3, {-177067, 6466, -2743}, false}, // Thongvor Silver-Blood
    {0x198E9, {-177067, 6466, -2743}, false}, // Nana Ildene
    {0x198E7, {-177067, 6466, -2743}, false}, // Betrid Silver-Blood
    {0xD673D, {-177067, 6466, -2743}, false}, // Donnel
    {0x198FE, {-177067, 6466, -2743}, false}, // Rhiada
    {0x19909, {-178911, 3396, -2181}, false}, // Aicantar
};
constexpr uint32_t kMarkarthJarls[] = {0x19903, 0x198E3};
constexpr uint32_t kMarkarthGarrisons[] = {0x36F9F, 0x96A42, 0x36F9E, 0x96A41};
constexpr uint32_t kMarkarthGuards[] = {
    0x35F5D, 0x35F65, 0x36064, 0x36117, 0x36F33, 0x36F34, 0x36F36, 0x36F39, 0x36F3A, 0x36F3B, 0x36F3C, 0x36F3E, 0x36F3F, 0x36F41, 0x36F42, 0x36F45, 0x36F46, 0x36F49,
    0x36F4A, 0x36F4C, 0x36F4D, 0x36F4E, 0x36F4F, 0x36F51, 0x36F52, 0x4733F, 0x558F9, 0x558FA, 0x76C34, 0x87115, 0x9C9DC, 0x9CA28, 0x9CA29, 0xCD12C, 0xCD12D,
};

// Riften
constexpr BattleGround::Point kRiftenFields[] = {
    {183679, -100256, 10197}, {164395, -86187, 11346}, {165095, -105169, 10977}, {179244, -86367, 10867}, {184107, -92501, 10408}, {172693, -103659, 11440},
    {171904, -86192, 10077}, {166165, -90752, 10821}, {180013, -90937, 10620}, {181406, -95923, 10763}, {169344, -106240, 11085}, {179676, -100617, 10880},
    {168107, -87348, 11197}, {182955, -87083, 11455}, {175380, -87605, 10556}, {169069, -102756, 10985}, {184149, -97131, 10032},
};
constexpr BattleGround::Box kRiftenFieldWays[] = {
    {42, -25, 44, -23}, {40, -23, 42, -22}, {40, -26, 42, -23}, {42, -23, 43, -22}, {42, -23, 44, -23}, {41, -26, 42, -23},
    {41, -23, 42, -22}, {40, -23, 42, -23}, {42, -23, 43, -23}, {42, -24, 44, -23}, {41, -26, 42, -23}, {42, -25, 43, -23},
    {41, -23, 42, -22}, {42, -23, 44, -22}, {42, -23, 42, -22}, {41, -26, 42, -23}, {42, -24, 44, -23},
};
static_assert(std::size(kRiftenFieldWays) == std::size(kRiftenFields));
constexpr BattleGround::Point kRiftenWalls[] = {
    {177647, -96842, 11132}, {172340, -96198, 11131}, {176712, -99902, 11205}, {174852, -97425, 10693}, {176458, -94436, 11144}, {175123, -102025, 11593},
};
constexpr BattleGround::Point kRiftenYard[] = {
    {174266, -92195, 11137}, {173937, -91308, 11100}, {174507, -90667, 10988}, {175501, -92089, 11223}, {172707, -89595, 10772}, {177981, -90687, 10859},
};
constexpr BattleGround::Point kRiftenPosts[] = {
    {174330, -92824, 11128}, {175123, -102025, 11593}, {177669, -97119, 11130}, {172657, -97855, 10688}, {175468, -99162, 11208}, {172292, -94854, 10688},
    {174811, -96120, 11138}, {172845, -100421, 11496}, {176529, -94305, 11142}, {177263, -99136, 11204}, {175929, -97488, 11125}, {174036, -94519, 11158},
    {173136, -96282, 11131}, {173856, -98923, 11121}, {174463, -100483, 11496}, {176667, -95884, 11140}, {174173, -97505, 10688}, {175822, -92820, 11143},
    {172406, -99232, 11137}, {175177, -94021, 11392}, {175589, -95215, 11392}, {175856, -100315, 11223}, {172154, -96786, 11128}, {173760, -95462, 10690},
};
constexpr BattleGround::Point kRiftenGoals[] = {
    {174330, -92824, 11128}, {174935, -93165, 11141}, {174756, -96011, 11138}, {172167, -96066, 11136}, {172295, -98830, 11125}, {175384, -99017, 11203},
    {174425, -101608, 11492}, {173599, -100004, 11476},
};
constexpr BattleGround::Person kRiftenPeople[] = {
    {0x19DDB, {173465, -93814, 11120}, false}, // Svana Far-Shield
    {0x19DDD, {173465, -93814, 11120}, false}, // Ungrien
    {0x4E0B3, {173465, -93814, 11120}, false}, // Grelka
    {0x19DDC, {173465, -93814, 11120}, false}, // Brand-Shei
    {0x19DDA, {173465, -93814, 11120}, false}, // Haelga
    {0x19DE0, {173465, -93814, 11120}, false}, // Niluva Hlaalu
    {0x19DDF, {173465, -93814, 11120}, false}, // Wujeeta
    {0x19DDE, {173465, -93814, 11120}, false}, // Tythis Ulen
    {0x19DCD, {174734, -94830, 11134}, false}, // Asgeir Snow-Shod
    {0x19DCC, {174734, -94830, 11134}, false}, // Nura Snow-Shod
    {0x19DCB, {174734, -94830, 11134}, false}, // Vulwulf Snow-Shod
    {0x19E14, {175085, -96664, 10696}, false}, // Marise Aravel
    {0x19DC9, {173359, -95208, 11136}, false}, // Talen-Jei
    {0x19DC8, {173359, -95208, 11136}, false}, // Keerava
    {0x19DCA, {173359, -95208, 11136}, false}, // Louis Letrush
    {0xB9986, {173359, -95208, 11136}, false}, // Marcurio
    {0x19DE1, {173138, -98719, 10693}, false}, // Romlyn Dreth
    {0x19DD8, {174935, -93165, 11141}, false}, // Nivenor
    {0x19DD7, {174935, -93165, 11141}, false}, // Bolli
    {0x19DD6, {176319, -97049, 11389}, false}, // Dinya Balu
    {0x19DD5, {176319, -97049, 11389}, false}, // Maramal
    {0x585FC, {176319, -97049, 11389}, false}, // Briehl
    {0x19DFC, {172429, -95017, 10693}, false}, // Hafjorg
    {0x19DFB, {172429, -95017, 10693}, false}, // Elgrim
    {0x19DD4, {174789, -98197, 11136}, false}, // Ingun Black-Briar
    {0x19DD2, {174789, -98197, 11136}, false}, // Hemming Black-Briar
    {0x19DD1, {174789, -98197, 11136}, false}, // Maven Black-Briar
    {0x19DCF, {172277, -95472, 11136}, false}, // Drifa
    {0x19DD0, {172277, -95472, 11136}, false}, // Bersi Honey-Hand
    {0x19DF8, {174805, -93655, 11139}, false}, // Aerin
    {0x19DF7, {174805, -93655, 11139}, false}, // Mjoll the Lioness
    {0x19DF3, {172561, -97518, 11136}, false}, // Asbjorn Fire-Tamer
    {0x19DF1, {172561, -97518, 11136}, false}, // Balimund
    {0x19DCE, {172167, -96066, 11136}, false}, // Indaryn
    {0x19DE9, {172295, -98830, 11125}, true}, // Hroar
    {0x19DE8, {172295, -98830, 11125}, true}, // Runa Fair-Shield
    {0x19DE7, {172295, -98830, 11125}, true}, // Samuel
    {0x19DE6, {172295, -98830, 11125}, true}, // Francois Beaufort
    {0x19DE4, {172295, -98830, 11125}, false}, // Grelod the Kind
    {0x19DE5, {172295, -98830, 11125}, false}, // Constance Michel
    {0x19DE3, {175074, -97329, 10696}, false}, // Valindor
};
constexpr uint32_t kRiftenJarls[] = {0x19DEA, 0x19DD1};
constexpr uint32_t kRiftenGarrisons[] = {0x45812, 0x96A44, 0x45811, 0x96A45};
constexpr uint32_t kRiftenGuards[] = {
    0x4581B, 0x4581D, 0x45822, 0x45823, 0x45827, 0x45829, 0x4582A, 0x4582C, 0x4582D, 0x4582E, 0x45839, 0x4583A, 0x4583C, 0x4583D, 0x4583F, 0x45840, 0x45841, 0x4584B,
    0x4584C, 0x4584D, 0x4584E, 0x4584F, 0x45851, 0xA8C9C, 0xBA2A9, 0xBA2AB, 0xF1AA4, 0xF5358, 0x10DE2A, 0x10DE2B, 0x10DE2E, 0x10DE31,
};

// Falkreath
constexpr BattleGround::Point kFalkreathFields[] = {
    {-35447, -78182, -1559}, {-40413, -92645, -2504}, {-22645, -83525, -1412}, {-39829, -84629, -3548}, {-40422, -79243, -3181}, {-38341, -88638, -2932},
    {-36198, -92445, -2593}, {-37120, -81664, -1772}, {-24381, -81197, -1576}, {-40922, -89880, -3400}, {-40614, -87212, -3781}, {-38148, -78074, -2402},
    {-38336, -91326, -3163}, {-39317, -81109, -2556}, {-38274, -83087, -3130}, {-35456, -80341, -2137}, {-38592, -86548, -3322}, {-37099, -79488, -1985},
    {-38177, -84796, -3311},
};
constexpr BattleGround::Box kFalkreathFieldWays[] = {
    {-9, -22, -8, -20}, {-10, -23, -8, -22}, {-8, -22, -6, -21}, {-10, -22, -8, -21}, {-10, -22, -8, -20}, {-10, -22, -8, -22},
    {-9, -23, -8, -22}, {-10, -22, -8, -20}, {-8, -22, -6, -20}, {-10, -23, -8, -22}, {-10, -22, -8, -22}, {-10, -22, -8, -20},
    {-10, -23, -8, -22}, {-10, -22, -8, -20}, {-10, -22, -8, -21}, {-9, -22, -8, -20}, {-10, -22, -8, -22}, {-10, -22, -8, -20},
    {-10, -22, -8, -21},
};
static_assert(std::size(kFalkreathFieldWays) == std::size(kFalkreathFields));
constexpr BattleGround::Point kFalkreathWalls[] = {
    {-30893, -83807, -3140}, {-26463, -88259, -2872}, {-32544, -86083, -3164}, {-29143, -85289, -3136}, {-27957, -89350, -2854}, {-27617, -86596, -3032},
};
constexpr BattleGround::Point kFalkreathYard[] = {
    {-32539, -88589, -3138}, {-32938, -89051, -3102}, {-34619, -89656, -3010}, {-35000, -89900, -2976}, {-35726, -90921, -2842}, {-36933, -91635, -2925},
};
constexpr BattleGround::Point kFalkreathPosts[] = {
    {-32028, -88541, -3107}, {-26429, -88027, -2886}, {-30124, -83784, -3125}, {-29623, -89333, -3001}, {-32252, -85613, -3132}, {-29869, -86888, -3056},
    {-33749, -89771, -3015}, {-33630, -87377, -3184}, {-27938, -86509, -3027}, {-29143, -85289, -3136}, {-30745, -89502, -3014}, {-28022, -88101, -2791},
    {-31465, -87035, -3168}, {-31475, -84309, -3174}, {-30284, -88174, -3025}, {-30849, -85776, -3103}, {-27642, -89352, -2918}, {-32265, -89773, -2968},
    {-33261, -88697, -3105}, {-29191, -87845, -3043}, {-32585, -86679, -3172}, {-27239, -87233, -2985}, {-31236, -88053, -3148}, {-26852, -88860, -2896},
};
constexpr BattleGround::Point kFalkreathGoals[] = {
    {-32096, -88583, -3102}, {-32203, -87639, -3092}, {-32316, -89011, -2887}, {-30875, -88328, -3025}, {-30509, -85211, -3106}, {-31151, -86558, -3121},
    {-27894, -88035, -3020}, {-29882, -87594, -3049},
};
constexpr BattleGround::Person kFalkreathPeople[] = {
    {0x1981F, {-32297, -89057, -3111}, false}, // Bolund
    {0x1981E, {-32297, -89057, -3111}, false}, // Solaf
    {0x1981C, {-30509, -85211, -3106}, false}, // Tekla
    {0x1981B, {-30509, -85211, -3106}, false}, // Dengeir of Stuhn
    {0x4E5EA, {-30509, -85211, -3106}, false}, // Thadgeir
    {0x3A19B, {-28777, -88348, -3029}, false}, // Zaria
    {0x3A198, {-32203, -87639, -3092}, false}, // Valga Vinicia
    {0x72667, {-32203, -87639, -3092}, false}, // Delacourt
    {0x3A199, {-32203, -87639, -3092}, false}, // Narri
    {0x1981A, {-31151, -86558, -3121}, false}, // Mathies
    {0x19819, {-31151, -86558, -3121}, false}, // Indara Caerellia
    {0x3A19F, {-30875, -88328, -3025}, false}, // Lod
};
constexpr uint32_t kFalkreathJarls[] = {0x19822, 0x1981B};
constexpr uint32_t kFalkreathGarrisons[] = {0x55648, 0, 0x55647, 0};
constexpr uint32_t kFalkreathGuards[] = {
    0x55649, 0x5564A, 0x5564B, 0x5564D, 0x5564E, 0x5564F, 0x55650, 0x55651, 0x105CA6, 0x105CA7, 0x105CA8,
};

// Morthal
constexpr BattleGround::Point kMorthalFields[] = {
    {-47143, 61531, -12515}, {-28704, 73352, -12764}, {-30434, 55223, -12562}, {-41763, 73556, -13746}, {-29585, 64279, -13766}, {-48917, 69504, -13709},
    {-35285, 73216, -13523}, {-35589, 57328, -12348}, {-46568, 73692, -13997}, {-30347, 68997, -13807}, {-31247, 59977, -12771}, {-46190, 65904, -14030},
    {-44841, 70006, -13867}, {-48768, 58432, -12272}, {-31957, 72085, -13680}, {-49067, 64256, -13760}, {-38588, 73619, -13475}, {-28885, 57930, -12664},
    {-32587, 57085, -12618}, {-28924, 61402, -13346},
    {-43226, 71914, -13575}, // to Morthal north
};
constexpr BattleGround::Box kMorthalFieldWays[] = {
    {-12, 15, -10, 16}, {-10, 15, -8, 17}, {-10, 13, -8, 15}, {-11, 15, -10, 17}, {-10, 15, -8, 15}, {-12, 15, -10, 16}, {-10, 15, -9, 17}, {-10, 13, -9, 15},
    {-12, 15, -10, 17}, {-10, 15, -8, 16}, {-10, 14, -8, 15}, {-12, 15, -10, 16}, {-11, 15, -10, 17}, {-12, 13, -9, 15}, {-10, 15, -8, 17}, {-12, 15, -10, 16},
    {-10, 15, -10, 17}, {-10, 13, -8, 15}, {-10, 13, -8, 15}, {-10, 14, -8, 15},
    {-11, 15, -10, 17},
};
static_assert(std::size(kMorthalFieldWays) == std::size(kMorthalFields));
constexpr BattleGround::Point kMorthalWalls[] = {
    {-34560, 67072, -13899}, {-38888, 67573, -13912}, {-34155, 63317, -13304}, {-41658, 65855, -13817}, {-36501, 65216, -14072}, {-39327, 65489, -13943},
};
constexpr BattleGround::Point kMorthalYard[] = {
    {-36971, 61850, -13778}, {-35917, 61504, -13588}, {-35949, 61308, -13587}, {-35307, 60587, -13207}, {-35115, 59652, -12843}, {-34507, 58032, -12546},
};
constexpr BattleGround::Point kMorthalPosts[] = {
    {-37497, 62531, -13927}, {-34560, 67072, -13899}, {-41067, 66581, -13817}, {-34155, 63317, -13304}, {-37753, 66005, -14000}, {-39930, 64065, -13943},
    {-35648, 64917, -13960}, {-38888, 67573, -13912}, {-35733, 62123, -13347}, {-38101, 64171, -13917}, {-39556, 65754, -13871}, {-36233, 66609, -14079},
    {-34145, 65269, -13912}, {-36297, 63529, -13810}, {-38930, 61999, -13836}, {-37397, 67435, -14008}, {-41105, 64782, -13924}, {-36992, 64875, -13988},
    {-35148, 63399, -13871}, {-39930, 66820, -13849}, {-38483, 63055, -13893}, {-39057, 64550, -13933}, {-34434, 64221, -13872}, {-36971, 61655, -13750},
};
constexpr BattleGround::Point kMorthalGoals[] = {
    {-37497, 62531, -13927}, {-36909, 63124, -13810}, {-35391, 64152, -13812}, {-35457, 65885, -13913}, {-40034, 65497, -13802}, {-38285, 66320, -13808},
    {-37943, 64957, -13905}, {-38499, 63269, -13905},
};
constexpr BattleGround::Person kMorthalPeople[] = {
    {0x1AA5F, {-35457, 65885, -13913}, true}, // Agni
    {0x1AA5E, {-35457, 65885, -13913}, false}, // Falion
    {0x1AA6B, {-38285, 66320, -13808}, false}, // Thonnir
    {0x1AA6C, {-38285, 66320, -13808}, true}, // Virkmund
    {0x1AA65, {-36838, 63103, -13810}, false}, // Benor
    {0x1AA5D, {-35391, 64152, -13812}, false}, // Hroggar
    {0x1AA62, {-40034, 65497, -13802}, false}, // Jonna
    {0x1AA64, {-40034, 65497, -13802}, false}, // Lurbuk
    {0x1AA61, {-39959, 70669, -13801}, false}, // Lami
    {0x1AA60, {-39959, 70669, -13801}, false}, // Jorgen
};
constexpr uint32_t kMorthalJarls[] = {0x1AA66, 0x1AA57};
constexpr uint32_t kMorthalGarrisons[] = {0x2C81D, 0, 0x2C81E, 0};
constexpr uint32_t kMorthalGuards[] = {
    0x2C822, 0x2C823, 0x2C824, 0x2C82A, 0x2C82B, 0x2C82C, 0x2C82D, 0x2C82E, 0x2C830,
};

// Dawnstar
constexpr BattleGround::Point kDawnstarFields[] = {
    {24873, 94421, -12389}, {20821, 112149, -13792}, {20608, 102785, -13024}, {38677, 107214, -12043}, {23416, 107697, -13218}, {20523, 97749, -12909},
    {25803, 114403, -13975}, {24957, 99194, -13077}, {20608, 108758, -13647}, {22485, 105003, -12559}, {23381, 96811, -12912}, {23125, 101483, -12861},
};
constexpr BattleGround::Box kDawnstarFieldWays[] = {
    {5, 23, 6, 25}, {5, 25, 7, 27}, {5, 25, 6, 25}, {6, 25, 9, 26}, {5, 25, 6, 26}, {5, 23, 6, 25},
    {6, 25, 7, 27}, {6, 24, 6, 25}, {5, 25, 6, 26}, {5, 25, 6, 25}, {5, 23, 6, 25}, {5, 24, 6, 25},
};
static_assert(std::size(kDawnstarFieldWays) == std::size(kDawnstarFields));
constexpr BattleGround::Point kDawnstarWalls[] = {
    {32085, 108757, -13579}, {35989, 105941, -13236}, {27015, 107927, -13823}, {29742, 100675, -13172}, {31145, 105312, -13869}, {33683, 106357, -13567},
};
constexpr BattleGround::Point kDawnstarYard[] = {
    {27861, 103765, -13628}, {27392, 103253, -13410}, {26795, 102635, -13283}, {26828, 102298, -13283}, {26127, 100607, -13239}, {25709, 99824, -13175},
};
constexpr BattleGround::Point kDawnstarPosts[] = {
    {28267, 103979, -13752}, {36139, 105472, -13146}, {31445, 108736, -13704}, {32158, 100754, -13074}, {27015, 107927, -13823}, {31894, 104988, -13853},
    {28788, 100812, -13135}, {34192, 103189, -13208}, {34286, 106387, -13374}, {29365, 106674, -13947}, {30578, 102977, -13390}, {26776, 105911, -13524},
    {34180, 104964, -13478}, {29975, 105032, -13922}, {31348, 107043, -13964}, {32358, 102568, -13260}, {27962, 102324, -13296}, {30525, 101080, -13233},
    {35305, 104277, -13213}, {33013, 104043, -13626}, {28360, 105512, -13891}, {35110, 106479, -13335}, {32576, 107776, -13759}, {32605, 106224, -13772},
};
constexpr BattleGround::Point kDawnstarGoals[] = {
    {28267, 103765, -13727}, {29768, 104127, -13771}, {27645, 106680, -13788}, {33095, 104978, -13695}, {31283, 101946, -13033}, {31073, 107984, -13769},
    {35305, 104277, -13213}, {32734, 102886, -13259},
};
constexpr BattleGround::Person kDawnstarPeople[] = {
    {0x1A6B6, {31933, 107330, -13803}, false}, // Beitild
    {0x24280, {29337, 102117, -13209}, false}, // Erandur
    {0x1A6C8, {29337, 102117, -13209}, false}, // Thoring
    {0x1A6C7, {29337, 102117, -13209}, false}, // Karita
    {0x87750, {29337, 102117, -13209}, false}, // Abelone
    {0x1A6C5, {27645, 106680, -13788}, false}, // Fruki
    {0x1A6BF, {29768, 104127, -13771}, false}, // Seren
    {0x1A6BE, {29768, 104127, -13771}, false}, // Rustleif
    {0x1A6BD, {31606, 104333, -13787}, false}, // Leigelf
    {0x1A6BC, {34895, 103756, -13180}, false}, // Karl
    {0x876DD, {34895, 103756, -13180}, false}, // Bodil
    {0x876DB, {34895, 103756, -13180}, false}, // Gjak
    {0x1A6BB, {35091, 105217, -13247}, false}, // Irgnir
    {0x1A6C6, {27349, 105216, -13787}, false}, // Lond
    {0x877B3, {27349, 105216, -13787}, false}, // Borgny
    {0x877B0, {27349, 105216, -13787}, false}, // Edith
    {0x1A6B5, {32881, 105987, -13772}, false}, // Frida
    {0x1A6BA, {33095, 104978, -13695}, false}, // Horik Halfhand
    {0x1A6B8, {33095, 104978, -13695}, false}, // Brina Merilis
};
constexpr uint32_t kDawnstarJarls[] = {0x1A6C0, 0x1A6B8};
constexpr uint32_t kDawnstarGarrisons[] = {0x2C77C, 0, 0x2C77B, 0};
constexpr uint32_t kDawnstarGuards[] = {
    0x2C77D, 0x2C790, 0x2D2DB, 0x2D4C4, 0x2D4CB, 0x2D4CC, 0x2D4CD, 0x87696, 0x87697, 0xE9348,
};

// Winterhold
constexpr BattleGround::Point kWinterholdFields[] = {
    {100864, 94997, -8497}, {113515, 95509, -7979}, {117376, 94464, -8718}, {115540, 96702, -8594}, {115328, 94571, -8037}, {116885, 95957, -8642},
    {102037, 94336, -8009}, {116181, 97856, -8597},
    {103641, 95917, -7156}, // to Winterhold south-west
};
constexpr BattleGround::Box kWinterholdFieldWays[] = {
    {24, 23, 26, 24}, {26, 23, 27, 24}, {26, 23, 28, 24}, {26, 23, 28, 24}, {26, 23, 28, 24}, {26, 23, 28, 24},
    {24, 23, 26, 24}, {26, 23, 28, 24},
    {25, 23, 26, 25},
};
static_assert(std::size(kWinterholdFieldWays) == std::size(kWinterholdFields));
constexpr BattleGround::Point kWinterholdWalls[] = {
    {108401, 105157, -8858}, {107872, 102729, -8780}, {110060, 103580, -8957}, {111685, 101825, -9038}, {107914, 100888, -8909}, {108100, 103579, -9017},
};
constexpr BattleGround::Point kWinterholdYard[] = {
    {111125, 98917, -8867}, {111082, 98661, -8790}, {111560, 98325, -8661}, {111925, 97705, -8445}, {113084, 96301, -8199}, {113515, 95509, -7979},
};
constexpr BattleGround::Point kWinterholdPosts[] = {
    {110535, 99886, -9032}, {108587, 105429, -8781}, {107664, 101812, -9016}, {110873, 102977, -9032}, {109430, 101533, -9021}, {108885, 103509, -9011},
    {111701, 101440, -9023}, {110091, 104649, -8909}, {108154, 100806, -8954}, {108534, 105058, -8926}, {109760, 102656, -9027}, {107818, 103432, -8780},
    {110431, 100941, -9027}, {108528, 102479, -8783}, {109853, 100506, -8991}, {109210, 104359, -9019}, {109940, 103679, -8957}, {111279, 100584, -9004},
    {111448, 102305, -9036}, {108317, 101701, -9006}, {109986, 99583, -9030}, {109947, 101753, -9027}, {109119, 102200, -9030}, {107872, 102729, -8780},
};
constexpr BattleGround::Point kWinterholdGoals[] = {
    {110535, 99616, -9032}, {110925, 100206, -9018}, {111388, 102609, -9021}, {110064, 104758, -8899}, {108910, 103995, -8986}, {108154, 100806, -8954},
    {108582, 102978, -9015}, {110023, 100959, -9013},
};
constexpr BattleGround::Person kWinterholdPeople[] = {
    {0x1C191, {108836, 104021, -8965}, false}, // Thonjolf
    {0x1C190, {108836, 104021, -8965}, false}, // Kraldar
    {0x1C18B, {107741, 102676, -8731}, false}, // Ranmir
    {0x1C18C, {107741, 102676, -8731}, false}, // Birna
    {0x1E7D6, {110815, 100995, -8967}, false}, // Nelacar
    {0x1C18E, {110815, 100995, -8967}, false}, // Haran
    {0x1C18D, {110815, 100995, -8967}, false}, // Dagur
    {0x1C18F, {110815, 100995, -8967}, true}, // Eirid
};
constexpr uint32_t kWinterholdJarls[] = {0x1C1B5, 0x1C190};
constexpr uint32_t kWinterholdGarrisons[] = {0x24B39, 0, 0x24B42, 0};
constexpr uint32_t kWinterholdGuards[] = {
    0x24B13, 0x24B14, 0x24B15,
};

// Balgruuf, and Vignar after the Stormcloaks won the war there
constexpr uint32_t kWhiterunJarls[] = {0x1A677, 0x1A6A1};
constexpr uint32_t kWhiterunGarrisons[] = {0x37049, 0x7877E, 0x3704A, 0x7877F};
constexpr uint32_t kWhiterunGuards[] = {
    0x590E0, 0x590E1, 0x590DF, 0x10E2C2, 0x10E2C1, 0x1000F7, 0x1000EE, 0x1000ED, 0xD0FF9, 0xD0FF8, 0xD0FF7, 0xD0FF6, 0xD0FF5, 0xD0FF4, 0x37081, 0x37080,
    0x3707C, 0x3707B, 0x37070, 0x3706E, 0x3706A, 0x37058, 0x37057, 0x37056, 0x3704E, 0x3704B, 0xDC9E5, 0xDC9E4, 0x78783, 0x78782, 0x78781, 0x78780,
};

// NotifyBattle::Enemies: who has it while it's nobody's prey
constexpr uint8_t kLegion = 0, kSons = 2, kItsOwn = 3;

constexpr BattleGround kGrounds[] = {
    {"Whiterun", 0x1A26F, {23500, -6000, -3200}, 16000.f, 0x1A6F4, kWhiterunFields, kWhiterunWalls, kWhiterunYard, kWhiterunPosts, kWhiterunGoals, {27062, 534, -1753}, {0x165A3, {-281, -285, -318}}, kWhiterunPeople, "Dragonsreach", kWhiterunJarls, kWhiterunGarrisons, kWhiterunGuards, kWhiterunFieldWays, 105, kItsOwn},
    {"Windhelm", 0x1691D, {134900, 33000, -12500}, 15000.f, 0x16963, kWindhelmFields, kWindhelmWalls, kWindhelmYard, kWindhelmPosts, kWindhelmGoals, {134822, 42625, -11867}, {0x1677C, {-2588, -1781, 55}}, kWindhelmPeople, "the Palace of the Kings", kWindhelmJarls, kWindhelmGarrisons, kWindhelmGuards, kWindhelmFieldWays, 75, kSons},
    {"Solitude", 0x37EDF, {-62500, 104000, -8450}, 16000.f, 0x90E58, kSolitudeFields, kSolitudeWalls, kSolitudeYard, kSolitudePosts, kSolitudeGoals, {-61774, 108492, -7936}, {0x213A0, {-1270, 572, 0}}, kSolitudePeople, "Castle Dour", kSolitudeJarls, kSolitudeGarrisons, kSolitudeGuards, kSolitudeFieldWays, 105, kLegion},
    {"Markarth", 0x16D71, {-173000, 4800, -3400}, 15000.f, 0x7BE92, kMarkarthFields, kMarkarthWalls, kMarkarthYard, kMarkarthPosts, kMarkarthGoals, {-178887, 3305, -2181}, {0x16DF2, {-954, 4488, 7090}}, kMarkarthPeople, "Understone Keep", kMarkarthJarls, kMarkarthGarrisons, kMarkarthGuards, kMarkarthFieldWays, 95, kLegion},
    {"Riften", 0x16BB4, {173300, -95500, 11130}, 15000.f, 0x94DC8, kRiftenFields, kRiftenWalls, kRiftenYard, kRiftenPosts, kRiftenGoals, {173430, -99964, 11492}, {0x16BD2, {-1414, 795, 128}}, kRiftenPeople, "Mistveil Keep", kRiftenJarls, kRiftenGarrisons, kRiftenGuards, kRiftenFieldWays, 118, kSons},
    {"Falkreath", 0x3C, {-30300, -86800, -3100}, 14000.f, 0, kFalkreathFields, kFalkreathWalls, kFalkreathYard, kFalkreathPosts, kFalkreathGoals, {-28458, -87570, -2880}, {0x13A79, {-524, -1405, 0}}, kFalkreathPeople, "the Jarl's longhouse", kFalkreathJarls, kFalkreathGarrisons, kFalkreathGuards, kFalkreathFieldWays, 25, kLegion},
    {"Morthal", 0x3C, {-38000, 65500, -13800}, 14000.f, 0, kMorthalFields, kMorthalWalls, kMorthalYard, kMorthalPosts, kMorthalGoals, {-38612, 63424, -13812}, {0x138CC, {-89, 1297, 1}}, kMorthalPeople, "Highmoon Hall", kMorthalJarls, kMorthalGarrisons, kMorthalGuards, kMorthalFieldWays, 27, kLegion},
    {"Dawnstar", 0x3C, {31000, 104600, -13750}, 14000.f, 0, kDawnstarFields, kDawnstarWalls, kDawnstarYard, kDawnstarPosts, kDawnstarGoals, {32851, 102741, -13230}, {0x13A80, {-71, 863, 0}}, kDawnstarPeople, "the White Hall", kDawnstarJarls, kDawnstarGarrisons, kDawnstarGuards, kDawnstarFieldWays, 44, kSons},
    {"Winterhold", 0x3C, {109300, 102500, -9000}, 14000.f, 0, kWinterholdFields, kWinterholdWalls, kWinterholdYard, kWinterholdPosts, kWinterholdGoals, {108382, 100807, -8945}, {0x13818, {-125, 309, 0}}, kWinterholdPeople, "the Jarl's longhouse", kWinterholdJarls, kWinterholdGarrisons, kWinterholdGuards, kWinterholdFieldWays, 20, kSons},
};

// <made by places54.py>
constexpr BattleGround::Point kAtRiverwoodFields[] = {
    {23362, -37946, -149}, {24990, -36183, -94}, {21565, -36453, 208}, {19912, -39227, -83},
    {19584, -51246, 1156}, // to Riverwood south
    {22415, -51938, 1767}, // to Riverwood south
    {14108, -48238, -133}, // to Riverwood west
};
constexpr BattleGround::Box kAtRiverwoodFieldWays[] = {
    {5, -11, 6, -10}, {5, -11, 6, -9}, {5, -11, 6, -9}, {4, -11, 6, -10},
    {4, -13, 5, -11},
    {5, -13, 5, -11},
    {3, -12, 5, -11},
};
constexpr BattleGround::Point kAtRiverwoodYard[] = {
    {24937, -41690, -158}, {24896, -41377, -140}, {25201, -41039, -134}, {24938, -40514, -100},
};
constexpr BattleGround::Point kAtRiverwoodPosts[] = {
    {24763, -41889, -162}, {24944, -41873, -161}, {16538, -46993, -60}, {16821, -47310, -86}, {22696, -50526, 888}, {22528, -50069, 820}, {20946, -45721, -140},
    {23547, -46700, -15}, {23152, -46704, -16}, {22608, -44056, -145}, {22301, -44611, -144}, {24414, -41929, -158}, {24408, -42196, -144}, {22903, -44437, -138},
    {26019, -44664, 82}, {26306, -42910, 191}, {24363, -45205, -57}, {22784, -42399, -229}, {25118, -43479, -13}, {23475, -41289, -262}, {19399, -42651, -217},
    {21177, -41497, -295}, {26522, -41127, 316}, {25306, -40297, -200}, {20744, -42583, -122}, {24285, -40564, -267},
};
constexpr BattleGround::Point kAtRiverwoodGoals[] = {
    {24774, -42052, -162}, {22776, -42256, -251}, {23230, -44417, -8}, {22128, -44774, -144}, {22422, -44308, -148}, {26019, -44664, 82}, {21428, -44778, -80},
    {23328, -46927, -18},
};
constexpr BattleGround::Point kAtRoriksteadFields[] = {
    {-78438, 2419, -4490}, {-81643, 1813, -4304}, {-76663, 3928, -4545}, {-86208, 985, -2675}, {-84011, 192, -3005}, {-79765, 213, -3788},
    {-76523, 6357, -4839}, {-77355, 8533, -4431}, {-78195, 11153, -3810},
    {-79704, 3275, -4724}, // to Rorikstead south-east
};
constexpr BattleGround::Box kAtRoriksteadFieldWays[] = {
    {-21, 0, -20, 1}, {-21, 0, -20, 1}, {-21, 0, -19, 1}, {-22, 0, -21, 1}, {-21, 0, -20, 1}, {-21, 0, -20, 1},
    {-21, 1, -19, 1}, {-21, 1, -19, 2}, {-21, 1, -20, 2},
    {-21, 0, -20, 1},
};
constexpr BattleGround::Point kAtRoriksteadYard[] = {
    {-82122, 5221, -4709}, {-81826, 5040, -4789}, {-81412, 4605, -4835}, {-81282, 4188, -4879},
};
constexpr BattleGround::Point kAtRoriksteadPosts[] = {
    {-82451, 5532, -4618}, {-82274, 5378, -4655}, {-86982, 10504, -4093}, {-87269, 10416, -4082}, {-84098, 6993, -4310}, {-86184, 9314, -3957},
    {-85901, 9039, -3958}, {-83492, 7740, -4185}, {-83746, 7604, -4207}, {-82418, 5004, -4699}, {-82863, 5281, -4627}, {-83091, 8266, -4016}, {-85419, 4672, -3700},
    {-86379, 6912, -3737}, {-81038, 7811, -4625}, {-82057, 9941, -4135}, {-81081, 6338, -4717}, {-84446, 8766, -4070}, {-84377, 5507, -4231}, {-85529, 7845, -4029},
    {-83755, 3051, -3983}, {-88353, 8715, -3172}, {-80024, 9271, -4167}, {-80813, 4372, -4832}, {-82172, 3495, -4659}, {-79701, 7765, -4335},
};
constexpr BattleGround::Point kAtRoriksteadGoals[] = {
    {-82496, 5280, -4643}, {-82991, 6568, -4418}, {-84718, 6305, -4161}, {-84177, 8514, -4081}, {-83749, 7935, -4120}, {-83266, 8456, -4016}, {-84467, 9672, -3699},
    {-85905, 9385, -3967},
};
constexpr BattleGround::Point kAtKynesgroveFields[] = {
    {130091, 6699, -12012}, {136107, 18368, -12091}, {135643, 4808, -10928}, {128597, 8448, -12465}, {132075, 17899, -13612}, {127341, 14278, -13356},
    {127300, 11790, -12944}, {128939, 16597, -14085}, {126549, 9749, -12482},
    {128785, 10334, -12893}, // to Kynesgrove north-west
};
constexpr BattleGround::Box kAtKynesgroveFieldWays[] = {
    {31, 1, 32, 3}, {32, 2, 33, 4}, {32, 1, 33, 3}, {31, 2, 32, 3}, {32, 2, 32, 4}, {31, 2, 32, 3}, {31, 2, 32, 3}, {31, 2, 32, 4}, {30, 2, 32, 3},
    {31, 2, 32, 3},
};
constexpr BattleGround::Point kAtKynesgroveYard[] = {
    {133187, 12494, -12759}, {133266, 12165, -12622}, {133048, 11868, -12500}, {132945, 11411, -12420},
};
constexpr BattleGround::Point kAtKynesgrovePosts[] = {
    {134451, 8023, -11498}, {134208, 7784, -11466}, {133312, 12885, -12850}, {132880, 12704, -12864}, {135339, 11884, -12119},
    {135428, 10836, -12012}, {135630, 10818, -11904}, {134563, 11510, -12344}, {134090, 11525, -12423}, {132907, 13127, -12956},
    {133271, 12664, -12810}, {135871, 10715, -11878}, {132843, 10133, -12351}, {135484, 13523, -12091}, {132651, 11435, -12445},
    {134675, 10266, -12053}, {136098, 12631, -12038}, {133260, 8060, -11720}, {134933, 12810, -12136}, {132142, 11964, -12672},
    {133461, 16235, -12952}, {130261, 9728, -12300}, {137288, 8237, -10971}, {130581, 14187, -13335}, {132715, 7595, -11807}, {129792, 12075, -13142},
};
constexpr BattleGround::Point kAtKynesgroveGoals[] = {
    {132972, 12856, -12892}, {132934, 11495, -12444}, {132843, 10133, -12351}, {134661, 11313, -12286}, {134324, 11548, -12416},
    {134038, 8035, -11527}, {135944, 13316, -12055}, {135827, 10841, -11878},
};
constexpr BattleGround::Point kAtDarkwaterCrossingFields[] = {
    {117205, -28075, -9946}, {115129, -37549, -9345}, {112943, -35888, -9329}, {116414, -40029, -8444}, {116317, -30257, -9745}, {113024, -33493, -10171},
    {119168, -26581, -10026}, {114944, -32171, -9819}, {121536, -27051, -10033}, {113835, -30123, -9037},
};
constexpr BattleGround::Box kAtDarkwaterCrossingFieldWays[] = {
    {28, -9, 29, -7}, {28, -10, 29, -9}, {27, -9, 29, -9}, {28, -10, 29, -9}, {28, -9, 29, -8}, {27, -9, 29, -8}, {29, -9, 29, -7}, {28, -9, 29, -8}, {29, -9, 29, -7}, {27, -9, 29, -8},
};
constexpr BattleGround::Point kAtDarkwaterCrossingYard[] = {
    {119747, -33452, -9668}, {119520, -33195, -9636}, {119124, -33003, -9622}, {118936, -32697, -9572},
};
constexpr BattleGround::Point kAtDarkwaterCrossingPosts[] = {
    {119942, -34077, -9723}, {119760, -33762, -9687}, {123029, -34375, -9897}, {121638, -34175, -9794}, {121147, -33984, -9793}, {122348, -35090, -9931},
    {121898, -34685, -9919}, {119761, -33993, -9672}, {120135, -33943, -9758}, {121331, -34058, -9793}, {120560, -35545, -10004}, {120437, -32620, -9658},
    {121773, -32917, -9848}, {121707, -35840, -9995}, {119723, -35029, -9911}, {122650, -33301, -9862}, {120429, -34692, -9846}, {120977, -33128, -9793},
    {122512, -34019, -9875}, {120424, -33402, -9731}, {117436, -31602, -9564}, {119349, -38396, -10084}, {122368, -29931, -10165}, {116885, -34261, -10136},
    {122261, -38421, -10419}, {119850, -30120, -9813},
};
constexpr BattleGround::Point kAtDarkwaterCrossingGoals[] = {
    {119980, -33750, -9717}, {120437, -32620, -9658}, {120011, -35509, -10047}, {121548, -34388, -9840}, {122100, -34900, -9921}, {121253, -35538, -9984},
    {122650, -33301, -9862}, {121395, -33955, -9793},
};
constexpr BattleGround::Point kAtDragonBridgeFields[] = {
    {-97712, 76335, -12607}, {-98651, 88788, -11106}, {-98829, 74255, -12245}, {-95637, 77333, -12401}, {-100789, 75827, -12881}, {-95017, 79614, -12439},
};
constexpr BattleGround::Box kAtDragonBridgeFieldWays[] = {
    {-25, 18, -24, 20}, {-25, 19, -25, 21}, {-25, 18, -24, 20}, {-25, 18, -24, 20}, {-25, 18, -25, 20}, {-25, 18, -24, 20},
};
constexpr BattleGround::Point kAtDragonBridgeYard[] = {
    {-100757, 80583, -12445}, {-100313, 80147, -12319}, {-100106, 79737, -12206}, {-99649, 79352, -12166},
};
constexpr BattleGround::Point kAtDragonBridgePosts[] = {
    {-100044, 86752, -11587}, {-100390, 86715, -11618}, {-100651, 80896, -12509}, {-100385, 80481, -12369}, {-101444, 83597, -12067}, {-102527, 83388, -12068},
    {-102889, 83574, -12023}, {-101510, 82090, -12434}, {-101743, 81984, -12459}, {-101066, 81192, -12561}, {-100843, 80697, -12488}, {-102811, 83314, -12023},
    {-103370, 81095, -12542}, {-99813, 82672, -12144}, {-102154, 80683, -12531}, {-102797, 80770, -12533}, {-100265, 82221, -12240}, {-101076, 83076, -12060},
    {-102030, 83722, -12060}, {-101360, 84184, -12020}, {-98825, 84629, -11658}, {-103096, 85733, -11602}, {-104797, 79611, -12516}, {-103232, 78912, -12414},
    {-99664, 79162, -12163}, {-100825, 85537, -11815},
};
constexpr BattleGround::Point kAtDragonBridgeGoals[] = {
    {-100840, 80946, -12551}, {-102122, 81203, -12544}, {-99813, 82672, -12144}, {-101907, 82691, -12278}, {-101746, 82264, -12395}, {-100965, 83908, -11926},
    {-102021, 84637, -11925}, {-102811, 83314, -12023},
};
constexpr BattleGround::Point kAtKarthwastenFields[] = {
    {-127168, 40235, -6369}, {-126321, 37989, -7714}, {-127168, 40235, -6369}, {-126321, 37989, -7714}, {-126571, 42603, -6324},
};
constexpr BattleGround::Box kAtKarthwastenFieldWays[] = {
    {-33, 9, -32, 9}, {-33, 9, -31, 9}, {-33, 9, -32, 9}, {-33, 9, -31, 9}, {-33, 9, -31, 10},
};
constexpr BattleGround::Point kAtKarthwastenYard[] = {
    {-130142, 39070, -6534}, {-129540, 38774, -6649}, {-129166, 39418, -6759}, {-128745, 39652, -6767},
};
constexpr BattleGround::Point kAtKarthwastenPosts[] = {
    {-130283, 39096, -6505}, {-130142, 39070, -6534}, {-134347, 37821, -6005}, {-134266, 38828, -5884}, {-133588, 38614, -6117},
    {-133128, 38428, -6169}, {-130699, 38874, -6089}, {-130191, 39193, -6529}, {-133345, 39890, -5842}, {-133044, 37290, -6095},
    {-134326, 39790, -5856}, {-133135, 39174, -6023}, {-129702, 38989, -6633}, {-132585, 40001, -6003}, {-133952, 39595, -5935},
    {-135808, 34731, -5594}, {-129173, 40107, -6440}, {-137280, 37291, -5227}, {-133547, 34987, -6156}, {-131584, 35840, -6272},
    {-130496, 41365, -5666},
};
constexpr BattleGround::Point kAtKarthwastenGoals[] = {
    {-130142, 39070, -6534}, {-129557, 38720, -6633}, {-133847, 37575, -6028}, {-133588, 38614, -6117}, {-132307, 38563, -6211},
    {-134326, 39790, -5856}, {-132585, 40001, -6003}, {-134368, 38709, -5909},
};
constexpr BattleGround::Point kAtIvarsteadFields[] = {
    {81008, -72761, 11389}, {77260, -58759, 9942}, {82683, -70980, 11748}, {79394, -74438, 11548}, {84907, -67520, 10581}, {83318, -61735, 11076},
    {81098, -60429, 11920},
    {80591, -71091, 11138}, // to Ivarstead south-east
};
constexpr BattleGround::Box kAtIvarsteadFieldWays[] = {
    {18, -18, 19, -17}, {18, -17, 19, -15}, {18, -18, 20, -17}, {18, -19, 19, -17}, {18, -17, 20, -17}, {18, -17, 20, -16},
    {18, -17, 19, -15},
    {18, -18, 19, -17},
};
constexpr BattleGround::Point kAtIvarsteadYard[] = {
    {78805, -68011, 10967}, {79177, -68453, 10897}, {79391, -68585, 10870}, {79796, -69318, 10875},
};
constexpr BattleGround::Point kAtIvarsteadPosts[] = {
    {78784, -67797, 10985}, {78493, -67283, 10935}, {75825, -60655, 10535}, {76036, -60359, 10529}, {77120, -64021, 10857}, {76927, -65115, 10866},
    {76846, -65269, 10867}, {77585, -66492, 10846}, {77353, -65959, 10867}, {76599, -65665, 10921}, {79689, -65211, 10848}, {75985, -67496, 10824},
    {78714, -66225, 10973}, {76055, -64957, 10852}, {76893, -67130, 10824}, {76617, -68089, 10830}, {78955, -65237, 10976}, {79861, -65806, 10812},
    {77568, -65259, 10986}, {76118, -67030, 10846}, {79787, -62229, 11569}, {81771, -68117, 10857}, {78665, -70574, 11034}, {73109, -66944, 10691},
    {73472, -64341, 10503}, {81621, -64213, 10897},
};
constexpr BattleGround::Point kAtIvarsteadGoals[] = {
    {78685, -67560, 10966}, {76483, -65493, 10921}, {79832, -65662, 10826}, {77394, -65738, 10866}, {77533, -66178, 10859}, {77865, -64601, 10974},
    {76617, -68089, 10830}, {76637, -65062, 10855},
};
constexpr BattleGround::Point kAtShorsStoneFields[] = {
    {166627, -53789, 5833}, {168405, -55383, 6464}, {170315, -57008, 6971}, {163564, -68179, 8089}, {170805, -59278, 7143}, {165856, -68660, 8126},
    {170123, -61722, 7469}, {168735, -64409, 7787}, {168202, -66806, 7897}, {171093, -64491, 7508},
};
constexpr BattleGround::Box kAtShorsStoneFieldWays[] = {
    {39, -15, 40, -14}, {39, -15, 41, -14}, {39, -15, 41, -14}, {39, -17, 40, -15}, {39, -15, 41, -15}, {39, -17, 40, -15}, {39, -16, 41, -15}, {39, -16, 41, -15}, {39, -17, 41, -15}, {39, -16, 41, -15},
};
constexpr BattleGround::Point kAtShorsStoneYard[] = {
    {165056, -58368, 6510}, {164949, -57963, 6402}, {164928, -57557, 6313}, {165281, -56974, 6273},
};
constexpr BattleGround::Point kAtShorsStonePosts[] = {
    {163013, -63543, 7665}, {162992, -63954, 7749}, {165056, -58368, 6510}, {164628, -58618, 6602}, {163496, -61214, 7210}, {162235, -60942, 7437},
    {162393, -61218, 7456}, {163470, -60757, 7131}, {163662, -60714, 7094}, {165106, -58926, 6666}, {164594, -58827, 6663}, {161731, -58896, 7125},
    {165803, -61824, 7160}, {165760, -60309, 6909}, {163285, -57643, 7016}, {164969, -62717, 7655}, {162105, -59897, 7152}, {164386, -61203, 7345},
    {163327, -62483, 7390}, {164437, -59947, 6868}, {167652, -58496, 6872}, {164718, -55991, 6364}, {168101, -60587, 7226}, {166741, -63573, 7616},
    {164747, -64812, 7955}, {166086, -56975, 6348},
};
constexpr BattleGround::Point kAtShorsStoneGoals[] = {
    {164907, -58645, 6592}, {166123, -60800, 7047}, {163211, -59574, 7076}, {162116, -60096, 7163}, {163619, -61046, 7168}, {163993, -61857, 7333},
    {163285, -57643, 7016}, {162393, -61218, 7456},
};
constexpr BattleGround::Point kAtStonehillsFields[] = {
    {-13306, 59705, -11674}, {-2645, 69898, -11626}, {-5056, 69888, -11619}, {-15264, 61173, -11140}, {-12096, 57686, -11643}, {-14293, 66539, -11855},
    {-8448, 71275, -11549}, {-12840, 68986, -12033}, {-14827, 63979, -11502}, {-10893, 70483, -11923},
};
constexpr BattleGround::Box kAtStonehillsFieldWays[] = {
    {-4, 14, -2, 15}, {-3, 15, -1, 17}, {-3, 15, -2, 17}, {-4, 14, -2, 15}, {-3, 14, -2, 15}, {-4, 15, -2, 16}, {-3, 15, -2, 17}, {-4, 15, -2, 16}, {-4, 15, -2, 15}, {-3, 15, -2, 17},
};
constexpr BattleGround::Point kAtStonehillsYard[] = {
    {-9340, 64426, -11598}, {-9537, 64154, -11582}, {-9614, 63644, -11591}, {-9953, 63024, -11590},
};
constexpr BattleGround::Point kAtStonehillsPosts[] = {
    {-8107, 66096, -11625}, {-7744, 65963, -11616}, {-8815, 64472, -11580}, {-9020, 64319, -11580}, {-7317, 64213, -11473}, {-6509, 63505, -11157},
    {-6348, 63701, -11162}, {-7275, 64000, -11440}, {-7615, 63967, -11454}, {-8651, 64773, -11583}, {-9036, 65017, -11583}, {-6225, 63582, -11152},
    {-8529, 62383, -11350}, {-5864, 65061, -11406}, {-9256, 63123, -11529}, {-7329, 62571, -11336}, {-6656, 65792, -11548}, {-7547, 63252, -11387},
    {-6933, 64811, -11548}, {-8030, 64502, -11559}, {-4901, 62959, -11035}, {-12032, 64121, -11661}, {-10625, 67268, -11724}, {-9216, 59733, -10629},
    {-7147, 68501, -11500}, {-11307, 61652, -11559},
};
constexpr BattleGround::Point kAtStonehillsGoals[] = {
    {-8933, 64669, -11579}, {-9100, 62698, -11475}, {-7184, 66018, -11586}, {-7108, 64052, -11440}, {-7420, 63730, -11414}, {-6943, 62436, -11250},
    {-5864, 65061, -11406}, {-6225, 63582, -11152},
};
constexpr BattleGround::Point kAtTheFarmOnTheOpenGrassFields[] = {
    {13867, 1216, -4508}, {18176, 811, -4031}, {9643, 2133, -5012}, {5931, 4885, -5265}, {4587, 10005, -5547}, {5461, 14293, -5102}, {24939, 10240, -4629},
    {23680, 6229, -3992}, {24811, 14527, -3787}, {7067, 18318, -3840},
};
constexpr BattleGround::Box kAtTheFarmOnTheOpenGrassFieldWays[] = {
    {3, 0, 3, 1}, {3, 0, 4, 1}, {2, 0, 3, 1}, {1, 0, 3, 1}, {1, 1, 3, 2}, {1, 1, 3, 3}, {3, 1, 6, 2},
    {3, 1, 5, 2}, {3, 1, 6, 3}, {1, 1, 3, 4},
};
constexpr BattleGround::Point kAtTheFarmOnTheOpenGrassYard[] = {
    {14635, 4523, -4475}, {14593, 4139, -4405}, {14677, 3669, -4427}, {14926, 3046, -4375},
};
constexpr BattleGround::Point kAtTheFarmOnTheOpenGrassPosts[] = { // town70: along the roads, both sides alike
    {14434, 4800, -4572},
    {14934, 4800, -4458},
    {10200, 14134, -4847},
    {19168, 14134, -4041},
    {8600, 5774, -5080},
    {20768, 5774, -4566},
    {12600, 10754, -4875},
    {16768, 10754, -4376},
    {12400, 17554, -4569},
    {16968, 17554, -4620},
    {8800, 10314, -5052},
    {20568, 10314, -4268},
    {11600, 5774, -4656},
    {17768, 5774, -4328},
    {12382, 14900, -4958},
    {16986, 14900, -4042},
    {13364, 12600, -4769},
    {16004, 12600, -4391},
    {13200, 5774, -4520},
    {16168, 5774, -4506},
    {10100, 5394, -5011},
    {19268, 5394, -4462},
    {13900, 17214, -5009},
    {15468, 17214, -4914},
    {10200, 10754, -5104},
    {19168, 10754, -4325},
};
constexpr BattleGround::Point kAtTheFarmOnTheOpenGrassGoals[] = {
    {14684, 4900, -4545}, {15480, 5811, -4520}, {15267, 6568, -4530}, {15301, 8123, -4496}, {14684, 7640, -4496}, {13355, 7467, -4472}, {17664, 7381, -4355},
    {14684, 10560, -4448},
};
constexpr BattleGround::Point kAtAngasMillFields[] = {
    {104963, 27329, -9764}, {104725, 33749, -9792}, {104896, 31275, -10380}, {116775, 29233, -12783}, {115357, 33724, -12330}, {105365, 29013, -10305},
    {106581, 36992, -9819}, {116907, 31936, -13032}, {118208, 33835, -13101},
};
constexpr BattleGround::Box kAtAngasMillFieldWays[] = {
    {25, 6, 26, 7}, {25, 7, 26, 8}, {25, 7, 26, 7}, {26, 7, 28, 7}, {26, 7, 28, 8}, {25, 7, 26, 7},
    {25, 7, 26, 9}, {26, 7, 28, 8}, {26, 7, 28, 8},
};
constexpr BattleGround::Point kAtAngasMillYard[] = {
    {107637, 32217, -10856}, {107294, 32042, -10726}, {106778, 31881, -10482}, {106475, 31339, -10370},
};
constexpr BattleGround::Point kAtAngasMillPosts[] = {
    {108194, 32535, -11086}, {108269, 32107, -11143}, {112804, 33057, -11997}, {113026, 32888, -12012}, {110887, 31463, -11888}, {111642, 32342, -11879},
    {112128, 32795, -11920}, {107931, 32563, -10958}, {107912, 31986, -10968}, {109611, 32597, -11547}, {109333, 30357, -12016}, {109361, 31521, -11577},
    {110130, 30787, -11879}, {110443, 32256, -11667}, {108523, 33280, -11330}, {110827, 30592, -12033}, {107794, 33234, -10844}, {108725, 31661, -11327},
    {108736, 30507, -11980}, {111018, 32048, -11782}, {111032, 36806, -10880}, {108075, 36437, -10485}, {113454, 29454, -11932}, {106048, 30101, -10392},
    {105395, 32403, -10156}, {110469, 28629, -11676},
};
constexpr BattleGround::Point kAtAngasMillGoals[] = {
    {108034, 32308, -11017}, {108736, 30507, -11980}, {110827, 30592, -12033}, {110375, 32057, -11680}, {109940, 31937, -11609}, {109342, 32864, -11477},
    {111673, 32992, -11876}, {111916, 32535, -11903},
};
constexpr BattleGround::Point kAtBattleBornFarmFields[] = {
    {37369, 1157, -4546}, {34534, -12501, -4483}, {29867, -8960, -4072}, {39702, 1664, -4270}, {35540, 2645, -4120}, {42226, -3702, -5074},
    {40756, -1519, -4565},
};
constexpr BattleGround::Box kAtBattleBornFarmFieldWays[] = {
    {8, -2, 9, 0}, {8, -4, 8, -2}, {7, -3, 8, -2}, {8, -2, 9, 0}, {8, -2, 8, 0}, {8, -2, 10, -1},
    {8, -2, 9, -1},
};
constexpr BattleGround::Point kAtBattleBornFarmYard[] = {
    {35902, -5325, -4501}, {36070, -4861, -4505}, {35801, -4457, -4470}, {35853, -3856, -4475},
};
constexpr BattleGround::Point kAtBattleBornFarmPosts[] = {
    {36074, -2560, -4465}, {36162, -3082, -4455}, {35894, -6138, -4500}, {35851, -5861, -4489}, {34645, -4480, -4349}, {34469, -5028, -4336}, {33925, -5291, -4298},
    {35859, -5474, -4491}, {35684, -5903, -4480}, {34258, -4909, -4309}, {34200, -6578, -4298}, {35947, -4245, -4482}, {35136, -6805, -4356}, {34903, -5649, -4372},
    {36587, -5477, -4464}, {33752, -5982, -4291}, {36070, -4861, -4505}, {35101, -4875, -4382}, {34357, -5823, -4326}, {35225, -6173, -4406}, {39609, -4582, -4754},
    {33044, -1710, -3870}, {30891, -7232, -3924}, {33813, -9621, -4297}, {37568, -8619, -4725}, {31509, -4821, -3654},
};
constexpr BattleGround::Point kAtBattleBornFarmGoals[] = {
    {36032, -5760, -4501}, {36070, -4861, -4505}, {33984, -6208, -4295}, {34969, -5905, -4383}, {34902, -6712, -4326}, {35434, -4181, -4416}, {34581, -4309, -4344},
    {34191, -5054, -4316},
};
constexpr BattleGround::Point kAtBrandyMugFarmFields[] = {
    {129256, 25619, -13354}, {136107, 18368, -12091}, {143312, 29069, -13181}, {132288, 20096, -13497}, {133136, 17639, -13158}, {135013, 31786, -12563},
};
constexpr BattleGround::Box kAtBrandyMugFarmFieldWays[] = {
    {31, 5, 33, 6}, {32, 4, 33, 6}, {32, 5, 34, 7}, {32, 4, 33, 6}, {32, 4, 33, 6}, {32, 5, 33, 7},
};
constexpr BattleGround::Point kAtBrandyMugFarmYard[] = {
    {134782, 24491, -12966}, {134528, 24384, -13018}, {133888, 24747, -13021}, {133397, 24661, -13194},
};
constexpr BattleGround::Point kAtBrandyMugFarmPosts[] = {
    {137327, 23133, -12378}, {137263, 22965, -12389}, {135236, 27214, -12565}, {135019, 26784, -12572}, {140945, 26390, -12946}, {140646, 26684, -13024},
    {136844, 26081, -12797}, {139760, 26242, -12895}, {140052, 26126, -12918}, {134954, 24491, -12953}, {134930, 23871, -12956}, {139853, 25773, -12847},
    {139099, 24018, -12409}, {138294, 27222, -12926}, {138731, 22443, -11688}, {138222, 25281, -12773}, {136689, 24432, -12765}, {136983, 27610, -12781},
    {135996, 22991, -12563}, {135909, 25386, -12768}, {136918, 20715, -11717}, {133089, 25358, -13279}, {134464, 21845, -12469}, {140992, 23957, -12237},
    {139883, 28267, -13341}, {135043, 28890, -12563},
};
constexpr BattleGround::Point kAtBrandyMugFarmGoals[] = {
    {135104, 24192, -12953}, {136627, 23161, -12544}, {135977, 26700, -12448}, {138105, 25692, -12816}, {137442, 25252, -12773}, {138112, 22144, -11707},
    {139099, 24018, -12409}, {139806, 25941, -12875},
};
constexpr BattleGround::Point kAtChillfurrowFarmFields[] = {
    {24280, -15572, -4600}, {26577, -16882, -4440}, {22126, -14374, -4612}, {34318, -17120, -4343}, {33304, -19363, -3903}, {27883, -18821, -4010},
    {32384, -5461, -4169}, {30955, -19563, -4048}, {25086, -18699, -3931},
};
constexpr BattleGround::Box kAtChillfurrowFarmFieldWays[] = {
    {5, -4, 7, -3}, {6, -5, 7, -3}, {5, -4, 7, -3}, {7, -5, 8, -3}, {7, -5, 8, -3}, {6, -5, 7, -3},
    {7, -4, 7, -2}, {6, -5, 7, -3}, {6, -5, 7, -3},
};
constexpr BattleGround::Point kAtChillfurrowFarmYard[] = {
    {28608, -13697, -4407}, {28267, -13909, -4420}, {27605, -14016, -4424}, {27115, -14059, -4492},
};
constexpr BattleGround::Point kAtChillfurrowFarmPosts[] = {
    {31233, -9017, -4059}, {31531, -8704, -4113}, {32128, -12565, -4320}, {32128, -12928, -4340}, {31147, -10368, -4126}, {31139, -9923, -4072},
    {31560, -10070, -4104}, {28800, -13719, -4404}, {29013, -13205, -4357}, {31326, -10070, -4107}, {27861, -10581, -4097}, {30358, -11999, -4260},
    {29376, -9707, -4121}, {30549, -13589, -4368}, {27520, -12032, -4296}, {29291, -11115, -4153}, {32299, -11136, -4213}, {27904, -13099, -4309},
    {31366, -11588, -4230}, {31147, -12715, -4294}, {30043, -16341, -4480}, {32469, -15445, -4640}, {27392, -8171, -3573}, {34534, -12501, -4483},
    {34304, -10005, -4383}, {27584, -15531, -4673},
};
constexpr BattleGround::Point kAtChillfurrowFarmGoals[] = {
    {28843, -13419, -4379}, {30357, -12715, -4305}, {27520, -12032, -4296}, {29333, -10453, -4172}, {29355, -11051, -4169}, {31915, -13291, -4378},
    {32469, -11392, -4283}, {31326, -10070, -4107},
};
constexpr BattleGround::Point kAtDushnikhYalFields[] = {
    {-140080, -16676, -1974}, {-139998, -29029, -166}, {-149133, -18796, -2589}, {-147733, -16789, -995}, {-141803, -15083, -1320}, {-137685, -16896, -1629},
    {-137792, -28309, -263}, {-145493, -15403, -1005}, {-150592, -23744, -692},
};
constexpr BattleGround::Box kAtDushnikhYalFieldWays[] = {
    {-36, -6, -35, -5}, {-36, -8, -35, -6}, {-37, -6, -35, -5}, {-37, -6, -35, -5}, {-36, -6, -35, -4}, {-36, -6, -34, -5}, {-36, -7, -34, -6}, {-36, -6, -35, -4}, {-37, -6, -35, -5},
};
constexpr BattleGround::Point kAtDushnikhYalYard[] = {
    {-142902, -20972, -1294}, {-142574, -20637, -1338}, {-142114, -20373, -1372}, {-141641, -19662, -1426},
};
constexpr BattleGround::Point kAtDushnikhYalPosts[] = {
    {-143286, -24354, -1033}, {-143148, -23753, -1073}, {-147020, -21195, -1556}, {-147182, -20833, -1617}, {-145237, -22359, -1029}, {-145081, -23159, -1052},
    {-145456, -22800, -1053}, {-143534, -22678, -1169}, {-143511, -23006, -1119}, {-143024, -21761, -1277}, {-142694, -21427, -1296}, {-145317, -23098, -1050},
    {-144384, -25805, -343}, {-144414, -20650, -1213}, {-142357, -22699, -1085}, {-145792, -21657, -1292}, {-143697, -21231, -1166}, {-144391, -22738, -1042},
    {-143920, -22034, -1100}, {-144510, -23606, -1060}, {-142208, -18389, -1432}, {-145813, -18219, -1228}, {-140117, -20160, -1032}, {-141747, -26352, -595},
    {-148373, -23275, -1155}, {-144064, -18475, -1195},
};
constexpr BattleGround::Point kAtDushnikhYalGoals[] = {
    {-143014, -21442, -1274}, {-144963, -20911, -1193}, {-142528, -23531, -925}, {-144362, -22939, -1047}, {-143785, -22837, -1105}, {-143682, -24383, -1027},
    {-145792, -21657, -1292}, {-145385, -23105, -1048},
};
constexpr BattleGround::Point kAtGloomboundMineFields[] = {
    {153643, 11968, -5857}, {154072, 12459, -5570}, {154072, 12459, -5570}, {156053, 13899, -4618}, {154923, 9109, -5230}, {156744, 8531, -4681},
    {154072, 12459, -5570}, {156053, 13899, -4618}, {157560, -1808, -5841}, {159957, -1536, -5264},
};
constexpr BattleGround::Box kAtGloomboundMineFieldWays[] = {
    {37, 1, 38, 3}, {37, 1, 38, 3}, {37, 1, 38, 3}, {38, 1, 38, 3}, {37, 1, 38, 2}, {38, 1, 38, 2}, {37, 1, 38, 3}, {38, 1, 38, 3}, {37, -1, 38, 3}, {37, -1, 39, 3},
};
constexpr BattleGround::Point kAtGloomboundMineYard[] = {
    {157866, 6622, -4747}, {157616, 7109, -4805}, {157295, 7569, -4734}, {157147, 8014, -4644},
};
constexpr BattleGround::Point kAtGloomboundMinePosts[] = {
    {157954, 6294, -4644}, {158090, 6175, -4567}, {159899, 4736, -3757}, {159885, 5200, -3718}, {159566, 4689, -3782}, {157866, 6622, -4747}, {159921, 5009, -3732},
    {157919, 4326, -4373}, {159668, 6277, -3640}, {158900, 5663, -4175}, {158121, 4947, -4268}, {160158, 5898, -3499}, {158483, 5425, -4322}, {159613, 5583, -3681},
    {159073, 6080, -3997}, {159392, 5085, -3740}, {157660, 9955, -4480}, {156071, 9124, -4701}, {158433, 8904, -4069}, {156953, 8395, -4664},
};
constexpr BattleGround::Point kAtGloomboundMineGoals[] = {
    {157954, 6294, -4644}, {158483, 5425, -4322}, {158121, 4947, -4268}, {159780, 6213, -3595}, {159427, 5997, -3817}, {157919, 4326, -4373}, {159392, 5085, -3740},
    {159914, 4919, -3738},
};
constexpr BattleGround::Point kAtGoldenglowEstateFields[] = {
    {157899, -102180, 10676}, {156544, -104853, 10592}, {157899, -102180, 10676}, {157099, -105045, 10563}, {154475, -105237, 10596}, {158696, -102510, 10715},
    {156709, -100889, 10708}, {153131, -100267, 10815}, {157440, -105173, 10560},
};
constexpr BattleGround::Box kAtGoldenglowEstateFieldWays[] = {
    {37, -25, 38, -24}, {37, -26, 38, -24}, {37, -25, 38, -24}, {37, -26, 38, -24}, {37, -26, 38, -24}, {37, -26, 38, -24},
    {37, -25, 38, -24}, {37, -25, 37, -24}, {37, -26, 38, -24},
};
constexpr BattleGround::Point kAtGoldenglowEstateYard[] = {
    {153943, -98207, 10779}, {153776, -98453, 10797}, {153972, -98906, 10820}, {154314, -99353, 10840},
};
constexpr BattleGround::Point kAtGoldenglowEstatePosts[] = {
    {158108, -95958, 11003}, {158059, -96131, 11003}, {153416, -98037, 10780}, {153595, -97688, 10785}, {155413, -95957, 11058}, {155223, -95348, 11005},
    {155580, -94847, 11045}, {153756, -98172, 10773}, {154027, -97941, 10738}, {157527, -94531, 11030}, {157935, -95079, 11009}, {155748, -95178, 11038},
    {153306, -95761, 10751}, {156629, -96811, 10813}, {154087, -94567, 10812}, {155243, -97216, 11019}, {154385, -96455, 10795}, {152914, -97401, 10804},
    {153884, -95277, 10765}, {154902, -94695, 10936}, {156576, -100478, 10716}, {150528, -98475, 11039}, {152279, -100080, 10925}, {154229, -99972, 10833},
    {157999, -99439, 10938}, {156624, -99104, 10790},
};
constexpr BattleGround::Point kAtGoldenglowEstateGoals[] = {
    {153737, -97873, 10768}, {152914, -97401, 10804}, {155543, -96985, 10908}, {153673, -96090, 10747}, {154645, -96491, 10813}, {154087, -94567, 10812},
    {156629, -96811, 10813}, {155410, -95113, 11004},
};
constexpr BattleGround::Point kAtHalfMoonMillFields[] = {
    {-39607, -63550, 521}, {-49959, -55072, 1321}, {-49835, -61333, 327}, {-51648, -62827, 147}, {-48722, -63591, 448}, {-40544, -65736, 469},
    {-51452, -59157, 1193}, {-44803, -65219, 166}, {-50073, -52085, 1533}, {-37968, -61813, 978},
};
constexpr BattleGround::Box kAtHalfMoonMillFieldWays[] = {
    {-11, -16, -10, -15}, {-13, -15, -11, -14}, {-13, -15, -11, -15}, {-13, -16, -11, -15}, {-12, -16, -11, -15}, {-11, -17, -10, -15}, {-13, -15, -11, -15}, {-12, -16, -11, -15}, {-13, -15, -11, -13}, {-11, -16, -10, -15},
};
constexpr BattleGround::Point kAtHalfMoonMillYard[] = {
    {-44822, -59216, 860}, {-44331, -59373, 896}, {-43932, -59722, 936}, {-43015, -60152, 952},
};
constexpr BattleGround::Point kAtHalfMoonMillPosts[] = {
    {-44822, -59216, 860}, {-44867, -58705, 917}, {-42170, -60766, 839}, {-42586, -60519, 891}, {-43054, -58001, 760}, {-44189, -57511, 955}, {-43778, -57886, 888},
    {-44643, -58747, 918}, {-44431, -58858, 897}, {-44149, -57778, 941}, {-45244, -57730, 1100}, {-43583, -59229, 720}, {-43695, -58494, 875}, {-44519, -58238, 933},
    {-45311, -58896, 879}, {-44013, -59013, 867}, {-42539, -54144, 576}, {-48952, -57876, 1502}, {-46741, -62272, 702}, {-45953, -54410, 1251},
    {-43978, -62807, 946}, {-40405, -57877, 733},
};
constexpr BattleGround::Point kAtHalfMoonMillGoals[] = {
    {-44780, -58965, 882}, {-45244, -57730, 1100}, {-43583, -59229, 720}, {-44329, -57957, 946}, {-44458, -58129, 943}, {-43695, -58494, 875}, {-43195, -58070, 792},
    {-43975, -57691, 924},
};
constexpr BattleGround::Point kAtHeartwoodMillFields[] = {
    {124972, -96305, 10958}, {127349, -91111, 10868}, {123378, -94609, 11064}, {126208, -98389, 10988}, {127381, -88723, 10911}, {138780, -94562, 11004},
    {125844, -94065, 11005}, {135680, -100958, 10715}, {133906, -103383, 10957}, {136988, -91776, 10696},
};
constexpr BattleGround::Box kAtHeartwoodMillFieldWays[] = {
    {30, -24, 32, -24}, {31, -24, 32, -23}, {30, -24, 32, -24}, {30, -25, 32, -24}, {31, -24, 32, -22}, {31, -24, 33, -24}, {30, -24, 32, -23}, {31, -25, 33, -24}, {31, -26, 32, -24}, {31, -24, 33, -23},
};
constexpr BattleGround::Point kAtHeartwoodMillYard[] = {
    {130285, -95469, 10907}, {129820, -95637, 10929}, {129417, -95775, 10912}, {128721, -95670, 10928},
};
constexpr BattleGround::Point kAtHeartwoodMillPosts[] = {
    {130516, -95404, 10904}, {130921, -95609, 10887}, {133829, -97366, 10636}, {133574, -97581, 10642}, {133374, -95613, 10714}, {133080, -96512, 10706},
    {132888, -96576, 10718}, {130744, -95082, 10942}, {130496, -95121, 10947}, {132989, -96244, 10712}, {131167, -97334, 11059}, {132224, -94254, 10821},
    {132249, -95400, 10785}, {131648, -96320, 10879}, {132152, -97475, 10884}, {130541, -96521, 11060}, {133099, -94702, 10813}, {131558, -94909, 10954},
    {132032, -96832, 10807}, {132734, -97229, 10721}, {129766, -91813, 10933}, {127406, -96186, 10953}, {133689, -91598, 10582}, {130911, -100275, 10997},
    {128841, -98684, 11047}, {127800, -93690, 10957},
};
constexpr BattleGround::Point kAtHeartwoodMillGoals[] = {
    {130764, -95365, 10899}, {130541, -96521, 11060}, {131648, -96320, 10879}, {132493, -95537, 10758}, {132026, -95124, 10824}, {131167, -97334, 11059},
    {133291, -94872, 10791}, {132989, -96244, 10712},
};
constexpr BattleGround::Point kAtHlaaluFarmFields[] = {
    {141764, 27674, -13137}, {151904, 36588, -13073}, {140416, 29589, -13711}, {144107, 26965, -12077}, {151251, 38860, -13261}, {148718, 39196, -13931},
    {153963, 35413, -12793},
};
constexpr BattleGround::Box kAtHlaaluFarmFieldWays[] = {
    {34, 6, 35, 8}, {35, 8, 37, 8}, {34, 7, 35, 8}, {35, 6, 35, 8}, {35, 8, 36, 9}, {35, 8, 36, 9},
    {35, 8, 37, 8},
};
constexpr BattleGround::Point kAtHlaaluFarmYard[] = {
    {145469, 32845, -13575}, {145305, 32528, -13519}, {145089, 32073, -13411}, {144765, 31608, -13371},
};
constexpr BattleGround::Point kAtHlaaluFarmPosts[] = {
    {145306, 33477, -13640}, {145497, 33481, -13668}, {147791, 35319, -13599}, {147647, 35794, -13617}, {146987, 34197, -13677}, {146374, 33961, -13681},
    {146799, 33957, -13688}, {145082, 32926, -13573}, {145521, 32989, -13612}, {146631, 34101, -13689}, {145416, 34574, -13804}, {147005, 32939, -13604},
    {146258, 32576, -13542}, {144853, 34069, -13840}, {146020, 34914, -13694}, {145758, 34047, -13696}, {146263, 33181, -13607}, {144789, 33550, -13627},
    {146703, 34616, -13686}, {146156, 34459, -13683}, {144011, 29551, -13195}, {150315, 32427, -12784}, {141739, 31957, -13977}, {147221, 29589, -12675},
    {143787, 37248, -14014}, {146581, 37824, -13993},
};
constexpr BattleGround::Point kAtHlaaluFarmGoals[] = {
    {145282, 33163, -13620}, {144704, 33607, -13680}, {146334, 32515, -13545}, {145416, 34574, -13804}, {145472, 34347, -13728}, {146076, 33475, -13648},
    {147005, 32939, -13604}, {146631, 34101, -13689},
};
constexpr BattleGround::Point kAtHollyfrostFarmFields[] = {
    {144038, 30966, -13343}, {142933, 33195, -13994}, {155989, 37504, -12083}, {152837, 41823, -13630}, {155837, 35129, -12336}, {154453, 39979, -12694},
};
constexpr BattleGround::Box kAtHollyfrostFarmFieldWays[] = {
    {35, 7, 36, 8}, {34, 8, 36, 8}, {36, 8, 38, 9}, {36, 8, 37, 10}, {36, 8, 38, 8}, {36, 8, 37, 9},
};
constexpr BattleGround::Point kAtHollyfrostFarmYard[] = {
    {147940, 35856, -13570}, {147627, 35521, -13622}, {147037, 35367, -13681}, {146892, 34936, -13674},
};
constexpr BattleGround::Point kAtHollyfrostFarmPosts[] = {
    {148559, 35706, -13406}, {148498, 36198, -13426}, {151989, 36519, -13069}, {151852, 36957, -13078}, {149738, 36091, -13219}, {149371, 35939, -13247},
    {149615, 36262, -13225}, {148394, 35600, -13447}, {148580, 36041, -13402}, {149706, 35761, -13235}, {149112, 34904, -13313}, {148823, 36992, -13395},
    {148369, 34935, -13414}, {149020, 36428, -13336}, {147875, 35758, -13582}, {149808, 36720, -13244}, {149160, 35529, -13271}, {148120, 36400, -13525},
    {149395, 36641, -13286}, {150441, 31558, -12482}, {144704, 34304, -13976}, {150385, 40071, -13790}, {147264, 31744, -13563}, {153099, 33822, -12643},
    {145536, 36587, -14064},
};
constexpr BattleGround::Point kAtHollyfrostFarmGoals[] = {
    {148334, 35932, -13465}, {148369, 34935, -13414}, {148823, 36992, -13395}, {149170, 36064, -13292}, {149034, 35815, -13304}, {149808, 36720, -13244},
    {146877, 33867, -13679}, {149686, 35875, -13231},
};
constexpr BattleGround::Point kAtKatlasFarmFields[] = {
    {-67748, 98012, -12832}, {-71454, 102050, -9982}, {-67969, 98170, -12804}, {-71009, 101597, -9906}, {-80000, 99477, -9914}, {-82549, 99399, -9960},
    {-82304, 97067, -10711},
};
constexpr BattleGround::Box kAtKatlasFarmFieldWays[] = {
    {-19, 23, -17, 23}, {-19, 23, -18, 24}, {-19, 23, -17, 23}, {-19, 23, -18, 24}, {-20, 23, -18, 24}, {-21, 23, -18, 24}, {-21, 23, -18, 24},
};
constexpr BattleGround::Point kAtKatlasFarmYard[] = {
    {-72619, 96275, -11600}, {-72330, 96304, -11670}, {-71984, 96610, -11800}, {-71409, 97015, -11938},
};
constexpr BattleGround::Point kAtKatlasFarmPosts[] = {
    {-73115, 95869, -11512}, {-72910, 95932, -11516}, {-74386, 96144, -11498}, {-75774, 96556, -11453}, {-75264, 96673, -11453}, {-73191, 96415, -11525},
    {-73372, 96136, -11539}, {-74833, 97069, -11448}, {-75455, 96679, -11456}, {-74155, 94784, -11809}, {-73048, 97625, -11424}, {-74347, 98133, -11416},
    {-75216, 95343, -11481}, {-72640, 97000, -11545}, {-73969, 95544, -11566}, {-75007, 97894, -11387}, {-75860, 97218, -11425}, {-72599, 96426, -11601},
    {-74474, 95243, -11550}, {-74458, 96759, -11495}, {-72529, 100657, -10609}, {-69794, 97020, -12474}, {-71552, 93504, -12909}, {-77262, 99486, -10319},
    {-77653, 94592, -12035}, {-71067, 95491, -12215},
};
constexpr BattleGround::Point kAtKatlasFarmGoals[] = {
    {-73066, 96138, -11545}, {-73048, 97625, -11424}, {-74155, 94784, -11809}, {-74794, 96355, -11474}, {-74479, 96262, -11489}, {-75039, 97228, -11374},
    {-75455, 96349, -11410}, {-75549, 96760, -11456},
};
constexpr BattleGround::Point kAtLeftHandMineFields[] = {
    {-161127, 6830, -5199}, {-168251, 6643, -4093}, {-157590, 3267, -5066}, {-159861, 4832, -5182}, {-163285, 7851, -4568}, {-159061, 1269, -5318},
    {-170616, 5884, -4037},
};
constexpr BattleGround::Box kAtLeftHandMineFieldWays[] = {
    {-41, 0, -40, 1}, {-42, 0, -41, 1}, {-41, 0, -39, 0}, {-41, 0, -40, 1}, {-41, 0, -40, 1}, {-41, 0, -39, 0}, {-42, 0, -41, 1},
};
constexpr BattleGround::Point kAtLeftHandMineYard[] = {
    {-165013, 2645, -4513}, {-165077, 3140, -4510}, {-165210, 3532, -4524}, {-164588, 3799, -4550},
};
constexpr BattleGround::Point kAtLeftHandMinePosts[] = {
    {-165154, 2275, -4512}, {-165056, 2752, -4513}, {-164972, 708, -4510}, {-166161, -531, -4314}, {-165612, -238, -4455}, {-164757, 2027, -4469},
    {-164651, 2219, -4447}, {-165986, 304, -4447}, {-165118, 527, -4515}, {-166018, -664, -4314}, {-163605, 1088, -4488}, {-165594, 1426, -4511},
    {-163925, 1882, -4446}, {-164245, 1280, -4459}, {-164867, 1469, -4511}, {-165568, 853, -4481}, {-163691, 555, -4429}, {-166508, -199, -4319},
    {-165248, 1749, -4528}, {-163002, 4860, -4547}, {-166444, 5343, -4367}, {-161003, 2112, -5275}, {-161707, 405, -5300}, {-164779, 4576, -4512},
    {-162517, 3179, -5108},
};
constexpr BattleGround::Point kAtLeftHandMineGoals[] = {
    {-164963, 2250, -4494}, {-163712, 1579, -4450}, {-166018, 669, -4383}, {-165635, 576, -4479}, {-164972, 708, -4510}, {-165639, -620, -4337},
    {-166296, -1857, -4223}, {-165952, -306, -4401},
};
constexpr BattleGround::Point kAtLoreiusFarmFields[] = {
    {40286, 28295, -8140}, {33487, 18027, -6703}, {39787, 26048, -7577}, {29671, 31517, -6395}, {36651, 19712, -6907}, {39748, 30808, -8478}, {39492, 21249, -6843},
    {36011, 32256, -7917}, {32320, 31531, -7096}, {31125, 18539, -5725},
};
constexpr BattleGround::Box kAtLoreiusFarmFieldWays[] = {
    {8, 6, 9, 6}, {8, 4, 8, 6}, {8, 6, 9, 6}, {7, 6, 8, 7}, {8, 4, 8, 6}, {8, 6, 9, 7}, {8, 5, 9, 6}, {8, 6, 8, 7}, {7, 6, 8, 7}, {7, 4, 8, 6},
};
constexpr BattleGround::Point kAtLoreiusFarmYard[] = {
    {35450, 25512, -7461}, {35819, 25451, -7511}, {36309, 25344, -7513}, {36907, 25536, -7549},
};
constexpr BattleGround::Point kAtLoreiusFarmPosts[] = {
    {35435, 25365, -7464}, {35243, 25088, -7385}, {32210, 26619, -6689}, {32189, 25368, -6657}, {31767, 25699, -6627}, {34816, 25408, -7314}, {34987, 24939, -7345},
    {31591, 25514, -6592}, {33344, 23488, -6757}, {34247, 27325, -6964}, {33579, 26091, -6897}, {33344, 24789, -6776}, {32192, 24000, -6602}, {34475, 23872, -7122},
    {35200, 26420, -7371}, {33166, 27046, -6793}, {34389, 26197, -7083}, {32939, 25685, -6765}, {34219, 24981, -7104}, {33835, 26773, -6906}, {31275, 29376, -6640},
    {36053, 21589, -7141}, {29376, 23893, -5712}, {38148, 25207, -7570}, {36971, 28437, -7553}, {31936, 21205, -6368},
};
constexpr BattleGround::Point kAtLoreiusFarmGoals[] = {
    {35072, 25237, -7373}, {34347, 23744, -7100}, {34546, 27175, -7059}, {33130, 24747, -6768}, {33685, 26005, -6915}, {33216, 27200, -6792}, {31751, 25391, -6586},
    {32046, 25621, -6654},
};
constexpr BattleGround::Point kAtMerryfairFarmFields[] = {
    {173622, -89623, 10707}, {173002, -86809, 10031}, {171520, -92416, 10767}, {160590, -86330, 11105}, {158549, -87701, 10683}, {174446, -84678, 9369},
    {161472, -84181, 12027}, {175330, -87884, 10591}, {160536, -89506, 10615}, {166336, -81451, 11640},
};
constexpr BattleGround::Box kAtMerryfairFarmFieldWays[] = {
    {40, -22, 42, -22}, {40, -22, 42, -22}, {40, -23, 41, -22}, {39, -22, 40, -22}, {38, -22, 40, -22}, {40, -22, 42, -21}, {39, -22, 40, -21}, {40, -22, 42, -22}, {39, -23, 40, -22}, {40, -22, 40, -20},
};
constexpr BattleGround::Point kAtMerryfairFarmYard[] = {
    {167587, -89091, 10995}, {168071, -89465, 11007}, {168562, -89405, 11016}, {168915, -89172, 11011},
};
constexpr BattleGround::Point kAtMerryfairFarmPosts[] = {
    {167331, -89048, 10963}, {167433, -88653, 11037}, {166177, -87896, 11085}, {166063, -88056, 11078}, {166477, -88211, 11073}, {166904, -88911, 11002},
    {167049, -88537, 11053}, {166321, -87702, 11108}, {167554, -87614, 11121}, {165993, -89064, 11001}, {166854, -87279, 11113}, {166959, -89482, 10936},
    {165747, -88461, 11063}, {166869, -87787, 11083}, {167280, -88107, 11074}, {166521, -89151, 10985}, {167675, -88290, 11074}, {170837, -90539, 10892},
    {162761, -86230, 11417}, {171081, -86767, 11061}, {162714, -90424, 10626}, {165757, -83952, 11747}, {167496, -92924, 10611},
};
constexpr BattleGround::Point kAtMerryfairFarmGoals[] = {
    {167241, -88843, 10991}, {167653, -87685, 11132}, {166286, -87487, 11120}, {166661, -88227, 11074}, {166713, -88406, 11063}, {165872, -88602, 11052},
    {166311, -89361, 10944}, {166341, -87962, 11080},
};
constexpr BattleGround::Point kAtMixwaterMillFields[] = {
    {101077, -11008, -11641}, {112832, -2795, -13304}, {114184, -7078, -13351}, {104363, -14059, -11614}, {108282, -14461, -11722}, {106133, -15616, -11467},
    {115051, -4416, -13438}, {110891, -14357, -11601}, {112000, -427, -12167},
};
constexpr BattleGround::Box kAtMixwaterMillFieldWays[] = {
    {24, -3, 26, -2}, {26, -2, 27, -1}, {26, -2, 27, -2}, {25, -4, 26, -2}, {26, -4, 26, -2}, {25, -4, 26, -2}, {26, -2, 28, -1}, {26, -4, 27, -2}, {26, -2, 27, -1},
};
constexpr BattleGround::Point kAtMixwaterMillYard[] = {
    {106221, -7879, -12792}, {106048, -8107, -12784}, {105624, -8215, -12680}, {105058, -8441, -12557},
};
constexpr BattleGround::Point kAtMixwaterMillPosts[] = {
    {106654, -7601, -12859}, {107062, -7305, -12948}, {110967, -4228, -13325}, {110371, -4245, -13328}, {109397, -6688, -13195}, {109166, -7454, -13158},
    {108894, -7120, -13143}, {107013, -7498, -12963}, {106394, -7557, -12823}, {110463, -5638, -13253}, {108171, -7368, -13024}, {107876, -6089, -13038},
    {107259, -6581, -12956}, {106357, -7013, -12828}, {107548, -7345, -13020}, {106788, -6789, -12897}, {107349, -12053, -11787}, {103479, -9135, -12225},
    {111275, -8448, -13469}, {108757, -11008, -11925}, {106069, -11456, -12155}, {107179, -10773, -12406},
};
constexpr BattleGround::Point kAtMixwaterMillGoals[] = {
    {106711, -7439, -12877}, {106788, -6789, -12897}, {107329, -6991, -12958}, {108151, -7539, -13032}, {107515, -6230, -12999}, {108984, -6322, -13151},
    {109364, -5706, -13154}, {108823, -7532, -13022},
};
constexpr BattleGround::Point kAtMorKhazgurFields[] = {
    {-143546, 82944, -7289}, {-145024, 78315, -6349}, {-143872, 80363, -6705}, {-146837, 76693, -6472}, {-144939, 84821, -6617}, {-148565, 74816, -6188},
    {-143546, 82944, -7289}, {-145024, 78315, -6349}, {-146261, 80256, -6685}, {-145845, 83584, -6989},
};
constexpr BattleGround::Box kAtMorKhazgurFieldWays[] = {
    {-37, 20, -36, 20}, {-37, 19, -36, 20}, {-37, 19, -36, 20}, {-37, 18, -36, 20}, {-37, 20, -36, 20}, {-37, 18, -37, 20}, {-37, 20, -36, 20}, {-37, 19, -36, 20}, {-37, 19, -36, 20}, {-37, 20, -36, 20},
};
constexpr BattleGround::Point kAtMorKhazgurYard[] = {
    {-149864, 83462, -6560}, {-149632, 83648, -6569}, {-149120, 83435, -6607}, {-148715, 83456, -6625},
};
constexpr BattleGround::Point kAtMorKhazgurPosts[] = {
    {-149810, 83622, -6565}, {-150088, 83228, -6569}, {-150773, 80789, -6486}, {-151604, 82076, -6543}, {-151403, 81698, -6563}, {-151261, 82804, -6559},
    {-151081, 82837, -6561}, {-150188, 82932, -6563}, {-149881, 83015, -6529}, {-151622, 81720, -6549}, {-151909, 80812, -6494}, {-153709, 82747, -4796},
    {-149739, 81664, -6488}, {-150656, 82347, -6566}, {-149397, 82197, -6528}, {-150706, 83314, -6547}, {-151211, 81109, -6543}, {-150656, 81259, -6504},
    {-151125, 82129, -6581}, {-146475, 83289, -7076}, {-147307, 79829, -6870}, {-149269, 78869, -6544}, {-152685, 79059, -5964}, {-147691, 81685, -6848},
    {-150955, 78848, -6256},
};
constexpr BattleGround::Point kAtMorKhazgurGoals[] = {
    {-150088, 83228, -6569}, {-149419, 82603, -6452}, {-150677, 81045, -6506}, {-150966, 82367, -6589}, {-151097, 82568, -6579}, {-149529, 81792, -6545},
    {-152123, 80998, -6501}, {-151711, 81799, -6537},
};
constexpr BattleGround::Point kAtNarzulburFields[] = {
    {152517, 17332, -5747}, {151287, 13158, -6402}, {155520, 2667, -6080}, {152747, 17323, -5613}, {150336, 17813, -6193}, {152512, 12117, -6336},
    {152725, 9813, -6279}, {155840, 3947, -6042}, {154731, 7386, -6205}, {151059, 14081, -6343},
};
constexpr BattleGround::Box kAtNarzulburFieldWays[] = {
    {37, 2, 38, 4}, {36, 2, 38, 3}, {37, 0, 38, 3}, {37, 2, 38, 4}, {36, 2, 38, 4}, {37, 2, 38, 3}, {37, 2, 38, 3}, {37, 0, 38, 3}, {37, 1, 38, 3}, {36, 2, 38, 3},
};
constexpr BattleGround::Point kAtNarzulburYard[] = {
    {155563, 11929, -5009}, {155651, 12400, -4968}, {155776, 12992, -4927}, {155861, 13376, -4915},
};
constexpr BattleGround::Point kAtNarzulburPosts[] = {
    {157238, 7677, -4698}, {157454, 8099, -4423}, {155072, 11307, -5158}, {155264, 11435, -5083}, {156987, 10191, -4564}, {157539, 9883, -4492},
    {157640, 10478, -4456}, {156214, 12065, -4791}, {156296, 11868, -4768}, {155498, 11466, -4994}, {155392, 11819, -5069}, {157767, 9958, -4471},
    {157602, 10194, -4481}, {155200, 9557, -5128}, {156800, 13355, -4509}, {156353, 9267, -4696}, {155328, 12800, -5080}, {156122, 10708, -4719},
    {156998, 11076, -4462}, {154496, 11968, -5453}, {153728, 14933, -5412}, {152789, 10240, -6256}, {152789, 12139, -6240}, {155349, 14400, -4502},
    {153758, 8872, -6177}, {158568, 8706, -4041},
};
constexpr BattleGround::Point kAtNarzulburGoals[] = {
    {155221, 11605, -5107}, {155200, 9557, -5128}, {156800, 13355, -4509}, {156473, 10886, -4681}, {156511, 12056, -4744}, {156476, 9310, -4684},
    {157673, 9775, -4488}, {157668, 10160, -4474},
};
constexpr BattleGround::Point kAtNightgateInnFields[] = {
    {66887, 51639, -7082}, {79509, 50368, -5580}, {65856, 49472, -6739}, {77355, 53056, -5096}, {64654, 47389, -7171}, {68629, 43797, -6277}, {79509, 45248, -6240},
    {71507, 54417, -5033}, {70571, 42261, -6640},
};
constexpr BattleGround::Box kAtNightgateInnFieldWays[] = {
    {16, 11, 17, 12}, {17, 11, 19, 12}, {16, 11, 17, 12}, {17, 11, 18, 12}, {15, 11, 17, 12}, {16, 10, 17, 12}, {17, 11, 19, 12}, {17, 11, 18, 13}, {17, 10, 17, 12},
};
constexpr BattleGround::Point kAtNightgateInnYard[] = {
    {72128, 49408, -6311}, {71830, 49559, -6389}, {71531, 49985, -6441}, {70875, 49974, -6433},
};
constexpr BattleGround::Point kAtNightgateInnPosts[] = {
    {73042, 45568, -6409}, {73040, 45249, -6518}, {72981, 49045, -6072}, {72597, 49407, -6247}, {75071, 47651, -6203}, {73510, 46947, -5985}, {72882, 49294, -6170},
    {72299, 49387, -6295}, {73259, 48694, -5974}, {73557, 47382, -5895}, {71829, 47424, -6017}, {74564, 49001, -5907}, {71488, 48574, -6364}, {74300, 48054, -5955},
    {73792, 49280, -5849}, {72405, 48683, -6033}, {72981, 49963, -6247}, {71723, 49088, -6339}, {74645, 48341, -5972}, {74121, 48439, -5927}, {74243, 52834, -5573},
    {76754, 51085, -5980}, {68693, 49664, -6556}, {70145, 44882, -6157}, {77563, 48701, -6548}, {76779, 45888, -6593},
};
constexpr BattleGround::Point kAtNightgateInnGoals[] = {
    {72597, 49407, -6247}, {73355, 48488, -5951}, {71488, 48574, -6364}, {74860, 47444, -6224}, {74729, 48266, -5990}, {73792, 49280, -5849}, {71829, 47424, -6017},
    {73557, 47382, -5895},
};
constexpr BattleGround::Point kAtOldHroldanFields[] = {
    {-109672, -12915, -5920}, {-117169, -593, -4161}, {-119937, -12845, -6471}, {-113109, 213, -3779}, {-109672, -12915, -5920}, {-117417, -1239, -3924},
    {-113682, -2203, -4019}, {-120235, -13279, -6457}, {-115925, 512, -4527}, {-113776, -14395, -5924},
};
constexpr BattleGround::Box kAtOldHroldanFieldWays[] = {
    {-29, -4, -27, -2}, {-29, -2, -28, -1}, {-30, -4, -28, -2}, {-28, -2, -28, 0}, {-29, -4, -27, -2}, {-29, -2, -28, -1}, {-28, -2, -28, -1}, {-30, -4, -28, -2}, {-29, -2, -28, 0}, {-29, -4, -28, -2},
};
constexpr BattleGround::Point kAtOldHroldanYard[] = {
    {-114749, -7072, -5357}, {-114749, -7572, -5436}, {-114773, -8064, -5493}, {-114773, -8683, -5504},
};
constexpr BattleGround::Point kAtOldHroldanPosts[] = {
    {-114539, -7040, -5323}, {-114846, -6918, -5318}, {-113601, -7815, -5222}, {-113405, -7614, -5216}, {-114846, -6725, -5291},
    {-114300, -6927, -5292}, {-113337, -7958, -5143}, {-113407, -6281, -5143}, {-113668, -8688, -5223}, {-114834, -7714, -5459},
    {-114118, -8128, -5250}, {-113195, -6846, -5192}, {-114008, -7185, -5239}, {-113432, -6531, -5182}, {-114968, -2936, -3872},
    {-117355, -10368, -6535}, {-111602, -11323, -5594}, {-118165, -6976, -5193}, {-114112, -11136, -5547}, {-116715, -4971, -5132},
};
constexpr BattleGround::Point kAtOldHroldanGoals[] = {
    {-114541, -6809, -5307}, {-114834, -7714, -5459}, {-113407, -6281, -5143}, {-113630, -7498, -5230}, {-113630, -7498, -5230},
    {-113195, -6846, -5192}, {-113979, -8481, -5216}, {-113269, -8010, -5143},
};
constexpr BattleGround::Point kAtPelagiaFarmFields[] = {
    {27113, -16590, -4485}, {13412, -12764, -4867}, {27755, -14357, -4517}, {24320, -22165, -3284}, {17213, -10817, -4718}, {25451, -14613, -4685},
    {26114, -18731, -4016}, {11861, -14677, -4797}, {21995, -22464, -3512}, {20032, -9959, -4067},
};
constexpr BattleGround::Box kAtPelagiaFarmFieldWays[] = {
    {4, -5, 6, -4}, {3, -5, 5, -4}, {4, -5, 6, -4}, {4, -6, 5, -4}, {4, -5, 5, -3}, {4, -5, 6, -4}, {4, -5, 6, -4}, {2, -5, 5, -4}, {4, -6, 5, -4}, {4, -5, 5, -3},
};
constexpr BattleGround::Point kAtPelagiaFarmYard[] = {
    {21225, -15517, -4503}, {21393, -15298, -4554}, {21842, -15485, -4522}, {22571, -15296, -4575},
};
constexpr BattleGround::Point kAtPelagiaFarmPosts[] = {
    {20714, -15672, -4494}, {20824, -15180, -4564}, {20765, -17386, -4429}, {18479, -18040, -4499}, {18645, -17899, -4467}, {20644, -15227, -4549},
    {20585, -15869, -4484}, {18368, -17579, -4500}, {18459, -15148, -4596}, {17616, -16231, -4621}, {19216, -16192, -4583}, {19814, -18406, -4357},
    {19662, -14554, -4622}, {19597, -17250, -4499}, {21505, -16630, -4400}, {18420, -16620, -4555}, {20001, -16476, -4531}, {19529, -15460, -4610},
    {20843, -18176, -4351}, {18982, -18601, -4408}, {15424, -18560, -4511}, {23455, -14196, -4690}, {23547, -18815, -4131}, {17229, -12730, -4759},
    {20843, -20864, -3948}, {17365, -20651, -4381},
};
constexpr BattleGround::Point kAtPelagiaFarmGoals[] = {
    {20733, -15535, -4493}, {19352, -14573, -4648}, {21387, -17637, -4345}, {19597, -17250, -4499}, {19888, -16825, -4521}, {18001, -15500, -4580},
    {20099, -18459, -4346}, {18411, -17728, -4496},
};
constexpr BattleGround::Point kAtSalviusFarmFields[] = {
    {-157370, 3101, -4970}, {-159239, 11023, -5253}, {-159061, 1269, -5318}, {-171329, 6169, -3934}, {-155840, 5248, -4131}, {-161830, 11214, -3895},
};
constexpr BattleGround::Box kAtSalviusFarmFieldWays[] = {
    {-41, 0, -39, 1}, {-41, 0, -39, 2}, {-41, 0, -39, 1}, {-42, 0, -41, 1}, {-41, 0, -39, 1}, {-41, 0, -40, 2},
};
constexpr BattleGround::Point kAtSalviusFarmYard[] = {
    {-163883, 3940, -4558}, {-163439, 4025, -4688}, {-162754, 3828, -4934}, {-162222, 3691, -5079},
};
constexpr BattleGround::Point kAtSalviusFarmPosts[] = {
    {-161094, 5606, -5200}, {-161037, 6076, -5200}, {-164480, 5551, -4506}, {-163271, 6624, -4525}, {-163701, 6938, -4524}, {-164452, 4128, -4545},
    {-164416, 3584, -4549}, {-163470, 5969, -4534}, {-162754, 3828, -4934}, {-163487, 4792, -4566}, {-165216, 4457, -4520}, {-165105, 3746, -4535},
    {-162917, 5192, -4513}, {-164341, 4907, -4517}, {-163285, 3456, -4779}, {-164932, 5142, -4515}, {-164010, 5898, -4508}, {-163329, 4303, -4681},
    {-162935, 5683, -4535}, {-164070, 4525, -4530}, {-168251, 6643, -4093}, {-160101, 2752, -5282}, {-162599, 9512, -4415}, {-163349, 683, -4473},
    {-167104, 2453, -4604}, {-165397, 1088, -4520},
};
constexpr BattleGround::Point kAtSalviusFarmGoals[] = {
    {-164310, 3863, -4553}, {-165216, 4457, -4520}, {-162754, 3828, -4934}, {-164341, 4907, -4517}, {-163487, 4792, -4566}, {-162935, 5683, -4535},
    {-163978, 6686, -4492}, {-163619, 6583, -4518},
};
constexpr BattleGround::Point kAtSarethiFarmFields[] = {
    {109362, -64558, 10694}, {106052, -69376, 11108}, {120652, -70640, 10760}, {107593, -67356, 11091}, {110996, -62865, 10824}, {119317, -72619, 11092},
    {119659, -68501, 11532}, {107072, -71552, 11316}, {113024, -64128, 11860}, {107477, -73877, 11444},
};
constexpr BattleGround::Box kAtSarethiFarmFieldWays[] = {
    {26, -18, 27, -16}, {25, -18, 27, -17}, {27, -18, 29, -18}, {26, -18, 27, -17}, {26, -18, 27, -16}, {27, -18, 29, -18}, {27, -18, 29, -17}, {26, -18, 27, -17}, {27, -18, 27, -16}, {26, -19, 27, -18},
};
constexpr BattleGround::Point kAtSarethiFarmYard[] = {
    {113425, -69920, 11255}, {113053, -69717, 11168}, {112574, -69417, 11072}, {112085, -69035, 10997},
};
constexpr BattleGround::Point kAtSarethiFarmPosts[] = {
    {113374, -70171, 11330}, {113535, -69970, 11286}, {111556, -72521, 11528}, {112723, -71113, 11536}, {112514, -71156, 11534}, {113899, -70400, 11409},
    {113733, -70466, 11406}, {112831, -71280, 11599}, {113630, -71367, 11530}, {112256, -70400, 11488}, {112853, -69824, 11204}, {113271, -70939, 11512},
    {112863, -70576, 11498}, {114369, -70672, 11437}, {114032, -69923, 11365}, {113937, -71038, 11491}, {116852, -73479, 12084}, {113700, -66257, 11148},
    {108669, -70419, 11103}, {117739, -69973, 11199}, {110241, -67438, 10925}, {116069, -67648, 12447},
};
constexpr BattleGround::Point kAtSarethiFarmGoals[] = {
    {113637, -70238, 11356}, {112853, -69824, 11204}, {114369, -70672, 11437}, {112883, -70819, 11511}, {113271, -70939, 11512}, {113892, -71203, 11515},
    {112077, -70732, 11473}, {112866, -71382, 11599},
};
constexpr BattleGround::Point kAtSnowShodFarmFields[] = {
    {158549, -106773, 10794}, {158501, -102127, 10684}, {167541, -101384, 10526}, {160572, -113110, 11353}, {156501, -107840, 11213}, {156885, -105152, 10613},
    {169527, -102641, 10985}, {163526, -115898, 11350}, {159617, -110876, 11678}, {165136, -100793, 10610},
};
constexpr BattleGround::Box kAtSnowShodFarmFieldWays[] = {
    {38, -27, 40, -26}, {38, -27, 40, -25}, {40, -27, 41, -25}, {39, -28, 40, -27}, {38, -27, 40, -26}, {38, -27, 40, -26}, {40, -27, 41, -26}, {39, -29, 40, -27}, {38, -28, 40, -26}, {40, -27, 40, -25},
};
constexpr BattleGround::Point kAtSnowShodFarmYard[] = {
    {163797, -106667, 10822}, {163222, -106581, 10787}, {162645, -106453, 10795}, {162347, -106821, 10818},
};
constexpr BattleGround::Point kAtSnowShodFarmPosts[] = {
    {164050, -107025, 10938}, {164205, -107094, 10974}, {165036, -108164, 11191}, {165829, -108613, 11230}, {165852, -108059, 11232}, {164490, -106794, 10943},
    {164507, -106607, 10892}, {165597, -108322, 11234}, {166194, -106702, 11055}, {163465, -107859, 11012}, {164981, -109152, 11164}, {165362, -107067, 11074},
    {166691, -107824, 11187}, {164130, -108418, 11024}, {165504, -106262, 10915}, {164878, -105927, 10904}, {164396, -107799, 11004}, {166604, -107194, 11181},
    {164011, -106291, 10827}, {165397, -107695, 11191}, {167573, -103701, 10985}, {160718, -106194, 10782}, {162499, -111168, 11188}, {169630, -107015, 11138},
    {165404, -112094, 11209}, {163371, -103595, 10613},
};
constexpr BattleGround::Point kAtSnowShodFarmGoals[] = {
    {164202, -106774, 10901}, {165504, -106262, 10915}, {164130, -108418, 11024}, {165055, -107477, 11085}, {165236, -107316, 11105}, {166586, -107070, 11148},
    {165671, -108625, 11241}, {165959, -108331, 11225},
};
constexpr BattleGround::Point kAtSolitudeSawmillFields[] = {
    {-71330, 96032, -12051}, {-70919, 93104, -13933},
};
constexpr BattleGround::Box kAtSolitudeSawmillFieldWays[] = {
    {-19, 22, -18, 23}, {-19, 22, -18, 22},
};
constexpr BattleGround::Point kAtSolitudeSawmillYard[] = {
    {-75939, 91919, -13563}, {-75712, 91989, -13522}, {-75230, 92018, -13488}, {-74629, 92250, -13402},
};
constexpr BattleGround::Point kAtSolitudeSawmillPosts[] = {
    {-76457, 91681, -13651}, {-76485, 91967, -13563}, {-78496, 91064, -13812}, {-78096, 91180, -13838}, {-78208, 91705, -13690}, {-76131, 91459, -13722},
    {-75939, 91919, -13563}, {-78408, 91505, -13687}, {-77052, 90945, -13860}, {-77375, 91761, -13704}, {-77587, 90998, -13884}, {-76378, 91032, -13851},
    {-76915, 91555, -13695}, {-72832, 92651, -13153}, {-78354, 87934, -14136}, {-80343, 89390, -13846}, {-73999, 90746, -13924}, {-76565, 88149, -13875},
    {-73977, 92502, -13245},
};
constexpr BattleGround::Point kAtSolitudeSawmillGoals[] = {
    {-76237, 91739, -13627}, {-76770, 90992, -13841}, {-77587, 90998, -13884}, {-77603, 91859, -13698}, {-77375, 91761, -13704}, {-78419, 92012, -13666},
    {-78369, 90822, -13882}, {-78223, 91429, -13750},
};
constexpr BattleGround::Point kAtSoljundsSinkholeFields[] = {
    {-117169, -593, -4161}, {-111979, 576, -3644}, {-113319, -1771, -3779}, {-122539, 6037, -5128}, {-121749, 8661, -5747}, {-122624, 3499, -5542},
};
constexpr BattleGround::Box kAtSoljundsSinkholeFieldWays[] = {
    {-29, -1, -28, 1}, {-29, 0, -28, 1}, {-29, -1, -28, 1}, {-30, 1, -29, 1}, {-30, 1, -29, 2}, {-30, 0, -29, 1},
};
constexpr BattleGround::Point kAtSoljundsSinkholeYard[] = {
    {-115122, 5412, -5066}, {-114923, 5013, -5033}, {-114816, 4693, -5042}, {-114944, 4139, -5075},
};
constexpr BattleGround::Point kAtSoljundsSinkholePosts[] = {
    {-115289, 6029, -5156}, {-115312, 5539, -5107}, {-116839, 6488, -5461}, {-116155, 6713, -5302}, {-116416, 6635, -5372}, {-115126, 5590, -5086},
    {-115748, 5888, -5195}, {-116313, 6978, -5319}, {-117803, 6123, -5545}, {-116224, 5611, -5128}, {-116331, 6144, -5340}, {-116800, 6982, -5414},
    {-115557, 6415, -5203}, {-114845, 5925, -5085}, {-115563, 5184, -5008}, {-111412, 7348, -4034}, {-118933, 9771, -5439}, {-112491, 3285, -4017},
    {-115477, 1813, -4619}, {-120171, 7360, -5491}, {-116587, 9621, -4493},
};
constexpr BattleGround::Point kAtSoljundsSinkholeGoals[] = {
    {-115423, 5765, -5149}, {-115240, 6376, -5162}, {-116160, 5547, -5101}, {-116501, 6144, -5375}, {-116072, 6311, -5293}, {-117075, 6616, -5476},
    {-117820, 5719, -5549}, {-116313, 6978, -5319},
};
constexpr BattleGround::Point kAtWhistlingMineFields[] = {
    {128973, 68292, -6942}, {124343, 81708, -8427}, {130987, 70080, -7402}, {133610, 73007, -8792}, {134187, 75371, -9084}, {133568, 70571, -8491},
    {126677, 81665, -8779}, {133163, 77589, -9319}, {125504, 83883, -8912}, {130581, 80555, -9388},
};
constexpr BattleGround::Box kAtWhistlingMineFieldWays[] = {
    {30, 16, 31, 18}, {30, 18, 31, 19}, {30, 17, 31, 18}, {30, 17, 32, 18}, {30, 18, 32, 18}, {30, 17, 32, 18}, {30, 18, 31, 19}, {30, 18, 32, 18}, {30, 18, 31, 20}, {30, 18, 31, 19},
};
constexpr BattleGround::Point kAtWhistlingMineYard[] = {
    {127576, 73794, -7487}, {127789, 73399, -7410}, {128171, 73173, -7402}, {128000, 72533, -7220},
};
constexpr BattleGround::Point kAtWhistlingMinePosts[] = {
    {127369, 74336, -7638}, {127200, 73828, -7471}, {127140, 78721, -8282}, {127180, 78236, -8242}, {126540, 76873, -7896}, {126711, 76959, -7960},
    {126522, 76694, -7847}, {127162, 74082, -7544}, {127658, 73879, -7514}, {127612, 75843, -7953}, {128620, 74868, -8174}, {127688, 76856, -8109},
    {127898, 74844, -7881}, {127145, 77234, -7989}, {127634, 76368, -8042}, {128052, 74042, -7660}, {130944, 77589, -9004}, {125832, 71195, -6227},
    {130626, 72794, -8090}, {128555, 71147, -7172}, {131238, 75238, -8724}, {129267, 78399, -8725},
};
constexpr BattleGround::Point kAtWhistlingMineGoals[] = {
    {127476, 74143, -7584}, {128438, 74635, -8070}, {127888, 75589, -7915}, {127683, 77073, -8136}, {127531, 76601, -8062}, {128284, 76444, -8080},
    {128175, 77055, -8078}, {126368, 76693, -7798},
};
constexpr BattleGround::Point kAtAmolFields[] = {
    {128772, 69183, -7047}, {133778, 73526, -8938}, {130368, 70869, -7448}, {133867, 71211, -8555}, {133333, 75947, -9078}, {128772, 69183, -7047},
    {133778, 73526, -8938}, {127403, 71104, -6965}, {134357, 71147, -8608}, {130411, 70805, -7428},
};
constexpr BattleGround::Box kAtAmolFieldWays[] = {
    {31, 16, 31, 18}, {31, 17, 32, 18}, {31, 17, 31, 18}, {31, 17, 32, 18}, {31, 17, 32, 18}, {31, 16, 31, 18}, {31, 17, 32, 18}, {31, 17, 31, 18}, {31, 17, 32, 18}, {31, 17, 31, 18},
};
constexpr BattleGround::Point kAtAmolYard[] = {
    {127557, 73527, -7405}, {127952, 73195, -7366}, {128043, 72853, -7268}, {128043, 72128, -7166},
};
constexpr BattleGround::Point kAtAmolPosts[] = {
    {129996, 74681, -8466}, {130200, 75085, -8521}, {127171, 73653, -7401}, {127576, 73794, -7487}, {126540, 76873, -7896}, {126167, 78179, -7708},
    {125983, 78696, -7706}, {127634, 76368, -8042}, {127886, 76823, -8122}, {127712, 74013, -7566}, {127162, 74082, -7544}, {128035, 77052, -8077},
    {128119, 76608, -8080}, {128085, 75716, -7986}, {129941, 77120, -8640}, {128859, 74093, -7826}, {129349, 75797, -8298}, {127169, 78434, -8272},
    {128436, 74873, -8113}, {127487, 74893, -7769}, {127197, 80406, -8599}, {128171, 71979, -7156}, {130294, 78835, -9074}, {131648, 76053, -8817},
    {126507, 71872, -6712}, {131351, 77632, -9061},
};
constexpr BattleGround::Point kAtAmolGoals[] = {
    {127434, 73895, -7508}, {127888, 75589, -7915}, {128284, 76444, -8080}, {127659, 77320, -8169}, {127668, 76673, -8087}, {128175, 77055, -8078},
    {126368, 76693, -7798}, {126157, 78495, -7704},
};
constexpr BattleGround::Point kAtBlackmoorFields[] = {
    {-19627, 6720, -7502}, {-22194, 6756, -7368}, {-23596, 8597, -7421}, {-19029, 4309, -7310}, {-19627, 6720, -7502}, {-21494, 5326, -7266}, {-22784, 8043, -7488},
    {-18326, 3670, -7256}, {-17195, 1195, -6921}, {-17216, 5789, -7296},
};
constexpr BattleGround::Box kAtBlackmoorFieldWays[] = {
    {-7, 0, -5, 1}, {-7, 0, -6, 1}, {-7, 0, -6, 2}, {-7, 0, -5, 1}, {-7, 0, -5, 1}, {-7, 0, -6, 1}, {-7, 0, -6, 1}, {-7, 0, -5, 1}, {-7, 0, -5, 1}, {-7, 0, -5, 1},
};
constexpr BattleGround::Point kAtBlackmoorYard[] = {
    {-22014, 930, -6627}, {-22092, 1504, -6720}, {-21846, 1897, -6787}, {-21554, 2319, -6907},
};
constexpr BattleGround::Point kAtBlackmoorPosts[] = {
    {-22083, 4212, -7115}, {-22139, 3780, -7095}, {-26163, 1209, -7096}, {-26760, 471, -6286}, {-26382, 320, -6285}, {-25607, 1885, -7088}, {-25575, 2053, -7081},
    {-21547, 531, -6796}, {-21589, 360, -6772}, {-26296, 1596, -7090}, {-26319, 1352, -7092}, {-26009, 1373, -7091}, {-23452, -1243, -6243}, {-24411, 3855, -7226},
    {-23427, 1364, -6964}, {-21551, 2158, -6857}, {-24839, -392, -6963}, {-23492, 2693, -7069}, {-23094, 145, -6541}, {-24773, 2804, -7140}, {-26512, 4940, -7484},
    {-23467, 5419, -7176}, {-25227, 5498, -7288}, {-22423, -1593, -6225}, {-23426, 4236, -7214},
};
constexpr BattleGround::Point kAtBlackmoorGoals[] = {
    {-21845, 597, -6668}, {-23427, 1364, -6964}, {-22379, -1357, -6255}, {-26163, 1209, -7096}, {-25346, 2100, -7089}, {-23163, 3439, -7106}, {-24028, -629, -6972},
    {-26633, 232, -6276},
};
constexpr BattleGround::Point kAtDunstadGroveFields[] = {
    {-55765, 58304, -12620}, {-54123, 56619, -12193}, {-58155, 57899, -11547}, {-52032, 55296, -12424}, {-51541, 52779, -12323}, {-60651, 57877, -10581},
    {-51669, 49472, -11185},
    {-67136, 45622, -12244}, // to Dunstad Grove south-west
    {-67048, 47993, -12091}, // to Dunstad Grove south-west
};
constexpr BattleGround::Box kAtDunstadGroveFieldWays[] = {
    {-15, 12, -14, 14}, {-15, 12, -14, 13}, {-15, 12, -14, 14}, {-15, 12, -13, 13}, {-15, 12, -13, 13}, {-15, 12, -14, 14}, {-15, 12, -13, 13},
    {-17, 11, -15, 12},
    {-17, 11, -15, 12},
};
constexpr BattleGround::Point kAtDunstadGroveYard[] = {
    {-56832, 54357, -11787}, {-56619, 54549, -11756}, {-56192, 55061, -11725}, {-56309, 55467, -11732},
};
constexpr BattleGround::Point kAtDunstadGrovePosts[] = {
    {-57225, 53829, -11897}, {-57771, 53611, -11749}, {-54437, 49423, -11988}, {-54960, 49446, -12125}, {-64064, 47966, -12420}, {-63663, 47657, -12425},
    {-58866, 50840, -12042}, {-60351, 50050, -11875}, {-60227, 49858, -11873}, {-58475, 50629, -12094}, {-58122, 51085, -12058}, {-56733, 53563, -11940},
    {-56662, 53862, -11901}, {-58526, 49842, -12107}, {-60920, 51115, -11590}, {-59790, 52862, -11437}, {-59200, 54592, -10867}, {-56592, 51781, -12261},
    {-57150, 49899, -12115}, {-58603, 52331, -11782}, {-54251, 52779, -12420}, {-57472, 55936, -11567}, {-61888, 53035, -10593}, {-55857, 48191, -12249},
    {-54101, 50901, -12317}, {-59072, 56043, -11124},
};
constexpr BattleGround::Point kAtDunstadGroveGoals[] = {
    {-56960, 53760, -11907}, {-58453, 52629, -11781}, {-56592, 51781, -12261}, {-58898, 50918, -12019}, {-58371, 50916, -12071}, {-59351, 54200, -10884},
    {-60992, 52224, -11417}, {-60638, 49845, -11881},
};
constexpr BattleGround::Point kAtNimaltenFields[] = {
    {77653, -41131, 5998}, {80747, -49003, 6256}, {81749, -51115, 6407}, {75698, -39898, 6747}, {86853, -46823, 6583}, {80469, -45668, 7660}, {77489, -41162, 6052},
    {80747, -49003, 6256}, {80041, -41675, 5580}, {84178, -47664, 7696},
    {80039, -38897, 3938}, // to Nimalten west
};
constexpr BattleGround::Box kAtNimaltenFieldWays[] = {
    {18, -11, 20, -11}, {19, -12, 20, -11}, {19, -13, 20, -11}, {18, -11, 20, -10}, {20, -12, 21, -11}, {19, -12, 20, -11}, {18, -11, 20, -11}, {19, -12, 20, -11}, {19, -11, 20, -11}, {20, -12, 20, -11},
    {19, -11, 20, -10},
};
constexpr BattleGround::Point kAtNimaltenYard[] = {
    {85038, -44508, 7429}, {84791, -44164, 7351}, {84436, -44222, 7303}, {83639, -44050, 7205},
};
constexpr BattleGround::Point kAtNimaltenPosts[] = {
    {81108, -45164, 7383}, {81069, -44815, 7218}, {79313, -41837, 5739}, {79374, -41489, 5507}, {80900, -42913, 6115}, {82737, -41842, 7434}, {83176, -41872, 7198},
    {83281, -43469, 7010}, {83608, -43759, 7108}, {84993, -44785, 7344}, {85064, -45007, 7344}, {82893, -42227, 7201}, {82991, -42456, 7194}, {86144, -42853, 7689},
    {83165, -45636, 7832}, {84651, -42237, 7546}, {82437, -44535, 7261}, {86147, -44252, 7526}, {82105, -43154, 6679}, {85255, -43826, 7456}, {86666, -46918, 6658},
    {84267, -47573, 7684}, {80794, -46911, 7356}, {82155, -46604, 7777}, {87074, -45656, 6715}, {85345, -47099, 7354},
};
constexpr BattleGround::Point kAtNimaltenGoals[] = {
    {85304, -44841, 7429}, {84423, -45724, 7509}, {84928, -46139, 7498}, {83160, -43348, 6979}, {83317, -43768, 7074}, {85409, -42637, 7894}, {82286, -42323, 7221},
    {83013, -42061, 7196},
};
constexpr BattleGround::Point kAtNorthKeepFields[] = {
    {-50832, -46429, 342}, {-47595, -57896, 1093}, {-48720, -48329, 900}, {-48491, -46016, 993}, {-46144, -48683, 949}, {-46208, -55552, 1184},
    {-45410, -52655, 1287},
    {-42648, -60431, 902}, // to North Keep east
};
constexpr BattleGround::Box kAtNorthKeepFieldWays[] = {
    {-13, -14, -13, -12}, {-13, -15, -12, -13}, {-13, -14, -12, -12}, {-13, -14, -12, -12}, {-13, -14, -12, -12}, {-13, -14, -12, -13}, {-13, -14, -12, -13},
    {-13, -15, -11, -14},
};
constexpr BattleGround::Point kAtNorthKeepYard[] = {
    {-51669, -51936, 1262}, {-51644, -51573, 1251}, {-51702, -51085, 1181}, {-51853, -50523, 1061},
};
constexpr BattleGround::Point kAtNorthKeepPosts[] = {
    {-51525, -52493, 1265}, {-52000, -52286, 1254}, {-48582, -55842, 1287}, {-48636, -55356, 1327}, {-51191, -54395, 1307}, {-53280, -53795, 1664},
    {-53108, -53282, 1766}, {-51858, -54722, 1316}, {-52393, -54848, 1298}, {-51527, -52223, 1266}, {-52004, -52054, 1254}, {-52163, -55619, 1346},
    {-52402, -56158, 1345}, {-52163, -56153, 1345}, {-50651, -53224, 1509}, {-52953, -52229, 1225}, {-51636, -53685, 1270}, {-52545, -52799, 1243},
    {-52475, -52169, 1243}, {-51560, -54124, 1306}, {-55710, -55914, 1189}, {-51360, -49098, 805}, {-48661, -50987, 1464}, {-50242, -57575, 1268},
    {-53760, -50091, 1886}, {-48171, -53035, 1598},
};
constexpr BattleGround::Point kAtNorthKeepGoals[] = {
    {-51817, -52302, 1259}, {-52124, -55353, 1344}, {-53193, -55761, 1242}, {-52749, -54931, 1271}, {-52140, -54763, 1315}, {-52657, -56110, 1344},
    {-51927, -56357, 1344}, {-53023, -53664, 1667},
};
constexpr BattleGround::Point kAtGraniteHallFields[] = {
    {-99477, -24213, -5625}, {-102969, -15607, -5736}, {-101579, -23264, -5226}, {-95633, -25128, -5988}, {-92866, -24871, -5991}, {-103701, -21973, -5248},
    {-102805, -13227, -5125},
};
constexpr BattleGround::Box kAtGraniteHallFieldWays[] = {
    {-25, -6, -24, -5}, {-26, -5, -24, -4}, {-25, -6, -24, -5}, {-24, -7, -24, -5}, {-24, -7, -23, -5}, {-26, -6, -24, -5}, {-26, -5, -24, -4},
};
constexpr BattleGround::Point kAtGraniteHallYard[] = {
    {-96508, -20542, -5629}, {-96213, -20885, -5711}, {-96316, -21351, -5785}, {-96512, -21803, -5881},
};
constexpr BattleGround::Point kAtGraniteHallPosts[] = {
    {-96059, -21292, -5760}, {-96595, -21310, -5840}, {-100340, -17852, -5879}, {-100420, -17418, -5837}, {-96370, -16723, -4155}, {-96607, -16672, -4154},
    {-95622, -18511, -4935}, {-95086, -18583, -4809}, {-96882, -20206, -5601}, {-96587, -19853, -5584}, {-96398, -17038, -4157}, {-96201, -16785, -4160},
    {-97860, -18093, -5438}, {-93888, -17493, -4037}, {-94516, -20084, -5250}, {-96750, -18670, -5110}, {-95545, -19754, -5476}, {-97813, -19933, -5769},
    {-95211, -20523, -5352}, {-94763, -17904, -4529}, {-92172, -19355, -4171}, {-100307, -20275, -6013}, {-93099, -21675, -4632}, {-94912, -22656, -5620},
    {-97515, -22720, -6107}, {-92519, -17836, -3512},
};
constexpr BattleGround::Point kAtGraniteHallGoals[] = {
    {-96592, -20190, -5577}, {-97813, -19933, -5769}, {-94516, -20084, -5250}, {-94935, -18020, -4627}, {-95334, -18418, -4849}, {-96750, -18670, -5110},
    {-97860, -18093, -5438}, {-96518, -16426, -4153},
};
constexpr BattleGround::Point kAtPargranFields[] = {
    {115605, -1045, -13083}, {115989, 1237, -12800}, {117171, -3622, -13429}, {114475, -10325, -12120}, {118081, -1337, -13598}, {116594, -6606, -12941},
    {112140, -10759, -12366},
};
constexpr BattleGround::Box kAtPargranFieldWays[] = {
    {26, -2, 28, -1}, {26, -2, 28, 0}, {26, -2, 28, -1}, {26, -3, 27, -2}, {26, -2, 28, -1}, {26, -2, 28, -2}, {26, -3, 27, -2},
};
constexpr BattleGround::Point kAtPargranYard[] = {
    {108862, -5806, -13149}, {109274, -5543, -13164}, {109631, -5227, -13263}, {109771, -4723, -13286},
};
constexpr BattleGround::Point kAtPargranPosts[] = {
    {114965, -1437, -13112}, {115179, -1792, -13141}, {107393, -5968, -12976}, {107204, -6177, -12963}, {113318, -3548, -13346}, {113151, -5209, -12804},
    {112926, -5600, -12814}, {112012, -3369, -13316}, {111869, -3940, -13312}, {108806, -5789, -13143}, {108507, -5239, -13121}, {112800, -5360, -12812},
    {113372, -5171, -12797}, {112144, -5893, -12451}, {110037, -4373, -13307}, {111202, -4922, -13353}, {110828, -3904, -13326}, {109352, -4907, -13234},
    {111893, -2688, -13225}, {111393, -3546, -13332}, {112896, -8960, -13074}, {115044, -7146, -13240}, {112888, -702, -12508}, {109330, -7870, -13162},
    {110848, -8704, -13397}, {113562, -7439, -13355},
};
constexpr BattleGround::Point kAtPargranGoals[] = {
    {108623, -5560, -13124}, {108984, -6322, -13151}, {109364, -5706, -13154}, {112797, -3771, -13368}, {111801, -3593, -13322}, {110304, -5445, -13253},
    {111023, -6525, -13136}, {112935, -5396, -12820},
};
constexpr BattleGround::Point kAtVernimWoodFields[] = {
    {167735, -27117, -5207}, {164224, -20267, -6869}, {166059, -26667, -6191}, {168128, -27819, -4892}, {164224, -20267, -6869}, {163041, -18201, -7303},
    {161910, -21181, -6730}, {160535, -17647, -8018},
};
constexpr BattleGround::Box kAtVernimWoodFieldWays[] = {
    {39, -7, 40, -7}, {39, -7, 40, -5}, {39, -7, 40, -7}, {39, -7, 41, -7}, {39, -7, 40, -5}, {39, -7, 40, -5}, {39, -7, 40, -6}, {39, -7, 40, -5},
};
constexpr BattleGround::Point kAtVernimWoodYard[] = {
    {164817, -26345, -6554}, {165112, -26229, -6564}, {165480, -26415, -6508}, {165739, -26624, -6361},
};
constexpr BattleGround::Point kAtVernimWoodPosts[] = {
    {164324, -23052, -6966}, {164079, -22646, -6968}, {164982, -26501, -6511}, {165305, -26503, -6500}, {159434, -26162, -6558}, {157722, -25821, -6188},
    {157499, -26033, -6174}, {159863, -25927, -6562}, {159811, -26418, -6561}, {164519, -26590, -6454}, {164934, -27038, -6402}, {159904, -25750, -6579},
    {159642, -26652, -6558}, {160250, -25489, -6625}, {163541, -29568, -5337}, {162635, -24918, -6493}, {165019, -24766, -6848}, {162240, -23360, -6785},
    {164568, -28495, -5984}, {163121, -26100, -6372}, {160588, -22453, -6796}, {163678, -24184, -6667}, {162021, -22141, -6836}, {163901, -25133, -6572},
    {163477, -28608, -5297}, {163143, -22428, -6895},
};
constexpr BattleGround::Point kAtVernimWoodGoals[] = {
    {164773, -26751, -6461}, {162332, -25626, -6437}, {164544, -24115, -6877}, {158415, -25950, -6416}, {159654, -26079, -6559}, {163541, -29568, -5337},
    {162657, -22966, -6838}, {157773, -26103, -6180},
};
constexpr BattleGround::Point kAtHayfellFields[] = {
    {-9493, -2684, -6367}, {-15112, 11427, -7468}, {-7083, -2816, -5997}, {-11755, -2261, -6331}, {-14571, -1579, -6649}, {-12651, 11434, -7264},
    {-10264, 11388, -6944}, {-7253, -469, -6269}, {-8666, 9306, -6594}, {-12495, -4494, -6181},
    {-17452, 5874, -7281}, // to Hayfell south
    {-14272, 9600, -7365}, // to Hayfell north
    {-11402, 9835, -7014}, // to Hayfell north
};
constexpr BattleGround::Box kAtHayfellFieldWays[] = {
    {-3, -1, -3, 0}, {-4, 0, -3, 2}, {-3, -1, -2, 0}, {-3, -1, -3, 0}, {-4, -1, -3, 0}, {-4, 0, -3, 2}, {-3, 0, -3, 2}, {-3, -1, -2, 0}, {-3, 0, -3, 2}, {-4, -2, -3, 0},
    {-5, -1, -3, 1},
    {-4, 0, -3, 2},
    {-3, 0, -3, 2},
};
constexpr BattleGround::Point kAtHayfellYard[] = {
    {-10418, 3531, -6821}, {-10836, 3311, -6843}, {-10718, 2928, -6818}, {-10689, 2302, -6754},
};
constexpr BattleGround::Point kAtHayfellPosts[] = {
    {-10535, 3326, -6833}, {-10995, 3179, -6844}, {-10984, 6631, -7134}, {-11059, 6446, -7102}, {-10172, 4610, -6871}, {-13547, 4181, -6981}, {-14093, 4419, -7064},
    {-11443, 3959, -6885}, {-11450, 4544, -6939}, {-10977, 3814, -6871}, {-10457, 3745, -6851}, {-13162, 7642, -7096}, {-13271, 2218, -6933}, {-12639, 5785, -6970},
    {-12247, 2964, -6917}, {-13717, 5520, -7046}, {-12534, 4334, -6947}, {-10547, 5522, -6976}, {-13988, 3421, -6948}, {-12959, 3202, -6917}, {-11155, -254, -6733},
    {-13739, -64, -6943}, {-9408, 853, -6964}, {-11494, 8397, -7071}, {-8723, 3688, -6670}, {-8693, 5357, -6768},
};
constexpr BattleGround::Point kAtHayfellGoals[] = {
    {-10720, 3730, -6873}, {-10661, 5808, -7019}, {-12110, 2933, -6902}, {-12534, 4334, -6947}, {-11550, 4230, -6912}, {-13271, 2218, -6933}, {-12587, 6279, -6984},
    {-13830, 4280, -7019},
};
constexpr BattleGround::Point kAtWindbowlFields[] = {
    {-58688, -16974, -5691}, {-61009, -17211, -5525}, {-52928, -18113, -5528}, {-55329, -17662, -5551}, {-57716, -19393, -5641}, {-60590, -14718, -5927},
    {-62827, -15339, -5637}, {-62464, -12800, -5928}, {-50795, -17003, -5641}, {-62244, -10154, -5957},
    {-50825, -15049, -5768}, // to Windbowl field
};
constexpr BattleGround::Box kAtWindbowlFieldWays[] = {
    {-15, -5, -14, -3}, {-15, -5, -14, -3}, {-14, -5, -13, -3}, {-14, -5, -14, -3}, {-15, -5, -14, -3}, {-15, -4, -14, -3}, {-16, -4, -14, -3}, {-16, -4, -14, -3}, {-14, -5, -13, -3}, {-16, -4, -14, -3},
    {-14, -4, -13, -3},
};
constexpr BattleGround::Point kAtWindbowlYard[] = {
    {-55668, -12786, -6224}, {-55861, -13141, -6265}, {-56141, -13422, -6219}, {-56552, -13681, -6192},
};
constexpr BattleGround::Point kAtWindbowlPosts[] = {
    {-55668, -12786, -6224}, {-56039, -12959, -6212}, {-53609, -11258, -6243}, {-53323, -11203, -6255}, {-55195, -12743, -6270}, {-54897, -10292, -6316},
    {-55007, -9795, -6391}, {-55748, -11133, -6299}, {-55461, -10972, -6301}, {-55906, -12472, -6275}, {-55643, -12380, -6275}, {-58515, -12380, -6144},
    {-54201, -12349, -6219}, {-56621, -11421, -6296}, {-54572, -11205, -6294}, {-53854, -10470, -6233}, {-55047, -11712, -6289}, {-53725, -11884, -6256},
    {-56159, -11943, -6283}, {-54380, -10214, -6314}, {-53781, -15531, -5260}, {-57621, -15322, -5713}, {-51522, -13487, -5887}, {-50880, -11072, -6286},
    {-58923, -10475, -6153}, {-55803, -15654, -5722},
};
constexpr BattleGround::Point kAtWindbowlGoals[] = {
    {-55675, -12670, -6253}, {-54565, -12706, -6267}, {-53789, -12032, -6247}, {-54856, -11771, -6288}, {-55430, -11235, -6296}, {-53656, -10877, -6250},
    {-56639, -11209, -6263}, {-55108, -10045, -6347},
};
constexpr BattleGround::Point kAtLampstairFields[] = {
    {-62080, 19733, -6456}, {-51097, 11417, -6566}, {-51968, 16000, -7696}, {-53973, 18368, -7272}, {-50899, 13955, -6859}, {-64269, 17890, -6135},
    {-59600, 20660, -7261}, {-57088, 20779, -7581}, {-50994, 8908, -6521}, {-54763, 20757, -6701},
    {-49657, 4803, -6669}, // to Lampstair The Warm Gate
    {-47923, 8012, -6464}, // to Lampstair The Warm Gate
    {-75057, 5966, -5029}, // to Lampstair The Evening Gate
    {-75610, 8768, -4436}, // to Lampstair The Evening Gate
    {-68128, 19700, -5902}, // to Lampstair The Latch
};
constexpr BattleGround::Box kAtLampstairFieldWays[] = {
    {-16, 3, -14, 4}, {-15, 2, -13, 3}, {-15, 3, -13, 4}, {-15, 3, -14, 4}, {-15, 3, -13, 4}, {-16, 3, -14, 4}, {-15, 3, -14, 5}, {-15, 3, -14, 5}, {-15, 2, -13, 3}, {-15, 3, -14, 5},
    {-15, 1, -13, 3},
    {-15, 1, -12, 3},
    {-19, 1, -15, 3},
    {-19, 1, -15, 3},
    {-17, 3, -15, 4},
};
constexpr BattleGround::Point kAtLampstairYard[] = {
    {-56064, 15853, -7274}, {-56460, 15857, -7156}, {-56784, 16039, -7157}, {-57055, 16385, -7245},
};
constexpr BattleGround::Point kAtLampstairPosts[] = {
    {-56064, 15853, -7274}, {-56196, 15692, -7226}, {-56937, 15751, -7084}, {-57214, 15947, -7084}, {-50967, 7853, -6673}, {-51206, 7608, -6675},
    {-66086, 17322, -5790}, {-66420, 17430, -5829}, {-54752, 11171, -6648}, {-60258, 11626, -5526}, {-59761, 11450, -5481}, {-58048, 13698, -6202},
    {-58442, 13322, -5979}, {-56390, 15586, -7165}, {-56038, 15268, -7188}, {-50204, 6798, -6592}, {-59718, 16463, -6420}, {-54771, 13510, -6883},
    {-59008, 15027, -6278}, {-55831, 12389, -6537}, {-58129, 18027, -7068}, {-54312, 15822, -7518}, {-61030, 15501, -5806}, {-56342, 17386, -7703},
    {-56058, 10394, -6441}, {-53782, 14479, -7232},
};
constexpr BattleGround::Point kAtLampstairGoals[] = {
    {-56092, 15540, -7229}, {-56311, 13773, -6733}, {-57771, 16811, -6987}, {-57792, 12416, -5769}, {-58227, 13482, -6083}, {-55224, 12263, -6604},
    {-59718, 16463, -6420}, {-60089, 11382, -5583},
};
constexpr BattleGround::Point kAtReedholmFields[] = {
    {-12493, -11308, -5948}, {-16683, -4480, -5731}, {-12469, -14932, -6268}, {-14016, -16896, -6381}, {-14521, -5530, -5759}, {-12890, -8978, -5541},
    {-19819, -17472, -5868}, {-22805, -17707, -6332}, {-24896, -15808, -6015}, {-16683, -16747, -5936},
    {-22492, -16232, -6276}, // to Reedholm The Reed Gate
};
constexpr BattleGround::Box kAtReedholmFieldWays[] = {
    {-5, -3, -4, -3}, {-5, -3, -5, -2}, {-5, -4, -4, -3}, {-5, -5, -4, -3}, {-5, -3, -4, -2}, {-5, -3, -4, -3}, {-6, -5, -5, -3}, {-6, -5, -5, -3}, {-7, -4, -5, -3}, {-5, -5, -4, -3},
    {-6, -4, -5, -3},
};
constexpr BattleGround::Point kAtReedholmYard[] = {
    {-19422, -9983, -6442}, {-19159, -9974, -6433}, {-18868, -10046, -6405}, {-18195, -10165, -6182},
};
constexpr BattleGround::Point kAtReedholmPosts[] = {
    {-19159, -9974, -6433}, {-18498, -10019, -6177}, {-20715, -12810, -6151}, {-20926, -13412, -6207}, {-20321, -11080, -6401}, {-19644, -11746, -6312},
    {-19869, -11909, -6289}, {-19889, -11239, -6400}, {-19442, -11033, -6420}, {-19422, -9983, -6442}, {-19448, -10542, -6462}, {-17555, -8520, -6024},
    {-20500, -11856, -6237}, {-20083, -9824, -6462}, {-20955, -11015, -6333}, {-20089, -10523, -6475}, {-15862, -13197, -6127}, {-23417, -8328, -6408},
    {-20412, -6572, -5911}, {-18773, -15445, -5567}, {-15303, -10347, -5846}, {-23213, -10611, -6337},
};
constexpr BattleGround::Point kAtReedholmGoals[] = {
    {-19510, -10280, -6462}, {-20087, -10414, -6475}, {-20083, -9824, -6462}, {-19889, -11239, -6400}, {-19730, -10980, -6438}, {-20955, -11015, -6333},
    {-20500, -11856, -6237}, {-19951, -11680, -6306},
};
constexpr BattleGround::Point kAtHarkfallFields[] = {
    {-105508, 9337, -1597}, {-91564, 8064, -2250}, {-104341, 11520, -1079}, {-105323, 6933, -629}, {-100523, 3925, 247}, {-104512, 4416, -77},
    {-98921, 4278, 132}, // to Harkfall West Gate
    {-103894, 19010, -1097}, // to Harkfall North Gate
    {-98146, 20333, -3020}, // to Harkfall North Gate
    {-90884, 6016, -1935}, // to Harkfall East Gate
    {-92087, 11481, -2434}, // to Harkfall East Gate
    {-95434, 3933, -594}, // to Harkfall The Quiet Door
    {-93392, 6585, -1343}, // to Harkfall The Quiet Door
};
constexpr BattleGround::Box kAtHarkfallFieldWays[] = {
    {-26, 2, -24, 2}, {-25, 1, -23, 2}, {-26, 2, -24, 2}, {-26, 1, -24, 2}, {-25, 0, -24, 2}, {-26, 1, -24, 2},
    {-25, 1, -24, 2},
    {-26, 2, -24, 4},
    {-25, 2, -24, 4},
    {-24, 1, -23, 2},
    {-24, 2, -23, 2},
    {-24, 0, -24, 2},
    {-24, 1, -23, 2},
};
constexpr BattleGround::Point kAtHarkfallYard[] = {
    {-99853, 9451, -1379}, {-99874, 9308, -1380}, {-100411, 9269, -1437}, {-100827, 8969, -1388},
};
constexpr BattleGround::Point kAtHarkfallPosts[] = {
    {-99883, 9149, -1352}, {-99835, 9613, -1341}, {-101120, 18508, -1700}, {-100747, 18422, -1715}, {-93150, 8465, -1967}, {-92982, 8100, -1918},
    {-102533, 11884, -1168}, {-102656, 12459, -1062}, {-95957, 7177, -943}, {-96253, 7378, -948}, {-100008, 12116, -1276}, {-97428, 9533, -1125},
    {-96908, 9532, -1176}, {-97941, 10542, -1288}, {-98558, 10722, -1212}, {-99173, 9591, -1267}, {-99375, 9866, -1253}, {-103318, 9100, -1456},
    {-98769, 8257, -850}, {-97686, 8491, -1011}, {-96700, 14149, -1431}, {-101419, 6741, -687}, {-95303, 11755, -1487}, {-99355, 14380, -1441}, {-99648, 5781, -179},
    {-95121, 8778, -1605},
};
constexpr BattleGround::Point kAtHarkfallGoals[] = {
    {-99492, 9652, -1261}, {-99477, 10990, -1237}, {-99326, 8600, -1002}, {-98219, 8448, -837}, {-98232, 10562, -1280}, {-98558, 11520, -1187},
    {-97333, 11294, -1375}, {-97147, 9512, -1143},
};
constexpr BattleGround::Point kAtKeelhomeFields[] = {
    {-15819, 110157, -13387}, {-15189, 112491, -13341}, {-13897, 108362, -12676}, {-15275, 115008, -13726}, {-12853, 106208, -12037}, {-14989, 117383, -14004},
    {-17324, 113538, -13559}, {-14336, 119723, -13925},
    {-2471, 111395, -13923}, // to Keelhome Dawnstar Gate
    {-1626, 116486, -13936}, // to Keelhome Dawnstar Gate
    {-14080, 110507, -13261}, // to Keelhome West Gate
    {-816, 109834, -13952}, // to Keelhome Slip Gate
    {-5143, 117341, -13899}, // to Keelhome Strand Gate
    {-13440, 116906, -14002}, // to Keelhome Strand Gate
    {-7067, 104803, -12098}, // to Keelhome Goat Gate
};
constexpr BattleGround::Box kAtKeelhomeFieldWays[] = {
    {-4, 26, -3, 27}, {-4, 27, -3, 27}, {-4, 26, -3, 27}, {-4, 27, -3, 28}, {-4, 25, -3, 27}, {-4, 27, -3, 28},
    {-5, 27, -3, 27}, {-4, 27, -3, 29},
    {-3, 27, -1, 27},
    {-3, 27, -1, 28},
    {-4, 26, -3, 27},
    {-3, 26, -1, 27},
    {-3, 27, -2, 28},
    {-4, 27, -3, 28},
    {-3, 25, -2, 27},
};
constexpr BattleGround::Point kAtKeelhomeYard[] = {
    {-12282, 113345, -13389}, {-12504, 113724, -13442}, {-12974, 113583, -13408}, {-13442, 113294, -13393},
};
constexpr BattleGround::Point kAtKeelhomePosts[] = {
    {-1222, 113988, -13854}, {-1216, 113502, -13889}, {-12504, 113724, -13442}, {-12606, 113920, -13444}, {-3046, 112166, -13843}, {-3228, 112060, -13810},
    {-8234, 116407, -13660}, {-8712, 116351, -13728}, {-9982, 106351, -12475}, {-9542, 106368, -12487}, {-4568, 109039, -13009}, {-6095, 112009, -13335},
    {-6695, 112072, -13310}, {-8739, 113684, -13383}, {-8159, 113909, -13452}, {-12342, 113537, -13418}, {-11986, 113364, -13375}, {-13858, 115115, -13728},
    {-9909, 110772, -13269}, {-10854, 115217, -13599}, {-12585, 110709, -13256}, {-7576, 109939, -13147}, {-10645, 108928, -13136}, {-12369, 115920, -13655},
    {-13242, 112178, -13262}, {-11234, 110397, -13205},
};
constexpr BattleGround::Point kAtKeelhomeGoals[] = {
    {-12062, 113658, -13420}, {-10172, 113937, -13397}, {-9683, 110894, -13302}, {-9038, 112610, -13276}, {-8429, 113707, -13375}, {-9975, 115622, -13700},
    {-11416, 110639, -13217}, {-6392, 111992, -13313},
};
constexpr BattleGround::Point kAtSteamholtFields[] = {
    {116847, -22700, -10136}, {113835, -16085, -10806}, {115130, -12245, -11203}, {113835, -18453, -10135}, {115200, -20736, -10112}, {112320, -14123, -11419},
    {117803, -24875, -10149}, {112789, -20565, -10113}, {120939, -24960, -9812},
    {115374, -13883, -11080}, // to Steamholt Lantern Gate
    {129067, -6869, -10413}, // to Steamholt Back Door
    {124306, -8912, -10258}, // to Steamholt Back Door
};
constexpr BattleGround::Box kAtSteamholtFieldWays[] = {
    {28, -6, 29, -5}, {27, -5, 29, -4}, {28, -5, 29, -3}, {27, -5, 29, -5}, {28, -6, 29, -5}, {27, -5, 29, -4}, {28, -7, 29, -5}, {27, -6, 29, -5}, {28, -7, 29, -5},
    {28, -5, 29, -4},
    {29, -5, 31, -2},
    {29, -5, 30, -2},
};
constexpr BattleGround::Point kAtSteamholtYard[] = {
    {118553, -18038, -10110}, {118219, -18297, -10112}, {117828, -18279, -10120}, {117247, -18219, -10124},
};
constexpr BattleGround::Point kAtSteamholtPosts[] = {
    {118067, -18305, -10113}, {117967, -18555, -10062}, {126724, -9131, -10457}, {126596, -9003, -10449}, {122153, -14293, -10152}, {121641, -14210, -10146},
    {121876, -14423, -10131}, {120133, -18043, -10144}, {120635, -17972, -10120}, {119010, -18275, -10104}, {118381, -18268, -10109}, {115777, -13985, -11053},
    {118646, -14967, -10259}, {123091, -17006, -9887}, {120852, -19986, -9765}, {120577, -15923, -10076}, {117766, -16495, -10168}, {122521, -18585, -9902},
    {120097, -14375, -10140}, {119403, -19883, -9852}, {118130, -12777, -10594}, {115746, -17299, -10256}, {120824, -12528, -10476}, {116160, -15637, -10877},
    {117141, -20032, -10051}, {124522, -16469, -9978},
};
constexpr BattleGround::Point kAtSteamholtGoals[] = {
    {118698, -18208, -10107}, {117466, -15441, -10348}, {119143, -13983, -10237}, {120055, -16131, -10046}, {120378, -17858, -10143}, {121139, -19911, -9776},
    {123091, -17006, -9887}, {121638, -14498, -10113},
};
constexpr BattleGround::Point kAtAskwellFields[] = {
    {132779, 66752, -8252}, {133772, 69051, -8662}, {136043, 73365, -9139}, {132715, 66880, -8231}, {133194, 69182, -8566}, {133163, 71488, -8458},
    {135680, 72640, -9038},
    {148587, 64747, -9686}, // to Askwell Stair Gate
    {148619, 59787, -10153}, // to Askwell Stair Gate
    {140737, 72648, -9245}, // to Askwell Watch Gate
    {144515, 72196, -9297}, // to Askwell Watch Gate
    {144336, 57392, -10450}, // to Askwell The Back Door
};
constexpr BattleGround::Box kAtAskwellFieldWays[] = {
    {32, 16, 34, 16}, {32, 16, 34, 16}, {32, 16, 34, 17}, {32, 16, 34, 16}, {32, 16, 34, 16}, {32, 16, 34, 17},
    {32, 16, 34, 17},
    {34, 15, 36, 16},
    {34, 14, 36, 16},
    {34, 16, 34, 17},
    {34, 16, 35, 17},
    {34, 14, 35, 16},
};
constexpr BattleGround::Point kAtAskwellYard[] = {
    {135644, 66734, -8630}, {135510, 66728, -8633}, {135228, 66506, -8605}, {134831, 66668, -8624},
};
constexpr BattleGround::Point kAtAskwellPosts[] = {
    {134996, 66445, -8597}, {135303, 66705, -8621}, {146688, 61925, -9920}, {146408, 62264, -9912}, {142533, 70329, -9188}, {142801, 70308, -9193},
    {144140, 60957, -9920}, {144295, 60836, -9922}, {142635, 68907, -9120}, {143232, 64441, -9461}, {143030, 63988, -9498}, {140966, 66137, -8970},
    {140709, 66485, -8984}, {135549, 66959, -8625}, {135560, 66526, -8642}, {142014, 72003, -9240}, {138430, 69368, -8402}, {138105, 64779, -8840},
    {137835, 67129, -8572}, {140074, 64029, -9192}, {140528, 69045, -8839}, {136537, 68631, -8514}, {136369, 64464, -8670}, {135531, 65301, -8386},
    {136559, 65971, -8665}, {136620, 67494, -8499},
};
constexpr BattleGround::Point kAtAskwellGoals[] = {
    {135760, 66710, -8630}, {138551, 67005, -8771}, {138003, 64851, -8834}, {140709, 66485, -8984}, {140660, 66129, -8966}, {138430, 69368, -8402},
    {140074, 64029, -9192}, {143180, 64190, -9498},
};
constexpr BattleGround::Point kAtEmberwardFields[] = {
    {37669, 25409, -7617}, {37779, 27956, -7892}, {43371, 34603, -9012}, {38136, 30324, -8140}, {41387, 33237, -8731}, {37438, 22393, -7220},
    {38487, 32725, -8627},
    {52867, 32995, -8226}, // to Emberward Barrow Gate
    {52175, 27110, -6784}, // to Emberward Barrow Gate
    {35221, 22464, -7183}, // to Emberward Goat Door
    {44078, 40519, -9111}, // to Emberward Spruce Gate
    {49778, 41101, -9394}, // to Emberward Spruce Gate
};
constexpr BattleGround::Box kAtEmberwardFieldWays[] = {
    {9, 6, 10, 6}, {9, 6, 10, 6}, {9, 6, 10, 8}, {9, 6, 10, 7}, {9, 6, 10, 8}, {9, 5, 10, 6},
    {9, 6, 10, 7},
    {10, 6, 12, 8},
    {10, 6, 12, 7},
    {8, 5, 10, 6},
    {10, 6, 11, 9},
    {10, 6, 12, 10},
};
constexpr BattleGround::Point kAtEmberwardYard[] = {
    {41204, 27579, -7953}, {41015, 27283, -7931}, {40931, 27540, -7968}, {40530, 27467, -7974},
};
constexpr BattleGround::Point kAtEmberwardPosts[] = {
    {41204, 27579, -7953}, {40965, 27259, -7925}, {41027, 28210, -7996}, {41017, 27896, -7989}, {44551, 33958, -8790}, {44687, 33746, -8722}, {50854, 30003, -7333},
    {51031, 30108, -7364}, {38734, 21847, -6984}, {38532, 22064, -7058}, {48626, 25330, -6554}, {46736, 28183, -7331}, {46346, 27934, -7456}, {44284, 27132, -7678},
    {44389, 27413, -7693}, {41715, 27622, -7944}, {41794, 27359, -7922}, {38833, 28359, -8024}, {42795, 24704, -7432}, {42923, 30315, -8424}, {45752, 23468, -6735},
    {45786, 30640, -7767}, {40518, 24892, -7345}, {40552, 30334, -8484}, {46812, 24993, -6676}, {43947, 23104, -6886},
};
constexpr BattleGround::Point kAtEmberwardGoals[] = {
    {41488, 27432, -7935}, {43235, 26197, -7771}, {42419, 30177, -8534}, {44690, 28446, -7688}, {44568, 27187, -7675}, {42795, 24704, -7432}, {44971, 25366, -7188},
    {46528, 28062, -7368},
};
constexpr BattleGround::Point kAtEmberstepFields[] = {
    {212694, -112430, 8230}, {211728, -111765, 7821}, {211512, -111391, 7775}, {213639, -112314, 8311}, {199735, -110110, 7427}, {202861, -113065, 7323},
    {201685, -115264, 8533}, {198665, -107955, 7741}, {202102, -110677, 7242},
};
constexpr BattleGround::Box kAtEmberstepFieldWays[] = {
    {50, -28, 51, -28}, {50, -28, 51, -28}, {50, -28, 51, -28}, {50, -28, 52, -28}, {48, -28, 51, -27}, {49, -28, 51, -28}, {49, -29, 51, -28}, {48, -28, 51, -27}, {49, -28, 51, -28},
};
constexpr BattleGround::Point kAtEmberstepYard[] = {
    {209439, -111143, 7532}, {209753, -111244, 7569}, {210230, -111074, 7651}, {210822, -111140, 7769},
};
constexpr BattleGround::Point kAtEmberstepPosts[] = {
    {203903, -111838, 7088}, {203806, -112051, 7079}, {209199, -111093, 7509}, {209472, -111397, 7544}, {203923, -112740, 7068}, {203793, -113147, 7100},
    {205443, -111916, 7186}, {203885, -111214, 7312}, {204177, -111297, 7265}, {206354, -111542, 7290}, {206870, -111311, 7336}, {209439, -111143, 7532},
    {208853, -111232, 7527}, {210090, -111806, 7761}, {207862, -112364, 7519}, {206271, -112754, 7402}, {205189, -112959, 7346}, {207458, -110597, 7486},
    {208755, -112248, 7540}, {207877, -111509, 7398}, {210945, -112186, 7778},
};
constexpr BattleGround::Point kAtEmberstepGoals[] = {
    {209100, -111127, 7507}, {207951, -112345, 7519}, {207458, -110597, 7486}, {205629, -111619, 7234}, {206564, -111320, 7313}, {206524, -112701, 7454},
    {205189, -112959, 7346}, {203969, -111512, 7225},
};
constexpr BattleGround::Point kAtRainkeepFields[] = {
    {-117533, -28080, 661}, {-119381, -25429, 1388}, {-120725, -23317, 700}, {-127680, -21931, 1533}, {-129920, -22656, 2185}, {-120008, -25747, 1286},
    {-117533, -28080, 661}, {-123038, -23465, 775}, {-120725, -23211, 665}, {-127808, -22080, 1623},
    {-130620, -29765, 1036}, // to Rainkeep The Open Arch
};
constexpr BattleGround::Box kAtRainkeepFieldWays[] = {
    {-31, -7, -29, -7}, {-31, -7, -30, -7}, {-31, -7, -30, -6}, {-32, -7, -31, -6}, {-32, -7, -31, -6}, {-31, -7, -30, -7}, {-31, -7, -29, -7}, {-31, -7, -31, -6}, {-31, -7, -30, -6}, {-32, -7, -31, -6},
    {-32, -8, -31, -7},
};
constexpr BattleGround::Point kAtRainkeepYard[] = {
    {-124618, -26773, 998}, {-124910, -26435, 931}, {-124782, -26067, 852}, {-124256, -26361, 887},
};
constexpr BattleGround::Point kAtRainkeepPosts[] = {
    {-124951, -27256, 1068}, {-124747, -27439, 1056}, {-125358, -28134, 1375}, {-125405, -28353, 1361}, {-125223, -27362, 1120}, {-124940, -29518, 1116},
    {-125516, -29395, 1195}, {-124681, -28292, 1063}, {-125205, -28390, 1308}, {-124415, -27174, 1019}, {-124543, -26810, 1014}, {-123341, -26198, 872},
    {-126358, -27492, 1480}, {-123861, -27684, 1041}, {-124153, -28089, 1043}, {-126387, -27936, 1539}, {-126084, -23856, 1109}, {-120592, -27456, 1314},
    {-123908, -24155, 922}, {-121408, -25728, 1035}, {-128265, -27959, 1502}, {-121674, -28515, 1523},
};
constexpr BattleGround::Point kAtRainkeepGoals[] = {
    {-124714, -27189, 1049}, {-124116, -27325, 979}, {-125516, -27238, 1163}, {-126690, -28628, 1422}, {-124970, -28312, 1215}, {-124020, -27954, 1067},
    {-126358, -27492, 1480}, {-125225, -29436, 1152},
};
constexpr BattleGround::Point kAtReedhavenFields[] = {
    {-48107, 83790, -13884}, {-48768, 72725, -14012}, {-45740, 78998, -14017}, {-59090, 74449, -14011}, {-45807, 83168, -13684}, {-48342, 86134, -13890},
    {-46667, 77387, -13983}, // to Reedhaven Lantern Gate
    {-59686, 86741, -13812}, // to Reedhaven The Eel Door
    {-58586, 88787, -13931}, // to Reedhaven The Eel Door
};
constexpr BattleGround::Box kAtReedhavenFieldWays[] = {
    {-13, 19, -12, 20}, {-13, 17, -12, 19}, {-13, 19, -12, 19}, {-15, 18, -13, 19}, {-13, 19, -12, 20}, {-13, 19, -12, 21},
    {-13, 18, -12, 19},
    {-15, 19, -13, 21},
    {-15, 19, -13, 21},
};
constexpr BattleGround::Point kAtReedhavenYard[] = {
    {-51135, 79122, -14031}, {-50831, 79165, -14017}, {-50487, 79582, -13997}, {-50047, 79460, -14015},
};
constexpr BattleGround::Point kAtReedhavenPosts[] = {
    {-50487, 79582, -13997}, {-50268, 79170, -14005}, {-56196, 75893, -14013}, {-56363, 76059, -14012}, {-56885, 85711, -13768}, {-57212, 85517, -13902},
    {-53504, 80080, -13936}, {-52979, 78321, -13861}, {-53410, 77962, -13800}, {-51695, 78707, -13966}, {-52128, 78426, -13908}, {-51043, 79396, -14023},
    {-51728, 79529, -13966}, {-55426, 74705, -14024}, {-52401, 77047, -13690}, {-52895, 79321, -13936}, {-51482, 77270, -13748}, {-53746, 78831, -13936},
    {-51904, 80388, -13968}, {-51135, 77985, -13777}, {-48746, 75741, -14036}, {-49594, 82490, -13716}, {-53181, 83015, -13940}, {-56345, 80603, -13997},
    {-47658, 78244, -14047}, {-48257, 80584, -13635},
};
constexpr BattleGround::Point kAtReedhavenGoals[] = {
    {-51380, 79440, -13990}, {-51904, 80388, -13968}, {-50815, 78635, -13979}, {-52926, 79096, -13936}, {-51835, 78446, -13921}, {-51482, 77270, -13748},
    {-52401, 77047, -13690}, {-53270, 78250, -13842},
};
constexpr BattleGround::Point kAtNewhearthFields[] = {
    {3699, -76935, 4081}, {8429, -81196, 5642}, {1446, -76157, 3533}, {6727, -78390, 4772}, {4570, -74797, 4381}, {7023, -83613, 6656}, {10541, -82309, 6704},
    {6677, -75947, 4910}, {-405, -74752, 3631},
};
constexpr BattleGround::Box kAtNewhearthFieldWays[] = {
    {0, -21, 0, -19}, {0, -21, 2, -20}, {0, -21, 0, -19}, {0, -21, 1, -20}, {0, -21, 1, -19}, {0, -21, 1, -21}, {0, -21, 2, -20}, {0, -21, 1, -19}, {-1, -21, 0, -19},
};
constexpr BattleGround::Point kAtNewhearthYard[] = {
    {1584, -83265, 5132}, {1498, -82930, 5089}, {1315, -82694, 5097}, {1153, -82230, 5093},
};
constexpr BattleGround::Point kAtNewhearthPosts[] = {
    {1540, -84321, 5258}, {1845, -84046, 5273}, {1651, -80674, 4912}, {1216, -80452, 4968}, {1490, -82826, 5107}, {1612, -83106, 5116}, {1421, -83205, 5103},
    {1742, -83349, 5164}, {1506, -83452, 5135}, {1757, -83520, 5197}, {1922, -83586, 5232}, {6216, -82324, 6456}, {2591, -82927, 5233}, {575, -82915, 4915},
    {1109, -82118, 5087}, {813, -83492, 4914}, {1074, -83964, 5040}, {1010, -82974, 5002}, {4999, -85705, 6577}, {-1164, -81106, 5010}, {3267, -79001, 4270},
    {6006, -84175, 6475}, {1525, -79013, 4505}, {4884, -82148, 6602},
};
constexpr BattleGround::Point kAtNewhearthGoals[] = {
    {1746, -83226, 5151}, {1074, -83964, 5040}, {1109, -82118, 5087}, {1478, -83056, 5094}, {1574, -83048, 5107}, {587, -83258, 4888}, {2591, -82927, 5233},
    {1403, -82869, 5082},
};
constexpr BattleGround::Point kAtSaltrimeFields[] = {
    {-86443, 126714, -13297}, {-86786, 129117, -13640}, {-86763, 131755, -13972}, {-88171, 133867, -14087}, {-86443, 126714, -13297}, {-85606, 131385, -13840},
    {-85578, 128878, -13443}, {-87885, 130940, -13955}, {-87915, 128491, -13818}, {-87936, 133248, -14003},
    {-68267, 130297, -11694}, // to Saltrime East Gate
    {-72245, 132412, -12455}, // to Saltrime East Gate
    {-74267, 127529, -12846}, // to Saltrime Fell Gate
    {-76399, 134812, -13980}, // to Saltrime Bay Gate
    {-74872, 136730, -13980}, // to Saltrime Long Pier Gate
};
constexpr BattleGround::Box kAtSaltrimeFieldWays[] = {
    {-22, 30, -20, 32}, {-22, 31, -20, 32}, {-22, 31, -20, 32}, {-22, 31, -20, 32}, {-22, 30, -20, 32}, {-21, 31, -20, 32}, {-21, 31, -20, 32}, {-22, 31, -20, 32}, {-22, 31, -20, 32}, {-22, 31, -20, 32},
    {-20, 31, -17, 31},
    {-20, 31, -18, 32},
    {-20, 30, -19, 31},
    {-20, 31, -19, 32},
    {-20, 31, -19, 33},
};
constexpr BattleGround::Point kAtSaltrimeYard[] = {
    {-83030, 131277, -13478}, {-83441, 131333, -13517}, {-83848, 131290, -13533}, {-84649, 131200, -13657},
};
constexpr BattleGround::Point kAtSaltrimePosts[] = {
    {-83030, 131277, -13478}, {-83176, 131432, -13505}, {-71929, 130167, -12681}, {-71911, 129652, -12623}, {-77396, 127453, -13162}, {-77559, 127540, -13153},
    {-77665, 131352, -13855}, {-78193, 131192, -13779}, {-75843, 134299, -13872}, {-75797, 134666, -13887}, {-81993, 133153, -13749}, {-82209, 133276, -13741},
    {-74212, 137462, -13825}, {-74210, 137161, -13827}, {-76389, 130164, -13307}, {-77376, 128448, -13255}, {-77675, 128960, -13307}, {-81112, 130702, -13374},
    {-80875, 131200, -13509}, {-83014, 131838, -13581}, {-82570, 131695, -13598}, {-72216, 132970, -12618}, {-83457, 127029, -12552}, {-84753, 129393, -13455},
    {-81183, 134902, -13966}, {-84907, 131264, -13701}, {-84060, 133209, -13882}, {-83934, 130299, -13454},
};
constexpr BattleGround::Point kAtSaltrimeGoals[] = {
    {-82832, 131592, -13543}, {-84213, 130568, -13509}, {-81039, 133389, -13823}, {-79776, 129642, -13249}, {-80900, 130913, -13444}, {-83757, 128889, -13264},
    {-78804, 131738, -13812}, {-77512, 128722, -13270},
};
constexpr BattleGround::Point kAtRopeholdFields[] = {
    {-152277, 111323, -13924}, {-150165, 110229, -13626}, {-154805, 112414, -13893}, {-160760, 111828, -13892}, {-158933, 113579, -14037}, {-152391, 110480, -13676},
    {-150144, 111189, -13776}, {-154287, 111906, -13864}, {-160760, 111828, -13892}, {-150635, 108821, -13079},
    {-166739, 108523, -13908}, // to Ropehold West Gate
    {-166171, 101010, -13928}, // to Ropehold Quiet Gate
};
constexpr BattleGround::Box kAtRopeholdFieldWays[] = {
    {-39, 25, -38, 27}, {-39, 25, -37, 26}, {-39, 25, -38, 27}, {-40, 25, -38, 27}, {-39, 25, -38, 27}, {-39, 25, -38, 26}, {-39, 25, -37, 27}, {-39, 25, -38, 27}, {-40, 25, -38, 27}, {-39, 25, -37, 26},
    {-41, 25, -39, 26},
    {-41, 24, -39, 25},
};
constexpr BattleGround::Point kAtRopeholdYard[] = {
    {-155388, 105596, -13174}, {-155205, 105617, -13173}, {-154847, 105594, -13150}, {-154502, 105729, -13108},
};
constexpr BattleGround::Point kAtRopeholdPosts[] = {
    {-155251, 105461, -13158}, {-155388, 105596, -13174}, {-165758, 105567, -13495}, {-165858, 105192, -13512}, {-162448, 108478, -13798}, {-162108, 108323, -13722},
    {-159442, 108598, -13711}, {-159456, 108393, -13716}, {-163560, 100060, -13395}, {-163994, 100417, -13526}, {-160948, 104963, -12882}, {-158863, 105660, -12913},
    {-158447, 105265, -12742}, {-156995, 105371, -13080}, {-156949, 105584, -13122}, {-155788, 105826, -13180}, {-155954, 105465, -13159}, {-155264, 111053, -13873},
    {-157461, 107520, -13782}, {-157616, 103704, -12210}, {-153707, 108181, -13533}, {-154130, 103143, -11667}, {-159687, 103083, -12570}, {-157474, 101681, -11596},
    {-153323, 104832, -11563}, {-155215, 109171, -13917},
};
constexpr BattleGround::Point kAtRopeholdGoals[] = {
    {-155632, 105552, -13191}, {-155736, 106840, -13477}, {-156712, 104378, -12944}, {-157618, 106922, -13561}, {-157242, 105552, -13087}, {-156642, 107266, -13740},
    {-157900, 103777, -12210}, {-158572, 105552, -12875},
};
constexpr BattleGround::Point kAtBirchwaterFields[] = {
    {167575, -72202, 8460}, {166533, -70494, 8063}, {165790, -68272, 8189}, {165653, -72704, 8451}, {167661, -68755, 8074}, {163978, -66972, 8117},
    {166537, -66497, 7973}, {164572, -74738, 8467},
    {146424, -64236, 10486}, // to Birchwater Wolf Gate
    {146680, -66082, 10313}, // to Birchwater Wolf Gate
    {146559, -67683, 10650}, // to Birchwater Wolf Gate
    {141769, -77492, 10947}, // to Birchwater Apple Gate
    {140037, -77881, 10929}, // to Birchwater Apple Gate
    {141085, -76136, 11061}, // to Birchwater Apple Gate
};
constexpr BattleGround::Box kAtBirchwaterFieldWays[] = {
    {39, -18, 40, -18}, {39, -18, 40, -18}, {39, -18, 40, -17}, {39, -18, 40, -18}, {39, -18, 40, -17}, {39, -18, 40, -17},
    {39, -18, 40, -17}, {39, -19, 40, -18},
    {35, -17, 36, -16},
    {35, -17, 36, -17},
    {35, -17, 36, -17},
    {34, -19, 35, -19},
    {34, -20, 35, -19},
    {34, -19, 35, -19},
};
constexpr BattleGround::Point kAtBirchwaterYard[] = {
    {163977, -70599, 8218}, {164322, -70636, 8167}, {164973, -70839, 8085}, {165282, -71223, 8144},
};
constexpr BattleGround::Point kAtBirchwaterPosts[] = {
    {163235, -70106, 8183}, {162983, -70498, 8216}, {149628, -66677, 9896}, {149517, -67207, 9896}, {144541, -77178, 10872}, {144542, -77511, 10872},
    {156011, -70363, 9897}, {149966, -77774, 12368}, {150200, -78008, 12368}, {156504, -74632, 9898}, {156227, -74328, 9897}, {162139, -71289, 8216},
    {162225, -71015, 8216}, {162372, -72271, 8216}, {160359, -82765, 9896}, {156557, -62258, 9896}, {145515, -71340, 9896}, {147905, -83049, 11856},
    {151168, -61568, 9896}, {151090, -72260, 9896}, {156177, -79824, 9896}, {159403, -66560, 8080}, {160366, -77638, 9896}, {153962, -65835, 9896},
    {147669, -74582, 10872}, {152747, -75477, 10864}, {147973, -63098, 9896}, {158930, -72019, 9058}, {156820, -83013, 9896}, {162924, -75690, 8216},
    {147565, -79876, 12696}, {148355, -70116, 9896}, {153260, -69362, 9896}, {156802, -65256, 9896}, {153975, -72374, 9896}, {159573, -69333, 8968},
    {163819, -65600, 8036}, {166302, -72100, 8501}, {142347, -74582, 11171}, {146481, -67536, 10645}, {145429, -62106, 11265}, {144933, -80484, 10520},
};
constexpr BattleGround::Point kAtBirchwaterGoals[] = {
    {162437, -71240, 8218}, {148345, -69934, 9896}, {160359, -82765, 9896}, {155605, -75819, 9904}, {156183, -74663, 9900}, {148744, -61687, 9896},
    {156094, -65837, 9896}, {149918, -78058, 12453},
};
constexpr BattleGround::Point kAtRainboughFields[] = {
    {-50629, -71280, -1447}, {-49941, -68864, -823}, {-49832, -73515, -1983}, {-47632, -68060, -740}, {-52310, -73013, -1483}, {-49579, -66581, -502},
    {-52864, -75394, -2217}, {-49899, -69077, -825}, {-50629, -71280, -1447}, {-49320, -73515, -2159},
    {-58723, -75493, -291}, // to Rainbough Timber Gate
    {-61532, -78188, -496}, // to Rainbough Timber Gate
};
constexpr BattleGround::Box kAtRainboughFieldWays[] = {
    {-14, -18, -13, -17}, {-14, -17, -13, -17}, {-14, -18, -13, -17}, {-14, -17, -12, -17}, {-14, -18, -13, -17}, {-14, -17, -13, -17}, {-14, -19, -13, -17}, {-14, -17, -13, -17}, {-14, -18, -13, -17}, {-14, -18, -13, -17},
    {-16, -19, -14, -17},
    {-16, -20, -14, -17},
};
constexpr BattleGround::Point kAtRainboughYard[] = {
    {-54520, -67303, -979}, {-54284, -67480, -984}, {-53759, -67406, -953}, {-53405, -67684, -995},
};
constexpr BattleGround::Point kAtRainboughPosts[] = {
    {-54382, -67711, -1010}, {-54520, -67303, -979}, {-61811, -74532, -695}, {-61439, -74337, -735}, {-56447, -72878, -1604}, {-56446, -72366, -1592},
    {-58966, -70539, -1261}, {-57206, -68532, -1075}, {-57051, -68651, -1117}, {-56990, -67544, -793}, {-57224, -67658, -800}, {-55073, -67091, -960},
    {-55188, -67403, -968}, {-55826, -72903, -1415}, {-56297, -65875, -475}, {-55061, -69120, -1071}, {-56186, -69735, -1429}, {-57694, -66638, -640},
    {-55902, -68228, -1057}, {-56358, -66872, -695}, {-52113, -69895, -1126}, {-54432, -63769, 434}, {-51725, -67365, -969}, {-59463, -65004, -397},
    {-59797, -68280, -635}, {-54021, -71473, -1164},
};
constexpr BattleGround::Point kAtRainboughGoals[] = {
    {-54874, -67278, -962}, {-56297, -65875, -475}, {-54767, -69098, -1066}, {-56419, -68359, -1102}, {-56862, -67768, -855}, {-56186, -69735, -1429},
    {-57694, -66638, -640}, {-56932, -68447, -1083},
};
constexpr BattleGround::Point kAtLambsrestFields[] = {
    {10752, 34261, -747}, {12843, 36160, -993}, {6376, 35401, 183}, {8405, 34219, -488}, {4032, 34196, 751}, {4437, 36695, 1255}, {2157, 36027, 1250},
    {811, 38037, 1720},
    {14433, 48465, -931}, // to Lambsrest East Gate
    {14165, 39480, -1022}, // to Lambsrest East Gate
    {579, 41784, 2379}, // to Lambsrest Ewe's Door
    {1141, 46928, 2358}, // to Lambsrest Ewe's Door
};
constexpr BattleGround::Box kAtLambsrestFieldWays[] = {
    {2, 8, 2, 10}, {2, 8, 3, 10}, {1, 8, 2, 10}, {2, 8, 2, 10}, {0, 8, 2, 10}, {1, 8, 2, 10}, {0, 8, 2, 10}, {0, 8, 2, 10},
    {2, 10, 3, 11},
    {2, 9, 3, 11},
    {0, 10, 2, 10},
    {0, 10, 2, 11},
};
constexpr BattleGround::Point kAtLambsrestYard[] = {
    {9517, 37706, -119}, {9607, 37588, -134}, {9676, 37326, -250}, {9608, 36973, -127},
};
constexpr BattleGround::Point kAtLambsrestPosts[] = {
    {9767, 37741, -162}, {9517, 37706, -119}, {12672, 45227, -572}, {13037, 45319, -666}, {2623, 43719, 1949}, {2380, 43925, 2043}, {7741, 44488, 584},
    {8256, 44307, 569}, {8205, 43709, 508}, {8391, 41454, 446}, {8589, 41613, 420}, {9740, 38148, -157}, {9196, 37971, -48}, {14118, 46770, -563},
    {12033, 41343, -371}, {6203, 38517, 641}, {10274, 40182, -370}, {8470, 39499, 161}, {11692, 39311, -665}, {10453, 41813, -149}, {4459, 40176, 1348},
    {11513, 43148, -351}, {11446, 37751, -563}, {7556, 37840, 390}, {8535, 36779, 173}, {5673, 39687, 825},
};
constexpr BattleGround::Point kAtLambsrestGoals[] = {
    {9428, 38212, -80}, {10274, 40182, -370}, {11692, 39311, -665}, {8383, 41151, 382}, {8301, 41747, 462}, {6203, 38517, 641}, {12033, 41343, -371},
    {8246, 44066, 549},
};
constexpr BattleGround::Point kAtIronpineFields[] = {
    {-114773, 105098, -5845}, {-118533, 105145, -7374}, {-112369, 105785, -5771}, {-119680, 103019, -7172}, {-116608, 106667, -6989}, {-110101, 103765, -5047},
    {-114773, 105098, -5845}, {-118379, 104521, -7282}, {-116309, 103381, -6301}, {-120320, 105840, -7563},
    {-110619, 101158, -6194}, // to Ironpine East Gate
    {-110589, 95370, -7736}, // to Ironpine Pond Door
};
constexpr BattleGround::Box kAtIronpineFieldWays[] = {
    {-29, 23, -29, 25}, {-29, 23, -29, 25}, {-29, 23, -28, 25}, {-30, 23, -29, 25}, {-29, 23, -29, 26}, {-29, 23, -27, 25}, {-29, 23, -29, 25}, {-29, 23, -29, 25}, {-29, 23, -29, 25}, {-30, 23, -29, 25},
    {-29, 23, -28, 24},
    {-29, 23, -27, 23},
};
constexpr BattleGround::Point kAtIronpineYard[] = {
    {-116343, 100530, -6346}, {-116496, 100570, -6345}, {-116738, 100788, -6330}, {-116546, 101266, -6356},
};
constexpr BattleGround::Point kAtIronpinePosts[] = {
    {-116246, 101155, -6344}, {-116746, 101122, -6334}, {-113537, 98750, -6523}, {-113313, 99001, -6519}, {-112775, 96917, -7030}, {-113082, 97195, -6952},
    {-116156, 100756, -6345}, {-115315, 95371, -6898}, {-115454, 95205, -6917}, {-115582, 98351, -6493}, {-116048, 97943, -6611}, {-116063, 101142, -6327},
    {-115905, 100583, -6345}, {-110716, 95395, -7736}, {-117526, 99298, -6451}, {-114282, 100442, -6360}, {-115048, 97044, -6673}, {-115054, 99511, -6393},
    {-114069, 97707, -6564}, {-116515, 99388, -6387}, {-119186, 101182, -6905}, {-114563, 102526, -6176}, {-111591, 98847, -6598}, {-113005, 101790, -5837},
    {-113600, 95381, -6805}, {-117529, 102357, -6632},
};
constexpr BattleGround::Point kAtIronpineGoals[] = {
    {-115978, 100834, -6341}, {-114610, 100900, -6310}, {-117531, 99386, -6450}, {-115063, 97766, -6589}, {-115792, 98150, -6554}, {-113869, 99694, -6488},
    {-113422, 97794, -6772}, {-115607, 95465, -6889},
};
constexpr BattleGround::Point kAtOpenhandFields[] = {
    {-81539, 32886, -10598}, {-84885, 42837, -12188}, {-81539, 32886, -10598}, {-81252, 35186, -11246}, {-84544, 40533, -12087}, {-83328, 36992, -11656},
    {-81372, 40700, -12521},
    {-82418, 42566, -12367}, // to Openhand The Open Gate
};
constexpr BattleGround::Box kAtOpenhandFieldWays[] = {
    {-20, 8, -19, 9}, {-21, 9, -19, 10}, {-20, 8, -19, 9}, {-20, 8, -19, 9}, {-21, 9, -19, 10}, {-21, 8, -19, 9},
    {-20, 9, -19, 9},
    {-21, 9, -19, 10},
};
constexpr BattleGround::Point kAtOpenhandYard[] = {
    {-77572, 40147, -11915}, {-77538, 39676, -11792}, {-77389, 39176, -11669}, {-77422, 38913, -11605},
};
constexpr BattleGround::Point kAtOpenhandPosts[] = {
    {-77924, 40530, -12033}, {-77572, 40147, -11915}, {-77639, 37082, -11340}, {-77846, 37064, -11339}, {-77630, 40719, -12013}, {-77636, 37406, -11309},
    {-77608, 37708, -11309}, {-77956, 38868, -11762}, {-77291, 40411, -11907}, {-77279, 40700, -11980}, {-72260, 37116, -8616}, {-75878, 38562, -11098},
    {-76094, 39912, -11528}, {-76940, 38594, -11423}, {-78890, 40279, -12338}, {-76390, 37796, -10963}, {-76609, 39312, -11541}, {-78127, 38103, -11655},
    {-77021, 39816, -11742}, {-77648, 39602, -11774}, {-77964, 34621, -11201}, {-79039, 35704, -11703}, {-77981, 35768, -11326},
};
constexpr BattleGround::Point kAtOpenhandGoals[] = {
    {-77563, 40540, -12019}, {-76094, 39912, -11528}, {-76909, 38280, -11325}, {-77956, 38868, -11762}, {-77714, 39074, -11674}, {-75878, 38562, -11098},
    {-78890, 40279, -12338}, {-77864, 37607, -11384},
};
constexpr BattleGround::Point kAtGullrestFields[] = {
    {-60398, 127370, -10287}, {-69397, 130176, -12045}, {-71444, 131691, -12332}, {-67435, 128747, -10044}, {-59090, 129648, -10211}, {-60398, 127370, -10287},
    {-69397, 130176, -12045}, {-62261, 128879, -10349}, {-67072, 130261, -11344}, {-71444, 131691, -12332},
    {-69066, 136216, -11480}, // to Gullrest Lantern Gate
};
constexpr BattleGround::Box kAtGullrestFieldWays[] = {
    {-16, 31, -15, 32}, {-17, 31, -16, 32}, {-18, 31, -16, 32}, {-17, 31, -16, 32}, {-16, 31, -15, 32}, {-16, 31, -15, 32}, {-17, 31, -16, 32}, {-16, 31, -16, 32}, {-17, 31, -16, 32}, {-18, 31, -16, 32},
    {-17, 32, -16, 33},
};
constexpr BattleGround::Point kAtGullrestYard[] = {
    {-63213, 131603, -11400}, {-63044, 131379, -11378}, {-62106, 131020, -10962},
};
constexpr BattleGround::Point kAtGullrestPosts[] = {
    {-63243, 131886, -11400}, {-63213, 131603, -11400}, {-64111, 136180, -11337}, {-64288, 136004, -11271}, {-63474, 135646, -11702}, {-63218, 136226, -12007},
    {-63037, 133854, -11460}, {-63406, 136306, -11896}, {-64076, 136355, -11381}, {-63092, 134107, -11522}, {-63216, 134337, -11544}, {-62949, 132040, -11400},
    {-63131, 132195, -11400}, {-58824, 135616, -13640}, {-65481, 133672, -11168}, {-65089, 132160, -11192}, {-64560, 134649, -11202}, {-64141, 133550, -11254},
    {-62193, 132714, -11475}, {-62042, 133800, -11925}, {-59264, 132267, -10911}, {-67797, 133333, -10957}, {-60760, 130500, -10759}, {-64403, 129671, -10683},
    {-66731, 130923, -11236}, {-59935, 133989, -12842},
};
constexpr BattleGround::Point kAtGullrestGoals[] = {
    {-63188, 132003, -11398}, {-62133, 132554, -11439}, {-65089, 132160, -11192}, {-64234, 134437, -11243}, {-63400, 134114, -11518}, {-62042, 133800, -11925},
    {-65481, 133672, -11168}, {-63671, 136224, -11699},
};
constexpr BattleGround::Point kAtSteedfoldFields[] = {
    {-108039, 108689, -5285}, {-107992, 115379, -5331}, {-96000, 115221, -4188}, {-110132, 110029, -5281}, {-109310, 113330, -5449}, {-108039, 108689, -5285},
    {-108028, 106325, -5700}, {-107008, 104235, -5829}, {-106339, 114252, -5528}, {-108597, 114766, -5460},
};
constexpr BattleGround::Box kAtSteedfoldFieldWays[] = {
    {-27, 26, -25, 27}, {-27, 27, -25, 28}, {-25, 27, -24, 28}, {-27, 26, -25, 27}, {-27, 27, -25, 27}, {-27, 26, -25, 27}, {-27, 25, -25, 27}, {-27, 25, -25, 27}, {-26, 27, -25, 27}, {-27, 27, -25, 28},
};
constexpr BattleGround::Point kAtSteedfoldYard[] = {
    {-101784, 111974, -5217}, {-102187, 112044, -5254}, {-102484, 112359, -5256}, {-102826, 112021, -5264},
};
constexpr BattleGround::Point kAtSteedfoldPosts[] = {
    {-101939, 112410, -5231}, {-101657, 112350, -5227}, {-102587, 111751, -5231}, {-102674, 112389, -5266}, {-101900, 112611, -5230}, {-101904, 110689, -5195},
    {-102219, 111151, -5100}, {-101637, 111684, -5214}, {-101750, 111217, -5200}, {-101521, 112095, -5216}, {-101531, 111853, -5209}, {-107484, 113733, -5488},
    {-98219, 114243, -4914}, {-106221, 110026, -5301}, {-103930, 115649, -5275}, {-101029, 115382, -5253}, {-105241, 112756, -5565}, {-104140, 109102, -5140},
};
constexpr BattleGround::Point kAtSteedfoldGoals[] = {
    {-101856, 112061, -5217}, {-101404, 112441, -5229}, {-101939, 112410, -5231}, {-101914, 111614, -5223}, {-101902, 111529, -5219}, {-101531, 111853, -5209},
    {-102321, 111002, -5064}, {-101947, 110997, -5158},
};
constexpr BattleGround::Point kAtHearkenFields[] = {
    {152787, 83892, -13986}, {157632, 75947, -13627}, {153131, 81387, -13989}, {153550, 86268, -13908}, {160087, 75046, -13846}, {155144, 88678, -14000},
    {154261, 78848, -13034},
    {157465, 77546, -13858}, // to Hearken The Bell Gate
};
constexpr BattleGround::Box kAtHearkenFieldWays[] = {
    {37, 20, 38, 20}, {38, 18, 38, 20}, {37, 19, 38, 20}, {37, 20, 38, 21}, {38, 18, 39, 20}, {37, 20, 38, 21}, {37, 19, 38, 20},
    {38, 18, 38, 20},
};
constexpr BattleGround::Point kAtHearkenYard[] = {
    {157990, 82499, -13952}, {157651, 82578, -13952}, {157492, 82932, -13952}, {156986, 83103, -13963},
};
constexpr BattleGround::Point kAtHearkenPosts[] = {
    {158324, 82324, -13957}, {157990, 82499, -13952}, {162191, 83619, -13968}, {162293, 83445, -13964}, {158328, 80991, -13952}, {158389, 80810, -13959},
    {159817, 82511, -13968}, {159896, 82898, -13968}, {159355, 82830, -13968}, {158556, 82449, -13964}, {158305, 82077, -13952}, {156909, 80177, -13925},
    {160745, 84309, -14052}, {158427, 84077, -13947}, {160931, 81610, -13968}, {161261, 82670, -13968}, {159967, 81596, -13964}, {159945, 83800, -13962},
    {158510, 83247, -13961}, {157796, 83254, -13952}, {157903, 87113, -14042}, {155008, 82347, -13989}, {160497, 79068, -13904}, {156139, 85874, -14035},
    {158205, 78690, -14023}, {155243, 84373, -13958},
};
constexpr BattleGround::Point kAtHearkenGoals[] = {
    {158207, 82513, -13971}, {158514, 81323, -13955}, {158427, 84077, -13947}, {159894, 82373, -13968}, {159600, 82870, -13998}, {160931, 81610, -13968},
    {160004, 83993, -13962}, {160908, 83312, -13983},
};
constexpr BattleGround::Point kAtRimewatchFields[] = {
    {156133, 59876, -13860}, {156133, 59876, -13860}, {165077, 57877, -13913}, {154304, 61803, -12269}, {158778, 59101, -13994}, {164233, 55347, -13846},
    {162548, 58578, -13983}, {162091, 70997, -14003}, {160777, 56502, -13549}, {168363, 61568, -14801},
    {160104, 70239, -14118}, // to Rimewatch The Quiet Gate
};
constexpr BattleGround::Box kAtRimewatchFieldWays[] = {
    {38, 14, 39, 15}, {38, 14, 39, 15}, {38, 14, 40, 15}, {37, 14, 39, 15}, {38, 14, 39, 15}, {38, 13, 40, 15}, {38, 14, 39, 15}, {39, 15, 39, 17}, {38, 13, 39, 15}, {38, 14, 41, 15},
    {39, 15, 39, 17},
};
constexpr BattleGround::Point kAtRimewatchYard[] = {
    {160395, 63266, -13947}, {160065, 63187, -13968}, {159835, 63024, -13955}, {159539, 62685, -13915},
};
constexpr BattleGround::Point kAtRimewatchPosts[] = {
    {160395, 63266, -13947}, {160236, 62982, -13934}, {161815, 67937, -13922}, {161620, 68007, -13886}, {160172, 64022, -13971}, {162198, 64315, -13954},
    {162214, 64078, -13944}, {161824, 63781, -13944}, {161385, 63551, -13945}, {160867, 63494, -13958}, {160513, 63121, -13936}, {164497, 63912, -14336},
    {160794, 65109, -13946}, {161387, 62272, -13959}, {162258, 63093, -13840}, {161434, 62972, -13875}, {161482, 64172, -13952}, {160445, 64752, -13955},
    {161063, 64694, -13955}, {162345, 63578, -13900}, {159150, 59923, -13957}, {162987, 59583, -14007}, {157531, 62130, -13851}, {159302, 66890, -13747},
    {158297, 65070, -13767}, {159337, 61319, -13915},
};
constexpr BattleGround::Point kAtRimewatchGoals[] = {
    {160534, 63376, -13982}, {160172, 64022, -13971}, {162258, 63093, -13840}, {161482, 64172, -13952}, {161510, 63806, -13967}, {160445, 64752, -13955},
    {161387, 62272, -13959}, {162487, 64237, -13912},
};
constexpr BattleGround::Point kAtCinderstairFields[] = {
    {-25791, 56576, -12188}, {-33654, 57472, -12613}, {-31218, 57698, -12663}, {-28805, 57661, -12656}, {-23321, 56431, -11769}, {-36108, 57056, -12106},
    {-26611, 58851, -11768}, {-21748, 52510, -11236}, {-23617, 54103, -11521}, {-36035, 54625, -10915},
    {-24405, 52587, -11432}, // to Cinderstair Lantern Gate
};
constexpr BattleGround::Box kAtCinderstairFieldWays[] = {
    {-8, 12, -7, 13}, {-9, 12, -8, 14}, {-8, 12, -8, 14}, {-8, 12, -8, 14}, {-8, 12, -6, 13}, {-9, 12, -8, 13}, {-8, 12, -7, 14}, {-8, 12, -6, 13}, {-8, 12, -6, 13}, {-9, 12, -8, 13},
    {-8, 11, -6, 12},
};
constexpr BattleGround::Point kAtCinderstairYard[] = {
    {-29770, 53095, -11794}, {-29894, 53402, -11842}, {-29728, 53622, -11929}, {-29224, 53617, -11773},
};
constexpr BattleGround::Point kAtCinderstairPosts[] = {
    {-29579, 52990, -11756}, {-30056, 52858, -11753}, {-32218, 52079, -11076}, {-31982, 51988, -11135}, {-29424, 47754, -10424}, {-29265, 47664, -10424},
    {-29723, 50366, -11043}, {-30313, 49365, -10516}, {-30156, 49766, -10756}, {-29859, 50869, -11048}, {-29731, 51006, -11048}, {-29705, 52510, -11680},
    {-29817, 53163, -11807}, {-32824, 48063, -9377}, {-28305, 50692, -10916}, {-31576, 50030, -10960}, {-28676, 51761, -11509}, {-30823, 51416, -11288},
    {-29262, 49274, -10474}, {-31267, 52717, -11597}, {-26262, 53856, -11316}, {-31671, 55358, -12322}, {-29013, 55637, -12195}, {-33694, 53648, -11095},
    {-26337, 51769, -10747}, {-33993, 51882, -10824},
};
constexpr BattleGround::Point kAtCinderstairGoals[] = {
    {-29876, 52799, -11736}, {-29043, 51890, -11560}, {-31267, 52717, -11597}, {-30105, 50483, -11043}, {-29964, 51168, -11057}, {-28305, 50692, -10916},
    {-31576, 50030, -10960}, {-30051, 49537, -10640},
};
constexpr BattleGround::Point kAtCloudshelfFields[] = {
    {-15732, -21143, -6421}, {-27292, -27052, -5579}, {-16751, -23411, -6093}, {-19249, -26442, -5837}, {-23731, -27581, -5433}, {-31328, -21232, -6087},
    {-29056, -25216, -5611}, {-23562, -29890, -5222},
    {-25186, -26775, -5646}, // to Cloudshelf The Road Gate
    {-27380, -24927, -5867}, // to Cloudshelf The Goat Gate
};
constexpr BattleGround::Box kAtCloudshelfFieldWays[] = {
    {-6, -6, -4, -6}, {-7, -7, -6, -6}, {-6, -6, -5, -6}, {-6, -7, -5, -6}, {-6, -7, -6, -6}, {-8, -6, -6, -6}, {-8, -7, -6, -6}, {-6, -8, -6, -6},
    {-7, -7, -5, -6},
    {-7, -7, -6, -5},
};
constexpr BattleGround::Point kAtCloudshelfYard[] = {
    {-21238, -22396, -6072}, {-21315, -22740, -6065}, {-20854, -22885, -6074}, {-20625, -23299, -6117},
};
constexpr BattleGround::Point kAtCloudshelfPosts[] = {
    {-21227, -22082, -6078}, {-21409, -22194, -6061}, {-24504, -18988, -6252}, {-24290, -19186, -6256}, {-23449, -22194, -5821}, {-23037, -20914, -6151},
    {-24764, -20664, -6196}, {-24528, -21119, -6109}, {-22585, -21596, -6088}, {-22801, -21038, -6140}, {-21152, -21787, -6083}, {-21238, -22396, -6072},
    {-24015, -17543, -6184}, {-22498, -23415, -5651}, {-20968, -20364, -6287}, {-24107, -23211, -5787}, {-24925, -22153, -6153}, {-23672, -20127, -6244},
    {-22576, -20018, -6311}, {-21804, -20692, -6212}, {-18344, -21694, -6290}, {-19724, -24733, -6143}, {-23680, -25780, -5671}, {-26479, -24135, -6000},
    {-21406, -25706, -5975}, {-26793, -21712, -6251},
};
constexpr BattleGround::Point kAtCloudshelfGoals[] = {
    {-21200, -22024, -6078}, {-22227, -23495, -5697}, {-24107, -23211, -5787}, {-22801, -21038, -6140}, {-22834, -21376, -6115}, {-24925, -22153, -6153},
    {-20968, -20364, -6287}, {-24469, -20729, -6118},
};
constexpr BattleGround::Point kAtLastlampFields[] = {
    {-14208, -117952, 21368}, {-17015, -115611, 20633}, {-14016, -117568, 21172}, {-16133, -114774, 20082}, {-14016, -117568, 21172}, {-19278, -116556, 20262},
    {-8523, -116211, 19992}, {-8965, -113173, 20190}, {-10624, -114773, 20376}, {-5739, -114987, 18167},
    {-11733, -106283, 15697}, // to Lastlamp The Lamp Arch
    {-14062, -105979, 15276}, // to Lastlamp The Lamp Arch
};
constexpr BattleGround::Box kAtLastlampFieldWays[] = {
    {-4, -29, -4, -28}, {-5, -29, -4, -28}, {-4, -29, -4, -28}, {-4, -29, -4, -28}, {-4, -29, -4, -28}, {-5, -29, -4, -28}, {-4, -29, -3, -28}, {-4, -28, -3, -28}, {-4, -29, -3, -28}, {-4, -29, -2, -28},
    {-4, -28, -3, -26},
    {-4, -28, -3, -26},
};
constexpr BattleGround::Point kAtLastlampYard[] = {
    {-13584, -112556, 20054}, {-13591, -112861, 20054}, {-13824, -113118, 20043}, {-14308, -113234, 20016},
};
constexpr BattleGround::Point kAtLastlampPosts[] = {
    {-13693, -112987, 20047}, {-13821, -113432, 20068}, {-13287, -109922, 18586}, {-12976, -112575, 20082}, {-13705, -110910, 19454}, {-13278, -111760, 20056},
    {-13595, -111505, 19844}, {-13263, -112097, 20069}, {-13584, -112556, 20054}, {-15000, -113544, 19952}, {-13323, -110603, 18921}, {-14037, -116053, 20460},
    {-16064, -115540, 20480}, {-12858, -115025, 20400}, {-16485, -114204, 19942}, {-14656, -114859, 20209}, {-15061, -115840, 20589},
};
constexpr BattleGround::Point kAtLastlampGoals[] = {
    {-13508, -112284, 20071}, {-13032, -111892, 20073}, {-13278, -111760, 20056}, {-13595, -111505, 19844}, {-13616, -111664, 19937}, {-13130, -111520, 20059},
    {-13323, -110603, 18921}, {-13725, -111045, 19341},
};
constexpr BattleGround::Point kAtSongeavesFields[] = {
    {175762, -82369, 8878}, {174014, -78129, 8119}, {173136, -75808, 8023}, {177301, -84160, 8899}, {187328, -82539, 8526}, {175762, -82369, 8878},
    {174014, -78129, 8119}, {176687, -72334, 7478}, {175398, -80063, 8358}, {172779, -76181, 8093},
    {177816, -73374, 7362}, // to Songeaves The Miners' Door
};
constexpr BattleGround::Box kAtSongeavesFieldWays[] = {
    {42, -21, 44, -20}, {42, -20, 44, -19}, {42, -20, 44, -19}, {43, -21, 44, -20}, {44, -21, 45, -20}, {42, -21, 44, -20}, {42, -20, 44, -19}, {43, -20, 44, -18}, {42, -20, 44, -20}, {42, -20, 44, -19},
    {43, -20, 44, -18},
};
constexpr BattleGround::Point kAtSongeavesYard[] = {
    {181130, -78716, 7857}, {180953, -78908, 7867}, {181074, -79335, 7957}, {180670, -79664, 7983},
};
constexpr BattleGround::Point kAtSongeavesPosts[] = {
    {180953, -78908, 7867}, {181065, -79085, 7892}, {179654, -77419, 7805}, {179382, -77579, 7822}, {180201, -75841, 7640}, {180172, -76943, 7771},
    {180858, -77837, 7840}, {180811, -77650, 7840}, {181380, -77750, 7840}, {181492, -78059, 7844}, {180926, -78348, 7849}, {181492, -78376, 7853},
    {177712, -79122, 7976}, {181926, -77440, 7859}, {184626, -80990, 8371}, {178987, -81707, 8692}, {177145, -75786, 7774}, {179326, -73901, 7305},
    {176648, -77501, 7953}, {181099, -74325, 7357},
};
constexpr BattleGround::Point kAtSongeavesGoals[] = {
    {181232, -78258, 7849}, {180814, -78412, 7852}, {180953, -78908, 7867}, {181602, -78177, 7848}, {181183, -77974, 7844}, {181850, -78499, 7856},
    {181926, -77440, 7859}, {181134, -77691, 7842},
};
constexpr BattleGround::Point kAtBasketfellFields[] = {
    {-176970, 35284, 2709}, {-176970, 35284, 2709}, {-176778, 38444, 1699}, {-176970, 35284, 2709}, {-176966, 43521, 2830}, {-175511, 33444, 2629},
    {-177597, 47996, 3280}, {-177722, 39999, 1680}, {-177509, 42353, 2541}, {-177122, 37212, 2295},
    {-174850, 40414, 324}, // to Basketfell Basket Gate
};
constexpr BattleGround::Box kAtBasketfellFieldWays[] = {
    {-45, 8, -44, 10}, {-45, 8, -44, 10}, {-45, 9, -44, 10}, {-45, 8, -44, 10}, {-45, 9, -44, 10}, {-45, 8, -43, 10}, {-45, 9, -44, 11}, {-45, 9, -44, 10}, {-45, 9, -44, 10}, {-45, 9, -44, 10},
    {-45, 9, -43, 10},
};
constexpr BattleGround::Point kAtBasketfellYard[] = {
    {-179521, 41003, 2595}, {-179372, 41238, 2553}, {-179072, 41289, 2501},
};
constexpr BattleGround::Point kAtBasketfellPosts[] = {
    {-179442, 41484, 2639}, {-179472, 41170, 2552}, {-179036, 41943, 2678}, {-179255, 42061, 2731}, {-179651, 40792, 2668}, {-180696, 41637, 3266},
    {-180480, 41728, 3225}, {-179861, 40876, 2702}, {-179634, 40534, 2695}, {-177972, 36526, 2309}, {-181766, 40630, 3104}, {-180839, 40080, 2902},
    {-180446, 40564, 2797}, {-181205, 40808, 3019}, {-180843, 41152, 3059}, {-176822, 43962, 2856}, {-177082, 41465, 1689}, {-178271, 38504, 1966},
    {-177224, 42483, 2538}, {-177604, 37854, 2139},
};
constexpr BattleGround::Point kAtBasketfellGoals[] = {
    {-179529, 40850, 2628}, {-180380, 40748, 2791}, {-180839, 40080, 2902}, {-180544, 41600, 3191}, {-180453, 41462, 3144}, {-181766, 40630, 3104},
    {-179385, 42234, 2811}, {-181377, 42075, 3682},
};
constexpr BattleGround::Point kAtQuillrestFields[] = {
    {86827, 94699, -11757}, {89465, 94465, -12013}, {90837, 92245, -11972}, {85080, 96200, -11228}, {82347, 95424, -10819}, {90987, 89920, -11947},
    {77909, 88917, -10509}, // to Quillrest The Rag Gate
};
constexpr BattleGround::Box kAtQuillrestFieldWays[] = {
    {20, 21, 21, 23}, {20, 21, 21, 23}, {20, 21, 22, 23}, {20, 21, 21, 23}, {20, 21, 20, 23}, {20, 21, 22, 22},
    {19, 21, 20, 22},
};
constexpr BattleGround::Point kAtQuillrestYard[] = {
    {85355, 92691, -11136}, {85227, 93120, -11228}, {85786, 93234, -11299}, {86037, 93952, -11483},
};
constexpr BattleGround::Point kAtQuillrestPosts[] = {
    {85522, 91915, -10994}, {85355, 91821, -10987}, {85920, 89311, -10351}, {86189, 89172, -10344}, {80036, 85907, -9787}, {80006, 86395, -9815},
    {84135, 87529, -10081}, {81746, 86204, -9744}, {81312, 86420, -9707}, {83505, 88867, -10342}, {83866, 88794, -10325}, {85355, 92691, -11136},
    {85028, 92534, -11080}, {83543, 93066, -10792}, {81980, 91618, -10908}, {87103, 90886, -10016}, {83725, 90888, -10697}, {82076, 92971, -10904},
    {84933, 90235, -10717}, {83828, 91979, -10996}, {88085, 89216, -9613}, {80587, 92515, -11303}, {87249, 92036, -10139}, {86709, 88149, -10321},
    {84512, 93556, -10977}, {82685, 93827, -10795},
};
constexpr BattleGround::Point kAtQuillrestGoals[] = {
    {85320, 92390, -11090}, {83298, 91657, -10897}, {85294, 90192, -10671}, {84421, 87976, -10241}, {83737, 89157, -10347}, {81630, 92870, -10920},
    {87206, 90316, -10038}, {81603, 86475, -9729},
};
constexpr BattleGround::Point kAtOakenfellFields[] = {
    {-65451, -51349, -253}, {-68070, -50407, 398}, {-63339, -52544, -464}, {-73084, -44763, 960}, {-72273, -47556, 978}, {-68328, -52700, 354},
    {-62338, -50442, -621}, {-70507, -51584, 540},
    {-62849, -39477, -1220}, // to Oakenfell The Gorge Gate
};
constexpr BattleGround::Box kAtOakenfellFieldWays[] = {
    {-17, -13, -16, -11}, {-17, -13, -17, -11}, {-17, -13, -16, -11}, {-18, -12, -17, -11}, {-18, -12, -17, -11}, {-17, -13, -17, -11}, {-17, -13, -16, -11}, {-18, -13, -17, -11},
    {-17, -11, -16, -10},
};
constexpr BattleGround::Point kAtOakenfellYard[] = {
    {-66415, -46069, -692}, {-66706, -46051, -683}, {-67004, -46429, -633}, {-66751, -47063, -570},
};
constexpr BattleGround::Point kAtOakenfellPosts[] = {
    {-63375, -42103, -941}, {-63617, -42331, -878}, {-66700, -45686, -683}, {-66415, -46069, -692}, {-62674, -46851, -350}, {-62276, -46604, -276},
    {-64471, -43383, -735}, {-65424, -43159, -710}, {-65279, -43334, -704}, {-65554, -44525, -695}, {-65620, -44866, -685}, {-66126, -45396, -678},
    {-65955, -45984, -696}, {-68529, -43491, 229}, {-66962, -43848, -701}, {-64533, -45205, -569}, {-66434, -43161, -698}, {-67088, -44699, -624},
    {-64584, -44200, -690}, {-66091, -43894, -701}, {-69803, -46784, 327}, {-64929, -49011, -72}, {-65713, -40373, -1146}, {-67477, -48448, -88},
    {-61754, -44202, -516}, {-70263, -44672, 552},
};
constexpr BattleGround::Point kAtOakenfellGoals[] = {
    {-66173, -45704, -685}, {-66861, -44998, -622}, {-64323, -43973, -716}, {-65219, -44344, -685}, {-65851, -44614, -690}, {-64784, -45499, -537},
    {-67339, -43972, -592}, {-65529, -43464, -708},
};
constexpr BattleGround::Point kAtOchrehangFields[] = {
    {-104660, 66391, -7094}, {-105235, 63980, -6748}, {-106222, 68399, -7513}, {-105993, 61358, -7656}, {-106367, 65366, -6752}, {-106411, 58708, -7764},
    {-104213, 66432, -7055}, {-106261, 68288, -7468}, {-108629, 68373, -7721},
    {-115541, 67392, -11163}, // to Ochrehang The Cloth Gate
    {-115394, 58411, -5693}, // to Ochrehang The Meadow Gate
};
constexpr BattleGround::Box kAtOchrehangFieldWays[] = {
    {-28, 15, -26, 16}, {-28, 15, -26, 15}, {-28, 15, -26, 16}, {-28, 14, -26, 15}, {-28, 15, -26, 15}, {-28, 14, -26, 15}, {-28, 15, -26, 16}, {-28, 15, -26, 16}, {-28, 15, -27, 16},
    {-29, 15, -27, 16},
    {-29, 14, -28, 15},
};
constexpr BattleGround::Point kAtOchrehangYard[] = {
    {-109229, 63737, -5999}, {-108956, 64002, -6118}, {-108550, 64320, -6351}, {-108310, 64610, -6414},
};
constexpr BattleGround::Point kAtOchrehangPosts[] = {
    {-109128, 63422, -5931}, {-109273, 63198, -5859}, {-111918, 62760, -5946}, {-112045, 63086, -6004}, {-114747, 62660, -7033}, {-109907, 63247, -5721},
    {-113172, 62963, -6318}, {-113828, 62771, -6565}, {-111288, 62855, -5816}, {-111128, 62992, -5782}, {-109072, 63213, -5884}, {-109619, 63223, -5819},
    {-106872, 65308, -6693}, {-111674, 65616, -6163}, {-111473, 60582, -5244}, {-109945, 64875, -6063}, {-110250, 61590, -5507}, {-112159, 64468, -6148},
    {-111027, 64695, -5858}, {-109265, 62044, -5561}, {-109589, 67307, -6939}, {-107050, 62754, -6139}, {-108419, 66149, -6931}, {-107612, 64072, -6349},
    {-111636, 66928, -6129}, {-109818, 66038, -6276},
};
constexpr BattleGround::Point kAtOchrehangGoals[] = {
    {-109325, 63361, -5897}, {-110308, 61921, -5538}, {-110110, 65323, -6108}, {-111316, 63832, -5868}, {-111418, 63151, -5910}, {-111473, 60582, -5244},
    {-111775, 65472, -6197}, {-113511, 62941, -6432},
};
constexpr BattleGround::Point kAtSnowbellFields[] = {
    {11567, -62640, 4854}, {9492, -63810, 4472}, {13316, -60865, 4873}, {15918, -60248, 4769}, {10475, -60608, 4858}, {6827, -66304, 4291},
    {17630, -75254, 7654}, // to Snowbell Helgen Gate
    {8933, -70582, 4818}, // to Snowbell Helgen Gate
    {14932, -73956, 7105}, // to Snowbell West Door
};
constexpr BattleGround::Box kAtSnowbellFieldWays[] = {
    {2, -17, 3, -16}, {2, -17, 3, -16}, {2, -17, 3, -15}, {2, -17, 3, -15}, {2, -17, 3, -15}, {1, -17, 3, -16},
    {3, -19, 4, -17},
    {2, -18, 3, -17},
    {2, -19, 3, -17},
};
constexpr BattleGround::Point kAtSnowbellYard[] = {
    {13704, -66283, 5568}, {13567, -66223, 5550}, {13659, -65745, 5495}, {13206, -65583, 5442},
};
constexpr BattleGround::Point kAtSnowbellPosts[] = {
    {13639, -66436, 5590}, {13367, -66280, 5580}, {16091, -72371, 6545}, {15659, -72315, 6579}, {13450, -70373, 6013}, {13651, -70569, 6065}, {15970, -67274, 6306},
    {15477, -67202, 6173}, {15517, -68776, 6125}, {14577, -69826, 6021}, {14968, -70222, 6147}, {14426, -68572, 5908}, {14038, -68106, 5812}, {13623, -66918, 5646},
    {13961, -66872, 5665}, {12196, -70730, 5655}, {12191, -67814, 5683}, {12687, -69243, 5683}, {14861, -66240, 5943}, {13696, -69168, 5865}, {10880, -65280, 5313},
    {17023, -64929, 6518}, {14251, -63808, 5616}, {10116, -67031, 5283}, {12422, -64226, 5092}, {14209, -71913, 6647},
};
constexpr BattleGround::Point kAtSnowbellGoals[] = {
    {13746, -66607, 5622}, {12191, -67814, 5683}, {15479, -66591, 6204}, {15130, -68106, 6072}, {14260, -68318, 5867}, {12750, -69235, 5705}, {16207, -69301, 6182},
    {14775, -70030, 6117},
};
constexpr BattleGround::Point kAtOakwoodFields[] = {
    {-9683, -63243, 723}, {-9622, -70828, 2351}, {-20267, -60842, 496}, {-9683, -63243, 723}, {-7613, -64305, 1263}, {-19328, -61013, 573}, {-9622, -70828, 2351},
    {-11135, -65710, 1237}, {-24370, -67404, 828}, {-7488, -67072, 2247},
    {-11175, -63609, 690}, // to Oakwood north-east
    {-24170, -64651, 735}, // to Oakwood west
};
constexpr BattleGround::Box kAtOakwoodFieldWays[] = {
    {-4, -17, -3, -16}, {-4, -18, -3, -16}, {-5, -17, -4, -15}, {-4, -17, -3, -16}, {-4, -17, -2, -16}, {-5, -17, -4, -15}, {-4, -18, -3, -16}, {-4, -17, -3, -16}, {-6, -17, -4, -16}, {-4, -17, -2, -16},
    {-4, -17, -3, -16},
    {-6, -17, -4, -16},
};
constexpr BattleGround::Point kAtOakwoodYard[] = {
    {-14275, -63968, 604}, {-13077, -64000, 635}, {-12629, -63744, 570},
};
constexpr BattleGround::Point kAtOakwoodPosts[] = {
    {-14554, -64105, 622}, {-14139, -64355, 653}, {-23429, -67733, 848}, {-23369, -67479, 836}, {-19661, -66523, 728}, {-15007, -66603, 1013}, {-19718, -66728, 764},
    {-19496, -66400, 712}, {-14356, -64044, 619}, {-14310, -64363, 643}, {-21789, -67279, 897}, {-17474, -64477, 509}, {-16008, -62472, 559}, {-13391, -67985, 1338},
    {-13077, -66197, 1196}, {-15927, -65066, 628}, {-18046, -65842, 647}, {-16227, -63737, 579}, {-16240, -66324, 810}, {-13022, -64811, 678},
    {-16578, -69431, 1179}, {-18861, -62204, 773}, {-19947, -63509, 549}, {-12096, -67264, 1342}, {-17408, -62571, 559}, {-18603, -63488, 565},
};
constexpr BattleGround::Point kAtOakwoodGoals[] = {
    {-14577, -64257, 630}, {-16008, -62472, 559}, {-12975, -65722, 970}, {-16205, -66004, 789}, {-19425, -66682, 832}, {-18423, -64494, 518}, {-13391, -67985, 1338},
    {-15050, -67054, 1081},
};
constexpr BattleGround::Point kAtAuroraFields[] = {
    {-22701, -67698, 888}, {-22209, -63220, 516}, {-23659, -67617, 825}, {-23875, -64711, 755}, {-24389, -69961, 1504}, {-21887, -62973, 502}, {-21341, -67258, 888},
    {-32947, -72818, 46}, {-33263, -69462, 232}, {-20323, -69465, 1249},
    {-27272, -60982, 162}, // to Aurora east
    {-36358, -67593, 39}, // to Aurora south-west
    {-32906, -71158, 230}, // to Aurora south-west
};
constexpr BattleGround::Box kAtAuroraFieldWays[] = {
    {-8, -17, -6, -17}, {-8, -17, -6, -16}, {-8, -17, -6, -17}, {-8, -17, -6, -16}, {-8, -18, -6, -17}, {-8, -17, -6, -16}, {-8, -17, -6, -17}, {-9, -18, -7, -17}, {-9, -17, -7, -17}, {-8, -17, -5, -17},
    {-8, -17, -6, -15},
    {-9, -17, -8, -17},
    {-9, -18, -8, -17},
};
constexpr BattleGround::Point kAtAuroraYard[] = {
    {-25265, -67333, 841}, {-25126, -67398, 835}, {-24819, -67346, 811}, {-24524, -67550, 842},
};
constexpr BattleGround::Point kAtAuroraPosts[] = {
    {-25265, -67333, 841}, {-25471, -67296, 863}, {-32980, -69108, 254}, {-33139, -68974, 239}, {-29208, -65316, 906}, {-31580, -66851, 912}, {-31335, -67059, 964},
    {-29501, -65147, 976}, {-29245, -65079, 905}, {-26005, -67302, 897}, {-25834, -67824, 980}, {-28256, -63837, 736}, {-29187, -70187, 1099}, {-25804, -64626, 662},
    {-28453, -67774, 725}, {-27293, -69771, 1224}, {-27409, -66011, 792}, {-30413, -68728, 622}, {-25272, -65942, 709}, {-27202, -68416, 1024},
    {-30795, -63474, 599}, {-28299, -62049, 566}, {-26753, -63132, 832}, {-31150, -70133, 550}, {-25731, -69177, 1435}, {-31793, -68920, 395},
};
constexpr BattleGround::Point kAtAuroraGoals[] = {
    {-25771, -67478, 904}, {-27409, -66011, 792}, {-28453, -67774, 725}, {-29992, -64533, 893}, {-29409, -65457, 976}, {-29187, -70187, 1099}, {-26365, -64164, 708},
    {-31271, -66869, 964},
};
constexpr BattleGround::Point kAtReichCorigateFields[] = {
    {100553, -84322, 13604}, {100553, -84322, 13604}, {101141, -85888, 13504}, {99968, -83627, 13701}, {98648, -90373, 13965}, {100802, -84495, 13516},
    {100904, -88575, 13462}, {98987, -90069, 13938}, {99852, -94421, 16501}, {104088, -94118, 16760},
};
constexpr BattleGround::Box kAtReichCorigateFieldWays[] = {
    {24, -23, 25, -21}, {24, -23, 25, -21}, {24, -23, 25, -21}, {24, -23, 25, -21}, {24, -23, 25, -22}, {24, -23, 25, -21}, {24, -23, 25, -22}, {24, -23, 25, -22}, {24, -24, 25, -22}, {24, -23, 25, -22},
};
constexpr BattleGround::Point kAtReichCorigateYard[] = {
    {102283, -88151, 12951}, {102367, -87773, 12907}, {102343, -87189, 12931}, {102229, -86528, 12999},
};
constexpr BattleGround::Point kAtReichCorigatePosts[] = {
    {102006, -88470, 13112}, {102476, -88349, 12910}, {103389, -93253, 16529}, {103354, -93475, 16547}, {101865, -92650, 15688}, {102039, -92039, 15829},
    {102272, -88242, 12968}, {102103, -88622, 13110}, {101626, -90615, 14476}, {104886, -89103, 12351}, {99582, -90353, 13816}, {103302, -90561, 14032},
    {100608, -89173, 13615}, {103698, -88613, 12709}, {102635, -89579, 13399}, {100608, -90261, 13811}, {101573, -89265, 13463}, {99887, -89615, 13744},
    {101017, -88543, 13427}, {101120, -89835, 13665}, {98515, -90543, 14004},
};
constexpr BattleGround::Point kAtReichCorigateGoals[] = {
    {102333, -88606, 13026}, {101583, -90274, 13871}, {103302, -90561, 14032}, {101818, -92656, 15685}, {102014, -92375, 15688}, {99582, -90353, 13816},
    {104886, -89103, 12351}, {103683, -93260, 16744},
};
constexpr BattleGround::Point kAtDunparWallFields[] = {
    {25133, 77225, -9806}, {23840, 71466, -9985}, {32171, 79360, -9373}, {25237, 68608, -9416}, {25913, 79584, -9852}, {24880, 73554, -9796}, {29218, 78902, -9342},
    {33968, 80836, -8340}, {23361, 75668, -9696}, {30717, 81145, -9851},
    {37156, 69709, -9712}, // to Dunpar Wall east
    {34075, 77688, -9074}, // to Dunpar Wall east
    {25429, 71765, -9851}, // to Dunpar Wall north-west
};
constexpr BattleGround::Box kAtDunparWallFieldWays[] = {
    {6, 17, 7, 18}, {5, 17, 7, 18}, {7, 17, 7, 19}, {6, 16, 7, 18}, {6, 17, 7, 19}, {6, 17, 7, 18}, {7, 17, 7, 19}, {7, 17, 8, 19}, {5, 17, 7, 18}, {7, 17, 7, 19},
    {7, 17, 9, 17},
    {7, 17, 8, 18},
    {6, 17, 7, 18},
};
constexpr BattleGround::Point kAtDunparWallYard[] = {
    {29578, 74815, -9397}, {29205, 74832, -9434}, {28748, 75124, -9501}, {28219, 75088, -9537},
};
constexpr BattleGround::Point kAtDunparWallPosts[] = {
    {34980, 72402, -9590}, {34662, 72258, -9574}, {29361, 74564, -9418}, {29552, 74904, -9388}, {32257, 73316, -9363}, {31344, 71174, -8602}, {31580, 71151, -8609},
    {31815, 73400, -9372}, {31665, 73291, -9373}, {29994, 74786, -9393}, {29814, 74712, -9405}, {28837, 72282, -9544}, {31727, 75234, -9247}, {29774, 70747, -8808},
    {30385, 72456, -9239}, {33466, 72912, -9438}, {30445, 73639, -9385}, {29324, 73337, -9416}, {32137, 72267, -9215}, {31222, 74323, -9414}, {26773, 74112, -9656},
    {30570, 77429, -9317}, {27243, 70400, -9144}, {34179, 75263, -9031}, {27721, 75910, -9532}, {26539, 72235, -9669},
};
constexpr BattleGround::Point kAtDunparWallGoals[] = {
    {29942, 74477, -9420}, {31727, 75234, -9247}, {30400, 72939, -9258}, {32278, 72380, -9223}, {32003, 73211, -9368}, {28837, 72282, -9544}, {29751, 71085, -9004},
    {31250, 70881, -8387},
};
constexpr BattleGround::Point kAtLaintarDaleFields[] = {
    {153663, 55146, -13929}, {156410, 59626, -13965}, {159490, 62114, -13930}, {156699, 51328, -14070}, {159150, 59795, -13960}, {159907, 50694, -13692},
    {163179, 52843, -13526}, {164221, 55175, -13795}, {162351, 59360, -14005}, {157633, 63545, -13667},
    {151202, 52722, -13964}, // to Laintar Dale west
};
constexpr BattleGround::Box kAtLaintarDaleFieldWays[] = {
    {37, 13, 38, 13}, {37, 13, 38, 14}, {37, 13, 39, 15}, {37, 12, 38, 13}, {37, 13, 38, 14}, {37, 12, 39, 13}, {37, 12, 39, 13}, {37, 13, 40, 13}, {37, 13, 39, 14}, {37, 13, 39, 15},
    {36, 12, 38, 13},
};
constexpr BattleGround::Point kAtLaintarDaleYard[] = {
    {153825, 55277, -13941}, {153663, 55146, -13929},
};
constexpr BattleGround::Point kAtLaintarDalePosts[] = {
    {159595, 59989, -14013}, {159957, 60354, -14007}, {154185, 55035, -13940}, {153945, 55078, -13936}, {159822, 55787, -13749}, {160666, 56344, -13548},
    {160388, 56185, -13549}, {159591, 55777, -13748}, {159999, 56126, -13683}, {154515, 55068, -13955}, {154135, 55330, -13961}, {160300, 56771, -13283},
    {156729, 56810, -14020}, {157850, 53934, -14136}, {156091, 55317, -13956}, {155330, 56887, -13787}, {156019, 56223, -13860}, {154970, 55756, -13939},
    {156043, 56945, -13691}, {155466, 55201, -13973}, {156699, 51328, -14070}, {154472, 53199, -14016}, {158286, 51757, -14061},
};
constexpr BattleGround::Point kAtLaintarDaleGoals[] = {
    {154260, 54901, -13933}, {154970, 55756, -13939}, {155970, 55283, -13952}, {158705, 55464, -13749}, {159705, 56059, -13647}, {156043, 56945, -13691},
    {157850, 53934, -14136}, {160690, 56044, -13545},
};
constexpr BattleGround::Point kAtWindstadFields[] = {
    {-24028, 107437, -13504}, {-30827, 105195, -14001}, {-22101, 105237, -13423}, {-21717, 107819, -13309}, {-28501, 106296, -14005}, {-26453, 107520, -13760},
    {-32448, 101717, -14012}, {-19755, 106304, -12784}, {-33199, 104824, -14019},
    {-31893, 100053, -13941}, // to Windstad north
    {-33264, 99056, -13995}, // to Windstad west
};
constexpr BattleGround::Box kAtWindstadFieldWays[] = {
    {-7, 24, -6, 26}, {-8, 24, -7, 25}, {-7, 24, -6, 25}, {-7, 24, -6, 26}, {-7, 24, -7, 25}, {-7, 24, -7, 26}, {-8, 24, -7, 25}, {-7, 24, -5, 26}, {-9, 24, -7, 25},
    {-8, 24, -7, 25},
    {-9, 24, -7, 24},
};
constexpr BattleGround::Point kAtWindstadYard[] = {
    {-25088, 103253, -13949}, {-25173, 103787, -13965}, {-25045, 104363, -13964}, {-24917, 104939, -13980},
};
constexpr BattleGround::Point kAtWindstadPosts[] = {
    {-25323, 103083, -14005}, {-25308, 103581, -13983}, {-29653, 99413, -13699}, {-30187, 99413, -13680}, {-26219, 99755, -13642}, {-27008, 98688, -13437},
    {-26581, 98901, -13463}, {-26048, 99541, -13589}, {-25493, 99258, -13542}, {-25557, 103296, -14035}, {-25429, 102784, -14037}, {-22069, 102421, -13135},
    {-28224, 102592, -13995}, {-22907, 99686, -13324}, {-23768, 101422, -13040}, {-27968, 100544, -13884}, {-26859, 101717, -14093}, {-27006, 103396, -13984},
    {-24384, 98389, -13371}, {-24362, 100200, -13352}, {-25685, 95915, -13712}, {-30337, 101596, -14012}, {-22447, 97486, -13009}, {-28715, 97557, -13994},
    {-23422, 103814, -13598}, {-26987, 97024, -13735},
};
constexpr BattleGround::Point kAtWindstadGoals[] = {
    {-25323, 103083, -14005}, {-23552, 100917, -13352}, {-23205, 100252, -13358}, {-26495, 100309, -13768}, {-25813, 99413, -13565}, {-24123, 99897, -13348},
    {-23632, 99435, -13356}, {-26709, 98603, -13421},
};
constexpr BattleGround::Point kAtLillemyrFields[] = {
    {-30015, 89319, -13970}, {-26176, 91264, -13943}, {-32405, 88619, -13642}, {-25600, 94966, -13960}, {-34752, 89173, -13948}, {-37261, 90370, -13955},
    {-37312, 101483, -14021},
    {-28630, 91990, -13980}, // to Lillemyr south-east
    {-29951, 101296, -14018}, // to Lillemyr north-west
    {-38080, 94816, -13910}, // to Lillemyr north-west
};
constexpr BattleGround::Box kAtLillemyrFieldWays[] = {
    {-8, 21, -8, 23}, {-8, 22, -7, 23}, {-8, 21, -8, 23}, {-8, 22, -7, 23}, {-9, 21, -8, 23}, {-10, 22, -8, 23}, {-10, 23, -8, 24},
    {-8, 22, -7, 23},
    {-9, 23, -8, 24},
    {-10, 23, -8, 23},
};
constexpr BattleGround::Point kAtLillemyrYard[] = {
    {-30933, 94123, -13945}, {-30881, 93845, -13989},
};
constexpr BattleGround::Point kAtLillemyrPosts[] = {
    {-30677, 94144, -13919}, {-30933, 94379, -13976}, {-33984, 97536, -13992}, {-34389, 97813, -14003}, {-34282, 97646, -13985}, {-34389, 98005, -14004},
    {-30933, 94123, -13945}, {-31360, 93995, -13949}, {-34539, 97899, -13997}, {-34944, 94400, -13865}, {-30741, 97536, -13855}, {-33200, 93646, -13915},
    {-29845, 95883, -14015}, {-32372, 96889, -13920}, {-32655, 98559, -13991}, {-34493, 95872, -13904}, {-31137, 96267, -13999}, {-33536, 94827, -13882},
    {-31408, 98482, -13639}, {-33331, 96757, -13968}, {-34808, 92129, -14001}, {-30619, 91984, -13991}, {-28587, 94037, -13765}, {-35541, 99520, -14019},
    {-33771, 99861, -14041}, {-33045, 92096, -13963},
};
constexpr BattleGround::Point kAtLillemyrGoals[] = {
    {-31147, 94315, -13981}, {-29875, 96437, -14012}, {-33200, 93646, -13915}, {-32539, 96774, -13920}, {-32400, 95968, -14097}, {-31381, 98470, -13649},
    {-34944, 94400, -13865}, {-34155, 97899, -13998},
};
// Who lives there and the door they come out of, made by people54.py
constexpr const char* kFolk0 = "The Great Cities - Minor Cities and Towns.esp";
constexpr const char* kFolk1 = "HearthFires.esm";
constexpr const char* kFolk2 = "Tes Pagran Village.esp";
constexpr const char* kFolk3 = "TES Arena Amol.esp";
constexpr const char* kFolk4 = "TES Blackmoor.esp";
constexpr const char* kFolk5 = "TES DunstadGrove.esp";
constexpr const char* kFolk6 = "Tes Arena Nimalten.esp";
constexpr const char* kFolk7 = "Tes Arena NorthKeep.esp";
constexpr const char* kFolk8 = "Tes Granite Hall.esp";
constexpr const char* kFolk9 = "Tes Vernim Wood.esp";
constexpr const char* kFolk10 = "TogetherSettlements.esp";
constexpr const char* kFolk11 = "The Great Village of Kynesgrove.esp";
constexpr const char* kFolk12 = "The Great Town of Karthwasten.esp";
constexpr const char* kFolk13 = "The Great Town of Ivarstead.esp";
constexpr const char* kFolk14 = "The Great Town of Shor's Stone.esp";
constexpr const char* kFolk15 = "The Great Village of Old Hroldan.esp";
constexpr const char* kFolk16 = "AnotherOakwood.esp";
constexpr const char* kFolk17 = "AuroraVillage.esp";
constexpr const char* kFolk18 = "Reich Corigate.esp";
constexpr const char* kFolk19 = "Dunpar Wall.esp";
constexpr const char* kFolk20 = "Laintar Dale.esp";
constexpr const char* kFolk21 = "WindstadVillage.esp";
constexpr BattleGround::Person kAtRiverwoodPeople[] = { // the Sleeping Giant Inn
    {0x13482, {21406, -44778, -82}, false}, // Alvor
    {0x13483, {21406, -44778, -82}, false}, // Sigrid
    {0x13484, {21406, -44778, -82}, true}, // Dorthe
    {0x13485, {23260, -44476, -8}, false}, // Delphine
    {0x13486, {23260, -44476, -8}, false}, // Orgnar
    {0x13487, {21954, -45644, 105}, false}, // Lucan Valerius
    {0x13488, {21954, -45644, 105}, false}, // Camilla Valerius
    {0x13489, {23509, -47197, -5}, false}, // Gerdur
    {0x1348A, {23509, -47197, -5}, false}, // Hod
    {0x1348B, {23509, -47197, -5}, true}, // Frodnar
    {0x1348C, {21667, -48055, 35}, false}, // Faendal
    {0x13491, {20644, -46318, -122}, false}, // Sven
    {0x3550C, {23260, -44476, -8}, false}, // Embry
    {0x35534, {20644, -46318, -122}, false}, // Hilde
};
constexpr BattleGround::Person kAtRoriksteadPeople[] = { // the Frostfruit Inn
    {0x1A6A6, {-85942, 9669, -3950}, false}, // Rorik
    {0x1A6A7, {-85942, 9669, -3950}, false}, // Jouane Manette
    {0x1A6A8, {-83222, 8453, -4016}, false}, // Mralki
    {0x1A6AB, {-82988, 6551, -4418}, false}, // Reldith
    {0x1A6AC, {-84730, 6339, -4161}, true}, // Britte
    {0x1A6AD, {-84730, 6339, -4161}, false}, // Lemkil
    {0x1A6AE, {-84730, 6339, -4161}, true}, // Sissel
    {0x1CB2B, {-82988, 6551, -4418}, false}, // Ennis
    {0x350B8, {-83222, 8453, -4016}, false}, // Erik
};
constexpr BattleGround::Person kAtKynesgrovePeople[] = { // the Braidwood Inn
    {0x1B084, {134965, 13614, -12074}, false}, // Roggi Knot-Beard
    {0x1B085, {135987, 10060, -11832}, false}, // Iddra
    {0x1B086, {135987, 10060, -11832}, false}, // Kjeld
    {0x1B087, {135987, 10060, -11832}, false}, // Kjeld the Younger
    {0x1B089, {138045, 13877, -11489}, false}, // Ganna Uriel
    {0x1B08A, {138045, 13877, -11489}, false}, // Gemma Uriel
    {0x1B08B, {135987, 10060, -11832}, false}, // Dravynea the Stoneweaver
    {0xE006A, {127994, 11926, -12909}, false, kFolk11}, // Herleif Knot-Beard
    {0xE006D, {127994, 11926, -12909}, false, kFolk11}, // Ragna
    {0xE006E, {127994, 11926, -12909}, true, kFolk11}, // Folke
    {0xA2EA2, {127720, 10935, -12754}, false, kFolk11}, // Gala
    {0x12239F, {127720, 10935, -12754}, false, kFolk11}, // Uncle Knut
    {0x12239B, {127720, 10935, -12754}, true, kFolk11}, // Brand
    {0x12239D, {127720, 10935, -12754}, true, kFolk11}, // Frigg
    {0x122399, {127720, 10935, -12754}, true, kFolk11}, // Sven
    {0x118194, {135671, 7851, -11232}, false, kFolk11}, // Eskil
    {0x113064, {135227, 8798, -11576}, false, kFolk11}, // Pilgrim
    {0x113065, {135227, 8798, -11576}, false, kFolk11}, // Pilgrim
};
constexpr BattleGround::Person kAtDarkwaterCrossingPeople[] = { // the Goldenrock Mine
    {0x1B08E, {123407, -35331, -9869}, false}, // Sondas Drenim
    {0x1B08F, {123407, -35331, -9869}, true}, // Hrefna
    {0x1B090, {123407, -35331, -9869}, false}, // Tormir
    {0x1B092, {121427, -33873, -9793}, false}, // Annekke Crag-Jumper
    {0x1B093, {121427, -33873, -9793}, false}, // Verner Rock-Chucker
};
constexpr BattleGround::Person kAtDragonBridgePeople[] = { // the Four Shields Tavern
    {0x19A1E, {-101995, 84603, -11925}, false}, // Horgeir
    {0x19A21, {-101995, 84603, -11925}, false}, // Olda
    {0x19A23, {-101995, 84603, -11925}, false}, // Lodvar
    {0x19A29, {-100896, 83853, -11926}, false}, // Faida
    {0x19A2B, {-101383, 85638, -11753}, false}, // Azzada Lylvieve
    {0x19A2D, {-101383, 85638, -11753}, true}, // Clinton Lylvieve
    {0x19A2F, {-101383, 85638, -11753}, false}, // Michel Lylvieve
    {0x26F13, {-101383, 85638, -11753}, false}, // Julienne Lylvieve
    {0x2036, {-99742, 85404, -11447}, false, kFolk0}, // Bjorn
};
constexpr BattleGround::Person kAtKarthwastenPeople[] = { // the Karthwasten Hall
    {0x19931, {-133911, 37520, -5963}, false}, // Ainethach
    {0x19932, {-134523, 38425, -5900}, false}, // Lash gra-Dushnikh
    {0x19933, {-134523, 38425, -5900}, false}, // Ragnar
    {0x19934, {-134523, 38425, -5900}, false}, // Belchimac
    {0x19935, {-133027, 39456, -6059}, false}, // Enmon
    {0x19936, {-133027, 39456, -6059}, false}, // Mena
    {0x622E7, {-132896, 42266, -5701}, false}, // Atar
    {0x1E0, {-131184, 38490, -6146}, false, kFolk12}, // Maddock
    {0x1E2, {-131712, 38180, -6112}, false, kFolk12}, // Grokmar
    {0x272, {-133456, 37136, -6020}, false, kFolk12}, // Meredith
    {0x3F3, {-132283, 38314, -6103}, false, kFolk12}, // Bryan
    {0x501, {-131184, 38490, -6146}, false, kFolk12}, // Gwynith
};
constexpr BattleGround::Person kAtIvarsteadPeople[] = { // the Vilemyr Inn
    {0x19E02, {77945, -64819, 11004}, false}, // Wilhelm
    {0x19E03, {77945, -64819, 11004}, false}, // Lynly Star-Sung
    {0x19E04, {76322, -62276, 10552}, false}, // Jofthor
    {0x19E05, {76322, -62276, 10552}, false}, // Boti
    {0x19E06, {76322, -62276, 10552}, false}, // Fastred
    {0x19E07, {78825, -65395, 10982}, false}, // Klimmek
    {0x19E08, {78825, -65395, 10982}, false}, // Bassianus Axius
    {0x19E24, {73393, -62707, 10670}, false}, // Narfi
    {0x65AB3, {77945, -64819, 11004}, false}, // Temba Wide-Arm
    {0x721DF, {79824, -62032, 11184}, false}, // Wyndelius Gatharian
    {0x38C, {75360, -64864, 10896}, false, kFolk13}, // Hilda
    {0x38E, {75360, -64864, 10896}, false, kFolk13}, // Olga
    {0x41E, {73344, -62921, 10644}, false, kFolk13}, // Henrik
    {0x422, {76953, -63856, 10859}, false, kFolk13}, // Ulren
};
constexpr BattleGround::Person kAtShorsStonePeople[] = { // Filnjar's House
    {0x19E09, {162507, -61788, 7454}, false}, // Filnjar
    {0x19E0D, {164512, -61862, 7420}, false}, // Odfel
    {0x19E0E, {164512, -61862, 7420}, false}, // Grogmar gro-Burzag
    {0xC3A46, {164056, -62218, 7437}, false}, // Sylgja
    {0x66888, {163728, -59248, 7079}, false, kFolk14}, // Ewald
    {0x8A3DE, {162511, -62875, 7636}, false, kFolk14}, // Emma
    {0x8A3DF, {162511, -62875, 7636}, true, kFolk14}, // Erik Olafson
    {0x8A3E0, {162511, -62875, 7636}, false, kFolk14}, // Olaf
    {0x8F53D, {163376, -63696, 7680}, false, kFolk14}, // Hubert
};
constexpr BattleGround::Person kAtStonehillsPeople[] = { // the Rockwallow Mine
    {0x1AA52, {-4836, 64711, -11345}, false}, // Swanhvir
    {0x1AA53, {-4836, 64711, -11345}, false}, // Jesper
    {0x1AA54, {-4836, 64711, -11345}, false}, // Teeba-Ei
    {0x1AA55, {-4836, 64711, -11345}, false}, // Gestur Rockbreaker
    {0x1AA57, {-6165, 63434, -11157}, false}, // Sorli the Builder
    {0x1AA58, {-6165, 63434, -11157}, false}, // Pactur
    {0x1AA59, {-6165, 63434, -11157}, false}, // Sirgar
};
constexpr BattleGround::Person kAtAngasMillPeople[] = { // Anga's Mill Common House
    {0x1A6D2, {111659, 33006, -11873}, false}, // Aeri
    {0x1A6D3, {109350, 32855, -11477}, false}, // Leifur
    {0x1A6D4, {109350, 32855, -11477}, false}, // Kodrir
};
constexpr BattleGround::Person kAtBattleBornFarmPeople[] = { // the Battle-Born Farm
    {0x2C931, {33946, -4970, -4280}, false}, // Gwendolyn
};
constexpr BattleGround::Person kAtBrandyMugFarmPeople[] = { // the Brandy-Mug Farm
    {0x3A97A, {139859, 25484, -12836}, false}, // Bolfrida Brandy-Mug
};
constexpr BattleGround::Person kAtChillfurrowFarmPeople[] = { // the Chillfurrow Farm
    {0x9CCDA, {31234, -9784, -4044}, false}, // Wilmuth
};
constexpr BattleGround::Person kAtDushnikhYalPeople[] = { // Burguk's Longhouse
    {0x19928, {-145590, -23145, -1027}, false}, // Chief Burguk
    {0x19929, {-145590, -23145, -1027}, false}, // Murbul
    {0x1992A, {-145590, -23145, -1027}, false}, // Arob
    {0x1992B, {-145590, -23145, -1027}, false}, // Gharol
    {0x1992C, {-145590, -23145, -1027}, false}, // Shel
    {0x1992D, {-145590, -23145, -1027}, false}, // Umurn
    {0x1992E, {-145590, -23145, -1027}, false}, // Nagrub
    {0x19930, {-145590, -23145, -1027}, false}, // Ghorbash the Iron Hand
};
constexpr BattleGround::Person kAtGloomboundMinePeople[] = { // the Gloombound Mine
    {0x1B09B, {160094, 4843, -3761}, false}, // Gadba gro-Largash
    {0x1B09C, {160094, 4843, -3761}, false}, // Mul gro-Largash
    {0xC78E0, {160094, 4843, -3761}, false}, // Mogdurz
    {0xC78E2, {160094, 4843, -3761}, false}, // Bor
};
constexpr BattleGround::Person kAtGoldenglowEstatePeople[] = { // the Goldenglow Estate
    {0x19E13, {157422, -94401, 11043}, false}, // Aringoth
};
constexpr BattleGround::Person kAtHalfMoonMillPeople[] = { // the Half-Moon Mill
    {0x1982F, {-44216, -57458, 963}, false}, // Hert
};
constexpr BattleGround::Person kAtHeartwoodMillPeople[] = { // the Heartwood Mill
    {0x19E0F, {132729, -96307, 10728}, false}, // Grosta
    {0x19E10, {132729, -96307, 10728}, true}, // Gralnach
};
constexpr BattleGround::Person kAtHlaaluFarmPeople[] = { // the Hlaalu Farm
    {0x29970, {146854, 33870, -13677}, false}, // Adisla
};
constexpr BattleGround::Person kAtHollyfrostFarmPeople[] = { // the Hollyfrost Farm
    {0x29971, {149975, 35833, -13222}, false}, // Tulvur
};
constexpr BattleGround::Person kAtKatlasFarmPeople[] = { // Katla's Farm
    {0x198D5, {-75021, 97219, -11381}, false}, // Geimund
    {0x198D6, {-75021, 97219, -11381}, false}, // Fridrika
    {0x198D7, {-75021, 97219, -11381}, false}, // Horm
    {0x198D9, {-75454, 96382, -11411}, false}, // Katla
    {0x198DA, {-75454, 96382, -11411}, false}, // Snilling
    {0x198DB, {-75454, 96382, -11411}, true}, // Knud
    {0x3F54, {-75454, 96382, -11411}, true, kFolk1}, // Blaise
};
constexpr BattleGround::Person kAtLeftHandMinePeople[] = { // Daighre's House
    {0x199B1, {-165658, -667, -4341}, false}, // Skaggi Scar-Face
    {0x199B2, {-165658, -667, -4341}, false}, // Sosia Tremellia
    {0x199B3, {-164870, 397, -4466}, false}, // Daighre
    {0x199B4, {-164870, 397, -4466}, true}, // Erith
    {0x199B5, {-166024, 646, -4383}, false}, // Ennoc
    {0x661AE, {-166024, 646, -4383}, false}, // Adeber
    {0x661B0, {-166024, 646, -4383}, false}, // Willem
};
constexpr BattleGround::Person kAtLoreiusFarmPeople[] = { // the Loreius Farm
    {0x1A6B2, {31728, 25345, -6592}, false}, // Vantus Loreius
    {0x1A6B4, {31728, 25345, -6592}, false}, // Curwe
};
constexpr BattleGround::Person kAtMerryfairFarmPeople[] = { // the Merryfair Farm
    {0x19E15, {166275, -87540, 11120}, false}, // Dravin Llanith
    {0xBB33C, {166275, -87540, 11120}, false}, // Synda Llanith
};
constexpr BattleGround::Person kAtMixwaterMillPeople[] = { // Gilfre's House
    {0x1C1FC, {108806, -7618, -13022}, false}, // Gilfre
    {0x968B, {109413, -5724, -13154}, false, kFolk2}, // Ennbjof
    {0x9690, {109413, -5724, -13154}, false, kFolk2}, // Fryfnhild
    {0x10482, {108968, -6298, -13149}, false, kFolk2}, // Kirsten
    {0x10483, {108968, -6298, -13149}, false, kFolk2}, // Hamlof
    {0x10484, {108968, -6298, -13149}, true, kFolk2}, // Birda
    {0x2B0AC, {108175, -6546, -13071}, false, kFolk2}, // Llivas Barus
};
constexpr BattleGround::Person kAtMorKhazgurPeople[] = { // Larak's Longhouse
    {0x5B683, {-151776, 81830, -6529}, false}, // Chief Larak
    {0x5B685, {-151776, 81830, -6529}, false}, // Sharamph
    {0x5B686, {-151776, 81830, -6529}, false}, // Olur
    {0x5B687, {-151776, 81830, -6529}, false}, // Shuftharz
    {0x5B688, {-151776, 81830, -6529}, false}, // Borgakh the Steel Heart
    {0x5B689, {-151776, 81830, -6529}, false}, // Bagrak
};
constexpr BattleGround::Person kAtNarzulburPeople[] = { // Mauhulakh's Longhouse
    {0x1B095, {157847, 10258, -4442}, false}, // Yatul
    {0x1B096, {157847, 10258, -4442}, false}, // Urog
    {0x1B097, {157847, 10258, -4442}, false}, // Bolar
    {0x1B098, {157847, 10258, -4442}, false}, // Chief Mauhulakh
    {0x1B099, {157847, 10258, -4442}, false}, // Dushnamub
};
constexpr BattleGround::Person kAtNightgateInnPeople[] = { // the Nightgate Inn
    {0x2005A, {73508, 47458, -5895}, false}, // Hadring
    {0x38C6F, {73397, 48433, -5946}, false}, // Balagog gro-Nolob
    {0xDB28B, {73508, 47458, -5895}, false}, // Fultheim
};
constexpr BattleGround::Person kAtOldHroldanPeople[] = { // the Old Hroldan Inn
    {0x199CF, {-113952, -6832, -5184}, false}, // Eydis
    {0x199D0, {-113952, -6832, -5184}, true}, // Skuli
    {0x66262, {-113952, -6832, -5184}, false}, // Leontius Salvius
    {0x2C1F, {-112835, -8114, -5153}, false, kFolk15}, // Tobias
    {0x2C21, {-112931, -7472, -5161}, false, kFolk15}, // Doughlas
};
constexpr BattleGround::Person kAtPelagiaFarmPeople[] = { // the Pelagia Farm
    {0x2C928, {18241, -17837, -4511}, false}, // Nimriel
    {0x2C929, {18241, -17837, -4511}, false}, // Gloth
};
constexpr BattleGround::Person kAtSalviusFarmPeople[] = { // the Salvius Farmhouse
    {0x19937, {-163984, 6654, -4485}, false}, // Rogatus Salvius
    {0x19938, {-163984, 6654, -4485}, false}, // Vigdis Salvius
};
constexpr BattleGround::Person kAtSarethiFarmPeople[] = { // the Sarethi Farm
    {0x19E11, {112883, -71475, 11599}, false}, // Avrusa Sarethi
    {0x19E12, {112883, -71475, 11599}, false}, // Aduri Sarethi
};
constexpr BattleGround::Person kAtSnowShodFarmPeople[] = { // the Snow-Shod Farm
    {0x19E01, {165665, -108646, 11243}, false}, // Addvild
    {0x37E06, {165665, -108646, 11243}, false}, // Leonara Arius
};
constexpr BattleGround::Person kAtSolitudeSawmillPeople[] = { // the Solitude Sawmill
    {0x198AA, {-78534, 91594, -13631}, false}, // Hjorunn
    {0x198AB, {-78534, 91594, -13631}, false}, // Kharag gro-Shurkul
};
constexpr BattleGround::Person kAtSoljundsSinkholePeople[] = { // Miner's House
    {0x19970, {-115880, 6926, -5219}, false}, // Perth
    {0x19971, {-115880, 6926, -5219}, false}, // Tuthul
};
constexpr BattleGround::Person kAtAmolPeople[] = { // the Audience Hall
    {0xAE778, {126433, 76693, -7811}, false}, // Thorgar
    {0xAE77A, {126433, 76693, -7811}, false}, // Badnir
    {0xAE77C, {126433, 76693, -7811}, false}, // Gunding
    {0xAE77F, {126433, 76693, -7811}, false}, // Angvid
    {0x29A2, {128169, 77056, -8064}, false, kFolk3}, // Frakig the Icy
    {0x40D4, {128169, 77056, -8064}, false, kFolk3}, // Heddvild
    {0xAF00, {126452, 79713, -8322}, false, kFolk3}, // Ethaso Drethan
    {0xEDCA, {126452, 79713, -8322}, false, kFolk3}, // Nadene Uvayn
    {0x18357, {128322, 76427, -8080}, false, kFolk3}, // Berik
    {0x18359, {128322, 76427, -8080}, false, kFolk3}, // Eyja
    {0x1835B, {128322, 76427, -8080}, true, kFolk3}, // Treir
    {0x18F3B, {125197, 78052, -7185}, false, kFolk3}, // Master Oyla
    {0x1E2A5, {126109, 78011, -7711}, false, kFolk3}, // Harald Vinterfeld
    {0x1E2A7, {126109, 78011, -7711}, false, kFolk3}, // Vigdis Alfsdottir
    {0x1EDB1, {126109, 78011, -7711}, false, kFolk3}, // Kovan Dalvilu
    {0x1FF3E, {125793, 78451, -7707}, false, kFolk3}, // Ladia Peleiu
    {0x1FF4B, {125793, 78451, -7707}, false, kFolk3}, // Ulfgar Vinterfeld
    {0x1FF4C, {125793, 78451, -7707}, false, kFolk3}, // Housecarl Sotte
    {0x5FF1D, {129015, 79297, -8748}, false, kFolk3}, // Greir
    {0x5FF1E, {129015, 79297, -8748}, false, kFolk3}, // Holdin the Hammer
};
constexpr BattleGround::Person kAtBlackmoorPeople[] = { // Chapel of Julianos
    {0x1745E, {-25815, 1165, -7087}, false, kFolk4}, // Lukmir
    {0x17461, {-25815, 1165, -7087}, true, kFolk4}, // Mirta
    {0x17462, {-25815, 1165, -7087}, false, kFolk4}, // Jeane Bienne
    {0x1E7A5, {-23119, 3454, -7112}, false, kFolk4}, // Inga
    {0x215B2, {-25963, 2239, -7078}, false, kFolk4}, // Freik
    {0x215B3, {-25963, 2239, -7078}, false, kFolk4}, // Gaimund
    {0x220D5, {-26690, 3363, -6782}, false, kFolk4}, // Ennio Novus
    {0x293F9, {-27209, 2744, -6765}, false, kFolk4}, // Valandro Abor
    {0x2B048, {-24996, 1286, -6799}, false, kFolk4}, // Bothiel
    {0x2B04A, {-24996, 1286, -6799}, false, kFolk4}, // Edenia
    {0x2C48C, {-27574, 1335, -6487}, false, kFolk4}, // Odvan the Lucky
    {0x2C48F, {-27574, 1335, -6487}, false, kFolk4}, // Jolie Ice-Fist
    {0x2DAFE, {-25161, 1453, -7075}, false, kFolk4}, // Lorenz
    {0x2E63D, {-25963, 2239, -7078}, false, kFolk4}, // Althen
    {0x2EBB0, {-25963, 2239, -7078}, false, kFolk4}, // Pilgrim Atia
    {0x883A6, {-27574, 1335, -6487}, false, kFolk4}, // Steward Ulrika Ice-Fist
    {0xCB4B0, {-27209, 2744, -6765}, false, kFolk4}, // Captain Dyr
    {0x108C8C, {-26666, 133, -6284}, false, kFolk4}, // Thane  Wilhelm Gray-Mane
    {0x108C98, {-23119, 3454, -7112}, false, kFolk4}, // Breman
    {0x108CA0, {-23119, 3454, -7112}, true, kFolk4}, // Hrol
    {0x108CA4, {-26690, 3363, -6782}, false, kFolk4}, // Cayo Novus
    {0x108CA8, {-26690, 3363, -6782}, false, kFolk4}, // Rona Benanius
    {0x108D19, {-25442, 324, -6880}, false, kFolk4}, // Hamlof
    {0x108D24, {-26576, 1817, -7085}, false, kFolk4}, // Skogg
    {0x108D26, {-26576, 1817, -7085}, false, kFolk4}, // Neida
    {0x108D28, {-26576, 1817, -7085}, true, kFolk4}, // Keld
    {0x108D34, {-26666, 133, -6284}, false, kFolk4}, // Housecarl Serimon
    {0x108D37, {-26666, 133, -6284}, false, kFolk4}, // Anedhel
    {0x108D39, {-26666, 133, -6284}, false, kFolk4}, // Malene Strong-Shield
    {0x147BE8, {-25161, 1453, -7075}, false, kFolk4}, // Sigrid
    {0x147BE9, {-25161, 1453, -7075}, false, kFolk4}, // Freid
    {0x14814C, {-26467, 1372, -7093}, false, kFolk4}, // Eris Ules
    {0x14814D, {-26467, 1372, -7093}, false, kFolk4}, // Drarana Theran
};
constexpr BattleGround::Person kAtDunstadGrovePeople[] = { // Thane's Residence
    {0x8B1A, {-60542, 50802, -11152}, false, kFolk5}, // Thane Iver Red-Tooth
    {0x907F, {-60542, 50802, -11152}, false, kFolk5}, // Vori Red-Beard
    {0xA65F, {-60542, 50802, -11152}, false, kFolk5}, // Housecarl Jhared Montrose
    {0xA661, {-60542, 50802, -11152}, false, kFolk5}, // Runa Ildene
    {0xABD5, {-60542, 50802, -11152}, true, kFolk5}, // Ette Montrose
    {0xB13B, {-58641, 49637, -12101}, false, kFolk5}, // Niels
    {0xB13D, {-58641, 49637, -12101}, false, kFolk5}, // Igna
    {0xB13F, {-58641, 49637, -12101}, true, kFolk5}, // Sold
    {0xB143, {-63327, 48268, -12189}, false, kFolk5}, // Alof
    {0xB6A8, {-63327, 48268, -12189}, false, kFolk5}, // Imsin
    {0xBC14, {-61564, 47603, -12209}, false, kFolk5}, // Emna
    {0xBC17, {-61564, 47603, -12209}, false, kFolk5}, // Tove
    {0xBC1B, {-62035, 48721, -12222}, false, kFolk5}, // Hlar Red-Tooth
    {0xC1FA, {-62035, 48721, -12222}, false, kFolk5}, // Rena Red-Tooth
    {0xC75F, {-62035, 48721, -12222}, false, kFolk5}, // Lyris Red-Tooth
    {0x3199D, {-61564, 47603, -12209}, false, kFolk5}, // Emna the Young
    {0x3199F, {-62595, 47527, -12228}, false, kFolk5}, // Iver
};
constexpr BattleGround::Person kAtNimaltenPeople[] = { // the Thane Hall
    {0xC7CD, {85570, -47123, 7362}, false, kFolk6}, // Idoni Curio
    {0xD4B4, {83256, -42286, 7198}, false, kFolk6}, // Thane Brasteir Stonevoice
    {0xD53D, {83256, -42286, 7198}, false, kFolk6}, // Housecarl Clagius Novus
    {0xE447, {83256, -42286, 7198}, false, kFolk6}, // Janus Bennrus
    {0x150C5, {85401, -44770, 7429}, false, kFolk6}, // Haema
    {0x150D2, {85401, -44770, 7429}, false, kFolk6}, // Knurid
    {0x15181, {85401, -44770, 7429}, false, kFolk6}, // Thonro
    {0x1519F, {84424, -45719, 7509}, false, kFolk6}, // Norrid
    {0x151A7, {84424, -45719, 7509}, false, kFolk6}, // Joldi
    {0x151AF, {85401, -44770, 7429}, true, kFolk6}, // Frod
    {0x151B8, {84424, -45719, 7509}, true, kFolk6}, // Roste
    {0x151C3, {84922, -46104, 7509}, false, kFolk6}, // Svogre
    {0x151CF, {84922, -46104, 7509}, false, kFolk6}, // Brandr
};
constexpr BattleGround::Person kAtNorthKeepPeople[] = { // the Thane Hall
    {0xB0C6, {-51649, -57423, 1256}, false, kFolk7}, // Saetad
    {0xB0C8, {-51649, -57423, 1256}, false, kFolk7}, // Holme
    {0xB0CB, {-51649, -57423, 1256}, true, kFolk7}, // Sid
    {0xB0D4, {-52420, -56423, 1280}, false, kFolk7}, // Veric the Carpenter
    {0xB0D7, {-52420, -56423, 1280}, false, kFolk7}, // Aegri
    {0xB1FE, {-55067, -57319, 1738}, false, kFolk7}, // Frela
    {0xB204, {-52095, -55365, 1344}, false, kFolk7}, // Nania
    {0xC560, {-51970, -57814, 1259}, false, kFolk7}, // Viene
    {0xC562, {-51970, -57814, 1259}, false, kFolk7}, // Hulgard The Breton
    {0xC56A, {-52405, -57075, 1552}, false, kFolk7}, // Godrel
    {0xC574, {-52405, -57075, 1552}, false, kFolk7}, // Rosgreir
    {0xC580, {-52668, -56096, 1347}, false, kFolk7}, // Steward Agarmir Half-Hand
    {0xC583, {-52668, -56096, 1347}, false, kFolk7}, // Rigmor the Beauty
    {0xC586, {-52668, -56096, 1347}, false, kFolk7}, // Ubaash
    {0xC596, {-51840, -56384, 1344}, false, kFolk7}, // Marcus Laelius
    {0xD5BE, {-51840, -56384, 1344}, false, kFolk7}, // Atia Curio
    {0xD5C0, {-51840, -56384, 1344}, true, kFolk7}, // Iulo Laelius
    {0xD5C3, {-51840, -56384, 1344}, false, kFolk7}, // Thari
    {0xECAF, {-52095, -55365, 1344}, false, kFolk7}, // Alusan
    {0x15526, {-53279, -55708, 1287}, false, kFolk7}, // Karolas
    {0x15527, {-53279, -55708, 1287}, false, kFolk7}, // Hedsi
    {0x15528, {-53279, -55708, 1287}, false, kFolk7}, // Staron
    {0x5D425, {-53912, -53410, 1911}, false, kFolk7}, // Thane Bedrel Strong-Shield
    {0x5D54E, {-53912, -53410, 1911}, false, kFolk7}, // Wallia
    {0x5D54F, {-53912, -53410, 1911}, false, kFolk7}, // Lady Alessia Caro
    {0x5D59A, {-53912, -53410, 1911}, false, kFolk7}, // Housecarl Antonius
    {0x63FF8, {-53912, -53410, 1911}, false, kFolk7}, // Treasurer Sorne
    {0x65B27, {-52668, -56096, 1347}, false, kFolk7}, // Gukimir Half-Hand
};
constexpr BattleGround::Person kAtGraniteHallPeople[] = { // The Granite Hall
    {0xB6BD, {-98275, -15295, -3406}, false, kFolk8}, // Tolgan
    {0x10153, {-98518, -16707, -4154}, false, kFolk8}, // Jormun
    {0x106D7, {-96635, -17122, -4155}, false, kFolk8}, // Callia
    {0x106D8, {-98518, -16707, -4154}, false, kFolk8}, // Yvara Renault
    {0x106E6, {-96635, -17122, -4155}, false, kFolk8}, // Hafid
    {0x106EE, {-98275, -15295, -3406}, false, kFolk8}, // Cliffmar
    {0x106F3, {-98275, -15295, -3406}, false, kFolk8}, // Petrine
    {0x1072A, {-98275, -15295, -3406}, false, kFolk8}, // Dilbor Moorford
    {0x10738, {-98275, -15295, -3406}, true, kFolk8}, // Jesper Moorford
    {0x1073B, {-98275, -15295, -3406}, false, kFolk8}, // Biene Moorford
    {0x10D32, {-98275, -15295, -3406}, false, kFolk8}, // Geel
    {0x10D35, {-98275, -15295, -3406}, false, kFolk8}, // Kurdan
    {0x10D6A, {-96024, -16789, -4127}, false, kFolk8}, // Maren Flame-Hair
    {0x10D70, {-96024, -16789, -4127}, true, kFolk8}, // Laila Silver-Blood
    {0x10D88, {-96024, -16789, -4127}, false, kFolk8}, // Sote Rielle
    {0x14C47, {-97842, -15839, -3482}, false, kFolk8}, // Cimon
    {0x14C49, {-97842, -15839, -3482}, false, kFolk8}, // M'dirr
    {0x14C4B, {-97842, -15839, -3482}, false, kFolk8}, // Livelle
    {0x16206, {-98275, -15295, -3406}, false, kFolk8}, // Aleron Panoit
    {0x16208, {-98275, -15295, -3406}, false, kFolk8}, // Camilla Verus
    {0x1723E, {-96468, -16339, -4135}, false, kFolk8}, // Thane Hrol Flame-Hair
    {0x17240, {-96468, -16339, -4135}, false, kFolk8}, // Alga Milvan
    {0x17242, {-96468, -16339, -4135}, false, kFolk8}, // Housecarl Agata
    {0x17245, {-96468, -16339, -4135}, false, kFolk8}, // Nirfe
    {0x2F4AD, {-96539, -15635, -3559}, false, kFolk8}, // Knor
    {0x2F4AE, {-96539, -15635, -3559}, false, kFolk8}, // Minna
    {0x438C4, {-98275, -15295, -3406}, false, kFolk8}, // Dzargo The Loose
    {0x438C5, {-98275, -15295, -3406}, false, kFolk8}, // Maenlorn
    {0x438C6, {-98275, -15295, -3406}, false, kFolk8}, // Aenvir
    {0x438C7, {-98275, -15295, -3406}, false, kFolk8}, // Earana
    {0x45013, {-98275, -15295, -3406}, false, kFolk8}, // Hjar
    {0x46127, {-96024, -16789, -4127}, false, kFolk8}, // Lorkmir Silver-Blood
    {0x51CB0, {-96468, -16339, -4135}, true, kFolk8}, // Jorleif Flame-Air
};
constexpr BattleGround::Person kAtPargranPeople[] = { // the Audience Tower
    {0x9679, {110995, -6486, -13358}, false, kFolk2}, // Redas Velarius
    {0x967B, {110995, -6486, -13358}, false, kFolk2}, // Davela Dolovas
    {0x9693, {113588, -5051, -13208}, false, kFolk2}, // Thane Sottilde Cruel-Sea
    {0x9695, {113588, -5051, -13208}, false, kFolk2}, // Housecarl Barri Free-Winter
    {0x1047F, {110980, -6488, -13137}, false, kFolk2}, // Ilfhild
    {0x10480, {110980, -6488, -13137}, false, kFolk2}, // Lucian Piner
    {0x10481, {110980, -6488, -13137}, false, kFolk2}, // Ninda Piner
};
constexpr BattleGround::Person kAtVernimWoodPeople[] = { // Temple of the Divines
    {0xEC81, {159001, -27033, -6505}, false, kFolk9}, // Marcus Vipsanius
    {0xEC83, {159001, -27033, -6505}, false, kFolk9}, // Estelle Denille
    {0xEC85, {159001, -27033, -6505}, true, kFolk9}, // Redi
    {0xFCD1, {158002, -25407, -6416}, false, kFolk9}, // Agne
    {0x107A4, {157399, -26204, -6181}, false, kFolk9}, // Thane Rigger Shatter-Shield
    {0x10D08, {157399, -26204, -6181}, false, kFolk9}, // Olava Cairn-Breaker
    {0x10D0A, {157399, -26204, -6181}, false, kFolk9}, // Steward Malen Shatter-Shield
    {0x10D13, {157399, -26204, -6181}, false, kFolk9}, // Saveri Nethan
    {0x10D15, {157399, -26204, -6181}, false, kFolk9}, // Ferul Ravel
    {0x195D3, {159936, -25444, -6146}, false, kFolk9}, // Housecarl Rommir
    {0x27BF8, {157959, -27149, -6413}, false, kFolk9}, // Ritte Cairn-Breaker
    {0x2815C, {157959, -27149, -6413}, false, kFolk9}, // Ranmir Cairn-Breaker
    {0x28C28, {159227, -25520, -6415}, false, kFolk9}, // Deekum
    {0x33E12, {158002, -25407, -6416}, false, kFolk9}, // Haki
    {0x33E13, {158002, -25407, -6416}, false, kFolk9}, // Gunder
    {0x35FC9, {160077, -26030, -6537}, false, kFolk9}, // Ronnir
    {0x37067, {160077, -26030, -6537}, false, kFolk9}, // Barda
    {0x3706A, {160077, -26030, -6537}, false, kFolk9}, // Nerda
    {0x7088E, {159979, -26615, -6560}, false, kFolk9}, // Bennor
    {0x7088F, {159979, -26615, -6560}, false, kFolk9}, // Joll
    {0x7FB8A, {159994, -23416, -6678}, false, kFolk9}, // Horgmar
    {0x88BAE, {159351, -27080, -6519}, false, kFolk9}, // Agna
    {0x88BAF, {159351, -27080, -6519}, false, kFolk9}, // Holger
    {0x88BB0, {159351, -27080, -6519}, true, kFolk9}, // Ulfred
    {0x88BB1, {159979, -26615, -6560}, false, kFolk9}, // Fetid the Old
    {0x88BB2, {159979, -26615, -6560}, true, kFolk9}, // Arni
    {0x8B230, {157959, -27149, -6413}, false, kFolk9}, // Varulae
};
constexpr BattleGround::Person kAtHayfellPeople[] = { // Headman's House
    {0x1710, {-11593, 5741, -6895}, false, kFolk10}, // Brynda Oak-Hand
    {0x1713, {-11593, 5741, -6895}, false, kFolk10}, // Ysmira Oak-Hand
    {0x1717, {-11593, 5741, -6895}, false, kFolk10}, // Kolbar
    {0x171B, {-9785, 3744, -6710}, false, kFolk10}, // Hrodmar Iron-Brow
    {0x1721, {-9785, 3744, -6710}, false, kFolk10}, // Livia Iron-Brow
    {0x1726, {-9785, 3744, -6710}, false, kFolk10}, // Ragnfrid
    {0x172B, {-14500, 4411, -7060}, false, kFolk10}, // Arnvid Hay-Beard
    {0x1731, {-14500, 4411, -7060}, false, kFolk10}, // Gudlaug
    {0x1735, {-12935, 3034, -6916}, false, kFolk10}, // Stigar Long-Furrow
    {0x173A, {-12935, 3034, -6916}, false, kFolk10}, // Asta Long-Furrow
    {0x173F, {-12935, 3034, -6916}, false, kFolk10}, // Eskel
    {0x1744, {-9616, 5687, -6828}, false, kFolk10}, // Fenlas
    {0x174A, {-13564, 5864, -7036}, false, kFolk10}, // Halvar Stone-Field
    {0x1750, {-13564, 5864, -7036}, false, kFolk10}, // Runhild Stone-Field
};
constexpr BattleGround::Person kAtWindbowlPeople[] = { // The Grown House
    {0x9F61, {-56636, -12354, -6276}, false, kFolk10}, // Hallmar Deep-Kettle
    {0x9F6B, {-54206, -12826, -6260}, false, kFolk10}, // Urzha gra-Moghul
    {0x9F75, {-53703, -12502, -6188}, false, kFolk10}, // Stigr Long-Furrow
    {0x9F7C, {-53703, -12502, -6188}, false, kFolk10}, // Ragnhild Long-Furrow
    {0x9F85, {-53383, -11980, -6236}, false, kFolk10}, // Gudrid Hearth-Ward
    {0x9F8D, {-53383, -11980, -6236}, false, kFolk10}, // Eyvind Hearth-Ward
    {0x9F97, {-53383, -11980, -6236}, false, kFolk10}, // Ketil Hearth-Ward
    {0x9FA2, {-56986, -11435, -6292}, false, kFolk10}, // Rashad af-Hazir
    {0x9FAA, {-56986, -11435, -6292}, false, kFolk10}, // Zahira af-Hazir
    {0x9FB3, {-56412, -10727, -6308}, false, kFolk10}, // Odile Varenne
    {0x9FBC, {-55965, -9696, -6324}, false, kFolk10}, // Thorgunn Ash-Apron
    {0x9FC7, {-55965, -9696, -6324}, false, kFolk10}, // Solmund Ash-Apron
    {0x9FD0, {-55093, -9487, -6404}, false, kFolk10}, // Hervor White-Crook
    {0x9FDB, {-55093, -9487, -6404}, false, kFolk10}, // Oddvar Half-Glove
};
constexpr BattleGround::Person kAtLampstairPeople[] = { // The Open Round
    {0x2993A, {-59974, 12236, -5460}, false, kFolk10}, // Hjordis Level-Hand
    {0x29944, {-62912, 12808, -4964}, false, kFolk10}, // Sunniva Ash-Page
    {0x2994E, {-63577, 10277, -4886}, false, kFolk10}, // Gudlaug Sharp-Tongue
    {0x29957, {-63631, 9165, -4892}, false, kFolk10}, // Thorgunn Wool-Lap
    {0x2995F, {-63577, 9661, -4887}, false, kFolk10}, // Asmund Still-Water
    {0x29967, {-58765, 12147, -5540}, false, kFolk10}, // Astrun Two-Pages
    {0x2996F, {-58060, 11499, -5540}, false, kFolk10}, // Cassian Verro
    {0x29979, {-60066, 9722, -5380}, false, kFolk10}, // Havard Plumb-Hand
    {0x2997F, {-59245, 7572, -5300}, false, kFolk10}, // Hallbera Goat-Mother
    {0x29989, {-61046, 6395, -5348}, false, kFolk10}, // Solveig Many-Spoons
    {0x29992, {-62066, 6645, -5316}, false, kFolk10}, // Grimar Dry-Joint
    {0x2999B, {-54834, 9656, -6644}, false, kFolk10}, // Ketil Early-Hand
    {0x299A4, {-53257, 12115, -6644}, false, kFolk10}, // Halldis Tallow-Hand
    {0x299AE, {-53535, 11461, -6644}, false, kFolk10}, // Decimus Harto
    {0x299B6, {-53535, 11461, -6644}, false, kFolk10}, // Junia Harto
    {0x299BD, {-54283, 12346, -6644}, false, kFolk10}, // Sveinung Broad-Board
    {0x299C5, {-56514, 11782, -6436}, false, kFolk10}, // Mirelle Caudry
    {0x299CD, {-53500, 9627, -6572}, false, kFolk10}, // Rashad Marrun
    {0x299D5, {-57736, 14404, -6458}, false, kFolk10}, // Torbrand Wick-Hand
    {0x299DF, {-56886, 14499, -6720}, false, kFolk10}, // Zahrasha
    {0x299E7, {-54369, 15416, -7516}, false, kFolk10}, // Aslaug Reed-Step
    {0x299F0, {-56712, 7422, -5764}, false, kFolk10}, // Sigga Black-Chimney
    {0x299F9, {-56925, 8171, -5747}, false, kFolk10}, // Orm Half-Chisel
    {0x29A02, {-56934, 6513, -5660}, false, kFolk10}, // Yrla One-More
    {0x29A0A, {-52485, 6848, -6644}, false, kFolk10}, // Nelvasa Uvenim
    {0x29A14, {-53136, 5732, -6612}, false, kFolk10}, // Dravos Uvenim
    {0x29A1C, {-52282, 5693, -6644}, false, kFolk10}, // Velis Andaryn
    {0x29A24, {-53136, 5732, -6612}, false, kFolk10}, // Roald Ketilsson
    {0x3D513, {-67486, 16494, -5660}, false, kFolk10}, // Snaefrid Low-Voice
    {0x3D51D, {-66804, 14859, -5452}, false, kFolk10}, // Brodd Broad-Ladle
    {0x3D525, {-67486, 16494, -5660}, false, kFolk10}, // Jo'rahni
    {0x3D52B, {-70227, 15083, -5484}, false, kFolk10}, // Nerise Omavel
    {0x3D534, {-69635, 16385, -5628}, false, kFolk10}, // Geirleif Half-Ear
    {0x3D53D, {-69942, 11317, -4508}, false, kFolk10}, // Steingerd Page-Turner
    {0x3D546, {-68907, 11739, -4490}, false, kFolk10}, // Marius Varo
    {0x3D54F, {-67664, 11223, -4756}, false, kFolk10}, // Yvaine Tisserand
    {0x3D557, {-66958, 11090, -4756}, false, kFolk10}, // Eilif Plumb-Hand
    {0x3D55F, {-71174, 7296, -4964}, false, kFolk10}, // Thjodhild Open-Hand
    {0x3D568, {-68136, 6211, -5036}, false, kFolk10}, // Thorarna Early-Fire
    {0x3D571, {-66798, 6599, -5140}, false, kFolk10}, // Erlend Bent-Hoop
    {0x3D57A, {-65804, 6617, -5204}, false, kFolk10}, // Thorkatla Barley-Hand
    {0x3D584, {-70248, 6401, -5124}, false, kFolk10}, // Eystein Slow-Wheel
    {0x3D58C, {-62942, 8486, -4948}, false, kFolk10}, // Hroar Rope-Wind
    {0x3D595, {-62070, 9020, -5036}, false, kFolk10}, // Séverine Doraine
    {0x3D59C, {-61715, 14161, -5340}, false, kFolk10}, // Ssuvik Reedtongue
    {0x3D5A4, {-57464, 8917, -5476}, false, kFolk10}, // Sigurd Long-Rope
    {0x3D5AC, {-58047, 9499, -5476}, false, kFolk10}, // Aurelie Vauclair
    {0x3D5B4, {-60851, 8920, -5236}, false, kFolk10}, // Jalil Tarvesh
    {0x3D5BC, {-58614, 4499, -5596}, false, kFolk10}, // Corvin Hale
    {0x3D5C7, {-57807, 3984, -5692}, false, kFolk10}, // Sefa Morr
    {0x3D5CF, {-61520, 7579, -5300}, false, kFolk10}, // Ebbe Lantern-Walk
    {0x3D5D7, {-58245, 7593, -5372}, false, kFolk10}, // Freydis Lint-Hand
    {0x3D5DF, {-62486, 8132, -5068}, false, kFolk10}, // Tsaaki Lightfoot
    {0x3D5E7, {-52193, 9624, -6508}, false, kFolk10}, // Elenwen Dorn
    {0x3D5EF, {-56855, 9058, -5668}, false, kFolk10}, // Lucan Vell
    {0x3D5F8, {-52597, 11096, -6780}, false, kFolk10}, // Ingrid Harrowsdottir
    {0x3D600, {-51863, 11058, -6540}, false, kFolk10}, // Ghorza gro-Ulm
    {0x3D608, {-52484, 10456, -6516}, false, kFolk10}, // Vesna Ashmere
    {0x3D610, {-54560, 8421, -6380}, false, kFolk10}, // Taalo Mirrin
    {0x3D618, {-55373, 14687, -7100}, false, kFolk10}, // Hallgeir Stone-Oar
    {0x3D620, {-60255, 15085, -5876}, false, kFolk10}, // Bersi Lost-Axe
    {0x3D628, {-59184, 15700, -6380}, false, kFolk10}, // Rahzi Quiet-Paws
    {0x3D630, {-55664, 4627, -6204}, false, kFolk10}, // Asira Vennet
    {0x3D638, {-56925, 8171, -5747}, false, kFolk10}, // Ilvrin Sul
    {0x3D640, {-55996, 3472, -5924}, false, kFolk10}, // Ulfrik Cold-Kettle
    {0x3D648, {-51705, 9154, -6596}, false, kFolk10}, // Ilvenne Sallow-Leaf
    {0x3D650, {-54686, 2822, -6212}, false, kFolk10}, // Bjarni Long-Rope
    {0x3D659, {-55372, 3461, -6108}, false, kFolk10}, // Dalvyn Serrath
    {0x3D661, {-71715, 16277, -5548}, false, kFolk10}, // Sigrid Fallowmere
    {0x3D66A, {-64734, 17146, -5772}, false, kFolk10}, // Tovar Lenn
    {0x3D671, {-65122, 14303, -5332}, false, kFolk10}, // Ylfa Harrowgate
    {0x3D679, {-68481, 14681, -5428}, false, kFolk10}, // Anika Duskwater
    {0x3D681, {-64763, 13741, -5260}, false, kFolk10}, // Bjorn Tallowgrave
    {0x3D689, {-72253, 14758, -5220}, false, kFolk10}, // Eydis Ashmantle
    {0x3D691, {-65405, 15970, -5388}, false, kFolk10}, // Kjel Brandvold
    {0x3D699, {-63937, 15858, -5692}, false, kFolk10}, // Amaya Sunrunner
    {0x3D6A1, {-72568, 13885, -5092}, false, kFolk10}, // Torfi Oakbreath
    {0x3D6A9, {-70133, 13872, -5332}, false, kFolk10}, // Mirela Vossen
    {0x3D6B3, {-64952, 16038, -5484}, false, kFolk10}, // Coen Duvakin
    {0x3D6BB, {-68390, 11692, -4508}, false, kFolk10}, // Berhta Grey-Mouth
    {0x3D6C3, {-68070, 9004, -4780}, false, kFolk10}, // Tobiah Rell
    {0x3D6CB, {-71039, 11466, -4285}, false, kFolk10}, // Teleryn Savoth
    {0x3D6D5, {-71842, 12717, -4772}, false, kFolk10}, // Rathi Sul
    {0x3D6DD, {-64158, 7435, -4932}, false, kFolk10}, // Bjolf Ashdal
    {0x3D6EA, {-67449, 8198, -4908}, false, kFolk10}, // Ilse Marrow
    {0x3D6F2, {-68322, 7676, -4796}, false, kFolk10}, // Hasir Dunmere
    {0x3D6FA, {-68943, 8375, -4700}, false, kFolk10}, // Ri'sala of the Long Step
};
constexpr BattleGround::Person kAtReedholmPeople[] = { // The Dry House
    {0x45F85, {-19379, -11968, -6293}, false, kFolk10}, // Ingunn Broad-Oar
    {0x45F8F, {-19379, -11968, -6293}, false, kFolk10}, // Hjalmund Broad-Oar
    {0x45F96, {-19379, -11968, -6293}, false, kFolk10}, // Signe Broad-Oar
    {0x45F9C, {-19379, -11968, -6293}, false, kFolk10}, // Sigvard Broad-Oar
    {0x45FA1, {-19379, -11968, -6293}, false, kFolk10}, // Marcella Vantinus
    {0x45FA7, {-23218, -7860, -6332}, false, kFolk10}, // Olvir Quiet-Net
    {0x45FAF, {-21468, -9505, -6396}, false, kFolk10}, // Eskil Keel-Hand
    {0x45FB7, {-21787, -8010, -6052}, false, kFolk10}, // Counts-the-Reeds
    {0x45FBF, {-20305, -10404, -6476}, false, kFolk10}, // Thyra Ash-Sleeve
    {0x45FC7, {-19064, -11144, -6420}, false, kFolk10}, // Audun Long-Ladle
    {0x45FCF, {-19950, -12337, -6268}, false, kFolk10}, // Nethrin Oakwhisper
    {0x45FD7, {-19950, -12337, -6268}, false, kFolk10}, // Aerwyn Oakwhisper
    {0x45FDD, {-19950, -12337, -6268}, false, kFolk10}, // Liv Far-Step
    {0x45FE3, {-20683, -11551, -6236}, false, kFolk10}, // Ketil Twice-Wound
    {0x45FEA, {-20683, -11551, -6236}, false, kFolk10}, // Hedda Twice-Wound
    {0x45FF0, {-20683, -11551, -6236}, false, kFolk10}, // Holds-the-Far-End
};
constexpr BattleGround::Person kAtHarkfallPeople[] = { // The Strong House
    {0x68BD3, {-96990, 8836, -1124}, false, kFolk10}, // Maelis Dunmorrow
    {0x68BDD, {-94638, 9831, -1788}, false, kFolk10}, // Hroldir Ash-Hand
    {0x68BE6, {-94638, 9831, -1788}, false, kFolk10}, // Dagna Ash-Hand
    {0x68BEC, {-97219, 16004, -1719}, false, kFolk10}, // Corwyn Fallowend
    {0x68BF5, {-101730, 15209, -1132}, false, kFolk10}, // Brude Carrick
    {0x68BFF, {-98455, 17592, -2172}, false, kFolk10}, // Nessa Ostwick
    {0x68C07, {-99060, 16623, -1716}, false, kFolk10}, // Fergan Tarn
    {0x68C10, {-99060, 16623, -1716}, false, kFolk10}, // Aibhe Tarn
    {0x68C16, {-99577, 12503, -1244}, false, kFolk10}, // Oddny Late-Light
    {0x68C1E, {-101583, 11300, -1263}, false, kFolk10}, // Perrin Ostwick
    {0x68C26, {-100735, 10656, -1268}, false, kFolk10}, // Celeste Marrivaux
    {0x68C2E, {-99130, 10565, -1308}, false, kFolk10}, // Hild Grey-Smoke
    {0x68C37, {-100391, 12274, -1268}, false, kFolk10}, // Idris at-Senhal
    {0x68C3F, {-101641, 12433, -1300}, false, kFolk10}, // Ahnjarra
    {0x68C47, {-98569, 18194, -1723}, false, kFolk10}, // Bjarte Grey-Smoke
    {0x68C4F, {-98119, 15891, -1720}, false, kFolk10}, // Annick Strell
    {0x68C57, {-95576, 8709, -1492}, false, kFolk10}, // Mogra gra-Durzol
    {0x68C60, {-102049, 14154, -1157}, false, kFolk10}, // Sorcha Vael
    {0x68C68, {-96217, 8649, -1196}, false, kFolk10}, // Arnvid Still-Hand
    {0x68C71, {-102171, 13424, -1158}, false, kFolk10}, // Linnet Pellwyn
};
constexpr BattleGround::Person kAtKeelhomePeople[] = { // The Low Tower
    {0x87575, {-5534, 107604, -12764}, false, kFolk10}, // Thorgerd Keel-Mother
    {0x8757F, {-4681, 115178, -13635}, false, kFolk10}, // Torvald Ash-Hand
    {0x87589, {-5742, 115203, -13636}, false, kFolk10}, // Solrun Torvaldsdottir
    {0x87592, {-7821, 115203, -13602}, false, kFolk10}, // Eirik Rope-Warden
    {0x8759A, {-4958, 114533, -13635}, false, kFolk10}, // Marit Two-Ladles
    {0x875A2, {-7034, 114529, -13532}, false, kFolk10}, // Audhild Dry-Cloak
    {0x875AA, {-3715, 112074, -13742}, false, kFolk10}, // Gharzola gra-Morduk
    {0x875B4, {-3715, 112074, -13742}, false, kFolk10}, // Borzug gro-Morduk
    {0x875BA, {-6565, 111121, -13284}, false, kFolk10}, // Hallgrim Rib-Setter
    {0x875C2, {-6565, 112829, -13331}, false, kFolk10}, // Yrsa Black-Thumb
    {0x875CA, {-6355, 110833, -13264}, false, kFolk10}, // Drals Othrenim
    {0x875D2, {-11956, 109174, -13148}, false, kFolk10}, // Asta Storm-Widow
    {0x875DB, {-4015, 108760, -13000}, false, kFolk10}, // Corentin Maulay
    {0x875E3, {-5534, 107604, -12764}, false, kFolk10}, // Vemund Count-Twice
    {0x875EA, {-5534, 107604, -12764}, false, kFolk10}, // Brynhild Hill-Eye
    {0x875EF, {-11956, 112128, -13324}, false, kFolk10}, // Sigvat Half-Drowned
    {0x875F7, {-11343, 110855, -13205}, false, kFolk10}, // Borghild Early-Bread
    {0x87600, {-11248, 107676, -12970}, false, kFolk10}, // Brokk Varsson
    {0x87608, {-3344, 114321, -13812}, false, kFolk10}, // Decius Varo
    {0x87611, {-2238, 114321, -13814}, false, kFolk10}, // Nazir al-Tavani
};
constexpr BattleGround::Person kAtSteamholtPeople[] = { // The Spare Bowl
    {0xC73BC, {120057, -13575, -10236}, false, kFolk10}, // Halldis Warm-Stone
    {0xC73C6, {120057, -13575, -10236}, false, kFolk10}, // Eyvar Warm-Stone
    {0xC73CE, {123187, -12814, -10388}, false, kFolk10}, // Gudmar Broad-Ladle
    {0xC73D6, {119853, -18517, -10130}, false, kFolk10}, // Hjordan Light-Sleep
    {0xC73DA, {119416, -18478, -10100}, false, kFolk10}, // Velas Omarin
    {0xC73DF, {119416, -18478, -10100}, false, kFolk10}, // Sigrun Bent-Nail
    {0xC73E3, {118077, -13984, -10471}, false, kFolk10}, // Drevasa Ilvani
    {0xC73E6, {118077, -13984, -10471}, false, kFolk10}, // Nerano Ilvani
    {0xC73EA, {117935, -14430, -10436}, false, kFolk10}, // Yrla Snow-Thumb
    {0xC73EE, {117914, -14968, -10436}, false, kFolk10}, // Dips-In-Blue
    {0xC73F0, {117740, -16031, -10260}, false, kFolk10}, // Osvif Cracked-Bowl
    {0xC73F4, {123367, -15967, -9950}, false, kFolk10}, // Svanlaug Ash-Loaf
    {0xC73F7, {123548, -16227, -9956}, false, kFolk10}, // Oddny Two-Looms
    {0xC73FB, {121281, -18083, -10068}, false, kFolk10}, // Counts-The-Seeds
    {0xC73FF, {121946, -18013, -10036}, false, kFolk10}, // Vemund Three-Sacks
    {0xC7401, {121609, -19055, -9884}, false, kFolk10}, // Mirasa Relothi
    {0xC7404, {121758, -19020, -9884}, false, kFolk10}, // Arnulf Salt-Lid
    {0xC7408, {126622, -12028, -10108}, false, kFolk10}, // Waits-For-Herons
    {0xC740B, {126622, -11678, -10112}, false, kFolk10}, // Hallgerd Leek-Field
    {0xC740D, {126622, -10782, -10244}, false, kFolk10}, // Steinar Nine-Lanterns
};
constexpr BattleGround::Person kAtAskwellPeople[] = { // The Second Bowl
    {0xE57B1, {135252, 67210, -8628}, false, kFolk10}, // Ingrild Deep-Snow
    {0xE57BB, {135252, 67210, -8628}, false, kFolk10}, // Hergeir Half-Bowl
    {0xE57C4, {135252, 67210, -8628}, false, kFolk10}, // Mazhirra of the Long Road
    {0xE57CC, {135252, 67210, -8628}, false, kFolk10}, // Audbern Oak-Thumb
    {0xE57D1, {135252, 67210, -8628}, false, kFolk10}, // Asvor Ember-Hand
    {0xE57D6, {135252, 67210, -8628}, false, kFolk10}, // Vebrand Rope-Walker
    {0xE57DB, {135252, 67210, -8628}, false, kFolk10}, // Mathieu Corvane
    {0xE57E0, {135252, 67210, -8628}, false, kFolk10}, // Arnthrud Frost-Acre
    {0xE57E5, {135252, 67210, -8628}, false, kFolk10}, // Solvi White-Thread
    {0xE57EA, {135252, 67210, -8628}, false, kFolk10}, // Hrefna Coal-Braid
    {0xE57EF, {135252, 67210, -8628}, false, kFolk10}, // Eyvald Coal-Braid
    {0xE57F4, {135252, 67210, -8628}, false, kFolk10}, // Vedran Selothil
    {0xE57F9, {135252, 67210, -8628}, false, kFolk10}, // Bergdis Barley-Hand
    {0xE57FE, {145872, 65223, -9468}, false, kFolk10}, // Tyrild Loose-Leaf
    {0xE5806, {140643, 64136, -9188}, false, kFolk10}, // Aslund Long-Pole
    {0xE580D, {135252, 67210, -8628}, false, kFolk10}, // Nerisa Selothil
    {0xE5811, {135252, 67210, -8628}, false, kFolk10}, // Kjell Frost-Acre
    {0xE5815, {135252, 67210, -8628}, false, kFolk10}, // Sindvar Warm-Door
    {0xE581A, {135252, 67210, -8628}, false, kFolk10}, // Colette Ferrane
    {0xE581D, {135252, 67210, -8628}, false, kFolk10}, // Thorgny Sea-Took
};
constexpr BattleGround::Person kAtEmberwardPeople[] = { // The Hearing House
    {0x1071FD, {48765, 24156, -6348}, false, kFolk10}, // Jorunda Cold-Hearth
    {0x107207, {47559, 25685, -6671}, false, kFolk10}, // Stigmar Two-Winters
    {0x107210, {49137, 25679, -6518}, false, kFolk10}, // Ingvild Even-Hand
    {0x107218, {47770, 24186, -6564}, false, kFolk10}, // Eskild Dry-Quill
    {0x107220, {42703, 27399, -7928}, false, kFolk10}, // Gudlaug Broad-Porch
    {0x10722A, {41955, 25602, -7679}, false, kFolk10}, // Haldor Needle
    {0x107232, {42723, 27793, -7963}, false, kFolk10}, // Sigvald Long-Rein
    {0x10723A, {45575, 27313, -7684}, false, kFolk10}, // Ushat gra-Durgash
    {0x107243, {45575, 27313, -7684}, false, kFolk10}, // Gorzul gro-Durgash
    {0x10724A, {44022, 29279, -7684}, false, kFolk10}, // Lurog gro-Morkul
    {0x107253, {44022, 29279, -7684}, false, kFolk10}, // Yadba gra-Morkul
    {0x107257, {45843, 28629, -7684}, false, kFolk10}, // Kettil Bronze-Ear
    {0x10725F, {43232, 28638, -7684}, false, kFolk10}, // Asmund Bent-Nail
    {0x107269, {43232, 28638, -7684}, false, kFolk10}, // Hjalti Bent-Nail
    {0x10726F, {39076, 23683, -7124}, false, kFolk10}, // Thorgerd Fair-Scale
    {0x107279, {39025, 23038, -7124}, false, kFolk10}, // Oddny First-Loaf
    {0x107281, {39716, 21361, -6844}, false, kFolk10}, // Hallgrim Shed-Antler
    {0x107289, {38774, 21110, -6844}, false, kFolk10}, // Arnvid Shed-Antler
    {0x107291, {42703, 27399, -7928}, false, kFolk10}, // Mirelle Aurtenne
    {0x107297, {42703, 27399, -7928}, false, kFolk10}, // Aslaug Warm-Word
    {0x10729D, {42703, 27399, -7928}, false, kFolk10}, // Ragnvald Green-Roof
    {0x1072A3, {42703, 27399, -7928}, false, kFolk10}, // Nahir at-Sadan
    {0x1072A9, {42703, 27399, -7928}, false, kFolk10}, // Solrun Cold-Hearth
    {0x1072B0, {42703, 27399, -7928}, false, kFolk10}, // Drenila Othreni
    {0x1072B6, {42703, 27399, -7928}, false, kFolk10}, // Velas Othreni
    {0x1072BB, {42703, 27399, -7928}, false, kFolk10}, // Geirmund Last-Light
    {0x1072BE, {42703, 27399, -7928}, false, kFolk10}, // Bergthora Deep-Pot
    {0x1072C3, {42703, 27399, -7928}, false, kFolk10}, // Ulfar Laid-Down
};
constexpr BattleGround::Person kAtEmberstepPeople[] = { // The Full Bowl
    {0x12556A, {203943, -111088, 7316}, false, kFolk10}, // Ilvani Sareloth
    {0x125574, {203943, -111088, 7316}, false, kFolk10}, // Hromund Ash-Beard
    {0x12557B, {203943, -111088, 7316}, false, kFolk10}, // Thorlaug Ash-Beard
    {0x125581, {203943, -111088, 7316}, false, kFolk10}, // Skarde Rye-Hand
    {0x125586, {204853, -111473, 7179}, false, kFolk10}, // Asfrid Broad-Ladle
    {0x12558E, {204853, -111473, 7179}, false, kFolk10}, // Hjolmar Broad-Ladle
    {0x125594, {205722, -111221, 7244}, false, kFolk10}, // Nerile Dravas
    {0x12559C, {205722, -111221, 7244}, false, kFolk10}, // Tolvyn Dravas
    {0x1255A3, {205722, -111221, 7244}, false, kFolk10}, // Mirise Falvel
    {0x1255A9, {204309, -112076, 7092}, false, kFolk10}, // Steinkel Long-Rein
    {0x1255B1, {204309, -112076, 7092}, false, kFolk10}, // Dalsa Long-Rein
    {0x1255B6, {204309, -112076, 7092}, false, kFolk10}, // Bergdis Long-Rein
    {0x1255BD, {208908, -111655, 7564}, false, kFolk10}, // Galdres Verano
    {0x1255C4, {208908, -111655, 7564}, false, kFolk10}, // Ulfkel Stone-Thumb
};
constexpr BattleGround::Person kAtRainkeepPeople[] = { // The Long Hall
    {0x145D05, {-125605, -28595, 1347}, false, kFolk10}, // Maurienne Estelot
    {0x145D0F, {-125605, -28595, 1347}, false, kFolk10}, // Hjorvald Stillwater
    {0x145D17, {-125488, -28013, 1396}, false, kFolk10}, // Thibaud Aubelle
    {0x145D1F, {-124916, -28996, 1073}, false, kFolk10}, // Ysolt Caerwyn
    {0x145D27, {-124916, -28996, 1073}, false, kFolk10}, // Torgrim Ash-Field
    {0x145D2E, {-124527, -28603, 1012}, false, kFolk10}, // Liselle Aubelle
    {0x145D34, {-124527, -28603, 1012}, false, kFolk10}, // Corrin Dray
    {0x145D3A, {-124527, -28603, 1012}, false, kFolk10}, // Solvild Low-Branch
    {0x145D40, {-124527, -28603, 1012}, false, kFolk10}, // Odran Vell
    {0x145D44, {-124527, -28603, 1012}, false, kFolk10}, // Samira at-Dunor
    {0x145D49, {-123788, -27293, 972}, false, kFolk10}, // Urzog gro-Shalak
    {0x145D50, {-123788, -27293, 972}, false, kFolk10}, // Anselme Roche
    {0x145D56, {-124738, -27950, 1100}, false, kFolk10}, // Vigleik Half-Coin
};
constexpr BattleGround::Person kAtReedhavenPeople[] = { // The Weavers' Long Hall
    {0x166DCD, {-52730, 76399, -13652}, false, kFolk10}, // Ragnvild Stone-Reed
    {0x166DD7, {-52730, 76399, -13652}, false, kFolk10}, // Bergthor Stone-Reed
    {0x166DDE, {-52898, 80273, -13932}, false, kFolk10}, // Dagfinn Warm-Hearth
    {0x166DE8, {-52820, 78705, -13932}, false, kFolk10}, // Halvard Fair-Weight
    {0x166DF1, {-53917, 80510, -13932}, false, kFolk10}, // Sunnifa Mint-Hand
    {0x166DF9, {-53966, 79306, -13932}, false, kFolk10}, // Aldis Late-Lamp
    {0x166E01, {-52947, 82706, -13908}, false, kFolk10}, // Kolgrim Ash-Sleeve
    {0x166E09, {-52998, 84693, -13972}, false, kFolk10}, // Styrmir Still-Water
    {0x166E11, {-53755, 83360, -13964}, false, kFolk10}, // Bera Three-Knots
    {0x166E19, {-58520, 82700, -13900}, false, kFolk10}, // Dagrun Willow-Hand
    {0x166E22, {-60518, 83632, -13900}, false, kFolk10}, // Eyvor Grey-Braid
    {0x166E2B, {-59788, 84483, -13900}, false, kFolk10}, // Wades-Before-Dawn
    {0x166E33, {-59360, 78315, -13932}, false, kFolk10}, // Finna Broad-Loaf
    {0x166E3D, {-59360, 78315, -13932}, false, kFolk10}, // Ingvar Asgerdson
    {0x166E43, {-60448, 76562, -13932}, false, kFolk10}, // Ulfgrim Black-Spade
    {0x166E4B, {-59570, 76820, -13932}, false, kFolk10}, // Skarde Deep-Cut
    {0x166E53, {-58442, 76882, -13932}, false, kFolk10}, // Elisenne Varnoit
    {0x166E5B, {-54573, 77252, -13756}, false, kFolk10}, // Ingrun Slow-Hammer
    {0x166E63, {-50987, 77827, -13779}, false, kFolk10}, // Vigleik Long-Watch
    {0x166E6B, {-59788, 84483, -13900}, false, kFolk10}, // Kolbeinn Reed-Cutter
};
constexpr BattleGround::Person kAtNewhearthPeople[] = { // The Bread House
    {0x185543, {1692, -82543, 5156}, false, kFolk10}, // Hrefna Key-Ring
    {0x18554D, {1692, -82543, 5156}, false, kFolk10}, // Torgeir Slow-Step
    {0x185554, {1692, -82543, 5156}, false, kFolk10}, // Bergthor Pine-Hand
    {0x18555B, {1692, -82543, 5156}, false, kFolk10}, // Dagrun Half-Loom
    {0x18555E, {1133, -81550, 5172}, false, kFolk10}, // Aldis Oven-Warm
    {0x185568, {1133, -81550, 5172}, false, kFolk10}, // Dagfinn Flour-Arm
    {0x18556D, {2177, -83397, 5259}, false, kFolk10}, // Perrine Maurard
    {0x185573, {2177, -83397, 5259}, false, kFolk10}, // Signy Fell-Road
    {0x18557A, {2177, -83397, 5259}, false, kFolk10}, // Aulus Varro
    {0x185580, {2177, -83397, 5259}, false, kFolk10}, // Bera Marsh-Mint
    {0x185585, {321, -81689, 5084}, false, kFolk10}, // Halvard Leek-Beard
    {0x18558D, {321, -81689, 5084}, false, kFolk10}, // Fenja Halvard's-Daughter
};
constexpr BattleGround::Person kAtSaltrimePeople[] = { // The Upturned Keel
    {0x1A8071, {-75698, 130835, -13546}, false, kFolk10}, // Ragna Stone-Keel
    {0x1A807B, {-77035, 130130, -13300}, false, kFolk10}, // Torvald Late-Light
    {0x1A8084, {-75502, 129034, -13116}, false, kFolk10}, // Aurelian Varro
    {0x1A808E, {-78792, 127529, -13116}, false, kFolk10}, // Hakon Bare-Hand
    {0x1A8097, {-77000, 129311, -13356}, false, kFolk10}, // Livia Varro
    {0x1A809F, {-73871, 129577, -12940}, false, kFolk10}, // Vemund Long-Strand
    {0x1A80A7, {-71956, 128914, -12636}, false, kFolk10}, // Brenna Anchor-Arm
    {0x1A80AF, {-71956, 128914, -12636}, false, kFolk10}, // Sindre Ash-Sleeve
    {0x1A80B5, {-73589, 128247, -12812}, false, kFolk10}, // Ingvild Rib-Cutter
    {0x1A80BD, {-82235, 130494, -13420}, false, kFolk10}, // Ormar Tar-Beard
    {0x1A80C6, {-82311, 132468, -13636}, false, kFolk10}, // Gudny Pan-Warm
    {0x1A80CF, {-83083, 130556, -13420}, false, kFolk10}, // Kolbein Wheel-Rut
    {0x1A80D7, {-75026, 133007, -13788}, false, kFolk10}, // Asgerd Low-Tide
    {0x1A80E1, {-74884, 134197, -13788}, false, kFolk10}, // Swims-Under-Keels
    {0x1A80E9, {-73661, 132902, -13372}, false, kFolk10}, // Calindor
    {0x1A80F1, {-73661, 132902, -13372}, false, kFolk10}, // Nirwaen
    {0x1A80F6, {-73904, 134127, -13476}, false, kFolk10}, // Hrolf Two-Oars
    {0x1A80FE, {-73904, 134127, -13476}, false, kFolk10}, // Oddny Two-Oars
    {0x1A8104, {-78065, 127342, -13116}, false, kFolk10}, // Gaute Crust-Breaker
    {0x1A810E, {-79492, 127529, -13116}, false, kFolk10}, // Maelle Dorvine
};
constexpr BattleGround::Person kAtRopeholdPeople[] = { // The Long Keel
    {0x1C84D8, {-159870, 104026, -12580}, false, kFolk10}, // Ragna Stone-Pile
    {0x1C84E2, {-156041, 104615, -13140}, false, kFolk10}, // Hallbjorn Long-Arm
    {0x1C84EC, {-156041, 104615, -13140}, false, kFolk10}, // Ashild Wet-Boots
    {0x1C84F3, {-156041, 104615, -13140}, false, kFolk10}, // Torfinn Two-Nets
    {0x1C84F6, {-156041, 104615, -13140}, false, kFolk10}, // Oddlaug Herring-Hand
    {0x1C84FD, {-160344, 108302, -13772}, false, kFolk10}, // Osmund Penny-None
    {0x1C8505, {-159896, 102739, -12580}, false, kFolk10}, // Ingrith Warm-Hands
    {0x1C850D, {-159870, 104026, -12580}, false, kFolk10}, // Kolbein Late-to-Bed
    {0x1C8513, {-165227, 102040, -13388}, false, kFolk10}, // Bergthora Nail-Biter
    {0x1C851D, {-163066, 100310, -13284}, false, kFolk10}, // Hrolleif Hemp-Beard
    {0x1C8525, {-164898, 102840, -13388}, false, kFolk10}, // Jofrid Grey-Crust
    {0x1C852D, {-165017, 100710, -13492}, false, kFolk10}, // Steinar Bow-Eye
    {0x1C8535, {-162830, 102852, -12932}, false, kFolk10}, // Vebjorn Name-Board
    {0x1C853D, {-158315, 101725, -11532}, false, kFolk10}, // Gunnvor Early-Up
    {0x1C8545, {-158102, 103169, -12164}, false, kFolk10}, // Lirendil
    {0x1C854D, {-156807, 103379, -12164}, false, kFolk10}, // Cassius Orvane
    {0x1C8556, {-156041, 104615, -13140}, false, kFolk10}, // Alfdis Full-Ladle
    {0x1C855B, {-156349, 106418, -13284}, false, kFolk10}, // Thorleik Fair-Weight
    {0x1C8563, {-156495, 101574, -11532}, false, kFolk10}, // Arnkel No-Flag
    {0x1C856C, {-160959, 108332, -13676}, false, kFolk10}, // Jorund Shoal-Finder
};
constexpr BattleGround::Person kAtBirchwaterPeople[] = { // The Strong House
    {0x1E63DF, {159669, -71269, 9062}, false, kFolk10}, // Ragna Birch-Hand
    {0x1E63E9, {157260, -71453, 9902}, false, kFolk10}, // Vegard Stone-Watch
    {0x1E63F2, {160814, -75785, 8220}, false, kFolk10}, // Steinunn Even-Scale
    {0x1E63FC, {153417, -66408, 9900}, false, kFolk10}, // Halvar Long-Oar
    {0x1E6404, {153417, -66408, 9900}, false, kFolk10}, // Eirik Long-Oar
    {0x1E640B, {152298, -68292, 9900}, false, kFolk10}, // Swims-Under-Ice
    {0x1E6413, {152288, -66654, 9900}, false, kFolk10}, // Skapti Smoke-Beard
    {0x1E641B, {159669, -71269, 9062}, false, kFolk10}, // Yrsa Wide-Eave
    {0x1E6422, {156532, -69776, 9902}, false, kFolk10}, // Tholvyn Selthin
    {0x1E642A, {158724, -74929, 9062}, false, kFolk10}, // Gunnvald Slow-Hammer
    {0x1E6432, {157289, -72563, 9902}, false, kFolk10}, // Embla Bee-Daughter
    {0x1E6438, {149950, -69597, 9900}, false, kFolk10}, // Tordis Tar-Hand
    {0x1E6440, {156286, -63130, 9900}, false, kFolk10}, // Bergthora Honey-Garth
    {0x1E6448, {156799, -79000, 9900}, false, kFolk10}, // Elianne Morvane
    {0x1E644E, {152159, -74096, 10882}, false, kFolk10}, // Hreidar Barley-Back
    {0x1E6453, {159669, -71269, 9062}, false, kFolk10}, // Kolbein Ash-Road
    {0x1E645B, {154240, -66324, 9900}, false, kFolk10}, // Asgrim Plumb-Line
    {0x1E6460, {150447, -73635, 10882}, false, kFolk10}, // Jofrid Goat-Song
    {0x1E6468, {150560, -66395, 9900}, false, kFolk10}, // Fabrian Veturo
    {0x1E6470, {159669, -71269, 9062}, false, kFolk10}, // Stig Open-Hand
    {0x1EBBB1, {147649, -78422, 12702}, false, kFolk10}, // Gromakh gro-Bashgul
    {0x1EBBBB, {149815, -79922, 12702}, false, kFolk10}, // Ushnaar gra-Dumul
    {0x1EBBC4, {147649, -78422, 12702}, false, kFolk10}, // Mazgob gro-Orsim
    {0x1EBBCC, {149815, -79922, 12702}, false, kFolk10}, // Batul gra-Yazgash
    {0x1EBBD2, {147649, -78422, 12702}, false, kFolk10}, // Oghuk gro-Shatmar
    {0x1EBBD6, {149815, -79922, 12702}, false, kFolk10}, // Ramazga gra-Bol
    {0x1EBBDD, {147344, -77232, 11860}, false, kFolk10}, // Lugrum gro-Ghash
    {0x1EBBE5, {149225, -76849, 11860}, false, kFolk10}, // Sharog gra-Ashaz
    {0x1EBBEE, {148268, -76007, 11862}, false, kFolk10}, // Durgat gro-Mulakh
    {0x1EBBF7, {150070, -81273, 11860}, false, kFolk10}, // Yotul gra-Lumol
    {0x1EBBFF, {148322, -81661, 11860}, false, kFolk10}, // Borub gro-Katash
    {0x1EBC08, {145481, -78042, 11861}, false, kFolk10}, // Ogha gra-Murtaz
    {0x1EBC10, {146876, -76552, 11862}, false, kFolk10}, // Nazhak gro-Brugh
    {0x1EBC19, {150428, -76697, 11860}, false, kFolk10}, // Gashnak gra-Ulmug
    {0x1EBC23, {149806, -82686, 11861}, false, kFolk10}, // Kurlash gro-Ibul
    {0x1EBC2A, {148159, -82087, 11860}, false, kFolk10}, // Atoga gra-Snagg
    {0x1EBC31, {149595, -74596, 10876}, false, kFolk10}, // Gorzum gro-Larak
    {0x1EBC3A, {159669, -71269, 9062}, false, kFolk10}, // Mogak gra-Larak
    {0x1EBC40, {152424, -76435, 10876}, false, kFolk10}, // Ragbur gro-Larak
    {0x1EBC46, {150142, -72033, 9900}, false, kFolk10}, // Uzka gra-Mazoga
    {0x1EBC4F, {158702, -79975, 9900}, false, kFolk10}, // Shagrol gro-Mazoga
    {0x1EBC57, {159669, -71269, 9062}, false, kFolk10}, // Burza gra-Dushnikh
    {0x1EBC5E, {152521, -73006, 9900}, false, kFolk10}, // Ghamorz gro-Uzug
    {0x1EBC67, {153326, -73404, 9900}, false, kFolk10}, // Volen gra-Uzug
    {0x1EBC6F, {149595, -74596, 10876}, false, kFolk10}, // Lashbag gro-Ogdub
    {0x1EBC76, {159669, -71269, 9062}, false, kFolk10}, // Bagrak gro-Gatuk
    {0x1EBC7B, {152424, -76435, 10876}, false, kFolk10}, // Dulug gra-Gatuk
    {0x1EBC81, {150142, -72033, 9900}, false, kFolk10}, // Urzoga gra-Bharg
    {0x1EBC87, {158702, -79975, 9900}, false, kFolk10}, // Narzul gro-Bharg
    {0x1EBC8E, {159669, -71269, 9062}, false, kFolk10}, // Sharn gra-Kharz
    {0x1EBC92, {152521, -73006, 9900}, false, kFolk10}, // Olgoth gro-Mug
    {0x1EBC98, {153326, -73404, 9900}, false, kFolk10}, // Arzakh gro-Khamagh
    {0x1EBC9C, {149595, -74596, 10876}, false, kFolk10}, // Mulgra gra-Khamagh
    {0x1EBCA2, {159669, -71269, 9062}, false, kFolk10}, // Thrag gro-Bor
    {0x1EBCA7, {152424, -76435, 10876}, false, kFolk10}, // Sugha gra-Bor
    {0x1EBCAE, {159669, -71269, 9062}, false, kFolk10}, // Bashnag gro-Ufthak
    {0x1EBCB2, {160606, -70519, 8220}, false, kFolk10}, // Grazda gra-Ufthak
    {0x1EBCBC, {160760, -71193, 8220}, false, kFolk10}, // Ubash gro-Dul
    {0x1EBCC4, {162417, -73531, 8220}, false, kFolk10}, // Nulzag gra-Dul
    {0x1EBCCE, {159669, -71269, 9062}, false, kFolk10}, // Gadba gro-Arn
    {0x1EBCD3, {159669, -71269, 9062}, false, kFolk10}, // Lazghal gra-Arn
    {0x1EBCD9, {160606, -70519, 8220}, false, kFolk10}, // Mokhrul gro-Zagh
    {0x1EBCDD, {160760, -71193, 8220}, false, kFolk10}, // Homraz gra-Zagh
    {0x1EBCE3, {162417, -73531, 8220}, false, kFolk10}, // Ushat gro-Mak
    {0x1EBCE9, {159669, -71269, 9062}, false, kFolk10}, // Bulak gra-Mak
    {0x1EBCEE, {159669, -71269, 9062}, false, kFolk10}, // Ogdum gro-Gular
    {0x1EBCF1, {160606, -70519, 8220}, false, kFolk10}, // Ashgara gra-Gular
    {0x1EBCF5, {159669, -71269, 9062}, false, kFolk10}, // Ruzgash gro-Tumog
    {0x1EBCFA, {156976, -77743, 9900}, false, kFolk10}, // Kharag gra-Tumog
    {0x1EBD02, {159513, -77762, 9900}, false, kFolk10}, // Magub gro-Kazgar
    {0x1EBD0A, {159669, -71269, 9062}, false, kFolk10}, // Shufgar gra-Kazgar
    {0x1EBD0F, {156976, -77743, 9900}, false, kFolk10}, // Dorzog gro-Lham
    {0x1EBD15, {159513, -77762, 9900}, false, kFolk10}, // Gulza gra-Lham
    {0x1EBD1A, {159669, -71269, 9062}, false, kFolk10}, // Hagub gro-Rush
    {0x1EBD1F, {156976, -77743, 9900}, false, kFolk10}, // Zarga gra-Rush
    {0x1EBD26, {159513, -77762, 9900}, false, kFolk10}, // Ghorlug gro-Ush
    {0x1EBD2B, {159669, -71269, 9062}, false, kFolk10}, // Bumra gra-Ush
    {0x1EBD2F, {150142, -72033, 9900}, false, kFolk10}, // Vargash gro-Ogol
    {0x1EBD33, {147344, -77232, 11860}, false, kFolk10}, // Rulfim gro-Snak
    {0x1EBD38, {149225, -76849, 11860}, false, kFolk10}, // Agrob gra-Snak
};
constexpr BattleGround::Person kAtRainboughPeople[] = { // The Stone's Lap
    {0x20653D, {-56855, -69976, -1444}, false, kFolk10}, // Ingrith Stillwater
    {0x206547, {-55024, -67632, -964}, false, kFolk10}, // Ingmund Stillwater
    {0x206551, {-59113, -67731, -636}, false, kFolk10}, // Halla Broad-Ladle
    {0x20655B, {-59058, -66721, -604}, false, kFolk10}, // Storr Two-Notch
    {0x206563, {-56843, -66167, -564}, false, kFolk10}, // Eirdis Long-Grain
    {0x20656B, {-56843, -66167, -564}, false, kFolk10}, // Orthelin Willowmere
    {0x206570, {-58923, -68739, -772}, false, kFolk10}, // Ysoline Marchand
    {0x206578, {-59113, -67731, -636}, false, kFolk10}, // Cassia Verro
    {0x20657E, {-58803, -69396, -1124}, false, kFolk10}, // Svala Ash-Cloak
    {0x206586, {-58803, -69396, -1124}, false, kFolk10}, // Haldor Reed-Hand
    {0x20658C, {-56423, -68681, -1164}, false, kFolk10}, // Jorund Wheel-Ear
    {0x206594, {-55036, -66686, -940}, false, kFolk10}, // Mizharra
    {0x20659C, {-57887, -70555, -1363}, false, kFolk10}, // Gudrun Coal-Braid
    {0x2065A4, {-58294, -70271, -1340}, false, kFolk10}, // Ottar Early-Loaf
    {0x2065AC, {-56722, -70904, -1532}, false, kFolk10}, // Kettil Wet-Sack
    {0x2065B4, {-56722, -70904, -1532}, false, kFolk10}, // Yrsa Pitch-Thumb
    {0x2065B9, {-61431, -69046, -458}, false, kFolk10}, // Gunnleik Flat-Board
    {0x2065C1, {-64274, -75349, 12}, false, kFolk10}, // Alvdis Twice-Green
    {0x2065C9, {-64191, -74307, 36}, false, kFolk10}, // Hakon Grey-Step
    {0x2065D1, {-57077, -65524, -324}, false, kFolk10}, // Eyvar Quiet-Bow
};
constexpr BattleGround::Person kAtLambsrestPeople[] = { // The Sickle, Guest Hall
    {0x226AF7, {5354, 43820, 1324}, false, kFolk10}, // Gudveig Level-Bench
    {0x226B01, {5953, 43928, 1252}, false, kFolk10}, // Torgerd Red-Thread
    {0x226B0A, {5855, 40106, 830}, false, kFolk10}, // Solvor Late-Lamp
    {0x226B12, {8536, 45132, 548}, false, kFolk10}, // Hauk Broad-Table
    {0x226B1B, {8550, 45776, 548}, false, kFolk10}, // Gunnhild Four-Stitch
    {0x226B25, {7976, 45053, 572}, false, kFolk10}, // Osvif Flour-Beard
    {0x226B2D, {7961, 45586, 572}, false, kFolk10}, // Livia Marcella
    {0x226B36, {7976, 43128, 724}, false, kFolk10}, // Tsabhirra
    {0x226B3E, {7100, 39272, 274}, false, kFolk10}, // Thordis Black-Ladle
    {0x226B46, {7100, 39272, 274}, false, kFolk10}, // Borzag gro-Lurn
    {0x226B4C, {6299, 38269, 692}, false, kFolk10}, // Eindrid Chalk-Mark
    {0x226B54, {8750, 37892, -8}, false, kFolk10}, // Hrolf Two-Sledge
    {0x226B5C, {9481, 39217, -9}, false, kFolk10}, // Velasa Drenim
    {0x226B64, {10989, 38101, -636}, false, kFolk10}, // Arnkel Half-Axle
    {0x226B6C, {10783, 45653, -356}, false, kFolk10}, // Perrin Valcoeur
    {0x226B74, {10921, 45126, -289}, false, kFolk10}, // Bergljot Ten-Ewes
    {0x226B7C, {10387, 48186, 60}, false, kFolk10}, // Eyvar Wrapped-Scythe
    {0x226B84, {12408, 47404, -604}, false, kFolk10}, // Jorid Cold-Hand
    {0x226B8C, {7884, 46819, 668}, false, kFolk10}, // Grimkel Counts-Twice
    {0x226B94, {8374, 48149, 832}, false, kFolk10}, // Ragnfrid Night-Bell
};
constexpr BattleGround::Person kAtIronpinePeople[] = { // the Carpenters' House
    {0x2459EE, {-115601, 94787, -6932}, false, kFolk10}, // Hjordra Keel-Turner
    {0x2459F8, {-115601, 94787, -6932}, false, kFolk10}, // Audmund Keel-Turner
    {0x2459FF, {-113699, 99145, -6492}, false, kFolk10}, // Eirvar Ribwright
    {0x245A07, {-113699, 99145, -6492}, false, kFolk10}, // Aurelia Merro
    {0x245A0D, {-113699, 99145, -6492}, false, kFolk10}, // Bergthor Ribwright
    {0x245A13, {-113699, 99145, -6492}, false, kFolk10}, // Brunhelda Nail-Hand
    {0x245A19, {-113699, 99145, -6492}, false, kFolk10}, // Tavih at-Rahl
    {0x245A1D, {-113699, 99145, -6492}, false, kFolk10}, // Aldis Warm-Crust
    {0x245A22, {-113699, 99145, -6492}, false, kFolk10}, // Halvdan Warm-Crust
    {0x245A27, {-113699, 99145, -6492}, false, kFolk10}, // Eldrid Warm-Crust
    {0x245A2B, {-113699, 99145, -6492}, false, kFolk10}, // Dagfinn Late-Lamp
    {0x245A30, {-113699, 99145, -6492}, false, kFolk10}, // Calindil
    {0x245A35, {-113699, 99145, -6492}, false, kFolk10}, // Bera Seed-Cone
    {0x245A39, {-113699, 99145, -6492}, false, kFolk10}, // Vetle Seed-Cone
    {0x245A3D, {-113699, 99145, -6492}, false, kFolk10}, // Stigand Soot-Beard
    {0x245A42, {-113699, 99145, -6492}, false, kFolk10}, // Eyvor Soot-Hand
    {0x245A46, {-113699, 99145, -6492}, false, kFolk10}, // Aveline Dauvray
    {0x245A49, {-113699, 99145, -6492}, false, kFolk10}, // Halvard Broad-Axe
    {0x245A4E, {-113699, 99145, -6492}, false, kFolk10}, // Finna Pine-Climber
    {0x245A52, {-113699, 99145, -6492}, false, kFolk10}, // Ingvar Green-Bough
};
constexpr BattleGround::Person kAtOpenhandPeople[] = { // The Next One's House
    {0x2652EF, {-77526, 37670, -11286}, false, kFolk10}, // Aldis Half-Cloak
    {0x2652F9, {-77526, 37670, -11286}, false, kFolk10}, // Bera Barley-Hand
    {0x265301, {-77526, 37670, -11286}, false, kFolk10}, // Dagrun Still-Water
    {0x265307, {-77526, 37670, -11286}, false, kFolk10}, // Alaine Merrane
    {0x26530C, {-77526, 37670, -11286}, false, kFolk10}, // Bergthor Oak-Thumb
    {0x265310, {-77526, 37670, -11286}, false, kFolk10}, // Athrys Velothren
    {0x265312, {-77526, 37670, -11286}, false, kFolk10}, // Hroald Grey-Helm
    {0x265314, {-76047, 37840, -10910}, false, kFolk10}, // Vigdis Spoon-Carver
    {0x26531B, {-77526, 37670, -11286}, false, kFolk10}, // Torgrim Two-Planks
    {0x26531E, {-77526, 37670, -11286}, false, kFolk10}, // Dagfinn Two-Planks
    {0x265320, {-77526, 37670, -11286}, false, kFolk10}, // Eyvor Clay-Foot
    {0x265324, {-77526, 37670, -11286}, false, kFolk10}, // Kjartan Ash-Sleeve
    {0x265327, {-77526, 37670, -11286}, false, kFolk10}, // Unferth Cold-Anvil
    {0x265329, {-77526, 37670, -11286}, false, kFolk10}, // Mazgul gra-Durbak
    {0x26532B, {-76047, 37840, -10910}, false, kFolk10}, // Halvard Frost-Lip
};
constexpr BattleGround::Person kAtGullrestPeople[] = { // the Lantern Hall
    {0x2A61B5, {-64883, 135317, -11188}, false, kFolk10}, // Geirny Stone-Lantern
    {0x2A61BF, {-64883, 135317, -11188}, false, kFolk10}, // Brynda Chain-Hand
    {0x2A61C7, {-64883, 135317, -11188}, false, kFolk10}, // Jorunn Kale-Wife
    {0x2A61CD, {-64883, 135317, -11188}, false, kFolk10}, // Ljotr Keel-Turner
    {0x2A61D2, {-64883, 135317, -11188}, false, kFolk10}, // Livilla Varro
    {0x2A61D7, {-64412, 132947, -11188}, false, kFolk10}, // Hjalvard Long-Needle
    {0x2A61E0, {-64412, 132947, -11188}, false, kFolk10}, // Ljota Salt-Thread
    {0x2A61E8, {-64412, 132947, -11188}, false, kFolk10}, // Myrun Keel-Turner
    {0x2A61EC, {-64412, 132947, -11188}, false, kFolk10}, // Saeunn Soft-Step
    {0x2A61F2, {-64412, 132947, -11188}, false, kFolk10}, // Cirmion
    {0x2A61F6, {-64412, 132947, -11188}, false, kFolk10}, // Leif Bare-Nest
    {0x2A61F9, {-62648, 132644, -11396}, false, kFolk10}, // Marthe Aubrel
    {0x2A6201, {-62648, 132644, -11396}, false, kFolk10}, // Snorri Grey-Smoke
    {0x2A6208, {-62648, 132644, -11396}, false, kFolk10}, // Sigvor Crab-Hand
    {0x2A620D, {-62648, 132644, -11396}, false, kFolk10}, // Jahzir
};
constexpr BattleGround::Person kAtSteedfoldPeople[] = { // The Warm Stable
    {0x2C5900, {-102547, 111055, -5052}, false, kFolk10}, // Thorhild Snow-Reckoner
    {0x2C590A, {-102547, 111055, -5052}, false, kFolk10}, // Ulfrun Red-Shuttle
    {0x2C5912, {-102547, 111055, -5052}, false, kFolk10}, // Brand Keel-Black
    {0x2C5919, {-102356, 111948, -5252}, false, kFolk10}, // Odvar Late-Hearth
    {0x2C5921, {-101195, 112768, -5228}, false, kFolk10}, // Yrsild Long-Wick
    {0x2C5929, {-101195, 112768, -5228}, false, kFolk10}, // Gunnar Carter's-Son
    {0x2C592E, {-101195, 112314, -5228}, false, kFolk10}, // Bagrut gro-Shurkul
    {0x2C5936, {-101195, 112314, -5228}, false, kFolk10}, // Bashnag gra-Shurkul
    {0x2C593D, {-101195, 111858, -5196}, false, kFolk10}, // Asny Empty-Bowl
    {0x2C5945, {-101195, 111858, -5196}, false, kFolk10}, // Thorgils Round-Hand
    {0x2C594C, {-101195, 111404, -5196}, false, kFolk10}, // Herdis Shear-Song
    {0x2C5954, {-101548, 110560, -5220}, false, kFolk10}, // Vestein Goat-Step
};
constexpr BattleGround::Person kAtHearkenPeople[] = { // The Smokehouse
    {0x2E611C, {160190, 83391, -13967}, false, kFolk10}, // Steinvor Still-Water
    {0x2E6126, {160190, 83391, -13967}, false, kFolk10}, // Hrafn Still-Water
    {0x2E612D, {159945, 81585, -13961}, false, kFolk10}, // Maelise Corvane
    {0x2E6135, {159945, 81585, -13961}, false, kFolk10}, // Torleif Salt-Hand
    {0x2E613B, {161251, 84058, -14244}, false, kFolk10}, // Bersa Wide-Ladle
    {0x2E6145, {161251, 84058, -14244}, false, kFolk10}, // Mord Wide-Ladle
    {0x2E614B, {162293, 82696, -13964}, false, kFolk10}, // Thorkel Grey-Line
    {0x2E6153, {162293, 82696, -13964}, false, kFolk10}, // Brynja Grey-Line
    {0x2E6159, {162293, 81366, -13900}, false, kFolk10}, // Vigfus Deep-Saw
    {0x2E6161, {162293, 81366, -13900}, false, kFolk10}, // Stein Deep-Saw
    {0x2E6167, {160707, 79414, -13900}, false, kFolk10}, // Arnor Salt-Hand
    {0x2E616F, {160707, 79414, -13900}, false, kFolk10}, // Eyja Salt-Hand
    {0x2E6175, {158311, 84842, -13940}, false, kFolk10}, // Ingeborg Knot-Hand
    {0x2E617D, {158311, 84842, -13940}, false, kFolk10}, // Dralsi Othrevan
    {0x2E6183, {158895, 80160, -14140}, false, kFolk10}, // Kolfinna Cold-Iron
};
constexpr BattleGround::Person kAtRimewatchPeople[] = { // The Long Sickroom, east half
    {0x305DFD, {161937, 65005, -13940}, false, kFolk10}, // Solvei Half-Ember
    {0x305E07, {161937, 65005, -13940}, false, kFolk10}, // Edmond Larroche
    {0x305E0F, {161937, 65005, -13940}, false, kFolk10}, // Vebjorg Full-Ladle
    {0x305E15, {161937, 65005, -13940}, false, kFolk10}, // Dralsa Omaren
    {0x305E1A, {159977, 65005, -13943}, false, kFolk10}, // Bodvar Long-Step
    {0x305E22, {159977, 65005, -13943}, false, kFolk10}, // Arnbjorg Long-Step
    {0x305E27, {159977, 65005, -13943}, false, kFolk10}, // Egil Ash-Lath
    {0x305E2D, {161778, 63594, -13940}, false, kFolk10}, // Flosi Grey-Strap
    {0x305E35, {158681, 64488, -13940}, false, kFolk10}, // Asdis Full-Ladle
    {0x305E3D, {158681, 64488, -13940}, false, kFolk10}, // Dalla Thin-Ice
    {0x305E44, {160365, 67560, -13940}, false, kFolk10}, // Ivarr Stone-Brow
    {0x305E4A, {160365, 67560, -13940}, false, kFolk10}, // Livius Corvane
};
constexpr BattleGround::Person kAtCinderstairPeople[] = { // The Banked Fire
    {0x325BB0, {-30047, 49109, -10421}, false, kFolk10}, // Fridgerd Coal-Hand
    {0x325BBA, {-29111, 48879, -10421}, false, kFolk10}, // Steinulf Kettle-Song
    {0x325BC2, {-29111, 47829, -10420}, false, kFolk10}, // Geirlaug Nine-Nails
    {0x325BCA, {-29111, 47829, -10420}, false, kFolk10}, // Aslak Eyvarsson
    {0x325BCF, {-31564, 50776, -11043}, false, kFolk10}, // Hallveig Late-Lamp
    {0x325BD7, {-31564, 50776, -11043}, false, kFolk10}, // Atli Broad-Ladle
    {0x325BDD, {-29391, 50524, -11044}, false, kFolk10}, // Celisse Marrane
    {0x325BE5, {-31493, 48766, -10420}, false, kFolk10}, // Brynkell Stone-Ear
    {0x325BED, {-31201, 51749, -11548}, false, kFolk10}, // Dravyn Saloth
    {0x325BF7, {-31201, 51749, -11548}, false, kFolk10}, // Baug Long-Axle
    {0x325BFD, {-32327, 51262, -11043}, false, kFolk10}, // Bjorgolf Ash-Beard
    {0x325C05, {-32327, 51262, -11043}, false, kFolk10}, // Holmfrid Gautesdottir
};
constexpr BattleGround::Person kAtCloudshelfPeople[] = { // The Late Door
    {0x345F00, {-25197, -20629, -6284}, false, kFolk10}, // Hrafnhild Frost-Latch
    {0x345F0A, {-25197, -20629, -6284}, false, kFolk10}, // Dyri Frost-Latch
    {0x345F12, {-25197, -20629, -6284}, false, kFolk10}, // Eldjarn Hallvardsson
    {0x345F19, {-22029, -22099, -6069}, false, kFolk10}, // Inga Wide-Table
    {0x345F22, {-22029, -22099, -6069}, false, kFolk10}, // Ma'zhir
    {0x345F29, {-22700, -21755, -6076}, false, kFolk10}, // Ingveld Still-Ear
    {0x345F31, {-23831, -21882, -6076}, false, kFolk10}, // Finnbogi Bell-Hand
    {0x345F39, {-23831, -21882, -6076}, false, kFolk10}, // Katla Bell-Hand
    {0x345F40, {-24391, -21830, -6063}, false, kFolk10}, // Ljufa Two-Threads
    {0x345F48, {-24391, -21830, -6063}, false, kFolk10}, // Oddfrid Two-Threads
    {0x345F4E, {-25118, -20072, -6292}, false, kFolk10}, // Rannveig Iron-Bell
    {0x345F56, {-25118, -20072, -6292}, false, kFolk10}, // Gils Long-Coil
    {0x345F5D, {-25241, -21197, -6260}, false, kFolk10}, // Odd Falls-Twice
    {0x345F65, {-25241, -21197, -6260}, false, kFolk10}, // Maurelle Ashby
};
constexpr BattleGround::Person kAtLastlampPeople[] = { // The Spoon House
    {0x3653FF, {-14191, -109773, 16892}, false, kFolk10}, // Svanhild Low-Flame
    {0x365409, {-14191, -109773, 16892}, false, kFolk10}, // Octavia Varenius
    {0x365410, {-14234, -111083, 18084}, false, kFolk10}, // Thora Birch-Hand
    {0x365418, {-14234, -111083, 18084}, false, kFolk10}, // Titus Albarin
    {0x36541E, {-14234, -111083, 18084}, false, kFolk10}, // Hallstein Slate-Thumb
    {0x365424, {-14234, -111083, 18084}, false, kFolk10}, // Elodie Aubelle
    {0x365429, {-7281, -114876, 18980}, false, kFolk10}, // Tyra Snow-Rope
    {0x365431, {-7281, -114876, 18980}, false, kFolk10}, // Hamund Far-Caller
    {0x365438, {-7281, -114876, 18980}, false, kFolk10}, // Kolfinn Grey-Sleeve
    {0x36543C, {-14038, -112407, 19956}, false, kFolk10}, // Hedin Two-Bowls
    {0x365443, {-14038, -112407, 19956}, false, kFolk10}, // Dairan of the Long Road
};
constexpr BattleGround::Person kAtSongeavesPeople[] = { // The Drying House
    {0x3857B1, {180921, -77189, 7828}, false, kFolk10}, // Thurid Still-Water
    {0x3857BB, {180921, -77189, 7828}, false, kFolk10}, // Herjolf Wood-Biter
    {0x3857C2, {180921, -77189, 7828}, false, kFolk10}, // Tofa Far-Look
    {0x3857C8, {181901, -77189, 7868}, false, kFolk10}, // Hoskuld Thin-Shaving
    {0x3857D0, {181901, -77189, 7868}, false, kFolk10}, // Unn Counts-Twice
    {0x3857D7, {181901, -77189, 7868}, false, kFolk10}, // Kari Quick-Grain
    {0x3857DC, {182579, -78662, 7884}, false, kFolk10}, // Valdis Broad-Ladle
    {0x3857E4, {182579, -78662, 7884}, false, kFolk10}, // Illugi Half-Song
    {0x3857EA, {181676, -78767, 7860}, false, kFolk10}, // Dralasa Verano
    {0x3857F2, {181676, -78767, 7860}, false, kFolk10}, // Tevyn Verano
    {0x3857F9, {181676, -78767, 7860}, false, kFolk10}, // Mirelu Verano
    {0x3857FC, {180639, -78891, 7860}, false, kFolk10}, // Jokul Two-Beats
    {0x385804, {180639, -78891, 7860}, false, kFolk10}, // Vigga Hoop-Bender
    {0x38580A, {180639, -78891, 7860}, false, kFolk10}, // Shazir
    {0x38580F, {180625, -77981, 7844}, false, kFolk10}, // Ma'jhani
    {0x385818, {180625, -77981, 7844}, false, kFolk10}, // Tsavani
    {0x38581E, {180625, -77981, 7844}, false, kFolk10}, // Dro'rakh
    {0x385823, {179785, -76791, 7772}, false, kFolk10}, // Yngvild Warm-Crust
    {0x38582A, {179785, -76791, 7772}, false, kFolk10}, // Ketilbjorn Slow-Axe
    {0x385830, {179785, -76791, 7772}, false, kFolk10}, // Modolf Lamp-Counter
};
constexpr BattleGround::Person kAtBasketfellPeople[] = { // the Basket Hall
    {0x3A5A43, {-180450, 43921, 4692}, false, kFolk10}, // Cathla Firstbasket
    {0x3A5A4D, {-180450, 43921, 4692}, false, kFolk10}, // Duarn Laid-Down
    {0x3A5A54, {-180450, 43921, 4692}, false, kFolk10}, // Elisane Morrard
    {0x3A5A5A, {-181967, 41607, 3521}, false, kFolk10}, // Maudrin Vaele
    {0x3A5A62, {-181967, 41607, 3521}, false, kFolk10}, // Keir Thornwater
    {0x3A5A68, {-181508, 43782, 4692}, false, kFolk10}, // Aubin Aubrel
    {0x3A5A70, {-181508, 43782, 4692}, false, kFolk10}, // Maelys Aubrel
    {0x3A5A76, {-180858, 42899, 4692}, false, kFolk10}, // Uaine Reedfinger
    {0x3A5A7E, {-180858, 42899, 4692}, false, kFolk10}, // Sibille Carrow
    {0x3A5A84, {-179930, 43016, 4692}, false, kFolk10}, // Florian Halloch
    {0x3A5A8C, {-181543, 43047, 4692}, false, kFolk10}, // Oddleif Kettle-Friend
    {0x3A5A94, {-181543, 43047, 4692}, false, kFolk10}, // Brannoc Highstep
    {0x3A5A9B, {-180450, 43921, 4692}, false, kFolk10}, // Ailis Goat-Caller
    {0x3A5AA1, {-180450, 43921, 4692}, false, kFolk10}, // Gaultier Penhoe
};
constexpr BattleGround::Person kAtQuillrestPeople[] = { // The Rag House
    {0x3C5734, {84957, 88342, -10268}, false, kFolk10}, // Arnleif Grey-Linen
    {0x3C573E, {84957, 88342, -10268}, false, kFolk10}, // Styrkar Grey-Linen
    {0x3C5745, {84957, 88342, -10268}, false, kFolk10}, // Bodild Warm-Stone
    {0x3C574C, {84957, 88342, -10268}, false, kFolk10}, // Ozur Wet-Sleeve
    {0x3C574F, {80245, 91829, -11284}, false, kFolk10}, // Runolf Full-Ladle
    {0x3C5757, {80245, 91829, -11284}, false, kFolk10}, // Fjola Every-Name
    {0x3C575C, {80245, 91829, -11284}, false, kFolk10}, // Abhira
    {0x3C5763, {80576, 86338, -9748}, false, kFolk10}, // Calindre
    {0x3C576B, {80576, 86338, -9748}, false, kFolk10}, // Sigmund Half-Page
    {0x3C5772, {81276, 86156, -9700}, false, kFolk10}, // Gislaug Straight-Spine
    {0x3C577A, {81276, 86156, -9700}, false, kFolk10}, // Daynil Andarel
    {0x3C5780, {82182, 86325, -9796}, false, kFolk10}, // Maurine Daucele
    {0x3C5788, {82182, 86325, -9796}, false, kFolk10}, // Hildigunn Ice-Pole
    {0x3C578E, {81591, 92078, -11044}, false, kFolk10}, // Skeggi Slow-Gate
    {0x3C5796, {81591, 92078, -11044}, false, kFolk10}, // Jarngerd Long-Stride
    {0x3C579C, {79995, 91133, -11060}, false, kFolk10}, // Starkad Two-Cloaks
    {0x3C57A3, {79995, 91133, -11060}, false, kFolk10}, // Jodis Lamp-Eye
};
constexpr BattleGround::Person kAtOakenfellPeople[] = { // The House of Rest
    {0x3E5762, {-63895, -43098, -764}, false, kFolk10}, // Kadlin Deep-Vein
    {0x3E576C, {-63895, -43098, -764}, false, kFolk10}, // Sumarlidi Deep-Vein
    {0x3E5774, {-63895, -43098, -764}, false, kFolk10}, // Brynmar Long-Nail
    {0x3E577C, {-63895, -43098, -764}, false, kFolk10}, // Sabina Varro
    {0x3E5781, {-66386, -40610, -1180}, false, kFolk10}, // Thorbjorn Ash-Hand
    {0x3E5789, {-66386, -40610, -1180}, false, kFolk10}, // Jamil al-Tamir
    {0x3E578E, {-64986, -42416, -772}, false, kFolk10}, // Sylvane Marceau
    {0x3E5796, {-65546, -41450, -1039}, false, kFolk10}, // Thorfinn Ash-Hand
    {0x3E579E, {-61690, -43273, -732}, false, kFolk10}, // Gorzag gro-Burzul
    {0x3E57A8, {-61690, -43273, -732}, false, kFolk10}, // Mulgra gra-Burzul
    {0x3E57AF, {-61394, -45211, -36}, false, kFolk10}, // Thorgeir Count-Twice
    {0x3E57B7, {-61485, -46582, -68}, false, kFolk10}, // Ketilrid Still-Water
};
constexpr BattleGround::Person kAtOchrehangPeople[] = { // The Long Room
    {0x405D49, {-114647, 63170, -7115}, false, kFolk10}, // Corinne Corvane
    {0x405D53, {-114647, 63170, -7115}, false, kFolk10}, // Edric Corvane
    {0x405D5A, {-114647, 63170, -7115}, false, kFolk10}, // Gaspard Aldwyr
    {0x405D60, {-114523, 63832, -7188}, false, kFolk10}, // Bertrise Hallin
    {0x405D68, {-113985, 63789, -6804}, false, kFolk10}, // Oriane Tessier
    {0x405D70, {-113985, 63789, -6804}, false, kFolk10}, // Joscelin Tessier
    {0x405D75, {-114822, 64678, -7412}, false, kFolk10}, // Velyne Sarothril
    {0x405D7D, {-114822, 64678, -7412}, false, kFolk10}, // Dralas Othren
    {0x405D83, {-112782, 62467, -6140}, false, kFolk10}, // Bradoc Fenn
    {0x405D8B, {-114855, 65183, -7580}, false, kFolk10}, // Dro'zharim Eight-Vats
    {0x405D93, {-114855, 65183, -7580}, false, kFolk10}, // Shavanni Red-Thread
    {0x405D98, {-114855, 65183, -7580}, false, kFolk10}, // Ma'jhad Wrong-Vat
    {0x405D9E, {-114855, 65183, -7580}, false, kFolk10}, // Ahjiri Long-Stride
    {0x405DA4, {-114855, 65183, -7580}, false, kFolk10}, // J'zhirr Fair-Wind
    {0x405DA7, {-114855, 65183, -7580}, false, kFolk10}, // Kishra of the Small Bells
};
constexpr BattleGround::Person kAtSnowbellPeople[] = { // The Rope Hall and the Big Pot
    {0x4258F0, {14597, -71136, 6260}, false, kFolk10}, // Nidbjorg Long-Rope
    {0x4258FA, {14597, -71136, 6260}, false, kFolk10}, // Thorvald Long-Rope
    {0x425902, {14597, -71136, 6260}, false, kFolk10}, // Flavius Varro
    {0x425908, {16526, -71765, 6500}, false, kFolk10}, // Thorgar Red-Pole
    {0x425910, {13216, -67017, 5660}, false, kFolk10}, // Svanja Still-Step
    {0x425918, {16526, -71765, 6500}, false, kFolk10}, // Vagn Half-Beard
    {0x42591E, {13216, -67017, 5660}, false, kFolk10}, // Dervyn Greenbough
    {0x425924, {16173, -70558, 6292}, false, kFolk10}, // Oddrun Warm-Hand
    {0x42592C, {16173, -70558, 6292}, false, kFolk10}, // Isaura Marole
    {0x425932, {16526, -71765, 6500}, false, kFolk10}, // Botild Big-Spoon
    {0x425936, {16526, -71765, 6500}, false, kFolk10}, // Ulfgar the Quiet
    {0x425939, {16526, -71765, 6500}, false, kFolk10}, // Alfgeir One-Ear
    {0x42593F, {16526, -71765, 6500}, false, kFolk10}, // Bard Slow-Hammer
    {0x425945, {14597, -71136, 6260}, false, kFolk10}, // Fennica Talvian
    {0x425948, {12257, -68858, 5660}, false, kFolk10}, // Salbjorg Red-Thread
    {0x425950, {12257, -68858, 5660}, false, kFolk10}, // Salgerd Red-Thread
};
constexpr BattleGround::Person kAtOakwoodPeople[] = { // the Sprightful Spriggan Inn
    {0xA543, {-16426, -65987, 800}, false, kFolk16}, // Burgunde
    {0x6FC9D, {-17557, -74688, 3817}, false, kFolk16}, // Fridela
    {0x6FC9F, {-17557, -74688, 3817}, false, kFolk16}, // Malwine
    {0xA547, {-15337, -65566, 784}, false, kFolk16}, // Dragolf
    {0x6FCA2, {-18540, -74250, 4238}, false, kFolk16}, // SkivDaliber
    {0x6FCA4, {-18540, -74250, 4238}, false, kFolk16}, // Horsa
    {0xAADB, {-16480, -64018, 688}, false, kFolk16}, // Roisin
    {0xAADD, {-16480, -64018, 688}, false, kFolk16}, // Birgo
    {0xAADC, {-16480, -64018, 688}, false, kFolk16}, // Ernust
    {0x41DB5, {-19113, -66587, 883}, true, kFolk16}, // GudeoCalvisius
    {0x41DAE, {-19113, -66587, 883}, false, kFolk16}, // ClebusCalvisius
    {0x41DB0, {-19113, -66587, 883}, false, kFolk16}, // JettaCalvisius
    {0xAB05, {-15050, -67054, 1081}, false, kFolk16}, // StellanGreenBlade
    {0xAB0D, {-15050, -67054, 1081}, false, kFolk16}, // CispiaGreenBlade
    {0xB086, {-21608, -67104, 904}, false, kFolk16}, // OakwoodMercenaryDayshift01
    {0xB095, {-21608, -67104, 904}, false, kFolk16}, // OakwoodMercenaryNightshift04
    {0xB087, {-21608, -67104, 904}, false, kFolk16}, // OakwoodMercenaryDayshift02
    {0xB08E, {-21608, -67104, 904}, false, kFolk16}, // OakwoodMercenaryNightshift01
    {0xB088, {-21608, -67104, 904}, false, kFolk16}, // OakwoodMercenaryDayshift03
    {0xB094, {-21608, -67104, 904}, false, kFolk16}, // OakwoodMercenaryNightshift03
    {0xB081, {-21608, -67104, 904}, false, kFolk16}, // Luthard
    {0xB07D, {-21608, -67104, 904}, false, kFolk16}, // Morane
    {0xB089, {-21608, -67104, 904}, false, kFolk16}, // OakwoodMercenaryDayshift04
    {0xB07A, {-21608, -67104, 904}, false, kFolk16}, // CaptainTristinus
    {0xB092, {-21608, -67104, 904}, false, kFolk16}, // OakwoodMercenaryNightshift02
    {0x3CBAA, {-16506, -63025, 685}, false, kFolk16}, // Ninnia
    {0xA553, {-16878, -66555, 934}, false, kFolk16}, // Idir
    {0xA557, {-16878, -66555, 934}, true, kFolk16}, // Tanamart
    {0xAB11, {-19892, -65977, 722}, false, kFolk16}, // AstanovaGiraudin
    {0xAB16, {-19892, -65977, 722}, false, kFolk16}, // Mirad
    {0x4709A, {-20200, -71409, 1933}, false, kFolk16}, // Belistel
    {0x4708E, {-20200, -71409, 1933}, false, kFolk16}, // LethucEreni
    {0x4709F, {-20200, -71409, 1933}, false, kFolk16}, // Emma
    {0x4708B, {-20200, -71409, 1933}, false, kFolk16}, // PetronaEreni
    {0x47092, {-20200, -71409, 1933}, true, kFolk16}, // OthariusEreni
    {0x470A3, {-20200, -71409, 1933}, false, kFolk16}, // Comasco
    {0x47091, {-20200, -71409, 1933}, true, kFolk16}, // GambaraEreni
    {0xA515, {-21170, -67890, 910}, false, kFolk16}, // Alber
    {0xA517, {-21170, -67890, 910}, false, kFolk16}, // Bibi
    {0x6FC9B, {-19393, -74033, 4416}, false, kFolk16}, // VultulfStormWing
    {0x6FC99, {-19393, -74033, 4416}, false, kFolk16}, // Gadarik
};
constexpr BattleGround::Person kAtAuroraPeople[] = { // the Aurora Borealis Inn
    {0x51528E, {-26538, -66501, 792}, false, kFolk17}, // AuroraNafni
    {0x510185, {-26538, -66501, 792}, false, kFolk17}, // AuroraYrina
    {0x510184, {-26538, -66501, 792}, false, kFolk17}, // AuroraMoss
    {0x8F8F9, {-29573, -65112, 976}, false, kFolk17}, // AuroraFrulda
    {0x8F8FA, {-29573, -65112, 976}, true, kFolk17}, // AuroraAlmra
    {0x8F8F7, {-29573, -65112, 976}, false, kFolk17}, // AuroraTyrun
    {0x8F8F8, {-29573, -65112, 976}, false, kFolk17}, // AuroraUrd
    {0x1986, {-27344, -63740, 832}, false, kFolk17}, // AuroraSkarla
    {0x2549AF, {-27953, -66588, 800}, true, kFolk17}, // AuroraDagnir
    {0x2549AD, {-27953, -66588, 800}, true, kFolk17}, // AuroraFredrick
    {0x254982, {-27953, -66588, 800}, false, kFolk17}, // AuroraAnja
    {0x8E8AC, {-27207, -64980, 781}, false, kFolk17}, // AuroraLorm
    {0x254953, {-29310, -67196, 782}, false, kFolk17}, // AuroraUrsula
    {0x7F524, {-28285, -63595, 736}, false, kFolk17}, // AuroraJebb
    {0x389F9F, {-33533, -67387, 928}, false, kFolk17}, // AuroraHilfa
    {0x389F9E, {-33533, -67387, 928}, false, kFolk17}, // AuroraRuun
    {0x38F126, {-31271, -66869, 964}, false, kFolk17}, // AuroraGlod
    {0x38F125, {-31271, -66869, 964}, false, kFolk17}, // AuroraKaldred
    {0x22BFD7, {-31577, -64379, 884}, false, kFolk17}, // AuroraBrandolf
};
constexpr BattleGround::Person kAtReichCorigatePeople[] = { // the Nibenese Nights Inn
    {0x620CC, {102115, -93259, 15975}, false, kFolk18}, // CodreanusTarratius
    {0x620C8, {102115, -93259, 15975}, false, kFolk18}, // EmessaTarratia
    {0x620C6, {102115, -93259, 15975}, false, kFolk18}, // Shasha
    {0x8C767, {105135, -95170, 18073}, false, kFolk18}, // SaxadalBrightVein
    {0x7382A, {102742, -93719, 16509}, false, kFolk18}, // Laurient
    {0x73827, {102742, -93719, 16509}, false, kFolk18}, // Arganith
    {0x84F13, {103683, -93260, 16744}, false, kFolk18}, // Ostrolf
    {0x84F15, {103683, -93260, 16744}, false, kFolk18}, // Visild
    {0x84F19, {103683, -93260, 16744}, true, kFolk18}, // Greutolf
    {0x84F1B, {103683, -93260, 16744}, true, kFolk18}, // Terwinga
    {0x5F81B, {103075, -92316, 16045}, false, kFolk18}, // Hohjem
    {0x3EF9B, {100232, -90474, 13894}, false, kFolk18}, // Fenja
    {0x52DCD, {101602, -92350, 15681}, false, kFolk18}, // Lugdunush
    {0x52DCF, {101602, -92350, 15681}, false, kFolk18}, // Colm
    {0x52DD1, {101602, -92350, 15681}, false, kFolk18}, // Herrad
    {0x46707, {97026, -84538, 15439}, false, kFolk18}, // ReichCorigateScoutDayShift
    {0x46705, {97026, -84538, 15439}, false, kFolk18}, // ReichCorigateScoutNightShift
    {0x4B6A8, {102017, -92325, 15697}, false, kFolk18}, // Urnafar
};
constexpr BattleGround::Person kAtDunparWallPeople[] = { // the Silent Night Inn
    {0x67F27, {32729, 74414, -9165}, false, kFolk19}, // Bonifatius
    {0x67F2A, {32729, 74414, -9165}, false, kFolk19}, // Elke
    {0x67F2E, {32654, 74422, -8808}, false, kFolk19}, // Morcano
    {0x67F2C, {32654, 74422, -8808}, false, kFolk19}, // Otha
    {0x67EFA, {31151, 72274, -9213}, false, kFolk19}, // Rola
    {0x67EFC, {31151, 72274, -9213}, false, kFolk19}, // Barold
    {0x67F02, {32188, 71344, -9010}, false, kFolk19}, // Gunther
    {0x67F04, {32188, 71344, -9010}, false, kFolk19}, // Sekkura
    {0x67F0B, {31426, 73112, -9384}, false, kFolk19}, // Widuna
    {0x67F12, {32376, 71543, -9010}, false, kFolk19}, // Ludovica
    {0x67F16, {31812, 71086, -8607}, false, kFolk19}, // Nivadura
    {0x70BAB, {31164, 69780, -7297}, false, kFolk19}, // Heinir
    {0x6DCE1, {31164, 69780, -7297}, false, kFolk19}, // DunparGuardNightShift03
    {0x6DCE0, {31164, 69780, -7297}, false, kFolk19}, // DunparGuardNightShift02
    {0x6DCC7, {31164, 69780, -7297}, false, kFolk19}, // VidaraPaleHeart
    {0x6DCD9, {31164, 69780, -7297}, false, kFolk19}, // DunparGuardDayShift03
    {0x6DCD7, {31164, 69780, -7297}, false, kFolk19}, // DunparGuardDayShift02
    {0x6DCDA, {31164, 69780, -7297}, false, kFolk19}, // Luthung
    {0x6DCD6, {31164, 69780, -7297}, false, kFolk19}, // DunparGuardDayShift01
    {0x6DCC4, {31164, 69780, -7297}, false, kFolk19}, // FulkoPaleHeart
    {0x6DCDF, {31164, 69780, -7297}, false, kFolk19}, // DunparGuardNightShift01
};
constexpr BattleGround::Person kAtLaintarDalePeople[] = { // the thane's hall
    {0x52120, {153141, 55144, -13891}, false, kFolk20}, // Bucculeia
    {0x8F559, {153141, 55144, -13891}, false, kFolk20}, // StrangeLikeMoths
    {0x521DB, {154751, 56142, -13940}, false, kFolk20}, // Mathard
    {0x521E2, {154751, 56142, -13940}, true, kFolk20}, // Medarda
    {0x521DE, {154751, 56142, -13940}, false, kFolk20}, // Bruna
    {0x573E0, {154260, 54901, -13933}, false, kFolk20}, // PriscaLacania
    {0x4CF12, {154879, 54939, -13969}, false, kFolk20}, // TrophimusOstoria
    {0x52015, {154879, 54939, -13969}, false, kFolk20}, // UrandyneOstoria
    {0x47DB5, {156325, 56265, -13881}, false, kFolk20}, // Rodo
    {0x42C74, {155571, 57002, -13720}, false, kFolk20}, // Cuno
    {0x42C7B, {155571, 57002, -13720}, false, kFolk20}, // Rada
    {0x668F2, {160460, 56516, -13547}, false, kFolk20}, // LaintarDaleGuardNightshift04
    {0x668ED, {160460, 56516, -13547}, false, kFolk20}, // LaintarDaleGuardNightshift03
    {0x668E0, {160460, 56516, -13547}, false, kFolk20}, // LaintarDaleGuardDayshift01
    {0x668EB, {160460, 56516, -13547}, false, kFolk20}, // LaintarDaleGuardDayshift03
    {0x668E7, {160460, 56516, -13547}, false, kFolk20}, // LaintarDaleGuardDayshift02
    {0x668F0, {160460, 56516, -13547}, false, kFolk20}, // LaintarDaleGuardDayshift04
    {0x668E3, {160460, 56516, -13547}, false, kFolk20}, // LaintarDaleGuardNightshift01
    {0x668E9, {160460, 56516, -13547}, false, kFolk20}, // LaintarDaleGuardNightshift02
    {0x47DE9, {162296, 57277, -13963}, false, kFolk20}, // Sunja
    {0x6BD30, {160690, 56044, -13545}, false, kFolk20}, // LaintarDaleThaneGuardDayshift
    {0x6BD3F, {160690, 56044, -13545}, false, kFolk20}, // VemoreynHlaalu
    {0x6BD32, {160690, 56044, -13545}, false, kFolk20}, // LaintarDaleThaneGuardNightshift
    {0x6BD22, {160690, 56044, -13545}, true, kFolk20}, // IsmundWhiteRiver
    {0x6BD26, {160690, 56044, -13545}, true, kFolk20}, // IslindaWhiteRiver
    {0x6BD1F, {160690, 56044, -13545}, false, kFolk20}, // SalindaWhiteRiver
    {0x6BD1A, {160690, 56044, -13545}, false, kFolk20}, // IsmarWhiteRiver
};
constexpr BattleGround::Person kAtWindstadPeople[] = { // the hunter's house
    {0x8EF80, {-26709, 98603, -13421}, false, kFolk21}, // WINDS_noblewoman
    {0x89E7F, {-26709, 98603, -13421}, false, kFolk21}, // WINDS_nobleman
    {0x5C498, {-25599, 99999, -13732}, false, kFolk21}, // WINDS_hunter
    {0x5220C, {-27187, 100284, -13786}, false, kFolk21}, // WINDS_fisher
    {0x5C49C, {-27179, 99243, -13519}, false, kFolk21}, // WINDS_wizard
    {0x61611, {-22156, 102191, -13220}, false, kFolk21}, // WINDS_guardF
    {0x61610, {-22156, 102191, -13220}, false, kFolk21}, // WINDS_guardM
    {0x5C49A, {-27179, 98859, -13499}, false, kFolk21}, // WINDS_alchemist
};
// All other places, from BattleRoad::kVillages on
constexpr BattleGround::Point kAtCampArgoniansFields[] = {
    {12501, 103337, -13230}, {15019, 100757, -12975}, {17195, 99904, -12980}, {11797, 106581, -13623}, {21568, 100309, -13053}, {24085, 101120, -12957}, {25331, 109881, -14037},
    {11918, 109150, -14035}, {10522, 104651, -13256},
};
constexpr BattleGround::Point kAtCampArgoniansYard[] = {
    {17643, 105771, -13423}, {17109, 105643, -13328}, {16512, 105237, -13257},
};
constexpr BattleGround::Point kAtCampArgoniansPosts[] = {
    {18517, 105600, -13477}, {18838, 105382, -13488}, {18496, 105088, -13436}, {20395, 107094, -13491}, {20139, 106837, -13523}, {20080, 106581, -13520}, {19030, 106709, -13576},
    {18404, 106894, -13572}, {18688, 106411, -13553}, {18042, 107253, -13612}, {18083, 106847, -13591}, {18389, 106411, -13532}, {18965, 105920, -13528}, {18069, 106112, -13492},
    {19200, 106325, -13574}, {19755, 106965, -13549}, {19413, 106709, -13573}, {18539, 105920, -13501}, {19520, 110699, -13692}, {14955, 106859, -13589}, {16256, 109739, -13683},
    {21525, 104341, -12964}, {21952, 109205, -13528}, {16011, 104573, -13186},
};
constexpr BattleGround::Point kAtCampArgoniansGoals[] = {
    {18709, 105749, -13506}, {18731, 106069, -13496}, {18688, 106411, -13553}, {19115, 106923, -13571}, {18731, 106709, -13561}, {19755, 106965, -13549}, {18303, 107197, -13589},
    {18731, 106709, -13561},
};
constexpr BattleGround::Box kAtCampArgoniansFieldWays[] = {
    {3, 25, 4, 26}, {3, 24, 4, 26}, {4, 24, 4, 26}, {2, 25, 4, 26}, {4, 24, 5, 26}, {4, 24, 5, 26}, {4, 26, 6, 26}, {2, 25, 4, 26}, {2, 25, 4, 26},
};
constexpr BattleGround::Point kAtCampForswornFields[] = {
    {-126293, -2645, -6371}, {-123781, -2551, -6389}, {-122709, -470, -5761}, {-118677, 4352, -4740}, {-118656, 6933, -5424}, {-127298, 9308, -7905}, {-120453, 2863, -5002},
    {-120192, 8960, -5768}, {-128747, 469, -7925},
};
constexpr BattleGround::Point kAtCampForswornYard[] = {
    {-125483, 2688, -6700}, {-125333, 2219, -6713}, {-125461, 1451, -6779},
};
constexpr BattleGround::Point kAtCampForswornPosts[] = {
    {-124672, 5525, -6607}, {-124757, 5931, -6776}, {-124373, 5397, -6489}, {-126507, 3648, -7081}, {-126421, 3392, -7064}, {-125579, 3956, -6687}, {-125461, 4736, -6764},
    {-125057, 4448, -6613}, {-125718, 4331, -6770}, {-125170, 3807, -6583}, {-125632, 4971, -6804}, {-125333, 4864, -6740}, {-125909, 4501, -6820}, {-125867, 4821, -6788},
    {-124459, 4757, -6396}, {-126464, 4587, -6848}, {-125854, 3670, -6783}, {-124800, 3947, -6467}, {-126336, 4224, -6907}, {-125141, 5163, -6680}, {-124501, 597, -6405},
    {-121578, 3925, -5278}, {-127915, 7168, -7488}, {-126784, 1003, -6639}, {-123072, 7211, -6131}, {-123157, 2795, -5767},
};
constexpr BattleGround::Point kAtCampForswornGoals[] = {
    {-124672, 5525, -6607}, {-124843, 5227, -6601}, {-125120, 4757, -6668}, {-125579, 3956, -6687}, {-125377, 4448, -6717}, {-126187, 3776, -6916}, {-125483, 4885, -6777},
    {-125377, 4448, -6717},
};
constexpr BattleGround::Box kAtCampForswornFieldWays[] = {
    {-31, -1, -31, 1}, {-31, -1, -31, 1}, {-31, -1, -30, 1}, {-31, 0, -29, 1}, {-31, 1, -29, 1}, {-32, 1, -31, 2}, {-31, 0, -30, 1}, {-31, 1, -30, 2}, {-32, 0, -31, 1},
};
constexpr BattleGround::Point kAtCampThalmorFields[] = {
    {-88967, 115361, -4493}, {-86226, 115752, -4691}, {-91095, 113912, -3920}, {-91939, 106350, -5499}, {-84459, 117333, -5528}, {-88149, 103403, -6163}, {-89730, 105554, -5235},
    {-91371, 103851, -5448}, {-94330, 107349, -5444},
};
constexpr BattleGround::Point kAtCampThalmorYard[] = {
    {-86144, 111236, -4694}, {-86427, 111555, -4743}, {-86597, 112160, -4723},
};
constexpr BattleGround::Point kAtCampThalmorPosts[] = {
    {-86912, 109248, -4509}, {-86683, 109066, -4458}, {-86656, 108608, -4518}, {-85602, 109071, -4074}, {-85845, 109522, -4213}, {-85248, 109733, -4178}, {-85407, 110236, -4336},
    {-86258, 110281, -4431}, {-86474, 109647, -4357}, {-86161, 109081, -4206}, {-85845, 110151, -4342}, {-86124, 109841, -4283}, {-86199, 109407, -4248}, {-85708, 108774, -4052},
    {-85139, 110014, -4263}, {-85470, 113267, -4924}, {-87606, 106252, -5310}, {-87777, 112507, -4352}, {-89195, 108523, -4648}, {-86365, 112063, -4753}, {-88231, 111143, -4219},
};
constexpr BattleGround::Point kAtCampThalmorGoals[] = {
    {-85931, 110677, -4531}, {-85845, 110151, -4342}, {-85845, 109849, -4265}, {-86052, 109339, -4196}, {-85378, 109554, -4131}, {-86360, 109120, -4295}, {-85413, 109147, -4034},
    {-85378, 109554, -4131},
};
constexpr BattleGround::Box kAtCampThalmorFieldWays[] = {
    {-22, 26, -21, 28}, {-22, 26, -21, 28}, {-23, 26, -21, 27}, {-23, 25, -21, 26}, {-22, 26, -21, 28}, {-22, 25, -21, 26}, {-22, 25, -21, 26}, {-23, 25, -21, 26}, {-24, 26, -21, 26},
};
constexpr BattleGround::Point kAtCampDarkelvesFields[] = {
    {158841, 47082, -12670}, {159492, 42404, -12508}, {161292, 40619, -11603}, {164139, 52629, -13216}, {160128, 49621, -13393}, {158736, 44589, -13000}, {163669, 50347, -12627},
    {163987, 38904, -10660}, {160811, 45845, -12787},
};
constexpr BattleGround::Point kAtCampDarkelvesYard[] = {
    {164565, 46891, -12275}, {164011, 46763, -12331}, {163115, 46229, -12368},
};
constexpr BattleGround::Point kAtCampDarkelvesPosts[] = {
    {164800, 44843, -12194}, {164501, 44693, -12246}, {164590, 44402, -12227}, {164565, 46891, -12275}, {164803, 46564, -12240}, {165806, 45287, -12119}, {165547, 45909, -12117},
    {165400, 45594, -12145}, {166068, 45965, -12120}, {165778, 46227, -12142}, {166197, 45230, -12093}, {166364, 46324, -12181}, {166028, 45414, -12109}, {165773, 45558, -12121},
    {166754, 45391, -12103}, {165376, 44885, -12136}, {164792, 45991, -12221}, {165292, 46408, -12164}, {164885, 45291, -12189}, {165151, 46092, -12176}, {167232, 49294, -13018},
    {166016, 41984, -10907}, {162112, 45781, -12605}, {164735, 49323, -12586}, {163985, 42401, -11626}, {162731, 47851, -12444},
};
constexpr BattleGround::Point kAtCampDarkelvesGoals[] = {
    {164949, 44821, -12183}, {165377, 45082, -12154}, {165554, 45409, -12132}, {165448, 46022, -12142}, {165793, 45788, -12119}, {165266, 46417, -12167}, {166393, 46000, -12146},
    {165793, 45788, -12119},
};
constexpr BattleGround::Box kAtCampDarkelvesFieldWays[] = {
    {38, 11, 40, 11}, {38, 10, 40, 11}, {39, 9, 40, 11}, {39, 11, 40, 12}, {39, 11, 40, 12}, {38, 10, 40, 11}, {39, 11, 40, 12}, {40, 9, 40, 11}, {39, 11, 40, 11},
};
constexpr BattleGround::Point kAtCampRedguardsFields[] = {
    {-80256, -42997, 2066}, {-77250, -41164, 2067}, {-73813, -56107, 1928}, {-71330, -43489, 1158}, {-75044, -43173, 1304}, {-69392, -44804, 210}, {-69419, -48469, 705},
    {-79381, -45184, 2166}, {-73107, -53637, 1697},
};
constexpr BattleGround::Point kAtCampRedguardsYard[] = {
    {-75751, -47276, 2172}, {-76184, -47020, 2205}, {-76847, -46558, 2379},
};
constexpr BattleGround::Point kAtCampRedguardsPosts[] = {
    {-74176, -48875, 2301}, {-73877, -48768, 2286}, {-75321, -47859, 2300}, {-75618, -47875, 2335}, {-75115, -49365, 2721}, {-75814, -49258, 2710}, {-75299, -48602, 2562},
    {-74923, -48981, 2616}, {-75709, -48719, 2644}, {-75449, -49341, 2681}, {-75910, -49406, 2709}, {-75930, -49651, 2681}, {-75737, -48948, 2679}, {-75534, -49039, 2667},
    {-74453, -49451, 2501}, {-74594, -48453, 2374}, {-75000, -48160, 2392}, {-76298, -49354, 2809}, {-75819, -48210, 2506}, {-74901, -48597, 2511}, {-74277, -52750, 1761},
    {-78159, -46356, 2357}, {-72981, -46016, 1118}, {-71927, -50636, 1444}, {-75552, -45452, 1730}, {-71637, -48299, 1080},
};
constexpr BattleGround::Point kAtCampRedguardsGoals[] = {
    {-74176, -48875, 2301}, {-74603, -48896, 2563}, {-74923, -48981, 2616}, {-75299, -48602, 2562}, {-75278, -49039, 2649}, {-75408, -48123, 2420}, {-75832, -49574, 2675},
    {-75278, -49039, 2649},
};
constexpr BattleGround::Box kAtCampRedguardsFieldWays[] = {
    {-20, -12, -19, -11}, {-20, -12, -19, -11}, {-19, -14, -18, -12}, {-19, -12, -18, -11}, {-19, -12, -19, -11}, {-19, -12, -17, -11}, {-19, -13, -17, -12}, {-20, -12, -19, -12}, {-19, -14, -18, -12},
};
constexpr BattleGround::Point kAtCampOrcsFields[] = {
    {142981, -105002, 10781}, {135360, -98820, 10586}, {128725, -106108, 11222}, {129655, -102144, 10979}, {131621, -100506, 11010}, {133056, -98624, 10911}, {140479, -100451, 10709},
    {142144, -102187, 10707}, {127705, -103757, 11222},
};
constexpr BattleGround::Point kAtCampOrcsYard[] = {
    {137426, -105318, 10781}, {137902, -105490, 10779}, {138751, -105638, 10773},
};
constexpr BattleGround::Point kAtCampOrcsPosts[] = {
    {134408, -105392, 10958}, {134467, -105671, 10973}, {134101, -105920, 10989}, {137436, -105141, 10777}, {137008, -105331, 10821}, {137392, -105451, 10785}, {135639, -105528, 10930},
    {136234, -106104, 10936}, {135351, -105860, 10968}, {136272, -105659, 10932}, {135377, -106226, 10979}, {135902, -106105, 10958}, {135663, -105895, 10982}, {135143, -106052, 10979},
    {136324, -104888, 10909}, {135380, -104851, 10935}, {135024, -105372, 10939}, {136887, -105832, 10861}, {135857, -104881, 10926}, {136126, -105269, 10904}, {136843, -109580, 10671},
    {133901, -108927, 10908}, {139392, -107458, 10194}, {134547, -102224, 10893}, {137813, -102656, 10699}, {132547, -103959, 10955},
};
constexpr BattleGround::Point kAtCampOrcsGoals[] = {
    {134467, -105671, 10973}, {134901, -105717, 10972}, {135351, -105860, 10968}, {136272, -105659, 10932}, {135663, -105895, 10982}, {136677, -105516, 10877}, {135902, -106105, 10958},
    {135663, -105895, 10982},
};
constexpr BattleGround::Box kAtCampOrcsFieldWays[] = {
    {33, -26, 34, -26}, {32, -26, 33, -25}, {31, -26, 33, -26}, {31, -26, 33, -25}, {32, -26, 33, -25}, {32, -26, 33, -25}, {33, -26, 34, -25}, {33, -26, 34, -25}, {31, -26, 33, -26},
};
constexpr BattleGround::Point kAtCampVampiresFields[] = {
    {-150861, 121490, -14020}, {-141243, 117248, -13902}, {-148294, 117773, -14028}, {-146432, 116096, -13696}, {-142808, 115187, -13598}, {-138944, 117333, -13974}, {-137301, 119168, -13931},
    {-135949, 121197, -13875},
};
constexpr BattleGround::Point kAtCampVampiresYard[] = {
    {-145765, 122944, -13942}, {-146126, 122944, -13961}, {-146788, 122653, -13973},
};
constexpr BattleGround::Point kAtCampVampiresPosts[] = {
    {-145809, 123014, -13945}, {-145266, 123179, -13901}, {-145562, 122862, -13909}, {-143616, 122283, -13732}, {-143147, 122283, -13795}, {-143232, 121984, -13755}, {-143886, 123173, -13742},
    {-144083, 123965, -13795}, {-144341, 123179, -13779}, {-144689, 123641, -13873}, {-143648, 124043, -13788}, {-143434, 123915, -13814}, {-143816, 123848, -13791}, {-144213, 123051, -13731},
    {-144341, 123477, -13797}, {-144811, 124459, -13762}, {-143232, 123477, -13875}, {-145110, 124094, -13911}, {-143616, 122752, -13782}, {-144902, 123257, -13873}, {-145195, 119893, -13701},
    {-147184, 121268, -13859}, {-142995, 119882, -13728}, {-141842, 121206, -14063}, {-147500, 122731, -14017}, {-145466, 121253, -13723},
};
constexpr BattleGround::Point kAtCampVampiresGoals[] = {
    {-145266, 123179, -13901}, {-144902, 123257, -13873}, {-144341, 123477, -13797}, {-143886, 123173, -13742}, {-144152, 123592, -13771}, {-143616, 122752, -13782}, {-143648, 124043, -13788},
    {-144152, 123592, -13771},
};
constexpr BattleGround::Box kAtCampVampiresFieldWays[] = {
    {-37, 29, -36, 30}, {-36, 28, -35, 30}, {-37, 28, -36, 30}, {-36, 28, -36, 30}, {-36, 28, -35, 30}, {-36, 28, -34, 30}, {-36, 28, -34, 30}, {-36, 28, -34, 30},
};
constexpr BattleGround::Point kAtCampDawnguardFields[] = {
    {184875, -123627, 11833}, {194000, -115222, 11301}, {183759, -121426, 12189}, {195803, -122413, 12432}, {186517, -125247, 12060}, {182111, -123156, 12181}, {192257, -113674, 11881},
    {197355, -120427, 13432}, {183845, -119099, 12954},
};
constexpr BattleGround::Point kAtCampDawnguardYard[] = {
    {188907, -121280, 11400}, {188465, -121387, 11426}, {187888, -121569, 11402},
};
constexpr BattleGround::Point kAtCampDawnguardPosts[] = {
    {192320, -121045, 11337}, {192000, -121216, 11328}, {192171, -121429, 11351}, {188907, -121323, 11397}, {189347, -121148, 11419}, {189124, -121000, 11532}, {190272, -121109, 11305},
    {191083, -121323, 11277}, {190573, -120852, 11270}, {190284, -121441, 11295}, {191332, -120992, 11281}, {191012, -121078, 11268}, {191488, -121472, 11315}, {191360, -121323, 11298},
    {190013, -120408, 11469}, {190613, -120340, 11375}, {189691, -121483, 11310}, {191723, -120789, 11285}, {189837, -121078, 11412}, {189957, -121717, 11284}, {189373, -124801, 11423},
    {192726, -118176, 11333}, {188751, -118276, 12951}, {194334, -122428, 11812}, {187385, -123081, 11572}, {186837, -121259, 11480},
};
constexpr BattleGround::Point kAtCampDawnguardGoals[] = {
    {191979, -121259, 11329}, {191531, -121237, 11304}, {191125, -121259, 11281}, {190251, -121237, 11304}, {190635, -121173, 11285}, {189711, -121345, 11323}, {191202, -120822, 11268},
    {190635, -121173, 11285},
};
constexpr BattleGround::Box kAtCampDawnguardFieldWays[] = {
    {45, -31, 46, -30}, {46, -30, 47, -29}, {44, -30, 46, -30}, {46, -30, 47, -30}, {45, -31, 46, -30}, {44, -31, 46, -30}, {46, -30, 47, -28}, {46, -30, 48, -30}, {44, -30, 46, -30},
};
constexpr BattleGround::Point kAtCampVigilFields[] = {
    {24491, 68311, -9416}, {25045, 82389, -10136}, {21316, 68904, -9583}, {18358, 70205, -9878}, {26197, 69931, -9437}, {28437, 70528, -9085}, {28149, 79873, -9698},
    {29703, 78036, -9333}, {30400, 74432, -9439},
};
constexpr BattleGround::Point kAtCampVigilYard[] = {
    {23508, 73626, -9862}, {23529, 73206, -9947}, {23232, 72576, -10072},
};
constexpr BattleGround::Point kAtCampVigilPosts[] = {
    {23508, 73626, -9862}, {23433, 74161, -9796}, {23358, 73888, -9820}, {24703, 76177, -9657}, {24279, 76279, -9686}, {24409, 76520, -9710}, {23715, 75398, -9687},
    {23509, 75803, -9712}, {23093, 75071, -9621}, {22782, 75347, -9664}, {23440, 74981, -9643}, {23091, 75697, -9688}, {22984, 75318, -9626}, {22718, 75107, -9656},
    {23135, 74817, -9641}, {23272, 75129, -9647}, {23637, 76459, -9792}, {24021, 74731, -9736}, {24256, 75712, -9641}, {23552, 74581, -9757}, {20605, 78219, -10020},
    {19883, 73557, -9796}, {26859, 73941, -9659}, {23796, 79216, -9824}, {19422, 76029, -10095}, {21931, 71872, -10119},
};
constexpr BattleGround::Point kAtCampVigilGoals[] = {
    {23433, 74161, -9796}, {23552, 74581, -9757}, {23382, 74888, -9652}, {23688, 75692, -9708}, {23217, 75433, -9664}, {24085, 75904, -9696}, {22767, 75399, -9674},
    {23217, 75433, -9664},
};
constexpr BattleGround::Box kAtCampVigilFieldWays[] = {
    {5, 16, 5, 18}, {5, 18, 6, 20}, {5, 16, 5, 18}, {4, 17, 5, 18}, {5, 17, 6, 18}, {5, 17, 6, 18}, {5, 18, 6, 19}, {5, 18, 7, 19}, {5, 18, 7, 18},
};
constexpr const char* kFolk22 = "Labyrinthian - City of Bromjunaar.esp";
constexpr BattleGround::Point kAtNewBromjunaarFields[] = {
    {-11968, 34763, -5498}, {-9719, 34605, -4932}, {-9230, 32416, -4863}, {-7450, 33750, -4229}, {-14137, 36373, -6045}, {-7712, 35953, -3865}, {-15829, 51413, -9818},
    {-18752, 51392, -10316}, {-20757, 52331, -11037},
};
constexpr BattleGround::Point kAtNewBromjunaarYard[] = {
    {-14547, 37693, -6480}, {-14252, 37484, -6361}, {-13851, 37472, -6280},
};
constexpr BattleGround::Point kAtNewBromjunaarPosts[] = {
    {-14784, 38379, -6634}, {-15421, 38567, -6623}, {-14796, 38082, -6569}, {-20587, 47723, -8750}, {-20588, 48346, -8753}, {-19920, 48081, -8818}, {-14682, 38850, -6662},
    {-15183, 39222, -6721}, {-15186, 38780, -6665}, {-17903, 43703, -8216}, {-17630, 43297, -8067}, {-17458, 44045, -8193}, {-17265, 43360, -8210}, {-14789, 42672, -7078},
    {-14974, 42913, -7098}, {-15052, 42636, -7095}, {-16060, 39691, -6883}, {-16436, 39215, -6906}, {-14487, 42731, -7051},
};
constexpr BattleGround::Point kAtNewBromjunaarGoals[] = {
    {-15012, 38902, -6665}, {-16461, 40113, -7257}, {-17707, 41967, -8093}, {-17154, 43238, -8208}, {-17516, 43691, -8202}, {-14996, 44750, -7690}, {-15141, 43557, -7102},
    {-14462, 42667, -7051},
};
constexpr BattleGround::Box kAtNewBromjunaarFieldWays[] = {
    {-4, 8, -3, 9}, {-4, 8, -3, 9}, {-4, 7, -3, 9}, {-4, 8, -2, 9}, {-4, 8, -4, 9}, {-4, 8, -2, 9}, {-6, 11, -4, 12}, {-6, 11, -4, 12}, {-6, 11, -4, 12},
};
constexpr BattleGround::Person kAtNewBromjunaarPeople[] = {
    {0x285C, {-23522, 40904, -6417}, false, kFolk22}, // Ikron Tharn
    {0x2BE9, {-23522, 40904, -6417}, false, kFolk22}, // Bryntur
    {0x2BF8, {-23522, 40904, -6417}, false, kFolk22}, // Stagar
    {0x2BC4, {-23522, 40904, -6417}, false, kFolk22}, // Finja
    {0x2B7A, {-23522, 40904, -6417}, false, kFolk22}, // Krogash
    {0x2B82, {-23522, 40904, -6417}, false, kFolk22}, // Ysgrid
    {0x2C13, {-23522, 40904, -6417}, false, kFolk22}, // Reesh-Li
    {0x403F, {-15457, 41548, -7075}, false, kFolk22}, // Callia
    {0x3F72, {-15457, 41548, -7075}, false, kFolk22}, // Lucian Latour
    {0xF60, {-12372, 45236, -6852}, false, kFolk22}, // Lucio
    {0x1CA8, {-23522, 40904, -6417}, false, kFolk22}, // Thyra
    {0x2DC9, {-23522, 40904, -6417}, false, kFolk22}, // Gandriil
    {0x1921, {-20569, 44043, -8155}, false, kFolk22}, // Derelyn Demnevanni
    {0x1863, {-20569, 44043, -8155}, false, kFolk22}, // Vedran Sadryon
    {0xA65, {-15689, 47575, -7929}, false, kFolk22}, // Bryllief
    {0x9D2, {-15689, 47575, -7929}, false, kFolk22}, // Dilvasa
    {0x9E5, {-15689, 47575, -7929}, false, kFolk22}, // Malory
    {0x1E50, {-17521, 48290, -8545}, false, kFolk22}, // Murguz Gro-Burguk
    {0x1E7B, {-17521, 48290, -8545}, false, kFolk22}, // Uzudan Gro-Urag
    {0x1E3A, {-17521, 48290, -8545}, false, kFolk22}, // Oorza Gra-Atub
    {0x2F80, {-16799, 43052, -7563}, false, kFolk22}, // K'zah
    {0x434B, {-23522, 40904, -6417}, false, kFolk22}, // Trygve
    {0x1293, {-14848, 44316, -7676}, false, kFolk22}, // Rokki Skeever-Brain
    {0x92D, {-23522, 40904, -6417}, false, kFolk22}, // Wuleen-Shei
    {0x3A16, {-23522, 40904, -6417}, false, kFolk22}, // Gidra
    {0x3AD7, {-23522, 40904, -6417}, false, kFolk22}, // Haldesan
    {0x3A8C, {-23522, 40904, -6417}, false, kFolk22}, // Midrii
    {0x39F3, {-23522, 40904, -6417}, false, kFolk22}, // Corax
    {0x3ACD, {-23522, 40904, -6417}, false, kFolk22}, // Darragh
    {0x3A47, {-23522, 40904, -6417}, false, kFolk22}, // Akarn
    {0x1F8B, {-19813, 44488, -8235}, false, kFolk22}, // Fillin
    {0x1F95, {-19813, 44488, -8235}, false, kFolk22}, // Faenthor
    {0x3247, {-20006, 42275, -8137}, false, kFolk22}, // Chalsei
    {0x3175, {-20006, 42275, -8137}, false, kFolk22}, // Wuseeva
    {0x4250, {-19466, 41344, -7617}, false, kFolk22}, // Idela
    {0x4256, {-19466, 41344, -7617}, false, kFolk22}, // Raena
    {0x43BF, {-16140, 45178, -8042}, false, kFolk22}, // Brynna
    {0x4592, {-14136, 46256, -7397}, false, kFolk22}, // Fjora
    {0x446F, {-16889, 45732, -7957}, false, kFolk22}, // Lionus
    {0x493A, {-23518, 45359, -6793}, false, kFolk22}, // Aldryn
    {0x43E0, {-14398, 46335, -7398}, true, kFolk22}, // Larula
    {0x4A89, {-18661, 41811, -8196}, false, kFolk22}, // Hasha
    {0x3281F, {-14922, 47530, -8024}, false, kFolk22}, // Reveler
    {0x45A2, {-14136, 46256, -7397}, true, kFolk22}, // Ghain
    {0x2D717, {-14841, 47888, -8026}, false, kFolk22}, // Reveler
    {0x4667, {-15747, 47322, -7948}, false, kFolk22}, // Travelling Pilgrim
    {0x32821, {-14532, 47520, -8023}, false, kFolk22}, // Reveler
    {0x2D715, {-14298, 47789, -8021}, false, kFolk22}, // Reveler
    {0x4776, {-18859, 45335, -7872}, false, kFolk22}, // Helsmar Swift-Winds
    {0x48D4, {-24405, 46544, -7413}, false, kFolk22}, // Laniel
    {0x4939, {-20881, 47179, -8763}, false, kFolk22}, // Serhev
    {0x4A4C, {-18398, 41331, -7152}, false, kFolk22}, // Cyrus of Lainlyn
    {0x4AB8, {-16363, 41365, -7642}, false, kFolk22}, // Liogenes the Blind
    {0x4A40, {-18289, 41816, -8160}, false, kFolk22}, // Ja'ada
    {0x4A81, {-18850, 43777, -8178}, false, kFolk22}, // Urist
    {0x4BF3, {-17956, 40417, -7129}, false, kFolk22}, // Travelling Pilgrim
    {0x4BF4, {-17728, 40186, -7131}, false, kFolk22}, // Ma'asha
};
constexpr const char* kFolk23 = "ThanedomValdnhold.esp";
constexpr BattleGround::Point kAtNewValdnholdFields[] = {
    {115243, 87211, -6967}, {116491, 89062, -7816}, {117653, 86912, -7898}, {104576, 84715, -5497}, {105215, 90368, -6595}, {104704, 88149, -5885}, {104533, 82389, -5649},
    {106773, 92224, -5907}, {103957, 92288, -6974},
};
constexpr BattleGround::Point kAtNewValdnholdYard[] = {
    {111957, 86912, -5468}, {112192, 87189, -5544}, {112621, 87167, -5654},
};
constexpr BattleGround::Point kAtNewValdnholdPosts[] = {
    {111359, 87146, -5417}, {110786, 86861, -5414}, {110627, 87049, -5436}, {108474, 87846, -5563}, {109255, 87557, -5539}, {108675, 87713, -5570}, {110378, 87148, -5455},
    {110352, 86801, -5451}, {111089, 86984, -5418}, {110798, 87590, -5108}, {109953, 87380, -5485}, {109806, 87159, -5512}, {109901, 86834, -5493}, {109526, 87469, -5514},
    {110387, 86261, -5096}, {109653, 86260, -5100}, {109237, 86236, -5101}, {109989, 86297, -5101},
};
constexpr BattleGround::Point kAtNewValdnholdGoals[] = {
    {110823, 86987, -5420}, {110469, 86987, -5446}, {110123, 87133, -5485}, {109701, 87282, -5510}, {109570, 87259, -5514}, {110843, 87893, -5012}, {110755, 86152, -5101},
    {110052, 86183, -5100},
};
constexpr BattleGround::Box kAtNewValdnholdFieldWays[] = {
    {27, 21, 28, 21}, {27, 21, 28, 21}, {27, 21, 28, 21}, {25, 20, 26, 21}, {25, 21, 26, 22}, {25, 21, 26, 21}, {25, 20, 26, 21}, {25, 21, 26, 22}, {25, 21, 26, 22},
};
constexpr BattleGround::Person kAtNewValdnholdPeople[] = {
    {0x9E502, {109311, 87661, -5531}, false, kFolk23}, // Borgrid
    {0x9E504, {109311, 87661, -5531}, false, kFolk23}, // Nagria
    {0x9E500, {109311, 87661, -5531}, false, kFolk23}, // Vongird
    {0x9E52D, {110309, 87971, -5090}, false, kFolk23}, // Sk?r "The Old"
    {0x9E561, {109241, 87404, -5532}, false, kFolk23}, // Falegia
    {0x9E55F, {109241, 87404, -5532}, false, kFolk23}, // Nargi
    {0x9E56C, {110724, 86706, -5402}, false, kFolk23}, // Heskea
    {0x9E56A, {110724, 86706, -5402}, false, kFolk23}, // Malek
    {0x9E575, {110078, 86076, -5100}, false, kFolk23}, // Thane Aroman Borganson
    {0x9E53A, {110078, 86076, -5100}, false, kFolk23}, // Magva
    {0x9E536, {110078, 86076, -5100}, false, kFolk23}, // Housecarl Uthred Borganson
    {0x9E538, {110078, 86076, -5100}, false, kFolk23}, // Housecarl Uthred Borganson
    {0x9E533, {110078, 86076, -5100}, false, kFolk23}, // Hellisa Borganson
    {0x9E53E, {109882, 87471, -5484}, false, kFolk23}, // Ravgar "The Strong"
    {0x9E545, {109882, 87471, -5484}, false, kFolk23}, // Japi
    {0x9E548, {109882, 87471, -5484}, true, kFolk23}, // Fareni
    {0x9E558, {110285, 87453, -5413}, false, kFolk23}, // Gwena
    {0x9E55A, {110285, 87453, -5413}, true, kFolk23}, // Garindottir
    {0x9E552, {110285, 87453, -5413}, false, kFolk23}, // Garin
};
constexpr const char* kFolk24 = "Stonecrest.esp";
constexpr BattleGround::Point kAtNewStonecrestFields[] = {
    {-6833, -57238, 690}, {5263, -50075, 1245}, {2453, -48000, 1876}, {-9451, -55019, 1347}, {3001, -59266, 1425}, {4693, -47701, 1515}, {4474, -57250, 984},
    {-5099, -58603, 528}, {7055, -48430, 1273},
};
constexpr BattleGround::Point kAtNewStonecrestYard[] = {
    {2298, -51677, 1427}, {2727, -52069, 1487}, {2815, -52545, 1604},
};
constexpr BattleGround::Point kAtNewStonecrestPosts[] = {
    {1704, -52196, 1476}, {2298, -51677, 1427}, {2054, -51401, 1437}, {1117, -54981, 1218}, {1267, -54467, 1321}, {576, -54739, 1390}, {-4683, -53377, 1473},
    {-4482, -54088, 1454}, {-4299, -53890, 1445}, {1372, -52538, 1485}, {1960, -52055, 1472}, {1704, -52771, 1491}, {2055, -52422, 1466}, {-1500, -53831, 1482},
    {-939, -54021, 1483}, {-720, -53634, 1479}, {-1532, -54092, 1487}, {-136, -53498, 1482}, {453, -53496, 1481}, {-290, -53696, 1479}, {-235, -53931, 1479},
    {-2014, -52080, 1688}, {-2256, -51977, 1522}, {-1126, -53682, 1480}, {-467, -53504, 1477},
};
constexpr BattleGround::Point kAtNewStonecrestGoals[] = {
    {1720, -52372, 1478}, {307, -53203, 1485}, {-741, -53526, 1479}, {-1072, -53467, 1476}, {-1126, -53682, 1480}, {-893, -53536, 1486}, {-290, -53696, 1479},
    {151, -53770, 1475},
};
constexpr BattleGround::Box kAtNewStonecrestFieldWays[] = {
    {-2, -14, -2, -14}, {0, -13, 1, -13}, {0, -13, 0, -12}, {-3, -14, -2, -14}, {0, -15, 0, -14}, {0, -13, 1, -12}, {0, -15, 1, -14}, {-2, -15, -2, -14}, {0, -13, 1, -12},
};
constexpr BattleGround::Person kAtNewStonecrestPeople[] = {
    {0x9707, {-3171, -54840, 1490}, true, kFolk24}, // Thalestr
    {0xC554, {-3171, -54840, 1490}, false, kFolk24}, // Eigma
    {0x8017B, {1886, -51019, 1464}, false, kFolk24}, // Anise
    {0xD1E9, {-2266, -54591, 1567}, false, kFolk24}, // Miles Acilius
    {0x67D1, {-2266, -54591, 1567}, false, kFolk24}, // Caniaia Acilius
    {0x80E0, {-2266, -54591, 1567}, false, kFolk24}, // Pallia Acilius
    {0x80DD, {-2266, -54591, 1567}, false, kFolk24}, // Synnius Acilius
    {0xE447, {-939, -54179, 1488}, false, kFolk24}, // Valinna
    {0x8208, {-939, -54179, 1488}, false, kFolk24}, // Glatho
    {0x6566, {-939, -54179, 1488}, false, kFolk24}, // Hjotra
    {0x80FF, {-939, -54179, 1488}, false, kFolk24}, // Ulfgard the Seal
    {0x67DF, {2446, -50007, 1437}, false, kFolk24}, // Bjadmu
    {0x80F2, {2446, -50007, 1437}, false, kFolk24}, // Aumsi
    {0x80E8, {1190, -53365, 1473}, false, kFolk24}, // Mitann
    {0x8E01A, {1190, -53365, 1473}, false, kFolk24}, // Jeane
    {0x70B9, {-2064, -51758, 1768}, false, kFolk24}, // Ernand
    {0x80D9, {-845, -53491, 1486}, false, kFolk24}, // Lady Greira
    {0x80D8, {-845, -53491, 1486}, true, kFolk24}, // Imsine
    {0x80DA, {-845, -53491, 1486}, true, kFolk24}, // Ergnin
    {0x80DB, {-845, -53491, 1486}, false, kFolk24}, // Lord Bormir
    {0x80DC, {-845, -53491, 1486}, false, kFolk24}, // Asciene
    {0x5CAA, {-7622, -53838, 1220}, false, kFolk24}, // Savile Saryoni
    {0x5CA9, {-7622, -53838, 1220}, false, kFolk24}, // Lugdul Dumulg
    {0x5CAD, {-7622, -53838, 1220}, false, kFolk24}, // Vadenb Saryoni
    {0x80E4, {1204, -52119, 1504}, false, kFolk24}, // Sorink
    {0x80EE, {1204, -52119, 1504}, false, kFolk24}, // Dro'Ba
    {0x80F0, {1204, -52119, 1504}, false, kFolk24}, // Fistirne
    {0x80E6, {1204, -52119, 1504}, false, kFolk24}, // Monsey
    {0x79BF, {-2738, -53110, 1497}, false, kFolk24}, // Vienele
    {0x80F6, {-2738, -53110, 1497}, false, kFolk24}, // Seguri Crito
    {0x80F9, {-2738, -53110, 1497}, false, kFolk24}, // Cinda Crito
    {0x80D7, {-2738, -53110, 1497}, false, kFolk24}, // Maergl
    {0xC535, {-2738, -53110, 1497}, false, kFolk24}, // Okurasha
};
constexpr const char* kFolk25 = "aaaGraniteHill.esp";
constexpr BattleGround::Point kAtNewGranitehillFields[] = {
    {-49222, -37215, -2989}, {-48768, -27883, -4636}, {-62170, -30960, -2747}, {-46165, -35230, -3725}, {-46576, -31760, -4168}, {-50281, -25557, -5115}, {-53099, -25984, -4943},
    {-61227, -32960, -2608}, {-48179, -30151, -4207},
};
constexpr BattleGround::Point kAtNewGranitehillYard[] = {
    {-50721, -33625, -3853}, {-50311, -33906, -3864}, {-49916, -34177, -3867},
};
constexpr BattleGround::Point kAtNewGranitehillPosts[] = {
    {-51618, -33587, -3734}, {-51152, -33198, -3769}, {-51468, -33302, -3747}, {-52276, -29619, -4216}, {-52053, -29868, -4156}, {-52673, -29700, -4140}, {-57086, -30896, -3554},
    {-57112, -31363, -3608}, {-57859, -31205, -3470}, {-51062, -33515, -3793}, {-51818, -33420, -3745}, {-51372, -33694, -3732}, {-51535, -32930, -3753}, {-54769, -33615, -3624},
    {-54669, -33066, -3644}, {-54246, -33703, -3627}, {-54753, -33305, -3633}, {-56424, -31404, -3620}, {-56298, -31691, -3638}, {-57112, -31632, -3618}, {-56738, -32050, -3600},
    {-51774, -33008, -3750}, {-52270, -33338, -3728}, {-56692, -31765, -3647}, {-56305, -32095, -3600}, {-57150, -32121, -3626},
};
constexpr BattleGround::Point kAtNewGranitehillGoals[] = {
    {-51394, -33355, -3741}, {-52968, -32335, -3782}, {-54160, -32309, -3701}, {-54669, -33066, -3644}, {-54447, -33391, -3627}, {-54602, -32080, -3708}, {-55912, -31691, -3665},
    {-56694, -31662, -3642},
};
constexpr BattleGround::Box kAtNewGranitehillFieldWays[] = {
    {-13, -10, -13, -9}, {-13, -8, -12, -7}, {-16, -8, -15, -8}, {-13, -9, -12, -9}, {-13, -9, -12, -8}, {-13, -8, -13, -7}, {-13, -8, -13, -7}, {-15, -9, -15, -8}, {-13, -8, -12, -8},
};
constexpr BattleGround::Person kAtNewGranitehillPeople[] = {
    {0x5D16, {-54649, -30325, -3597}, false, kFolk25}, // Privious
    {0x21612, {-55471, -32392, -3644}, false, kFolk25}, // Sigrid
    {0x2B82E, {-55471, -32392, -3644}, false, kFolk25}, // Roar
    {0x44DD7, {-56689, -32110, -3600}, false, kFolk25}, // John
    {0x3FCCE, {-56689, -32110, -3600}, false, kFolk25}, // Jennifer
    {0x68B0, {-53477, -32831, -3553}, false, kFolk25}, // Helana
    {0x19DBED, {-53477, -32831, -3553}, false, kFolk25}, // Bjorn The Stoic
    {0x7E5B, {-53477, -32831, -3553}, false, kFolk25}, // Laila
    {0x1939BA, {-53477, -32831, -3553}, false, kFolk25}, // Lova
    {0x3ABAC, {-55465, -30559, -3437}, false, kFolk25}, // Tolvier
    {0x5F3A63, {-55465, -30559, -3437}, true, kFolk25}, // Valdr
    {0x3ABAD, {-55465, -30559, -3437}, false, kFolk25}, // Aisha
    {0x5F3A5C, {-55465, -30559, -3437}, true, kFolk25}, // Rhoda
    {0x3ABAB, {-53522, -30095, -3733}, false, kFolk25}, // Tulia
    {0x8472, {-53522, -30095, -3733}, false, kFolk25}, // Alex
};
constexpr BattleGround kVillageGrounds[] = {
    {"Riverwood", 0x3C, {23508, -44429, -109}, 9000.f, 0, kAtRiverwoodFields, {}, kAtRiverwoodYard, kAtRiverwoodPosts, kAtRiverwoodGoals, {23328, -46927, -18}, {0x133C6, {-250, -360, 0}}, kAtRiverwoodPeople, "Gerdur's house", {}, {}, {}, kAtRiverwoodFieldWays, 12, kGrounds[0].Side, {23260, -44476, -8}, "the Sleeping Giant Inn"},
    {"Rorikstead", 0x3C, {-84050, 7533, -4243}, 9000.f, 0, kAtRoriksteadFields, {}, kAtRoriksteadYard, kAtRoriksteadPosts, kAtRoriksteadGoals, {-85905, 9385, -3967}, {0x13870, {1827, -522, 1}}, kAtRoriksteadPeople, "Rorik's manor", {}, {}, {}, kAtRoriksteadFieldWays, 7, kGrounds[0].Side, {-83222, 8453, -4016}, "the Frostfruit Inn"},
    {"Kynesgrove", 0x3C, {134374, 11748, -12395}, 9000.f, 0, kAtKynesgroveFields, {}, kAtKynesgroveYard, kAtKynesgrovePosts, kAtKynesgroveGoals, {135827, 10841, -11878}, {0x13907, {-1061, -112, 0}}, kAtKynesgrovePeople, "the Braidwood Inn", {}, {}, {}, kAtKynesgroveFieldWays, 14, kGrounds[1].Side, {135987, 10060, -11832}, "the Braidwood Inn"},
    {"Darkwater Crossing", 0x3C, {121158, -34202, -9810}, 9000.f, 0, kAtDarkwaterCrossingFields, {}, kAtDarkwaterCrossingYard, kAtDarkwaterCrossingPosts, kAtDarkwaterCrossingGoals, {121395, -33955, -9793}, {0x13A8A, {1345, -603, 22}}, kAtDarkwaterCrossingPeople, "Verner's house", {}, {}, {}, kAtDarkwaterCrossingFieldWays, 5, kGrounds[1].Side, {123407, -35331, -9869}, "the Goldenrock Mine"},
    {"Dragon Bridge", 0x3C, {-101799, 82175, -12323}, 9000.f, 0, kAtDragonBridgeFields, {}, kAtDragonBridgeYard, kAtDragonBridgePosts, kAtDragonBridgeGoals, {-102811, 83314, -12023}, {0x13A7C, {2240, -461, 1}}, kAtDragonBridgePeople, "the Penitus Oculatus outpost", {}, {}, {}, kAtDragonBridgeFieldWays, 8, kGrounds[2].Side, {-100896, 83853, -11926}, "the Four Shields Tavern"},
    {"Karthwasten", 0x3C, {-133436, 38630, -6077}, 9000.f, 0, kAtKarthwastenFields, {}, kAtKarthwastenYard, kAtKarthwastenPosts, kAtKarthwastenGoals, {-134368, 38709, -5909}, {0x139D1, {-1792, -1097, 0}}, kAtKarthwastenPeople, "the miners' barracks", {}, {}, {}, kAtKarthwastenFieldWays, 11, kGrounds[3].Side, {-133911, 37520, -5963}, "the Karthwasten Hall"},
    {"Ivarstead", 0x3C, {77618, -66267, 10893}, 9000.f, 0, kAtIvarsteadFields, {}, kAtIvarsteadYard, kAtIvarsteadPosts, kAtIvarsteadGoals, {76637, -65062, 10855}, {0x13A5C, {-2352, -326, -204}}, kAtIvarsteadPeople, "the Vilemyr Inn", {}, {}, {}, kAtIvarsteadFieldWays, 14, kGrounds[4].Side, {77945, -64819, 11004}, "the Vilemyr Inn"},
    {"Shor's Stone", 0x3C, {163539, -60387, 7083}, 9000.f, 0, kAtShorsStoneFields, {}, kAtShorsStoneYard, kAtShorsStonePosts, kAtShorsStoneGoals, {162393, -61218, 7456}, {0x13856, {-1539, -747, -60}}, kAtShorsStonePeople, "Filnjar's house", {}, {}, {}, kAtShorsStoneFieldWays, 8, kGrounds[4].Side, {162507, -61788, 7454}, "Filnjar's House"},
    {"Stonehills", 0x3C, {-7526, 63994, -11382}, 9000.f, 0, kAtStonehillsFields, {}, kAtStonehillsYard, kAtStonehillsPosts, kAtStonehillsGoals, {-6225, 63582, -11152}, {0x2E760, {-673, 844, 45}}, kAtStonehillsPeople, "Sorli's house", {}, {}, {}, kAtStonehillsFieldWays, 9, kGrounds[6].Side, {-4836, 64711, -11345}, "the Rockwallow Mine"},
    {"the Farm on the Open Grass", 0x3C, {14684, 10924, -4450}, 12000.f, 0, kAtTheFarmOnTheOpenGrassFields, {}, kAtTheFarmOnTheOpenGrassYard, kAtTheFarmOnTheOpenGrassPosts, kAtTheFarmOnTheOpenGrassGoals, {14684, 10560, -4448}, {}, {}, "the Dragonborn's house", {}, {}, {}, kAtTheFarmOnTheOpenGrassFieldWays, 30, 12},
    {"Anga's Mill", 0x3C, {109975, 32422, -11460}, 9000.f, 0, kAtAngasMillFields, {}, kAtAngasMillYard, kAtAngasMillPosts, kAtAngasMillGoals, {111916, 32535, -11903}, {0x16209, {795, 400, 0}}, kAtAngasMillPeople, "the farmhouse", {}, {}, {}, kAtAngasMillFieldWays, 4, kGrounds[7].Side, {109350, 32855, -11477}, "Anga's Mill Common House"},
    {"Battle-Born Farm", 0x3C, {35112, -5407, -4408}, 9000.f, 0, kAtBattleBornFarmFields, {}, kAtBattleBornFarmYard, kAtBattleBornFarmPosts, kAtBattleBornFarmGoals, {34191, -5054, -4316}, {0x16207, {-136, -305, 66}}, kAtBattleBornFarmPeople, "the farmhouse", {}, {}, {}, kAtBattleBornFarmFieldWays, 1, kGrounds[0].Side, {33946, -4970, -4280}, "the Battle-Born Farm"},
    {"Brandy-Mug Farm", 0x3C, {137455, 25066, -12914}, 9000.f, 0, kAtBrandyMugFarmFields, {}, kAtBrandyMugFarmYard, kAtBrandyMugFarmPosts, kAtBrandyMugFarmGoals, {139806, 25941, -12875}, {0x16205, {830, -338, 272}}, kAtBrandyMugFarmPeople, "the farmhouse", {}, {}, {}, kAtBrandyMugFarmFieldWays, 1, kGrounds[1].Side, {139859, 25484, -12836}, "the Brandy-Mug Farm"},
    {"Chillfurrow Farm", 0x3C, {30084, -11744, -4243}, 9000.f, 0, kAtChillfurrowFarmFields, {}, kAtChillfurrowFarmYard, kAtChillfurrowFarmPosts, kAtChillfurrowFarmGoals, {31326, -10070, -4107}, {0x16204, {-180, -276, 49}}, kAtChillfurrowFarmPeople, "the farmhouse", {}, {}, {}, kAtChillfurrowFarmFieldWays, 1, kGrounds[0].Side, {31234, -9784, -4044}, "the Chillfurrow Farm"},
    {"Dushnikh Yal", 0x3C, {-144061, -22461, -1142}, 9000.f, 0, kAtDushnikhYalFields, {}, kAtDushnikhYalYard, kAtDushnikhYalPosts, kAtDushnikhYalGoals, {-145385, -23105, -1048}, {0x198E2, {-1, -291, 0}}, kAtDushnikhYalPeople, "the chief's longhouse", {}, {}, {}, kAtDushnikhYalFieldWays, 12, kGrounds[3].Side, {-145590, -23145, -1027}, "Burguk's Longhouse"},
    {"Gloombound Mine", 0x3C, {158934, 5606, -4191}, 9000.f, 0, kAtGloomboundMineFields, {}, kAtGloomboundMineYard, kAtGloomboundMinePosts, kAtGloomboundMineGoals, {159914, 4919, -3738}, {0x16200, {509, -1041, 585}}, kAtGloomboundMinePeople, "the mine", {}, {}, {}, kAtGloomboundMineFieldWays, 4, kGrounds[1].Side, {160094, 4843, -3761}, "the Gloombound Mine"},
    {"Goldenglow Estate", 0x3C, {154574, -96493, 10886}, 9000.f, 0, kAtGoldenglowEstateFields, {}, kAtGoldenglowEstateYard, kAtGoldenglowEstatePosts, kAtGoldenglowEstateGoals, {155410, -95113, 11004}, {0x161FF, {-552, -1819, 580}}, kAtGoldenglowEstatePeople, "the manor", {}, {}, {}, kAtGoldenglowEstateFieldWays, 1, kGrounds[4].Side, {155757, -94939, 11049}, "the Goldenglow Estate"},
    {"Half-Moon Mill", 0x3C, {-44378, -58328, 903}, 9000.f, 0, kAtHalfMoonMillFields, {}, kAtHalfMoonMillYard, kAtHalfMoonMillPosts, kAtHalfMoonMillGoals, {-43975, -57691, 924}, {0x161EF, {-1477, -367, 0}}, kAtHalfMoonMillPeople, "the mill", {}, {}, {}, kAtHalfMoonMillFieldWays, 2, kGrounds[5].Side, {-44216, -57458, 963}, "the Half-Moon Mill"},
    {"Heartwood Mill", 0x3C, {131876, -95804, 10806}, 9000.f, 0, kAtHeartwoodMillFields, {}, kAtHeartwoodMillYard, kAtHeartwoodMillPosts, kAtHeartwoodMillGoals, {132989, -96244, 10712}, {0x161FE, {1072, 8, 84}}, kAtHeartwoodMillPeople, "the mill", {}, {}, {}, kAtHeartwoodMillFieldWays, 2, kGrounds[4].Side, {132729, -96307, 10728}, "the Heartwood Mill"},
    {"Hlaalu Farm", 0x3C, {145956, 33632, -13654}, 9000.f, 0, kAtHlaaluFarmFields, {}, kAtHlaaluFarmYard, kAtHlaaluFarmPosts, kAtHlaaluFarmGoals, {146631, 34101, -13689}, {0x161FC, {1055, -340, 0}}, kAtHlaaluFarmPeople, "the farmhouse", {}, {}, {}, kAtHlaaluFarmFieldWays, 1, kGrounds[1].Side, {146854, 33870, -13677}, "the Hlaalu Farm"},
    {"Hollyfrost Farm", 0x3C, {149010, 35904, -13348}, 9000.f, 0, kAtHollyfrostFarmFields, {}, kAtHollyfrostFarmYard, kAtHollyfrostFarmPosts, kAtHollyfrostFarmGoals, {149686, 35875, -13231}, {0x161FB, {854, -206, 0}}, kAtHollyfrostFarmPeople, "the farmhouse", {}, {}, {}, kAtHollyfrostFarmFieldWays, 3, kGrounds[1].Side, {149975, 35833, -13222}, "the Hollyfrost Farm"},
    {"Katla's Farm", 0x3C, {-74308, 96449, -11500}, 9000.f, 0, kAtKatlasFarmFields, {}, kAtKatlasFarmYard, kAtKatlasFarmPosts, kAtKatlasFarmGoals, {-75549, 96760, -11456}, {0x161F7, {590, -1073, 0}}, kAtKatlasFarmPeople, "the farmhouse", {}, {}, {}, kAtKatlasFarmFieldWays, 4, kGrounds[2].Side, {-75454, 96382, -11411}, "Katla's Farm"},
    {"Left Hand Mine", 0x3C, {-165458, 972, -4448}, 9000.f, 0, kAtLeftHandMineFields, {}, kAtLeftHandMineYard, kAtLeftHandMinePosts, kAtLeftHandMineGoals, {-165952, -306, -4401}, {0x198DE, {265, -437, 1944}}, kAtLeftHandMinePeople, "the farmhouse", {}, {}, {}, kAtLeftHandMineFieldWays, 8, kGrounds[3].Side, {-164870, 397, -4466}, "Daighre's House"},
    {"Loreius Farm", 0x3C, {33559, 25429, -7014}, 9000.f, 0, kAtLoreiusFarmFields, {}, kAtLoreiusFarmYard, kAtLoreiusFarmPosts, kAtLoreiusFarmGoals, {32046, 25621, -6654}, {0x161F4, {831, -304, 272}}, kAtLoreiusFarmPeople, "the farmhouse", {}, {}, {}, kAtLoreiusFarmFieldWays, 2, kGrounds[7].Side, {31728, 25345, -6592}, "the Loreius Farm"},
    {"Merryfair Farm", 0x3C, {166791, -88402, 11036}, 9000.f, 0, kAtMerryfairFarmFields, {}, kAtMerryfairFarmYard, kAtMerryfairFarmPosts, kAtMerryfairFarmGoals, {166341, -87962, 11080}, {0x161F3, {-320, -273, 68}}, kAtMerryfairFarmPeople, "the farmhouse", {}, {}, {}, kAtMerryfairFarmFieldWays, 2, kGrounds[4].Side, {166275, -87540, 11120}, "the Merryfair Farm"},
    {"Mixwater Mill", 0x3C, {107767, -7486, -12950}, 9000.f, 0, kAtMixwaterMillFields, {}, kAtMixwaterMillYard, kAtMixwaterMillPosts, kAtMixwaterMillGoals, {108823, -7532, -13022}, {0x161F1, {897, -340, 272}}, kAtMixwaterMillPeople, "the mill", {}, {}, {}, kAtMixwaterMillFieldWays, 1, kGrounds[1].Side, {108806, -7618, -13022}, "Gilfre's House"},
    {"Mor Khazgur", 0x3C, {-150965, 82532, -6562}, 9000.f, 0, kAtMorKhazgurFields, {}, kAtMorKhazgurYard, kAtMorKhazgurPosts, kAtMorKhazgurGoals, {-151711, 81799, -6537}, {0x5B5DD, {260, -570, 11}}, kAtMorKhazgurPeople, "the chief's longhouse", {}, {}, {}, kAtMorKhazgurFieldWays, 8, kGrounds[3].Side, {-151776, 81830, -6529}, "Larak's Longhouse"},
    {"Narzulbur", 0x3C, {156467, 11274, -4775}, 9000.f, 0, kAtNarzulburFields, {}, kAtNarzulburYard, kAtNarzulburPosts, kAtNarzulburGoals, {157668, 10160, -4474}, {0x15238, {256, -576, -16}}, kAtNarzulburPeople, "the chief's longhouse", {}, {}, {}, kAtNarzulburFieldWays, 10, kGrounds[1].Side, {157847, 10258, -4442}, "Mauhulakh's Longhouse"},
    {"Nightgate Inn", 0x3C, {73077, 48394, -6071}, 9000.f, 0, kAtNightgateInnFields, {}, kAtNightgateInnYard, kAtNightgateInnPosts, kAtNightgateInnGoals, {73557, 47382, -5895}, {0x13A5D, {1826, -535, 1}}, kAtNightgateInnPeople, "the inn", {}, {}, {}, kAtNightgateInnFieldWays, 1, kGrounds[7].Side, {73508, 47458, -5895}, "the Nightgate Inn"},
    {"Old Hroldan", 0x3C, {-113905, -7410, -5225}, 9000.f, 0, kAtOldHroldanFields, {}, kAtOldHroldanYard, kAtOldHroldanPosts, kAtOldHroldanGoals, {-113269, -8010, -5143}, {0x138BE, {933, 1284, -4}}, kAtOldHroldanPeople, "the inn", {}, {}, {}, kAtOldHroldanFieldWays, 6, kGrounds[3].Side, {-113952, -6832, -5184}, "the Old Hroldan Inn"},
    {"Pelagia Farm", 0x3C, {19572, -16632, -4494}, 9000.f, 0, kAtPelagiaFarmFields, {}, kAtPelagiaFarmYard, kAtPelagiaFarmPosts, kAtPelagiaFarmGoals, {18411, -17728, -4496}, {0x161EE, {-135, -308, 68}}, kAtPelagiaFarmPeople, "the farmhouse", {}, {}, {}, kAtPelagiaFarmFieldWays, 1, kGrounds[0].Side, {18241, -17837, -4511}, "the Pelagia Farm"},
    {"Salvius Farm", 0x3C, {-163964, 5223, -4536}, 9000.f, 0, kAtSalviusFarmFields, {}, kAtSalviusFarmYard, kAtSalviusFarmPosts, kAtSalviusFarmGoals, {-163619, 6583, -4518}, {0x161ED, {-130, -282, 63}}, kAtSalviusFarmPeople, "the farmhouse", {}, {}, {}, kAtSalviusFarmFieldWays, 2, kGrounds[3].Side, {-163984, 6654, -4485}, "the Salvius Farmhouse"},
    {"Sarethi Farm", 0x3C, {113252, -70810, 11478}, 9000.f, 0, kAtSarethiFarmFields, {}, kAtSarethiFarmYard, kAtSarethiFarmPosts, kAtSarethiFarmGoals, {112866, -71382, 11599}, {0x161EC, {1056, -253, 49}}, kAtSarethiFarmPeople, "the farmhouse", {}, {}, {}, kAtSarethiFarmFieldWays, 2, kGrounds[4].Side, {112883, -71475, 11599}, "the Sarethi Farm"},
    {"Snow-Shod Farm", 0x3C, {165080, -107552, 11063}, 9000.f, 0, kAtSnowShodFarmFields, {}, kAtSnowShodFarmYard, kAtSnowShodFarmPosts, kAtSnowShodFarmGoals, {165959, -108331, 11225}, {0x161EA, {-64, -279, 68}}, kAtSnowShodFarmPeople, "the farmhouse", {}, {}, {}, kAtSnowShodFarmFieldWays, 2, kGrounds[4].Side, {165665, -108646, 11243}, "the Snow-Shod Farm"},
    {"Solitude Sawmill", 0x3C, {-77230, 91584, -13688}, 9000.f, 0, kAtSolitudeSawmillFields, {}, kAtSolitudeSawmillYard, kAtSolitudeSawmillPosts, kAtSolitudeSawmillGoals, {-78223, 91429, -13750}, {0x161E9, {576, -1667, 4}}, kAtSolitudeSawmillPeople, "the sawmill", {}, {}, {}, kAtSolitudeSawmillFieldWays, 2, kGrounds[2].Side, {-78534, 91594, -13631}, "the Solitude Sawmill"},
    {"Soljund's Sinkhole", 0x3C, {-115868, 6372, -5234}, 9000.f, 0, kAtSoljundsSinkholeFields, {}, kAtSoljundsSinkholeYard, kAtSoljundsSinkholePosts, kAtSoljundsSinkholeGoals, {-116313, 6978, -5319}, {0x198DD, {-2322, -689, -160}}, kAtSoljundsSinkholePeople, "the miners' house", {}, {}, {}, kAtSoljundsSinkholeFieldWays, 2, kGrounds[3].Side, {-115880, 6926, -5219}, "Miner's House"},
    {"Whistling Mine", 0x3C, {126922, 75418, -7691}, 9000.f, 0, kAtWhistlingMineFields, {}, kAtWhistlingMineYard, kAtWhistlingMinePosts, kAtWhistlingMineGoals, {126368, 76693, -7798}, {}, {}, "the mine", {}, {}, {}, kAtWhistlingMineFieldWays, 1, kGrounds[8].Side},
    {"Amol", 0x3C, {127086, 76354, -7766}, 9000.f, 0, kAtAmolFields, {}, kAtAmolYard, kAtAmolPosts, kAtAmolGoals, {126157, 78495, -7704}, {0x1DB47, {-3824, -5792, 452}, kFolk3}, kAtAmolPeople, "the thane's hall", {}, {}, {}, kAtAmolFieldWays, 18, kGrounds[8].Side, {125793, 78451, -7707}, "the Audience Hall"},
    {"Blackmoor", 0x3C, {-24608, 976, -6678}, 9000.f, 0, kAtBlackmoorFields, {}, kAtBlackmoorYard, kAtBlackmoorPosts, kAtBlackmoorGoals, {-26633, 232, -6276}, {0x109278, {1078, 51, 13956}, kFolk4}, kAtBlackmoorPeople, "the thane's hall", {}, {}, {}, kAtBlackmoorFieldWays, 24, kGrounds[0].Side, {-27209, 2744, -6765}, "Chapel of Julianos"},
    {"Dunstad Grove", 0x3C, {-58656, 51507, -11953}, 9000.f, 0, kAtDunstadGroveFields, {}, kAtDunstadGroveYard, kAtDunstadGrovePosts, kAtDunstadGroveGoals, {-60638, 49845, -11881}, {0x4361, {48, -1744, 384}, kFolk5}, kAtDunstadGrovePeople, "the thane's hall", {}, {}, {}, kAtDunstadGroveFieldWays, 14, kGrounds[6].Side, {-60615, 49725, -11873}, "Thane's Residence"},
    {"Nimalten", 0x3C, {83878, -43557, 7233}, 9000.f, 0, kAtNimaltenFields, {}, kAtNimaltenYard, kAtNimaltenPosts, kAtNimaltenGoals, {83013, -42061, 7196}, {0x14FE4, {-1994, 1669, 128}, kFolk6}, kAtNimaltenPeople, "the thane's hall", {}, {}, {}, kAtNimaltenFieldWays, 16, kGrounds[4].Side, {82886, -41952, 7197}, "the Thane Hall"},
    {"North Keep", 0x3C, {-52327, -53576, 1414}, 9000.f, 0, kAtNorthKeepFields, {}, kAtNorthKeepYard, kAtNorthKeepPosts, kAtNorthKeepGoals, {-53023, -53664, 1667}, {0x81A6, {3534, -494, 3232}, kFolk7}, kAtNorthKeepPeople, "the thane's hall", {}, {}, {}, kAtNorthKeepFieldWays, 24, kGrounds[5].Side, {-52954, -53876, 1664}, "the Thane Hall"},
    {"Granite Hall", 0x3C, {-96148, -18345, -4860}, 9000.f, 0, kAtGraniteHallFields, {}, kAtGraniteHallYard, kAtGraniteHallPosts, kAtGraniteHallGoals, {-96518, -16426, -4153}, {0x89D0, {1537, -2237, -256}, kFolk8}, kAtGraniteHallPeople, "the thane's hall", {}, {}, {}, kAtGraniteHallFieldWays, 20, kGrounds[0].Side, {-96468, -16339, -4135}, "The Granite Hall"},
    {"Pargran", 0x3C, {111120, -4850, -13089}, 9000.f, 0, kAtPargranFields, {}, kAtPargranYard, kAtPargranPosts, kAtPargranGoals, {112935, -5396, -12820}, {0x7495, {3170, 100, 256}, kFolk2}, kAtPargranPeople, "the thane's hall", {}, {}, {}, kAtPargranFieldWays, 20, kGrounds[1].Side, {112917, -5601, -13138}, "the Audience Tower"},
    {"Vernim Wood", 0x3C, {160733, -26311, -6400}, 9000.f, 0, kAtVernimWoodFields, {}, kAtVernimWoodYard, kAtVernimWoodPosts, kAtVernimWoodGoals, {157773, -26103, -6180}, {0x2753B, {-322, 3488, 1072}, kFolk9}, kAtVernimWoodPeople, "the thane's hall", {}, {}, {}, kAtVernimWoodFieldWays, 24, kGrounds[1].Side, {157958, -26391, -6458}, "Temple of the Divines"},
    {"Hayfell", 0x3C, {-12033, 4080, -6935}, 9000.f, 0, kAtHayfellFields, {}, kAtHayfellYard, kAtHayfellPosts, kAtHayfellGoals, {-13830, 4280, -7019}, {0x1251, {1293, 564, 2}, kFolk10}, kAtHayfellPeople, "the leader's house", {}, {}, {}, kAtHayfellFieldWays, 22, kGrounds[0].Side, {-14500, 4411, -7064}, "Headman's House"},
    {"Windbowl", 0x3C, {-55404, -11317, -6299}, 9000.f, 0, kAtWindbowlFields, {}, kAtWindbowlYard, kAtWindbowlPosts, kAtWindbowlGoals, {-55108, -10045, -6347}, {0x9B5A, {224, -214, 4}, kFolk10}, kAtWindbowlPeople, "the leader's house", {}, {}, {}, kAtWindbowlFieldWays, 14, kGrounds[0].Side, {-56412, -10727, -6312}, "The Grown House"},
    {"Lampstair", 0x3C, {-58136, 13468, -6298}, 16400.f, 0, kAtLampstairFields, {}, kAtLampstairYard, kAtLampstairPosts, kAtLampstairGoals, {-60089, 11382, -5583}, {0x26938, {93, 1462, -61}, kFolk10}, kAtLampstairPeople, "the leader's house", {}, {}, {}, kAtLampstairFieldWays, 87, kGrounds[0].Side, {-56339, 10834, -6440}, "The Open Round"},
    {"Reedholm", 0x3C, {-19730, -10980, -6402}, 9000.f, 0, kAtReedholmFields, {}, kAtReedholmYard, kAtReedholmPosts, kAtReedholmGoals, {-19951, -11680, -6306}, {0x45BB6, {93, 1462, -61}, kFolk10}, kAtReedholmPeople, "the leader's house", {}, {}, {}, kAtReedholmFieldWays, 16, kGrounds[0].Side, {-20683, -11551, -6240}, "The Dry House"},
    {"Harkfall", 0x3C, {-98290, 9909, -1228}, 9000.f, 0, kAtHarkfallFields, {}, kAtHarkfallYard, kAtHarkfallPosts, kAtHarkfallGoals, {-97147, 9512, -1143}, {0x680F4, {93, 1462, -61}, kFolk10}, kAtHarkfallPeople, "the leader's house", {}, {}, {}, kAtHarkfallFieldWays, 20, kGrounds[3].Side, {-96395, 9865, -1200}, "The Strong House"},
    {"Keelhome", 0x3C, {-8961, 113119, -13369}, 9000.f, 0, kAtKeelhomeFields, {}, kAtKeelhomeYard, kAtKeelhomePosts, kAtKeelhomeGoals, {-6392, 111992, -13313}, {0x864D2, {-1104, -3139, 1226}, kFolk10}, kAtKeelhomePeople, "the leader's house", {}, {}, {}, kAtKeelhomeFieldWays, 20, kGrounds[7].Side, {-4019, 108764, -13005}, "The Low Tower"},
    {"Steamholt", 0x3C, {120238, -16855, -10121}, 9000.f, 0, kAtSteamholtFields, {}, kAtSteamholtYard, kAtSteamholtPosts, kAtSteamholtGoals, {121638, -14498, -10113}, {0xC52B2, {-924, 2, -381}, kFolk10}, kAtSteamholtPeople, "the leader's house", {}, {}, {}, kAtSteamholtFieldWays, 20, kGrounds[1].Side, {123187, -12814, -10392}, "The Spare Bowl"},
    {"Askwell", 0x3C, {139867, 65676, -9031}, 9000.f, 0, kAtAskwellFields, {}, kAtAskwellYard, kAtAskwellPosts, kAtAskwellGoals, {143180, 64190, -9498}, {0xE5010, {-231, -95, 67}, kFolk10}, kAtAskwellPeople, "the leader's house", {}, {}, {}, kAtAskwellFieldWays, 20, kGrounds[8].Side, {135252, 67210, -8632}, "The Second Bowl"},
    {"Emberward", 0x3C, {44195, 27560, -7659}, 9000.f, 0, kAtEmberwardFields, {}, kAtEmberwardYard, kAtEmberwardPosts, kAtEmberwardGoals, {46528, 28062, -7368}, {0x1066B2, {-1703, -728, 3}, kFolk10}, kAtEmberwardPeople, "the leader's house", {}, {}, {}, kAtEmberwardFieldWays, 28, kGrounds[7].Side, {49137, 25679, -6522}, "The Hearing House"},
    {"Emberstep", 0x3C, {206544, -111320, 7348}, 9000.f, 0, kAtEmberstepFields, {}, kAtEmberstepYard, kAtEmberstepPosts, kAtEmberstepGoals, {203969, -111512, 7225}, {0x1250D0, {-46, -354, -190}, kFolk10}, kAtEmberstepPeople, "the leader's house", {}, {}, {}, kAtEmberstepFieldWays, 14, kGrounds[4].Side, {204853, -111473, 7175}, "The Full Bowl"},
    {"Rainkeep", 0x3C, {-124970, -28312, 1139}, 9000.f, 0, kAtRainkeepFields, {}, kAtRainkeepYard, kAtRainkeepPosts, kAtRainkeepGoals, {-125225, -29436, 1152}, {0x145012, {-6043, -1360, -14}, kFolk10}, kAtRainkeepPeople, "the leader's house", {}, {}, {}, kAtRainkeepFieldWays, 13, kGrounds[3].Side, {-124738, -27950, 1096}, "The Long Hall"},
    {"Reedhaven", 0x3C, {-52162, 78712, -13918}, 9000.f, 0, kAtReedhavenFields, {}, kAtReedhavenYard, kAtReedhavenPosts, kAtReedhavenGoals, {-53270, 78250, -13842}, {0x1659A4, {-96, 537, -6}, kFolk10}, kAtReedhavenPeople, "the leader's house", {}, {}, {}, kAtReedhavenFieldWays, 20, kGrounds[6].Side, {-58303, 84208, -13904}, "The Weavers' Long Hall"},
    {"Newhearth", 0x3C, {1574, -83048, 5113}, 9000.f, 0, kAtNewhearthFields, {}, kAtNewhearthYard, kAtNewhearthPosts, kAtNewhearthGoals, {1403, -82869, 5082}, {0x18517E, {-231, -95, 67}, kFolk10}, kAtNewhearthPeople, "the leader's house", {}, {}, {}, kAtNewhearthFieldWays, 12, kGrounds[5].Side, {1133, -81550, 5168}, "The Bread House"},
    {"Saltrime", 0x3C, {-80415, 130409, -13419}, 9000.f, 0, kAtSaltrimeFields, {}, kAtSaltrimeYard, kAtSaltrimePosts, kAtSaltrimeGoals, {-77512, 128722, -13270}, {0x1A5FDC, {-42, 33, 2}, kFolk10}, kAtSaltrimePeople, "the leader's house", {}, {}, {}, kAtSaltrimeFieldWays, 20, kGrounds[2].Side, {-75502, 129034, -13120}, "The Upturned Keel"},
    {"Ropehold", 0x3C, {-157149, 105552, -13051}, 9000.f, 0, kAtRopeholdFields, {}, kAtRopeholdYard, kAtRopeholdPosts, kAtRopeholdGoals, {-158572, 105552, -12875}, {0x1C5CE5, {-2250, 1111, 145}, kFolk10}, kAtRopeholdPeople, "the leader's house", {}, {}, {}, kAtRopeholdFieldWays, 20, kGrounds[2].Side, {-160785, 103428, -12584}, "The Long Keel"},
    {"Birchwater", 0x3C, {156183, -74663, 9900}, 16000.f, 0, kAtBirchwaterFields, {}, kAtBirchwaterYard, kAtBirchwaterPosts, kAtBirchwaterGoals, {149918, -78058, 12453}, {0x1E59A6, {-192, -27, -188}, kFolk10}, kAtBirchwaterPeople, "the leader's house", {}, {}, {}, kAtBirchwaterFieldWays, 80, kGrounds[4].Side, {149280, -70646, 9896}, "The Strong House"},
    {"Rainbough", 0x3C, {-56223, -67831, -967}, 9000.f, 0, kAtRainboughFields, {}, kAtRainboughYard, kAtRainboughPosts, kAtRainboughGoals, {-56932, -68447, -1083}, {0x205A9E, {1733, -655, 5}, kFolk10}, kAtRainboughPeople, "the leader's house", {}, {}, {}, kAtRainboughFieldWays, 20, kGrounds[5].Side, {-57323, -70937, -1456}, "The Stone's Lap"},
    {"Lambsrest", 0x3C, {8632, 41327, 312}, 9000.f, 0, kAtLambsrestFields, {}, kAtLambsrestYard, kAtLambsrestPosts, kAtLambsrestGoals, {8168, 44022, 554}, {0x2251AE, {-46, -354, -190}, kFolk10}, kAtLambsrestPeople, "the leader's house", {}, {}, {}, kAtLambsrestFieldWays, 20, kGrounds[6].Side, {5155, 43086, 1320}, "The Sickle, Guest Hall"},
    {"Ironpine", 0x3C, {-115792, 98150, -6595}, 9000.f, 0, kAtIronpineFields, {}, kAtIronpineYard, kAtIronpinePosts, kAtIronpineGoals, {-115607, 95465, -6889}, {0x24515C, {-6043, -1360, -14}, kFolk10}, kAtIronpinePeople, "the leader's house", {}, {}, {}, kAtIronpineFieldWays, 20, kGrounds[2].Side, {-113699, 99145, -6496}, "the Carpenters' House"},
    {"Openhand", 0x3C, {-77714, 39074, -11692}, 9000.f, 0, kAtOpenhandFields, {}, kAtOpenhandYard, kAtOpenhandPosts, kAtOpenhandGoals, {-77864, 37607, -11384}, {0x26500A, {-303, 744, 4}, kFolk10}, kAtOpenhandPeople, "the leader's house", {}, {}, {}, kAtOpenhandFieldWays, 15, kGrounds[6].Side, {-76047, 37840, -10914}, "The Next One's House"},
    {"Gullrest", 0x3C, {-63420, 134114, -11538}, 9000.f, 0, kAtGullrestFields, {}, kAtGullrestYard, kAtGullrestPosts, kAtGullrestGoals, {-63671, 136224, -11699}, {0x2A5010, {-79, -948, 2}, kFolk10}, kAtGullrestPeople, "the leader's house", {}, {}, {}, kAtGullrestFieldWays, 15, kGrounds[2].Side, {-64883, 135317, -11192}, "the Lantern Hall"},
    {"Steedfold", 0x3C, {-101902, 111529, -5198}, 9000.f, 0, kAtSteedfoldFields, {}, kAtSteedfoldYard, kAtSteedfoldPosts, kAtSteedfoldGoals, {-101947, 110997, -5158}, {0x2C56EF, {1733, -655, 5}, kFolk10}, kAtSteedfoldPeople, "the leader's house", {}, {}, {}, kAtSteedfoldFieldWays, 12, kGrounds[2].Side, {-101548, 110560, -5224}, "The Warm Stable"},
    {"Hearken", 0x3C, {159572, 82898, -13984}, 9000.f, 0, kAtHearkenFields, {}, kAtHearkenYard, kAtHearkenPosts, kAtHearkenGoals, {160908, 83312, -13983}, {0x2E5C8A, {1986, 413, 2}, kFolk10}, kAtHearkenPeople, "the leader's house", {}, {}, {}, kAtHearkenFieldWays, 15, kGrounds[8].Side, {160707, 79414, -13904}, "The Smokehouse"},
    {"Rimewatch", 0x3C, {161510, 63806, -13954}, 9000.f, 0, kAtRimewatchFields, {}, kAtRimewatchYard, kAtRimewatchPosts, kAtRimewatchGoals, {162487, 64237, -13912}, {0x305872, {1986, 413, 2}, kFolk10}, kAtRimewatchPeople, "the leader's house", {}, {}, {}, kAtRimewatchFieldWays, 12, kGrounds[8].Side, {161527, 67560, -13976}, "The Long Sickroom, east half"},
    {"Cinderstair", 0x3C, {-29964, 51168, -11144}, 9000.f, 0, kAtCinderstairFields, {}, kAtCinderstairYard, kAtCinderstairPosts, kAtCinderstairGoals, {-30051, 49537, -10640}, {0x3251F1, {-96, 537, -6}, kFolk10}, kAtCinderstairPeople, "the leader's house", {}, {}, {}, kAtCinderstairFieldWays, 12, kGrounds[6].Side, {-31493, 48766, -10424}, "The Banked Fire"},
    {"Cloudshelf", 0x3C, {-22834, -21376, -6104}, 9000.f, 0, kAtCloudshelfFields, {}, kAtCloudshelfYard, kAtCloudshelfPosts, kAtCloudshelfGoals, {-24469, -20729, -6118}, {0x345014, {-6043, -1360, -14}, kFolk10}, kAtCloudshelfPeople, "the leader's house", {}, {}, {}, kAtCloudshelfFieldWays, 14, kGrounds[5].Side, {-22029, -22099, -6073}, "The Late Door"},
    {"Lastlamp", 0x3C, {-13616, -111664, 19783}, 9000.f, 0, kAtLastlampFields, {}, kAtLastlampYard, kAtLastlampPosts, kAtLastlampGoals, {-13725, -111045, 19341}, {0x3650BC, {-46, -354, -190}, kFolk10}, kAtLastlampPeople, "the leader's house", {}, {}, {}, kAtLastlampFieldWays, 11, kGrounds[5].Side, {-14234, -111083, 18080}, "The Spoon House"},
    {"Songeaves", 0x3C, {181183, -77974, 7845}, 9000.f, 0, kAtSongeavesFields, {}, kAtSongeavesYard, kAtSongeavesPosts, kAtSongeavesGoals, {181134, -77691, 7842}, {0x385548, {-46, -354, -190}, kFolk10}, kAtSongeavesPeople, "the leader's house", {}, {}, {}, kAtSongeavesFieldWays, 20, kGrounds[4].Side, {179785, -75776, 7616}, "The Drying House"},
    {"Basketfell", 0x3C, {-180453, 41462, 3151}, 9000.f, 0, kAtBasketfellFields, {}, kAtBasketfellYard, kAtBasketfellPosts, kAtBasketfellGoals, {-181377, 42075, 3682}, {0x3A5012, {-6043, -1360, -14}, kFolk10}, kAtBasketfellPeople, "the leader's house", {}, {}, {}, kAtBasketfellFieldWays, 14, kGrounds[3].Side, {-180450, 43921, 4688}, "the Basket Hall"},
    {"Quillrest", 0x3C, {83553, 89341, -10389}, 9000.f, 0, kAtQuillrestFields, {}, kAtQuillrestYard, kAtQuillrestPosts, kAtQuillrestGoals, {81603, 86475, -9729}, {0x3C5014, {1986, 413, 2}, kFolk10}, kAtQuillrestPeople, "the leader's house", {}, {}, {}, kAtQuillrestFieldWays, 17, kGrounds[8].Side, {84957, 88342, -10272}, "The Rag House"},
    {"Oakenfell", 0x3C, {-65851, -44594, -694}, 9000.f, 0, kAtOakenfellFields, {}, kAtOakenfellYard, kAtOakenfellPosts, kAtOakenfellGoals, {-65529, -43464, -708}, {0x3E5488, {-231, -95, 67}, kFolk10}, kAtOakenfellPeople, "the leader's house", {}, {}, {}, kAtOakenfellFieldWays, 12, kGrounds[5].Side, {-61485, -46582, -72}, "The House of Rest"},
    {"Ochrehang", 0x3C, {-111418, 63151, -6080}, 9000.f, 0, kAtOchrehangFields, {}, kAtOchrehangYard, kAtOchrehangPosts, kAtOchrehangGoals, {-113511, 62941, -6432}, {0x40525C, {-2829, 1165, 146}, kFolk10}, kAtOchrehangPeople, "the leader's house", {}, {}, {}, kAtOchrehangFieldWays, 15, kGrounds[3].Side, {-114855, 65183, -7584}, "The Long Room"},
    {"Snowbell", 0x3C, {14260, -68318, 5869}, 9000.f, 0, kAtSnowbellFields, {}, kAtSnowbellYard, kAtSnowbellPosts, kAtSnowbellGoals, {14775, -70030, 6117}, {0x425010, {-2250, 1111, 145}, kFolk10}, kAtSnowbellPeople, "the leader's house", {}, {}, {}, kAtSnowbellFieldWays, 16, kGrounds[5].Side, {14597, -71136, 6256}, "The Rope Hall and the Big Pot"},
    {"Oakwood", 0x3C, {-16351, -65998, 848}, 9000.f, 0, kAtOakwoodFields, {}, kAtOakwoodYard, kAtOakwoodPosts, kAtOakwoodGoals, {-15050, -67054, 1081}, {0x4C3D, {613, 4, 332}, kFolk16}, kAtOakwoodPeople, "the leader's house", {}, {}, {}, kAtOakwoodFieldWays, 41, kGrounds[5].Side, {-19892, -65977, 722}, "the Sprightful Spriggan Inn"},
    {"Aurora", 0x3C, {-28817, -66601, 948}, 9000.f, 0, kAtAuroraFields, {}, kAtAuroraYard, kAtAuroraPosts, kAtAuroraGoals, {-31271, -66869, 964}, {0x8B620, {254, -368, 0}, kFolk17}, kAtAuroraPeople, "the leader's house", {}, {}, {}, kAtAuroraFieldWays, 19, kGrounds[5].Side, {-29573, -65112, 976}, "the Aurora Borealis Inn"},
    {"Reich Corigate", 0x3C, {102677, -91414, 15153}, 9000.f, 0, kAtReichCorigateFields, {}, kAtReichCorigateYard, kAtReichCorigatePosts, kAtReichCorigateGoals, {103683, -93260, 16744}, {0x505F0, {-181, 150, 3}, kFolk18}, kAtReichCorigatePeople, "the leader's house", {}, {}, {}, kAtReichCorigateFieldWays, 18, kGrounds[4].Side, {102115, -93259, 15975}, "the Nibenese Nights Inn"},
    {"Dunpar Wall", 0x3C, {31065, 72856, -9058}, 9000.f, 0, kAtDunparWallFields, {}, kAtDunparWallYard, kAtDunparWallPosts, kAtDunparWallGoals, {31250, 70881, -8387}, {0x3B736, {-64, -214, 0}, kFolk19}, kAtDunparWallPeople, "the leader's house", {}, {}, {}, kAtDunparWallFieldWays, 21, kGrounds[7].Side, {32729, 74414, -9165}, "the Silent Night Inn"},
    {"Laintar Dale", 0x3C, {158218, 55668, -13708}, 9000.f, 0, kAtLaintarDaleFields, {}, kAtLaintarDaleYard, kAtLaintarDalePosts, kAtLaintarDaleGoals, {160690, 56044, -13545}, {0x2E78C, {267, -402, 0}, kFolk20}, kAtLaintarDalePeople, "the leader's house", {}, {}, {}, kAtLaintarDaleFieldWays, 27, kGrounds[1].Side, {160690, 56044, -13545}, "the thane's hall"},
    {"Windstad", 0x3C, {-25948, 100366, -13664}, 9000.f, 0, kAtWindstadFields, {}, kAtWindstadYard, kAtWindstadPosts, kAtWindstadGoals, {-26709, 98603, -13421}, {0x2E665, {-32, -157, 0}, kFolk21}, kAtWindstadPeople, "the leader's house", {}, {}, {}, kAtWindstadFieldWays, 8, kGrounds[6].Side, {-25599, 99999, -13732}, "the hunter's house"},
    {"Lillemyr", 0x3C, {-32567, 96061, -14025}, 9000.f, 0, kAtLillemyrFields, {}, kAtLillemyrYard, kAtLillemyrPosts, kAtLillemyrGoals, {-34155, 97899, -13998}, {}, {}, "the leader's house", {}, {}, {}, kAtLillemyrFieldWays, 4, kGrounds[6].Side},
    {"Saltmarsh Camp", 0x3C, {18731, 106709, -13561}, 9000.f, 0, kAtCampArgoniansFields, {}, kAtCampArgoniansYard, kAtCampArgoniansPosts, kAtCampArgoniansGoals, {18303, 107197, -13589}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampArgoniansFieldWays, 6, 1},
    {"Briarheart Camp", 0x3C, {-125377, 4448, -6717}, 9000.f, 0, kAtCampForswornFields, {}, kAtCampForswornYard, kAtCampForswornPosts, kAtCampForswornGoals, {-125483, 4885, -6777}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampForswornFieldWays, 6, 4},
    {"Dominion Camp", 0x3C, {-85378, 109554, -4131}, 9000.f, 0, kAtCampThalmorFields, {}, kAtCampThalmorYard, kAtCampThalmorPosts, kAtCampThalmorGoals, {-85413, 109147, -4034}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampThalmorFieldWays, 6, 5},
    {"Ashlander Camp", 0x3C, {165793, 45788, -12119}, 9000.f, 0, kAtCampDarkelvesFields, {}, kAtCampDarkelvesYard, kAtCampDarkelvesPosts, kAtCampDarkelvesGoals, {166393, 46000, -12146}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampDarkelvesFieldWays, 6, 6},
    {"Alik'r Camp", 0x3C, {-75278, -49039, 2649}, 9000.f, 0, kAtCampRedguardsFields, {}, kAtCampRedguardsYard, kAtCampRedguardsPosts, kAtCampRedguardsGoals, {-75832, -49574, 2675}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampRedguardsFieldWays, 6, 7},
    {"Malacath Camp", 0x3C, {135663, -105895, 10982}, 9000.f, 0, kAtCampOrcsFields, {}, kAtCampOrcsYard, kAtCampOrcsPosts, kAtCampOrcsGoals, {135902, -106105, 10958}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampOrcsFieldWays, 6, 8},
    {"Nightfall Camp", 0x3C, {-144152, 123592, -13771}, 9000.f, 0, kAtCampVampiresFields, {}, kAtCampVampiresYard, kAtCampVampiresPosts, kAtCampVampiresGoals, {-143648, 124043, -13788}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampVampiresFieldWays, 6, 9},
    {"Daybreak Camp", 0x3C, {190635, -121173, 11285}, 9000.f, 0, kAtCampDawnguardFields, {}, kAtCampDawnguardYard, kAtCampDawnguardPosts, kAtCampDawnguardGoals, {191202, -120822, 11268}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampDawnguardFieldWays, 6, 10},
    {"Stendarr's Camp", 0x3C, {23217, 75433, -9664}, 9000.f, 0, kAtCampVigilFields, {}, kAtCampVigilYard, kAtCampVigilPosts, kAtCampVigilGoals, {22767, 75399, -9674}, {}, {}, "the leader's tent", {}, {}, {}, kAtCampVigilFieldWays, 6, 11},
    {"Bromjunaar", 0x3C, {-17385, 43639, -8214}, 10000.f, 0, kAtNewBromjunaarFields, {}, kAtNewBromjunaarYard, kAtNewBromjunaarPosts, kAtNewBromjunaarGoals, {-14392, 42557, -7051}, {0x12D6, {31, -108, -2}, kFolk22}, kAtNewBromjunaarPeople, "the Arch-Mage's palace", {}, {}, {}, kAtNewBromjunaarFieldWays, 55, kGrounds[6].Side},
    {"Valdnhold", 0x3C, {109880, 87243, -5504}, 9000.f, 0, kAtNewValdnholdFields, {}, kAtNewValdnholdYard, kAtNewValdnholdPosts, kAtNewValdnholdGoals, {110078, 86076, -5100}, {0x9E11C, {800, -128, 0}, kFolk23}, kAtNewValdnholdPeople, "the Thane's hall", {}, {}, {}, kAtNewValdnholdFieldWays, 17, kGrounds[8].Side, {110724, 86706, -5402}, "the Stone Hearth"},
    {"Stonecrest", 0x3C, {-989, -53529, 1486}, 9000.f, 0, kAtNewStonecrestFields, {}, kAtNewStonecrestYard, kAtNewStonecrestPosts, kAtNewStonecrestGoals, {-845, -53491, 1486}, {0x28F8, {1146, -363, 0}, kFolk24}, kAtNewStonecrestPeople, "Bormir Manor", {}, {}, {}, kAtNewStonecrestFieldWays, 30, kGrounds[5].Side, {-2738, -53110, 1497}, "the Strong Man Inn"},
    {"Granite Hill", 0x3C, {-53547, -32730, -3551}, 9000.f, 0, kAtNewGranitehillFields, {}, kAtNewGranitehillYard, kAtNewGranitehillPosts, kAtNewGranitehillGoals, {-56689, -32110, -3600}, {0x626A, {-1280, -346, 512}, kFolk25}, kAtNewGranitehillPeople, "the mayor's house", {}, {}, {}, kAtNewGranitehillFieldWays, 13, kGrounds[5].Side, {-53477, -32831, -3553}, "the Sheepshead Inn"},
};
// </made by places54.py>
static_assert(std::size(kVillageGrounds) == BattleRoad::kPlaces - BattleRoad::kVillages);
struct WatchSet
{
    uint8_t Place{};
    uint32_t Marks[2]{};
    uint16_t First{}, Count{}; // of kWatchmen
    uint8_t AtOnce{};
};
constexpr BattleGround::Watchman kWatchmen[] = {
    {nullptr, 0x39FCE, 0},
    {nullptr, 0x39FD5, 0},
    {"The Great Cities - Minor Cities and Towns.esp", 0x383C, 0},
    {"The Great Cities - Minor Cities and Towns.esp", 0x383D, 0},
    {nullptr, 0x39FCD, 1},
    {nullptr, 0x39FD3, 1},
    {"The Great Cities - Minor Cities and Towns.esp", 0x383E, 1},
    {"The Great Cities - Minor Cities and Towns.esp", 0x383F, 1},
    {nullptr, 0x2E702, 0},
    {nullptr, 0x2E709, 0},
    {nullptr, 0x2E70A, 0},
    {nullptr, 0x2E703, 1},
    {nullptr, 0x2E70B, 1},
    {nullptr, 0x2E70C, 1},
    {nullptr, 0x799F8, 0},
    {nullptr, 0x799F9, 0},
    {nullptr, 0x799F7, 1},
    {nullptr, 0x799FE, 1},
    {nullptr, 0x212AF, 0},
    {nullptr, 0x212B1, 0},
    {"The Great Cities - Minor Cities and Towns.esp", 0x64EF, 0},
    {"The Great Cities - Minor Cities and Towns.esp", 0x64F0, 0},
    {nullptr, 0x212B5, 1},
    {nullptr, 0x212B6, 1},
    {"The Great Cities - Minor Cities and Towns.esp", 0x64F1, 1},
    {"The Great Cities - Minor Cities and Towns.esp", 0x64F2, 1},
    {nullptr, 0x2428B, 0},
    {nullptr, 0x2428D, 0},
    {nullptr, 0x2428F, 1},
    {nullptr, 0x24290, 1},
    {nullptr, 0x2123C, 0},
    {nullptr, 0x2123D, 0},
    {nullptr, 0x2123E, 0},
    {nullptr, 0x5CAC2, 0},
    {nullptr, 0x21239, 1},
    {nullptr, 0x2123A, 1},
    {nullptr, 0x2123B, 1},
    {nullptr, 0x5CABF, 1},
    {nullptr, 0x2A3A3, 0},
    {nullptr, 0x2A3A4, 0},
    {nullptr, 0x2A3A5, 0},
    {nullptr, 0x2A3A0, 1},
    {nullptr, 0x2A3A1, 1},
    {nullptr, 0x2A3A2, 1},
    {nullptr, 0x2C81A, 0},
    {nullptr, 0x2C817, 1},
    {nullptr, 0x1B5DF, 0},
    {nullptr, 0x1B5E3, 0},
    {nullptr, 0x1B5D8, 1},
    {nullptr, 0x1B5BE, 0},
    {nullptr, 0x1B5C2, 0},
    {nullptr, 0x1B5CA, 1},
    {nullptr, 0x1B5CC, 1},
    {nullptr, 0x9415D, 0},
    {nullptr, 0x9415C, 1},
    {nullptr, 0x98B87, 0},
    {nullptr, 0x98B85, 1},
    {nullptr, 0x5CA41, 0},
    {nullptr, 0x5CA44, 1},
    {nullptr, 0x43D1D, 0},
    {nullptr, 0x43D20, 1},
    {nullptr, 0x3026F, 0},
    {nullptr, 0x30270, 0},
    {nullptr, 0x3026E, 1},
    {nullptr, 0x30271, 1},
    {nullptr, 0x1B5F0, 0},
    {nullptr, 0x1B5E7, 1},
    {nullptr, 0x5CA4C, 0},
    {nullptr, 0x5CA4F, 1},
    {nullptr, 0x303E6, 1},
    {nullptr, 0x303E7, 2},
    {nullptr, 0x3009E, 0},
    {nullptr, 0x3009F, 0},
    {nullptr, 0x300A0, 0},
    {nullptr, 0x3009D, 1},
    {nullptr, 0x300A1, 1},
    {nullptr, 0x300A2, 1},
    {nullptr, 0x5CA2C, 0},
    {nullptr, 0x5CA30, 1},
    {nullptr, 0x61365, 0},
    {nullptr, 0x61362, 1},
    {nullptr, 0x5CAA8, 0},
    {"TES Arena Amol.esp", 0x5CAA5, 1},
    {"TES Arena Amol.esp", 0x12BAE, 2},
    {"TES Arena Amol.esp", 0x12BAF, 2},
    {"TES Arena Amol.esp", 0x12BB0, 2},
    {"TES Arena Amol.esp", 0x12BB1, 2},
    {"TES Arena Amol.esp", 0x12BB2, 2},
    {"TES Arena Amol.esp", 0x12BB3, 2},
    {"TES Arena Amol.esp", 0x2504C, 2},
    {"TES Arena Amol.esp", 0x2504D, 2},
    {"TES Blackmoor.esp", 0x495B, 2},
    {"TES Blackmoor.esp", 0x495C, 2},
    {"TES Blackmoor.esp", 0x495D, 2},
    {"TES Blackmoor.esp", 0xEFEA0, 2},
    {"TES Blackmoor.esp", 0xEFEA1, 2},
    {"TES Blackmoor.esp", 0x18026D, 2},
    {"TES DunstadGrove.esp", 0x8015, 2},
    {"TES DunstadGrove.esp", 0x8016, 2},
    {"TES DunstadGrove.esp", 0x8017, 2},
    {"Tes Arena Nimalten.esp", 0xFA7B, 2},
    {"Tes Arena Nimalten.esp", 0xFA82, 2},
    {"Tes Arena Nimalten.esp", 0xFA88, 2},
    {"Tes Arena Nimalten.esp", 0xFA8C, 2},
    {"Tes Arena NorthKeep.esp", 0x29D2E, 2},
    {"Tes Arena NorthKeep.esp", 0x29D34, 2},
    {"Tes Arena NorthKeep.esp", 0x29D38, 2},
    {"Tes Arena NorthKeep.esp", 0x29D3A, 2},
    {"Tes Arena NorthKeep.esp", 0x29D3C, 2},
    {"Tes Arena NorthKeep.esp", 0x6458A, 2},
    {"Tes Granite Hall.esp", 0x1938F, 2},
    {"Tes Granite Hall.esp", 0x1939A, 2},
    {"Tes Granite Hall.esp", 0x1939D, 2},
    {"Tes Granite Hall.esp", 0x193A4, 2},
    {"Tes Pagran Village.esp", 0xBD6D, 2},
    {"Tes Pagran Village.esp", 0xBD6E, 2},
    {"Tes Pagran Village.esp", 0xBD6F, 2},
    {"Tes Pagran Village.esp", 0xBD70, 2},
    {"Tes Vernim Wood.esp", 0x18585, 2},
    {"Tes Vernim Wood.esp", 0x1858E, 2},
    {"Tes Vernim Wood.esp", 0x18594, 2},
    {"Tes Vernim Wood.esp", 0x18596, 2},
    {"TogetherSettlements.esp", 0x1754, 2},
    {"TogetherSettlements.esp", 0x175A, 2},
    {"TogetherSettlements.esp", 0x175E, 2},
    {"TogetherSettlements.esp", 0x1761, 2},
    {"TogetherSettlements.esp", 0x1764, 2},
    {"TogetherSettlements.esp", 0x1767, 2},
    {"TogetherSettlements.esp", 0x176A, 2},
    {"TogetherSettlements.esp", 0x176C, 2},
    {"TogetherSettlements.esp", 0x9FE4, 2},
    {"TogetherSettlements.esp", 0x9FEA, 2},
    {"TogetherSettlements.esp", 0x9FED, 2},
    {"TogetherSettlements.esp", 0x9FF0, 2},
    {"TogetherSettlements.esp", 0x9FF2, 2},
    {"TogetherSettlements.esp", 0x9FF6, 2},
    {"TogetherSettlements.esp", 0x9FF9, 2},
    {"TogetherSettlements.esp", 0x9FFB, 2},
    {"TogetherSettlements.esp", 0x9FFD, 2},
    {"TogetherSettlements.esp", 0x9FFF, 2},
    {"TogetherSettlements.esp", 0xA003, 2},
    {"TogetherSettlements.esp", 0xA006, 2},
    {"TogetherSettlements.esp", 0x29A2A, 2},
    {"TogetherSettlements.esp", 0x29A2F, 2},
    {"TogetherSettlements.esp", 0x29A33, 2},
    {"TogetherSettlements.esp", 0x29A35, 2},
    {"TogetherSettlements.esp", 0x29A37, 2},
    {"TogetherSettlements.esp", 0x29A39, 2},
    {"TogetherSettlements.esp", 0x29A3C, 2},
    {"TogetherSettlements.esp", 0x29A3E, 2},
    {"TogetherSettlements.esp", 0x29A40, 2},
    {"TogetherSettlements.esp", 0x29A42, 2},
    {"TogetherSettlements.esp", 0x29A44, 2},
    {"TogetherSettlements.esp", 0x29A46, 2},
    {"TogetherSettlements.esp", 0x29A49, 2},
    {"TogetherSettlements.esp", 0x29A4B, 2},
    {"TogetherSettlements.esp", 0x29A53, 2},
    {"TogetherSettlements.esp", 0x29A55, 2},
    {"TogetherSettlements.esp", 0x45FF5, 2},
    {"TogetherSettlements.esp", 0x45FFA, 2},
    {"TogetherSettlements.esp", 0x45FFE, 2},
    {"TogetherSettlements.esp", 0x46000, 2},
    {"TogetherSettlements.esp", 0x46002, 2},
    {"TogetherSettlements.esp", 0x46004, 2},
    {"TogetherSettlements.esp", 0x46006, 2},
    {"TogetherSettlements.esp", 0x46008, 2},
    {"TogetherSettlements.esp", 0x4600B, 2},
    {"TogetherSettlements.esp", 0x4600E, 2},
    {"TogetherSettlements.esp", 0x68C79, 2},
    {"TogetherSettlements.esp", 0x68C7E, 2},
    {"TogetherSettlements.esp", 0x68C82, 2},
    {"TogetherSettlements.esp", 0x68C84, 2},
    {"TogetherSettlements.esp", 0x68C86, 2},
    {"TogetherSettlements.esp", 0x68C88, 2},
    {"TogetherSettlements.esp", 0x68C8B, 2},
    {"TogetherSettlements.esp", 0x68C8D, 2},
    {"TogetherSettlements.esp", 0x68C8F, 2},
    {"TogetherSettlements.esp", 0x68C91, 2},
    {"TogetherSettlements.esp", 0x68C94, 2},
    {"TogetherSettlements.esp", 0x68C98, 2},
    {"TogetherSettlements.esp", 0x68C9A, 2},
    {"TogetherSettlements.esp", 0x68C9D, 2},
    {"TogetherSettlements.esp", 0x68CA3, 2},
    {"TogetherSettlements.esp", 0x68CA5, 2},
    {"TogetherSettlements.esp", 0x68CA7, 2},
    {"TogetherSettlements.esp", 0x68CA9, 2},
    {"TogetherSettlements.esp", 0x87619, 2},
    {"TogetherSettlements.esp", 0x8761E, 2},
    {"TogetherSettlements.esp", 0x87622, 2},
    {"TogetherSettlements.esp", 0x87624, 2},
    {"TogetherSettlements.esp", 0x87626, 2},
    {"TogetherSettlements.esp", 0x87628, 2},
    {"TogetherSettlements.esp", 0x8762B, 2},
    {"TogetherSettlements.esp", 0x8762D, 2},
    {"TogetherSettlements.esp", 0x8762F, 2},
    {"TogetherSettlements.esp", 0x87631, 2},
    {"TogetherSettlements.esp", 0x87634, 2},
    {"TogetherSettlements.esp", 0x87638, 2},
    {"TogetherSettlements.esp", 0x8763A, 2},
    {"TogetherSettlements.esp", 0x8763D, 2},
    {"TogetherSettlements.esp", 0x87643, 2},
    {"TogetherSettlements.esp", 0x87646, 2},
    {"TogetherSettlements.esp", 0x87648, 2},
    {"TogetherSettlements.esp", 0x8764A, 2},
    {"TogetherSettlements.esp", 0xC740F, 2},
    {"TogetherSettlements.esp", 0xC7414, 2},
    {"TogetherSettlements.esp", 0xC7418, 2},
    {"TogetherSettlements.esp", 0xC741A, 2},
    {"TogetherSettlements.esp", 0xC741C, 2},
    {"TogetherSettlements.esp", 0xC741E, 2},
    {"TogetherSettlements.esp", 0xC7420, 2},
    {"TogetherSettlements.esp", 0xC7422, 2},
    {"TogetherSettlements.esp", 0xC7425, 2},
    {"TogetherSettlements.esp", 0xC7427, 2},
    {"TogetherSettlements.esp", 0xE5820, 2},
    {"TogetherSettlements.esp", 0xE5825, 2},
    {"TogetherSettlements.esp", 0xE5829, 2},
    {"TogetherSettlements.esp", 0xE582B, 2},
    {"TogetherSettlements.esp", 0xE582D, 2},
    {"TogetherSettlements.esp", 0xE582F, 2},
    {"TogetherSettlements.esp", 0xE5832, 2},
    {"TogetherSettlements.esp", 0xE5834, 2},
    {"TogetherSettlements.esp", 0xE5836, 2},
    {"TogetherSettlements.esp", 0xE5838, 2},
    {"TogetherSettlements.esp", 0xE583A, 2},
    {"TogetherSettlements.esp", 0xE583C, 2},
    {"TogetherSettlements.esp", 0xE583F, 2},
    {"TogetherSettlements.esp", 0xE5842, 2},
    {"TogetherSettlements.esp", 0xE5849, 2},
    {"TogetherSettlements.esp", 0xE584B, 2},
    {"TogetherSettlements.esp", 0x1072C8, 2},
    {"TogetherSettlements.esp", 0x1072CD, 2},
    {"TogetherSettlements.esp", 0x1072D1, 2},
    {"TogetherSettlements.esp", 0x1072D3, 2},
    {"TogetherSettlements.esp", 0x1072D5, 2},
    {"TogetherSettlements.esp", 0x1072D7, 2},
    {"TogetherSettlements.esp", 0x1072DA, 2},
    {"TogetherSettlements.esp", 0x1072DC, 2},
    {"TogetherSettlements.esp", 0x1072DE, 2},
    {"TogetherSettlements.esp", 0x1072E0, 2},
    {"TogetherSettlements.esp", 0x1072E3, 2},
    {"TogetherSettlements.esp", 0x1072E7, 2},
    {"TogetherSettlements.esp", 0x1072E9, 2},
    {"TogetherSettlements.esp", 0x1072EC, 2},
    {"TogetherSettlements.esp", 0x1072F2, 2},
    {"TogetherSettlements.esp", 0x1072F4, 2},
    {"TogetherSettlements.esp", 0x1072F6, 2},
    {"TogetherSettlements.esp", 0x1072F8, 2},
    {"TogetherSettlements.esp", 0x1088E1, 2},
    {"TogetherSettlements.esp", 0x1088E4, 2},
    {"TogetherSettlements.esp", 0x1255C9, 2},
    {"TogetherSettlements.esp", 0x1255CE, 2},
    {"TogetherSettlements.esp", 0x1255D2, 2},
    {"TogetherSettlements.esp", 0x1255D4, 2},
    {"TogetherSettlements.esp", 0x1255D6, 2},
    {"TogetherSettlements.esp", 0x1255D8, 2},
    {"TogetherSettlements.esp", 0x1255DB, 2},
    {"TogetherSettlements.esp", 0x1255DD, 2},
    {"TogetherSettlements.esp", 0x1255DF, 2},
    {"TogetherSettlements.esp", 0x1255E1, 2},
    {"TogetherSettlements.esp", 0x1255E3, 2},
    {"TogetherSettlements.esp", 0x1255E5, 2},
    {"TogetherSettlements.esp", 0x1255E8, 2},
    {"TogetherSettlements.esp", 0x145D5C, 2},
    {"TogetherSettlements.esp", 0x145D61, 2},
    {"TogetherSettlements.esp", 0x145D65, 2},
    {"TogetherSettlements.esp", 0x145D67, 2},
    {"TogetherSettlements.esp", 0x145D69, 2},
    {"TogetherSettlements.esp", 0x145D6B, 2},
    {"TogetherSettlements.esp", 0x145D6D, 2},
    {"TogetherSettlements.esp", 0x145D6F, 2},
    {"TogetherSettlements.esp", 0x145D72, 2},
    {"TogetherSettlements.esp", 0x145D74, 2},
    {"TogetherSettlements.esp", 0x166E71, 2},
    {"TogetherSettlements.esp", 0x166E76, 2},
    {"TogetherSettlements.esp", 0x166E7A, 2},
    {"TogetherSettlements.esp", 0x166E7C, 2},
    {"TogetherSettlements.esp", 0x166E7E, 2},
    {"TogetherSettlements.esp", 0x166E80, 2},
    {"TogetherSettlements.esp", 0x166E83, 2},
    {"TogetherSettlements.esp", 0x166E85, 2},
    {"TogetherSettlements.esp", 0x166E87, 2},
    {"TogetherSettlements.esp", 0x166E89, 2},
    {"TogetherSettlements.esp", 0x166E8B, 2},
    {"TogetherSettlements.esp", 0x166E8E, 2},
    {"TogetherSettlements.esp", 0x166E90, 2},
    {"TogetherSettlements.esp", 0x185593, 2},
    {"TogetherSettlements.esp", 0x185598, 2},
    {"TogetherSettlements.esp", 0x18559C, 2},
    {"TogetherSettlements.esp", 0x18559E, 2},
    {"TogetherSettlements.esp", 0x1855A0, 2},
    {"TogetherSettlements.esp", 0x1855A2, 2},
    {"TogetherSettlements.esp", 0x1855A4, 2},
    {"TogetherSettlements.esp", 0x1855A6, 2},
    {"TogetherSettlements.esp", 0x1855A9, 2},
    {"TogetherSettlements.esp", 0x1855AC, 2},
    {"TogetherSettlements.esp", 0x1A8116, 2},
    {"TogetherSettlements.esp", 0x1A811B, 2},
    {"TogetherSettlements.esp", 0x1A811F, 2},
    {"TogetherSettlements.esp", 0x1A8121, 2},
    {"TogetherSettlements.esp", 0x1A8123, 2},
    {"TogetherSettlements.esp", 0x1A8125, 2},
    {"TogetherSettlements.esp", 0x1A8128, 2},
    {"TogetherSettlements.esp", 0x1A812A, 2},
    {"TogetherSettlements.esp", 0x1A812C, 2},
    {"TogetherSettlements.esp", 0x1A812E, 2},
    {"TogetherSettlements.esp", 0x1A8131, 2},
    {"TogetherSettlements.esp", 0x1A8135, 2},
    {"TogetherSettlements.esp", 0x1A8137, 2},
    {"TogetherSettlements.esp", 0x1A813A, 2},
    {"TogetherSettlements.esp", 0x1A813C, 2},
    {"TogetherSettlements.esp", 0x1A8140, 2},
    {"TogetherSettlements.esp", 0x1A8142, 2},
    {"TogetherSettlements.esp", 0x1A8144, 2},
    {"TogetherSettlements.esp", 0x1A8146, 2},
    {"TogetherSettlements.esp", 0x1A8148, 2},
    {"TogetherSettlements.esp", 0x1A814A, 2},
    {"TogetherSettlements.esp", 0x1A814C, 2},
    {"TogetherSettlements.esp", 0x1C8574, 2},
    {"TogetherSettlements.esp", 0x1C8579, 2},
    {"TogetherSettlements.esp", 0x1C857D, 2},
    {"TogetherSettlements.esp", 0x1C857F, 2},
    {"TogetherSettlements.esp", 0x1C8581, 2},
    {"TogetherSettlements.esp", 0x1C8583, 2},
    {"TogetherSettlements.esp", 0x1C8586, 2},
    {"TogetherSettlements.esp", 0x1C8588, 2},
    {"TogetherSettlements.esp", 0x1C858A, 2},
    {"TogetherSettlements.esp", 0x1C858C, 2},
    {"TogetherSettlements.esp", 0x1C858F, 2},
    {"TogetherSettlements.esp", 0x1C8593, 2},
    {"TogetherSettlements.esp", 0x1C8595, 2},
    {"TogetherSettlements.esp", 0x1C8598, 2},
    {"TogetherSettlements.esp", 0x1C859E, 2},
    {"TogetherSettlements.esp", 0x1C85A1, 2},
    {"TogetherSettlements.esp", 0x1C85A3, 2},
    {"TogetherSettlements.esp", 0x1C85A5, 2},
    {"TogetherSettlements.esp", 0x1E6476, 2},
    {"TogetherSettlements.esp", 0x1E647B, 2},
    {"TogetherSettlements.esp", 0x1E647F, 2},
    {"TogetherSettlements.esp", 0x1E6481, 2},
    {"TogetherSettlements.esp", 0x1E6483, 2},
    {"TogetherSettlements.esp", 0x1E6485, 2},
    {"TogetherSettlements.esp", 0x1E6488, 2},
    {"TogetherSettlements.esp", 0x1E648A, 2},
    {"TogetherSettlements.esp", 0x1E648C, 2},
    {"TogetherSettlements.esp", 0x1E648E, 2},
    {"TogetherSettlements.esp", 0x1E6490, 2},
    {"TogetherSettlements.esp", 0x1E6492, 2},
    {"TogetherSettlements.esp", 0x1E6495, 2},
    {"TogetherSettlements.esp", 0x1E6498, 2},
    {"TogetherSettlements.esp", 0x1E649F, 2},
    {"TogetherSettlements.esp", 0x1E64A1, 2},
    {"TogetherSettlements.esp", 0x2065D9, 2},
    {"TogetherSettlements.esp", 0x2065DE, 2},
    {"TogetherSettlements.esp", 0x2065E2, 2},
    {"TogetherSettlements.esp", 0x2065E4, 2},
    {"TogetherSettlements.esp", 0x2065E6, 2},
    {"TogetherSettlements.esp", 0x2065E8, 2},
    {"TogetherSettlements.esp", 0x2065EB, 2},
    {"TogetherSettlements.esp", 0x2065ED, 2},
    {"TogetherSettlements.esp", 0x2065EF, 2},
    {"TogetherSettlements.esp", 0x2065F1, 2},
    {"TogetherSettlements.esp", 0x2065F3, 2},
    {"TogetherSettlements.esp", 0x2065F6, 2},
    {"TogetherSettlements.esp", 0x2065F8, 2},
    {"TogetherSettlements.esp", 0x226B9C, 2},
    {"TogetherSettlements.esp", 0x226BA1, 2},
    {"TogetherSettlements.esp", 0x226BA5, 2},
    {"TogetherSettlements.esp", 0x226BA7, 2},
    {"TogetherSettlements.esp", 0x226BA9, 2},
    {"TogetherSettlements.esp", 0x226BAB, 2},
    {"TogetherSettlements.esp", 0x226BAE, 2},
    {"TogetherSettlements.esp", 0x226BB0, 2},
    {"TogetherSettlements.esp", 0x226BB2, 2},
    {"TogetherSettlements.esp", 0x226BB4, 2},
    {"TogetherSettlements.esp", 0x226BB6, 2},
    {"TogetherSettlements.esp", 0x226BB8, 2},
    {"TogetherSettlements.esp", 0x226BBB, 2},
    {"TogetherSettlements.esp", 0x245A55, 2},
    {"TogetherSettlements.esp", 0x245A5A, 2},
    {"TogetherSettlements.esp", 0x245A5E, 2},
    {"TogetherSettlements.esp", 0x245A60, 2},
    {"TogetherSettlements.esp", 0x245A62, 2},
    {"TogetherSettlements.esp", 0x245A64, 2},
    {"TogetherSettlements.esp", 0x245A67, 2},
    {"TogetherSettlements.esp", 0x245A69, 2},
    {"TogetherSettlements.esp", 0x245A6B, 2},
    {"TogetherSettlements.esp", 0x245A6D, 2},
    {"TogetherSettlements.esp", 0x245A6F, 2},
    {"TogetherSettlements.esp", 0x245A71, 2},
    {"TogetherSettlements.esp", 0x245A74, 2},
    {"TogetherSettlements.esp", 0x265330, 2},
    {"TogetherSettlements.esp", 0x265335, 2},
    {"TogetherSettlements.esp", 0x265339, 2},
    {"TogetherSettlements.esp", 0x26533B, 2},
    {"TogetherSettlements.esp", 0x26533D, 2},
    {"TogetherSettlements.esp", 0x26533F, 2},
    {"TogetherSettlements.esp", 0x265341, 2},
    {"TogetherSettlements.esp", 0x265343, 2},
    {"TogetherSettlements.esp", 0x265346, 2},
    {"TogetherSettlements.esp", 0x265348, 2},
    {"TogetherSettlements.esp", 0x2A6213, 2},
    {"TogetherSettlements.esp", 0x2A6218, 2},
    {"TogetherSettlements.esp", 0x2A621C, 2},
    {"TogetherSettlements.esp", 0x2A621E, 2},
    {"TogetherSettlements.esp", 0x2A6220, 2},
    {"TogetherSettlements.esp", 0x2A6222, 2},
    {"TogetherSettlements.esp", 0x2A6225, 2},
    {"TogetherSettlements.esp", 0x2A6227, 2},
    {"TogetherSettlements.esp", 0x2A6229, 2},
    {"TogetherSettlements.esp", 0x2A622B, 2},
    {"TogetherSettlements.esp", 0x2A622D, 2},
    {"TogetherSettlements.esp", 0x2A622F, 2},
    {"TogetherSettlements.esp", 0x2A6232, 2},
    {"TogetherSettlements.esp", 0x2C595B, 2},
    {"TogetherSettlements.esp", 0x2C5960, 2},
    {"TogetherSettlements.esp", 0x2C5964, 2},
    {"TogetherSettlements.esp", 0x2C5966, 2},
    {"TogetherSettlements.esp", 0x2C5968, 2},
    {"TogetherSettlements.esp", 0x2C596A, 2},
    {"TogetherSettlements.esp", 0x2C596C, 2},
    {"TogetherSettlements.esp", 0x2C596E, 2},
    {"TogetherSettlements.esp", 0x2C5971, 2},
    {"TogetherSettlements.esp", 0x2C5973, 2},
    {"TogetherSettlements.esp", 0x2E618B, 2},
    {"TogetherSettlements.esp", 0x2E6190, 2},
    {"TogetherSettlements.esp", 0x2E6194, 2},
    {"TogetherSettlements.esp", 0x2E6196, 2},
    {"TogetherSettlements.esp", 0x2E6198, 2},
    {"TogetherSettlements.esp", 0x2E619A, 2},
    {"TogetherSettlements.esp", 0x2E619D, 2},
    {"TogetherSettlements.esp", 0x2E619F, 2},
    {"TogetherSettlements.esp", 0x2E61A1, 2},
    {"TogetherSettlements.esp", 0x2E61A3, 2},
    {"TogetherSettlements.esp", 0x2E61A5, 2},
    {"TogetherSettlements.esp", 0x2E61A7, 2},
    {"TogetherSettlements.esp", 0x2E61AA, 2},
    {"TogetherSettlements.esp", 0x305E50, 2},
    {"TogetherSettlements.esp", 0x305E55, 2},
    {"TogetherSettlements.esp", 0x305E59, 2},
    {"TogetherSettlements.esp", 0x305E5B, 2},
    {"TogetherSettlements.esp", 0x305E5D, 2},
    {"TogetherSettlements.esp", 0x305E5F, 2},
    {"TogetherSettlements.esp", 0x305E61, 2},
    {"TogetherSettlements.esp", 0x305E63, 2},
    {"TogetherSettlements.esp", 0x305E66, 2},
    {"TogetherSettlements.esp", 0x305E68, 2},
    {"TogetherSettlements.esp", 0x325C0B, 2},
    {"TogetherSettlements.esp", 0x325C10, 2},
    {"TogetherSettlements.esp", 0x325C14, 2},
    {"TogetherSettlements.esp", 0x325C16, 2},
    {"TogetherSettlements.esp", 0x325C18, 2},
    {"TogetherSettlements.esp", 0x325C1A, 2},
    {"TogetherSettlements.esp", 0x325C1D, 2},
    {"TogetherSettlements.esp", 0x325C1F, 2},
    {"TogetherSettlements.esp", 0x325C21, 2},
    {"TogetherSettlements.esp", 0x325C23, 2},
    {"TogetherSettlements.esp", 0x325C25, 2},
    {"TogetherSettlements.esp", 0x325C27, 2},
    {"TogetherSettlements.esp", 0x325C2A, 2},
    {"TogetherSettlements.esp", 0x345F6B, 2},
    {"TogetherSettlements.esp", 0x345F70, 2},
    {"TogetherSettlements.esp", 0x345F74, 2},
    {"TogetherSettlements.esp", 0x345F76, 2},
    {"TogetherSettlements.esp", 0x345F78, 2},
    {"TogetherSettlements.esp", 0x345F7A, 2},
    {"TogetherSettlements.esp", 0x345F7D, 2},
    {"TogetherSettlements.esp", 0x345F7F, 2},
    {"TogetherSettlements.esp", 0x345F81, 2},
    {"TogetherSettlements.esp", 0x345F83, 2},
    {"TogetherSettlements.esp", 0x345F85, 2},
    {"TogetherSettlements.esp", 0x345F87, 2},
    {"TogetherSettlements.esp", 0x345F8A, 2},
    {"TogetherSettlements.esp", 0x365447, 2},
    {"TogetherSettlements.esp", 0x36544C, 2},
    {"TogetherSettlements.esp", 0x365450, 2},
    {"TogetherSettlements.esp", 0x365452, 2},
    {"TogetherSettlements.esp", 0x365454, 2},
    {"TogetherSettlements.esp", 0x365456, 2},
    {"TogetherSettlements.esp", 0x365458, 2},
    {"TogetherSettlements.esp", 0x36545A, 2},
    {"TogetherSettlements.esp", 0x36545D, 2},
    {"TogetherSettlements.esp", 0x365460, 2},
    {"TogetherSettlements.esp", 0x385835, 2},
    {"TogetherSettlements.esp", 0x38583A, 2},
    {"TogetherSettlements.esp", 0x38583E, 2},
    {"TogetherSettlements.esp", 0x385840, 2},
    {"TogetherSettlements.esp", 0x385842, 2},
    {"TogetherSettlements.esp", 0x385844, 2},
    {"TogetherSettlements.esp", 0x385847, 2},
    {"TogetherSettlements.esp", 0x385849, 2},
    {"TogetherSettlements.esp", 0x38584B, 2},
    {"TogetherSettlements.esp", 0x38584D, 2},
    {"TogetherSettlements.esp", 0x38584F, 2},
    {"TogetherSettlements.esp", 0x385852, 2},
    {"TogetherSettlements.esp", 0x385854, 2},
    {"TogetherSettlements.esp", 0x3A5AA5, 2},
    {"TogetherSettlements.esp", 0x3A5AAA, 2},
    {"TogetherSettlements.esp", 0x3A5AAE, 2},
    {"TogetherSettlements.esp", 0x3A5AB0, 2},
    {"TogetherSettlements.esp", 0x3A5AB2, 2},
    {"TogetherSettlements.esp", 0x3A5AB4, 2},
    {"TogetherSettlements.esp", 0x3A5AB6, 2},
    {"TogetherSettlements.esp", 0x3A5AB8, 2},
    {"TogetherSettlements.esp", 0x3A5ABB, 2},
    {"TogetherSettlements.esp", 0x3A5ABD, 2},
    {"TogetherSettlements.esp", 0x3C57A8, 2},
    {"TogetherSettlements.esp", 0x3C57AD, 2},
    {"TogetherSettlements.esp", 0x3C57B1, 2},
    {"TogetherSettlements.esp", 0x3C57B3, 2},
    {"TogetherSettlements.esp", 0x3C57B5, 2},
    {"TogetherSettlements.esp", 0x3C57B7, 2},
    {"TogetherSettlements.esp", 0x3C57BA, 2},
    {"TogetherSettlements.esp", 0x3C57BC, 2},
    {"TogetherSettlements.esp", 0x3C57BE, 2},
    {"TogetherSettlements.esp", 0x3C57C0, 2},
    {"TogetherSettlements.esp", 0x3C57C2, 2},
    {"TogetherSettlements.esp", 0x3C57C4, 2},
    {"TogetherSettlements.esp", 0x3C57C7, 2},
    {"TogetherSettlements.esp", 0x3E57BF, 2},
    {"TogetherSettlements.esp", 0x3E57C4, 2},
    {"TogetherSettlements.esp", 0x3E57C8, 2},
    {"TogetherSettlements.esp", 0x3E57CA, 2},
    {"TogetherSettlements.esp", 0x3E57CC, 2},
    {"TogetherSettlements.esp", 0x3E57CE, 2},
    {"TogetherSettlements.esp", 0x3E57D1, 2},
    {"TogetherSettlements.esp", 0x3E57D3, 2},
    {"TogetherSettlements.esp", 0x3E57D5, 2},
    {"TogetherSettlements.esp", 0x3E57D7, 2},
    {"TogetherSettlements.esp", 0x3E57D9, 2},
    {"TogetherSettlements.esp", 0x3E57DB, 2},
    {"TogetherSettlements.esp", 0x3E57DE, 2},
    {"TogetherSettlements.esp", 0x405DAC, 2},
    {"TogetherSettlements.esp", 0x405DB1, 2},
    {"TogetherSettlements.esp", 0x405DB5, 2},
    {"TogetherSettlements.esp", 0x405DB7, 2},
    {"TogetherSettlements.esp", 0x405DB9, 2},
    {"TogetherSettlements.esp", 0x405DBB, 2},
    {"TogetherSettlements.esp", 0x405DBE, 2},
    {"TogetherSettlements.esp", 0x405DC0, 2},
    {"TogetherSettlements.esp", 0x405DC2, 2},
    {"TogetherSettlements.esp", 0x405DC4, 2},
    {"TogetherSettlements.esp", 0x405DC6, 2},
    {"TogetherSettlements.esp", 0x405DC8, 2},
    {"TogetherSettlements.esp", 0x405DCB, 2},
    {"TogetherSettlements.esp", 0x425956, 2},
    {"TogetherSettlements.esp", 0x42595B, 2},
    {"TogetherSettlements.esp", 0x42595F, 2},
    {"TogetherSettlements.esp", 0x425961, 2},
    {"TogetherSettlements.esp", 0x425963, 2},
    {"TogetherSettlements.esp", 0x425965, 2},
    {"TogetherSettlements.esp", 0x425968, 2},
    {"TogetherSettlements.esp", 0x42596A, 2},
    {"TogetherSettlements.esp", 0x42596C, 2},
    {"TogetherSettlements.esp", 0x42596E, 2},
    {"TogetherSettlements.esp", 0x425970, 2},
    {"TogetherSettlements.esp", 0x425972, 2},
    {"TogetherSettlements.esp", 0x425975, 2},
    {"TogetherSettlements.esp", 0x425977, 2},
    {"TogetherSettlements.esp", 0x42597F, 2},
    {"TogetherSettlements.esp", 0x425981, 2},
    {"TogetherSettlements.esp", 0x1E6476, 2},
    {"TogetherSettlements.esp", 0x1E647B, 2},
    {"TogetherSettlements.esp", 0x1E647F, 2},
    {"TogetherSettlements.esp", 0x1E6481, 2},
    {"TogetherSettlements.esp", 0x1E6483, 2},
    {"TogetherSettlements.esp", 0x1E6485, 2},
    {"TogetherSettlements.esp", 0x1E6488, 2},
    {"TogetherSettlements.esp", 0x1E648A, 2},
    {"TogetherSettlements.esp", 0x1E6490, 2},
    {"TogetherSettlements.esp", 0x1E6492, 2},
    {"TogetherSettlements.esp", 0x1E6495, 2},
    {"TogetherSettlements.esp", 0x1E6498, 2},
    {"TogetherSettlements.esp", 0x1E649F, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x10FF, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x1207, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x110B, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x1112, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x43E8, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x4540, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x4549, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x4569, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x456E, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x463D, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x4719, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x47F4, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x4931, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x49E8, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x4B02, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x4B8E, 2},
    {"Labyrinthian - City of Bromjunaar.esp", 0x4BD0, 2},
    {"ThanedomValdnhold.esp", 0x9E3D2, 0},
    {"ThanedomValdnhold.esp", 0x9E514, 0},
    {"ThanedomValdnhold.esp", 0x9E3D6, 0},
    {"ThanedomValdnhold.esp", 0x9E3D0, 0},
    {"ThanedomValdnhold.esp", 0x9E510, 0},
    {"ThanedomValdnhold.esp", 0x9E3D4, 0},
    {"ThanedomValdnhold.esp", 0x9E50E, 0},
    {"ThanedomValdnhold.esp", 0x9E51B, 1},
    {"ThanedomValdnhold.esp", 0x9E50C, 1},
    {"ThanedomValdnhold.esp", 0x9E516, 1},
    {"ThanedomValdnhold.esp", 0x9E51A, 1},
    {"ThanedomValdnhold.esp", 0x9E50A, 1},
    {"ThanedomValdnhold.esp", 0x9E51C, 1},
    {"ThanedomValdnhold.esp", 0x9E509, 1},
    {"ThanedomValdnhold.esp", 0x9E50B, 1},
    {"ThanedomValdnhold.esp", 0x9E512, 2},
    {"Stonecrest.esp", 0xDD79, 2},
    {"Stonecrest.esp", 0x87BF, 2},
    {"Stonecrest.esp", 0xDD81, 2},
    {"Stonecrest.esp", 0xDD83, 2},
    {"Stonecrest.esp", 0x87C0, 2},
    {"Stonecrest.esp", 0xDD85, 2},
    {"Stonecrest.esp", 0xDD90, 2},
    {"Stonecrest.esp", 0xDD80, 2},
    {"Stonecrest.esp", 0xDD91, 2},
    {"Stonecrest.esp", 0xDD7D, 2},
    {"Stonecrest.esp", 0xDD76, 2},
    {"Stonecrest.esp", 0xDD82, 2},
    {"Stonecrest.esp", 0xDD84, 2},
    {"Stonecrest.esp", 0xDD78, 2},
    {"Stonecrest.esp", 0xDD7F, 2},
    {"Stonecrest.esp", 0xDD7E, 2},
    {"Stonecrest.esp", 0xDD7C, 2},
    {"Stonecrest.esp", 0xDD7B, 2},
    {"Stonecrest.esp", 0xDD75, 2},
    {"Stonecrest.esp", 0xDD86, 2},
    {"Stonecrest.esp", 0x5C73, 2},
    {"Stonecrest.esp", 0x5C72, 2},
    {"aaaGraniteHill.esp", 0x568F, 0},
    {"aaaGraniteHill.esp", 0x5925E, 0},
    {"aaaGraniteHill.esp", 0x512B, 0},
    {"aaaGraniteHill.esp", 0x5C0B, 0},
    {"aaaGraniteHill.esp", 0x788DDB, 1},
    {"aaaGraniteHill.esp", 0x788DDA, 1},
    {"aaaGraniteHill.esp", 0x788DDD, 1},
    {"aaaGraniteHill.esp", 0x788DDC, 1},
};
constexpr WatchSet kWatches[] = {
    {21, {0x39FC9, 0x39FCA}, 0, 8, 4}, // Rorikstead
    {22, {0x2E701, 0x2E700}, 8, 6, 3}, // Kynesgrove
    {23, {0x799F2, 0x799F1}, 14, 4, 2}, // Darkwater Crossing
    {24, {0x212AC, 0x212AD}, 18, 8, 4}, // Dragon Bridge
    {25, {0x24281, 0x24282}, 26, 4, 0}, // Karthwasten
    {26, {0x21237, 0x21238}, 30, 8, 4}, // Ivarstead
    {27, {0x2A39F, 0x2A39E}, 38, 6, 3}, // Shor's Stone
    {28, {0x2C813, 0x2C814}, 44, 2, 1}, // Stonehills
    {31, {0x1B5D4, 0x1B5D5}, 46, 3, 2}, // Battle-Born Farm
    {33, {0x1B5CF, 0x1B5CE}, 49, 4, 2}, // Chillfurrow Farm
    {38, {0x5CACA, 0x302B3}, 53, 2, 1}, // Heartwood Mill
    {41, {0x98B8D, 0x98B8E}, 55, 2, 1}, // Katla's Farm
    {42, {0x5CA3F, 0x5CA40}, 57, 2, 1}, // Left Hand Mine
    {43, {0x43D1A, 0x43D19}, 59, 2, 1}, // Loreius Farm
    {44, {0x5CAB7, 0x3026C}, 61, 4, 2}, // Merryfair Farm
    {50, {0x1B5E4, 0x1B5E5}, 65, 2, 1}, // Pelagia Farm
    {51, {0x5CA4A, 0x5CA4B}, 67, 2, 1}, // Salvius Farm
    {52, {0x0, 0x303E4}, 69, 2, 1}, // Sarethi Farm
    {53, {0x5CAB3, 0x3009C}, 71, 6, 3}, // Snow-Shod Farm
    {54, {0x5CA39, 0x5CA3A}, 77, 2, 1}, // Solitude Sawmill
    {55, {0x6135F, 0x61360}, 79, 2, 1}, // Soljund's Sinkhole
    {57, {0x5CAAD, 0x5CAAC}, 81, 10, 9}, // Amol
    {58, {0x0, 0x0}, 91, 6, 6}, // Blackmoor
    {59, {0x0, 0x0}, 97, 3, 3}, // Dunstad Grove
    {60, {0x0, 0x0}, 100, 4, 4}, // Nimalten
    {61, {0x0, 0x0}, 104, 6, 6}, // North Keep
    {62, {0x0, 0x0}, 110, 4, 4}, // Granite Hall
    {63, {0x0, 0x0}, 114, 4, 4}, // Pargran
    {64, {0x0, 0x0}, 118, 4, 4}, // Vernim Wood
    {65, {0x0, 0x0}, 122, 8, 4}, // Hayfell
    {66, {0x0, 0x0}, 130, 12, 6}, // Windbowl
    {67, {0x0, 0x0}, 142, 16, 10}, // Lampstair
    {68, {0x0, 0x0}, 158, 10, 6}, // Reedholm
    {69, {0x0, 0x0}, 168, 18, 11}, // Harkfall
    {70, {0x0, 0x0}, 186, 18, 11}, // Keelhome
    {71, {0x0, 0x0}, 204, 10, 6}, // Steamholt
    {72, {0x0, 0x0}, 214, 16, 10}, // Askwell
    {73, {0x0, 0x0}, 230, 20, 12}, // Emberward
    {74, {0x0, 0x0}, 250, 13, 8}, // Emberstep
    {75, {0x0, 0x0}, 263, 10, 6}, // Rainkeep
    {76, {0x0, 0x0}, 273, 13, 8}, // Reedhaven
    {77, {0x0, 0x0}, 286, 10, 6}, // Newhearth
    {78, {0x0, 0x0}, 296, 22, 13}, // Saltrime
    {79, {0x0, 0x0}, 318, 18, 11}, // Ropehold
    {80, {0x0, 0x0}, 561, 13, 8}, // Birchwater
    {81, {0x0, 0x0}, 352, 13, 8}, // Rainbough
    {82, {0x0, 0x0}, 365, 13, 8}, // Lambsrest
    {83, {0x0, 0x0}, 378, 13, 8}, // Ironpine
    {84, {0x0, 0x0}, 391, 10, 6}, // Openhand
    {85, {0x0, 0x0}, 401, 13, 8}, // Gullrest
    {86, {0x0, 0x0}, 414, 10, 6}, // Steedfold
    {87, {0x0, 0x0}, 424, 13, 8}, // Hearken
    {88, {0x0, 0x0}, 437, 10, 6}, // Rimewatch
    {89, {0x0, 0x0}, 447, 13, 8}, // Cinderstair
    {90, {0x0, 0x0}, 460, 13, 8}, // Cloudshelf
    {91, {0x0, 0x0}, 473, 10, 6}, // Lastlamp
    {92, {0x0, 0x0}, 483, 13, 8}, // Songeaves
    {93, {0x0, 0x0}, 496, 10, 6}, // Basketfell
    {94, {0x0, 0x0}, 506, 13, 8}, // Quillrest
    {95, {0x0, 0x0}, 519, 13, 8}, // Oakenfell
    {96, {0x0, 0x0}, 532, 13, 8}, // Ochrehang
    {97, {0x0, 0x0}, 545, 16, 10}, // Snowbell
    {114, {0x0, 0x0}, 574, 17, 10}, // Bromjunaar
    {115, {0x24B39, 0x24B42}, 591, 16, 5}, // Valdnhold
    {116, {0x0, 0x0}, 607, 22, 12}, // Stonecrest
    {117, {0x55648, 0x55647}, 629, 8, 4}, // Granite Hill
};
constexpr BattleGround kNowhere{"nowhere", 0x3C, {}, 0.f};

// 30/12: the flags stand in open ground now. Soldiers make for the goals, so the goal that carries a flag is where
// that flag stands, or nobody would ever get into its ring
struct Moved
{
    std::vector<std::vector<BattleGround::Point>> Goals; // the grounds below look into these
    std::vector<BattleGround> Cities, Villages;

    Moved() noexcept
        : Cities(std::begin(kGrounds), std::end(kGrounds))
        , Villages(std::begin(kVillageGrounds), std::end(kVillageGrounds))
    {
        Goals.reserve(Cities.size() + Villages.size());
        for (size_t i = 0; i < Cities.size(); ++i)
            Move(Cities[i], i);
        for (size_t i = 0; i < Villages.size(); ++i)
            Move(Villages[i], BattleRoad::kVillages + i);
    }

    void Move(BattleGround& aGround, size_t aPlace) noexcept
    {
        const auto cSpots = BattleMuster::SpotsOf(aPlace);
        if (cSpots.empty() || aGround.Goals.empty())
            return;
        auto& goals = Goals.emplace_back(aGround.Goals.begin(), aGround.Goals.end());
        for (size_t i = 0; i < cSpots.size(); ++i)
            goals[std::min(BattleMuster::FlagGoal(aPlace, i, cSpots.size()), goals.size() - 1)] = cSpots[i];
        aGround.Goals = goals;
    }
};

const Moved& Grounds() noexcept
{
    static const Moved s_moved;
    return s_moved;
}
} // namespace

bool BattleGround::Has(size_t aPlace) noexcept
{
    return aPlace < std::size(kGrounds) || (aPlace >= BattleRoad::kVillages && aPlace < BattleRoad::kPlaces);
}

const BattleGround& BattleGround::Of(size_t aPlace) noexcept
{
    return !Has(aPlace) ? kNowhere : aPlace < std::size(kGrounds) ? Grounds().Cities[aPlace] : Grounds().Villages[aPlace - BattleRoad::kVillages];
}

BattleGround::Watch BattleGround::WatchOf(size_t aPlace) noexcept
{
    Watch watch;
    for (const WatchSet& set : kWatches)
    {
        if (set.Place != aPlace)
            continue;
        watch.Marks[0] = set.Marks[0];
        watch.Marks[1] = set.Marks[1];
        watch.AtOnce = set.AtOnce;
        watch.Men = std::span<const Watchman>(kWatchmen).subspan(set.First, set.Count);
    }
    return watch;
}

std::span<const BattleGround> BattleGround::All() noexcept
{
    return Grounds().Cities;
}

size_t BattleGround::Find(std::string_view aName) noexcept
{
    const auto cIsSame = [](char aA, char aB) { return std::tolower(static_cast<unsigned char>(aA)) == std::tolower(static_cast<unsigned char>(aB)); };
    return std::find_if(std::begin(kGrounds), std::end(kGrounds), [&](const BattleGround& acGround) { return std::ranges::equal(std::string_view(acGround.cpName), aName, cIsSame); }) - std::begin(kGrounds);
}
