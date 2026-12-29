#include <Services/WarTable.h>

#include <Services/War.h>
#include <Services/WorldStoreService.h> // WorldFiles

#include <GameServer.h>
#include <World.h>

#include <Game/Player.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <ChatMessageTypes.h>
#include <Structs/BattleGround.h>
#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>
#include <Structs/BattleSide.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace
{
constexpr size_t kNowhere = BattleRoad::kPlaces;
constexpr double kGift = 500.;                 // gold a courier carries to another side
constexpr uint32_t kBought = 20;               // soldiers that gold buys from an ally
constexpr double kRich = 3000., kDry = 300.; // a leader with that much helps an ally with less than this
constexpr uint32_t kLeadersEvery = 900;       // seconds somebody plays
constexpr const char* kKinds[] = {"shield", "sword", "two", "bow", "mage", "elite"};
constexpr const char* kQueued[] = {"shield", "sword", "two", "bow", "mage", "captain", "elite", "elite"}; // BattleSide::Kind

std::string Json(const std::string& acText)
{
    std::string out = "\"";
    for (const char c : acText)
    {
        if (c == '"' || c == '\\')
            out += '\\', out += c;
        else if (static_cast<unsigned char>(c) < 32)
            out += ' ';
        else
            out += c;
    }
    return out + "\"";
}

// The name they log in with. GetUsername is what their character is called
std::string Account(const Player& acPlayer)
{
    return GameServer::Get()->GetWorld().GetWorldStoreService().AccountOf(&acPlayer);
}

const char* KeyOf(size_t aPlace)
{
    const BattleMuster* pPost = BattleMuster::At(aPlace);
    return pPost ? pPost->cpName : nullptr;
}

size_t PlaceOf(const std::string& acKey)
{
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (const char* cpKey = KeyOf(place); cpKey && acKey == cpKey)
            return place;
    }
    return kNowhere;
}

const char* SideKey(uint8_t aSide)
{
    return aSide < BattleSide::All().size() ? BattleSide::All()[aSide].cpKey : "";
}

uint32_t Men(War& aWar, size_t aPlace)
{
    return aWar.CountDefenders(aPlace);
}

bool Owns(War& aWar, uint8_t aSide, size_t aPlace)
{
    const auto cHolder = aWar.HolderOf(aPlace);
    return cHolder && *cHolder == aSide;
}

bool IsAllied(War& aWar, uint8_t aSide, size_t aPlace)
{
    const auto cHolder = aWar.HolderOf(aPlace);
    return cHolder && *cHolder != aSide && aWar.GetRelation(aSide, *cHolder) == War::Relation::kAlly;
}

// Somebody is on the way there to take it, or fights there
bool IsAttacked(War& aWar, size_t aPlace)
{
    return std::any_of(aWar.GetArmies().begin(), aWar.GetArmies().end(), [aPlace](const War::Army& acArmy) {
        return acArmy.Why == War::Purpose::kAttack && acArmy.Is <= War::State::kSiege && acArmy.To == aPlace && acArmy.Left.value_or(acArmy.Walk.GetAlive()) > 0;
    });
}

// What War can tell since update 53 is asked for, what it can't yet is worked out here
struct Reserve
{
    uint32_t Idle{}, Patrol{}; // may leave, and walk around the place
    std::string WhyNot;        // nobody can be taken along. Empty: they can
};
Reserve ReserveOf(War& aWar, size_t aPlace)
{
    Reserve reserve;
    [&](auto& aAny) {
        if constexpr (requires { aAny.ReserveAt(uint8_t{}).WhyNot; })
        {
            const auto cThere = aAny.ReserveAt(static_cast<uint8_t>(aPlace));
            reserve = {static_cast<uint32_t>(cThere.Idle), static_cast<uint32_t>(cThere.Patrol), cThere.WhyNot};
        }
        else
        {
            const auto& posts = aAny.GetRules().Posts;
            const double cReady = aAny.ReadyAt(aPlace);
            reserve.Idle = static_cast<uint32_t>(std::max(0., std::floor(cReady - std::max<double>(cReady * posts.Stays, posts.Garrison))));
        }
    }(aWar);
    if (reserve.WhyNot.empty() && IsAttacked(aWar, aPlace))
        reserve.WhyNot = "they are under attack";
    return reserve;
}

// So many soldiers have room there
uint32_t MostAt(War& aWar, size_t aPlace)
{
    return [&](auto& aAny) -> uint32_t {
        if constexpr (requires { aAny.MostMenAt(uint8_t{}); })
            return static_cast<uint32_t>(aAny.MostMenAt(static_cast<uint8_t>(aPlace)));
        else
            return static_cast<uint32_t>(BattleMuster::At(aPlace)->Is == BattleMuster::Kind::kVillage ? aAny.GetRules().Posts.Village : aAny.GetRules().Posts.Most);
    }(aWar);
}

bool MarkRecruit(War::Command& aCommand)
{
    return [](auto& aAny) {
        if constexpr (requires { aAny.IsRecruit; })
            return aAny.IsRecruit = true;
        else
            return false;
    }(aCommand);
}

double Apart(size_t aOne, size_t aOther)
{
    const BattleMuster *pOne = BattleMuster::At(aOne), *pOther = BattleMuster::At(aOther);
    return pOne && pOther ? std::hypot(double(pOne->Middle.X - pOther->Middle.X), double(pOne->Middle.Y - pOther->Middle.Y)) : 1e12;
}

