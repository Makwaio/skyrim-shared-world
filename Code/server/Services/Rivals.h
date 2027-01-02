#pragma once

// Enemy commanders a player gets to know (2/1/2027 08:52): "They can slowly build a relationship with you, and have scripted dialogue
// when they meet you in battle that makes it feel more like a boss fight". What each of them has been through with each player, and what he
// calls out when they fight. Words and memory only: nothing of this touches how anybody fights. No game and no server in here

#include <algorithm>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

struct Rivals
{
    enum class Last : uint8_t // how their last fight ended
    {
        kNone,
        kLostToHim, // the player fell
        kBeatHim,
        kSparedHim, // down to his last strength, and left alive
        kFledHim,
        kDrawn,
        kTruce, // talked their way out of it
        kCount,
    };
    struct Record
    {
        std::string Name; // the number of a commander can be given again in another war, his name tells
        uint32_t Met{}, Talked{}, Drank{}, Fought{}, Spared{}, Beaten{}, Lost{}, Fled{}, Truces{};
        int Bond{}; // -100 to 100, his for the player
        Last Was{};
    };
    using Key = std::pair<uint32_t, std::string>; // War::Officer::Id and the player's account

    enum class Case : uint8_t
    {
        kFirst,
        kKnown, // talked before, never fought
        kFriend,
        kGrudge,
        kLostToHim,
        kBeatHim,
        kSparedHim,
        kFledHim,
        kAgain,
        kHalf,
        kHalfFriend,
        kHalfGrudge,
        kYields,
        kFalls,
        kFallsFriend,
        kFallsGrudge,
        kCount,
    };

    static constexpr int kFriendFrom = 25, kGrudgeFrom = -25, kMostByTalk = 40;

    [[nodiscard]] const Record* Find(uint32_t aOfficer, const std::string& acAccount, const std::string& acName) const noexcept
    {
        const auto it = m_records.find({aOfficer, acAccount});
        return it == m_records.end() || it->second.Name != acName ? nullptr : &it->second;
    }
    Record& Of(uint32_t aOfficer, const std::string& acAccount, const std::string& acName)
    {
        Record& record = m_records[{aOfficer, acAccount}];
        if (record.Name != acName)
        {
            record = {};
            record.Name = acName;
        }
        return record;
    }
    static void Feel(Record& aRecord, int aBy, int aMost = 100) noexcept
    {
        if (aBy < 0 || aRecord.Bond < aMost)
            aRecord.Bond = std::clamp(aRecord.Bond + aBy, -100, aBy < 0 ? 100 : aMost);
    }

    // How a fight begins, by what was before it
    [[nodiscard]] static Case Opening(const Record& acRecord) noexcept
    {
        if (acRecord.Bond >= kFriendFrom)
            return Case::kFriend;
        if (!acRecord.Fought)
            return acRecord.Talked || acRecord.Drank ? Case::kKnown : Case::kFirst;
        if (acRecord.Bond <= kGrudgeFrom && acRecord.Fought % 2 == 0) // every other time it's about the fight before
            return Case::kGrudge;
        switch (acRecord.Was)
        {
        case Last::kLostToHim: return Case::kLostToHim;
        case Last::kBeatHim: return Case::kBeatHim;
        case Last::kSparedHim: return Case::kSparedHim;
        case Last::kFledHim: return Case::kFledHim;
        default: return Case::kAgain;
        }
    }
    [[nodiscard]] static Case Half(const Record& acRecord) noexcept { return acRecord.Bond >= kFriendFrom ? Case::kHalfFriend : acRecord.Bond <= kGrudgeFrom ? Case::kHalfGrudge : Case::kHalf; }
    [[nodiscard]] static Case Falling(const Record& acRecord) noexcept { return acRecord.Bond >= kFriendFrom ? Case::kFallsFriend : acRecord.Bond <= kGrudgeFrom ? Case::kFallsGrudge : Case::kFalls; }

    // Never the same one twice in a row to the same player. '%' is the player's name
    std::string Say(Case aCase, const std::string& acAccount, const std::string& acPlayer, uint32_t aDice)
    {
        const auto& lines = Lines(aCase);
        const size_t cMany = lines.size();
        const auto it = m_lastLine.find({acAccount, aCase});
        const size_t cLine = it == m_lastLine.end() ? aDice % cMany : (it->second + 1 + aDice % (cMany - 1)) % cMany;
        m_lastLine[{acAccount, aCase}] = cLine;
        std::string text = lines[cLine];
        if (const auto cAt = text.find('%'); cAt != std::string::npos)
            text.replace(cAt, 1, acPlayer);
        return text;
    }

