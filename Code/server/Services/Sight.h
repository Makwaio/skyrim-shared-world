#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include <Structs/LookoutPlaces.h>

// What each side sees right now (31/12/2026: from now on nobody sees what enemies and neutral sides do. Allies are like the own side, and
// everything is seen that is close to somebody of them, to an outpost, or in a territory with a spy or thief of theirs in it. When those are dead
// it's gone at once). The one source for the territory map and the War Table. Made anew every second, nothing in here is remembered.
struct Sight
{
    struct Eye
    {
        float X{}, Y{}, Far{};
        uint32_t Outposts{}; // of one in an outpost, then nothing else counts: a bit for it, see LookoutPlace::SeenFrom
    };

    [[nodiscard]] static float Far2(float aX, float aY) noexcept { return aX * aX + aY * aY; }
    static bool Add(std::vector<Eye>& aEyes, double aX, double aY, float aFar)
    {
        const Eye cEye{static_cast<float>(aX), static_cast<float>(aY), aFar};
        // Whoever stands next to one who sees as far adds nothing
        if (std::abs(cEye.X) > 1e7f || std::abs(cEye.Y) > 1e7f || std::any_of(aEyes.begin(), aEyes.end(), [&](const Eye& acOne) { return acOne.Far >= cEye.Far && Far2(acOne.X - cEye.X, acOne.Y - cEye.Y) < 800.f * 800.f; }))
            return false;
        aEyes.push_back(cEye);
        return true;
    }
    [[nodiscard]] static bool Sees(const std::vector<Eye>& acEyes, double aX, double aY) noexcept
    {
        const auto cX = static_cast<float>(aX), cY = static_cast<float>(aY);
        return Overlooks(acEyes, aX, aY) || std::any_of(acEyes.begin(), acEyes.end(), [&](const Eye& acEye) { return Far2(acEye.X - cX, acEye.Y - cY) < acEye.Far * acEye.Far; });
    }
    // An outpost of theirs looks down on that spot
    [[nodiscard]] static bool Overlooks(const std::vector<Eye>& acEyes, double aX, double aY) noexcept
    {
        uint32_t posts = 0;
        for (const Eye& eye : acEyes)
            posts |= eye.Outposts;
        return posts && (posts & LookoutPlace::SeenFrom(aX, aY));
    }

    void Clear() { m_own.clear(), m_all.clear(), m_found.clear(), m_open.clear(); }
    void Look(uint8_t aSide, double aX, double aY, float aFar) { Add(m_own[aSide].Eyes, aX, aY, aFar); }
    // Somebody of theirs stands in the outpost there
    void LookOver(uint8_t aSide, const LookoutPlace& acPlace)
    {
        m_own[aSide].Eyes.push_back({static_cast<float>(acPlace.X), static_cast<float>(acPlace.Y), 0.f, 1u << acPlace.Id});
    }
    void Spy(uint8_t aSide, size_t aPlace) { m_own[aSide].Spied.insert(aPlace); }
    // They see where that side's leader is
    void Find(uint8_t aSide, uint8_t aLeader) { m_found.insert({aSide, aLeader}); }
    // A spy or a thief of theirs is with him: then that side is an open book, all its men wherever they are, its gold and its plans. Until he's dead
    void Open(uint8_t aSide, uint8_t aOther) { m_open.insert({aSide, aOther}); }
    // Everybody knows what their friends know. Once all have looked
    void Share(uint8_t aSides, const std::function<bool(uint8_t, uint8_t)>& acAreFriends)
    {
        for (uint8_t side = 0; side < aSides; ++side)
        {
            Known& all = m_all[side];
            all = m_own[side];
            for (uint8_t other = 0; other < aSides; ++other)
            {
                if (other == side || !acAreFriends(side, other))
                    continue;
                const Known& cTheirs = m_own[other];
                all.Eyes.insert(all.Eyes.end(), cTheirs.Eyes.begin(), cTheirs.Eyes.end());
                all.Spied.insert(cTheirs.Spied.begin(), cTheirs.Spied.end());
            }
        }
    }

    [[nodiscard]] const std::vector<Eye>& EyesOf(uint8_t aSide) const noexcept
    {
        static const std::vector<Eye> s_none;
        const auto it = m_all.find(aSide);
        return it == m_all.end() ? s_none : it->second.Eyes;
    }
    [[nodiscard]] bool Sees(uint8_t aSide, double aX, double aY) const noexcept { return Sees(EyesOf(aSide), aX, aY); }
    [[nodiscard]] bool Overlooks(uint8_t aSide, double aX, double aY) const noexcept { return Overlooks(EyesOf(aSide), aX, aY); }
    [[nodiscard]] bool Finds(uint8_t aSide, uint8_t aLeader) const noexcept { return m_found.contains({aSide, aLeader}); }
    [[nodiscard]] bool IsOpen(uint8_t aSide, uint8_t aOther) const noexcept { return m_open.contains({aSide, aOther}); }
    [[nodiscard]] uint64_t OpenTo(uint8_t aSide) const noexcept // a bit for every side
    {
        uint64_t all = 0;
        for (const auto& [who, other] : m_open)
            all |= who == aSide && other < 64 ? uint64_t{1} << other : 0;
        return all;
    }
    // A spy or a thief of theirs or of a friend is in that territory, alive
    [[nodiscard]] bool IsSpied(uint8_t aSide, size_t aPlace) const noexcept
    {
        const auto it = m_all.find(aSide);
        return it != m_all.end() && it->second.Spied.contains(aPlace);
    }

  private:
    struct Known
    {
        std::vector<Eye> Eyes;
        std::set<size_t> Spied;
    };
    std::map<uint8_t, Known> m_own, m_all;
    std::set<std::pair<uint8_t, uint8_t>> m_found, m_open; // who, of whom
};