// The place of that side that is best to send from: close, and with men to spare
size_t BestFrom(War& aWar, uint8_t aSide, size_t aTo, bool aIsAlly = false)
{
    size_t best = kNowhere;
    double score = 1e30;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = aWar.HolderOf(place);
        if (place == aTo || !cHolder || *cHolder != aSide || !KeyOf(place))
            continue;
        const double cReady = aWar.ReadyAt(place);
        if (cReady < 8. || (aIsAlly && !ReserveOf(aWar, place).WhyNot.empty())) // an ally who is attacked keeps his men
            continue;
        if (const double cScore = (Apart(place, aTo) + 20000.) / (cReady + 10.); cScore < score)
            score = cScore, best = place;
    }
    return best;
}

const char* Words(War::Command::Kind aKind)
{
    switch (aKind)
    {
    case War::Command::Kind::kAttack: return "attack";
    case War::Command::Kind::kDefend: return "defend";
    case War::Command::Kind::kReinforce: return "reinforce";
    case War::Command::Kind::kPatrol: return "patrol";
    default: return "hold";
    }
}
} // namespace

int WarTable::SideOf(const std::string& acAccount) const noexcept
{
    const auto it = m_members.find(acAccount);
    return it == m_members.end() ? -1 : it->second;
}

void WarTable::Load(const std::filesystem::path& acFile) noexcept
{
    m_file = acFile;
    std::string text;
    if (!WorldFiles::Read(m_file, text))
        return;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::string word, first, second;
        fields >> word >> first >> second;
        if (word == "member" && BattleSide::Find(second) < BattleSide::All().size())
            m_members[first] = static_cast<uint8_t>(BattleSide::Find(second));
        else if (word == "stance" && PlaceOf(first) != kNowhere)
            m_stances[PlaceOf(first)] = second;
    }
}

void WarTable::Save() const noexcept
{
    std::string text = "# who is sworn to which side, and what each place was told to do\n";
    for (const auto& [account, side] : m_members)
        text += "member " + account + " " + SideKey(side) + "\n";
    for (const auto& [place, stance] : m_stances)
        text += std::string("stance ") + KeyOf(place) + " " + stance + "\n";
    WorldFiles::Write(m_file, text);
}

void WarTable::Say(uint8_t aSide, const std::string& acTag, const std::string& acText) noexcept
{
    m_news.push_front({aSide, acTag, acText});
    while (m_news.size() > 80)
        m_news.pop_back();
}

void WarTable::Join(War& aWar, const std::string& acAccount, uint8_t aSide) noexcept
{
    if (const int cNow = SideOf(acAccount); cNow >= 0)
    {
        Say(static_cast<uint8_t>(cNow), "Oath", "You serve one side only. Break your oath first.");
        return;
    }
    m_members[acAccount] = aSide;
    // Its own people welcome them, its enemies don't
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (side == aSide)
            aWar.SetStanding(side, acAccount, 80);
        else if (aWar.GetRelation(aSide, side) == War::Relation::kEnemy)
            aWar.SetStanding(side, acAccount, -60);
    }
    Say(aSide, "Oath", acAccount + " has sworn to the " + BattleSide::All()[aSide].cpMen + ".");
    Save();
}

bool WarTable::Order(War& aWar, const std::string& acAccount, const std::string& acKind, size_t aFrom, size_t aTo, uint32_t aCount, const std::string& acLed) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    War::Command command{};
    command.What = acKind == "attack" ? War::Command::Kind::kAttack : acKind == "defend" || acKind == "support" ? War::Command::Kind::kDefend : acKind == "patrol" ? War::Command::Kind::kPatrol : acKind == "hold" ? War::Command::Kind::kHold : War::Command::Kind::kReinforce;
    if (aFrom >= kNowhere)
        aFrom = command.What == War::Command::Kind::kPatrol || command.What == War::Command::Kind::kHold ? aTo : BestFrom(aWar, cSide, aTo);
    if (aTo >= kNowhere || aFrom >= kNowhere)
    {
        Say(cSide, "Refused", "Nobody has the men to spare.");
        return false;
    }
    const bool cIsAlly = IsAllied(aWar, cSide, aFrom);
    bool isRecruit = false;
    if (!cIsAlly && !Owns(aWar, cSide, aFrom))
    {
        Say(cSide, "Refused", std::string("The men at ") + War::NameOf(aFrom) + " don't answer to you.");
        return false;
    }
    // Of an ally only those are taken along who stand by or patrol, and nobody while he is attacked there
    if (cIsAlly)
    {
        std::string why = ReserveOf(aWar, aFrom).WhyNot;
        if (command.What == War::Command::Kind::kPatrol || command.What == War::Command::Kind::kHold)
            why = "your allies look after their own places";
        if (!why.empty())
        {
            Say(cSide, "Refused", std::string("Nobody can be recruited at ") + War::NameOf(aFrom) + ": " + why + ".");
            return false;
        }
        // To a place of your own they come for good, anywhere else they march as the ally's
        const bool cIsAttack = command.What == War::Command::Kind::kAttack;
        if (cIsAttack || Owns(aWar, cSide, aTo))
        {
            if (!cIsAttack)
                command.What = War::Command::Kind::kReinforce;
            isRecruit = MarkRecruit(command); // War doesn't take the ally for a player's side then
        }
    }
    command.Side = *aWar.HolderOf(aFrom); // an ally's men march as their own
    // An ally's commanders go on looking after themselves: asking them for men doesn't make their side a player's
    if (command.Side == cSide || (isRecruit && acLed.empty()))
        command.Player = acAccount;
    else if (!acLed.empty())
    {
        Say(cSide, "Refused", acLed + " leads the men of your own places only.");
        return false;
    }
    command.To = acLed; // empty: the commanders who are there
    command.From = static_cast<uint8_t>(aFrom);
    command.Target = static_cast<uint8_t>(aTo);
    command.Count = static_cast<uint16_t>(std::clamp<uint32_t>(aCount ? aCount : static_cast<uint32_t>(aWar.ReadyAt(aFrom) / 2.), 1, 250));
    std::string why;
    const uint32_t cId = aWar.Issue(command, why);
    if (!cId)
    {
        Say(cSide, "Refused", std::string(War::NameOf(aFrom)) + (aFrom == aTo ? std::string{} : std::string(" to ") + War::NameOf(aTo)) + ": " + why);
        return false;
    }
    m_asked[cId] = acAccount;
    while (m_asked.size() > 200)
        m_asked.erase(m_asked.begin());
    return true;
}

