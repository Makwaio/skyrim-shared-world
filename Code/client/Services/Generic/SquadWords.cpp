#include <TiltedOnlinePCH.h>

#include <Services/SquadWords.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <initializer_list>
#include <utility>

namespace
{
using Words = std::vector<std::string>;

bool IsOneOf(const std::string& acWord, std::initializer_list<const char*> aWords) noexcept
{
    return std::any_of(aWords.begin(), aWords.end(), [&](const char* acpWord) { return acWord == acpWord; });
}

bool IsNumber(const std::string& acWord) noexcept
{
    return !acWord.empty() && acWord.size() < 3 && std::all_of(acWord.begin(), acWord.end(), [](char aLetter) { return aLetter >= '0' && aLetter <= '9'; });
}

std::string Join(const Words& acWords, size_t aFrom = 0, size_t aTo = SIZE_MAX) noexcept
{
    std::string text;
    for (size_t i = aFrom; i < std::min(aTo, acWords.size()); ++i)
        text += (text.empty() ? "" : " ") + acWords[i];
    return text;
}

// What a microphone makes of the words on the wheel
void Mend(std::string& aText) noexcept
{
    static constexpr std::pair<const char*, const char*> s_heard[] = {
        {"fallback", "fall back"}, {"re group", "regroup"}, {"townhall", "town hall"}, {"town hole", "town hall"}, {"town haul", "town hall"}, {"towns hall", "town hall"}, {"the townhall", "the town hall"},
        {"point be", "point b"}, {"point bee", "point b"}, {"point see", "point c"}, {"point sea", "point c"}, {"point dee", "point d"}, {"point hey", "point a"}, {"point eh", "point a"},
        {"capture points", "capture point"}, {"take points", "take point"}, {"recruits all", "recruit all"}, {"holdhere", "hold here"}, {"hold hear", "hold here"}, {"petrol", "patrol"}, {"follow, me", "follow me"},
        {"a dozen", "12"}, {"a couple of", "2"}, {"squad", "group"}, {"team", "group"}, {"groups", "group"}, {"a half", "half"}, {"one half", "half"}, {"a third", "third"}, {"one third", "third"}, {"the others", "the rest"}, {"others", "rest"}, {"everybody", "everyone"}};
    for (const auto& [cpHeard, cpMeant] : s_heard)
    {
        const std::string cHeard = " " + std::string(cpHeard) + " ", cMeant = " " + std::string(cpMeant) + " ";
        for (size_t at = aText.find(cHeard); at != std::string::npos; at = aText.find(cHeard, at + cMeant.size() - 1))
            aText.replace(at, cHeard.size(), cMeant);
    }
}

// "twenty five" and "ten" as digits, but not in "that one"
void Count(Words& aWords) noexcept
{
    static constexpr const char* s_ones[] = {"one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
    static constexpr const char* s_tens[] = {"twenty", "thirty", "forty", "fifty"};
    const auto cOnes = [](const std::string& acWord) {
        const auto it = std::find_if(std::begin(s_ones), std::end(s_ones), [&](const char* acpWord) { return acWord == acpWord; });
        return it == std::end(s_ones) ? 0 : static_cast<int>(it - std::begin(s_ones)) + 1;
    };
    for (size_t i = 0; i < aWords.size(); ++i)
    {
        if (aWords[i] == "one" && i && IsOneOf(aWords[i - 1], {"that", "this", "the", "no", "which"}))
            continue;
        int count = cOnes(aWords[i]);
        const auto cTens = std::find_if(std::begin(s_tens), std::end(s_tens), [&](const char* acpWord) { return aWords[i] == acpWord; });
        if (cTens != std::end(s_tens))
        {
            count = static_cast<int>(cTens - std::begin(s_tens)) * 10 + 20;
            if (const int cMore = i + 1 < aWords.size() ? cOnes(aWords[i + 1]) : 0; cMore && cMore < 10)
                count += cMore, aWords.erase(aWords.begin() + static_cast<std::ptrdiff_t>(i) + 1);
        }
        if (count)
            aWords[i] = std::to_string(count);
    }
}

struct Who
{
    std::string Said; // the way Obey reads it
    bool IsAll{}, IsShare{};
    uint32_t Count{};
    size_t Words{};   // so many of them were about that
};

// "group 2", "half of you", "10 of you", "the rest", "those with me", "everyone". Nothing when it doesn't start with anybody
Who ReadWho(const Words& acWords, size_t aFrom, size_t aMen, size_t aFree) noexcept
{
    Who who;
    size_t i = aFrom;
    const auto cAt = [&](size_t aAt) { return aAt < acWords.size() ? acWords[aAt] : std::string(); };
    const auto cSome = [&](size_t aCount) { who.Count = static_cast<uint32_t>(std::clamp<size_t>(aCount, 1, 99)), who.Said = std::to_string(who.Count) + " men"; };
    if (cAt(i) == "group" && IsNumber(cAt(i + 1)))
        who.Said = "group " + cAt(i + 1), i += 2;
    else if (cAt(i) == "half")
        cSome((aMen + 1) / 2), who.IsShare = true, ++i;
    else if (cAt(i) == "third")
        cSome((aMen + 2) / 3), who.IsShare = true, ++i;
    else if ((IsOneOf(cAt(i), {"those", "everyone", "men"}) && cAt(i + 1) == "with" && cAt(i + 2) == "me") || (cAt(i) == "the" && IsOneOf(cAt(i + 1), {"ones", "men"}) && cAt(i + 2) == "with" && cAt(i + 3) == "me"))
        cSome(aFree), i += cAt(i) == "the" ? 4 : 3;
    else
    {
        bool isRest = false, isSame = false;
        for (; i < acWords.size(); ++i)
        {
            const std::string cWord = cAt(i);
            if (IsNumber(cWord) && std::stoul(cWord))
                who.Count = static_cast<uint32_t>(std::stoul(cWord));
            else if (cWord == "rest")
                isRest = true;
            else if (cWord == "you" || cWord == "the")
            {
                // "the gate" and "you are" are about something else
                if (!IsNumber(cAt(i + 1)) && !IsOneOf(cAt(i + 1), {"rest", "men", "soldiers", "guards", "guys", "troops", "all", "lads", "boys"}) && (cWord == "the" || IsOneOf(cAt(i + 1), {"are", "re", "can", "should", "must", "need"})))
                    break;
                isSame = isSame || !who.Count;
            }
            else if (IsOneOf(cWord, {"all", "everyone"}))
                who.IsAll = true;
            else if (!IsOneOf(cWord, {"men", "soldiers", "guards", "guys", "troops", "lads", "boys", "fighters", "warriors", "units", "more", "of", "my"}))
                break;
        }
        if (i == aFrom || acWords[i - 1] == "of" || (i == aFrom + 1 && IsOneOf(acWords[aFrom], {"of", "more", "my"})))
            return {};
        who.Said = isRest ? "the rest" : who.Count ? (isSame ? "you " : "") + std::to_string(who.Count) + " men" : who.IsAll ? "all" : isSame ? "you" : "men";
        who.Words = i - aFrom;
        return who;
    }
    while (IsOneOf(cAt(i), {"of", "you", "men", "the", "my", "soldiers", "guys", "troops", "them", "us"}) && !(cAt(i) == "the" && !IsOneOf(cAt(i + 1), {"men", "soldiers", "guys", "troops"})))
        ++i;
    who.Words = i - aFrom;
    return who;
}

// What it says on the wheel, and what people say for it
std::string Command(const std::string& acWhat) noexcept
{
    const auto cIs = [&](std::initializer_list<const char*> aPhrases) { return IsOneOf(acWhat, aPhrases); };
    if (cIs({"take point", "take the point", "take a point", "take that point", "take this point", "take the next point", "take the nearest point", "take the closest point", "take capture point", "take the capture point", "take a capture point", "capture point", "capture the point", "capture a point", "capture the next point", "take the flag", "take a flag", "take their flag",
             "take that flag", "capture the flag", "capture a flag", "capture their flag"}))
        return "wheel take";
    if (cIs({"town hall", "the town hall", "to the town hall", "take town hall", "take the town hall", "take their town hall", "capture town hall", "capture the town hall", "attack the town hall", "storm the town hall", "take the hall", "take over the town hall"}))
        return "wheel hall";
    if (cIs({"attack", "attack them", "attack them all", "attack all of them", "attack the enemy", "attack the enemies", "attack those", "attack everyone", "kill them", "kill them all", "get them", "fight", "fight them", "engage", "engage them", "engage the enemy"}))
        return "wheel attack";
    if (cIs({"patrol", "patrol the town", "patrol the city", "patrol the village", "patrol the streets", "patrol town", "go on patrol", "go patrol"}))
        return "wheel patrol";
    if (cIs({"patrol here", "patrol around here", "patrol the area", "patrol this area"}))
        return "patrol";
    if (cIs({"defend", "defend here", "defend this", "defend this place", "defend this spot", "defend this position", "defend the area", "defend this area", "defend me", "protect me", "guard me", "guard this place", "guard this spot", "guard here"}))
        return "defend";
    if (cIs({"hold", "hold here", "hold on here", "hold this position", "hold the position", "hold that position", "hold your position", "hold position", "hold this place", "hold this spot", "hold your ground", "hold the ground", "stand your ground", "halt", "stay right here", "stand here"}))
        return "hold here";
    if (cIs({"stop fighting", "stop the fighting", "stop fighting them", "stop attacking", "stop attacking them", "stop your attack", "cease fire", "cease fighting", "stop the attack"}))
        return "stop fighting";
    if (cIs({"follow me", "follow", "come here", "come to me", "come along", "come on"}))
        return "follow me";
    if (cIs({"regroup", "regroup on me", "regroup here", "regroup with me", "regroup at me", "get back here", "gather", "gather here", "gather around me", "rally", "rally here", "rally to me", "rally on me"}))
        return "regroup";
    if (cIs({"fall back", "fall back to me", "fall back here", "pull back", "retreat"}))
        return "fall back";
    if (cIs({"dismiss", "dismissed", "dismiss them", "you are dismissed", "are dismissed", "you're dismissed", "go home", "leave"}))
        return "dismiss";
    return acWhat;
}

bool IsRecruiting(const std::string& acWhat, bool& aIsOne) noexcept
{
    aIsOne = IsOneOf(acWhat, {"recruit him", "recruit her", "recruit this one", "recruit that one", "recruit this man", "recruit that man", "accept him", "accept her", "accept this one", "accept that one", "take him in", "take her in"});
    return aIsOne || IsOneOf(acWhat, {"recruit", "recruit them", "recruit all of them", "recruit these", "recruit those", "recruit new", "recruit here", "recruit from here", "accept", "accept recruits", "accept the recruits", "accept new recruits", "accept the new recruits", "accept these recruits", "accept them", "take in", "take in recruits", "take in the recruits", "take in new recruits", "take in them",
                                          "take them in", "take recruits", "take the recruits", "take new recruits", "recruits", "new recruits"});
}

struct Part
{
    Words Said;
    std::string Lead; // what tied it to the one before: "", "and" or "then"
};
} // namespace

std::string SquadWords::Rewrite(const std::string& acText, size_t aMen, size_t aFree) noexcept
{
    std::vector<Part> parts(1);
    std::string clause = " ";
    const auto cSplit = [&]() {
        Mend(clause);
        Words words(1);
        for (const char cLetter : clause)
        {
            if (cLetter == ' ')
                words.emplace_back();
            else
                words.back() += cLetter;
        }
        words.erase(std::remove(words.begin(), words.end(), std::string()), words.end());
        Count(words);
        for (size_t i = 0; i < words.size(); ++i)
        {
            const std::string& word = words[i];
            const bool cIsAfter = word == "after" && i + 1 < words.size() && words[i + 1] == "that";
            if (word == "then" || word == "afterwards" || word == "after" || word == "and")
            {
                if (!parts.back().Said.empty())
                    parts.emplace_back();
                if (parts.back().Lead != "then")
                    parts.back().Lead = word == "and" ? "and" : "then";
                i += cIsAfter;
                continue;
            }
            parts.back().Said.push_back(word);
        }
        if (!parts.back().Said.empty())
            parts.emplace_back();
        clause = " ";
    };
    for (const char cLetter : acText)
    {
        if (cLetter == '.' || cLetter == ',' || cLetter == '!' || cLetter == '?' || cLetter == ';' || cLetter == ':')
            clause += ' ', cSplit();
        else if (cLetter == '-' || cLetter == '"' || cLetter == '\n' || cLetter == '\t')
            clause += ' ';
        else
            clause += static_cast<char>(std::tolower(static_cast<unsigned char>(cLetter)));
    }
    clause += ' ';
    cSplit();
    parts.pop_back();

    std::string all;
    std::string waiting, waitingLead; // "Group 2," and only then what
    bool isRecruiting = false;
    for (Part& part : parts)
    {
        Words& said = part.Said;
        // "okay men", "can you", "tell group 2 to", "I want ten men at"
        for (bool isDone = false; !isDone && !said.empty();)
        {
            isDone = true;
            if (IsOneOf(said[0], {"ok", "okay", "please", "now", "hey", "alright", "right", "so", "well", "just", "quick", "quickly", "listen"}) && said.size() > 1)
                said.erase(said.begin()), isDone = false;
            else if (said.size() > 2 && IsOneOf(said[0], {"can", "could", "will"}) && said[1] == "you")
                said.erase(said.begin(), said.begin() + 1), isDone = false;
            else if (said.size() > 3 && said[0] == "i" && IsOneOf(said[1], {"want", "need"}) && ReadWho(said, 2, aMen, aFree).Words)
                said.erase(said.begin(), said.begin() + 2), isDone = false;
            else if (said.size() > 2 && IsOneOf(said[0], {"send", "have", "let", "tell", "get", "order", "move"}) && ReadWho(said, 1, aMen, aFree).Words && !(said[0] == "get" && said[1] == "the"))
                said.erase(said.begin()), isDone = false;
        }
        while (said.size() > 1 && IsOneOf(said.back(), {"now", "please", "immediately", "quickly", "again"}))
            said.pop_back();

        Who who = ReadWho(said, 0, aMen, aFree);
        Words rest(said.begin() + static_cast<std::ptrdiff_t>(who.Words), said.end());
        if (who.Words && rest.empty())
        {
            if (!waiting.empty())
                all += waiting + ". ";
            waiting = who.Said, waitingLead = part.Lead;
            continue;
        }
        if (!who.Words && !waiting.empty())
            who.Said = waiting, who.Words = 1, part.Lead = waitingLead;
        waiting.clear();
        // "to hold here", "at point c"
        if (who.Words && rest.size() > 1 && IsOneOf(rest[0], {"to", "should", "must", "will", "go"}) && IsOneOf(rest[1], {"hold", "take", "attack", "defend", "patrol", "follow", "regroup", "fall", "stop", "capture", "guard", "go", "charge", "line", "retreat", "march", "protect", "storm", "come"}))
            rest.erase(rest.begin());
        if (who.Words && rest.size() > 1 && IsOneOf(rest[0], {"at", "on"}))
            rest[0] = "to", rest.insert(rest.begin(), "go");

        // "take point b with ten men", "recruit ten"
        for (size_t i = 1; i < rest.size() && !who.Words; ++i)
        {
            const bool cIsWith = IsOneOf(rest[i], {"with", "using"});
            if (!cIsWith && !(i == 1 && IsOneOf(rest[0], {"recruit", "accept", "dismiss"})) && !(i == 2 && rest[0] == "take" && rest[1] == "in"))
                continue;
            const Who cTail = ReadWho(rest, i + cIsWith, aMen, aFree);
            if (!cTail.Words || i + cIsWith + cTail.Words != rest.size())
                continue;
            who = cTail;
            rest.resize(i);
        }
        std::string what = Join(rest);
        if (bool isOne = false; IsRecruiting(what, isOne) && !who.IsShare)
        {
            isRecruiting = true;
            who.Said = isOne ? "" : who.Count ? std::to_string(who.Count) : "all";
            who.Words = 1;
            what = "join me";
        }
        else
            what = Command(what);
        // Somebody else is told something: that's at once, unless it's meant to be after
        all += (all.empty() ? "" : part.Lead == "then" || (part.Lead == "and" && !who.Words) ? " then " : ". ") + (who.Words && !who.Said.empty() ? who.Said + " " : "") + what;
    }
    if (!waiting.empty())
        all += (all.empty() ? "" : ". ") + waiting;
    return aMen || isRecruiting ? all : acText;
}
