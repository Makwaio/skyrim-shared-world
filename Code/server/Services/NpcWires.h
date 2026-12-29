#pragma once

#include <chrono>
#include <map>
#include <set>
#include <string>
#include <vector>

struct World;

// Cords somebody has strung low over a path, because of whoever they hate (npcdoings.py). The server sees who walks into one, so that
// it's the same for every game: players fall when they don't jump, half of the NPCs notice it, and whoever put it there knows where it is
struct NpcWires
{
    struct Tripped
    {
        std::string Wire{};
        entt::entity Who{entt::null};
        bool IsPlayer{};
    };

    // Again with the same name: it's the same cord, and nobody who had noticed it forgets that
    void Set(const std::string& acName, const glm::vec3& acFrom, const glm::vec3& acTo, std::set<std::string> aKnownBy, std::set<std::string> aCanFall) noexcept;
    void Remove(const std::string& acName) noexcept { m_wires.erase(acName); }
    void Clear() noexcept { m_wires.clear(); }
    // Every cord takes one down, or one and the horse, and is torn then
    [[nodiscard]] std::vector<Tripped> Update(World& aWorld) noexcept;

private:
    struct Wire
    {
        glm::vec3 From{};
        glm::vec3 To{};
        std::set<std::string> KnownBy{};       // keys of NPCs
        std::set<std::string> CanFall{};       // people of the town. Chickens, dogs and guards on their rounds step over it
        std::map<uint32_t, glm::vec3> Last{};  // where everybody close to it was
        std::map<uint32_t, bool> Notices{};
    };

    std::map<std::string, Wire> m_wires;
    std::chrono::steady_clock::time_point m_next{};
};