std::string WarTable::WhyNot(War& aWar, uint8_t aSide, uint8_t aAlly, size_t aPlace) const noexcept
{
    constexpr double kSoon = 480.; // seconds until somebody is at their own door
    const auto cHolder = aWar.HolderOf(aPlace);
    if (cHolder && *cHolder != aSide && aWar.GetRelation(aSide, *cHolder) != War::Relation::kAlly)
    {
        const auto cHow = *cHolder == aAlly ? War::Relation::kAlly : aWar.GetRelation(aAlly, *cHolder);
        if (cHow == War::Relation::kAlly)
            return "they won't fight their friends";
        if (cHow == War::Relation::kNeutral && aWar.GetFeelings(aAlly, aSide) < 50.)
            return std::string("they have no quarrel with the ") + BattleSide::All()[*cHolder].cpMen;
    }
    for (const War::Army& army : aWar.GetArmies())
    {
        const auto cOwner = army.To < kNowhere && army.To != aPlace ? aWar.HolderOf(army.To) : std::nullopt;
        if (army.Why == War::Purpose::kAttack && army.Is <= War::State::kSiege && cOwner && *cOwner == aAlly && aWar.TimeOf(army) < kSoon)
            return std::string("they are attacked themselves, at ") + War::NameOf(army.To);
    }
    return {};
}

std::string WarTable::LastSent(War& aWar) const noexcept
{
    const auto& issued = aWar.GetIssued();
    const auto it = m_asked.empty() ? issued.end() : issued.find(m_asked.rbegin()->first);
    if (it == issued.end())
        return {};
    const War::Army* const pArmy = it->second.Army ? aWar.Find(it->second.Army) : nullptr;
    const uint32_t cMen = pArmy ? pArmy->Walk.GetAlive() : it->second.Cmd.Count;
    const int cSeconds = pArmy ? static_cast<int>(std::ceil(aWar.TimeOf(*pArmy))) : 0;
    std::string text = std::to_string(cMen) + (cMen == 1 ? " man leaves " : " men leave ") + War::NameOf(it->second.Cmd.From) + " for " + War::NameOf(it->second.Cmd.Target);
    if (cSeconds > 0)
        text += ", there in " + std::to_string(cSeconds / 60) + ":" + (cSeconds % 60 < 10 ? "0" : "") + std::to_string(cSeconds % 60);
    return text + ".";
}

void WarTable::Ask(War& aWar, Player* apPlayer, const std::string& acAccount, const std::string& acWhat, const std::string& acWho, const std::string& acPlace) noexcept
{
    const int cSide = SideOf(acAccount);
    const size_t cPlace = PlaceOf(acPlace);
    std::string text;
    if (cSide < 0)
        text = "You serve no side yet. Close the map and press K to swear to one.";
    else if (cPlace != kNowhere)
    {
        std::deque<News> before;
        before.swap(m_news); // what is said from here on is the answer
        if (acWhat == "help")
            CallAllies(aWar, acAccount, cPlace, BattleSide::Find(acWho));
        else if (acWhat == "send")
        {
            const auto cHolder = aWar.HolderOf(cPlace);
            const bool cIsOurs = cHolder && (*cHolder == cSide || aWar.GetRelation(static_cast<uint8_t>(cSide), *cHolder) == War::Relation::kAlly);
            if (Order(aWar, acAccount, cIsOurs ? "reinforce" : "attack", kNowhere, cPlace, 0))
                Say(static_cast<uint8_t>(cSide), "Order", LastSent(aWar));
        }
        for (auto it = m_news.rbegin(); it != m_news.rend(); ++it)
        {
            if (it->Side == cSide)
                text += (text.empty() ? "" : "\n") + it->Text;
        }
        for (News& item : before)
            m_news.push_back(std::move(item));
        while (m_news.size() > 80)
            m_news.pop_back();
    }
    if (text.empty())
        return;
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = ChatMessageType::kSystemMessage;
    chat.PlayerName = "War map";
    chat.ChatMessage = text.c_str();
    apPlayer->Send(chat);
}

void WarTable::CallAllies(War& aWar, const std::string& acAccount, size_t aPlace, size_t aOnly) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const auto cHolder = aWar.HolderOf(aPlace);
    // An enemy's place is attacked together, any other is defended
    const char* cpWhat = cHolder && *cHolder != cSide && aWar.GetRelation(cSide, *cHolder) == War::Relation::kEnemy ? "attack" : "defend";
    uint32_t came = 0;
    for (uint8_t ally = 0; ally < BattleSide::All().size(); ++ally)
    {
        if (ally == cSide || aWar.GetRelation(cSide, ally) != War::Relation::kAlly || (aOnly < BattleSide::All().size() && ally != aOnly))
            continue;
        ++came;
        if (const std::string cWhy = WhyNot(aWar, cSide, ally, aPlace); !cWhy.empty())
        {
            Say(cSide, "Courier", std::string("The ") + BattleSide::All()[ally].cpMen + " say no: " + cWhy + ".");
            continue;
        }
        const size_t cFrom = BestFrom(aWar, ally, aPlace, true);
        if (cFrom >= kNowhere)
        {
            Say(cSide, "Courier", std::string("The ") + BattleSide::All()[ally].cpMen + " have nobody to spare.");
            continue;
        }
        const auto cCount = static_cast<uint32_t>(std::ceil(aWar.ReadyAt(cFrom) / 3.));
        if (Order(aWar, acAccount, cpWhat, cFrom, aPlace, cCount)) // else it was said why not
            Say(cSide, "Courier", std::string("The ") + BattleSide::All()[ally].cpMen + " say yes: " + LastSent(aWar));
    }
    if (!came)
        Say(cSide, "Courier", aOnly < BattleSide::All().size() ? std::string("The ") + BattleSide::All()[aOnly].cpMen + " are not your allies." : std::string("You have no allies."));
}

