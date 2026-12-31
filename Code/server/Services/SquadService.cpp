#include <Services/SquadService.h>
#include <Services/BattleService.h>
#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerEnterWorldEvent.h>
#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyChatMessageBroadcast.h>

#include <algorithm>

namespace
{
constexpr auto kLooksEvery = 1s;
constexpr auto kSaidTwice = 5s; // their game understood that one by itself
constexpr auto kIsReady = 3s; // a game that just came in has its people by then
const char* const s_whats[] = {"take in", "let go", "order", "then", "calm", "draw", "done", "lost"};
const char* const s_jobs[] = {"follow", "hold", "defend", "attack", "take", "patrol", "fall back", "line up"};
} // namespace

SquadService::SquadService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestSquad>>().connect<&SquadService::OnRequest>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&SquadService::OnUpdate>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&SquadService::OnPlayerLeave>(this);
    m_enterConnection = aDispatcher.sink<PlayerEnterWorldEvent>().connect<&SquadService::OnPlayerEnterWorld>(this);
}

void SquadService::Take(Player& aPlayer, const std::vector<uint32_t>& acMen) noexcept
{
    const auto cBody = aPlayer.GetCharacter();
    if (!cBody)
        return;
    RequestSquad request{};
    request.What = RequestSquad::kRecruit;
    for (const uint32_t cMan : acMen)
        request.Men.push_back(cMan);
    const uint32_t cLeader = aPlayer.GetId();
    if (!m_squads.Apply(cLeader, request).HasChanged)
        return;
    m_squads.SetLeader(cLeader, World::ToInteger(*cBody), aPlayer.GetUsername());
    Tell(cLeader);
    Say(aPlayer, std::to_string(acMen.size()) + (acMen.size() == 1 ? " soldier has" : " soldiers have") + " joined you.");
    spdlog::info("Squad: {} soldiers came to {}, leads {}", acMen.size(), aPlayer.GetUsername().c_str(), m_squads.CountOf(cLeader));
}

void SquadService::Rejoin(Player& aPlayer, uint32_t aMan, const std::optional<SquadStep>& acStep) noexcept
{
    const auto cBody = aPlayer.GetCharacter();
    if (!cBody)
        return;
    RequestSquad request{};
    request.What = RequestSquad::kRecruit;
    request.Men.push_back(aMan);
    const uint32_t cLeader = aPlayer.GetId();
    if (!m_squads.Apply(cLeader, request).HasChanged)
        return;
    if (acStep)
    {
        request.What = RequestSquad::kOrder;
        request.Step = *acStep;
        m_squads.Apply(cLeader, request);
    }
    m_squads.SetLeader(cLeader, World::ToInteger(*cBody), aPlayer.GetUsername());
    Tell(cLeader);
}

void SquadService::Send(uint32_t aLeader, const std::vector<uint32_t>& acMen, const SquadStep& acStep) noexcept
{
    RequestSquad request{};
    request.What = RequestSquad::kOrder;
    for (const uint32_t cMan : acMen)
        request.Men.push_back(cMan);
    request.Step = acStep;
    if (m_squads.Apply(aLeader, request).HasChanged)
        Tell(aLeader);
}

void SquadService::Strand(uint32_t aLeader, uint32_t aMan) noexcept
{
    if (!m_squads.Lose(aMan))
        return;
    Tell(aLeader);
    if (!m_squads.CountOf(aLeader))
        m_squads.Leave(aLeader);
}

size_t SquadService::CountOf(const Player& acPlayer) const noexcept
{
    return m_squads.CountOf(acPlayer.GetId());
}

void SquadService::Say(Player& aPlayer, const std::string& acText) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.PlayerName = "Orders";
    chat.ChatMessage = acText.c_str();
    aPlayer.Send(chat);
}

void SquadService::Tell(uint32_t aLeader) const noexcept
{
    if (const NotifySquad* pSquad = m_squads.Get(aLeader))
        GameServer::Get()->SendToPlayers(*pSquad);
}

