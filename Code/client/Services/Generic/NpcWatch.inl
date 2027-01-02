// Part of NpcTalkService.cpp, behind the others: what the watcher (NpcWatchService) has to know of talks, errands and villagers and may do
// about them, and what goes to the helper only for somebody's memory (2/1/2027): "said:" what they said outside of a talk, "watched:"
// what was put right, "refused:" what this game couldn't let them do

namespace
{
constexpr auto kNotesApart = 600ms;
constexpr size_t kMostNotes = 40, kLongestNote = 420;
constexpr auto kSaysAgain = 10min;  // a guard's greeting, word for word
constexpr float kOverheard = 1500.f; // somebody was there to hear it

struct Ambient
{
    uint32_t FormId{};
    std::string Text;
};
std::vector<Ambient> s_ambient; // under s_hushLock

// In a list of traits a comma ends the trait, and a bar is for the helper
std::string NoCommas(std::string aText) noexcept
{
    std::replace_if(aText.begin(), aText.end(), [](unsigned char c) { return c < 32 || c == ',' || c == '|'; }, ' ');
    return aText;
}
} // namespace

bool NpcTalkService::IsWatching() noexcept
{
    return s_moreParts & NotifyNpcsAway::kWatcher;
}

NpcTalkService::Errand NpcTalkService::ErrandOf(Actor* apActor) const noexcept
{
    Errand errand{};
    const uint32_t cId = apActor->formID;
    errand.IsTalking = m_speakers.count(cId) != 0 || m_menuSpeaker == cId || s_inTalkMenu == cId || m_awake.count(cId) != 0 || (m_lastListener == cId && Clock::now() - m_lastTalk < 15s);
    if (const auto it = s_steered.find(cId); it != s_steered.end())
    {
        errand.IsSteered = true;
        errand.Rank = it->second.Rank;
    }
    errand.IsFreed = s_hangs.count(cId) != 0;
    errand.IsOnDuty = m_question.FormId == cId || m_creditor.FormId == cId || m_colorsWalk == cId || IsWithSteel(cId);
    errand.IsAtPeace = IsInFistfight(cId) || m_listening.count(cId) != 0 || m_peace.count(cId) != 0;
    errand.MayDraw = m_toldToDraw.count(cId) != 0;
    errand.IsHiding = s_hiding.count(cId) != 0;
    errand.HasFolkOrder = HasFolkOrder(cId);
    if (errand.IsHiding)
        errand.Where = "the refuge of your town";
    else if (const auto cFolk = s_folk.find(cId); cFolk != s_folk.end())
    {
        const FolkRole& role = cFolk->second;
        const bool cIsIn = role.Where == NotifyGates::kFolkIn;
        const auto& cMiddle = BattleGround::Of(role.Where).Middle;
        const bool cIsThere = cIsIn ? !IsOutside(apActor) : IsOutside(apActor) && std::hypot(apActor->position.x - static_cast<float>(cMiddle.X), apActor->position.y - static_cast<float>(cMiddle.Y)) < 5000.f;
        errand.HasGoal = role.IsTold && !cIsThere;
        const char* const cpName = cIsIn || !BattleGround::Has(role.Where) ? nullptr : BattleGround::Of(role.Where).cpName;
        errand.Where = cIsIn ? "your house" : cpName ? cpName : "where you were sent";
    }
    else if (const auto cSingle = s_singles.find(cId); cSingle != s_singles.end())
    {
        using Man = NotifyGates::Man;
        const FolkSingle& single = cSingle->second;
        errand.HasGoal = single.IsTold && !single.IsDone && single.There == Clock::time_point{} && single.Is.Does != Man::kFollows && (single.Is.Does != Man::kHouse || IsOutside(apActor));
        errand.Where = single.Is.Does == Man::kHouse ? "the house you were sent to" : "where you were sent";
    }
    return errand;
}

bool NpcTalkService::FreeNow(Actor* apActor) noexcept
{
    const uint32_t cId = apActor->formID;
    if (!s_freesHangs || s_steered.count(cId) || !apActor->GetNiNode())
        return false;
    if (s_hangs.count(cId)) // being helped already
        return true;
    const NavPath::Finder cFinder(MeshesAround());
    const float cSide = cId % 2 ? 1.f : -1.f;
    NavPath::Point to;
    if (!FindHangPlace(cFinder, apActor, apActor->rotation.z, {2.4f * cSide, -2.4f * cSide, 3.14f, 1.6f * cSide, -1.6f * cSide}, {130.f, 80.f}, 400.f, to))
        return false;
    const auto cNow = Clock::now();
    Hang hang{};
    hang.Since = cNow;
    hang.From = apActor->position;
    hang.Heading = apActor->rotation.z;
    hang.Step = 2; // the step aside. UpdateHangs walks them there and goes on from it
    hang.To = to;
    hang.IsSteered = true;
    hang.Until = cNow + kHangSteer / 2;
    s_hangs[cId] = hang;
    return true;
}