void WarTable::Courier(War& aWar, const std::string& acAccount, const std::string& acWhat, uint8_t aOther) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    const std::string cThem = BattleSide::All()[aOther].cpMen;
    if (aOther == cSide)
        return;
    if (acWhat == "ally" || acWhat == "peace")
    {
        const auto& reply = aWar.Propose(++m_envoy, cSide, aOther, acWhat == "ally" ? War::Relation::kAlly : War::Relation::kNeutral);
        Say(cSide, "Courier", "The " + cThem + (reply.IsYes ? " agree" : " refuse") + (reply.Why.empty() ? std::string(".") : ": " + reply.Why));
    }
    else if (acWhat == "gold")
    {
        Say(cSide, "Gold", aWar.Give(cSide, aOther, kGift) ? "500 gold goes to the " + cThem + "." : std::string("Your war chest doesn't hold 500 gold."));
    }
    else if (acWhat == "trade")
        Trade(aWar, cSide, aOther);
}

// Gold for soldiers: they come from the seller's best place to the buyer's that needs them most
void WarTable::Trade(War& aWar, uint8_t aSide, uint8_t aOther) noexcept
{
    const std::string cThem = BattleSide::All()[aOther].cpMen;
    const double cPrice = std::round(kBought * aWar.GetTreasury().PriceOf(aOther)); // what training them cost
    const std::string cAsked = std::to_string(static_cast<long long>(cPrice));
    size_t to = kNowhere;
    double least = 1e30;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = aWar.HolderOf(place);
        if (cHolder && *cHolder == aSide && KeyOf(place) && Men(aWar, place) < least)
            least = Men(aWar, place), to = place;
    }
    const size_t cFrom = to < kNowhere ? BestFrom(aWar, aOther, to, true) : kNowhere;
    if (cFrom >= kNowhere || aWar.ReadyAt(cFrom) < kBought)
        Say(aSide, "Trade", "The " + cThem + " have no soldiers to sell now.");
    else if (!aWar.Give(aSide, aOther, cPrice))
        Say(aSide, "Trade", "They ask " + cAsked + " gold for 20 soldiers. Your war chest is short.");
    else
    {
        War::Command command{};
        command.What = War::Command::Kind::kReinforce;
        command.Side = aOther;
        command.From = static_cast<uint8_t>(cFrom);
        command.Target = static_cast<uint8_t>(to);
        command.Count = kBought;
        std::string why;
        if (aWar.Issue(command, why))
        {
            Say(aSide, "Trade", "20 soldiers of the " + cThem + " set out for " + War::NameOf(to) + ".");
            Say(aOther, "Trade", std::string("The ") + BattleSide::All()[aSide].cpMen + " paid " + cAsked + " gold for 20 of your soldiers. They march to " + War::NameOf(to) + ".");
        }
        else
        {
            aWar.Give(aOther, aSide, cPrice);
            Say(aSide, "Trade", "They can't send them: " + why);
        }
    }
}

// The leaders deal with each other too: gold to an ally who has run dry, soldiers bought when an army is coming.
// A side that a player is sworn to is left alone, so its war chest isn't spent behind their back.
void WarTable::Leaders(War& aWar) noexcept
{
    const auto cCount = static_cast<uint8_t>(BattleSide::All().size());
    for (uint8_t side = 0; side < cCount; ++side)
    {
        if (std::any_of(m_members.begin(), m_members.end(), [side](const auto& acMember) { return acMember.second == side; }))
            continue;
        const double cGold = aWar.GetTreasury().Of(side).Chest;
        if (cGold < kRich)
            continue;
        const bool cThreatened = std::any_of(aWar.GetArmies().begin(), aWar.GetArmies().end(), [&](const War::Army& acArmy) {
            const auto cOwner = acArmy.To < kNowhere ? aWar.HolderOf(acArmy.To) : std::nullopt;
            return acArmy.Why == War::Purpose::kAttack && acArmy.Is <= War::State::kSiege && cOwner && *cOwner == side;
        });
        for (uint8_t other = 0; other < cCount; ++other)
        {
            if (other == side || aWar.GetRelation(side, other) != War::Relation::kAlly)
                continue;
            if (cThreatened)
            {
                Trade(aWar, side, other);
                break;
            }
            bool holds = false;
            for (size_t place = 0; place < kNowhere && !holds; ++place)
                holds = aWar.HolderOf(place) == std::optional<uint8_t>(other);
            if (holds && aWar.GetTreasury().Of(other).Chest < kDry && aWar.Give(side, other, kGift))
            {
                Say(side, "Gold", std::string("Your leader sends 500 gold to the ") + BattleSide::All()[other].cpMen + ".");
                Say(other, "Gold", std::string("The ") + BattleSide::All()[side].cpMen + " send you 500 gold.");
                break;
            }
        }
    }
}

