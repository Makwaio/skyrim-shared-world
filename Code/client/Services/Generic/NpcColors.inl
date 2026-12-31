// Enemy colors (31/12/2026 16:44: "Wearing enemy faction gear is recognized and you're treated as suspicious and they'll eventually go hostile", for
// "all military ai"). Guards, soldiers, patrols and commanders who see this player in the clothes of a side theirs is at war with look, come closer and say
// twice that they have to come off. Whoever keeps them on is their enemy. Clothes of a side they have no quarrel with are fine, and so is this
// player's own side and its friends: they know who it is. Each game does this for its own player, the server makes the enemy of it (SeeThreats).
// The words are in the helper (npccolors.py). Included by NpcTalkService.cpp.
namespace
{
struct Cloth
{
    uint8_t Whose{}, Covers{}; // a side, or from 0x80 on a city whose guards wear it
    const char* cpPlugin{};
    uint32_t Id{};
};
constexpr Cloth s_cloths[] = {
#include "ColorList.inl"
};
constexpr float kColorsSeen = 1800.f, kColorsClose = 700.f, kColorsLeft = 2600.f;
constexpr int kColorsCount = 2;                                           // boots alone are nobody's uniform
constexpr float kColorsAsk = 3.f, kColorsAgain = 15.f, kColorsFoe = 28.f; // seconds in plain sight in most of a uniform

struct Colors
{
    uint32_t Front{};               // who talks to them
    uint8_t Side{}, Whose{}, Now{}; // 0 nobody said a word, 1 asked, 2 asked again, 3 enemy
    float Wary{};
    std::chrono::steady_clock::time_point Said{}, SeenAt{}, ToldAt{}, Off{};
};
Colors s_colors;
std::map<uint8_t, int> s_wears; // whose, and how much of it
} // namespace

const std::map<uint8_t, int>& NpcTalkService::WornColors() noexcept
{
    static const std::unordered_map<uint32_t, const Cloth*> s_forms = [] {
        std::unordered_map<uint32_t, const Cloth*> forms;
        std::map<std::string, const Mod*> mods;
        for (const Cloth& cloth : s_cloths)
        {
            const auto [it, isNew] = mods.try_emplace(cloth.cpPlugin, nullptr);
            if (isNew)
                it->second = ModManager::Get()->GetByName(cloth.cpPlugin);
            if (it->second && it->second->IsLoaded())
                forms.emplace(it->second->GetFormId(cloth.Id), &cloth);
        }
        return forms;
    }();
    static Clock::time_point s_next{};
    if (const auto cNow = Clock::now(); cNow >= s_next)
    {
        s_next = cNow + 1500ms;
        s_wears.clear();
        const auto cWorn = PlayerCharacter::Get()->GetWornArmor();
        for (const auto& entry : cWorn.Entries)
        {
            if (const auto it = s_forms.find(m_world.GetModSystem().GetGameId(entry.BaseId)); it != s_forms.end())
                s_wears[it->second->Whose] += it->second->Covers;
        }
    }
    return s_wears;
}

void NpcTalkService::EndColors(const char* acpWhy) noexcept
{
    if (Actor* pMan = s_colors.Front ? GetNpc(s_colors.Front) : nullptr; pMan && pMan->GetNiNode() && pMan->GetExtension())
    {
        LookAt(pMan, nullptr);
        if (!pMan->GetExtension()->IsRemote() && !pMan->IsInCombat())
            ::LetGo(pMan);
    }
    if (s_colors.Now)
        spdlog::info("Colors: {:X} is done with this player, {}", s_colors.Front, acpWhy);
    s_colors.Front = 0;
    s_colors.Now = 0;
    s_colors.Off = {};
}

