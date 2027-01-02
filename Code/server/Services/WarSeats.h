#pragma once

// Who holds which seat at a side's War Table, which of its commanders would follow whom, and how a leader is thrown over.
// Nothing in here knows about War or the server: the War Table hands in what it needs, so this runs and is tested on its own.

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

struct WarSeats
{
    enum class Role : uint8_t
    {
        kCommander, // sworn, leads a platoon of their own
        kSecond,    // gives the troop orders
        kLeader,    // and war and peace, tribute, votes, gold, who is second
    };
    static constexpr size_t kSeconds = 2;

    struct Seat
    {
        std::string Leader; // an account. Empty: the side's own lord
        std::vector<std::string> Seconds;
    };
    struct Backing // of one commander of the war council, who stands at a place
    {
        std::string Leans;                     // whom they'd follow. Empty: the leader
        std::map<std::string, uint32_t> Tried; // by account: the day they were asked last
        std::set<std::string> Told;            // about whom they went to the leader
    };
    enum class Answer : uint8_t
    {
        kWon,
        kRefused,
        kNothing, // nothing was asked: already theirs, asked today, can't pay
    };
    struct Talk
    {
        Answer What{Answer::kNothing};
        std::string Why;
        bool IsTold{};
    };
    struct Plea
    {
        uint32_t Gold{};       // offered, taken only when they're won
        bool Battles{};        // "I have fought beside your men"
        bool Losses{};         // "look what we lost under your leader"
        bool Promise{};        // a promise of some kind
        bool Fought{};         // and whether it's true
        bool LostLately{};     // that too
        int Bond{};            // how well they like the player, -100 to 100
        uint32_t Day{};
        double Roll{}, Talks{}; // two numbers from 0 to 1
    };

    std::map<uint8_t, Seat> Seats;
    std::map<std::pair<uint8_t, std::string>, Backing> Council; // by side and place

    [[nodiscard]] static const char* NameOf(Role aRole) noexcept { return aRole == Role::kLeader ? "leader" : aRole == Role::kSecond ? "second" : "commander"; }

    // What one has to be for a word of "!war <word> ..". aDetail: what is asked in a letter or of a courier
    [[nodiscard]] static Role Needs(const std::string& acWord, const std::string& acDetail) noexcept
    {
        static const std::set<std::string> kAll{"home", "rally", "rule", "typing", "join", "leave", "sign", "bird", "map", "platoon", "board", "open", "shut", "captives", "market", "prisoner", "sway", "depose", "wish"};
        static const std::set<std::string> kLead{"tribute", "answer", "sendgold", "paytax", "relation", "askjoin", "treaty", "worldwar", "vote", "name", "stepdown", "keep"};
        if (kAll.contains(acWord))
            return Role::kCommander;
        if (kLead.contains(acWord))
            return Role::kLeader;
        if (acWord == "courier") // "courier help <side>" asks an ally to come, the rest is diplomacy
            return acDetail == "help" ? Role::kSecond : Role::kLeader;
        if (acWord == "message") // a letter that asks for soldiers or a meeting is war, the rest is diplomacy
            return acDetail == "defend" || acDetail == "attack" || acDetail == "meet" || acDetail == "again" ? Role::kSecond : Role::kLeader;
        return Role::kSecond;
    }

    [[nodiscard]] const std::string& LeaderOf(uint8_t aSide) const noexcept
    {
        static const std::string cNobody;
        const auto it = Seats.find(aSide);
        return it == Seats.end() ? cNobody : it->second.Leader;
    }
    [[nodiscard]] Role RoleOf(uint8_t aSide, const std::string& acAccount) const noexcept
    {
        const auto it = Seats.find(aSide);
        if (it == Seats.end() || acAccount.empty())
            return Role::kCommander;
        if (it->second.Leader == acAccount)
            return Role::kLeader;
        const auto& seconds = it->second.Seconds;
        return std::find(seconds.begin(), seconds.end(), acAccount) != seconds.end() ? Role::kSecond : Role::kCommander;
    }

