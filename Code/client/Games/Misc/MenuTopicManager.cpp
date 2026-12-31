#include "MenuTopicManager.h"

#include <Events/DialogueEvent.h>
#include <Events/PlayerDialogueEvent.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Services/NpcTalkService.h>
#include <TESObjectREFR.h>
#include <World.h>

TP_THIS_FUNCTION(TPlayDialogueOption, bool, MenuTopicManager, int32_t aIndex);
static TPlayDialogueOption* RealPlayDialogueOption = nullptr;

namespace
{
// Data\TogetherTalk\*.txt, one answer a line: plugin, person (base number in that plugin), question, then
// file|milliseconds for each part. Only file names: the voices are the ones in the player's own game.
struct TalkAnswer
{
    std::string Plugin;
    uint32_t Base = 0;
    std::string Question;
    std::vector<std::pair<std::string, int>> Parts;
};

struct
{
    std::mutex Lock;
    const TalkAnswer* Answer = nullptr;
    uint32_t Speaker = 0;
    size_t Next = 0;
    std::chrono::steady_clock::time_point At;
    bool GameSpoke = false;
    std::string Ending = ".fuz"; // taken from the game's own lines as soon as one is heard
    bool EndingSeen = false;
} s_talk;

std::vector<TalkAnswer> LoadAnswers() noexcept
{
    std::vector<TalkAnswer> answers;
    std::error_code error;
    for (std::filesystem::directory_iterator it(std::filesystem::path("Data") / "TogetherTalk", error), end; !error && it != end; it.increment(error))
    {
        if (it->path().extension() != ".txt")
            continue;
        std::ifstream file(it->path());
        for (std::string line; std::getline(file, line);)
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            std::vector<std::string> fields;
            for (size_t start = 0; start <= line.size();)
            {
                const size_t tab = (std::min)(line.find('\t', start), line.size());
                fields.push_back(line.substr(start, tab - start));
                start = tab + 1;
            }
            if (fields.size() < 4)
                continue;
            TalkAnswer answer{fields[0], static_cast<uint32_t>(std::strtoul(fields[1].c_str(), nullptr, 16)), fields[2], {}};
            for (size_t i = 3; i < fields.size(); ++i)
            {
                const size_t bar = fields[i].find('|');
                answer.Parts.emplace_back(fields[i].substr(0, bar), bar == std::string::npos ? 4000 : std::atoi(fields[i].c_str() + bar + 1));
            }
            answers.push_back(std::move(answer));
        }
    }
    spdlog::info("Talk: {} answers of our own people", answers.size());
    return answers;
}

const TalkAnswer* FindAnswer(const TESObjectREFR* apSpeaker, const char* acpText) noexcept
{
    static const std::vector<TalkAnswer> s_answers = LoadAnswers();
    if (!apSpeaker->baseForm)
        return nullptr;
    for (const auto& answer : s_answers)
    {
        if (answer.Question != acpText)
            continue;
        const Mod* pMod = ModManager::Get()->GetByName(answer.Plugin.c_str());
        if (pMod && pMod->IsLoaded() && pMod->GetFormId(answer.Base) == apSpeaker->baseForm->formID)
            return &answer;
    }
    return nullptr;
}
} // namespace

void MenuTopicManager::NoteLine(uint32_t aActorId, const char* apName) noexcept
{
    std::lock_guard lock(s_talk.Lock);
    if (apName && !_strnicmp(apName, "data\\sound\\voice\\", 17) && !std::strstr(apName, "SkyrimTogether.esp"))
    {
        const std::string name = apName;
        if (name.size() > 4 && name[name.size() - 4] == '.')
        {
            s_talk.Ending = name.substr(name.size() - 4);
            if (!s_talk.EndingSeen)
                spdlog::info("Talk: the game names its voice files like {}", name);
            s_talk.EndingSeen = true;
        }
    }
    // The game saying our very sentence by itself (some it can): then ours stays quiet. Anything else it says doesn't count.
    if (s_talk.Answer && s_talk.Speaker == aActorId && apName)
    {
        const auto cLower = [](std::string aText)
        {
            std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return aText;
        };
        // a sentence's files end in _<its number>_<part>.xxx
        const std::string& first = s_talk.Answer->Parts.front().first;
        const size_t end = first.rfind('_');
        const size_t begin = end == std::string::npos || !end ? std::string::npos : first.rfind('_', end - 1);
        if (begin != std::string::npos && cLower(apName).find(cLower(first.substr(begin, end - begin + 1))) != std::string::npos)
            s_talk.GameSpoke = true;
    }
}

void MenuTopicManager::UpdateAnswers() noexcept
{
    std::string path;
    uint32_t speaker = 0;
    bool cIsFirst = false;
    {
        std::lock_guard lock(s_talk.Lock);
        if (!s_talk.Answer || std::chrono::steady_clock::now() < s_talk.At)
            return;
        if (s_talk.GameSpoke || s_talk.Next >= s_talk.Answer->Parts.size())
        {
            s_talk.Answer = nullptr;
            return;
        }
        cIsFirst = s_talk.Next == 0;
        const auto& part = s_talk.Answer->Parts[s_talk.Next++];
        path = part.first;
        if (path.size() > 4 && path[path.size() - 4] == '.')
            path.replace(path.size() - 4, 4, s_talk.Ending);
        s_talk.At = std::chrono::steady_clock::now() + std::chrono::milliseconds(part.second + 200);
        speaker = s_talk.Speaker;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(speaker));
    if (!pActor || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsInCombat())
    {
        std::lock_guard lock(s_talk.Lock);
        s_talk.Answer = nullptr;
        return;
    }
    if (cIsFirst)
        pActor->StopCurrentDialogue(true); // the greeting
    const float cPlayed = pActor->SpeakSound(path.c_str());
    World::Get().GetRunner().Trigger(DialogueEvent(pActor->formID, path.c_str(), 0, 0)); // the other players hear it too
    spdlog::info("Talk: {:X} answers with {} ({})", pActor->formID, path, cPlayed);
}