void NpcTalkService::UpdateColors() noexcept
{
    static Clock::time_point s_next{}, s_last{};
    const auto cNow = Clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 400ms;
    const float cTime = std::min(std::chrono::duration<float>(cNow - std::exchange(s_last, cNow)).count(), 1.f);
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || SharedCharacter::IsLoadingScreenUp() || pMe->IsDead() || ShackleService::IsBound(0x14))
    {
        if (s_colors.Front || s_colors.Now)
            EndColors("not now");
        s_colors.Wary = 0.f;
        return;
    }
    const auto& cWears = WornColors();
    const bool cIsPlain = std::none_of(cWears.begin(), cWears.end(), [](const auto& acOne) { return acOne.second >= kColorsCount; });
    if (cIsPlain && !s_colors.Front && !s_colors.Now && s_colors.Wary <= 0.f)
        return;

    // Everybody who minds, the closest first
    std::vector<BattleService::Minds> minds;
    if (!cIsPlain)
        minds = m_world.ctx().at<BattleService>().WhoMinds(pMe, cWears, kColorsCount, Native<bool>("IsSneaking", false, pMe) ? kColorsSeen / 2.f : kColorsSeen);
    const BattleService::Minds* pSees = nullptr;
    int looked = 0;
    for (const auto& one : minds)
    {
        if (IsKid(one.pMan) || IsAsleep(one.pMan) || (s_colors.Now && one.Side != s_colors.Side))
            continue;
        if (++looked > 6)
            break;
        if (Native<bool>("HasLOS", false, one.pMan, static_cast<TESObjectREFR*>(pMe)))
        {
            pSees = &one;
            break;
        }
    }
    if (pSees)
    {
        const float cCovers = static_cast<float>(cWears.at(pSees->Cloth));
        s_colors.Wary = std::min(s_colors.Wary + cTime * std::clamp(cCovers / 5.f, 0.4f, 1.f) * (Distance(pSees->pMan, pMe) < kColorsClose ? 1.f : 0.5f), kColorsFoe + 5.f);
        s_colors.SeenAt = cNow;
        s_colors.Side = pSees->Side;
        s_colors.Whose = pSees->Whose;
    }
    else
        s_colors.Wary = std::max(0.f, s_colors.Wary - cTime * 0.4f); // they remember it for a while

    const char* cpWhose = BattleSide::All()[s_colors.Whose].cpKey;
    const auto cTell = [&](Actor* apMan, const char* acpWhat) { return Tell(apMan, fmt::format("colors:{} {} {}", acpWhat, s_colors.Side, cpWhose), true); };
    if (s_colors.Now == 3)
    {
        // Their enemy for as long as they see it. The server forgets it a while after this game stops saying so
        if (pSees && cNow - s_colors.ToldAt > 8s && cTell(pSees->pMan, "still"))
            s_colors.ToldAt = cNow;
        if (cNow - s_colors.SeenAt > 20s)
        {
            EndColors("they lost sight of it");
            s_colors.Wary = std::min(s_colors.Wary, kColorsAgain);
        }
        return;
    }
    Actor* pFront = s_colors.Front ? GetNpc(s_colors.Front) : nullptr;
    if (s_colors.Front && (!pFront || pFront->IsDead() || !pFront->GetNiNode() || !pFront->GetExtension() || pFront->IsInCombat()))
    {
        const uint8_t cWas = s_colors.Now;
        EndColors("somebody is gone");
        s_colors.Now = cWas; // the next one goes on from there
        pFront = nullptr;
    }
    if (pFront)
    {
        if (cIsPlain)
        {
            if (s_colors.Off == Clock::time_point{})
                s_colors.Off = cNow;
            if (cNow - s_colors.Off < 1500ms)
                return;
            cTell(pFront, "good");
            EndColors("the clothes are off");
            s_colors.Wary = kColorsAsk; // on again: they don't wait that long a second time
            return;
        }
        s_colors.Off = {};
        if (Distance(pFront, pMe) > kColorsLeft || cNow - s_colors.SeenAt > 15s)
        {
            cTell(pFront, "left");
            return EndColors("this player left");
        }
    }
    if (!pSees)
    {
        if (!pFront && s_colors.Wary <= 0.f)
            s_colors.Now = 0;
        return;
    }
    if (!pFront)
    {
        const auto it = m_speakers.find(pSees->pMan->formID);
        const bool cIsBusy = (it != m_speakers.end() && cNow < it->second.Until) || IsWithSteel(pSees->pMan->formID) || pSees->pMan->IsInCombat();
        if (s_colors.Wary < kColorsAsk || cIsBusy || pMe->IsInCombat() || m_steel.Front || cNow - s_colors.Said < 3s || IsMenuOpen())
            return;
        s_colors.Said = cNow; // also when it doesn't work, or it's tried again all the time
        if (!cTell(pSees->pMan, s_colors.Now >= 2 ? "warn 2" : "warn 1"))
            return;
        pFront = pSees->pMan;
        s_colors.Front = pFront->formID;
        s_colors.Now = std::max<uint8_t>(s_colors.Now, 1);
        spdlog::info("Colors: {:X} of the {} sees this player in clothes of the {}, {} pieces' worth, {:.0f} away", pFront->formID, BattleSide::All()[s_colors.Side].cpKey, cpWhose, cWears.at(pSees->Cloth), Distance(pFront, pMe));
    }
    LookAt(pFront, pMe);
    if (IsMenuOpen()) // they may be changing right now
    {
        s_colors.Wary = std::min(s_colors.Wary, s_colors.Now == 1 ? kColorsAgain - 1.f : kColorsFoe - 4.f);
        return;
    }
    m_world.ctx().at<OwnCrimesService>().OnHired(pFront->formID); // so this game gets them
    if (!pFront->GetExtension()->IsRemote())
        m_colorsWalk = pFront->formID; // SteerColors
    if (s_colors.Now == 1 && s_colors.Wary >= kColorsAgain && cNow - s_colors.Said > 7s)
    {
        s_colors.Said = cNow;
        if (cTell(pFront, "warn 2"))
        {
            s_colors.Now = 2;
            spdlog::info("Colors: {:X} says it for the last time", pFront->formID);
        }
    }
    else if (s_colors.Now == 2 && s_colors.Wary >= kColorsFoe && cNow - s_colors.Said > 8s)
    {
        s_colors.Said = cNow;
        if (cTell(pFront, "foe"))
        {
            spdlog::info("Colors: the {} take this player for one of the {}", BattleSide::All()[s_colors.Side].cpKey, cpWhose);
            EndColors("they go for them");
            s_colors.Now = 3;
            s_colors.ToldAt = cNow;
        }
    }
}

// They come closer, but not into this player's face. Several times a second, or they stop on the way
void NpcTalkService::SteerColors() noexcept
{
    static Clock::time_point s_next{};
    const auto cNow = Clock::now();
    if (!m_colorsWalk || cNow < s_next)
        return;
    s_next = cNow + 200ms;
    Actor* pFront = m_colorsWalk == s_colors.Front && s_colors.Now && s_colors.Now < 3 ? GetNpc(m_colorsWalk) : nullptr;
    if (!pFront || !pFront->GetNiNode() || !pFront->GetExtension() || pFront->GetExtension()->IsRemote() || pFront->IsInCombat() || cNow - s_colors.SeenAt > 5s)
    {
        m_colorsWalk = 0;
        return;
    }
    WalkTo(pFront, PlayerCharacter::Get(), 240.f, 500.f);
}
