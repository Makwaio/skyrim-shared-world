#include <TiltedOnlinePCH.h>

#include "CourierBirds.h"

#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Components/TESModel.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/References.h>
#include <Events/ProjectileLaunchedEvent.h>
#include <Games/TES.h>
#include <Messages/NotifyBattle.h>
#include <Messages/RequestBattle.h>
#include <PlayerCharacter.h>
#include <Structs/GridCellCoords.h>
#include <World.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace
{
using namespace std::chrono_literals;

constexpr uint32_t kSkyrim = 0x3C;
constexpr uint32_t kBase = 0x4398E;       // a thing of the makers of the game that stands nowhere (FXExternalEmittanceExample), it gets our bird as its model
constexpr uint32_t kDeadHawk = 0x105821;  // what the game leaves of one of its own, with feathers in it
constexpr const char* kModel = "Together\\CourierBird.nif";
constexpr float kNear = 9000.f, kFar = 10000.f; // from there on there's a bird, and from there on there's none
constexpr float kHand = 130.f;            // over the ground, where somebody lets it go
constexpr float kHigh = 950.f;            // over the player who sees it pass
constexpr float kClimbs = 9000.f;         // it takes so much of the way to get up there, and down again
constexpr float kAhead = 0.2f;            // it's always on the way to where it should be this much later
constexpr auto kStep = 80ms;
constexpr auto kLies = 180s;
constexpr float kTestWay = 9000.f;
constexpr uint32_t kTest = 0xFFFFFF00;
constexpr float kArrow = 3600.f;          // an arrow of a bow drawn all the way, units a second
constexpr float kBolt = 2000.f;           // what a spell throws
constexpr float kDrop = 240.f;            // what an arrow loses of its height, units a second each second
constexpr float kHit = 100.f;             // so close to the middle of the bird counts
constexpr float kFlight = 3.f;            // seconds a shot is followed

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

template <class TType, class... TArgs> void Call(const char* acpType, const char* acpName, const TType* apThis, TArgs... aArgs) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName); pFunction && apThis)
    {
        const PapyrusFunction<void, TType, TArgs...> cFunction(pFunction);
        cFunction(apThis, std::move(aArgs)...);
    }
}

glm::vec3 PlaceOf(const TESObjectREFR* apRef) noexcept
{
    return {apRef->position.x, apRef->position.y, apRef->position.z};
}

// Only what is still that thing: the numbers of references made for a moment are given out again
TESObjectREFR* StillThere(uint32_t aRef, uint32_t aBase) noexcept
{
    auto* pRef = aRef ? Cast<TESObjectREFR>(TESForm::GetById(aRef)) : nullptr;
    return pRef && !pRef->IsDeleted() && pRef->IsTemporary() && pRef->baseForm && pRef->baseForm->formID == aBase ? pRef : nullptr;
}

void Take(uint32_t aRef, uint32_t aBase) noexcept
{
    if (TESObjectREFR* pRef = StillThere(aRef, aBase))
    {
        pRef->Disable();
        pRef->Delete();
    }
}

TESForm* BirdForm() noexcept
{
    static const bool s_isThere = [] {
        std::error_code error;
        if (!std::filesystem::exists(std::filesystem::path("Data") / "meshes" / "Together" / "CourierBird.nif", error))
        {
            spdlog::warn("Birds: there is no {}", kModel);
            return false;
        }
        auto* pModel = Cast<TESModel>(TESForm::GetById(kBase));
        if (!pModel)
            return false;
        pModel->name.Set(kModel);
        return true;
    }();
    return s_isThere ? TESForm::GetById(kBase) : nullptr;
}

float Smooth(float aPart) noexcept
{
    const float cPart = std::clamp(aPart, 0.f, 1.f);
    return cPart * cPart * (3.f - 2.f * cPart);
}
} // namespace

CourierBirds::CourierBirds(TransportService& aTransport) noexcept
    : m_transport(aTransport)
{
}

CourierBirds::~CourierBirds() noexcept = default;

void CourierBirds::Shot(const ProjectileLaunchedEvent& acEvent) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || acEvent.ShooterID != pPlayer->formID)
        return;
    std::scoped_lock _(m_shotLock);
    if (m_shots.size() < 8)
        m_shots.push_back({{acEvent.Origin.x, acEvent.Origin.y, acEvent.Origin.z}, acEvent.ZAngle, acEvent.XAngle, std::clamp(acEvent.Power, 0.35f, 1.f), acEvent.AmmoID != 0});
}

