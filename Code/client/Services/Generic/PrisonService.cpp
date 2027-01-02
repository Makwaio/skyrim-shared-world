#include <Services/PrisonService.h>

#include <Services/PapyrusService.h>
#include <Services/ShackleService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/RequestCaptivity.h>

#include <Forms/TESFaction.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <ExtraData/ExtraDataList.h>
#include <Games/Misc/Lock.h>
#include <Games/ActorExtension.h>
#include <Games/Overrides.h>
#include <Games/References.h>
#include <PlayerCharacter.h>
#include <Structs/GridCellCoords.h>
#include <Utils.h>
#include <World.h>

#include <map>

namespace
{
constexpr uint32_t kPickaxe = 0xE3C16;
constexpr uint32_t kCellCuffs = 0x103941; // as ShackleService's
constexpr uint32_t kOres[] = {0x71CF3, 0x5ACDB, 0x5ACDC, 0x5ACDD, 0x5ACDE, 0x5ACDF, 0x5ACE0, 0x5ACE1, 0x5ACE2}; // iron to quicksilver
constexpr int32_t kBounty = 100; // that the game has something to lock them up for: a day in its own time
constexpr auto kWordEvery = 60s;
constexpr float kChainPace = 45.f; // of the game's own speed: that's a walk, also when they try to run
constexpr float kLink = 300.f;     // as Chains::kLink on the server
bool s_isChained{}, s_isLed{};
bool s_isHeld{}, s_wantsMine{};
uint32_t s_waitsChest{}; // the chest their things wait in
std::chrono::steady_clock::time_point s_usedFurniture{}; // by one who is held, a bed it may be
constexpr uint32_t kJailLaws[] = {0x267EA, 0x267E3, 0x29DB0, 0x2816C, 0x2816B, 0x28170, 0x2816D, 0x2816E, 0x2816F}; // as Prison::LawOf
constexpr auto kWaitsAtMost = 60min; // then they get their things anyway: nothing is ever lost
float s_stakeLength{};
NiPoint3 s_stake{};

// Whose prisoner they are, a TESFaction*. DragonbornService watches the same place
constexpr size_t kPrisonFaction = offsetof(PlayerCharacter, objectives) + 0x198;
constexpr size_t kServePrisonTime = 0xBA;

TESFaction* JailedBy(PlayerCharacter* apPlayer) noexcept
{
    return *reinterpret_cast<TESFaction**>(reinterpret_cast<uint8_t*>(apPlayer) + kPrisonFaction);
}

template <class TType, class... TArgs> bool Call(const char* acpType, const char* acpName, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return false;
    const PapyrusFunction<void, TType, TArgs...> cFunction(pFunction);
    cFunction(apThis, std::move(aArgs)...);
    return true;
}
} // namespace

PrisonService::PrisonService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&PrisonService::OnUpdate>(this);
    m_notifyConnection = aDispatcher.sink<NotifyCaptivity>().connect<&PrisonService::OnNotify>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&PrisonService::OnDisconnected>(this);
}

bool PrisonService::IsChained() noexcept
{
    return s_isChained;
}

void PrisonService::SetChain(bool aIsLed, float aStakeLength, float aX, float aY, float aZ) noexcept
{
    s_isLed = aIsLed;
    s_stakeLength = aStakeLength;
    s_stake.x = aX;
    s_stake.y = aY;
    s_stake.z = aZ;
}

bool PrisonService::OnActivate(TESObjectREFR* apRef) noexcept
{
    constexpr uint8_t cFurniture = 40;
    if (s_isHeld && apRef && apRef->baseForm && static_cast<uint8_t>(apRef->baseForm->formType) == cFurniture)
        s_usedFurniture = std::chrono::steady_clock::now();
    for (const uint32_t cId : kJailLaws)
    {
        auto* pLaw = Cast<TESFaction>(TESForm::GetById(cId));
        if (!pLaw || !apRef || apRef != pLaw->crimeData.playerInventoryContainer)
            continue;
        if (s_waitsChest == apRef->formID)
        {
            s_wantsMine = true;
            return true;
        }
        if (s_isHeld)
        {
            Utils::ShowHudMessage("Not while they hold you.");
            return true;
        }
        // The game's own jail: theirs to open while it has them, or while they're wanted there
        PlayerCharacter* pPlayer = PlayerCharacter::Get();
        if (JailedBy(pPlayer) == pLaw)
            return false;
        const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Faction", "GetCrimeGold");
        if (pFunction && PapyrusFunction<int32_t, TESFaction>(pFunction)(pLaw) > 0)
            return false;
        Utils::ShowHudMessage("It's locked. Only its owner gets their things out of it.");
        return true;
    }
    return false;
}