bool NpcTalkService::GoesOn(Actor* apActor) noexcept
{
    const uint32_t cId = apActor->formID;
    if (const auto it = s_folk.find(cId); it != s_folk.end())
    {
        it->second.IsTold = false; // UpdateFolk says it again
        it->second.Next = {};
        return true;
    }
    if (const auto it = s_singles.find(cId); it != s_singles.end() && !it->second.IsDone)
    {
        it->second.IsTold = false;
        it->second.Stood = 0;
        return true;
    }
    return false;
}

void NpcTalkService::EndErrand(Actor* apActor) noexcept
{
    const uint32_t cId = apActor->formID;
    const PlayerCharacter* const pMe = PlayerCharacter::Get();
    constexpr const char* kWhy = "you are under orders and may not leave for that";
    if (const auto it = m_plans.find(cId); it != m_plans.end())
    {
        if (Actor* pCalled = it->second.Called ? GetNpc(it->second.Called) : nullptr; pCalled && pCalled->GetNiNode() && pCalled->GetExtension() && !pCalled->GetExtension()->IsRemote())
            LetGo(pCalled);
        const bool cIsForMe = it->second.IsForMe;
        m_plans.erase(it);
        if (cIsForMe)
            Refused(apActor, pMe, "plan", kWhy);
    }
    if (const auto it = m_leading.find(cId); it != m_leading.end())
    {
        const bool cIsForMe = it->second.IsForMe;
        m_leading.erase(it);
        if (cIsForMe)
            Refused(apActor, pMe, "lead", kWhy);
    }
    m_picking.erase(cId);
    EndSeat(apActor);
    EndShelter(cId, false);
    m_working.erase(cId);
    m_bodyWays.erase(cId);
    if (!apActor->GetNiNode())
        return;
    LetGo(apActor);
    if (!apActor->IsInCombat())
        NativeVoid("EvaluatePackage", apActor);
}

void NpcTalkService::Watched(uint32_t aFormId, const std::string& acWhat) noexcept
{
    if (!(s_moreParts & NotifyNpcsAway::kWatcher) || acWhat.empty())
        return;
    if (m_notes.size() >= kMostNotes)
        m_notes.pop_front();
    m_notes.push_back({aFormId, "watched:" + acWhat.substr(0, kLongestNote), false});
}

void NpcTalkService::Refused(Actor* apActor, const Actor* apPlayer, const std::string& acAction, const char* acpWhy) noexcept
{
    const std::string cWhat = DidWord(acAction);
    spdlog::info("{:X} can't do it: {}, {}", apActor->formID, cWhat, acpWhy);
    if (apPlayer != PlayerCharacter::Get() || !(s_moreParts & NotifyNpcsAway::kWatcher))
        return;
    if (cWhat == "body sit" && !m_did.count(apActor->formID)) // in a scene with others, nobody asked them (Seat)
        return;
    m_did.erase(apActor->formID); // nothing came of it, and the helper knows why
    if (m_notes.size() >= kMostNotes)
        m_notes.pop_front();
    m_notes.push_front({apActor->formID, fmt::format("refused:{}|{}", cWhat, acpWhy), false}); // before all the remarks that wait
}

// A line that is none of the helper's. Only the game that runs them says so, or it would be written down once for every player around
void NpcTalkService::Said(Actor* apActor, const std::string& acText) noexcept
{
    const auto* pExtension = apActor->GetExtension();
    if (!(s_moreParts & NotifyNpcsAway::kWatcher) || acText.empty() || !pExtension || pExtension->IsRemote() || pExtension->IsPlayer())
        return;
    const auto cNow = Clock::now();
    if (m_saidAt.size() > 500)
        std::erase_if(m_saidAt, [&](const auto& acOne) { return cNow - acOne.second > kSaysAgain; });
    const auto [it, isNew] = m_saidAt.try_emplace({apActor->formID, std::hash<std::string>{}(acText)}, cNow);
    if (!isNew && cNow - it->second < kSaysAgain)
        return;
    it->second = cNow;
    std::string text = acText.substr(0, 300);
    std::replace_if(text.begin(), text.end(), [](unsigned char c) { return c < 32; }, ' ');
    // Sentences of the same one that still wait are one thing that was said
    for (Note& note : m_notes)
    {
        if (note.IsSaid && note.FormId == apActor->formID && note.Text.size() + text.size() < kLongestNote)
        {
            note.Text += " " + text;
            return;
        }
    }
    if (m_notes.size() >= kMostNotes)
        m_notes.pop_front();
    m_notes.push_back({apActor->formID, "said:" + text, true});
}

void NpcTalkService::OnAmbientLine(uint32_t aFormId, const char* acpText) noexcept
{
    if (!acpText || !(s_moreParts & NotifyNpcsAway::kWatcher))
        return;
    std::string text = std::string(acpText).substr(0, 300);
    if (std::none_of(text.begin(), text.end(), [](unsigned char c) { return std::isalpha(c) || c >= 0x80; }))
        return;
    std::scoped_lock _(s_hushLock);
    if (s_ambient.size() < 60 && (s_ambient.empty() || s_ambient.back().FormId != aFormId || s_ambient.back().Text != text))
        s_ambient.push_back({aFormId, std::move(text)});
}

