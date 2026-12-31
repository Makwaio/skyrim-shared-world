#include <Services/GoreService.h>

#include <Components.h>
#include <GameServer.h>
#include <Services/DragonbornService.h>
#include <World.h>

#include <Events/CharacterSpawnedEvent.h>
#include <Messages/NotifyCut.h>
#include <Messages/PlayerRespawnRequest.h>
#include <Messages/RequestCut.h>
#include <Structs/GoreCuts.h>

#include <console/Setting.h>

#include <algorithm>
#include <array>

extern Console::Setting<bool> bGore;
extern Console::Setting<uint32_t> uGoreChance;

namespace
{
constexpr auto kOncePer = 20s;    // for the same body, by whoever tells of it
constexpr float kFarthest = 6000.f;
constexpr float kArmorHolds = 0.5f; // the heaviest makes it so much less likely
constexpr float kHeaviest = 500.f;

// Of 100 deadly blows so many take something off: a normal one, a power attack
constexpr std::array<std::array<float, 2>, GoreCut::kWeaponMax> kChances{{{0.f, 0.f}, {6.f, 12.f}, {28.f, 50.f}, {32.f, 55.f}, {45.f, 75.f}, {50.f, 80.f}, {75.f, 100.f}}};
constexpr float kSecond = 0.18f; // of the two-handed ones takes a second part along
} // namespace

GoreService::GoreService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestCut>>().connect<&GoreService::OnRequest>(this);
    m_respawnConnection = aDispatcher.sink<PacketEvent<PlayerRespawnRequest>>().connect<&GoreService::OnRespawn>(this);
    m_spawnedConnection = aDispatcher.sink<CharacterSpawnedEvent>().connect<&GoreService::OnSpawned>(this);
}

uint16_t GoreService::Pick(const RequestCut& acBlow, uint32_t aPercent, std::function<float()> aDice) noexcept
{
    using namespace GoreCut;
    if (acBlow.Weapon >= kWeaponMax || !aPercent)
        return 0;
    if (acBlow.Height == kThroat && acBlow.Weapon && (acBlow.Parts & Bit(kHead)))
        return Bit(kHead);
    const bool cIsTwoHanded = acBlow.Weapon >= kGreatsword;
    const float cArmor = 1.f - kArmorHolds * std::min(static_cast<float>(acBlow.Armor) / kHeaviest, 1.f);
    if (aDice() * 100.f >= kChances[acBlow.Weapon][acBlow.IsPower] * cArmor * static_cast<float>(aPercent) / 100.f)
        return 0;

    // Where the blow went counts, but a fight isn't an operation
    const float cHigh = static_cast<float>(std::min<uint8_t>(acBlow.Height, 100)) / 100.f;
    const float cUp = 0.5f + cHigh, cDown = 1.5f - cHigh;
    const auto cSide = [&](bool aIsLeft) { return !acBlow.Side ? 1.f : (acBlow.Side == 1) == aIsLeft ? 1.6f : 0.4f; };
    std::array<float, kPartMax> weights{};
    weights[kHead] = (cIsTwoHanded ? 34.f : 40.f) * cUp;
    weights[kLeftArm] = 7.f * cUp * cSide(true);
    weights[kRightArm] = 7.f * cUp * cSide(false);
    weights[kLeftForearm] = 11.f * cSide(true);
    weights[kRightForearm] = 11.f * cSide(false);
    weights[kLeftLeg] = 5.f * cDown * cSide(true);
    weights[kRightLeg] = 5.f * cDown * cSide(false);
    weights[kLeftShin] = 8.f * cDown * cSide(true);
    weights[kRightShin] = 8.f * cDown * cSide(false);
    // Only a strong two-handed blow, but a godsword goes right through (29/12)
    weights[kHalf] = acBlow.Weapon == kCleaver ? (acBlow.IsPower ? 110.f : 60.f) : cIsTwoHanded && acBlow.IsPower ? 36.f : 0.f;
    if (acBlow.Weapon == kDagger)
        for (const uint8_t part : {kLeftArm, kRightArm, kLeftLeg, kRightLeg, kLeftShin, kRightShin})
            weights[part] = 0.f;

    uint16_t gone = 0, parts = 0;
    const int cMost = cIsTwoHanded && aDice() < kSecond ? 2 : 1;
    for (int i = 0; i < cMost; ++i)
    {
        float all = 0.f;
        for (uint8_t part = 0; part < kPartMax; ++part)
        {
            // Nothing twice, and no whole arm once its hand lies somewhere else
            if (!(acBlow.Parts & Bit(part)) || (gone & kGoesAlong[part]) || (gone && part == kHalf))
                weights[part] = 0.f;
            all += weights[part];
        }
        if (all <= 0.f)
            break;
        float at = aDice() * all;
        uint8_t picked = kPartMax;
        for (uint8_t part = 0; part < kPartMax; ++part)
        {
            if (weights[part] <= 0.f)
                continue;
            picked = part;
            if ((at -= weights[part]) < 0.f)
                break;
        }
        parts |= Bit(picked);
        gone |= kGoesAlong[picked];
    }
    return parts;
}

