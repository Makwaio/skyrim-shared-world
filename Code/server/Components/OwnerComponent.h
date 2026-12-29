#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

struct Player;
struct OwnerComponent
{
    OwnerComponent(Player* apPlayer, uint32_t aOwnershipEpoch = 1)
        : pOwner(apPlayer)
        , OwnershipEpoch(aOwnershipEpoch)
    {
    }

    Player* GetOwner() const { return reinterpret_cast<Player*>(pOwner); }

    void SetOwner(Player* apPlayer) { pOwner = apPlayer; }

    bool IsCurrentOwner(const Player* apPlayer, uint32_t aOwnershipEpoch) const noexcept
    {
        return apPlayer && GetOwner() == apPlayer && aOwnershipEpoch != 0 && OwnershipEpoch == aOwnershipEpoch;
    }

    Player* pOwner;
    uint32_t OwnershipEpoch;
    Vector<const Player*> InvalidOwners{};
    // Since when their owner has them: right after that a game may still show an old state of them
    std::chrono::steady_clock::time_point Since{std::chrono::steady_clock::now()};
    // Business with their owner, a crime for one: nobody else gets them before that's over
    std::chrono::steady_clock::time_point CrimeSince{};
    std::chrono::steady_clock::time_point CrimeUntil{};
    // Whoever they follow hasn't loaded them yet: asking again every few seconds would remove them each time
    std::chrono::steady_clock::time_point FollowAfter{};
};