void NpcTalkService::UpdateNotes() noexcept
{
    std::vector<Ambient> lines;
    {
        std::scoped_lock _(s_hushLock);
        lines.swap(s_ambient);
    }
    const PlayerCharacter* const pMe = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell)
    {
        m_notes.clear();
        return;
    }
    for (const Ambient& line : lines)
    {
        Actor* pActor = GetNpc(line.FormId);
        if (pActor && IsReallyHere(pActor) && Distance(pActor, pMe) < kOverheard && IsPerson(pActor) && !IsKid(pActor))
            Said(pActor, line.Text);
    }
    const auto cNow = Clock::now();
    if (m_notes.empty() || cNow < m_nextNote)
        return;
    m_nextNote = cNow + kNotesApart;
    const Note cNote = std::move(m_notes.front());
    m_notes.pop_front();
    if (Actor* pActor = GetNpc(cNote.FormId); pActor && IsReallyHere(pActor) && !IsKid(pActor)) // of a child the server takes no events
        static_cast<void>(Tell(pActor, cNote.Text, true));
}

// The goal, the order and who it's from, in a few words
std::string NpcTalkService::DoingOf(Actor* apActor) const noexcept
{
    const uint32_t cId = apActor->formID;
    std::string doing;
    if (apActor->IsInCombat())
    {
        const Actor* pFoe = apActor->GetCombatTarget();
        const std::string cName = pFoe && pFoe->baseForm ? NameOf(pFoe->baseForm) : std::string();
        doing = cName.empty() ? "fighting" : "fighting " + cName;
    }
    std::string order = m_world.ctx().at<BattleService>().DoingOf(apActor);
    if (order.empty() && HasFolkOrder(cId))
    {
        const Errand cErrand = ErrandOf(apActor);
        order = cErrand.IsHiding ? "running to the refuge of the town because the bell rang" :
                cErrand.HasGoal  ? "on the way to " + cErrand.Where + " by order of the leader of the town" :
                                   "staying where the leader of the town ordered";
    }
    if (order.empty() && SharedCharacter::GetFollower(0) == cId)
        order = "travelling with the one who talks to you because they asked";
    if (order.empty())
    {
        const auto cNameOf = [](uint32_t aPlayer)
        {
            const Actor* pPlayer = Cast<Actor>(TESForm::GetById(aPlayer));
            const std::string cName = pPlayer && pPlayer->baseForm ? NameOf(pPlayer->baseForm) : std::string();
            return cName.empty() ? std::string("a traveller") : cName;
        };
        if (const auto it = m_plans.find(cId); it != m_plans.end())
            order = "on an errand you promised to " + cNameOf(it->second.PlayerId);
        else if (const auto cLead = m_leading.find(cId); cLead != m_leading.end())
            order = "showing " + cNameOf(cLead->second.PlayerId) + " the way";
        else if (const auto cTrail = m_trailing.find(cId); cTrail != m_trailing.end())
            order = "led along by " + cNameOf(cTrail->second.PlayerId) + " as a captive";
        else if (const auto cPick = m_picking.find(cId); cPick != m_picking.end())
            order = "fetching something for " + cNameOf(cPick->second.PlayerId);
        else if (const auto cWay = m_bodyWays.find(cId); cWay != m_bodyWays.end() && cWay->second.Holds)
            order = "standing still because " + cNameOf(cWay->second.PlayerId) + " wants to talk or asked you to wait";
        else if (m_sheltering.count(cId))
            order = "getting out of the rain";
    }
    if (!doing.empty() && !order.empty())
        doing += " - before that " + order;
    else if (doing.empty())
        doing = order;
    return NoCommas(doing.substr(0, 200));
}

// A line of the helper at the wrong moment. What their commander has them shout, and what was written for a fight, is none
const char* NpcTalkService::CantSay(Actor* apActor, const Speaker& acSpeaker, const Line& acLine) const noexcept
{
    if (acLine.IsScripted || !(s_moreParts & NotifyNpcsAway::kWatcher))
        return nullptr;
    const uint32_t cId = apActor->formID;
    if (apActor->IsDead())
        return "dead";
    if (apActor->IsInCombat() && !acLine.WasFighting && !m_listening.count(cId) && !m_peace.count(cId) && !IsInFistfight(cId))
        return "in a fight that began since";
    // Somebody a player has woken answers in bed after all when they don't get out of it (kGetsOutOfBed)
    if (acSpeaker.GetsUpBy == Clock::time_point{} && !m_awake.count(cId) && Native<int32_t>("GetSleepState", 0, apActor) == 3)
        return "asleep";
    return nullptr;
}

void NpcTalkService::TestWatch(Actor* apActor, int aRule) noexcept
{
    if (aRule == 3)
        BodyStart(apActor, PlayerCharacter::Get(), "closer");
    else if (aRule == 8)
    {
        Line line{"This is a line of the helper that nobody should hear.", {}};
        auto& speaker = m_speakers[apActor->formID];
        speaker.Until = Clock::now();
        speaker.Lines.push_back(std::move(line));
    }
}
