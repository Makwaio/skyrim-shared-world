// Part of BattleService.cpp. Commanders within sight of a player of their own side hear them (31/12/2026 20:58): "commanders bring
// your armies with me", "commander 1 set your units to attack the gates". What was said is read in Structs/CommanderWords.h, and what comes
// of it are the orders of the War Table (War::Direct). How they march and fight is their own business

namespace
{
constexpr float kHearsThem = 9000.f;     // units: as far as one makes out a man with a banner
constexpr double kPlacesAround = 60000.; // "attack" without a name is about the closest place of an enemy, not one at the other end
constexpr double kTriesFor = 40.;        // seconds: whoever comes out of a barracks isn't on the road at once
constexpr double kGoneFor = 90.;         // so long they wait for whoever went into a house

std::string Plain(const char* acpName) // " fort greymoor ", as CommanderWords::Call::Rest has it
{
    std::string text = " ";
    for (const char* cpAt = acpName ? acpName : ""; *cpAt; ++cpAt)
    {
        const auto cLetter = static_cast<unsigned char>(*cpAt);
        if (std::isalnum(cLetter) || cLetter > 127)
            text += static_cast<char>(std::tolower(cLetter));
        else if (cLetter != '\'' && text.back() != ' ')
            text += ' ';
    }
    return text.back() == ' ' ? text : text + ' ';
}

size_t NumberedPlace(const std::string& acWord) noexcept // "=12"
{
    const size_t cPlace = acWord.size() > 1 && acWord[0] == '=' ? std::strtoul(acWord.c_str() + 1, nullptr, 10) : BattleRoad::kPlaces;
    return std::min<size_t>(cPlace, BattleRoad::kPlaces);
}

const char* Towards(double aX, double aY) noexcept
{
    static constexpr const char* s_ways[] = {"east", "north-east", "north", "north-west", "west", "south-west", "south", "south-east"};
    return s_ways[(static_cast<int>(std::lround(std::atan2(aY, aX) / 0.7853981634)) + 8) % 8];
}
} // namespace

uint32_t BattleService::CalledNumberOf(const std::string& acAccount, const Someone& acCaptain) const noexcept
{
    const auto it = m_called.find(acAccount);
    if (it == m_called.end())
        return 0;
    const uint32_t cArmy = IsMarcher(acCaptain.Tag) && !IsPatrol(acCaptain.Tag) && !IsWaiting(acCaptain.Tag) ? ArmyIdOf(acCaptain.Tag) : 0u;
    const Musters::Crowd* pCrowd = IsWaiting(acCaptain.Tag) ? m_musters.Find(ArmyIdOf(acCaptain.Tag)) : nullptr;
    for (size_t i = 0; i < it->second.size(); ++i)
    {
        const Called& one = it->second[i];
        if ((cArmy && one.Army == cArmy) || (pCrowd && !pCrowd->Goal && !one.Army && one.Place == BattleMuster::All()[pCrowd->Post].Hold))
            return static_cast<uint32_t>(i) + 1;
    }
    return 0;
}

void BattleService::AnswerAs(const Watcher& acPlayer, uint32_t aNumber, const Called& acWho, const std::string& acText, const char* acpGesture) noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.PlayerName = (aNumber ? fmt::format("Commander {}{}{}", aNumber, acWho.Name.empty() ? "" : ", ", acWho.Name) : std::string("Commanders")).c_str();
    chat.ChatMessage = acText.c_str();
    acPlayer.pPlayer->Send(chat);
    spdlog::info("Voice: to {}, {}: {}", acPlayer.Account, chat.PlayerName.c_str(), acText);
    const auto cPlayer = acPlayer.pPlayer->GetCharacter();
    if (!acWho.Body || !cPlayer || !m_world.valid(static_cast<entt::entity>(acWho.Body)))
        return;
    // He says it himself too, with a sign of the hand that everybody around sees
    NotifyNpcTalk talk{};
    talk.ServerId = acWho.Body;
    talk.PlayerServerId = World::ToInteger(*cPlayer);
    talk.Action = (std::string("play ") + acpGesture).c_str();
    GameServer::Get()->SendToPlayersInRange(talk, static_cast<entt::entity>(acWho.Body));
    talk.Action = "";
    talk.Text = acText.c_str();
    GameServer::Get()->SendToPlayersInRange(talk, static_cast<entt::entity>(acWho.Body));
}