void PrisonService::LockAway() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    auto* pLaw = Cast<TESFaction>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_now.Law)));
    TESObjectREFR* pChest = pLaw ? pLaw->crimeData.playerInventoryContainer : nullptr;
    if (!pChest)
        return;
    for (const Inventory::Entry& entry : m_now.Gear.Entries)
    {
        TESForm* pForm = TESForm::GetById(m_world.GetModSystem().GetGameId(entry.BaseId));
        if (pForm && entry.Count > 0)
            Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", pPlayer, pForm, static_cast<int32_t>(entry.Count), true, pChest);
    }
}

void PrisonService::TakeMine() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    auto* pLaw = Cast<TESFaction>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_now.Law)));
    if (TESObjectREFR* pChest = pLaw ? pLaw->crimeData.playerInventoryContainer : nullptr)
    {
        for (const Inventory::Entry& entry : m_now.Gear.Entries)
        {
            TESForm* pForm = TESForm::GetById(m_world.GetModSystem().GetGameId(entry.BaseId));
            if (pForm && entry.Count > 0)
                Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", pChest, pForm, static_cast<int32_t>(entry.Count), true, pPlayer);
        }
    }
    GetAllBack(false); // what the chest didn't have, from the server's list
    RequestCaptivity request{};
    request.What = RequestCaptivity::kIsBack;
    m_transport.Send(request);
    Utils::ShowHudMessage("You have your things again.");
    s_waitsChest = 0;
    s_wantsMine = false;
    Set(Step::kGetsAll, 10s);
}

void PrisonService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    OpenHall();
    s_isHeld = s_wantsMine = false;
    s_waitsChest = 0;
    m_guard = 0;
    m_scene = 0;
    m_step = Step::kNone;
    m_now = {};
    m_wasJailed = false;
    HoldChain();
}

void PrisonService::Set(Step aStep, std::chrono::milliseconds aWait) noexcept
{
    m_step = aStep;
    m_next = Clock::now() + aWait;
    m_tries = 0;
}

void PrisonService::OnNotify(const NotifyCaptivity& acMessage) noexcept
{
    m_now = acMessage;
    m_saidAt = Clock::now();
}

bool PrisonService::IsInCell() const noexcept
{
    if (IsAtWork())
    {
        const TESWorldSpace* pWorld = PlayerCharacter::Get()->GetWorldSpace();
        const auto& cMe = PlayerCharacter::Get()->position;
        return pWorld && pWorld->formID == m_world.GetModSystem().GetGameId(m_now.World) && std::hypot(cMe.x - m_now.At.x, cMe.y - m_now.At.y) < 1500.f;
    }
    const auto* pCell = PlayerCharacter::Get()->parentCell;
    return pCell && pCell->formID == m_world.GetModSystem().GetGameId(m_now.Cell);
}