void WarTable::Stance(War& aWar, const std::string& acAccount, size_t aPlace, const std::string& acStance) noexcept
{
    const auto cSide = static_cast<uint8_t>(SideOf(acAccount));
    if (!Owns(aWar, cSide, aPlace) || (acStance != "hold" && acStance != "recruit" && acStance != "stage" && acStance != "patrol"))
        return;
    const uint8_t cHolder = *aWar.HolderOf(aPlace);
    if (acStance == "recruit")
    {
        aWar.SetPaused(cHolder, static_cast<uint8_t>(aPlace), false);
        m_paused.erase(aPlace);
    }
    if (acStance == "patrol")
    {
        if (!Order(aWar, acAccount, "patrol", aPlace, aPlace, static_cast<uint32_t>(aWar.ReadyAt(aPlace) / 2.)))
            return; // it was said why, the place keeps what it was told before
    }
    else
        Order(aWar, acAccount, "hold", aPlace, aPlace, static_cast<uint32_t>(std::max(1., aWar.ReadyAt(aPlace))));
    // Gather: half of the men of the two closest places come here
    if (acStance == "stage")
    {
        std::vector<std::pair<double, size_t>> closest;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cOwner = aWar.HolderOf(place);
            if (place != aPlace && cOwner && *cOwner == cHolder && KeyOf(place) && aWar.ReadyAt(place) >= 16.)
                closest.emplace_back(Apart(place, aPlace), place);
        }
        std::sort(closest.begin(), closest.end());
        for (size_t i = 0; i < closest.size() && i < 2; ++i)
            Order(aWar, acAccount, "reinforce", closest[i].second, aPlace, static_cast<uint32_t>(aWar.ReadyAt(closest[i].second) / 2.));
    }
    if (acStance == "hold")
        m_stances.erase(aPlace);
    else
        m_stances[aPlace] = acStance;
    Save();
}

