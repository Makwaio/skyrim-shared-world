#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

/**
 * @brief The rules of AroundService, without a game or a server in them, so they can be tried on their own (tools/around).
 *
 * Every game says once a second how it sees the people around its player. A difference has to show in two looks at least before
 * anything is done about it, most of them go away by themselves within a moment. Then it's repaired, again after a pause that gets
 * longer, and after three times in vain it's written down as open: then the cause has to be repaired in the code.
 *
 * What happened to that person and to that game just before is written down with it. The same kind of difference after the same kind
 * of thing, again and again, is where to look first.
 */
struct Around
{
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Ms = std::chrono::milliseconds;

    enum class Kind : uint8_t
    {
        kUnknown,    // that game has somebody the server doesn't know
        kMissing,    // that game doesn't have them
        kStale,      // it missed who runs them now, and listens to nothing about them any more
        kOwner,      // two games run them, or none
        kStands,     // dead for the server, alive there
        kLies,       // alive for the server, dead there
        kDied,       // the same in the game that runs them: they died, and the word of it got lost
        kNoBody,     // there, but nobody can see them
        kPlace,      // somewhere else
        kOdd,        // what that game itself finds wrong with them
        kOff,        // switched off there, not in the game that runs them
        kWears,      // this one and the last are only written down so far
        kSits,       // sits or lies there and stands in the game that runs them, or the other way round
        kDrawn,
        kCount
    };

    enum Odd : uint8_t
    {
        kFine,
        kStandsDead,
        kTwice,
        kSpins,
        kLiesAlive,
        kWall,
        kNaked,
        kFloats,
        kSunk,
        kOddCount
    };

    static const char* NameOf(Kind aKind) noexcept
    {
        static constexpr const char* s_names[] = {"unknown", "missing", "stale", "owner", "stands", "lies", "died", "nobody", "place", "odd", "off", "wears", "sits", "drawn"};
        return s_names[static_cast<size_t>(aKind)];
    }
    static const char* NameOf(Odd aOdd) noexcept
    {
        static constexpr const char* s_names[] = {"", "standsdead", "twice", "spins", "lies", "wall", "naked", "floats", "sunk"};
        return s_names[aOdd < kOddCount ? aOdd : 0];
    }

    struct Rule
    {
        Ms Lasts;       // before anything is done. Two looks are a second apart
        bool IsMended;  // or only written down
    };
    static Rule RuleOf(Kind aKind, Odd aHow = kFine) noexcept
    {
        switch (aKind)
        {
        case Kind::kUnknown: return {Ms(900), true};
        case Kind::kMissing: return {Ms(1900), true};
        case Kind::kStale: return {Ms(900), true};
        case Kind::kOwner: return {Ms(1900), true};
        case Kind::kStands: return {Ms(900), true};
        case Kind::kLies: return {Ms(900), true};
        case Kind::kDied: return {Ms(1900), true};
        case Kind::kNoBody: return {Ms(2900), true};
        case Kind::kPlace: return {Ms(1900), true};
        // Clothes, walls and doubles: building them anew doesn't help there
        case Kind::kOdd: return {Ms(900), aHow != kTwice && aHow != kWall && aHow != kNaked};
        case Kind::kOff: return {Ms(7900), false};
        case Kind::kSits: return {Ms(3900), true}; // sitting down takes a while, and not the same in both
        default: return {Ms(9900), false};
        }
    }

    static constexpr uint32_t kTries = 3;
    static constexpr auto kPause = std::chrono::seconds(4); // after the first try, then twice as long each time
    static constexpr auto kRest = std::chrono::minutes(5);  // when it's open
    static constexpr auto kGap = std::chrono::milliseconds(3500); // that game was loading or stood still: everything from the beginning
    static constexpr auto kBefore = std::chrono::seconds(20);
    static constexpr uint32_t kMostMends = 40; // for one game in ten seconds

    struct Case
    {
        Kind What{};
        Odd How{};
        uint32_t Player{}, Id{};
        Time First{}, Last{}, Mended{}, Next{};
        uint32_t Looks{}, Tries{};
        bool IsOpen{}, IsToldOpen{};
        std::string Cause;  // one word, to sort them by
        std::string Before; // all of it
        std::string Text;   // who, where, in whose game. Filled in by the service
    };

    struct Happened
    {
        Time At{};
        std::string What; // one word
        std::string Text;
    };