void PrisonService::HoldChain() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    s_isChained = m_now.Now == NotifyCaptivity::kIn && m_now.IsChained && m_step == Step::kIsIn;
    if (!pPlayer)
        return;
    if (s_isChained != m_isSlowed)
    {
        m_isSlowed = s_isChained;
        pPlayer->SetActorValue(ActorValueInfo::kSpeedMult, s_isChained ? kChainPace : 100.f);
        // The game only looks at the speed again when what they may carry changes
        const float cMay = pPlayer->GetActorValue(ActorValueInfo::kCarryWeight);
        pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kCarryWeight, cMay - 0.1f);
        pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kCarryWeight, cMay);
    }
    TESWorldSpace* pWorld = s_isChained && IsAtWork() ? pPlayer->GetWorldSpace() : nullptr;
    if (s_isLed || !pWorld || pWorld->formID != m_world.GetModSystem().GetGameId(m_now.World)) // who is dragged goes where the chain goes
        return;
    // Never farther from the stake than the chain is long, nor from the one they're chained to
    NiPoint3 to = pPlayer->position;
    const auto cPullTo = [&to](float aX, float aY, float aReach)
    {
        const float cFar = std::hypot(to.x - aX, to.y - aY);
        if (cFar <= aReach)
            return false;
        to.x = aX + (to.x - aX) / cFar * aReach;
        to.y = aY + (to.y - aY) / cFar * aReach;
        return true;
    };
    bool isPulled = false, isByStake = false;
    if (const Actor* pOther = m_now.Partner && s_stakeLength <= 0.f ? Utils::GetByServerId<Actor>(m_now.Partner) : nullptr; pOther && pOther->parentCell && pOther->parentCell->worldspace == pWorld)
        isPulled = cPullTo(pOther->position.x, pOther->position.y, kLink);
    NiPoint3 stake = s_stake;
    if (s_stakeLength <= 0.f)
    {
        stake.x = m_now.Post.x;
        stake.y = m_now.Post.y;
        stake.z = m_now.Post.z;
    }
    if (cPullTo(stake.x, stake.y, s_stakeLength > 0.f ? s_stakeLength : static_cast<float>(m_now.Reach)))
    {
        isPulled = isByStake = true;
    }
    if (!isPulled)
        return;
    if (std::hypot(to.x - pPlayer->position.x, to.y - pPlayer->position.y) < 150.f)
        pPlayer->ForcePosition(to); // a step over the end: it just doesn't happen
    else
    {
        if (isByStake)
            to.z = stake.z + 20.f;
        const auto cCoords = GridCellCoords::CalculateGridCellCoords(to.x, to.y);
        if (TESObjectCELL* pCell = pWorld->GetCellForMove(cCoords.X, cCoords.Y))
            pPlayer->MoveTo(pCell, to);
    }
    static Clock::time_point s_saidHold{};
    if (Clock::now() - s_saidHold > 6s)
    {
        s_saidHold = Clock::now();
        Utils::ShowHudMessage("Your chain doesn't reach any further.");
    }
}

void PrisonService::PutIntoCell() noexcept
{
    NiPoint3 at{};
    at.x = m_now.At.x;
    at.y = m_now.At.y;
    at.z = m_now.At.z;
    TESObjectCELL* pCell = nullptr;
    if (IsAtWork())
    {
        const auto cCoords = GridCellCoords::CalculateGridCellCoords(at.x, at.y);
        if (auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_now.World))))
            pCell = pWorld->GetCellForMove(cCoords.X, cCoords.Y);
    }
    else
        pCell = Cast<TESObjectCELL>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_now.Cell)));
    if (!pCell)
        return;
    PlayerCharacter::Get()->MoveTo(pCell, at);
}

void PrisonService::GoIn() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    auto* pLaw = Cast<TESFaction>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_now.Law)));
    if (m_step == Step::kAsked && pLaw)
    {
        // As a guard of that city would do it: they take everything and lock it away
        const bool cIsDone = Call<TESFaction, int32_t, bool>("Faction", "ModCrimeGold", pLaw, kBounty, false) && Call<TESFaction, bool, bool>("Faction", "SendPlayerToJail", pLaw, true, true);
        spdlog::info("Prison: locked up by the law {:X}, done {}", pLaw->formID, cIsDone);
        return Set(Step::kJailed, 8s);
    }
    // Back in the game after they left it in there. What they carry is safe on the server, their bag may be from before
    if (m_step == Step::kNone)
        pPlayer->RemoveAllItems();
    m_wasJailed = JailedBy(pPlayer) != nullptr;
    if (m_now.IsHall && m_step == Step::kAsked) // no law takes their things for a hall, the server has the list
        pPlayer->RemoveAllItems();
    if (!m_wasJailed && m_step == Step::kJailed) // the game didn't do it
    {
        spdlog::warn("Prison: the game's own jail didn't take them, so they are just put there");
        pPlayer->RemoveAllItems();
    }
    if (m_now.IsMine || !m_wasJailed)
    {
        if (!IsInCell())
            PutIntoCell();
    }
    if (TESForm* pPickaxe = m_now.IsMine ? TESForm::GetById(kPickaxe) : nullptr)
        Call<TESObjectREFR, TESForm*, int32_t, bool>("ObjectReference", "AddItem", pPlayer, pPickaxe, 1, false);
    m_nextWord = {};
    m_wasAtWork = IsAtWork();
    Set(Step::kIsIn, 6s);
    // Led to jail by somebody: he comes into the cell with them
    m_guard = !m_now.IsMine ? ShackleService::LedInBy() : 0;
    m_scene = 0;
    m_sceneAt = Clock::now() + 2s;
}

