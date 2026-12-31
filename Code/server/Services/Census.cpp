#include "Census.h"

#include <map>

const std::vector<Census::Soul>& Census::Souls() noexcept
{
    static const std::vector<Soul> s_souls = {
#include "FolkList.inl"
    };
    return s_souls;
}

bool Census::Tick(const HasPlugin& acHasPlugin, const IsAway& acIsAway) noexcept
{
    std::array<uint16_t, kMost> living{}, all{};
    std::map<const char*, std::pair<std::string, bool>> plugins; // the same text has the same address nearly always, so the lookup is one of numbers
    for (const Soul& soul : Souls())
    {
        auto it = plugins.find(soul.cpPlugin);
        if (it == plugins.end())
        {
            std::string name = soul.cpPlugin;
            const bool cHas = acHasPlugin(name);
            it = plugins.emplace(soul.cpPlugin, std::pair{std::move(name), cHas}).first;
        }
        if (!it->second.second || soul.Place >= kMost)
            continue;
        ++all[soul.Place];
        living[soul.Place] += !acIsAway(it->second.first, soul.Id);
    }
    if (living == m_living && all == m_all)
        return false;
    m_living = living;
    m_all = all;
    ++m_version;
    return true;
}
