#pragma once

#include <cstdint>
#include <vector>

// Who comes when a player is in a fight outside of a battle: those whose ground it is, and the player's own side.
// Knows nothing about the server, so it can be tested on its own.
struct WarHelp
{
    static constexpr int kNobody = -1;
    static constexpr int kHated = -40; // whoever they feel this way about gets no help

    struct Fight
    {
        int Sworn{kNobody}; // the side the player serves
        int Owner{kNobody}; // whose ground it is
        int Foe{kNobody};   // the side of the other one, nobody for beasts, bandits and strangers
        bool Began{};       // the other one did
        int Feels{};        // what the owner thinks of the player
    };

    // aAreAllies and aAreEnemies(one, other)
    template <class TAllies, class TEnemies> [[nodiscard]] static std::vector<uint8_t> Who(const Fight& acFight, const TAllies& aAreAllies, const TEnemies& aAreEnemies)
    {
        std::vector<uint8_t> who;
        const auto [cSworn, cOwner, cFoe, cBegan, cFeels] = acFight;
        const bool cIsHome = cSworn != kNobody && cSworn == cOwner;
        // Nobody goes for their own men, and the guards of a place are right
        if (cFoe != kNobody && (cFoe == cOwner || cFoe == cSworn))
            return who;
        if (!cBegan)
        {
            // The player struck first: only their own side, on its own land, and never against its friends
            if (cIsHome && cFoe != kNobody && !aAreAllies(cSworn, cFoe))
                who.push_back(static_cast<uint8_t>(cSworn));
            return who;
        }
        if (cSworn != kNobody)
            who.push_back(static_cast<uint8_t>(cSworn));
        if (cOwner != kNobody && cOwner != cSworn && cFeels > kHated && !(cSworn != kNobody && aAreEnemies(cOwner, cSworn)) && !(cFoe != kNobody && aAreAllies(cOwner, cFoe)))
            who.push_back(static_cast<uint8_t>(cOwner));
        return who;
    }
};
