// Every soldier stays who he is (1/1/2027 18:00): one number for one man, every game makes the same name of it, what he remembers is
// filed under it, and no two alive are called the same. Who has no body just now waits here, and comes back as himself. Names and memory
// only: nothing of this touches how anybody fights
namespace
{
constexpr size_t kMostAway = 450;  // without a body: enough names stay free for who is new
constexpr double kSoulsEvery = 15.; // seconds between two writes of soldiers.txt
} // namespace

void BattleService::LoadSouls() noexcept
{
    if (m_hasReadSouls || !m_isLoaded)
        return;
    m_hasReadSouls = true;
    std::string saved;
    if (!WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / "soldiers.txt", saved))
        return;
    std::istringstream lines(saved);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::string word;
        fields >> word;
        if (word == "next")
        {
            uint32_t next = 0;
            if (fields >> next)
                m_nextNumber = std::max(m_nextNumber, next);
            continue;
        }
        Namesake who{};
        uint32_t side = 0, is = 0, known = 0;
        if (word != "man" || !(fields >> who.No >> side >> who.Base >> is >> who.From.Id >> known >> std::ws) || side >= BattleSide::All().size())
            continue;
        std::getline(fields, who.Account);
        if (who.Account == "-")
            who.Account.clear();
        who.Side = static_cast<uint8_t>(side);
        who.From.Is = static_cast<uint8_t>(is);
        who.IsKnown = known != 0;
        if (m_namesTaken.insert(who.No % SoldierNames::kMost).second)
            m_away.push_back(std::move(who));
    }
    spdlog::info("Battle: {} soldiers are still who they were", m_away.size());
}

void BattleService::KeepSouls() noexcept
{
    if (!m_hasReadSouls || Now() < m_nextSouls)
        return;
    m_nextSouls = Now() + kSoulsEvery;
    std::string text = fmt::format("next {}\n", m_nextNumber);
    const auto cAdd = [&](const Namesake& acWho) {
        text += fmt::format("man {} {} {} {} {} {} {}\n", acWho.No, acWho.Side, acWho.Base, acWho.From.Is, acWho.From.Id, acWho.IsKnown ? 1 : 0, acWho.Account.empty() ? "-" : acWho.Account);
    };
    for (const Namesake& who : m_away) // oldest first, as they are forgotten
        cAdd(who);
    for (const auto& [_, who] : m_numbers)
        cAdd(who);
    if (text != m_soulsText && WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "soldiers.txt", text))
        m_soulsText = std::move(text);
}

// The one who is missed least: nobody who talked with a player or is out with one, as long as there are others
void BattleService::ForgetOneAway() noexcept
{
    if (m_away.empty())
        return;
    auto it = std::find_if(m_away.begin(), m_away.end(), [](const Namesake& acWho) { return !acWho.IsKnown && acWho.Account.empty(); });
    if (it == m_away.end())
        it = std::find_if(m_away.begin(), m_away.end(), [](const Namesake& acWho) { return !acWho.IsKnown; });
    if (it == m_away.end())
        it = m_away.begin();
    m_namesTaken.erase(it->No % SoldierNames::kMost);
    m_away.erase(it);
}

// Whose body is gone waits for the next one. Who was seen dead is gone, and his name is free again
void BattleService::ForgetNumbers() noexcept
{
    LoadSouls();
    std::set<uint32_t> here, dead;
    for (const Someone& someone : m_everybody)
        (someone.IsDead ? dead : here).insert(someone.Id);
    std::erase_if(m_numbers, [&](const auto& acOne) {
        const auto& [body, who] = acOne;
        if (!dead.count(body) && here.count(body))
            return false;
        if (!dead.count(body) && who.Base)
            m_away.push_back(who);
        else
            m_namesTaken.erase(who.No % SoldierNames::kMost);
        return true;
    });
    while (m_away.size() > kMostAway)
        ForgetOneAway();
    KeepSouls();
}

// None yet for somebody who comes for a player and isn't theirs yet: who he is shows once he is
std::optional<uint32_t> BattleService::NumberOfSoldier(const Someone& acWho) noexcept
{
    const auto cMan = m_platoon.find(acWho.Id);
    const bool cIsWith = cMan != m_platoon.end() && !cMan->second.IsBack && !cMan->second.Account.empty();
    const std::string cAccount = cIsWith ? cMan->second.Account : std::string{};
    if (const auto it = m_numbers.find(acWho.Id); it != m_numbers.end())
    {
        Namesake& who = it->second;
        who.Side = acWho.Side; // he keeps his name when he changes sides
        if (cIsWith)
            who.From = cMan->second.From;
        else if (!who.Account.empty())
            who.From = PostOf(acWho); // let go
        who.Account = cAccount;
        return who.No;
    }
    if (cMan == m_platoon.end() && !acWho.IsOfPlatoon && IsJoinTag(acWho.Tag))
        return std::nullopt;

    const Post cFrom = cIsWith ? cMan->second.From : PostOf(acWho);
    // Somebody of this face who was with this player, or else of this place
    auto best = m_away.end();
    for (auto it = m_away.begin(); acWho.Base && it != m_away.end(); ++it)
    {
        if (it->Side != acWho.Side || it->Base != acWho.Base)
            continue;
        if (cIsWith && it->Account == cAccount)
        {
            best = it;
            break;
        }
        if (it->Account.empty() && cFrom.Is != Post::kNone && it->From.Is == cFrom.Is && it->From.Id == cFrom.Id && (best == m_away.end() || (it->IsKnown && !best->IsKnown)))
            best = it;
    }

    Namesake who{};
    if (best != m_away.end())
    {
        who = *best;
        m_away.erase(best);
    }
    else
    {
        while (m_namesTaken.size() >= SoldierNames::kMost - 1 && !m_away.empty())
            ForgetOneAway();
        for (uint32_t i = 0; i < SoldierNames::kMost && m_namesTaken.count(m_nextNumber % SoldierNames::kMost); ++i)
            ++m_nextNumber;
        who.No = m_nextNumber++;
        m_namesTaken.insert(who.No % SoldierNames::kMost);
    }
    who.Side = acWho.Side;
    who.Base = acWho.Base;
    who.From = cFrom;
    who.Account = cAccount;
    m_numbers[acWho.Id] = who;
    return who.No;
}

// Under what an NPC's memory is filed, for the soldiers and commanders of the war: their bodies are made on the spot, and what they were
// told used to go with the body. "temp-" so that everything which leaves passing bodies alone still does
std::string BattleService::TalkKeyOf(entt::entity aBody) const noexcept
{
    if (const uint32_t cCommander = CommanderOf(aBody))
        return fmt::format("temp-officer-{}", cCommander);
    const auto it = m_numbers.find(World::ToInteger(aBody));
    return it == m_numbers.end() ? std::string{} : fmt::format("temp-man-{}", it->second.No);
}

void BattleService::WasSpokenTo(entt::entity aBody) noexcept
{
    if (const auto it = m_numbers.find(World::ToInteger(aBody)); it != m_numbers.end())
        it->second.IsKnown = true;
}
