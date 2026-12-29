#include "BattleField.h"

#include <cmath>
#include <limits>

namespace
{
constexpr BattleField kFields[] = {
    {"Sunderstone Gorge", {-52936, -31653, -3870}},
    {"Red Road Pass", {28095, 75028, -9552}},
    {"Weynon Stones", {44971, 51063, -9511}},
    {"Forsaken Cave", {85024, 48836, -6595}},
    {"Lost Valkygg", {-20644, 56068, -11488}},
    {"Forebears' Holdout", {-91514, 66846, -12276}},
    {"Stonehills", {-6929, 67417, -11627}},
    {"Robber's Gorge", {-84690, 40525, -12072}},
    {"Western Watchtower", {6657, -14763, -5079}},
    {"Fort Greymoor", {-6724, -9984, -5945}},
    {"Pale Stormcloak Camp", {97775, 40305, -8362}},
    {"Hunter's Rest", {-50515, -54772, 1321}},
    {"Half-Moon Mill", {-39510, -64463, 441}},
    {"North Brittleshin Pass", {-28470, -27567, -5465}},
    {"Heartwood Mill", {124533, -95670, 10984}},
    {"North Shriekwind Bastion", {-24708, -67498, 845}},
    {"Fort Kastav", {114655, 56393, -3176}},
    {"Gjukar's Monument", {-69370, -9224, -4568}},
    {"Loreius Farm", {38174, 25508, -7627}},
    {"Broken Fang Cave", {-55156, -17298, -5556}},
    {"Rorikstead", {-82336, 5014, -4703}},
    {"The Ritual Stone", {56309, -5769, -2797}},
    {"Ruins of Bthalft", {88369, -79773, 11363}},
    {"Fort Greenwall", {164332, -68433, 8121}},
    {"Forebears' Holdout", {-83747, 74827, -12538}},
    {"Whitewatch Tower", {35184, 10388, -5043}},
    {"South Skybound Watch", {14188, -68390, 5857}},
    {"Largashbur", {137325, -105334, 10790}},
    {"Steamcrag Camp", {145984, -11584, -10350}},
    {"Kynesgrove", {137566, 5063, -10669}},
    {"Abandoned Prison", {93538, -20267, -9973}},
    {"Great Lift at Mzinchaleft", {3936, 76653, -11360}},
    {"Mzinchaleft", {1070, 91262, -11316}},
    {"Fort Hraggstad", {-108536, 105593, -5803}},
    {"Northwatch Keep", {-143351, 114986, -13542}},
    {"Lost Echo Cave", {-123858, 105954, -7892}},
    {"Windward Ruins", {15408, 90895, -11940}},
    {"Hollyfrost Farm", {153836, 36948, -12602}},
    {"Sunderstone Gorge", {-63994, -40699, -1152}},
    {"Riverwood", {19574, -46642, -148}},
    {"Broken Helm Hollow", {193291, -104272, 8334}},
    {"Fort Amol", {101600, -26461, -9536}},
    {"Crystaldrift Cave", {161139, -115917, 11250}},
    {"Pinewatch", {2851, -76873, 3936}},
    {"Forelhost", {188656, -122672, 11306}},
    {"Redoran's Retreat", {-10556, 3486, -6844}},
    {"Sarethi Farm", {107341, -68944, 11000}},
    {"Journeyman's Nook", {134493, 72826, -8942}},
    {"Silent Moons Camp", {7720, 10744, -4971}},
    {"Winterhold Imperial Camp", {53320, 94631, -7058}},
};
} // namespace

std::span<const BattleField> BattleField::All() noexcept
{
    return kFields;
}

size_t BattleField::Nearest(double aX, double aY, double* apAway) noexcept
{
    size_t best = 0;
    double away = std::numeric_limits<double>::max();
    for (size_t i = 0; i < std::size(kFields); ++i)
    {
        const double cAway = std::hypot(kFields[i].Middle.X - aX, kFields[i].Middle.Y - aY);
        if (cAway < away)
        {
            away = cAway;
            best = i;
        }
    }
    if (apAway)
        *apAway = away;
    return best;
}