// Who of theirs is within sight, the closest first. Everybody keeps the number he got as long as he's alive
std::vector<std::pair<size_t, float>> BattleService::HearersOf(const Watcher& acPlayer, uint8_t aSide) noexcept
{
    struct Near
    {
        Called Who;
        float Far{};
    };
    std::vector<Near> around;
    const auto cAdd = [&](Called aWho, float aFar) {
        const auto it = std::find_if(around.begin(), around.end(), [&](const Near& acOne) { return acOne.Who.Army == aWho.Army && acOne.Who.Place == aWho.Place; });
        if (it == around.end())
            around.push_back({std::move(aWho), aFar});
        else if (aFar < it->Far)
            *it = {std::move(aWho), aFar};
    };
    const auto cOut = m_war.CommandersOf(aSide);
    const auto cIsOut = [&](uint32_t aArmy) { return std::any_of(cOut.begin(), cOut.end(), [&](const War::Commander& acOne) { return acOne.Army == aArmy && acOne.Side == aSide; }); };
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || someone.IsDead || someone.IsConjured || someone.Side != aSide || !BattleSide::IsCaptain(someone.Kind) || someone.World != acPlayer.World || (!someone.World && someone.Cell != acPlayer.Cell) || !IsMarcher(someone.Tag) || IsPatrol(someone.Tag))
            continue;
        const float cFar = Flat(someone.At, acPlayer.Here);
        if (cFar > kHearsThem)
            continue;
        Called who{};
        who.Body = someone.Id;
        if (const uint32_t cOfficer = CommanderOf(someone))
            who.Name = m_war.OfficerName(cOfficer);
        if (const Musters::Crowd* pCrowd = IsWaiting(someone.Tag) ? m_musters.Find(ArmyIdOf(someone.Tag)) : nullptr)
        {
            if (pCrowd->Goal)
                continue;
            who.Place = BattleMuster::All()[pCrowd->Post].Hold;
        }
        else if (who.Army = ArmyIdOf(someone.Tag); !cIsOut(who.Army))
            continue;
        cAdd(std::move(who), cFar);
    }
    // Those whose men come into sight, before he does himself
    if (acPlayer.World == IdOf(kSkyrim, kTamriel))
    {
        for (const War::Commander& one : cOut)
        {
            const float cFar = Flat({static_cast<float>(one.X), static_cast<float>(one.Y), 0.f}, acPlayer.Here);
            if (one.Side == aSide && one.Men && one.Captains && one.State && cFar < kHearsThem && std::none_of(around.begin(), around.end(), [&](const Near& acOne) { return acOne.Who.Army == one.Army; }))
                cAdd({one.Army, BattleRoad::kPlaces, 0, {}}, cFar);
        }
    }
    std::sort(around.begin(), around.end(), [](const Near& acOne, const Near& acOther) { return acOne.Far < acOther.Far; });
    auto& all = m_called[acPlayer.Account];
    std::vector<std::pair<size_t, float>> here;
    std::vector<Near> fresh;
    for (Near& one : around)
    {
        const auto it = std::find_if(all.begin(), all.end(), [&](const Called& acOne) { return acOne.Army == one.Who.Army && acOne.Place == one.Who.Place; });
        if (it == all.end())
        {
            fresh.push_back(std::move(one));
            continue;
        }
        // An army has several captains: the one who answered first goes on speaking for it as long as he is there
        const bool cIsStillThere = it->Body && !it->Name.empty() && std::any_of(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == it->Body && !acOne.IsDead && Flat(acOne.At, acPlayer.Here) < kHearsThem; });
        if (!cIsStillThere)
        {
            it->Body = one.Who.Body;
            if (!one.Who.Name.empty())
                it->Name = one.Who.Name;
        }
        here.emplace_back(static_cast<size_t>(it - all.begin()), one.Far);
    }
    // Those with an army on the road get the low numbers, whoever guards a city comes after them
    std::stable_partition(fresh.begin(), fresh.end(), [](const Near& acOne) { return acOne.Who.Army != 0; });
    for (Near& one : fresh)
    {
        // The number of somebody who is gone, or one more
        const auto cIsGone = [&](const Called& acOne) { return acOne.Army ? !cIsOut(acOne.Army) : m_war.HolderOf(acOne.Place) != aSide; };
        auto it = std::find_if(all.begin(), all.end(), cIsGone);
        if (it == all.end())
            it = all.insert(all.end(), Called{});
        *it = std::move(one.Who);
        here.emplace_back(static_cast<size_t>(it - all.begin()), one.Far);
    }
    std::sort(here.begin(), here.end(), [](const auto& acOne, const auto& acOther) { return acOne.second < acOther.second; });
    return here;
}