MenuTopicManager* MenuTopicManager::Get() noexcept
{
    POINTER_SKYRIMSE(MenuTopicManager*, s_singleton, 401099);
    return *s_singleton.Get();
}

bool MenuTopicManager::IsPlayerDialogueSpeaker(const TESObjectREFR* apSpeaker) noexcept
{
    if (!apSpeaker)
        return false;

    const auto* pManager = Get();
    // lastSpeaker survives menu closure; using it here would also capture
    // subsequent ambient speech from a remotely owned NPC.
    return pManager && pManager->IsCurrentSpeaker(apSpeaker->GetHandle());
}

bool TP_MAKE_THISCALL(HookPlayDialogueOption, MenuTopicManager, int32_t aIndex)
{
    if (apThis->pOptions)
    {
        int i = 0;
        const char* pText = nullptr;
        for (auto option : *apThis->pOptions)
        {
            if (i == aIndex)
            {
                pText = option->text;
                break;
            }
            i++;
        }

        const auto* pSpeaker = pText && apThis->speaker ? TESObjectREFR::GetByHandle(apThis->speaker.handle.iBits) : nullptr;
        if (pSpeaker && World::Get().ctx().at<NpcTalkService>().OnTopicPicked(pSpeaker->formID, pText))
            return false;

        if (pText != nullptr)
            World::Get().GetRunner().Trigger(PlayerDialogueEvent(pText));

        // Waits a moment: where the game does answer by itself, ours stays quiet
        if (const TalkAnswer* pAnswer = pSpeaker ? FindAnswer(pSpeaker, pText) : nullptr)
        {
            std::lock_guard lock(s_talk.Lock);
            s_talk.Answer = pAnswer;
            s_talk.Speaker = pSpeaker->formID;
            s_talk.Next = 0;
            s_talk.GameSpoke = false;
            s_talk.At = std::chrono::steady_clock::now() + std::chrono::milliseconds(700);
        }
    }

    return TiltedPhoques::ThisCall(RealPlayDialogueOption, apThis, aIndex);
}

void MenuTopicManager::Choose(int32_t aIndex, bool aTells) noexcept
{
    // As the dialogue menu's own click (51509): inside its lock, first the choice, then the guard's side of it
    using TGoesOn = void(MenuTopicManager*, bool, bool);
    POINTER_SKYRIMSE(TPlayDialogueOption, play, 35269);
    POINTER_SKYRIMSE(TGoesOn, goesOn, 35283);
    auto* pLock = reinterpret_cast<CRITICAL_SECTION*>(reinterpret_cast<uint8_t*>(this) + 0x40);
    EnterCriticalSection(pLock);
    if (aTells)
        TiltedPhoques::ThisCall(play.Get(), this, aIndex);
    else
        TiltedPhoques::ThisCall(RealPlayDialogueOption, this, aIndex);
    goesOn.Get()(this, false, false);
    LeaveCriticalSection(pLock);
}

void MenuTopicManager::SkipToPlea() noexcept
{
    constexpr uint32_t kMistake = 0x2A37F; // DGCrimeWantedTopic, "You're making a mistake..."
    constexpr auto kGreets = std::chrono::milliseconds(2200);
    static std::chrono::steady_clock::time_point s_since{};
    static bool s_isDone = false;
    auto* pThis = Get();
    if (!pThis || !pThis->menuOpen || !pThis->speaker || !pThis->pOptions)
    {
        s_since = {};
        s_isDone = false;
        return;
    }
    if (s_isDone)
        return;
    int32_t index = 0, at = -1;
    for (auto* pOption : *pThis->pOptions)
    {
        const auto* pTopic = pOption ? *reinterpret_cast<TESForm* const*>(reinterpret_cast<const uint8_t*>(pOption) + 0x50) : nullptr;
        if (pTopic && pTopic->formID == kMistake)
            at = index;
        ++index;
    }
    if (at < 0)
        return;
    const auto cNow = std::chrono::steady_clock::now();
    if (s_since == std::chrono::steady_clock::time_point{})
        s_since = cNow;
    if (cNow - s_since < kGreets)
        return;
    s_isDone = true;
    spdlog::info("A guard knows this player, on to what they plead (line {} of {})", at, index);
    pThis->Choose(at, false);
}

static TiltedPhoques::Initializer s_menuTopicHooks(
    []()
    {
        POINTER_SKYRIMSE(TPlayDialogueOption, s_playDialogueOption, 35269);

        RealPlayDialogueOption = s_playDialogueOption.Get();

        TP_HOOK(&RealPlayDialogueOption, HookPlayDialogueOption);
    });
