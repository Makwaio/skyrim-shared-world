// Missing people and soldiers (31/12/2026 11:04 Bangkok): "People of each faction need to report missing people and a public
// notice has to be given out. Providing like a goal to rescue allies missing villagers or soldiers who are captives, or you can buy
// them back if you find out who." And at 11:21: "getting missing villagers back is done through actually getting them free from
// the location they're in. And the war table has the tools to send spies to see this sort of thing."
//
// Whoever is held by another side is reported by their own people a few hours later: everybody online reads the notice, and
// "!missing" lists them. Who has them and where is said only to those who found out: somebody told them (the talk helper), they
// stood next to them, a spy of their side watched the place, their own side holds them, or they are offered on the market.
// They come home when somebody frees them where they're held. Whoever is put up for sale can also be bought:
// "!buyback <number> [how many]" pays the holder from the player's own gold. Whoever frees one is paid by the missing one's side.
//
// Also here (11:25): "Slaves can only be sold, freed and turned into soldiers by running into a barracks and back out. They
// all start as bottom tier class." A slave who is to be a soldier runs to the barracks of the place, goes in and comes back out.
// Enslaved villagers too. A real person keeps their face: they count as one of the holder's soldiers, live in that town and are
// still missed, so they can still be freed.
//
// And (11:43): "Guards have to stay with slaves, and captives. At least 2." Whoever works or sits in jail has two of the
// holder's guards with them. The chain gang outside the walls has its two already (PrisonService::WatchGangs).
#include <Services/BattleService.h>

#include <Services/CalendarService.h>
#include <Services/CaptiveGround.h>
#include <Services/Chains.h>
#include <Services/NpcTalkService.h>
#include <Services/WorldStoreService.h>
#include <Messages/RequestQuestRewards.h>

#include <Components.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifySpawnEnemies.h>
#include <World.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>

namespace
{
constexpr double kReportsAfter = 3.; // hours in the game until their people miss them
constexpr size_t kLines = 14;        // of "!missing" at a time
const char* const kSkyrim = "Skyrim.esm";

std::string Low(std::string aText) noexcept
{
    std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
    return aText;
}

bool HasOwnName(const Captives::Captive& acOne) noexcept
{
    return !acOne.Key.starts_with("captive") && !acOne.Key.starts_with("temp");
}

bool IsSoldierOne(const Captives::Captive& acOne) noexcept
{
    return acOne.Is >= Captives::Kind::kSoldier;
}

// Somebody with a name has a notice of their own, soldiers without one share a notice by side and holder
std::string WhatOf(const Captives::Captive& acOne) noexcept
{
    if (HasOwnName(acOne))
        return acOne.Key;
    return "soldiers:" + std::to_string(acOne.Side) + ":" + std::to_string(acOne.Holder);
}

// What somebody found out is where they are, so it lapses when they're moved
std::string FoundOf(const Captives::Captive& acOne) noexcept
{
    return WhatOf(acOne) + "@" + std::to_string(acOne.City);
}

std::string SideName(int aSide) noexcept
{
    return "side:" + std::to_string(aSide);
}

// Whoever lives free in another town now isn't missed, and nor is whoever their own side locked up
bool IsMissed(const Captives::Captive& acOne, const War& acWar) noexcept
{
    return (acOne.As != Captives::Fate::kVillager || acWar.IsRecruited(acOne.Key)) && acOne.Side != acOne.Holder && acOne.Side < BattleSide::All().size() && acOne.Holder < BattleSide::All().size() && acOne.How != Captives::State::kWalks;
}

uint32_t RewardFor(const Captives::Captive& acOne) noexcept
{
    return IsSoldierOne(acOne) ? 50 : 100;
}

std::string HomeOf(size_t aPlace) noexcept
{
    return aPlace < BattleRoad::kPlaces ? std::string(War::NameOf(aPlace)) : std::string("far away");
}

void Notify(Player& aPlayer, const std::string& acText) noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.PlayerName = "Notice";
    chat.ChatMessage = acText.c_str();
    aPlayer.Send(chat);
}
} // namespace