// False: it was for none of them
bool BattleService::HearVoice(Player* apPlayer, const std::string& acText) noexcept
{
    if (!m_isLoaded || !apPlayer || !apPlayer->GetCharacter() || acText.empty() || acText[0] == '!' || acText[0] == '/')
        return false;
    const auto cCalls = CommanderWords::Read(acText.substr(0, 300));
    const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == apPlayer; });
    // backup65: "send a courier for backup", said or typed
    if (cWatcher != m_players.end() && m_table.SideOf(cWatcher->Account) >= 0)
    {
        std::string said = " ";
        for (const char cLetter : acText.substr(0, 120))
        {
            if (std::isalpha(static_cast<unsigned char>(cLetter)))
                said += static_cast<char>(std::tolower(static_cast<unsigned char>(cLetter)));
            else if (said.back() != ' ')
                said += ' ';
        }
        if (said.back() != ' ')
            said += ' ';
        const auto cHas = [&](const char* acpWords) { return said.find(acpWords) != std::string::npos; };
        if ((cHas(" backup ") || cHas(" for back up ") || cHas(" reinforcements ")) && (cHas(" courier ") || cHas(" call for ") || cHas(" calling for ") || cHas(" send ") || cHas(" need ")) && !cHas(" no ") && !cHas(" not ") && !cHas(" don "))
        {
            AnswerCall(apPlayer, cWatcher->Account, "backup");
            return true;
        }
    }
    if (cCalls.empty() || cWatcher == m_players.end())
        return false;
    const Watcher& player = *cWatcher;
    const int cSide = m_table.SideOf(player.Account);
    if (cSide < 0)
        return false; // whoever serves nobody only talks
    const auto cSideIs = static_cast<uint8_t>(cSide);
    const auto cHere = HearersOf(player, cSideIs);
    spdlog::info("Voice: {} calls \"{}\", {} orders, {} commanders within sight", player.Account, acText.substr(0, 120), cCalls.size(), cHere.size());
    for (const War::Commander& one : m_war.CommandersOf(cSideIs))
    {
        if (const float cFar = Flat({static_cast<float>(one.X), static_cast<float>(one.Y), 0.f}, player.Here); one.Side == cSideIs && cFar < 60000.f)
            spdlog::info("Voice: army {} of theirs is at {:.0f} {:.0f}, {:.0f} away", one.Army, one.X, one.Y, cFar);
    }
    if (cHere.empty())
    {
        AnswerAs(player, 0, {}, "No commander of yours is within sight to hear you.", "");
        return true;
    }
    if (m_table.RoleOf(player.Account) < WarSeats::Role::kSecond && std::any_of(cCalls.begin(), cCalls.end(), [](const auto& acOne) { return acOne.Is != CommanderWords::What::kReport; }))
    {
        const Called& first = m_called[player.Account][cHere.front().first];
        AnswerAs(player, static_cast<uint32_t>(cHere.front().first) + 1, first, "I hear you, but I take orders only from our leader and their seconds.", "no");
        return true;
    }
    m_war.Ordered(player.Account, cSideIs);
    for (const CommanderWords::Call& call : cCalls)
    {
        std::vector<size_t> who;
        if (!call.Who.empty())
        {
            for (const uint32_t cNumber : call.Who)
            {
                if (std::any_of(cHere.begin(), cHere.end(), [&](const auto& acOne) { return acOne.first + 1 == cNumber; }))
                    who.push_back(cNumber - 1);
                else
                    AnswerAs(player, 0, {}, fmt::format("Commander {} isn't within sight. {}", cNumber, cHere.size() == 1 ? fmt::format("Only commander {} hears you.", cHere.front().first + 1) : fmt::format("{} of them hear you, say \"commanders, report\" for their numbers.", cHere.size())), "");
            }
        }
        else
        {
            // By his name, or all of them, or the closest
            for (const auto& [slot, _] : cHere)
            {
                const std::string cName = m_called[player.Account][slot].Name, cFirst = cName.substr(0, cName.find(' ')), cLast = cName.substr(cName.rfind(' ') + 1);
                if (!call.IsAll && ((cFirst.size() > 3 && call.Rest.find(Plain(cFirst.c_str())) == 0) || (cLast.size() > 3 && call.Rest.find(Plain(cLast.c_str())) == 0)) && who.empty())
                    who.push_back(slot);
            }
            for (const auto& [slot, _] : cHere)
            {
                if (call.IsAll || who.empty())
                    who.push_back(slot);
            }
        }
        for (const size_t cSlot : who)
        {
            const float cFar = std::find_if(cHere.begin(), cHere.end(), [&](const auto& acOne) { return acOne.first == cSlot; })->second;
            const auto [text, gesture] = Obeys(player, cSideIs, cSlot, call, cFar);
            AnswerAs(player, static_cast<uint32_t>(cSlot) + 1, m_called[player.Account][cSlot], text, gesture);
        }
    }
    SaveIn(5.);
    return true;
}

