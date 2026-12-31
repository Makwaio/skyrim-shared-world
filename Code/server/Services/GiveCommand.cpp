// The server window's /give: puts items in a player's bag, by name or by the id the game's own console shows
#include <Services/WorldStoreService.h>
#include <Services/ItemTables.h>

#include <GameServer.h>
#include <World.h>

#include <Messages/NotifyQuestRewards.h>
#include <Messages/RequestQuestRewards.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <vector>

namespace
{
// Gifts travel as quest rewards (the client gives those already), with ids no quest reward ever has
constexpr uint32_t kGiftBit = 0x80000000u;
constexpr int64_t kMostGold = 1000000;
constexpr int64_t kMostItems = 1000;
constexpr uint32_t kGold = 0x00000F;

std::string KeyOf(const std::string& acText) noexcept
{
    std::string key;
    for (unsigned char c : acText)
    {
        if (c < 128 && std::isalnum(c))
            key += static_cast<char>(std::tolower(c));
    }
    return key;
}

bool IsAll(const std::string& acText, int (*apTest)(int)) noexcept
{
    return !acText.empty() && std::all_of(acText.begin(), acText.end(), [&](unsigned char c) { return apTest(c) != 0; });
}

const ItemTables::Item* FindByKey(const std::string& acKey) noexcept
{
    const auto it = std::lower_bound(std::begin(ItemTables::kItems), std::end(ItemTables::kItems), acKey, [](const ItemTables::Item& acItem, const std::string& acWanted) { return acWanted.compare(acItem.Key) > 0; });
    return it != std::end(ItemTables::kItems) && acKey == it->Key ? &*it : nullptr;
}

// 00012EB7, 12EB7 or 0x12EB7. The first two digits are the plugin's place in the load order, the same for everyone up to 04
const ItemTables::Item* FindById(std::string aText) noexcept
{
    if (aText.size() > 2 && aText[0] == '0' && (aText[1] == 'x' || aText[1] == 'X'))
        aText.erase(0, 2);
    if (aText.size() > 8 || !IsAll(aText, &isxdigit))
        return nullptr;
    const uint32_t cId = static_cast<uint32_t>(std::strtoul(aText.c_str(), nullptr, 16));
    if (cId >> 24 > 4)
        return nullptr;
    for (const auto& item : ItemTables::kItems)
    {
        if (item.File == cId >> 24 && item.Form == (cId & 0xFFFFFF))
            return &item;
    }
    return nullptr;
}

size_t Distance(const std::string& acA, const std::string& acB) noexcept
{
    std::vector<size_t> row(acB.size() + 1);
    for (size_t i = 0; i < row.size(); ++i)
        row[i] = i;
    for (size_t i = 1; i <= acA.size(); ++i)
    {
        size_t before = row[0];
        row[0] = i;
        for (size_t j = 1; j <= acB.size(); ++j)
        {
            const size_t cAbove = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, before + (acA[i - 1] == acB[j - 1] ? 0 : 1)});
            before = cAbove;
        }
    }
    return row.back();
}

