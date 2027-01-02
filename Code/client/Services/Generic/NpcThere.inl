// What was said and done out loud, and who was there for it (1/1/2027 18:00: "after every scripted use of words the men you talk to that
// were apart of it should remember what just was going on"). This game keeps it for half an hour. Whoever was there gets it into their own
// memory right before they are talked to, and the helper files it under their name

namespace
{
constexpr float kWasThere = 900.f; // about 13 meters: who hears it
constexpr auto kStillNews = std::chrono::minutes(30);
constexpr auto kOneBreath = std::chrono::seconds(12); // sentences this close are one thing that was said
constexpr size_t kMostHappened = 80, kMostToldAtOnce = 700;

// Over their head, without the rank after it, and without the number that a called commander shows: so that the same one with a new body, a
// new rank or a new number is still the same
std::string NameShown(Actor* apActor) noexcept
{
    const std::string cCalled = CalledOf(apActor);
    const size_t cFrom = cCalled.find_first_not_of("0123456789. ");
    const std::string cName = cFrom == std::string::npos ? cCalled : cCalled.substr(cFrom);
    return cName.substr(0, cName.find(", "));
}

std::string SoulOf(Actor* apActor) noexcept
{
    return CalledOf(apActor) != NameOf(apActor->baseForm) ? NameShown(apActor) : fmt::format("{:X}", apActor->formID);
}

std::vector<std::string> WhoIsThere(Actor* apNear) noexcept
{
    std::vector<std::string> there;
    ForEachNear(
        [&](Actor* apActor)
        {
            const auto* pExtension = apActor->GetExtension();
            if (there.size() < 30 && IsPerson(apActor) && !apActor->IsDead() && pExtension && !pExtension->IsPlayer() && Distance(apActor, apNear) < kWasThere)
                there.push_back(SoulOf(apActor));
        });
    return there;
}

bool Has(const std::vector<std::string>& acAll, const std::string& acOne) noexcept
{
    return std::find(acAll.begin(), acAll.end(), acOne) != acAll.end();
}
} // namespace

void NpcTalkService::Keep(Happened&& aOne) noexcept
{
    if (!m_happened.empty())
    {
        Happened& last = m_happened.back();
        if (!aOne.Said.empty() && !last.Said.empty() && last.By == aOne.By && last.To == aOne.To && last.ByName == aOne.ByName && last.Told.empty() && aOne.At - last.At < kOneBreath && last.Said.size() < 200)
        {
            last.Said += " " + aOne.Said;
            last.At = aOne.At;
            return;
        }
    }
    m_happened.push_back(std::move(aOne));
    while (m_happened.size() > kMostHappened)
        m_happened.pop_front();
}

// Words out loud: a line of the game or of the war, an answer, or what this player said
void NpcTalkService::Noted(Actor* apBy, const std::string& acText, Actor* apTo, bool aIsScripted) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!apBy || !pPlayer || !apBy->GetNiNode() || acText.empty() || Distance(apBy, pPlayer) > 4000.f)
        return;
    Happened one;
    one.At = Clock::now();
    one.IsScripted = aIsScripted;
    one.Said = acText.substr(0, 160);
    std::replace_if(one.Said.begin(), one.Said.end(), [](unsigned char c) { return c < 32 || c == '"'; }, ' ');
    if (apBy == pPlayer)
        one.ByName = "The one talking to you now";
    else
    {
        one.By = SoulOf(apBy);
        one.ByName = NameShown(apBy);
    }
    if (apTo == pPlayer)
        one.ToName = "the one talking to you now";
    else if (apTo)
    {
        one.To = SoulOf(apTo);
        one.ToName = NameShown(apTo);
    }
    one.There = WhoIsThere(apBy);
    for (const std::string& who : {one.By, one.To})
    {
        if (!who.empty() && !Has(one.There, who))
            one.There.push_back(who);
    }
    Keep(std::move(one));
}

// Something happened to these, or an order was given to them
void NpcTalkService::NotedFor(const std::vector<Actor*>& acWho, const std::string& acWhat) noexcept
{
    Happened one;
    one.At = Clock::now();
    one.IsScripted = true;
    one.What = acWhat.substr(0, 200);
    for (Actor* pActor : acWho)
    {
        if (pActor && pActor->baseForm)
            one.There.push_back(SoulOf(pActor));
    }
    if (!one.There.empty())
        Keep(std::move(one));
}

void NpcTalkService::NotedFell(Actor* apDead) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!apDead || !pPlayer || !apDead->baseForm || Distance(apDead, pPlayer) > 4000.f)
        return;
    Happened one;
    one.At = Clock::now();
    one.IsScripted = true;
    one.What = NameShown(apDead) + " was killed right there.";
    one.There = WhoIsThere(apDead);
    if (!one.There.empty())
        Keep(std::move(one));
}

// "there:<line><newline><line>": what this one saw and heard and hasn't been told to the helper yet, the newest if it is too much
void NpcTalkService::TellThere(Actor* apListener) noexcept
{
    if (!(s_moreParts & NotifyNpcsAway::kHeard) || !apListener->baseForm)
        return;
    const auto cNow = Clock::now();
    while (!m_happened.empty() && cNow - m_happened.front().At > kStillNews)
        m_happened.pop_front();
    const std::string cMe = SoulOf(apListener);
    // What they called out themselves went to the helper when they said it, from the game that runs them (Said in NpcWatch.inl)
    const bool cIsToldAlready = s_moreParts & NotifyNpcsAway::kWatcher && apListener->GetExtension() && !apListener->GetExtension()->IsRemote();
    std::vector<std::string> lines;
    size_t size = 0;
    for (auto it = m_happened.rbegin(); it != m_happened.rend(); ++it)
    {
        Happened& one = *it;
        // What was said between them and a player is in their memory already, a line of the game or of the war isn't
        if (!Has(one.There, cMe) || Has(one.Told, cMe) || (!one.IsScripted && (one.By == cMe || one.To == cMe)) || (cIsToldAlready && !one.Said.empty() && one.By == cMe))
            continue;
        std::string line = one.What;
        if (!one.Said.empty())
            line = fmt::format("{} said{}: \"{}\"", one.By == cMe ? "You" : one.ByName, one.ToName.empty() ? "" : " to " + (one.To == cMe ? std::string("you") : one.ToName), one.Said);
        if (size + line.size() > kMostToldAtOnce)
            break;
        size += line.size() + 1;
        one.Told.push_back(cMe);
        lines.push_back(std::move(line));
    }
    if (lines.empty())
        return;
    std::string text = "there:";
    for (auto it = lines.rbegin(); it != lines.rend(); ++it)
        text += *it + "\n";
    Tell(apListener, text, true);
}