void WarTable::Hear(War& aWar, Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept
{
    std::istringstream line(acLine);
    std::vector<std::string> words;
    for (std::string word; words.size() < 8 && line >> word;)
        words.push_back(word.substr(0, 64));
    if (words.empty())
        return;
    const auto cWord = [&](size_t aAt) { return aAt < words.size() ? words[aAt] : std::string{}; };
    const auto cNumber = [&](size_t aAt) { return static_cast<uint32_t>(std::clamp(std::strtol(cWord(aAt).c_str(), nullptr, 10), 0l, 1000000l)); };
    const std::string cWhat = words[0];
    if (cWhat == "shut")
    {
        m_viewers.erase(apPlayer->GetId());
        return;
    }
    if (cWhat == "map")
    {
        Ask(aWar, apPlayer, acAccount, cWord(1), cWord(2), cWord(3));
        return;
    }
    const int cSide = SideOf(acAccount);
    if (cWhat == "join")
    {
        if (const size_t cWanted = BattleSide::Find(cWord(1)); cWanted < BattleSide::All().size())
            Join(aWar, acAccount, static_cast<uint8_t>(cWanted));
    }
    else if (cWhat != "open" && cSide >= 0)
    {
        if (cWhat == "leave")
        {
            aWar.SetStanding(static_cast<uint8_t>(cSide), acAccount, -20);
            Say(static_cast<uint8_t>(cSide), "Oath", acAccount + " has broken their oath.");
            aWar.SetCommander(static_cast<uint8_t>(cSide), acAccount, false);
            m_members.erase(acAccount);
            Save();
        }
        else if (cWhat == "sign") // up as a commander, or 0: no longer
        {
            const bool cIsOn = cWord(1) == "1";
            aWar.SetCommander(static_cast<uint8_t>(cSide), acAccount, cIsOn);
            Say(static_cast<uint8_t>(cSide), "Command", acAccount + (cIsOn ? " takes command and waits for orders." : " has laid down their command."));
        }
        else if (cWhat == "order")
            Order(aWar, acAccount, cWord(1), PlaceOf(cWord(2)), PlaceOf(cWord(3)), cNumber(4), cWord(5));
        else if (cWhat == "reinforce" || cWhat == "support" || cWhat == "defend")
        {
            const size_t cPlace = PlaceOf(cWord(1));
            const auto cOwner = cPlace < kNowhere ? aWar.HolderOf(cPlace) : std::nullopt;
            const bool cIsOurs = cOwner && (*cOwner == cSide || aWar.GetRelation(static_cast<uint8_t>(cSide), *cOwner) == War::Relation::kAlly);
            Order(aWar, acAccount, cWhat == "support" && !cIsOurs ? "attack" : cWhat, kNowhere, cPlace, 0);
        }
        else if (cWhat == "help" && PlaceOf(cWord(2)) != kNowhere)
            CallAllies(aWar, acAccount, PlaceOf(cWord(2)), BattleSide::Find(cWord(1))); // "all", or one side
        else if (cWhat == "courier")
        {
            const size_t cOther = BattleSide::Find(cWord(2));
            if (cOther >= BattleSide::All().size())
                return;
            if (cWord(1) == "help")
            {
                // The place of yours that an army is closest to
                size_t threatened = kNowhere;
                double soonest = 1e30;
                for (const War::Army& army : aWar.GetArmies())
                {
                    const auto cOwner = army.To < kNowhere ? aWar.HolderOf(army.To) : std::nullopt;
                    if (army.Why == War::Purpose::kAttack && cOwner && *cOwner == cSide && aWar.TimeOf(army) < soonest)
                        soonest = aWar.TimeOf(army), threatened = army.To;
                }
                const size_t cFrom = threatened < kNowhere ? BestFrom(aWar, static_cast<uint8_t>(cOther), threatened, true) : kNowhere;
                if (threatened >= kNowhere)
                    Say(static_cast<uint8_t>(cSide), "Courier", "Nobody is marching on you now.");
                else if (cFrom >= kNowhere)
                    Say(static_cast<uint8_t>(cSide), "Courier", std::string("The ") + BattleSide::All()[cOther].cpMen + " have nobody to spare.");
                else
                    Order(aWar, acAccount, "defend", cFrom, threatened, static_cast<uint32_t>(std::ceil(aWar.ReadyAt(cFrom) / 3.)));
            }
            else
                Courier(aWar, acAccount, cWord(1), static_cast<uint8_t>(cOther));
        }
        else if (const size_t cPlace = PlaceOf(cWord(1)); cPlace != kNowhere && Owns(aWar, static_cast<uint8_t>(cSide), cPlace)) // what an ally trains is his own business
        {
            const uint8_t cHolder = *aWar.HolderOf(cPlace);
            const auto cAt = static_cast<uint8_t>(cPlace);
            if (cWhat == "stance")
                Stance(aWar, acAccount, cPlace, cWord(2));
            else if (cWhat == "pause")
            {
                m_paused[cPlace] = cWord(2) == "1";
                aWar.SetPaused(cHolder, cAt, cWord(2) == "1");
            }
            else if (cWhat == "want")
            {
                std::array<uint8_t, 6> mix{};
                std::vector<int> wants(6, 0);
                std::istringstream list(cWord(2));
                std::string item;
                for (size_t i = 0; i < 6 && std::getline(list, item, ','); ++i)
                    wants[i] = item == "1";
                // What is wanted comes three times as often, the others still come
                for (size_t i = 0; i < 6; ++i)
                    mix[i] = static_cast<uint8_t>((i == 4 || i == 5 ? 1 : 4) * (wants[i] ? 3 : 1));
                if (aWar.SetMix(cHolder, cAt, mix))
                    m_wants[cPlace] = wants;
            }
            else if (cWhat == "commander")
            {
                std::string why;
                if (!aWar.Appoint(cHolder, cAt, why))
                    Say(static_cast<uint8_t>(cSide), "Refused", std::string("No commander for ") + War::NameOf(cPlace) + ": " + why);
            }
        }
    }
    // Every word from the screen is answered at once
    m_viewers[apPlayer->GetId()] = {acAccount, 2};
    Send(aWar, apPlayer, acAccount);
}

void WarTable::Tick(War& aWar, const std::vector<Player*>& acPlayers) noexcept
{
    if (++m_leaders >= kLeadersEvery)
    {
        m_leaders = 0;
        Leaders(aWar);
    }
    Tell(aWar, acPlayers);
    std::erase_if(m_viewers, [&](const auto& acEntry) { return std::none_of(acPlayers.begin(), acPlayers.end(), [&](const Player* apPlayer) { return apPlayer->GetId() == acEntry.first; }); });
    for (Player* pPlayer : acPlayers)
    {
        const auto it = m_viewers.find(pPlayer->GetId());
        if (it == m_viewers.end() || --it->second.Wait > 0)
            continue;
        it->second.Wait = 2;
        Send(aWar, pPlayer, it->second.Account);
    }
}

void WarTable::Tell(War& aWar, const std::vector<Player*>& acPlayers) noexcept
{
    m_online.clear();
    std::map<std::string, Player*> players;
    for (Player* pPlayer : acPlayers)
        players[Account(*pPlayer)] = pPlayer;
    for (const auto& [account, pPlayer] : players)
        m_online.insert(account);

    const auto& issued = aWar.GetIssued();
    std::erase_if(m_told, [&](const auto& acEntry) { return !issued.contains(acEntry.first); });
    for (const auto& [id, order] : issued)
    {
        const War::Command& command = order.Cmd;
        const auto it = command.To.empty() ? players.end() : players.find(command.To);
        if (it == players.end() || command.From >= kNowhere || command.Target >= kNowhere)
            continue;
        const int cState = static_cast<int>(order.Status);
        const auto cTold = m_told.find(id);
        if (cTold != m_told.end() && cTold->second == cState)
            continue;
        const bool cIsNew = cTold == m_told.end();
        m_told[id] = cState;
        const std::string cWhere = War::NameOf(command.Target), cBy = command.Player.empty() ? std::string("Your leader") : command.Player == command.To ? std::string("You") : command.Player;
        std::string text;
        if (order.Status == War::Status::kDone)
            text = "Your order is carried out: " + cWhere + ".";
        else if (order.Status == War::Status::kLost)
            text = "Your order for " + cWhere + " has failed" + (order.Why.empty() ? std::string{} : ": " + order.Why) + ".";
        else if (cIsNew)
            text = cBy + (cBy == "You" ? " take " : " orders you: take ") + std::to_string(command.Count) + " men from " + War::NameOf(command.From) + " and " + Words(command.What) + " " + cWhere + ". They wait for you there, 15 minutes at most.";
        else
            text = "Your order for " + cWhere + " has changed" + (order.Why.empty() ? std::string{} : ": " + order.Why) + ".";
        NotifyChatMessageBroadcast chat{};
        chat.MessageType = ChatMessageType::kSystemMessage;
        chat.PlayerName = "War";
        chat.ChatMessage = text.c_str();
        it->second->Send(chat);
    }
}

void WarTable::Send(War& aWar, Player* apPlayer, const std::string& acAccount) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = ChatMessageType::kSystemMessage;
    chat.PlayerName = "WarTable";
    chat.ChatMessage = State(aWar, acAccount).c_str();
    apPlayer->Send(chat);
}