    // Something happened to somebody, or to a player's game
    void Note(std::unordered_map<uint32_t, std::deque<Happened>>& aBook, uint32_t aId, Time aNow, const char* acpWhat, std::string aText) noexcept
    {
        auto& list = aBook[aId];
        list.push_back({aNow, acpWhat, std::move(aText)});
        while (list.size() > 8)
            list.pop_front();
    }
    void NotePerson(uint32_t aId, Time aNow, const char* acpWhat, std::string aText = {}) noexcept { Note(m_people, aId, aNow, acpWhat, std::move(aText)); }
    void NoteGame(uint32_t aPlayer, Time aNow, const char* acpWhat, std::string aText = {}) noexcept { Note(m_games, aPlayer, aNow, acpWhat, std::move(aText)); }

    // A game looked around
    void Begin(uint32_t aPlayer, Time aNow) noexcept
    {
        auto& look = m_looks[aPlayer];
        if (aNow - look.At > kGap)
        {
            Drop(aPlayer);
            if (look.At != Time{})
                NoteGame(aPlayer, aNow, "loading", "its last look was " + Seconds(aNow - look.At) + " before");
        }
        look.At = aNow;
        std::erase_if(look.Mends, [&](const Time acAt) { return aNow - acAt > std::chrono::seconds(10); });
    }

    // One difference in that look. The case, when it's time to do something about it (or, for those that are only written down, to do that)
    Case* Found(uint32_t aPlayer, uint32_t aId, Kind aKind, Odd aHow, Time aNow) noexcept
    {
        const auto cKey = std::make_tuple(aPlayer, aId, aKind);
        auto [it, isNew] = m_cases.try_emplace(cKey);
        Case& found = it->second;
        if (isNew)
        {
            found.What = aKind;
            found.Player = aPlayer;
            found.Id = aId;
            found.First = aNow;
        }
        found.How = aHow;
        found.Last = aNow;
        ++found.Looks;
        const Rule cRule = RuleOf(aKind, aHow);
        if (found.Looks < 2 || aNow - found.First < cRule.Lasts || aNow < found.Next)
            return nullptr;
        if (found.Cause.empty())
            FindCause(found);
        if (!cRule.IsMended)
        {
            found.Next = Time::max();
            return &found;
        }
        if (found.Tries >= kTries)
        {
            // Three times in vain. It rests, and then it may as well be tried again
            found.IsOpen = true;
            found.Tries = 0;
            found.Next = aNow + kRest;
            return &found;
        }
        auto& mends = m_looks[aPlayer].Mends;
        if (mends.size() >= kMostMends)
            return nullptr;
        mends.push_back(aNow);
        if (found.Mended == Time{})
            found.Mended = aNow;
        found.Next = aNow + kPause * (1 << found.Tries);
        ++found.Tries;
        return &found;
    }

    // The look is over: whatever it didn't show any more is gone
    std::vector<Case> End(uint32_t aPlayer, Time aNow) noexcept
    {
        std::vector<Case> gone;
        for (auto it = m_cases.lower_bound(std::make_tuple(aPlayer, 0u, Kind::kUnknown)); it != m_cases.end() && std::get<0>(it->first) == aPlayer;)
        {
            if (it->second.Last == aNow)
            {
                ++it;
                continue;
            }
            Case done = std::move(it->second);
            it = m_cases.erase(it);
            if (done.Cause.empty()) // never lasted long enough to be one
            {
                ++m_blinks;
                continue;
            }
            Count(done, aNow);
            gone.push_back(std::move(done));
        }
        return gone;
    }

    void Drop(uint32_t aPlayer) noexcept
    {
        std::erase_if(m_cases, [&](const auto& acEntry) { return std::get<0>(acEntry.first) == aPlayer; });
    }

    void Forget(uint32_t aPlayer) noexcept
    {
        Drop(aPlayer);
        m_looks.erase(aPlayer);
        m_games.erase(aPlayer);
    }
    void ForgetPerson(uint32_t aId) noexcept { m_people.erase(aId); }

    // Differences of that game that are being repaired in vain
    [[nodiscard]] uint32_t CountStuck(uint32_t aPlayer) const noexcept
    {
        uint32_t count = 0;
        for (const auto& [key, found] : m_cases)
            count += std::get<0>(key) == aPlayer && RuleOf(found.What, found.How).IsMended && (found.IsOpen || found.Tries > 1) ? 1 : 0;
        return count;
    }
    [[nodiscard]] const std::map<std::tuple<uint32_t, uint32_t, Kind>, Case>& GetCases() const noexcept { return m_cases; }

    // The same person with the same trouble again within ten minutes, for the third time: repairing it doesn't help
    [[nodiscard]] bool KeepsComing(uint32_t aId, Kind aKind, Time aNow) noexcept
    {
        auto& times = m_again[{aId, aKind}];
        std::erase_if(times, [&](const Time acAt) { return aNow - acAt > std::chrono::minutes(10); });
        times.push_back(aNow);
        return times.size() % 3 == 0;
    }

