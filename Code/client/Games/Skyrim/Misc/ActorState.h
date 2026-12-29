#pragma once

#include <Misc/IMovementState.h>

struct ActorState : IMovementState
{
    virtual ~ActorState();

    uint32_t flags1;
    uint32_t flags2;

    bool IsWeaponDrawn() const noexcept { return (flags2 >> 5 & 7) >= 3; }

    bool IsWeaponFullyDrawn() const noexcept { return (flags2 >> 5 & 7) == 3; }

    // 0 put away, 1 and 2 on its way out, 3 drawn, 4 and 5 on its way back
    uint32_t GetWeaponState() const noexcept { return flags2 >> 5 & 7; }
    void ClearWeaponState() noexcept { flags2 &= ~(7u << 5); }

    // 0 nothing, 1 to 7 a swing or a bash, 8 to 13 a bow
    uint32_t GetAttackState() const noexcept { return flags1 >> 28; }

    bool IsBleedingOut() const noexcept { return (flags1 & 0x1E00000) == 0x1000000 || (flags1 & 0x1E00000) == 0xE00000; }

    // Sits or sleeps, or is about to. Also enemies who wait in a coffin or under the ceiling
    bool IsInFurniture() const noexcept { return (flags1 >> 14 & 0xF) != 0; }

    bool IsSwimming() const noexcept { return flags1 >> 10 & 1; }

    // Thrown to the ground and not up again yet
    bool IsKnockedDown() const noexcept { return (flags1 >> 25 & 7) != 0; }

    // 3 out cold, 6 getting up, 7 down
    uint32_t GetKnockState() const noexcept { return flags1 >> 25 & 7; }
    void SetKnockState(uint32_t aState) noexcept { flags1 = (flags1 & ~(7u << 25)) | (aState & 7) << 25; }

    // Dying or dead, in flags1
    static constexpr uint32_t kLifeState = 0xFu << 21;
    static constexpr bool IsDeadState(uint32_t aFlags1) noexcept
    {
        const uint32_t cLife = (aFlags1 & kLifeState) >> 21;
        return cLife == 1 || cLife == 2 || cLife == 5; // what the game's own IsDead looks for
    }

    bool SetWeaponDrawn(bool aDraw) noexcept;
};
