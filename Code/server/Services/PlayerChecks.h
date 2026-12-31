#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <utility>
#include <vector>

// What the men at a checkpoint make of a player of one of their enemies who comes by. They call out, and from then on it counts how he
// carries himself: a weapon in his hand, a run or a gallop, or standing around for long, and they know who he is. Whoever goes past quietly
// gets one look, and the more of them stand there the better that is. Nobody has to stop or talk to anybody, nobody is looked at twice for a
// while, and whoever goes around them in a wide enough circle or turns back is never looked at at all
class PlayerChecks
{
  public:
    enum class Word : uint8_t
    {
        kHalt,
        kPass,
        kCaught,
    };
    struct Rules
    {
        double Reach{900.};    // so close they call out
        double Looks{650.};    // and so close somebody has to come for a look at all
        double Fast{450.};     // units a second: a run is slower, a sprint and a gallop are faster
        double Grace{4.};      // seconds after they called to put the weapon away and slow down
        double Lingers{40.};   // seconds in front of them until that alone is strange
        double Again{900.};    // seconds until the same men look at the same player once more
        double Hunted{90.};    // seconds everybody of that side around there goes for him
        double Escapes{4500.}; // or until he's so far away
        double Quiet{0.75};    // how much harder a player is to find out than a courier with a satchel, as a spy is
    };
    struct Guard // a squad that stands on a road
    {
        uint32_t Id{};
        uint8_t Side{};
        double X{}, Y{};
        double Catches{}; // War::CatchesAt
    };
    struct Walker // a player under the sky
    {
        uint32_t Id{};
        double X{}, Y{};
        bool IsArmed{};
    };
    struct Call
    {
        uint32_t Number{}; // never the same twice
        uint32_t Player{};
        uint8_t Side{};
        Word Is{};
        double Left{}; // seconds it's still told for
    };
    struct Hunt
    {
        uint32_t Player{};
        uint8_t Side{};
        double X{}, Y{}; // where he was found out
        double Left{};
    };
    using IsEnemy = std::function<bool(uint8_t aSide, uint32_t aPlayer)>;

    void SetRules(const Rules& acRules) noexcept { m_rules = acRules; }
    void Tick(const std::vector<Guard>& acGuards, const std::vector<Walker>& acWalkers, const IsEnemy& acIsEnemy, double aSeconds, std::mt19937& aRandom) noexcept;

    [[nodiscard]] const std::vector<Call>& GetCalls() const noexcept { return m_calls; }
    [[nodiscard]] const std::vector<Hunt>& GetHunts() const noexcept { return m_hunts; }

  private:
    struct Seen
    {
        double Since{}, Nearest{1e9}, Rests{}; // seconds since they called, how close he came, and seconds until they'd look again
        bool IsDone{};
    };
    void Say(uint32_t aPlayer, uint8_t aSide, Word aWord) noexcept;

    Rules m_rules;
    std::map<std::pair<uint32_t, uint32_t>, Seen> m_seen; // by squad and player
    std::map<uint32_t, std::vector<std::pair<double, double>>> m_steps; // where each player was in the last seconds
    std::vector<Call> m_calls;
    std::vector<Hunt> m_hunts;
    uint32_t m_number{};
};