void PrisonService::CellScene() noexcept
{
    if (!m_guard || Clock::now() < m_sceneAt)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer->parentCell || !IsInCell())
        return EndScene();
    Actor* pGuard = Utils::GetByServerId<Actor>(m_guard);
    const bool cIsMine = pGuard && !pGuard->IsDead() && pGuard->GetExtension() && !pGuard->GetExtension()->IsRemote();
    const auto cPlay = [](Actor* apActor, const char* acpEvent) {
        BSFixedString name(acpEvent);
        apActor->SendAnimationEvent(&name);
    };
    switch (m_scene++)
    {
    case 0: // in he comes, and down they go
    {
        if (cIsMine && pGuard->parentCell)
        {
            m_guardCell = pGuard->parentCell->formID;
            m_guardX = pGuard->position.x, m_guardY = pGuard->position.y, m_guardZ = pGuard->position.z;
            NiPoint3 beside = pPlayer->position;
            beside.x += 90.f * std::sin(pPlayer->rotation.z);
            beside.y += 90.f * std::cos(pPlayer->rotation.z);
            pGuard->MoveTo(pPlayer->parentCell, beside);
        }
        if (TESForm* pCuffs = TESForm::GetById(kCellCuffs))
            Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", pPlayer, pCuffs, false, true);
        cPlay(pPlayer, "IdleBoundKneesStart");
        Utils::ShowHudMessage("You're forced to your knees.");
        m_sceneAt = Clock::now() + 4s;
        return;
    }
    case 1:
        if (cIsMine)
            cPlay(pGuard, "IdleLockPick");
        m_sceneAt = Clock::now() + 3s;
        return;
    case 2:
        cPlay(pPlayer, "IdleForceDefaultState");
        m_world.ctx().at<ShackleService>().CutMeLoose();
        Utils::ShowHudMessage("They untie you.");
        m_sceneAt = Clock::now() + 2s;
        return;
    default:
        Utils::ShowHudMessage("The door is locked behind them.");
        return EndScene();
    }
}

// Only in this player's game: LockChange called from here isn't sent on to the others
void PrisonService::BarHall() noexcept
{
    TESObjectCELL* pCell = PlayerCharacter::Get()->parentCell;
    if (!pCell)
        return;
    m_isBarred = true;
    const Vector<FormType> cDoors{FormType::Door};
    for (TESObjectREFR* pDoor : pCell->GetRefsByFormTypes(cDoors))
    {
        auto* pExtra = pDoor ? pDoor->GetExtraDataList() : nullptr;
        if (!pExtra || !pExtra->Contains(ExtraDataType::Teleport)) // only the doors that lead out
            continue;
        Lock* pLock = pDoor->GetLock();
        if (pLock && pLock->IsLocked())
            continue; // not ours to open later
        if (!pLock)
            pLock = pDoor->CreateLock();
        if (!pLock)
            continue;
        pLock->lockLevel = 75;
        pLock->SetLock(true);
        pDoor->LockChange();
        m_barred.push_back(pDoor->formID);
    }
    spdlog::info("Prison: {} ways out of the hall are locked", m_barred.size());
}

void PrisonService::OpenHall() noexcept
{
    for (const uint32_t cId : m_barred)
    {
        auto* pDoor = Cast<TESObjectREFR>(TESForm::GetById(cId));
        if (Lock* pLock = pDoor ? pDoor->GetLock() : nullptr; pLock && pLock->IsLocked())
        {
            pLock->SetLock(false);
            pDoor->LockChange();
        }
    }
    m_barred.clear();
    m_isBarred = false;
}

// He goes out where he came from, the cell stays locked
void PrisonService::EndScene() noexcept
{
    Actor* pGuard = m_guard && m_scene > 0 ? Utils::GetByServerId<Actor>(m_guard) : nullptr;
    if (auto* pCell = m_guardCell ? Cast<TESObjectCELL>(TESForm::GetById(m_guardCell)) : nullptr; pCell && pGuard && pGuard->GetExtension() && !pGuard->GetExtension()->IsRemote())
    {
        NiPoint3 back{};
        back.x = m_guardX, back.y = m_guardY, back.z = m_guardZ;
        pGuard->MoveTo(pCell, back);
    }
    if (m_scene > 0 && m_scene <= 3)
        m_world.ctx().at<ShackleService>().CutMeLoose();
    m_guard = m_guardCell = 0;
    m_scene = 0;
}