void War::PayRansom(uint8_t aSide, double aGold) noexcept
{
    if (m_treasury.IsOn() && aSide < m_camps.size())
        m_treasury.Of(aSide).Chest += aGold;
}

double War::DrawReward(uint8_t aSide, double aGold) noexcept
{
    if (!m_treasury.IsOn() || aSide >= m_camps.size())
        return aGold;
    double& chest = m_treasury.Of(aSide).Chest;
    const double cPaid = std::clamp(chest, 0., aGold);
    chest -= cPaid;
    return cPaid;
}

// What one of those on the market costs. 0: nobody sells them
double War::PriceOnMarket(const Captives::Captive& acOne) const noexcept
{
    for (const Offer& offer : m_offers)
    {
        if (acOne.Offer && offer.Id == acOne.Offer)
            return offer.Each;
    }
    return 0.;
}

void War::Enlist(const std::string& acKey) noexcept
{
    m_joining.erase(acKey);
    const Captives::Captive* pOne = m_captives.Find(acKey);
    if (!pOne)
        return;
    const uint8_t cSide = pOne->Holder;
    const size_t cPlace = pOne->City;
    if (acKey.starts_with("captive") || acKey.starts_with("temp"))
        m_captives.Drop(acKey); // no release: nobody goes home
    else
    {
        // A real person stays one: theirs now, living in that town, and still missed where they came from
        Captives::Captive& person = *m_captives.Find(acKey);
        person.As = Captives::Fate::kVillager;
        person.Waits = 0.;
        m_recruited.insert(acKey);
    }
    GoHome(cSide, 1., cPlace, BattleSide::Mix{100}); // at the bottom: a sword and a shield
    m_news.push_back(std::string("a slave of ") + BattleSide::All()[cSide].cpName + " in " + NameOf(cPlace) + " has joined the ranks");
}

// 31/12 11:21: spies see who is held in a territory they're sent to. The War Table shows it from here
void War::LookAtHeld() noexcept
{
    for (const Spy& spy : m_spies)
    {
        if (spy.Is != Spy::State::kWatches || spy.Place >= BattleRoad::kPlaces)
            continue;
        std::vector<HeldOne> who;
        std::map<uint8_t, uint32_t> soldiers;
        for (const Captives::Captive& captive : m_captives.All())
        {
            if (captive.City != spy.Place || captive.Holder == spy.Side || captive.How != Captives::State::kHeld || (captive.As == Captives::Fate::kVillager && !IsRecruited(captive.Key)))
                continue;
            if (HasOwnName(captive))
                who.push_back({CalledByKey(captive.Key), captive.Home < BattleRoad::kPlaces ? std::string(NameOf(captive.Home)) : std::string{}, IsSoldierOne(captive), captive.Side});
            else if (captive.Side < BattleSide::All().size())
                ++soldiers[captive.Side];
        }
        for (const auto& [side, count] : soldiers)
            who.push_back({std::to_string(count) + " soldiers of " + BattleSide::All()[side].cpName, std::string{}, true, side});
        m_heldSeen[{spy.Side, spy.Place}] = {m_hours, std::move(who)};
    }
}

std::optional<War::HeldSight> War::HeldSeen(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto it = m_heldSeen.find({aSide, aPlace});
    if (it == m_heldSeen.end())
        return std::nullopt;
    return HeldSight{SecondsOf(std::max(0., m_hours - it->second.first)), it->second.second};
}