// The item meant, or null with what to say about it
const ItemTables::Item* FindItem(const std::string& acText, std::string& aProblem) noexcept
{
    const std::string cKey = KeyOf(acText);
    if (cKey.empty())
    {
        aProblem = "Which item?";
        return nullptr;
    }
    if (const auto* pItem = FindByKey(cKey))
        return pItem;
    if (cKey.size() > 3 && cKey.back() == 's')
    {
        if (const auto* pItem = FindByKey(cKey.substr(0, cKey.size() - 1)))
            return pItem;
    }
    if (acText.find(' ') == std::string::npos)
    {
        if (const auto* pItem = FindById(acText))
            return pItem;
    }

    // Every word somewhere in the name
    std::vector<std::string> words;
    std::istringstream stream(acText);
    for (std::string word; stream >> word;)
    {
        if (std::string key = KeyOf(word); !key.empty())
            words.push_back(std::move(key));
    }
    std::vector<const ItemTables::Item*> matches;
    for (const auto& item : ItemTables::kItems)
    {
        const std::string_view cName(item.Key);
        if ((matches.empty() || cName != matches.back()->Key) && std::all_of(words.begin(), words.end(), [&](const std::string& acWord) { return cName.find(acWord) != std::string_view::npos; }))
            matches.push_back(&item);
    }
    if (matches.size() == 1)
        return matches.front();

    if (matches.empty())
    {
        // A typo: the closest names
        std::vector<std::pair<size_t, const ItemTables::Item*>> close;
        const size_t cMost = std::max<size_t>(2, cKey.size() / 4);
        for (const auto& item : ItemTables::kItems)
        {
            if (!close.empty() && std::string_view(item.Key) == close.back().second->Key)
                continue;
            if (const size_t cDistance = Distance(cKey, item.Key); cDistance <= cMost)
                close.emplace_back(cDistance, &item);
        }
        std::stable_sort(close.begin(), close.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });
        for (const auto& entry : close)
            matches.push_back(entry.second);
        if (matches.empty())
        {
            aProblem = "There is no item called \"" + acText + "\"";
            return nullptr;
        }
        aProblem = "There is no item called \"" + acText + "\". Did you mean: ";
    }
    else
    {
        std::stable_sort(matches.begin(), matches.end(), [](const auto* apA, const auto* apB) { return std::strlen(apA->Key) < std::strlen(apB->Key); });
        aProblem = std::to_string(matches.size()) + " items fit \"" + acText + "\": ";
    }
    constexpr size_t kShown = 12;
    for (size_t i = 0; i < matches.size() && i < kShown; ++i)
        aProblem += (i ? ", " : "") + std::string(matches[i]->Name);
    if (matches.size() > kShown)
        aProblem += ", ...";
    return nullptr;
}
} // namespace
void WorldStoreService::Give(const std::string& acLine) noexcept
{
    auto out = spdlog::get("ConOut");
    if (!IsEnabled())
    {
        out->error("/give only works with the shared world on");
        return;
    }

    std::vector<std::string> words;
    std::istringstream stream(acLine);
    for (std::string word; stream >> word;)
        words.push_back(std::move(word));
    if (words.size() < 2)
    {
        out->error("/give <player or all> <item name or id> [how many]     for example: /give playername ebony sword 1");
        return;
    }

    int64_t count = 1;
    if (words.size() > 2 && words.back().size() < 10 && IsAll(words.back(), &isdigit))
    {
        count = std::strtoll(words.back().c_str(), nullptr, 10);
        words.pop_back();
    }
    // A thing of any plugin: "TogetherRuneDragon.esp|802 Rune Scimitar". Whoever isn't here gets it as soon as they come.
    if (const auto cBar = words[1].find('|'); cBar != std::string::npos && cBar)
    {
        const std::string cId = words[1].substr(cBar + 1);
        if (cId.size() > 6 || !IsAll(cId, &isxdigit) || count < 1 || count > kMostItems)
        {
            out->warn("For example: /give playername TogetherRuneDragon.esp|802 Rune Scimitar");
            return;
        }
        std::string name;
        for (size_t i = 2; i < words.size(); ++i)
            name += (i > 2 ? " " : "") + words[i];
        const std::string cOwner = AccountKey(String(words[0].c_str()));
        std::error_code ec;
        if (!std::filesystem::exists(PlayersDir() / (cOwner + ".account"), ec))
        {
            out->warn("There is no account \"{}\"", words[0]);
            return;
        }
        std::ofstream(PlayersDir().parent_path() / "waiting-gifts.txt", std::ios::app | std::ios::binary) << cOwner << '\t' << words[1] << '\t' << count << '\t' << (name.empty() ? "gift" : name) << '\n';
        out->info("{} {} for {}", count, name, cOwner);
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            const auto it = m_accounts.find(pPlayer->GetConnectionId());
            if (it != m_accounts.end() && AccountKey(it->second.Name) == cOwner)
                SendGifts(pPlayer);
        }
        return;
    }

    std::string text = words[1];
    for (size_t i = 2; i < words.size(); ++i)
        text += " " + words[i];

    std::string problem;
    const auto* pItem = FindItem(text, problem);
    if (!pItem)
    {
        out->warn("{}", problem);
        return;
    }
    const int64_t cMost = pItem->File == 0 && pItem->Form == kGold ? kMostGold : kMostItems;
    if (count < 1 || count > cMost)
    {
        out->warn("Between 1 and {} at a time", cMost);
        return;
    }

    // Who: everyone in the world, or one player by login or character name, or the start of it
    const std::string cWho = KeyOf(words[0]);
    std::vector<Player*> exact, partial;
    std::string online;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto it = m_accounts.find(pPlayer->GetConnectionId());
        if (it == m_accounts.end() || !it->second.LoggedIn || !it->second.InWorld)
            continue;
        const std::string cAccount(it->second.Name.c_str(), it->second.Name.size());
        const std::string cLogin = KeyOf(cAccount);
        const std::string cName = KeyOf(std::string(pPlayer->GetUsername().c_str(), pPlayer->GetUsername().size()));
        online += (online.empty() ? "" : ", ") + cAccount;
        if (cWho == "all" || cWho == cLogin || cWho == cName)
            exact.push_back(pPlayer);
        else if (!cWho.empty() && (cLogin.rfind(cWho, 0) == 0 || cName.rfind(cWho, 0) == 0))
            partial.push_back(pPlayer);
    }
    const auto& cPlayers = exact.empty() ? partial : exact;
    if (cPlayers.empty() || (exact.empty() && partial.size() > 1))
    {
        out->warn("{} \"{}\" in the world. In it now: {}", cPlayers.empty() ? "There is no" : "More than one", words[0], online.empty() ? std::string("nobody") : online);
        return;
    }

    uint32_t modId = 0;
    if (!WorldFiles::ModNameToId(m_world, ItemTables::kFiles[pItem->File], modId))
    {
        out->warn("{} is from {}, which nobody here has loaded", pItem->Name, ItemTables::kFiles[pItem->File]);
        return;
    }

    if (!m_nextGiftId) // clients remember the ids they've had, so never the same ones after a server restart
        m_nextGiftId = kGiftBit | static_cast<uint32_t>(std::time(nullptr) & 0x7FFFFFFF);
    for (Player* pPlayer : cPlayers)
    {
        const String cAccount = m_accounts[pPlayer->GetConnectionId()].Name;
        Gift gift{};
        gift.Id = m_nextGiftId++;
        gift.Owner = AccountKey(cAccount);
        gift.Form = GameId(modId, pItem->Form);
        gift.Count = static_cast<int32_t>(count);
        gift.Name = pItem->Name;
        m_gifts.push_back(gift);
        out->info("Sending {} {} ({}:{:06X}) to {}", count, pItem->Name, ItemTables::kFiles[pItem->File], pItem->Form, cAccount.c_str());
        LogWorldEvent(pPlayer, "give", gift.Form, std::to_string(count) + " " + pItem->Name);
        SendGifts(pPlayer);
    }
}