void PrisonService::HandIn() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    uint32_t count = 0;
    for (const uint32_t cId : kOres)
    {
        TESForm* pOre = TESForm::GetById(cId);
        const auto cHas = pOre ? static_cast<int32_t>(pPlayer->GetItemCountInInventory(pOre)) : 0;
        if (cHas <= 0)
            continue;
        if (Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", pPlayer, pOre, cHas, true, nullptr))
            count += static_cast<uint32_t>(cHas);
    }
    if (!count)
        return;
    RequestCaptivity request{};
    request.What = RequestCaptivity::kOre;
    request.Count = count;
    m_transport.Send(request);
    if (count < m_now.OreLeft)
        Utils::ShowHudMessage(fmt::format("They take the ore. {} more and you may go.", m_now.OreLeft - count).c_str());
}

void PrisonService::TellTime() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextWord)
        return;
    m_nextWord = cNow + kWordEvery;
    const auto cGone = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(cNow - m_saidAt).count());
    const uint32_t cMinutes = (m_now.Seconds - std::min(m_now.Seconds, cGone) + 59) / 60;
    if (!m_now.Ransom)
        return Utils::ShowHudMessage(fmt::format("Only your own people can buy you back or break you out. If nobody comes, they let you go in {} days.", m_now.Seconds).c_str());
    const std::string cText = m_now.IsMine ? fmt::format("You have to mine {} more ore, or stay {} more minutes. Get past the guards if you can.", m_now.OreLeft, cMinutes) : fmt::format("{} more minutes in jail. Sleep them off, pick the lock, or have friends come for you.", cMinutes);
    Utils::ShowHudMessage(cText.c_str());
}

void PrisonService::StayIn() noexcept
{
    // A hall of a new city: once whoever led them in is gone, the way out is locked, once. Who picks that lock has broken out
    if (m_now.IsHall && !m_guard && !m_isBarred && IsInCell())
        BarHall();
    // Those who dig are taken out in the morning and back in for the night
    if (m_now.IsMine && !s_isLed && m_wasAtWork != IsAtWork())
    {
        m_wasAtWork = IsAtWork();
        PutIntoCell();
        return Utils::ShowHudMessage(IsAtWork() ? "The guards march you out to the diggings." : "Evening. You're locked in for the night.");
    }
    if (!m_now.Ransom && m_wasJailed && Clock::now() - s_usedFurniture < 3min && !JailedBy(PlayerCharacter::Get()))
    {
        // The bed let them out: back in, and the game takes everything again
        m_wasJailed = false;
        PutIntoCell();
        Utils::ShowHudMessage("You can't sleep your way out of this one.");
        return Set(Step::kAsked, 2s);
    }
    TellTime();
    if (m_now.IsMine)
        return HandIn();
    // Slept off in the bed, as in any jail: the game has let them go
    if (m_wasJailed && !JailedBy(PlayerCharacter::Get()))
    {
        m_wasJailed = false;
        RequestCaptivity request{};
        request.What = RequestCaptivity::kServed;
        m_transport.Send(request);
        EndScene();
        m_world.ctx().at<ShackleService>().CutMeLoose();
    }
}

void PrisonService::GoOut() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    auto* pLaw = Cast<TESFaction>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_now.Law)));
    constexpr uint8_t cEscaped = 3; // Prison::Ending, a break-out
    OpenHall();
    // Slept off or waited out: nothing of the arrest stays on them outside. Once before the door and once after the loading screen
    m_world.ctx().at<ShackleService>().CutMeLoose();
    if (m_step != Step::kLeaves)
    {
        TESObjectCELL* pCell = pPlayer->parentCell;
        const NiPoint3 cAt = pPlayer->position;
        if (JailedBy(pPlayer)) // it gives back what it has and puts them in front of the door
        {
            using TServe = void(PlayerCharacter*);
            auto* pServe = reinterpret_cast<TServe*>((*reinterpret_cast<void***>(pPlayer))[kServePrisonTime]);
            pServe(pPlayer);
            if (m_now.Why == cEscaped && pCell) // but these are out already
                pPlayer->MoveTo(pCell, cAt);
        }
        else if (const TESObjectREFR* pDoor = pLaw && m_now.Why != cEscaped && IsInCell() ? pLaw->crimeData.jailMarker : nullptr; pDoor && pDoor->parentCell)
            pPlayer->MoveTo(pDoor->parentCell, pDoor->position);
        return Set(Step::kLeaves, 6s);
    }
    if (TESObjectREFR* pChest = m_now.Why == cEscaped && pLaw && !m_now.Gear.Entries.empty() ? pLaw->crimeData.playerInventoryContainer : nullptr)
    {
        LockAway();
        s_waitsChest = pChest->formID;
        s_wantsMine = false;
        m_wasJailed = false;
        m_waitsSince = Clock::now();
        m_nextWord = m_waitsSince + 5min;
        Utils::ShowHudMessage("You're out. Your things are locked in the chest of that city's jail.");
        return Set(Step::kWaits, 1s);
    }
    GetAllBack();
    RequestCaptivity request{};
    request.What = RequestCaptivity::kIsBack;
    m_transport.Send(request);
    Utils::ShowHudMessage("You're free, and you have your things again.");
    m_wasJailed = false;
    Set(Step::kGetsAll, 10s); // should the server still ask, its message was on the way
}