std::string WarTable::State(War& aWar, const std::string& acAccount) const noexcept
{
    const auto& sides = BattleSide::All();
    const int cMine = SideOf(acAccount);
    const auto cWhole = [](double aValue) { return std::to_string(static_cast<long long>(std::max(0., std::floor(aValue)))); };
    const auto cIsMine = [&](size_t aPlace) { return cMine >= 0 && Owns(aWar, static_cast<uint8_t>(cMine), aPlace); };
    const auto cIsAllied = [&](size_t aPlace) { return cMine >= 0 && IsAllied(aWar, static_cast<uint8_t>(cMine), aPlace); };

    std::string captains; // players of this side who signed up as commanders
    bool isCaptain = false;
    if (cMine >= 0)
    {
        for (const std::string& account : aWar.PlayerCommanders(static_cast<uint8_t>(cMine)))
        {
            isCaptain = isCaptain || account == acAccount;
            captains += std::string(captains.empty() ? "" : ",") + "{\"name\":" + Json(account) + ",\"online\":" + (m_online.contains(account) ? "true" : "false") + "}";
        }
    }

    std::string out = "{\"me\":{\"name\":" + Json(acAccount) + ",\"side\":" + (cMine < 0 ? std::string("null") : Json(SideKey(static_cast<uint8_t>(cMine)))) + ",\"commander\":" + (isCaptain ? "true" : "false") + "},\"captains\":[" + captains + "],";

    // Everybody's men: at home in their places and on the road
    std::vector<double> soldiers(sides.size(), 0.);
    for (size_t place = 0; place < kNowhere; ++place)
    {
        if (const auto cHolder = aWar.HolderOf(place); cHolder && KeyOf(place) && *cHolder < sides.size())
            soldiers[*cHolder] += Men(aWar, place);
    }
    for (const War::Army& army : aWar.GetArmies())
    {
        if (army.Side < sides.size())
            soldiers[army.Side] += army.Left.value_or(army.Walk.GetAlive());
    }

    out += "\"sides\":{";
    for (uint8_t side = 0; side < sides.size(); ++side)
    {
        std::string allies, enemies;
        for (uint8_t other = 0; other < sides.size(); ++other)
        {
            if (other == side)
                continue;
            const auto cHow = aWar.GetRelation(side, other);
            if (cHow == War::Relation::kAlly)
                allies += (allies.empty() ? "" : ",") + Json(SideKey(other));
            else if (cHow == War::Relation::kEnemy)
                enemies += (enemies.empty() ? "" : ",") + Json(SideKey(other));
        }
        const char* cpHow = cMine < 0 ? "neutral" : side == cMine ? "own" : aWar.GetRelation(static_cast<uint8_t>(cMine), side) == War::Relation::kAlly ? "ally" : aWar.GetRelation(static_cast<uint8_t>(cMine), side) == War::Relation::kEnemy ? "enemy" : "neutral";
        out += (side ? "," : "") + Json(SideKey(side)) + ":{\"gold\":" + cWhole(aWar.GetTreasury().Of(side).Chest) + ",\"soldiers\":" + cWhole(soldiers[side]) + ",\"relation\":\"" + cpHow + "\",\"allies\":[" + allies + "],\"enemies\":[" + enemies + "]}";
    }

    out += "},\"places\":{";
    bool first = true;
    for (size_t place = 0; place < kNowhere; ++place)
    {
        const char* cpKey = KeyOf(place);
        const auto cHolder = aWar.HolderOf(place);
        if (!cpKey || !cHolder || *cHolder >= sides.size())
            continue;
        const BattleMuster* pPost = BattleMuster::At(place);
        const auto cAt = static_cast<uint8_t>(place);
        const bool cIsVillage = pPost->Is == BattleMuster::Kind::kVillage, cIsTown = place < BattleGround::All().size() || cIsVillage;
        out += (first ? "" : ",") + Json(cpKey) + ":{\"owner\":" + Json(SideKey(*cHolder)) + ",\"men\":" + std::to_string(Men(aWar, place));
        first = false;
        out += ",\"cap\":" + std::to_string(MostAt(aWar, place));
        out += ",\"barracks\":" + std::to_string(aWar.BarracksOf(static_cast<size_t>(pPost - BattleMuster::All().data())));
        out += ",\"income\":" + cWhole(cIsTown ? aWar.TaxOf(place) * 24. : 0.);
        if (cIsMine(place) || cIsAllied(place))
        {
            const Reserve cReserve = ReserveOf(aWar, place);
            out += ",\"ready\":" + std::to_string(cReserve.Idle) + ",\"patrol\":" + std::to_string(cReserve.Patrol);
            if (cIsAllied(place) && !cReserve.WhyNot.empty())
                out += ",\"no\":" + Json(cReserve.WhyNot);
            const auto cKinds = aWar.MenByKind(*cHolder, cAt);
            const auto cNext = aWar.NextOf(*cHolder, cAt);
            out += ",\"kinds\":[";
            for (size_t i = 0; i < cKinds.size(); ++i)
                out += (i ? "," : "") + std::to_string(cKinds[i]);
            out += "],\"commanders\":" + std::to_string(aWar.CommandersAt(*cHolder, cAt)) + ",\"need\":" + std::to_string(aWar.CommandersNeeded(*cHolder, cAt));
            if (!cIsMine(place))
            {
                out += "}";
                continue;
            }
            if (cNext.seconds >= 0.)
                out += ",\"next\":" + cWhole(std::ceil(cNext.seconds)) + ",\"queue\":[\"" + kQueued[cNext.kind & 7] + "\"]";
            if (const auto it = m_paused.find(place); it != m_paused.end() && it->second)
                out += ",\"paused\":true";
            if (const auto it = m_stances.find(place); it != m_stances.end())
                out += ",\"stance\":" + Json(it->second);
            if (const auto it = m_wants.find(place); it != m_wants.end())
            {
                out += ",\"want\":[";
                for (size_t i = 0; i < it->second.size(); ++i)
                    out += (i ? "," : "") + std::to_string(it->second[i]);
                out += "]";
            }
        }
        out += "}";
    }

    // Armies on their way, and what is under attack
    std::string armies, attacks;
    std::map<std::pair<size_t, uint8_t>, std::pair<double, uint32_t>> comes; // place and side: how soon, how many
    for (const War::Army& army : aWar.GetArmies())
    {
        if (army.Is > War::State::kSiege || army.To >= kNowhere || !KeyOf(army.To))
            continue;
        const uint32_t cMen = army.Left.value_or(army.Walk.GetAlive());
        if (!cMen)
            continue;
        if (army.Why == War::Purpose::kAttack)
        {
            const double cIn = army.Is == War::State::kSiege ? 0. : aWar.TimeOf(army);
            auto [it, isNew] = comes.try_emplace({army.To, army.Side}, cIn, 0u);
            it->second.first = std::min(it->second.first, cIn);
            it->second.second += cMen;
        }
        const auto cHead = army.Walk.IsOn() ? army.Walk.Head() : std::nullopt;
        std::string trail, ahead = Json(KeyOf(army.To));
        for (const size_t cPlace : army.Trail)
        {
            if (const char* cpKey = KeyOf(cPlace))
                trail += (trail.empty() ? "" : ",") + Json(cpKey);
        }
        if (const char* cpKey = army.From < kNowhere ? KeyOf(army.From) : nullptr)
            trail += (trail.empty() ? "" : ",") + Json(cpKey);
        if (const char* cpKey = army.Then < kNowhere ? KeyOf(army.Then) : nullptr)
            ahead += "," + Json(cpKey);
        armies += std::string(armies.empty() ? "" : ",") + "{\"id\":" + std::to_string(army.Id) + ",\"side\":" + Json(SideKey(army.Side)) + ",\"n\":" + std::to_string(cMen) + ",\"trail\":[" + trail + "],\"ahead\":[" + ahead + "]";
        if (cHead)
            armies += ",\"x\":" + std::to_string(static_cast<long>(cHead->X)) + ",\"y\":" + std::to_string(static_cast<long>(cHead->Y));
        armies += "}";
    }
    for (const auto& [at, what] : comes)
        attacks += std::string(attacks.empty() ? "" : ",") + "{\"at\":" + Json(KeyOf(at.first)) + ",\"by\":" + Json(SideKey(at.second)) + ",\"eta\":" + cWhole(what.first) + ",\"att\":" + std::to_string(what.second) + ",\"def\":" + std::to_string(Men(aWar, at.first)) + "}";

    // Orders: the player's own side and, from their leader, what he does himself
    std::string orders, news, duty;
    if (cMine >= 0)
    {
        std::vector<std::string> mine, leader;
        for (const auto& [id, issued] : aWar.GetIssued())
        {
            const War::Command& command = issued.Cmd;
            const auto cAsker = m_asked.find(id);
            const bool cIsMine = command.Player == acAccount || (cAsker != m_asked.end() && cAsker->second == acAccount);
            const bool cIsOurs = command.Side == cMine || cIsMine;
            if (!cIsOurs || command.From >= kNowhere || command.Target >= kNowhere || !KeyOf(command.From) || !KeyOf(command.Target))
                continue;
            const std::string cText = std::to_string(command.Count) + " men, " + (command.From == command.Target ? std::string{} : std::string(War::NameOf(command.From)) + " → ") + War::NameOf(command.Target) + ", " + Words(command.What) + (command.To.empty() ? std::string{} : ", led by " + command.To);
            const char* cpState = issued.Status == War::Status::kChanged ? "changed" : issued.Status == War::Status::kDone ? "done" : issued.Status == War::Status::kLost ? "lost" : "accepted";
            // What this player was told to do themselves
            if (command.To == acAccount && (issued.Status == War::Status::kAccepted || issued.Status == War::Status::kChanged))
                duty += std::string(duty.empty() ? "" : ",") + "{\"at\":" + Json(KeyOf(command.Target)) + ",\"from\":" + Json(KeyOf(command.From)) + ",\"what\":\"" + Words(command.What) + "\",\"men\":" + std::to_string(command.Count) + ",\"by\":" + Json(command.Player) + ",\"why\":" + Json(issued.Why) + "}";
            if (command.Player.empty() && !cIsMine)
                leader.push_back("{\"tag\":\"Leader\",\"text\":" + Json(cText + (issued.Why.empty() ? std::string{} : ". " + issued.Why)) + "}");
            else
                mine.push_back(std::string("{\"state\":\"") + cpState + "\",\"text\":" + Json(cText) + ",\"why\":" + Json(issued.Why) + "}");
        }
        for (size_t i = 0; i < mine.size() && i < 12; ++i)
            orders += (i ? "," : "") + mine[mine.size() - 1 - i];
        int count = 0;
        for (const News& item : m_news)
        {
            if (item.Side == cMine && count++ < 10)
                news += std::string(news.empty() ? "" : ",") + "{\"tag\":" + Json(item.Tag) + ",\"text\":" + Json(item.Text) + "}";
        }
        for (size_t i = 0; i < leader.size() && i < 8; ++i)
            news += std::string(news.empty() ? "" : ",") + leader[leader.size() - 1 - i];
    }

    std::string prices;
    const std::string cPrice = cWhole(cMine >= 0 ? aWar.GetTreasury().PriceOf(static_cast<uint8_t>(cMine)) : 0.);
    for (const char* cpKind : kKinds)
        prices += std::string(prices.empty() ? "" : ",") + "\"" + cpKind + "\":" + cPrice;

    return out + "},\"armies\":[" + armies + "],\"attacks\":[" + attacks + "],\"orders\":[" + orders + "],\"duty\":[" + duty + "],\"log\":[" + news + "],\"prices\":{" + prices + "}}";
}