float CourierBirds::Meets(const Flying& acShot, const Bird& acBird, float aTime, float& aNearest) noexcept
{
    const float cSpeed = acShot.IsArrow ? kArrow * acShot.Power : kBolt, cDrop = acShot.IsArrow ? kDrop : 0.f;
    const glm::vec3 cWay{std::sin(acShot.Heading) * std::cos(acShot.Pitch), std::cos(acShot.Heading) * std::cos(acShot.Pitch), -std::sin(acShot.Pitch)};
    glm::vec3 last = acShot.From - PlaceAt(acBird, aTime, acBird.Height);
    aNearest = glm::length(last);
    for (int i = 1; i <= static_cast<int>(kFlight * 100.f); ++i)
    {
        const float cAfter = static_cast<float>(i) / 100.f;
        const glm::vec3 cShot = acShot.From + cWay * (cSpeed * cAfter) - glm::vec3(0.f, 0.f, 0.5f * cDrop * cAfter * cAfter);
        const glm::vec3 cApart = cShot - PlaceAt(acBird, aTime + cAfter, acBird.Height);
        // Between two of those an arrow goes farther than the bird is wide: the closest point of that piece counts
        const glm::vec3 cStep = cApart - last;
        const float cPart = std::clamp(-glm::dot(last, cStep) / std::max(glm::dot(cStep, cStep), 0.001f), 0.f, 1.f);
        aNearest = std::min(aNearest, glm::length(last + cStep * cPart));
        if (aNearest < kHit)
            return cAfter;
        last = cApart;
    }
    return -1.f;
}

// Up from the hand of whoever sends it, straight ahead as high as this player sees it best, and down to where it's awaited
glm::vec3 CourierBirds::PlaceAt(const Bird& acBird, float aTime, float aGround) noexcept
{
    const float cPart = std::clamp(aTime / std::max(acBird.All, 0.1f), 0.f, 1.f);
    glm::vec3 at = glm::mix(acBird.From, acBird.To, cPart);
    const float cWay = glm::distance(glm::vec2(acBird.From), glm::vec2(acBird.To)), cClimbs = std::min(kClimbs, cWay / 2.f);
    const float cUp = Smooth(cWay * cPart / std::max(cClimbs, 1.f)), cDown = Smooth(cWay * (1.f - cPart) / std::max(cClimbs, 1.f));
    const float cHigh = aGround + kHigh;
    at.z = glm::mix(acBird.From.z + kHand, cHigh, cUp);
    if (cPart > 0.5f)
        at.z = glm::mix(acBird.To.z + kHand, cHigh, cDown);
    at.z += 25.f * std::sin(aTime * 1.7f);
    return at;
}

void CourierBirds::Hear(const NotifyBattle& acMessage) noexcept
{
    const auto cNow = Clock::now();
    for (const auto& carrier : acMessage.Carriers)
    {
        if (carrier.What != NotifyBattle::Carrier::kBird)
            continue;
        const bool cIsNew = !m_birds.contains(carrier.Id);
        if (cIsNew && carrier.Is != NotifyBattle::Carrier::kFlies)
            continue; // it was over before this player heard of it
        Bird& bird = m_birds[carrier.Id];
        bird.Heard = cNow;
        const float cOver = static_cast<float>(carrier.All) - static_cast<float>(carrier.Seconds);
        if (cIsNew)
        {
            bird.From = {static_cast<float>(carrier.X), static_cast<float>(carrier.Y), static_cast<float>(carrier.Z)};
            bird.To = {static_cast<float>(carrier.ToX), static_cast<float>(carrier.ToY), static_cast<float>(carrier.ToZ)};
            bird.All = static_cast<float>(std::max(carrier.All, 1u));
        }
        // What the message took is nothing. Every game goes by its own clock from then on, unless it's far off
        const float cHas = std::chrono::duration<float>(cNow - bird.Began).count();
        if (cIsNew || std::abs(cHas - cOver) > 3.f)
            bird.Began = cNow - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(cOver));
        bird.IsDead = carrier.Is == NotifyBattle::Carrier::kShot;
        bird.IsOver = carrier.Is == NotifyBattle::Carrier::kThere;
    }
}

