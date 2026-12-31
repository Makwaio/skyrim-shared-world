#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Who leads every side, in the order of BattleSide::All, and his body in the game's own files (with an army it's another one, BattleSide::kLord). The Dragonborn, who comes after them, has a
// mark of his own on the map
struct BattleLeader
{
    static constexpr size_t kCount = 12;

    const char* cpName;
    const char* cpPlugin; // in lower case
    uint32_t Id;

    [[nodiscard]] static const std::array<BattleLeader, kCount>& All() noexcept
    {
        static constexpr std::array<BattleLeader, kCount> s_all{{
            {"General Tullius", "skyrim.esm", 0x0198BA},
            {"Scouts-Many-Marshes", "skyrim.esm", 0x01B140},
            {"Ulfric Stormcloak", "skyrim.esm", 0x01B131},
            {"Jarl Balgruuf", "skyrim.esm", 0x01A677},
            {"Madanach", "skyrim.esm", 0x019916},
            {"Elenwen", "skyrim.esm", 0x0198BC},
            {"Lleril Morvayn", "dragonborn.esm", 0x01827F},
            {"Kematu", "skyrim.esm", 0x041856},
            {"Chief Burguk", "skyrim.esm", 0x019928},
            {"Lord Harkon", "dawnguard.esm", 0x003BA8},
            {"Isran", "dawnguard.esm", 0x003478},
            {"Keeper Carcette", "skyrim.esm", 0x0C3B2B},
        }};
        return s_all;
    }
};