// Those who are to be soldiers run to the barracks, go in and come back out as one. Where nobody looks, it just takes a moment
void BattleService::KeepRecruits() noexcept
{
    constexpr float kSees = 9000.f, kAtTheDoor = 250.f;
    auto& talk = m_world.ctx().at<NpcTalkService>();
    const std::set<std::string> cJoining = m_war.Joining();
    std::erase_if(m_recruits, [&](const auto& acOne) { return !cJoining.count(acOne.first); });
    for (const std::string& key : cJoining)
    {
        const Captives::Captive* pOne = m_war.GetCaptives().Find(key);
        if (!pOne || pOne->How != Captives::State::kHeld)
        {
            m_war.StopJoining(key); // freed or gone in the meantime
            SaveMissing();
            continue;
        }
        const auto [it, cIsNew] = m_recruits.try_emplace(key, Recruit{Now(), 0.});
        if (cIsNew)
            SaveMissing();
        Recruit& recruit = it->second;
        const auto cHouse = m_war.BarracksAt(pOne->City);
        const Someone* pBody = BodyOf(*pOne);
        const auto cEntity = pBody ? static_cast<entt::entity>(pBody->Id) : entt::entity{};
        const bool cIsSeen = cHouse && pBody && !pBody->IsDead && m_world.valid(cEntity) && pBody->World == IdOf(kSkyrim, 0x3C) && IsWatched(*pBody, kSees);
        const float cAway = cIsSeen ? std::hypot(pBody->At.X - static_cast<float>(cHouse->At.X), pBody->At.Y - static_cast<float>(cHouse->At.Y)) : 0.f;
        if (cIsSeen && cAway > static_cast<float>(cHouse->Wide) / 2.f + kAtTheDoor && Now() - recruit.Since < 90.)
        {
            if (Now() - recruit.Said > 30.)
            {
                recruit.Said = Now();
                talk.Gesture(cEntity, fmt::format("march {:.0f},{:.0f},{:.0f}", static_cast<double>(cHouse->At.X), static_cast<double>(cHouse->At.Y), static_cast<double>(cHouse->At.Z)), 0);
            }
            continue;
        }
        if (!cIsSeen && Now() - recruit.Since < 30.)
            continue;
        if (!HasOwnName(*pOne) && pBody && m_world.valid(cEntity)) // a real person keeps their body
        {
            // In goes a slave, out comes a soldier
            const Battle::Spot cAt = pBody->At;
            const GameId cWorld = pBody->World;
            const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.World == cWorld && std::hypot(acPlayer.At.X - cAt.X, acPlayer.At.Y - cAt.Y) < kSees; });
            const bool cStands = cIsSeen && cWatcher != m_players.end() && BattleGround::Has(pOne->City) && m_war.HolderOf(pOne->City) == pOne->Holder;
            TakeAway(pBody->Id);
            if (cStands)
                BringIn(cWatcher->Id, cAt, cWorld, GameId(NotifySpawnEnemies::kBattleTag, static_cast<uint32_t>(pOne->City) << 1 | static_cast<uint32_t>(Battle::Side::kDefender)), {{BattleSide::IdOf(pOne->Holder, BattleSide::kHolder, BattleSide::kShield, m_war.GearOf(pOne->Holder)), false}});
        }
        spdlog::info("War: {} comes out of the barracks as a soldier", key);
        m_war.Enlist(key);
        m_recruits.erase(key);
        SaveMissing();
    }
}