void WorldStoreService::GiveOne(Player* apPlayer, const GameId& acForm, const std::string& acName, int32_t aCount, uint8_t aKind) noexcept
{
    const auto it = m_accounts.find(apPlayer->GetConnectionId());
    if (it == m_accounts.end() || !it->second.LoggedIn || !it->second.InWorld)
        return;
    if (!m_nextGiftId)
        m_nextGiftId = kGiftBit | static_cast<uint32_t>(std::time(nullptr) & 0x7FFFFFFF);
    Gift gift{};
    gift.Id = m_nextGiftId++;
    gift.Owner = AccountKey(it->second.Name);
    gift.Form = acForm;
    gift.Count = aCount;
    gift.Name = acName;
    gift.Kind = aKind;
    if (aKind && aKind != QuestReward::kFine && acName != "Payment" && std::any_of(m_gifts.begin(), m_gifts.end(), [&gift](const Gift& acGift) { return acGift.Owner == gift.Owner && acGift.Form == gift.Form && acGift.Kind == gift.Kind; }))
        return; // on its way already
    m_gifts.push_back(gift);
    LogWorldEvent(apPlayer, aKind == QuestReward::kUnlearn ? "unlearn" : aKind == QuestReward::kTakeBack ? "takeback" : aKind == QuestReward::kSpell ? "teach" : aKind == QuestReward::kImbue ? "imbue" : aKind == QuestReward::kFine ? "fine" : "give", gift.Form, std::to_string(aCount) + " " + acName);
    SendGifts(apPlayer);
}