void GoreService::Tell(entt::entity aWho, uint16_t aParts, bool aIsOld, uint8_t aWay, uint8_t aForce) noexcept
{
    NotifyCut notify{};
    notify.ActorId = World::ToInteger(aWho);
    notify.Parts = aParts;
    notify.IsOld = aIsOld;
    notify.Way = aWay;
    notify.Force = aForce;
    notify.Seed = m_random();
    GameServer::Get()->SendToPlayersInRange(notify, aWho, nullptr);
}

void GoreService::OnRequest(const PacketEvent<RequestCut>& acMessage) noexcept
{
    const RequestCut& cBlow = acMessage.Packet;
    const auto cWho = static_cast<entt::entity>(cBlow.ActorId);
    if (!bGore || !m_world.valid(cWho))
        return;
    auto* pWho = m_world.try_get<CharacterComponent>(cWho);
    const auto* pIs = m_world.try_get<MovementComponent>(cWho);
    const auto cSender = acMessage.pPlayer->GetCharacter();
    const auto* pSender = cSender && m_world.valid(*cSender) ? m_world.try_get<MovementComponent>(*cSender) : nullptr;
    if (!pWho || pWho->IsDragon() || pWho->IsMount() || pWho->Cuts || !pIs || !pSender || glm::distance(static_cast<const glm::vec3&>(pIs->Position), static_cast<const glm::vec3&>(pSender->Position)) > kFarthest)
        return;

    // Two games may tell of the same death, and the dice are only thrown once for it
    const auto cNow = Clock::now();
    std::erase_if(m_thrown, [&](const auto& acOne) { return cNow > acOne.second; });
    if (!m_thrown.try_emplace(cBlow.ActorId, cNow + kOncePer).second)
        return;

    std::uniform_real_distribution<float> dice(0.f, 1.f);
    const uint16_t cParts = Pick(cBlow, uGoreChance.value_as<uint32_t>(), [&]() { return dice(m_random); });
    spdlog::info("Gore: {:X} killed with weapon kind {}{}, armor {}, height {}: parts {:X}", cBlow.ActorId, cBlow.Weapon, cBlow.IsPower ? " (power attack)" : "", cBlow.Armor, cBlow.Height, cParts);
    if (!cParts)
        return;
    pWho->Cuts = cParts;
    if (const auto* pForm = m_world.try_get<FormIdComponent>(cWho); pForm && !pWho->IsPlayer() && pForm->Id.ModId != ~0u)
        m_known[{pForm->Id.ModId, pForm->Id.BaseId}] = cParts;
    const uint8_t cForce = static_cast<uint8_t>((cBlow.IsPower ? 150 : 90) + (cBlow.Weapon >= GoreCut::kGreatsword ? 60 : 0) + dice(m_random) * 40.f);
    Tell(cWho, cParts, false, cBlow.Way, cForce);
}

void GoreService::Cut(entt::entity aWho, uint16_t aParts, uint8_t aWay, uint8_t aForce) noexcept
{
    auto* pWho = m_world.valid(aWho) ? m_world.try_get<CharacterComponent>(aWho) : nullptr;
    if (!bGore || !pWho || pWho->IsDragon() || pWho->IsMount() || pWho->Cuts)
        return;
    pWho->Cuts = aParts;
    m_thrown[World::ToInteger(aWho)] = Clock::now() + kOncePer;
    if (const auto* pForm = m_world.try_get<FormIdComponent>(aWho); pForm && !pWho->IsPlayer() && pForm->Id.ModId != ~0u)
        m_known[{pForm->Id.ModId, pForm->Id.BaseId}] = aParts;
    Tell(aWho, aParts, false, aWay, aForce);
}

void GoreService::OnDeath(entt::entity aWho, bool aIsDead) noexcept
{
    if (aIsDead)
        return;
    auto* pWho = m_world.try_get<CharacterComponent>(aWho);
    m_thrown.erase(World::ToInteger(aWho));
    if (const auto* pForm = m_world.try_get<FormIdComponent>(aWho))
        m_known.erase({pForm->Id.ModId, pForm->Id.BaseId});
    if (!pWho || !pWho->Cuts)
        return;
    pWho->Cuts = 0;
    Tell(aWho, 0, true, 0, 0);
}

void GoreService::OnRespawn(const PacketEvent<PlayerRespawnRequest>& acMessage) noexcept
{
    if (const auto cBody = acMessage.pPlayer->GetCharacter(); cBody && m_world.valid(*cBody))
        OnDeath(*cBody, false);
}

void GoreService::OnSpawned(const CharacterSpawnedEvent& acEvent) noexcept
{
    const auto* pForm = m_world.try_get<FormIdComponent>(acEvent.Entity);
    auto* pWho = m_world.try_get<CharacterComponent>(acEvent.Entity);
    if (!bGore || !pForm || !pWho || pWho->IsPlayer() || pWho->Cuts)
        return;
    const auto cIt = m_known.find({pForm->Id.ModId, pForm->Id.BaseId});
    if (cIt == m_known.end())
        return;
    if (!pWho->IsDead())
    {
        m_known.erase(cIt);
        return;
    }
    pWho->Cuts = cIt->second;
    Tell(acEvent.Entity, cIt->second, true, 0, 0);
}