    // For the one who speaks for him: "they" is the player. No commas and no '|' in it
    [[nodiscard]] static std::string Words(const Record* apRecord, bool aIsAtWar)
    {
        std::string text = aIsAtWar ? "their side is at war with yours" : "their side is not at war with yours";
        if (!apRecord || (!apRecord->Met && !apRecord->Talked && !apRecord->Fought))
            return text + "; you have never met them before";
        const auto cAdd = [&](uint32_t aTimes, const char* acpWhat) {
            if (aTimes)
                text += std::string("; ") + acpWhat + (aTimes == 1 ? " once" : aTimes == 2 ? " twice" : " " + std::to_string(aTimes) + " times");
        };
        cAdd(apRecord->Met, "met them");
        cAdd(apRecord->Talked, "talked with them");
        cAdd(apRecord->Drank, "drank with them");
        cAdd(apRecord->Fought, "fought them");
        cAdd(apRecord->Lost, "you beat them");
        cAdd(apRecord->Beaten, "they beat you");
        cAdd(apRecord->Spared, "they spared your life");
        cAdd(apRecord->Fled, "they ran from you");
        cAdd(apRecord->Truces, "you two broke off a fight by talking");
        static constexpr const char* s_last[] = {"", "you won the last fight", "they won the last fight", "they let you live in the last fight", "they ran from the last fight", "the last fight was left open", "the last fight ended in a truce"};
        if (apRecord->Was != Last::kNone && apRecord->Was < Last::kCount)
            text += std::string("; ") + s_last[static_cast<size_t>(apRecord->Was)];
        text += apRecord->Bond >= 50 ? "; you call them a friend in spite of the war" : apRecord->Bond >= kFriendFrom ? "; you like them in spite of the war" : apRecord->Bond >= 10 ? "; you are warming to them" : apRecord->Bond <= -50 ? "; you hate them" : apRecord->Bond <= kGrudgeFrom ? "; you hold a grudge against them" : "";
        return text;
    }

    // Between two starts of the server. The name can have spaces, no account has a '|'
    [[nodiscard]] std::string Write(const std::function<std::string(uint32_t)>& acNameOf) const
    {
        std::string text;
        for (const auto& [key, one] : m_records)
        {
            if (acNameOf(key.first) != one.Name) // he has fallen
                continue;
            text += "rival " + std::to_string(key.first);
            for (const uint32_t cCount : {one.Met, one.Talked, one.Drank, one.Fought, one.Spared, one.Beaten, one.Lost, one.Fled, one.Truces})
                text += " " + std::to_string(cCount);
            text += " " + std::to_string(one.Bond) + " " + std::to_string(static_cast<uint32_t>(one.Was)) + " " + key.second + "|" + one.Name + "\n";
        }
        return text;
    }
    void Clear() noexcept { m_records.clear(); }
    bool Read(const std::string& acLine)
    {
        std::istringstream fields(acLine);
        std::string word, rest;
        uint32_t officer = 0, was = 0;
        Record one;
        if (!(fields >> word) || word != "rival" || !(fields >> officer >> one.Met >> one.Talked >> one.Drank >> one.Fought >> one.Spared >> one.Beaten >> one.Lost >> one.Fled >> one.Truces >> one.Bond >> was >> std::ws) || !std::getline(fields, rest))
            return false;
        const auto cBar = rest.find('|');
        if (!officer || cBar == std::string::npos || !cBar || cBar + 1 >= rest.size())
            return false;
        one.Name = rest.substr(cBar + 1);
        if (one.Name.back() == '\r')
            one.Name.pop_back();
        one.Bond = std::clamp(one.Bond, -100, 100);
        one.Was = was < static_cast<uint32_t>(Last::kCount) ? static_cast<Last>(was) : Last::kNone;
        m_records[{officer, rest.substr(0, cBar)}] = std::move(one);
        return true;
    }