// The gifts they don't have yet: a new one, or those from just before they dropped out
void WorldStoreService::SendGifts(Player* apPlayer) noexcept
{
    const auto it = m_accounts.find(apPlayer->GetConnectionId());
    if (it == m_accounts.end() || !it->second.LoggedIn || !it->second.InWorld)
        return;
    Account& account = it.value();
    const std::string cOwner = AccountKey(account.Name);

    // What has been waiting for them
    if (const auto cFile = PlayersDir().parent_path() / "waiting-gifts.txt"; std::filesystem::exists(cFile))
    {
        std::ifstream in(cFile, std::ios::binary);
        std::string rest;
        bool found = false;
        for (std::string line; std::getline(in, line);)
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            std::vector<std::string> parts;
            std::istringstream split(line);
            for (std::string part; std::getline(split, part, '\t');)
                parts.push_back(std::move(part));
            const auto cBar = parts.size() == 4 ? parts[1].find('|') : std::string::npos;
            uint32_t modId = 0;
            if (cBar == std::string::npos || parts[0] != cOwner || !WorldFiles::ModNameToId(m_world, parts[1].substr(0, cBar), modId))
            {
                if (!line.empty())
                    rest += line + "\n";
                continue;
            }
            if (!m_nextGiftId)
                m_nextGiftId = kGiftBit | static_cast<uint32_t>(std::time(nullptr) & 0x7FFFFFFF);
            Gift gift{};
            gift.Id = m_nextGiftId++;
            gift.Owner = cOwner;
            gift.Form = GameId(modId, static_cast<uint32_t>(std::strtoul(parts[1].c_str() + cBar + 1, nullptr, 16)));
            gift.Count = std::max(1, std::atoi(parts[2].c_str()));
            gift.Name = parts[3];
            // "/give <player> <plugin>|<id> teach" or "unlearn", for spells
            if (gift.Name == "teach")
                gift.Kind = QuestReward::kSpell;
            else if (gift.Name == "unlearn")
                gift.Kind = QuestReward::kUnlearn;
            m_gifts.push_back(gift);
            LogWorldEvent(apPlayer, "give", gift.Form, parts[2] + " " + parts[3]);
            spdlog::get("ConOut")->info("Sending {} {} ({}) to {}", gift.Count, gift.Name, parts[1], cOwner);
            found = true;
        }
        in.close();
        if (found)
            std::ofstream(cFile, std::ios::binary | std::ios::trunc) << rest;
    }

    NotifyQuestRewards notify{};
    for (const auto& gift : m_gifts)
    {
        if (gift.Owner != cOwner || !account.RewardsInFlight.insert(gift.Id).second)
            continue;
        QuestReward reward{};
        reward.Id = gift.Id;
        reward.RewardKind = gift.Kind;
        reward.Form = gift.Form;
        reward.Count = gift.Count;
        reward.QuestName = String(("gift: " + std::to_string(gift.Count) + " " + gift.Name).c_str());
        notify.Rewards.push_back(std::move(reward));
    }
    if (!notify.Rewards.empty())
        apPlayer->Send(notify);
}

// Their game says it gave them this. True when it was a gift, not a quest reward.
bool WorldStoreService::FinishGift(Account& aAccount, uint32_t aId) noexcept
{
    if (!(aId & kGiftBit))
        return false;
    aAccount.RewardsInFlight.erase(aId);
    const std::string cOwner = AccountKey(aAccount.Name);
    const auto it = std::find_if(m_gifts.begin(), m_gifts.end(), [&](const Gift& acGift) { return acGift.Id == aId && acGift.Owner == cOwner; });
    if (it != m_gifts.end())
    {
        spdlog::get("ConOut")->info("{} has the {} {}", aAccount.Name.c_str(), it->Count, it->Name);
        m_gifts.erase(it);
    }
    return true;
}