// First what lies in the chest of that jail, then whatever is still missing against the server's list
void PrisonService::GetAllBack(bool aAll) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (auto* pLaw = Cast<TESFaction>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_now.Law))))
    {
        for (TESObjectREFR* pChest : {pLaw->crimeData.playerInventoryContainer, pLaw->crimeData.stolenGoodsContainer})
        {
            if (pChest && aAll)
                Call<TESObjectREFR, TESObjectREFR*, bool, bool>("ObjectReference", "RemoveAllItems", pChest, pPlayer, true, true);
        }
    }
    const auto& modSystem = m_world.GetModSystem();
    std::map<uint32_t, int32_t> has; // by form
    for (const auto& entry : pPlayer->GetActorInventory().Entries)
        has[modSystem.GetGameId(entry.BaseId)] += entry.Count;
    uint32_t added = 0;
    for (Inventory::Entry entry : m_now.Gear.Entries)
    {
        int32_t& there = has[modSystem.GetGameId(entry.BaseId)];
        const int32_t cThere = std::clamp(there, 0, std::max(entry.Count, 0));
        there -= cThere;
        entry.Count -= cThere;
        if (entry.Count <= 0)
            continue;
        entry.ExtraWorn = entry.ExtraWornLeft = false;
        pPlayer->AddOrRemoveItem(entry);
        ++added;
    }
    spdlog::info("Prison: out, {} kinds of things of {} came from the server", added, m_now.Gear.Entries.size());
}

void PrisonService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (m_saidAt == Clock::time_point{} || !m_transport.IsOnline())
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || pPlayer->IsDead() || SharedCharacter::IsLoadingScreenUp())
        return;
    s_isHeld = m_now.Now == NotifyCaptivity::kIn && m_step != Step::kNone;
    if (m_step == Step::kIsIn && cNow - m_saidAt < 30s)
    {
        HoldChain(); // every picture
        CellScene();
    }
    if (cNow < m_next && !s_wantsMine)
        return;
    m_next = cNow + 1s;
    if (cNow - m_saidAt > 30s) // the server has nothing more to say about it
    {
        OnDisconnected({});
        m_saidAt = {};
        return;
    }
    HoldChain();
    switch (m_now.Now)
    {
    case NotifyCaptivity::kAsks:
    {
        RequestCaptivity request{};
        request.What = RequestCaptivity::kGear;
        request.Gear = pPlayer->GetActorInventory();
        m_transport.Send(request);
        Set(Step::kAsked, 5s);
        break;
    }
    case NotifyCaptivity::kIn:
        if (m_step == Step::kIsIn)
            StayIn();
        else
            GoIn();
        break;
    case NotifyCaptivity::kOut:
        EndScene();
        if (m_step == Step::kGetsAll)
        {
            RequestCaptivity request{};
            request.What = RequestCaptivity::kIsBack;
            m_transport.Send(request);
            m_next = cNow + 10s;
        }
        else if (m_step == Step::kWaits)
        {
            m_next = cNow + 1s;
            if (s_wantsMine || cNow - m_waitsSince > kWaitsAtMost)
                TakeMine();
            else if (cNow >= m_nextWord)
            {
                m_nextWord = cNow + 5min;
                Utils::ShowHudMessage("Your things are still locked in the jail's chest.");
            }
        }
        else
            GoOut();
        break;
    default: break;
    }
}
