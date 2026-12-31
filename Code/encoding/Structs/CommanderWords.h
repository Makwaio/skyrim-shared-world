#pragma once

// What a player calls out to the commanders of their own side (31/12/2026 20:58): "commanders bring your armies with me",
// "commander 1 set your units to attack the gates". Both the game and the server read it, so neither the player's own men nor
// somebody next to them take it for themselves. No game and no server in here

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace CommanderWords
{
enum class What : uint8_t
{
    kNothing,
    kFollow, // along with whoever calls
    kStorm,  // a place, at its gate or not
    kFoes,   // who stands around there
    kStop,
    kHome,
    kGuard,
    kGo,
    kForm,
    kReport, // who is there
};

struct Call
{
    What Is{};
    bool IsAll{};              // "commanders". Neither that nor a number: the closest one
    bool IsGate{};
    std::vector<uint32_t> Who; // "commander 2", "commanders 1 and 3"
    std::string Rest;          // all of it behind that, in small letters with one space around every word: names are looked for in here
    std::string Form;          // line, box or staggered
};

namespace Detail
{
using Words = std::vector<std::string>;

inline bool Is(const std::string& acWord, std::initializer_list<const char*> aAny) noexcept
{
    return std::any_of(aAny.begin(), aAny.end(), [&](const char* acpOne) { return acWord == acpOne; });
}

inline Words Split(const std::string& acText)
{
    Words words(1);
    for (const char cLetter : acText)
    {
        const auto cByte = static_cast<unsigned char>(cLetter);
        if (std::isalnum(cByte) || cByte > 127)
            words.back() += static_cast<char>(std::tolower(cByte));
        else if (cLetter != '\'' && !words.back().empty())
            words.emplace_back();
    }
    if (words.back().empty())
        words.pop_back();
    return words;
}

// 1 for one, 2 for all of them
inline int Title(const std::string& acWord) noexcept
{
    return Is(acWord, {"commander", "comander", "captain", "officer"}) ? 1 : Is(acWord, {"commanders", "comanders", "captains", "officers"}) ? 2 : 0;
}

inline uint32_t Number(const std::string& acWord) noexcept
{
    static constexpr const char* s_words[] = {"one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten"};
    for (uint32_t i = 0; i < 10; ++i)
    {
        if (acWord == s_words[i])
            return i + 1;
    }
    if (acWord == "won")
        return 1;
    if (acWord == "too")
        return 2;
    const bool cIsDigits = !acWord.empty() && acWord.size() < 3 && std::all_of(acWord.begin(), acWord.end(), [](char aLetter) { return aLetter >= '0' && aLetter <= '9'; });
    return cIsDigits ? static_cast<uint32_t>(std::stoul(acWord)) : 0u;
}

inline bool Has(const std::string& acText, std::initializer_list<const char*> aAny) noexcept
{
    return std::any_of(aAny.begin(), aAny.end(), [&](const char* acpOne) { return acText.find(" " + std::string(acpOne) + " ") != std::string::npos; });
}

// The first thing they're told. "Stop and follow me" is about the second one
inline What Order(const std::string& acText) noexcept
{
    struct Phrase
    {
        const char* cpText;
        What Is;
    };
    static constexpr Phrase s_phrases[] = {
        {"stop attacking", What::kStop}, {"stop the attack", What::kStop}, {"stop your attack", What::kStop}, {"stop fighting", What::kStop}, {"stop following", What::kStop}, {"dont attack", What::kStop}, {"do not attack", What::kStop}, {"dont follow", What::kStop}, {"cease", What::kStop},
        {"stop", What::kStop}, {"halt", What::kStop}, {"hold", What::kStop}, {"wait", What::kStop}, {"stay", What::kStop}, {"stand down", What::kStop}, {"stand by", What::kStop}, {"stand your ground", What::kStop},
        {"fall back to me", What::kFollow}, {"retreat to me", What::kFollow}, {"pull back to me", What::kFollow}, {"back to me", What::kFollow},
        {"retreat", What::kHome}, {"fall back", What::kHome}, {"pull back", What::kHome}, {"go home", What::kHome}, {"return home", What::kHome}, {"back home", What::kHome}, {"to the barracks", What::kHome}, {"to your barracks", What::kHome}, {"dismissed", What::kHome},
        {"with me", What::kFollow}, {"follow", What::kFollow}, {"to me", What::kFollow}, {"on me", What::kFollow}, {"behind me", What::kFollow}, {"join me", What::kFollow}, {"at my side", What::kFollow}, {"to my side", What::kFollow}, {"my position", What::kFollow}, {"my path", What::kFollow}, {"my way", What::kFollow},
        {"my lead", What::kFollow}, {"come here", What::kFollow}, {"come along", What::kFollow}, {"over here", What::kFollow}, {"bring your", What::kFollow}, {"bring all", What::kFollow}, {"bring the", What::kFollow}, {"bring them", What::kFollow}, {"regroup", What::kFollow}, {"rally", What::kFollow}, {"gather", What::kFollow}, {"protect me", What::kFollow}, {"guard me", What::kFollow}, {"defend me", What::kFollow}, {"cover me", What::kFollow},
        {"attack", What::kStorm}, {"assault", What::kStorm}, {"storm", What::kStorm}, {"charge", What::kStorm}, {"break in", What::kStorm}, {"break into", What::kStorm}, {"break down", What::kStorm}, {"break through", What::kStorm}, {"break the", What::kStorm}, {"break open", What::kStorm}, {"smash", What::kStorm}, {"ram", What::kStorm}, {"batter", What::kStorm}, {"siege", What::kStorm}, {"besiege", What::kStorm},
        {"capture", What::kStorm}, {"take the city", What::kStorm}, {"take the town", What::kStorm}, {"take the gate", What::kStorm}, {"take the gates", What::kStorm}, {"take that", What::kStorm}, {"take this", What::kStorm}, {"take over", What::kStorm}, {"conquer", What::kStorm}, {"breach", What::kStorm}, {"invade", What::kStorm}, {"raid", What::kStorm}, {"hit", What::kStorm}, {"march on", What::kStorm}, {"open the gate", What::kStorm}, {"open the gates", What::kStorm}, {"go in", What::kStorm}, {"get in", What::kStorm}, {"go inside", What::kStorm}, {"to the gate", What::kStorm}, {"to the gates", What::kStorm}, {"at the gate", What::kStorm}, {"at the gates", What::kStorm}, {"for the gate", What::kStorm}, {"for the gates", What::kStorm},
        {"kill", What::kFoes}, {"fight", What::kFoes}, {"engage", What::kFoes}, {"get them", What::kFoes},
        {"guard", What::kGuard}, {"defend", What::kGuard}, {"protect", What::kGuard},
        {"form a line", What::kForm}, {"line up", What::kForm}, {"line formation", What::kForm}, {"in a line", What::kForm}, {"in line", What::kForm}, {"box formation", What::kForm}, {"form a box", What::kForm}, {"in a box", What::kForm}, {"spread out", What::kForm}, {"staggered", What::kForm},
        {"go to", What::kGo}, {"march to", What::kGo}, {"move to", What::kGo}, {"head to", What::kGo}, {"march for", What::kGo}, {"head for", What::kGo}, {"go towards", What::kGo}, {"march towards", What::kGo}, {"move towards", What::kGo}, {"advance", What::kGo}, {"advance to", What::kGo}, {"take", What::kStorm},
        {"report", What::kReport}, {"roll call", What::kReport}, {"sound off", What::kReport}, {"hear me", What::kReport}, {"call out", What::kReport}, {"count off", What::kReport}, {"who is here", What::kReport}, {"whos here", What::kReport}, {"who is there", What::kReport}, {"how many men", What::kReport}, {"how many", What::kReport}, {"status", What::kReport}};
    std::vector<What> all;
    for (size_t at = 0; at != std::string::npos && at + 1 < acText.size();)
    {
        const Phrase* pBest = nullptr;
        size_t longest = 0;
        for (const Phrase& phrase : s_phrases)
        {
            const std::string cSaid = " " + std::string(phrase.cpText) + " ";
            if (cSaid.size() > longest && acText.compare(at, cSaid.size(), cSaid) == 0)
                longest = cSaid.size(), pBest = &phrase;
        }
        if (pBest)
            all.push_back(pBest->Is), at += longest - 1;
        else
            at = acText.find(' ', at + 1);
    }
    if (all.empty())
        return What::kNothing;
    if (all.front() == What::kStop && all.size() > 1)
    {
        const auto cNext = std::find_if(all.begin(), all.end(), [](What aIs) { return aIs != What::kStop; });
        if (cNext != all.end() && *cNext != What::kReport && !Has(acText, {"until", "till", "before", "while", "unless", "there", "here"}))
            return *cNext;
    }
    return all.front();
}
} // namespace Detail

// One for everybody who is spoken to: "commander 1 attack the gates, commander 2 hold here". Empty: it's for nobody of them
inline std::vector<Call> Read(const std::string& acText)
{
    using namespace Detail;
    const Words cWords = Split(acText);
    std::vector<Call> calls;
    // Talking about a commander isn't talking to him: before the word there's nothing but "hey" and "all of you"
    const auto cIsLead = [](const std::string& acWord) {
        return Is(acWord, {"all", "my", "our", "hey", "ok", "okay", "now", "listen", "listen", "up", "you", "to", "both", "and", "please", "tell", "have", "ask", "get", "let", "i", "want", "need", "alright", "right", "so", "well", "of", "calling", "attention", "every", "each", "order", "then", "oi", "yo", "also", "the", "other"});
    };
    size_t i = 0;
    while (i < cWords.size() && !Title(cWords[i]))
    {
        if (!cIsLead(cWords[i]) || i > 6)
            return calls;
        ++i;
    }
    while (i < cWords.size())
    {
        Call call{};
        const int cTitle = Title(cWords[i++]);
        const auto cIsNext = [&](size_t aAt) { return aAt < cWords.size() ? Number(cWords[aAt]) : 0u; };
        if (i < cWords.size() && Is(cWords[i], {"number", "no"}) && cIsNext(i + 1))
            ++i;
        // "to" and "for" are numbers only as digits: "commander to me" isn't the second one
        while (cIsNext(i))
        {
            call.Who.push_back(cIsNext(i++));
            while (i < cWords.size() && ((cWords[i] == "and" && (cIsNext(i + 1) || (i + 2 < cWords.size() && Title(cWords[i + 1]) == 1 && cIsNext(i + 2)))) || (Title(cWords[i]) == 1 && cIsNext(i + 1) && cWords[i - 1] == "and")))
                ++i;
        }
        call.IsAll = cTitle == 2 && call.Who.empty();
        call.Rest = " ";
        // Up to the next one who is called, "and" and "tell" before him belong to him
        size_t end = i;
        while (end < cWords.size() && !Title(cWords[end]))
            ++end;
        // "commander 1 attack with the other commanders" is still for the first
        if (end < cWords.size() && end > i && Is(cWords[end - 1], {"other", "with", "the", "your", "enemy", "their"}))
        {
            ++end;
            while (end < cWords.size() && !Title(cWords[end]))
                ++end;
        }
        for (size_t at = i; at < end; ++at)
            call.Rest += cWords[at] + " ";
        i = end;
        call.Is = Order(call.Rest);
        call.IsGate = Has(call.Rest, {"gate", "gates", "door", "doors", "wall", "walls"});
        if (call.Is == What::kStorm && !call.IsGate && Has(call.Rest, {"them", "enemy", "enemies", "those", "soldiers", "army", "guards", "everyone", "everybody", "him", "patrol"}) && !Has(call.Rest, {"city", "town", "village", "castle", "fort", "in", "inside", "into"}))
            call.Is = What::kFoes;
        if (call.Is == What::kFoes && (call.IsGate || Has(call.Rest, {"your way in", "their way in"})))
            call.Is = What::kStorm;
        if (call.Is == What::kForm)
            call.Form = Has(call.Rest, {"box"}) ? "box" : Has(call.Rest, {"spread out", "staggered"}) ? "staggered" : "line";
        calls.push_back(std::move(call));
    }
    // "Commander 1 and commander 2, follow me": what is said last goes for those before as well
    for (size_t at = calls.size(); at-- > 1;)
    {
        if (calls[at - 1].Is == What::kNothing && std::count(calls[at - 1].Rest.begin(), calls[at - 1].Rest.end(), ' ') < 4)
        {
            const auto cWho = calls[at - 1].Who;
            const bool cIsAll = calls[at - 1].IsAll;
            calls[at - 1] = calls[at];
            calls[at - 1].Who = cWho, calls[at - 1].IsAll = cIsAll;
        }
    }
    calls.erase(std::remove_if(calls.begin(), calls.end(), [](const Call& acOne) { return acOne.Is == What::kNothing; }), calls.end());
    return calls;
}
} // namespace CommanderWords
