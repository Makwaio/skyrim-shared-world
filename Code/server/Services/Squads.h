#pragma once

#include <Messages/NotifySquad.h>
#include <Messages/RequestSquad.h>

#include <cstdint>
#include <map>
#include <string>

/**
 * @brief Which soldiers each player leads and what every group of them is doing. Only the rules, SquadService does the talking.
 *
 * Whoever has no job is in group 0 and follows. Men who get a job become a group of their own, or join the one that has the
 * same job already, and stay one until they're done, told to follow, or gone.
 */
struct Squads
{
    // What came of a request
    struct Outcome
    {
        bool HasChanged{};
        std::string Why; // for the player, when not all of it could be done
    };

    // aLeader is the player's number, not the one of their body
    Outcome Apply(uint32_t aLeader, const RequestSquad& acRequest) noexcept;
    // Whoever is dead or gone: true when anybody led them
    bool Lose(uint32_t aMan) noexcept;
    void Leave(uint32_t aLeader) noexcept { m_squads.erase(aLeader); }
    // The player's body and name, they change when the player comes back
    void SetLeader(uint32_t aLeader, uint32_t aBody, const TiltedPhoques::String& acName) noexcept;

    [[nodiscard]] const NotifySquad* Get(uint32_t aLeader) const noexcept;
    [[nodiscard]] const std::map<uint32_t, NotifySquad>& All() const noexcept { return m_squads; }
    [[nodiscard]] size_t CountOf(uint32_t aLeader) const noexcept;
    [[nodiscard]] bool IsLed(uint32_t aMan) const noexcept;

private:
    void Give(NotifySquad& aSquad, const std::vector<uint32_t>& acMen, const RequestSquad& acRequest, Outcome& aOutcome) noexcept;
    static void Tidy(NotifySquad& aSquad) noexcept;

    std::map<uint32_t, NotifySquad> m_squads;
    uint32_t m_serial{};
};