    [[nodiscard]] static const std::vector<const char*>& Lines(Case aCase) noexcept
    {
        static const std::vector<const char*> s_lines[] = {
            // kFirst
            {"So you're the one they send. Remember my face, you won't see many after it!", "I don't know you, stranger. Let's see what you're worth!", "Nobody gets past me. You'll learn that now!", "Another one who wants a name for themselves. Come and try to take mine!", "You picked the wrong captain to walk up to!", "Leave this one to me! I want to see them fight!"},
            // kKnown
            {"We've talked, you and I. Now we do the other thing!", "%! I hoped it would be somebody else.", "You had good words for me once. Words are over now!", "I know that face. A pity where I see it!", "You should have stayed on the other end of a talk, %!", "So this is how we go on from there. Draw!"},
            // kFriend
            {"Of all people, you. I won't hold back, and don't you dare to either!", "%! Turn around, and I never saw you here!", "When this is over I drink to whoever of us is left!", "I like you, %. My orders don't!", "No hard feelings, friend. Let's make it a good one!", "I was hoping you'd be sick today, %. Well. Come on!"},
            // kGrudge
            {"You! I've been waiting for this, %!", "Out of my way, all of you! That one is mine!", "I remember everything you did. Today you pay for it!", "I had your name cut into my shield, %. Come closer and read it!", "I've slept badly since the last time. That ends here!", "No talk, no mercy. Not for you!"},
            // kLostToHim
            {"You again? I put you down once, I can do it twice!", "Didn't the last time hurt enough, %?", "Look who got up again! Lie down, it's easier!", "I thought I was done with you. I'll be thorough today!", "Same hands, same end. Come on then!", "You came back for more? I respect that. It won't help you!"},
            // kBeatHim
            {"You got the better of me once, %. I've trained for this day!", "I owe you for the last time!", "This time I know how you move!", "My men still talk about how you beat me. Let's give them something new!", "I still feel that last fight in my bones. Now it's your turn!", "Once was luck, %. Show me that it wasn't!"},
            // kSparedHim
            {"You let me live. I haven't forgotten it, but I have my orders!", "I owe you a life, %. Don't make me choose!", "You should have finished it back then!", "You held your hand once. I'm asking you: walk away!", "I'd rather pay you back in another way. Defend yourself!", "One mercy, %. I'll give it back if I can!"},
            // kFledHim
            {"Will you stay until the end today, %?", "There's the runner! Somebody stand behind them!", "Your back is all I know of you. Show me the front!", "No road out this time!", "You left before we were done. Let's go on from there!", "Tie your boots well, %. You'll want to run again!"},
            // kAgain
            {"We never finished this, %!", "We keep finding each other. One of us has to stop it!", "Here we are again. Today it gets an end!", "I know your tricks by now. Do you know mine?", "You're hard to get rid of, %. So am I!", "Once more, then. I was getting bored without you!"},
            // kHalf
            {"Is that all? I've only got warm!", "You're better than you look!", "Good. Good! Now I'm awake!", "I've had worse than that at breakfast!", "I'm still standing! Are you?", "Nobody has made me bleed like this in years!"},
            // kHalfFriend
            {"You've learned something, %! I'm almost proud!", "That one hurt, friend. Keep it up!", "Last chance to call it a draw!", "We could be sitting at a table now, you know!"},
            // kHalfGrudge
            {"I'll crawl after you if I have to!", "Bleeding only makes me angrier!", "Cut as much as you want. I'm taking you with me!", "You don't get to win this. Not you!"},
            // kYields
            {"Enough! My sword is yours. Leave my men alone!", "I'm done, %. Do what you have to.", "You have me. I won't beg for it.", "I give up. Tell them that I stood to the end!", "All right. All right! You win this one.", "Take me, then. I've nothing left to swing with."},
            // kFalls
            {"Well fought. Better you... than some farm boy...", "Hold the line... somebody hold the line...", "So that's... how it feels...", "Tell my people... I didn't run...", "Not here... not yet...", "You were... the better one..."},
            // kFallsFriend
            {"Good that it was you, %...", "Drink one for me... friend...", "No hard feelings... I said it...", "In another life... we'd have been on one side..."},
            // kFallsGrudge
            {"I'll wait for you... down there...", "Don't you dare... look so pleased...", "Somebody will... come for you...", "I still... hate you..."},
        };
        static_assert(sizeof(s_lines) / sizeof(s_lines[0]) == static_cast<size_t>(Case::kCount));
        return s_lines[static_cast<size_t>(aCase)];
    }

  private:
    std::map<Key, Record> m_records;
    std::map<std::pair<std::string, Case>, size_t> m_lastLine; // what this player heard last of each kind
};
