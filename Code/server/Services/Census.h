#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Who really lives in each place of BattleRoad, and how many of them are alive. FolkList.inl holds everybody by name: the game's own
// people, those of the city mods and the ones we added. Guards, soldiers, travellers and prisoners aren't in it, children are
struct Census
{
    struct Soul
    {
        uint8_t Place{};
        const char* cpPlugin{}; // small letters
        uint32_t Id{};          // the placed person, without the load order
        bool IsChild{};
    };
    static constexpr size_t kMost = 128;                                       // places
    using HasPlugin = std::function<bool(const std::string&)>;                 // whether the server runs it: without it they aren't there
    using IsAway = std::function<bool(const std::string&, uint32_t)>;          // killed and not back yet, or carried off

    // Counts again. True when any number changed. Cheap enough for once a second
    bool Tick(const HasPlugin& acHasPlugin, const IsAway& acIsAway) noexcept;
    // Those who are there now, and all who belong there. 0 of 0: nobody was ever counted there, take the number of the table
    [[nodiscard]] uint32_t Living(size_t aPlace) const noexcept { return aPlace < kMost ? m_living[aPlace] : 0; }
    [[nodiscard]] uint32_t All(size_t aPlace) const noexcept { return aPlace < kMost ? m_all[aPlace] : 0; }
    // Goes up with every change
    [[nodiscard]] uint32_t Version() const noexcept { return m_version; }

    [[nodiscard]] static const std::vector<Soul>& Souls() noexcept;

private:
    std::array<uint16_t, kMost> m_living{}, m_all{};
    uint32_t m_version{};
};