std::pair<std::string, const char*> BattleService::Obeys(const Watcher& acPlayer, uint8_t aSide, size_t aSlot, const CommanderWords::Call& acCall, float aFar) noexcept
{
    using What = CommanderWords::What;
    Called& who = m_called[acPlayer.Account][aSlot];
    const War::Army* pArmy = who.Army ? m_war.Find(who.Army) : nullptr;
    const auto cBody = World::ToInteger(*acPlayer.pPlayer->GetCharacter());
    const auto cX = static_cast<double>(acPlayer.At.X), cY = static_cast<double>(acPlayer.At.Y);
    const auto cAway = [&](size_t aPlace) {
        const auto cMiddle = War::MiddleOf(aPlace);
        return cMiddle ? std::hypot(cMiddle->X - cX, cMiddle->Y - cY) : 1e18;
    };
    std::string why;
    const auto cNo = [&](const std::string& acWhy) { return std::pair<std::string, const char*>{"I can't do that: " + acWhy + ".", "no"}; };
    if (acCall.Is == What::kReport)
    {
        const uint32_t cMen = pArmy ? pArmy->Left.value_or(pArmy->Walk.GetAlive()) : static_cast<uint32_t>(std::max(0., m_war.CanLeave(aSide, who.Place)));
        std::string where = "beside you";
        for (const Someone& someone : m_everybody)
        {
            if (someone.Id == who.Body && who.Body && aFar > 600.f)
                where = fmt::format("{} steps to the {} of you", static_cast<int>(aFar / 70.f), Towards(someone.At.X - acPlayer.Here.X, someone.At.Y - acPlayer.Here.Y));
        }
        if (!who.Body)
            where = fmt::format("{} steps away", static_cast<int>(aFar / 70.f));
        if (!pArmy && !cMen)
            return {fmt::format("Here, {}. I guard {} and can't spare a man right now.", where, War::NameOf(who.Place)), "salute"};
        return {pArmy ? fmt::format("Here, {}, with {} men.", where, cMen) : fmt::format("Here, {}. {} men of {} can march with me.", where, cMen, War::NameOf(who.Place)), "salute"};
    }
    // The longest name that was said: "Fort Dawnguard" is no other fort
    size_t named = BattleRoad::kPlaces, length = 0;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (const std::string cName = Plain(War::NameOf(place)); cName.size() > std::max<size_t>(length, 4) && acCall.Rest.find(cName) != std::string::npos)
            named = place, length = cName.size();
    }
    if (acCall.Is == What::kStorm && named == BattleRoad::kPlaces)
    {
        double least = kPlacesAround;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cHolder = m_war.HolderOf(place);
            if (cHolder && *cHolder != aSide && m_war.GetRelation(aSide, *cHolder) == War::Relation::kEnemy && m_war.MayBeAttacked(place) && cAway(place) < least)
                least = cAway(place), named = place;
        }
        if (named == BattleRoad::kPlaces)
            return cNo("no enemy holds a place around here. Tell me its name");
    }
    if (acCall.Is == What::kStorm && m_war.HolderOf(named) == aSide)
        return cNo(std::string(War::NameOf(named)) + " is ours");
    if (acCall.Is == What::kGo && named == BattleRoad::kPlaces)
        return {"Where to? I don't know that place.", "no"};
    if (acCall.Is == What::kGuard && named == BattleRoad::kPlaces)
    {
        double least = kPlacesAround;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (m_war.HolderOf(place) == aSide && cAway(place) < least)
                least = cAway(place), named = place;
        }
    }
    // Who stands at home has his men called together first
    if (!who.Army)
    {
        if (acCall.Is == What::kStop || acCall.Is == What::kHome || acCall.Is == What::kForm || (acCall.Is == What::kGuard && named == who.Place))
            return {std::string("We stand here at ") + War::NameOf(who.Place) + " already.", "nod"};
        const uint32_t cNew = m_war.BringOut(aSide, static_cast<uint8_t>(who.Place), cX, cY, acPlayer.Account, why);
        if (!cNew)
            return cNo(why);
        who.Army = cNew;
        who.Place = BattleRoad::kPlaces;
        pArmy = m_war.Find(cNew);
    }
    const uint32_t cMen = pArmy ? pArmy->Walk.GetAlive() : 0;
    std::string order;
    std::vector<std::string> more;
    std::pair<std::string, const char*> says;
    const uint32_t cArmy = who.Army;
    switch (acCall.Is)
    {
    case What::kFollow:
        order = "follow", more = {std::to_string(cBody)};
        says = {fmt::format("{} men, right behind you. Lead the way.", cMen), "salute"};
        break;
    case What::kStorm:
    {
        // In at the gate closest to whoever calls
        const CityGate* pGate = nullptr;
        double least = 1e18;
        for (const CityGate& gate : CityGate::Of(named))
        {
            const double cIs = std::hypot(gate.At.X - cX, gate.At.Y - cY);
            if (!gate.IsWall && cIs < least && BattleRoad::HasInto(named, gate.Number))
                least = cIs, pGate = &gate;
        }
        order = "storm", more = {std::to_string(named), std::to_string(pGate ? static_cast<int>(pGate->Number) : -1)};
        const std::string cAt = pGate ? War::EntranceName(named, pGate->Number) + " of " : std::string();
        says = {fmt::format("To {}{}, all {} of us! Forward!", cAt, War::NameOf(named), cMen), "far"};
        break;
    }
    case What::kFoes:
    {
        const Someone* pFoe = nullptr;
        float least = kAround;
        for (const Someone& someone : m_everybody)
        {
            if (!someone.IsSoldier || someone.IsDead || someone.Side >= BattleSide::All().size() || someone.World != acPlayer.World || m_war.GetRelation(aSide, someone.Side) != War::Relation::kEnemy)
                continue;
            if (const float cIs = Flat(someone.At, acPlayer.Here); cIs < least)
                least = cIs, pFoe = &someone;
        }
        if (!pFoe)
            return cNo("I see no enemies here");
        order = "attack", more = {std::to_string(pFoe->Id)};
        says = {fmt::format("At them, all {} of us!", cMen), "far"};
        break;
    }
    case What::kStop: order = "stop", says = {"We hold here.", "nod"}; break;
    case What::kHome: order = "garrison", says = {"Back to the barracks, men!", "come"}; break;
    case What::kGuard: order = "guard", more = {"=" + std::to_string(named)}, says = {std::string("We guard ") + War::NameOf(named) + ".", "nod"}; break;
    case What::kGo:
    {
        const auto cMiddle = War::MiddleOf(named);
        if (!cMiddle)
            return {"Where to? I don't know that place.", "no"};
        order = "move", more = {std::to_string(static_cast<long>(cMiddle->X)), std::to_string(static_cast<long>(cMiddle->Y))};
        says = {std::string("We march to ") + War::NameOf(named) + " and wait there.", "far"};
        break;
    }
    case What::kForm: order = "form", more = {acCall.Form}, says = {"Form up, men! You heard it.", "come"}; break;
    default: return {"What was that?", "no"};
    }
    std::erase_if(m_voiced, [&](const Voiced& acOne) { return acOne.Army == cArmy && order != "form"; });
    if (Direct(aSide, cArmy, order, more, acPlayer.Account, why))
    {
        if (order == "follow")
            m_voiced.push_back({cArmy, aSide, acPlayer.Account, order, more, Now(), true, false});
        return says;
    }
    // Out of the gate first
    if (pArmy && pArmy->Waits > 0.)
    {
        m_voiced.push_back({cArmy, aSide, acPlayer.Account, order, more, Now(), false, false});
        return says;
    }
    return cNo(why);
}