TESObjectREFR* CourierBirds::Appear(const glm::vec3& acAt) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESForm* pBase = BirdForm();
    TESWorldSpace* pWorld = pPlayer->GetWorldSpace();
    const auto cCoords = GridCellCoords::CalculateGridCellCoords(acAt.x, acAt.y);
    TESObjectCELL* pCell = pWorld ? pWorld->GetCellForMove(cCoords.X, cCoords.Y) : nullptr;
    TESObjectREFR* pRef = pBase && pCell ? Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pPlayer, pBase, 1, false, false) : nullptr;
    if (!pRef)
        return nullptr;
    NiPoint3 at;
    at.x = acAt.x, at.y = acAt.y, at.z = acAt.z;
    pRef->MoveTo(pCell, at);
    return pRef;
}

// What's left of it falls to the ground, with the feathers the game's own hawks have
void CourierBirds::Fall(Bird& aBird) noexcept
{
    TESObjectREFR* pRef = StillThere(aBird.Ref, kBase);
    TESForm* pDead = TESForm::GetById(kDeadHawk);
    if (pRef && pRef->GetNiNode() && pDead)
    {
        if (const auto* pBody = Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pRef, pDead, 1, false, false))
            m_fallen.emplace_back(pBody->formID, Clock::now());
        spdlog::info("Birds: one falls at {:.0f} {:.0f} {:.0f}", pRef->position.x, pRef->position.y, pRef->position.z);
    }
    Take(std::exchange(aBird.Ref, 0), kBase);
}

void CourierBirds::Update() noexcept
{
    std::vector<Flying> shots;
    {
        std::scoped_lock _(m_shotLock);
        shots.swap(m_shots);
    }
    const auto cNow = Clock::now();
    std::erase_if(m_fallen, [&](const auto& acOne) {
        if (cNow - acOne.second < kLies)
            return false;
        Take(acOne.first, kDeadHawk);
        return true;
    });
    if (m_birds.empty())
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || SharedCharacter::IsLoadingScreenUp())
        return;
    const TESWorldSpace* pWorld = pPlayer->GetWorldSpace();
    const bool cIsOutside = pWorld && pWorld->formID == kSkyrim;
    const glm::vec3 cHere = PlaceOf(pPlayer);

    for (auto it = m_birds.begin(); it != m_birds.end();)
    {
        auto& [id, bird] = *it;
        const float cTime = std::chrono::duration<float>(cNow - bird.Began).count();
        for (const Flying& shot : shots)
        {
            if (!bird.Ref || bird.IsDead || bird.HitAt != Clock::time_point{})
                break;
            float nearest = 0.f;
            const float cAfter = Meets(shot, bird, cTime, nearest);
            if (cAfter >= 0.f)
                bird.HitAt = cNow + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(cAfter));
            spdlog::info("Birds: a shot of this player {} number {}, {:.0f} from it after {:.2f} s", cAfter >= 0.f ? "hits" : "misses", id, nearest, cAfter);
        }
        if (!bird.IsDead && bird.HitAt != Clock::time_point{} && cNow >= bird.HitAt)
        {
            spdlog::info("Birds: this player has hit number {}", id);
            bird.IsDead = true;
            if (!bird.IsTest)
            {
                RequestBattle request{};
                request.City = 0xFF;
                request.Bird = id;
                m_transport.Send(request);
            }
        }
        if (bird.IsDead)
            Fall(bird);
        if (bird.IsDead || bird.IsOver || cTime > bird.All + 1.f)
        {
            Take(bird.Ref, kBase);
            // The number stays known for a moment, so a late message doesn't bring it back
            bird.Ref = 0;
            it = cTime > bird.All + 60.f ? m_birds.erase(it) : std::next(it);
            continue;
        }
        ++it;
        if (cNow < bird.Next)
            continue;
        bird.Next = cNow + kStep;
        // Hills make it climb, but never at once
        bird.Height = bird.Height == 0.f ? cHere.z : bird.Height + std::clamp(cHere.z - bird.Height, -12.f, 12.f);
        const glm::vec3 cIs = PlaceAt(bird, cTime, bird.Height);
        const float cFar = glm::distance(glm::vec2(cIs), glm::vec2(cHere));
        TESObjectREFR* pRef = StillThere(bird.Ref, kBase);
        if (!cIsOutside || cFar > kFar)
        {
            Take(std::exchange(bird.Ref, 0), kBase);
            bird.Height = 0.f;
            continue;
        }
        if (!pRef)
        {
            if (cFar < kNear)
            {
                pRef = Appear(cIs);
                bird.Ref = pRef ? pRef->formID : 0;
                bird.Told = cNow;
                bird.Next = cNow + (pRef ? kStep : 2s);
                spdlog::info("Birds: number {} appears as {:X} at {:.0f} {:.0f} {:.0f}, {:.0f} away", id, bird.Ref, cIs.x, cIs.y, cIs.z, cFar);
            }
            continue;
        }
        if (!pRef->GetNiNode()) // still being loaded, or the land it was over isn't any more
        {
            if (cNow - bird.Told > 4s)
                Take(std::exchange(bird.Ref, 0), kBase);
            continue;
        }
        bird.Told = cNow;
        const glm::vec3 cAim = PlaceAt(bird, cTime + kAhead, bird.Height), cWay = cAim - cIs;
        const float cTurn = glm::degrees(std::atan2(cWay.x, cWay.y)), cPitch = glm::length(cWay) > 1.f ? -glm::degrees(std::asin(std::clamp(cWay.z / glm::length(cWay), -1.f, 1.f))) * 0.6f : 0.f;
        Call<TESObjectREFR, float, float, float, float, float, float, float, float>("ObjectReference", "TranslateTo", pRef, cAim.x, cAim.y, cAim.z, cPitch, 0.f, cTurn, std::max(1.f, glm::distance(PlaceOf(pRef), cAim) / kAhead), 0.f);
    }
}