// Two guards for each lot of captives of a city, at work and in jail. Killed ones are replaced after a while, so a rescue has time
void BattleService::KeepEscorts() noexcept
{
    constexpr uint32_t kEscorts = 3u << 28; // of tags with kCartTag: the games keep them at their post, and nobody else has these
    constexpr float kSees = 9000.f, kNobodySees = 3500.f;
    constexpr double kAgain = 600.;
    struct Party
    {
        CaptiveGround::Spot At;
        uint8_t Holder{};
    };
    std::map<uint32_t, Party> parties; // by city, and whether they're under a roof
    const float cHour = m_world.GetCalendarService().GetHour();
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        if (captive.How != Captives::State::kHeld || captive.As == Captives::Fate::kVillager || captive.City >= CaptiveGround::All().size())
            continue;
        if (captive.As == Captives::Fate::kSlave && Chains::PatchOf(captive.City).IsSet() && Chains::IsWorkHour(cHour))
            continue; // out with the chain gang
        if (const CaptiveGround::Spot* pSpot = SpotOf(captive))
            parties.try_emplace(static_cast<uint32_t>(captive.City) << 1 | (pSpot->CellId ? 1u : 0u), Party{*pSpot, captive.Holder});
    }
    std::set<uint32_t> there;
    std::vector<uint32_t> over;
    for (const Someone& someone : m_everybody)
    {
        if (someone.Tag.ModId != NotifySpawnEnemies::kCartTag || someone.Tag.BaseId >> 28 != 3)
            continue;
        there.insert(someone.Tag.BaseId);
        if (!parties.count((someone.Tag.BaseId & ~kEscorts) >> 1) && std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return AreTogether(someone, acPlayer); }))
            over.push_back(someone.Id);
    }
    for (const uint32_t id : over)
        TakeAway(id);
    for (const auto& [where, party] : parties)
    {
        const GameId cWorld = IdOf(kSkyrim, party.At.CellId ? party.At.CellId : 0x3C);
        const Watcher* pWatcher = nullptr;
        bool isInSight = false;
        for (const Watcher& player : m_players)
        {
            if (party.At.CellId)
            {
                if (!player.World && player.Cell == cWorld)
                    pWatcher = &player;
                continue;
            }
            const float cAway = player.World == cWorld ? std::hypot(player.At.X - static_cast<float>(party.At.At.X), player.At.Y - static_cast<float>(party.At.At.Y)) : kSees;
            isInSight = isInSight || cAway < kNobodySees;
            if (cAway < kSees)
                pWatcher = &player;
        }
        if (!pWatcher || isInSight)
            continue;
        for (uint32_t i = 0; i < 2; ++i)
        {
            const uint32_t cNumber = kEscorts | where << 1 | i;
            const auto asked = m_escortsAsked.find(cNumber);
            if (there.count(cNumber) || (asked != m_escortsAsked.end() && Now() - asked->second < kAgain))
                continue;
            m_escortsAsked[cNumber] = Now();
            const Battle::Spot cAt{static_cast<float>(party.At.At.X) + (i ? 130.f : -130.f), static_cast<float>(party.At.At.Y), static_cast<float>(party.At.At.Z) + 20.f};
            BringIn(pWatcher->Id, cAt, cWorld, GameId(NotifySpawnEnemies::kCartTag, cNumber), {{BattleSide::IdOf(party.Holder, BattleSide::kHolder, i ? BattleSide::kBow : BattleSide::kShield, m_war.GearOf(party.Holder)), false}});
        }
    }
}

void BattleService::LoadMissing() noexcept
{
    if (m_hasMissing)
        return;
    m_hasMissing = true;
    std::string text;
    if (!WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / "missing.txt", text))
        return;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.starts_with("r\t"))
            m_war.Join(line.substr(2));
        if (line.starts_with("s\t"))
            m_war.SetRecruited(line.substr(2), true);
        const auto cOne = line.find('\t'), cTwo = line.find('\t', cOne + 1);
        if (cOne == std::string::npos || cTwo == std::string::npos)
            continue;
        const std::string cFirst = line.substr(cOne + 1, cTwo - cOne - 1), cLast = line.substr(cTwo + 1);
        if (line.starts_with("n\t"))
            m_notices[cLast] = static_cast<uint32_t>(std::strtoul(cFirst.c_str(), nullptr, 10));
        else if (line.starts_with("f\t"))
            m_foundOut.insert({cFirst, cLast});
    }
}

void BattleService::SaveMissing() noexcept
{
    std::string text;
    for (const auto& [what, number] : m_notices)
        text += "n\t" + std::to_string(number) + "\t" + what + "\n";
    for (const auto& [login, what] : m_foundOut)
        text += "f\t" + login + "\t" + what + "\n";
    for (const std::string& key : m_war.Joining())
        text += "r\t" + key + "\n";
    for (const std::string& key : m_war.Recruited())
        text += "s\t" + key + "\n";
    if (!WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "missing.txt", text))
        spdlog::warn("War: the list of the missing couldn't be written");
}