bool BattleService::Direct(uint8_t aSide, uint32_t aArmy, const std::string& acOrder, const std::vector<std::string>& acMore, const std::string& acAccount, std::string& aWhyNot) noexcept
{
    const bool cIsDone = acOrder == "storm" ? m_war.StormAt(aSide, aArmy, std::strtoul(acMore[0].c_str(), nullptr, 10), std::atoi(acMore[1].c_str()), acAccount, aWhyNot) : m_war.Direct(aSide, aArmy, acOrder, acMore, NumberedPlace, acAccount, aWhyNot);
    spdlog::info("Voice: army {} {}{}{}", aArmy, acOrder, cIsDone ? "" : ", refused: ", cIsDone ? "" : aWhyNot);
    return cIsDone;
}

// Whoever follows stops when nobody is there. A player who only was in a house is followed again, and whoever came out late hears it now
void BattleService::WatchVoiced() noexcept
{
    for (size_t i = 0; i < m_voiced.size();)
    {
        Voiced& one = m_voiced[i];
        const War::Army* pArmy = m_war.Find(one.Army);
        const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Account == one.Account; });
        bool isOver = !pArmy || pArmy->Is > War::State::kSiege || it == m_players.end() || !it->pPlayer || !it->pPlayer->GetCharacter();
        std::string why;
        if (!isOver && !one.IsOn)
        {
            if (Direct(one.Side, one.Army, one.Order, one.More, one.Account, why))
                one.IsOn = true, isOver = one.Order != "follow";
            else
                isOver = Now() - one.Since > kTriesFor;
        }
        else if (!isOver)
        {
            one.More = {std::to_string(World::ToInteger(*it->pPlayer->GetCharacter()))};
            const bool cIsThere = m_war.FindPrey && m_war.FindPrey(static_cast<uint32_t>(std::strtoul(one.More[0].c_str(), nullptr, 10)));
            const bool cFollows = pArmy->Own.Now == War::Drill::Does::kFollows, cStands = pArmy->Own.Now == War::Drill::Does::kStops;
            if (!cIsThere)
            {
                if (!one.IsAway)
                    one.IsAway = true, one.Since = Now();
                isOver = Now() - one.Since > kGoneFor;
            }
            else if (one.IsAway)
            {
                one.IsAway = false;
                if (cStands)
                    isOver = !Direct(one.Side, one.Army, one.Order, one.More, one.Account, why);
            }
            else if (cFollows && Now() - one.Since > 15.)
            {
                one.Since = Now();
                if (const auto cHead = pArmy->Walk.Head())
                    spdlog::info("Voice: army {} follows {}, at {:.0f} {:.0f}, {:.0f} away, {}", one.Army, one.Account, cHead->X, cHead->Y, std::hypot(cHead->X - it->At.X, cHead->Y - it->At.Y), static_cast<int>(pArmy->Is));
            }
            else
                isOver = !cFollows; // told something else since, or in a fight for a place
        }
        if (isOver)
            m_voiced.erase(m_voiced.begin() + static_cast<std::ptrdiff_t>(i));
        else
            ++i;
    }
}