    // The first player of a side sits beside its lord
    void Swear(uint8_t aSide, const std::string& acAccount) noexcept
    {
        Seat& seat = Seats[aSide];
        if (seat.Leader.empty() && seat.Seconds.empty())
            seat.Seconds.push_back(acAccount);
    }
    // They break their oath. A leader's seat goes to their first second, without one the lord sits again
    void Leave(uint8_t aSide, const std::string& acAccount) noexcept
    {
        Seat& seat = Seats[aSide];
        std::erase(seat.Seconds, acAccount);
        if (seat.Leader == acAccount)
        {
            seat.Leader.clear();
            if (!seat.Seconds.empty())
            {
                seat.Leader = seat.Seconds.front();
                seat.Seconds.erase(seat.Seconds.begin());
            }
        }
        for (auto& [key, backing] : Council)
        {
            if (key.first != aSide)
                continue;
            if (backing.Leans == acAccount)
                backing.Leans.clear();
            backing.Told.erase(acAccount);
        }
    }
    // The leader makes somebody second, or no longer
    bool Name(uint8_t aSide, const std::string& acBy, const std::string& acAccount, bool aIsOn, std::string& aWhyNot) noexcept
    {
        Seat& seat = Seats[aSide];
        if (seat.Leader != acBy || acBy.empty())
            return aWhyNot = "only the leader names a second", false;
        if (acAccount == acBy)
            return aWhyNot = "you lead us already", false;
        const bool cIs = std::find(seat.Seconds.begin(), seat.Seconds.end(), acAccount) != seat.Seconds.end();
        if (aIsOn == cIs)
            return aWhyNot = aIsOn ? "they are second already" : "they are no second", false;
        if (!aIsOn)
            std::erase(seat.Seconds, acAccount);
        else if (seat.Seconds.size() >= kSeconds)
            return aWhyNot = "there are two seconds already", false;
        else
            seat.Seconds.push_back(acAccount);
        return true;
    }

    // Somebody asks a commander of the council to side with them
    Talk Sway(uint8_t aSide, const std::string& acPlace, const std::string& acAccount, const Plea& acPlea) noexcept
    {
        Talk talk{};
        if (LeaderOf(aSide) == acAccount)
            return talk.Why = "you lead us already", talk;
        Backing& backing = Council[{aSide, acPlace}];
        if (backing.Leans == acAccount)
            return talk.Why = "I am with you already", talk;
        if (const auto it = backing.Tried.find(acAccount); it != backing.Tried.end() && it->second == acPlea.Day)
            return talk.Why = "you have asked me today already", talk;
        backing.Tried[acAccount] = acPlea.Day;

        double chance = 0.25 + std::clamp(acPlea.Bond, -100, 100) / 400.;
        const double cGold = std::min(0.30, acPlea.Gold * 0.30 / 2000.);
        chance += cGold;
        if (acPlea.Battles)
            chance += acPlea.Fought ? 0.25 : -0.10;
        if (acPlea.Losses)
            chance += acPlea.LostLately ? 0.20 : -0.05;
        if (acPlea.Promise)
            chance += 0.05;
        if (RoleOf(aSide, acAccount) == Role::kSecond)
            chance += 0.10;
        chance = std::clamp(chance, 0., 0.9);

        if (acPlea.Roll < chance)
        {
            talk.What = Answer::kWon;
            backing.Leans = acAccount;
            talk.Why = acPlea.Battles && acPlea.Fought ? "I have seen you fight beside my men"
                       : acPlea.Losses && acPlea.LostLately ? "what we lost under our leader weighs on me"
                       : cGold >= 0.15 ? "your gold is welcome"
                       : acPlea.Bond >= 40 ? "you have been good to me"
                                           : "I have had enough of our leader";
            return talk;
        }
        talk.What = Answer::kRefused;
        talk.IsTold = acPlea.Talks < (acPlea.Bond < -20 ? 0.6 : 0.35);
        if (talk.IsTold)
            backing.Told.insert(acAccount);
        talk.Why = acPlea.Battles && !acPlea.Fought ? "you have never fought beside my men"
                   : acPlea.Losses && !acPlea.LostLately ? "our leader has lost nothing lately"
                   : acPlea.Bond < -20 ? "I do not care for you"
                                       : "I hold with our leader";
        return talk;
    }

    // The leader wins a commander back, in person or with gold. aChance from 0 to 1, one try a day
    bool Keep(uint8_t aSide, const std::string& acPlace, const std::string& acBy, uint32_t aDay, double aChance, double aRoll, std::string& aWhyNot) noexcept
    {
        if (LeaderOf(aSide) != acBy || acBy.empty())
            return aWhyNot = "only the leader does that", false;
        const auto it = Council.find({aSide, acPlace});
        if (it == Council.end() || (it->second.Leans.empty() && it->second.Told.empty()))
            return aWhyNot = "they are loyal to you", false;
        Backing& backing = it->second;
        if (const auto tried = backing.Tried.find(acBy); tried != backing.Tried.end() && tried->second == aDay)
            return aWhyNot = "you spoke with them today already", false;
        backing.Tried[acBy] = aDay;
        if (aRoll >= aChance)
            return aWhyNot = "they keep their own counsel", false;
        backing.Leans.clear();
        backing.Told.clear();
        return true;
    }