// New notices go to everybody, old ones go, and whoever stands next to one of them knows who has them
void BattleService::KeepMissing() noexcept
{
    if (Now() < m_missingAt)
        return;
    m_missingAt = Now() + 5.;
    LoadMissing();
    KeepRecruits();
    KeepEscorts();
    const std::set<std::string> cRecruited = m_war.Recruited();
    for (const std::string& key : cRecruited) // freed since, or gone
    {
        if (const Captives::Captive* pOne = m_war.GetCaptives().Find(key); !pOne || pOne->How == Captives::State::kWalks)
        {
            m_war.SetRecruited(key, false);
            SaveMissing();
        }
    }
    m_war.LookAtHeld();
    bool isChanged = false;
    std::set<std::string> held;
    std::map<std::string, std::vector<std::string>> fresh; // by where they are missed: who
    std::map<std::pair<uint8_t, size_t>, std::vector<std::string>> spied; // by side and place: what its spies have just found
    std::map<size_t, uint32_t> soldiers;                   // new notices of soldiers, by side
    uint32_t next = 1;
    for (const auto& [_, number] : m_notices)
        next = std::max(next, number + 1);
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        if (!IsMissed(captive, m_war))
            continue;
        const std::string cWhat = WhatOf(captive);
        const bool cIsPosted = m_notices.count(cWhat) != 0;
        if (!cIsPosted && captive.Since < kReportsAfter)
            continue;
        held.insert(cWhat);
        if (!cIsPosted)
        {
            m_notices[cWhat] = next++;
            isChanged = true;
            if (HasOwnName(captive))
                fresh[HomeOf(captive.Home)].push_back(m_war.CalledByKey(captive.Key));
            else
                ++soldiers[captive.Side];
        }
        const Someone* pBody = BodyOf(captive);
        for (const Watcher& player : m_players)
        {
            if (pBody && AreTogether(*pBody, player) && m_foundOut.insert({player.Account, FoundOf(captive)}).second)
                isChanged = true;
        }
        for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
        {
            if (side == captive.Holder || captive.How != Captives::State::kHeld || !m_war.Watches(side, captive.City) || !m_foundOut.insert({SideName(side), FoundOf(captive)}).second)
                continue;
            isChanged = true;
            if (side == captive.Side || m_war.GetRelation(side, captive.Side) == War::Relation::kAlly) // its own people and its allies' are news
                spied[{side, captive.City}].push_back(HasOwnName(captive) ? m_war.CalledByKey(captive.Key) : std::string("a soldier"));
        }
    }
    for (auto it = m_notices.begin(); it != m_notices.end();)
    {
        if (held.count(it->first))
        {
            ++it;
            continue;
        }
        std::erase_if(m_foundOut, [&](const auto& acOne) { return acOne.second.substr(0, acOne.second.rfind('@')) == it->first; });
        it = m_notices.erase(it);
        isChanged = true;
    }
    std::vector<std::string> say;
    for (const auto& [home, names] : fresh)
    {
        std::string all;
        for (size_t i = 0; i < names.size() && i < 8; ++i)
            all += (all.empty() ? "" : ", ") + names[i];
        if (names.size() > 8)
            all += " and " + std::to_string(names.size() - 8) + " more";
        say.push_back("Missing from " + home + ": " + all + ". Whoever frees one of them is paid 100 gold. Ask around or send spies to find them, and read !missing.");
    }
    for (const auto& [side, count] : soldiers)
        say.push_back(std::string("Soldiers of ") + BattleSide::All()[side].cpName + " are missing. Whoever frees them is paid 50 gold for each. See !missing.");
    for (const std::string& text : say)
    {
        spdlog::info("War: notice: {}", text);
        for (const Watcher& player : m_players)
        {
            if (player.pPlayer)
                Notify(*player.pPlayer, text);
        }
    }
    for (const auto& [where, names] : spied)
    {
        std::string all;
        for (size_t i = 0; i < names.size() && i < 6; ++i)
            all += (all.empty() ? "" : ", ") + names[i];
        if (names.size() > 6)
            all += " and " + std::to_string(names.size() - 6) + " more";
        const std::string cText = "Your spies found " + all + " held in " + HomeOf(where.second) + ". See !missing.";
        for (const Watcher& player : m_players)
        {
            if (player.pPlayer && m_table.SideOf(player.Account) == static_cast<int>(where.first))
                Notify(*player.pPlayer, cText);
        }
    }
    if (isChanged)
        SaveMissing();
}

