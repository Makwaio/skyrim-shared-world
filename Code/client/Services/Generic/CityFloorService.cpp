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
#include <Services/BattleService.h>
#include <Services/DragonbornService.h>
#include <Services/PapyrusService.h>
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
constexpr auto kRimLoads = 8s;        // so long after the player crossed into another map square, what is new at the rim has its floors
constexpr uint32_t kMostRimLifts = 2; // out there; whoever falls again stands on a piece of a square that isn't loaded and waits for the player
constexpr float kStill = 30.f;
constexpr float kAbove = 8.f;

void Hold(Actor* apActor, bool aHolds) noexcept
{
    PAPYRUS_FUNCTION(void, Actor, SetDontMove, bool);
    s_pSetDontMove(apActor, aHolds);
}

// Soldiers of a battle, somebody who fights and people the server made for a while look after themselves
bool CanWait(const Actor* apActor) noexcept
{
    return apActor->formID < 0xFF000000 && !apActor->IsInCombat() && !DragonbornService::IsHim(apActor) && !BattleService::IsFighting(apActor->formID) && !BattleService::IsLedOut(apActor->formID);
}

bool IsInTamriel(const TESObjectREFR* apRef) noexcept
{
    const TESWorldSpace* pWorldSpace = apRef->GetWorldSpace();
    return pWorldSpace && pWorldSpace->formID == kTamriel;
}
// What a cell has is only there with the cell it stands in, and a big staircase stands in the next one. At the rim of what's
// loaded the floor is missing: whoever is put up there falls again, over and over (27/12). One cell further in it's there.
bool IsFloorThere(const NiPoint3& acAt, int32_t aRing = 1) noexcept
{
    const TES* pTes = TES::Get();
    return pTes && std::abs(static_cast<int32_t>(std::floor(acAt.x / 4096.f)) - pTes->centerGridX) <= aRing && std::abs(static_cast<int32_t>(std::floor(acAt.y / 4096.f)) - pTes->centerGridY) <= aRing;
}

// The closed cities are still in the game's files, empty behind the open ones, at the same coordinates. Nobody belongs in there: a thing that
// an old save still has in one of them would let a player out in an empty city (the Winking Skeever's door, 29/12)
bool LeaveClosedCity(PlayerCharacter* apPlayer) noexcept
{
    constexpr uint32_t kClosed[] = {0x1A26F, 0x37EDF, 0x1691D, 0x16D71, 0x16BB4};
    const TESWorldSpace* pIn = apPlayer->GetWorldSpace();
    if (!pIn || std::find(std::begin(kClosed), std::end(kClosed), pIn->formID) == std::end(kClosed))
        return false;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return true;
    s_next = cNow + 15s;
    TESWorldSpace* pTamriel = Cast<TESWorldSpace>(TESForm::GetById(kTamriel));
    const NiPoint3 cAt = apPlayer->position;
    TESObjectCELL* pCell = pTamriel ? pTamriel->GetCellForMove(static_cast<int32_t>(std::floor(cAt.x / 4096.f)), static_cast<int32_t>(std::floor(cAt.y / 4096.f))) : nullptr;
    if (!pCell)
        return false;
    spdlog::warn("City floors: the player is in the closed city {:X} at {:.0f} {:.0f} {:.0f}, on to the open one", pIn->formID, cAt.x, cAt.y, cAt.z);
    apPlayer->MoveTo(pCell, cAt);
    return true;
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
    KeepWaiting({});
}

void CityFloorService::KeepWaiting(const std::set<uint32_t>& acWho) noexcept
{
    for (auto it = s_waiting.begin(); it != s_waiting.end();)
    {
        if (acWho.count(*it))
        {
            ++it;
            continue;
        }
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(*it)))
        {
            Hold(pActor, false);
            spdlog::info("City floors: {:X} walks on, at {:.0f} {:.0f} {:.0f}", *it, pActor->position.x, pActor->position.y, pActor->position.z);
        }
        it = s_waiting.erase(it);
    }
    for (const uint32_t cFormId : acWho)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (!pActor || !s_waiting.insert(cFormId).second)
            continue;
        Hold(pActor, true);
        spdlog::info("City floors: {:X} waits at {:.0f} {:.0f} {:.0f} until the floor above is there", cFormId, pActor->position.x, pActor->position.y, pActor->position.z);
    }
}

void CityFloorService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextLook)
        return;
    m_nextLook = cNow + kLookEvery;

    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    ProcessLists* const pLists = ProcessLists::Get();
    if (pPlayer && pPlayer->parentCell && !SharedCharacter::IsLoadingScreenUp())
        LeaveClosedCity(pPlayer);
    if (!pPlayer || !pPlayer->parentCell || !pLists || SharedCharacter::IsLoadingScreenUp() || !IsInTamriel(pPlayer))
    {
        m_fallen.clear();
        KeepWaiting({});
        m_rimSince = cNow;
        return;
    }

    // At the rim people are there before their floor and drop while the game still loads. A few seconds later nearly every floor is there
    // too (seen 29/12: all platforms of Whiterun two squares away). Then is the time to put them back, far away from the player
    if (const TES* pTes = TES::Get(); pTes && (pTes->centerGridX != m_centerX || pTes->centerGridY != m_centerY))
    {
        m_centerX = pTes->centerGridX;
        m_centerY = pTes->centerGridY;
        m_rimSince = cNow;
    }
    const bool cIsRimThere = cNow - m_rimSince >= kRimLoads;

    std::set<uint32_t> waiting;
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
        ++fallen.Below;
        const bool cIsNear = IsFloorThere(cAt);
        const bool cIsRemote = pActor->GetExtension()->IsRemote();
        const bool cIsDue = fallen.Seen >= kLooks && cNow >= fallen.NextLift && (cIsNear || (!cIsRemote && cIsRimThere && fallen.RimLifts < kMostRimLifts && IsFloorThere(cAt, 2)));
        if (cIsDue && cIsRemote)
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
            if (!cIsNear)
                ++fallen.RimLifts;
            fallen.Seen = 0;
            fallen.NextLift = cNow + kLiftEvery;
            spdlog::info("City floors: {:X} fell through the floor at {:.0f} {:.0f} {:.0f}, back up to {:.0f} (time {})", pActor->formID, cAt.x, cAt.y, cAt.z, to.z, fallen.Lifts);
            if (fallen.Lifts >= kMostLifts)
            {
                fallen.Lifts = 0;
                fallen.NextLift = cNow + kRest;
            }
        }
        // Down there they'd walk on, below the city and out of it, and outside they'd stand at its wall for good. The same when the floor
        // stays away although it should be there (the rest after so many times)
        else if (fallen.Below >= kLooks && !pActor->GetExtension()->IsRemote() && (!IsFloorThere(cAt) || fallen.NextLift - cNow > kLiftEvery) && CanWait(pActor))
            waiting.insert(pActor->formID);
        still[pActor->formID] = fallen;
    }
    m_fallen = std::move(still);
    KeepWaiting(waiting);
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