    // Once a day: a lord who has heard of a plot wins one of the plotter's commanders back. The place, or nothing
    std::string LordHears(uint8_t aSide, double aRoll) noexcept
    {
        if (!LeaderOf(aSide).empty())
            return {};
        std::set<std::string> known;
        for (const auto& [key, backing] : Council)
        {
            if (key.first == aSide)
                known.insert(backing.Told.begin(), backing.Told.end());
        }
        if (known.empty() || aRoll >= 0.5)
            return {};
        for (auto& [key, backing] : Council)
        {
            if (key.first == aSide && known.contains(backing.Leans))
            {
                backing.Leans.clear();
                return key.second;
            }
        }
        return {};
    }

    [[nodiscard]] size_t Backers(uint8_t aSide, const std::string& acAccount, const std::vector<std::string>& acCouncil) const noexcept
    {
        return static_cast<size_t>(std::count_if(acCouncil.begin(), acCouncil.end(), [&](const std::string& acPlace) {
            const auto it = Council.find({aSide, acPlace});
            return it != Council.end() && !acAccount.empty() && it->second.Leans == acAccount;
        }));
    }
    // More than half of the council
    [[nodiscard]] bool CanDepose(uint8_t aSide, const std::string& acAccount, const std::vector<std::string>& acCouncil) const noexcept
    {
        return !acCouncil.empty() && LeaderOf(aSide) != acAccount && Backers(aSide, acAccount, acCouncil) * 2 > acCouncil.size();
    }
    // The seat changes hands. Gives back who sat there, nothing for the lord. Everybody's plots start over
    std::string Depose(uint8_t aSide, const std::string& acAccount) noexcept
    {
        Seat& seat = Seats[aSide];
        const std::string cOld = seat.Leader;
        seat.Leader = acAccount;
        std::erase(seat.Seconds, acAccount);
        std::erase_if(Council, [&](const auto& acEntry) { return acEntry.first.first == aSide; });
        return cOld;
    }

    // Lines for the War Table's file. A side is written by its name
    [[nodiscard]] std::string Save(const std::function<std::string(uint8_t)>& acKeyOf) const
    {
        std::string text;
        const auto cList = [](const auto& acNames) {
            std::string all;
            for (const std::string& name : acNames)
                all += (all.empty() ? "" : ",") + name;
            return all.empty() ? std::string("-") : all;
        };
        for (const auto& [side, seat] : Seats)
        {
            if (!seat.Leader.empty() || !seat.Seconds.empty())
                text += "seat " + acKeyOf(side) + " " + (seat.Leader.empty() ? "-" : seat.Leader) + " " + cList(seat.Seconds) + "\n";
        }
        for (const auto& [key, backing] : Council)
        {
            if (backing.Leans.empty() && backing.Told.empty() && backing.Tried.empty())
                continue;
            text += "back " + acKeyOf(key.first) + " " + key.second + " " + (backing.Leans.empty() ? "-" : backing.Leans) + " " + cList(backing.Told);
            for (const auto& [account, day] : backing.Tried)
                text += " " + account + " " + std::to_string(day);
            text += "\n";
        }
        return text;
    }
    // One of those lines. aSide: who it names, already looked up
    bool Load(const std::string& acLine, const std::function<int(const std::string&)>& acSideOf)
    {
        std::istringstream fields(acLine);
        std::string word, sideName;
        if (!(fields >> word >> sideName) || (word != "seat" && word != "back"))
            return false;
        const int cSide = acSideOf(sideName);
        if (cSide < 0)
            return true;
        const auto cNames = [](const std::string& acList) {
            std::vector<std::string> all;
            std::istringstream list(acList);
            for (std::string name; acList != "-" && std::getline(list, name, ',');)
                all.push_back(name);
            return all;
        };
        if (word == "seat")
        {
            std::string leader, seconds;
            if (!(fields >> leader >> seconds))
                return true;
            Seat& seat = Seats[static_cast<uint8_t>(cSide)];
            seat.Leader = leader == "-" ? std::string{} : leader;
            seat.Seconds = cNames(seconds);
            if (seat.Seconds.size() > kSeconds)
                seat.Seconds.resize(kSeconds);
            return true;
        }
        std::string place, leans, told;
        if (!(fields >> place >> leans >> told))
            return true;
        Backing& backing = Council[{static_cast<uint8_t>(cSide), place}];
        backing.Leans = leans == "-" ? std::string{} : leans;
        const auto cTold = cNames(told);
        backing.Told.insert(cTold.begin(), cTold.end());
        std::string account;
        for (uint32_t day = 0; fields >> account >> day;)
            backing.Tried[account] = day;
        return true;
    }
};