// The talk helper: somebody has told this player where that one is kept
void BattleService::HearTold(const std::string& acKey, const std::string& acLogin) noexcept
{
    LoadMissing();
    std::string login = Low(acLogin.starts_with('@') ? acLogin.substr(1) : acLogin);
    for (const Watcher& player : m_players)
    {
        if (Low(player.Name) == login) // the helper knows players by their name in the game
            login = Low(player.Account);
    }
    if (const Captives::Captive* pCaptive = m_war.GetCaptives().Find(CaptiveOf(acKey)); pCaptive && IsMissed(*pCaptive, m_war) && m_foundOut.insert({login, FoundOf(*pCaptive)}).second)
        SaveMissing();
}

// "!missing", and "!buyback <number> [how many]"
void BattleService::Notices(Player* apPlayer, const std::string& acLogin, const std::string& acRest, bool aIsBuying) noexcept
{
    if (!apPlayer)
        return;
    LoadMissing();
    std::istringstream words(acRest);
    uint32_t number = 0, wanted = 1;
    words >> number;
    if (!(words >> wanted))
        wanted = 1;
    wanted = std::clamp(wanted, 1u, 20u);
    const int cSide = m_table.SideOf(acLogin);
    struct Entry
    {
        std::vector<const Captives::Captive*> Them;
        std::vector<const Captives::Captive*> Known; // of those, the ones this player knows where they are
    };
    std::map<uint32_t, Entry> entries;
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        if (!IsMissed(captive, m_war))
            continue;
        const std::string cWhat = WhatOf(captive);
        const auto it = m_notices.find(cWhat);
        if (it == m_notices.end())
            continue;
        Entry& entry = entries[it->second];
        entry.Them.push_back(&captive);
        const std::string cFound = FoundOf(captive);
        if (captive.Offer || cSide == static_cast<int>(captive.Holder) || m_foundOut.count({acLogin, cFound}) || (cSide >= 0 && m_foundOut.count({SideName(cSide), cFound})))
            entry.Known.push_back(&captive);
    }

    if (!aIsBuying)
    {
        if (entries.empty())
            return Notify(*apPlayer, "Nobody is missing.");
        // The own side's first, then whoever the player knows something about
        std::vector<std::pair<int, uint32_t>> order;
        for (const auto& [id, entry] : entries)
            order.emplace_back((cSide == static_cast<int>(entry.Them.front()->Side) ? 0 : 2) + (entry.Known.empty() ? 1 : 0), id);
        std::sort(order.begin(), order.end());
        for (size_t i = 0; i < order.size() && i < kLines; ++i)
        {
            const Entry& entry = entries[order[i].second];
            const Captives::Captive& one = *entry.Them.front();
            double hours = 0.;
            for (const auto* pOne : entry.Them)
                hours = std::max(hours, static_cast<double>(pOne->Since));
            const int cDays = static_cast<int>(hours / 24.);
            std::string text = std::to_string(order[i].second) + ". " +
                               (HasOwnName(one) ? m_war.CalledByKey(one.Key) + " of " + HomeOf(one.Home) : std::to_string(entry.Them.size()) + " soldiers of " + BattleSide::All()[one.Side].cpName) +
                               ", " + (cDays ? std::to_string(cDays) + (cDays == 1 ? " day" : " days") : std::string("since today")) + ".";
            if (entry.Known.empty())
                text += " Nobody has told you where they are.";
            else
            {
                std::set<size_t> places;
                for (const auto* pOne : entry.Known)
                    places.insert(pOne->City);
                std::string where;
                for (const size_t place : places)
                    where += (where.empty() ? "" : " and ") + HomeOf(place);
                text += " Held by " + std::string(BattleSide::All()[one.Holder].cpName) + " in " + where + ".";
                double price = 0.;
                for (const auto* pOne : entry.Them)
                {
                    if (const double cOne = m_war.PriceOnMarket(*pOne); cOne > 0. && (price <= 0. || cOne < price))
                        price = cOne;
                }
                text += price > 0. ? " For sale at " + std::to_string(std::lround(price)) + " gold" + (entry.Them.size() > 1 ? " each" : "") + ": !buyback " + std::to_string(order[i].second) : std::string(" Go there and free them.");
            }
            Notify(*apPlayer, text);
        }
        if (order.size() > kLines)
            Notify(*apPlayer, "And " + std::to_string(order.size() - kLines) + " more.");
        return;
    }

    const auto cEntry = entries.find(number);
    if (cEntry == entries.end())
        return Notify(*apPlayer, "There's no such notice. Type !missing for the numbers.");
    std::vector<std::string> keys;
    double total = 0.;
    uint8_t holder = 0;
    for (const auto* pOne : cEntry->second.Them)
    {
        if (keys.size() >= wanted)
            break;
        const double cCost = m_war.IsForUse(*pOne) ? m_war.PriceOnMarket(*pOne) : 0.;
        if (cCost <= 0.)
            continue;
        keys.push_back(pOne->Key);
        total += cCost;
        holder = pOne->Holder;
    }
    if (keys.empty())
        return Notify(*apPlayer, "Nobody is selling them. Somebody has to go and free them.");
    const auto price = static_cast<uint32_t>(std::lround(total));
    const GameId cGold = IdOf(kSkyrim, 0xF);
    const auto cBody = apPlayer->GetCharacter();
    const auto* pBag = cBody && m_world.valid(*cBody) ? m_world.try_get<InventoryComponent>(*cBody) : nullptr;
    int64_t has = 0;
    if (pBag)
    {
        for (const auto& entry : pBag->Content.Entries)
            has += entry.BaseId == cGold ? entry.Count : 0;
    }
    if (!cGold || has < static_cast<int64_t>(price))
        return Notify(*apPlayer, "They want " + std::to_string(price) + " gold, and you have " + std::to_string(has) + ".");
    const std::string cFirst = keys.front().starts_with("captive") || keys.front().starts_with("temp") ? std::string("A soldier") : m_war.CalledByKey(keys.front());
    m_world.GetWorldStoreService().GiveOne(apPlayer, cGold, "Payment", static_cast<int32_t>(price), QuestReward::kTakeBack);
    m_war.PayRansom(holder, price);
    for (const std::string& key : keys)
    {
        spdlog::info("War: {} bought {} back for their people", acLogin, key);
        LetGo(key);
    }
    Notify(*apPlayer, "You paid " + std::to_string(price) + " gold. " + (keys.size() == 1 ? cFirst + " goes home." : std::to_string(keys.size()) + " of them go home."));
}