void SquadService::OnRequest(const PacketEvent<RequestSquad>& acMessage) noexcept
{
    Player& player = *acMessage.pPlayer;
    const auto cBody = player.GetCharacter();
    if (!cBody || !m_world.valid(*cBody) || acMessage.Packet.What == RequestSquad::kPower || acMessage.Packet.What == RequestSquad::kOutpost || acMessage.Packet.What == RequestSquad::kMend) // that one is BattleService's
        return;
    RequestSquad request = acMessage.Packet;
    if (request.What != RequestSquad::kIsDone && request.What != RequestSquad::kIsLost)
        m_orderedAt[player.GetId()] = Clock::now();
    // Nobody leads another player, or somebody who is dead or gone
    if (request.What == RequestSquad::kRecruit)
    {
        request.Men.erase(std::remove_if(request.Men.begin(), request.Men.end(), [&](uint32_t aMan) {
            const auto cMan = static_cast<entt::entity>(aMan);
            const auto* pCharacter = m_world.valid(cMan) ? m_world.try_get<CharacterComponent>(cMan) : nullptr;
            return !pCharacter || pCharacter->IsPlayer() || pCharacter->IsDead();
        }), request.Men.end());
        // Commanders stay where they are, and so does everybody who serves somebody else
        const size_t cAsked = request.Men.size();
        size_t lent = 0;
        request.Men.erase(std::remove_if(request.Men.begin(), request.Men.end(), [&](uint32_t aMan) { return !m_world.ctx().at<BattleService>().MayJoin(player, aMan, &lent); }), request.Men.end());
        if (const size_t cStay = cAsked - request.Men.size())
            Say(player, std::to_string(cStay) + " of them won't come: commanders stay, and so do those who serve somebody else, unless they trust you (50 reputation, 10 men at most).");
    }
    const uint32_t cLeader = player.GetId();
    const Squads::Outcome cOutcome = m_squads.Apply(cLeader, request);
    if (!cOutcome.Why.empty())
        Say(player, cOutcome.Why);
    spdlog::info("Squad: {} {} {} men{}{}, leads {} in {} groups{}", player.GetUsername().c_str(), request.What < std::size(s_whats) ? s_whats[request.What] : "?", request.Men.size(),
        request.What == RequestSquad::kOrder || request.What == RequestSquad::kThen ? std::string(": ") + (request.Step.What < std::size(s_jobs) ? s_jobs[request.Step.What] : "?") : std::string{},
        request.Step.Name.empty() ? std::string{} : " " + std::string(request.Step.Name.c_str()), m_squads.CountOf(cLeader), m_squads.Get(cLeader) ? m_squads.Get(cLeader)->Groups.size() : 0, cOutcome.HasChanged ? "" : ", nothing changed");
    if (!cOutcome.HasChanged)
        return;
    m_squads.SetLeader(cLeader, World::ToInteger(*cBody), player.GetUsername());
    Tell(cLeader);
    if (!m_squads.CountOf(cLeader))
        m_squads.Leave(cLeader);
}

void SquadService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextLook)
        return;
    m_nextLook = cNow + kLooksEvery;
    std::vector<uint32_t> changed, lost;
    for (const auto& [leader, squad] : m_squads.All())
    {
        const size_t cBefore = lost.size();
        for (const NotifySquad::Man& man : squad.Men)
        {
            const auto cMan = static_cast<entt::entity>(man.Id);
            const auto* pCharacter = m_world.valid(cMan) ? m_world.try_get<CharacterComponent>(cMan) : nullptr;
            if (!pCharacter)
                m_world.ctx().at<BattleService>().Strand(man.Id); // unloaded, not dead: he comes after
            if (!pCharacter || pCharacter->IsDead())
                lost.push_back(man.Id);
        }
        if (lost.size() != cBefore)
            changed.push_back(leader);
    }
    for (const uint32_t cMan : lost)
        m_squads.Lose(cMan);
    for (const uint32_t cLeader : changed)
    {
        Tell(cLeader);
        if (!m_squads.CountOf(cLeader))
            m_squads.Leave(cLeader);
    }
    if (!m_tellsAllAt || cNow < *m_tellsAllAt)
        return;
    m_tellsAllAt.reset();
    for (const auto& [leader, _] : m_squads.All())
        Tell(leader);
}