void CourierBirds::Clear() noexcept
{
    for (auto& [_, bird] : m_birds)
        Take(bird.Ref, kBase);
    m_birds.clear();
    for (const auto& [ref, _] : m_fallen)
        Take(ref, kDeadHawk);
    m_fallen.clear();
}

bool CourierBirds::Test(const std::string& acWhat) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (acWhat == "bird" && pPlayer)
    {
        static uint32_t s_last = kTest;
        Bird& bird = m_birds[++s_last];
        bird.From = PlaceOf(pPlayer) + glm::vec3(0.f, 400.f, 0.f);
        bird.To = bird.From + glm::vec3(kTestWay, 0.f, 0.f);
        bird.All = 40.f;
        bird.Began = Clock::now();
        bird.IsTest = true;
    }
    else if (acWhat == "birds")
    {
        for (const auto& [id, bird] : m_birds)
        {
            TESObjectREFR* pRef = StillThere(bird.Ref, kBase);
            const glm::vec3 cAt = pRef ? PlaceOf(pRef) : glm::vec3(0.f);
            spdlog::info("Birds: number {} body {:X} 3D {} at {:.0f} {:.0f} {:.0f}, {:.0f} of {:.0f} s, dead {}, over {}", id, bird.Ref, pRef && pRef->GetNiNode(), cAt.x, cAt.y, cAt.z, std::chrono::duration<float>(Clock::now() - bird.Began).count(), bird.All, bird.IsDead, bird.IsOver);
        }
        spdlog::info("Birds: {} in the air, {} on the ground", m_birds.size(), m_fallen.size());
    }
    else if (acWhat == "shoot" && pPlayer)
    {
        for (const auto& [_, bird] : m_birds)
        {
            if (!bird.Ref || bird.IsDead)
                continue;
            // An arrow from this player's hand, aimed where the bird will be, and higher by what it loses on the way
            const glm::vec3 cFrom = PlaceOf(pPlayer) + glm::vec3(0.f, 0.f, 120.f);
            const float cTime = std::chrono::duration<float>(Clock::now() - bird.Began).count();
            float after = 0.f;
            for (int i = 0; i < 4; ++i)
                after = glm::distance(cFrom, PlaceAt(bird, cTime + after, bird.Height)) / kArrow;
            const glm::vec3 cAim = PlaceAt(bird, cTime + after, bird.Height) + glm::vec3(0.f, 0.f, 0.5f * kDrop * after * after) - cFrom;
            std::scoped_lock _(m_shotLock);
            m_shots.push_back({cFrom, std::atan2(cAim.x, cAim.y), -std::asin(std::clamp(cAim.z / std::max(glm::length(cAim), 1.f), -1.f, 1.f)), 1.f, true});
            break;
        }
    }
    else
        return false;
    return true;
}
