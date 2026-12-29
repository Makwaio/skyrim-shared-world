#include <Services/NpcWires.h>
#include <Services/WorldStoreService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <algorithm>
#include <random>

namespace
{
constexpr auto kEvery = std::chrono::milliseconds(50);
constexpr float kClose = 900.f;     // of its middle, and half its length
constexpr float kOneStep = 450.f;   // more than that between two looks isn't walking
constexpr float kJumpsOver = 38.f;  // feet this high above the cord
constexpr float kBelow = 90.f;      // on another floor
constexpr float kOnHorse = 170.f;   // the horse went first, the rider is meant

std::string KeyOf(World& aWorld, entt::entity aWho) noexcept
{
    const auto* pForm = aWorld.try_get<FormIdComponent>(aWho);
    std::string mod;
    if (!pForm || !WorldFiles::ModIdToName(aWorld, pForm->Id.ModId, mod))
        return {};
    std::transform(mod.begin(), mod.end(), mod.begin(), [](unsigned char aChar) { return static_cast<char>(std::tolower(aChar)); });
    return fmt::format("{}_{:x}", mod, pForm->Id.BaseId);
}

// Where on the cord a step crosses it, 0 to 1
bool Crosses(const glm::vec2& acFrom, const glm::vec2& acTo, const glm::vec2& acA, const glm::vec2& acB, float& aPart, float& aStep) noexcept
{
    const glm::vec2 cStep = acTo - acFrom, cCord = acB - acA, cAway = acA - acFrom;
    const float cCross = cStep.x * cCord.y - cStep.y * cCord.x;
    if (std::abs(cCross) < 0.001f)
        return false;
    aStep = (cAway.x * cCord.y - cAway.y * cCord.x) / cCross;
    aPart = (cAway.x * cStep.y - cAway.y * cStep.x) / cCross;
    return aStep >= 0.f && aStep <= 1.f && aPart >= 0.f && aPart <= 1.f;
}
} // namespace

void NpcWires::Set(const std::string& acName, const glm::vec3& acFrom, const glm::vec3& acTo, std::set<std::string> aKnownBy, std::set<std::string> aCanFall) noexcept
{
    auto& wire = m_wires[acName];
    if (wire.From != acFrom || wire.To != acTo)
        wire = {acFrom, acTo};
    wire.KnownBy = std::move(aKnownBy);
    wire.CanFall = std::move(aCanFall);
}

std::vector<NpcWires::Tripped> NpcWires::Update(World& aWorld) noexcept
{
    static std::mt19937 s_random{std::random_device{}()};
    std::vector<Tripped> tripped;
    const auto cNow = std::chrono::steady_clock::now();
    if (m_wires.empty() || cNow < m_next)
        return tripped;
    m_next = cNow + kEvery;

    std::map<entt::entity, bool> players;
    for (const Player* pPlayer : aWorld.GetPlayerManager())
        if (pPlayer->GetCharacter())
            players[*pPlayer->GetCharacter()] = true;

    for (auto it = m_wires.begin(); it != m_wires.end();)
    {
        Wire& wire = it->second;
        const glm::vec3 cMiddle = (wire.From + wire.To) / 2.f;
        const float cClose = kClose + glm::distance(wire.From, wire.To) / 2.f;
        std::map<uint32_t, glm::vec3> now;
        entt::entity falls = entt::null;
        for (const auto entity : aWorld.view<CharacterComponent, MovementComponent, CellIdComponent>())
        {
            const auto& cell = aWorld.get<CellIdComponent>(entity);
            const glm::vec3 cAt = aWorld.get<MovementComponent>(entity).Position;
            if (cell.IsInInteriorCell() || cell.WorldSpaceId.BaseId != 0x3C || glm::distance(cAt, cMiddle) > cClose || aWorld.get<CharacterComponent>(entity).IsDead())
                continue;
            const uint32_t cId = World::ToInteger(entity);
            now[cId] = cAt;
            const auto cLast = wire.Last.find(cId);
            float part = 0.f, step = 0.f;
            if (falls != entt::null || cLast == wire.Last.end() || cLast->second == cAt || glm::distance(cLast->second, cAt) > kOneStep || !Crosses(cLast->second, cAt, wire.From, wire.To, part, step))
                continue;
            const float cAbove = glm::mix(cLast->second.z, cAt.z, step) - glm::mix(wire.From.z, wire.To.z, part);
            if (cAbove > kJumpsOver || cAbove < -kBelow)
                continue;
            if (!players.count(entity))
            {
                const auto [notices, isNew] = wire.Notices.try_emplace(cId, false);
                if (isNew)
                    notices->second = wire.KnownBy.count(KeyOf(aWorld, entity)) || !wire.CanFall.count(KeyOf(aWorld, entity)) || std::uniform_int_distribution<int>(0, 1)(s_random);
                // Whoever sits on it decides, not the horse
                const bool cIsRidden = std::any_of(players.begin(), players.end(), [&](const auto& acPlayer) { const auto* pAt = aWorld.try_get<MovementComponent>(acPlayer.first); return pAt && glm::distance(pAt->Position, cAt) < kOnHorse; });
                if (notices->second && !cIsRidden)
                    continue;
            }
            falls = entity;
        }
        wire.Last = std::move(now);
        if (falls == entt::null)
        {
            ++it;
            continue;
        }
        if (!players.count(falls))
        {
            const glm::vec3 cAt = aWorld.get<MovementComponent>(falls).Position;
            for (const auto& [player, isOne] : players)
                if (const auto* pAt = aWorld.try_get<MovementComponent>(player); pAt && glm::distance(pAt->Position, cAt) < kOnHorse)
                    falls = player;
        }
        tripped.push_back({it->first, falls, players.count(falls) != 0});
        it = m_wires.erase(it);
    }
    return tripped;
}