void SquadService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    if (acEvent.pPlayer)
        m_orderedAt.erase(acEvent.pPlayer->GetId());
    const NotifySquad* pSquad = acEvent.pPlayer ? m_squads.Get(acEvent.pPlayer->GetId()) : nullptr;
    if (!pSquad)
        return;
    // Soldiers are still theirs and come when they log in again, the others stay where they are and are nobody's
    NotifySquad over = *pSquad;
    for (const auto& man : over.Men)
        m_world.ctx().at<BattleService>().Strand(man.Id);
    over.Men.clear();
    over.Groups.clear();
    m_squads.Leave(acEvent.pPlayer->GetId());
    GameServer::Get()->SendToPlayers(over, acEvent.pPlayer);
}

void SquadService::OnPlayerEnterWorld(const PlayerEnterWorldEvent&) noexcept
{
    m_tellsAllAt = Clock::now() + kIsReady;
}

std::string SquadService::Report() const noexcept
{
    std::string text;
    for (const auto& [_, squad] : m_squads.All())
    {
        text += fmt::format("{} leads {}:", squad.Who.c_str(), squad.Men.size());
        const auto cCount = [&](uint8_t aGroup) { return std::count_if(squad.Men.begin(), squad.Men.end(), [&](const NotifySquad::Man& acMan) { return acMan.Group == aGroup; }); };
        text += fmt::format(" {} follow", cCount(0));
        for (const NotifySquad::Group& group : squad.Groups)
            text += fmt::format(", group {}: {} {} {}", group.Id, cCount(group.Id), group.Steps.empty() || group.Steps.front().What >= std::size(s_jobs) ? "?" : s_jobs[group.Steps.front().What], group.Steps.empty() ? "" : group.Steps.front().Name.c_str());
        text += "\n";
    }
    return text.empty() ? "Nobody leads anybody\n" : text;
}

void SquadService::Report(std::multimap<std::string, std::string>& aFacts) const noexcept
{
    for (const auto& [_, squad] : m_squads.All())
        aFacts.emplace("leading", fmt::format("{}\t{}", squad.Who.c_str(), squad.Men.size()));
    for (const std::string& number : m_said)
        aFacts.emplace("wheelsaid", number);
}

std::string SquadService::TraitOf(uint32_t aMan) const noexcept
{
    for (const auto& [_, squad] : m_squads.All())
    {
        if (std::any_of(squad.Men.begin(), squad.Men.end(), [&](const NotifySquad::Man& acMan) { return acMan.Id == aMan; }))
            return "led:" + std::string(squad.Who.c_str());
    }
    return {};
}

bool SquadService::Hear(const std::vector<std::string>& acLine) noexcept
{
    if (acLine.empty() || acLine[0] != "wheelsay")
        return false;
    if (acLine.size() < 4 || acLine[1].empty() || acLine[1].size() > 20 || acLine[3].empty() || acLine[3].size() > 200)
        return true;
    if (m_said.size() > 50)
        m_said.clear();
    if (!m_said.insert(acLine[1]).second)
        return true;
    const std::string cLogin = acLine[2].substr(acLine[2][0] == '@' ? 1 : 0);
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (cLogin != pPlayer->GetUsername().c_str() || !CountOf(*pPlayer))
            continue;
        const auto cLast = m_orderedAt.find(pPlayer->GetId());
        const bool cIsKnown = cLast != m_orderedAt.end() && Clock::now() - cLast->second < kSaidTwice;
        spdlog::info("Squad: {} means \"{}\"{}", cLogin, acLine[3], cIsKnown ? ", and was understood already" : "");
        if (cIsKnown)
            break;
        NotifyChatMessageBroadcast chat{};
        chat.MessageType = kLocalChat;
        chat.PlayerName = pPlayer->GetUsername();
        chat.ChatMessage = acLine[3].c_str();
        pPlayer->Send(chat);
        break;
    }
    return true;
}