// Somebody set one of them free: the side that misses them pays
void BattleService::BroughtHome(const Captives::Captive& acOne, const std::string& acPlayer) noexcept
{
    LoadMissing();
    if (acPlayer.empty() || !IsMissed(acOne, m_war) || !m_notices.count(WhatOf(acOne)))
        return;
    const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acWatcher) { return acWatcher.Account == acPlayer || acWatcher.Name == acPlayer; });
    const GameId cGold = IdOf(kSkyrim, 0xF);
    if (it == m_players.end() || !it->pPlayer || !cGold || m_table.SideOf(it->Account) == static_cast<int>(acOne.Holder)) // nothing for letting your own captive go
        return;
    const std::string cName = HasOwnName(acOne) ? m_war.CalledByKey(acOne.Key) : std::string("A soldier");
    const auto cPaid = static_cast<int32_t>(m_war.DrawReward(acOne.Side, RewardFor(acOne)));
    if (cPaid <= 0)
        return Notify(*it->pPlayer, cName + " is free, but their people have no gold to thank you with.");
    m_world.GetWorldStoreService().GiveOne(it->pPlayer, cGold, "Gold", cPaid);
    Notify(*it->pPlayer, cName + " is free. You're paid " + std::to_string(cPaid) + " gold by " + BattleSide::All()[acOne.Side].cpName + ".");
}