    struct Sum
    {
        uint32_t Times{}, Mended{}, Open{};
        std::deque<uint32_t> Took; // milliseconds, from when it could be seen
    };
    // Most frequent first
    [[nodiscard]] std::vector<std::string> Summary() const noexcept
    {
        std::vector<std::pair<std::string, const Sum*>> all;
        for (const auto& [name, sum] : m_sums)
            all.emplace_back(name, &sum);
        std::stable_sort(all.begin(), all.end(), [](const auto& acA, const auto& acB) { return acA.second->Times > acB.second->Times; });
        std::vector<std::string> lines;
        for (const auto& [name, pSum] : all)
        {
            std::vector<uint32_t> took(pSum->Took.begin(), pSum->Took.end());
            std::sort(took.begin(), took.end());
            char text[200];
            std::snprintf(
                text, sizeof(text), "%4u times %-28s repaired %u, open %u, middle %.1f s, longest %.1f s", pSum->Times, name.c_str(), pSum->Mended, pSum->Open,
                took.empty() ? 0. : took[took.size() / 2] / 1000., took.empty() ? 0. : took.back() / 1000.);
            lines.emplace_back(text);
        }
        return lines;
    }
    [[nodiscard]] uint32_t GetBlinks() const noexcept { return m_blinks; }

    static std::string Seconds(Clock::duration aTime) noexcept
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.1f s", std::chrono::duration<double>(aTime).count());
        return text;
    }
    static std::string Label(const Case& acCase) noexcept
    {
        std::string label = NameOf(acCase.What);
        if (acCase.What == Kind::kOdd)
            label += std::string(" ") + NameOf(acCase.How);
        return label;
    }

private:
    struct Look
    {
        Time At{};
        std::vector<Time> Mends;
    };

    // The last thing that happened to them, otherwise to the game that sees it
    void FindCause(Case& aCase) noexcept
    {
        std::vector<std::pair<const Happened*, bool>> all;
        const auto cCollect = [&](const auto& acBook, uint32_t aId, bool aIsGame)
        {
            const auto it = acBook.find(aId);
            if (it == acBook.end())
                return;
            for (const Happened& cOne : it->second)
            {
                // A second of play: a look only shows it afterwards
                if (cOne.At <= aCase.First + std::chrono::seconds(1) && aCase.First - cOne.At < kBefore)
                    all.emplace_back(&cOne, aIsGame);
            }
        };
        cCollect(m_people, aCase.Id, false);
        cCollect(m_games, aCase.Player, true);
        std::stable_sort(all.begin(), all.end(), [](const auto& acA, const auto& acB) { return acA.first->At > acB.first->At; });
        aCase.Cause = "nothing";
        const auto cPerson = std::find_if(all.begin(), all.end(), [](const auto& acOne) { return !acOne.second; });
        if (cPerson != all.end())
            aCase.Cause = cPerson->first->What;
        else if (!all.empty())
            aCase.Cause = "game " + all.front().first->What;
        for (const auto& [pOne, isGame] : all)
        {
            aCase.Before += (aCase.Before.empty() ? "" : "; ") + (isGame ? std::string("this game ") : std::string()) + pOne->What + " " + Seconds(aCase.First - pOne->At) + " before";
            if (!pOne->Text.empty())
                aCase.Before += " (" + pOne->Text + ")";
        }
    }

    void Count(const Case& acCase, Time aNow) noexcept
    {
        Sum& sum = m_sums[Label(acCase) + " after " + acCase.Cause];
        ++sum.Times;
        sum.Mended += acCase.Mended != Time{} && !acCase.IsOpen ? 1 : 0;
        sum.Took.push_back(static_cast<uint32_t>(std::chrono::duration_cast<Ms>(aNow - acCase.First).count()));
        if (sum.Took.size() > 500)
            sum.Took.pop_front();
    }

public:
    // It's open: counted at once, it may never end
    void CountOpen(const Case& acCase) noexcept { ++m_sums[Label(acCase) + " after " + acCase.Cause].Open; }

private:
    std::map<std::tuple<uint32_t, uint32_t, Kind>, Case> m_cases; // player, server id
    std::unordered_map<uint32_t, Look> m_looks;                   // by player
    std::unordered_map<uint32_t, std::deque<Happened>> m_people, m_games;
    std::map<std::pair<uint32_t, Kind>, std::vector<Time>> m_again;
    std::map<std::string, Sum> m_sums;
    uint32_t m_blinks{};
};
