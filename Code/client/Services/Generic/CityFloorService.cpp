#include <TiltedOnlinePCH.h>

#include <Services/CityFloorService.h>
#include <Services/SharedCharacter.h>

#include <Components.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Messages/RequestOwnershipClaim.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <cmath>
#include <fstream>

namespace
{
using namespace std::chrono_literals;

constexpr uint32_t kTamriel = 0x3C;
constexpr auto kLookEvery = 1s;
constexpr auto kLiftEvery = 5s;
constexpr uint32_t kLooks = 2;     // somebody who jumps off a wall is only passing
constexpr uint32_t kMostLifts = 6; // in a row; after that there is something else wrong, and it waits
constexpr auto kRest = 60s;
constexpr auto kAskEvery = 10s;
constexpr float kStill = 30.f;
constexpr float kAbove = 8.f;

bool IsInTamriel(const TESObjectREFR* apRef) noexcept
{
    const TESWorldSpace* pWorldSpace = apRef->GetWorldSpace();
    return pWorldSpace && pWorldSpace->formID == kTamriel;
}
// What a cell has is only there with the cell it stands in, and a big staircase stands in the next one. At the rim of what's
// loaded the floor is missing: whoever is put up there falls again, over and over (27/12). One cell further in it's there.
bool IsFloorThere(const NiPoint3& acAt) noexcept
{
    const TES* pTes = TES::Get();
    return pTes && std::abs(static_cast<int32_t>(std::floor(acAt.x / 4096.f)) - pTes->centerGridX) <= 1 && std::abs(static_cast<int32_t>(std::floor(acAt.y / 4096.f)) - pTes->centerGridY) <= 1;
}
} // namespace

CityFloorService::CityFloorService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    std::ifstream file(std::filesystem::path("Data") / "TogetherOpenCities.txt");
    if (!file)
        return; // no open cities here
    if (!m_floors.Read(file))
    {
        spdlog::warn("City floors: TogetherOpenCities.txt can't be read, nobody gets put back on a floor");
        return;
    }
    spdlog::info("City floors: {} squares with a floor above the ground", m_floors.Count());

    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&CityFloorService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&CityFloorService::OnDisconnected>(this);
}

void CityFloorService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_fallen.clear();
}

void CityFloorService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextLook)
        return;
    m_nextLook = cNow + kLookEvery;

    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    ProcessLists* const pLists = ProcessLists::Get();
    if (!pPlayer || !pPlayer->parentCell || !pLists || SharedCharacter::IsLoadingScreenUp() || !IsInTamriel(pPlayer))
    {
        m_fallen.clear();
        return;
    }

    std::map<uint32_t, Fallen> still;
    for (uint32_t i = 0; i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == pPlayer || pActor->GetExtension()->IsRemotePlayer() || pActor->IsDead() || pActor->IsDisabled() || !pActor->GetNiNode() || !pActor->parentCell || !pActor->parentCell->IsAttached() || !IsInTamriel(pActor))
            continue;

        const NiPoint3 cAt = pActor->position;
        const auto cSpot = m_floors.WhereFrom(cAt.x, cAt.y, cAt.z);
        const auto cKnown = m_fallen.find(pActor->formID);
        if (!cSpot)
        {
            // Lifted, but maybe not for long: remember how often
            if (cKnown != m_fallen.end() && cKnown->second.Lifts && cNow < cKnown->second.NextLift)
            {
                Fallen fallen = cKnown->second;
                fallen.Seen = 0;
                still[pActor->formID] = fallen;
            }
            continue;
        }

        Fallen fallen = cKnown != m_fallen.end() ? cKnown->second : Fallen{};
        fallen.Seen = fallen.Seen && std::abs(fallen.LastZ - cAt.z) < kStill ? fallen.Seen + 1 : 1;
        fallen.LastZ = cAt.z;
        const bool cIsDue = fallen.Seen >= kLooks && cNow >= fallen.NextLift && IsFloorThere(cAt);
        if (cIsDue && pActor->GetExtension()->IsRemote())
        {
            // Their own game is too far away to have the floor, this one has it
            fallen.NextLift = cNow + kAskEvery;
            Ask(pActor->formID);
        }
        else if (cIsDue)
        {
            NiPoint3 to = cAt;
            to.x = cSpot->X;
            to.y = cSpot->Y;
            to.z = cSpot->Z + kAbove;
            pActor->ForcePosition(to);
            ++fallen.Lifts;
            fallen.Seen = 0;
            fallen.NextLift = cNow + kLiftEvery;
            spdlog::info("City floors: {:X} fell through the floor at {:.0f} {:.0f} {:.0f}, back up to {:.0f} (time {})", pActor->formID, cAt.x, cAt.y, cAt.z, to.z, fallen.Lifts);
            if (fallen.Lifts >= kMostLifts)
            {
                fallen.Lifts = 0;
                fallen.NextLift = cNow + kRest;
            }
        }
        still[pActor->formID] = fallen;
    }
    m_fallen = std::move(still);
}

void CityFloorService::Ask(uint32_t aFormId) noexcept
{
    const auto view = m_world.view<FormIdComponent, RemoteComponent>();
    const auto it = std::find_if(view.begin(), view.end(), [&](const entt::entity aEntity) { return view.get<FormIdComponent>(aEntity).Id == aFormId; });
    if (it == view.end() || aFormId >> 24 == 0xFF)
        return;
    const auto& remote = view.get<RemoteComponent>(*it);
    if (!remote.OwnershipEpoch)
        return;
    RequestOwnershipClaim request{};
    request.ServerId = remote.Id;
    request.ExpectedOwnershipEpoch = remote.OwnershipEpoch;
    request.ForCrime = true; // the only way to ask for somebody without leading the party
    m_world.GetTransport().Send(request);
    spdlog::info("City floors: {:X} lies under a floor in another game that's too far away for it, asking to run them here", aFormId);
}
