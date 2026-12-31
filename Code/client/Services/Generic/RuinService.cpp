#include <TiltedOnlinePCH.h>

#include <Services/RuinService.h>
#include <Services/BattleBoard.h>
#include <Services/ImguiService.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedWorldService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/ProjectileLaunchedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyRuins.h>
#include <Messages/RequestRuinHit.h>
#include <Structs/Building.h>

#include <Forms/ActorValueInfo.h>
#include <Forms/EffectSetting.h>
#include <Forms/MagicItem.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESWeather.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Magic/EffectItem.h>
#include <PlayerCharacter.h>
#include <Sky/Sky.h>
#include <World.h>

#include <imgui.h>

#include <cmath>
#include <string_view>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

namespace
{
using namespace std::chrono_literals;

constexpr uint32_t kTamriel = 0x3C;
constexpr float kLoaded = 14000.f; // the land around the player that the game has
constexpr uint32_t kAtOnce = 60;   // things switched in one go, a whole house has about 45
constexpr uint32_t kFireDamage = 0x1CEAD, kFrostDamage = 0x1CEAE; // keywords of effects
constexpr float kStep = 40.f, kFarthest = 6000.f, kFlames = 500.f;

bool IsInTamriel(const TESObjectREFR* apRef) noexcept
{
    const TESWorldSpace* pWorldSpace = apRef->GetWorldSpace();
    return pWorldSpace && pWorldSpace->formID == kTamriel;
}

template <class TReturn, class TType, class... TArgs> TReturn AskScript(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

void Move(TESObjectREFR* apRef, float aX, float aY, float aZ) noexcept
{
    // The engine's own move: the script function SetPosition leaves a fixed thing and its collision where they are
    NiPoint3 to = apRef->position;
    to.x = aX;
    to.y = aY;
    to.z = aZ;
    if (apRef->parentCell)
        apRef->MoveTo(apRef->parentCell, to);
}

constexpr float kSunk = 100000.f; // so far under the ground goes what the game won't switch off

// A blow with a weapon, of its own damage (TESAttackDamageForm, behind its weight)
uint32_t DamageOf(const TESForm* apWeapon) noexcept
{
    if (!apWeapon || apWeapon->formType != FormType::Weapon)
        return 0;
    const uint16_t cDamage = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(apWeapon) + 0xC8);
    return cDamage < 1000 ? cDamage : 0;
}

bool IsHomeOfAPlayer(const char* acpName) noexcept
{
    for (const char* cpHome : {"Breezehome", "Honeyside", "Vlindrel", "Proudspire", "Hjerim"})
        if (std::string_view(acpName).find(cpHome) != std::string_view::npos)
            return true;
    return false;
}

bool HasKeyword(const EffectSetting* apEffect, uint32_t aKeyword) noexcept
{
    auto* pKeyword = Cast<BGSKeyword>(TESForm::GetById(aKeyword));
    return apEffect && pKeyword && apEffect->keywordForm.count > 0 && const_cast<EffectSetting*>(apEffect)->keywordForm.Contains(pKeyword);
}
} // namespace

RuinService::RuinService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&RuinService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&RuinService::OnDisconnected>(this);
    m_ruinsConnection = aDispatcher.sink<NotifyRuins>().connect<&RuinService::OnRuins>(this);
    m_launchedConnection = aDispatcher.sink<ProjectileLaunchedEvent>().connect<&RuinService::OnLaunched>(this);
    m_drawConnection = aImgui.OnDraw.connect<&RuinService::OnDraw>(this);
}

void RuinService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    std::scoped_lock lock(m_lock);
    m_wanted.clear(); // everything is whole again, m_done says what still has to be put back
    m_isOnline = false;
}

void RuinService::OnRuins(const NotifyRuins& acMessage) noexcept
{
    std::scoped_lock lock(m_lock);
    if (acMessage.IsAll)
        m_wanted.clear();
    m_isOnline = true;
    for (const auto& entry : acMessage.Entries)
    {
        if (entry.Building == m_barOf)
            m_barHealth = entry.Health;
        if (entry.Building >= Building::All().size() || (entry.Look != Building::kWhole && entry.Look != Building::kHole && entry.Look != Building::kRuin && entry.Look != Building::kFrame))
            continue;
        const Shown cShown{entry.Look, entry.Fire, entry.Smokes, entry.IsWorkedOn};
        if (cShown == Shown{Building::kWhole, 0, false, false} || (entry.Look == Building::kWhole && !entry.Fire && !entry.Smokes))
            m_wanted.erase(entry.Building);
        else
            m_wanted[entry.Building] = cShown;
    }
    spdlog::info("Ruins: {} from the server, {} houses and walls aren't whole", acMessage.Entries.size(), m_wanted.size());
}

uint32_t RuinService::IdOf(const char* acpPlugin, uint32_t aId) noexcept
{
    const auto [it, cIsNew] = m_files.try_emplace(acpPlugin, 0);
    if (cIsNew)
    {
        Mod* pMod = ModManager::Get()->GetByName(acpPlugin);
        it->second = pMod && pMod->IsLoaded() ? pMod->GetFormId(0) | 0x1 : 0; // the lowest bit: it's there, Skyrim.esm begins with 0
    }
    return it->second ? (it->second & ~0x1u) | aId : 0;
}

uint32_t RuinService::Show(const Building& acBuilding, const Shown& acShown, bool& aIsThere, uint32_t aLeft) noexcept
{
    uint32_t switched = 0;
    aIsThere = true;
    const auto cSwitch = [&](uint32_t aFormId, bool aIsOn)
    {
        auto* pRef = aFormId ? Cast<TESObjectREFR>(TESForm::GetById(aFormId)) : nullptr;
        if (!pRef || !pRef->parentCell || !pRef->parentCell->IsAttached())
        {
            // A door is there all the time, a house only with its land
            aIsThere = false;
            return;
        }
        if (pRef->IsDeleted())
            return;
        // What follows a switch of the game (a wall that was raised) can't be switched by itself: it goes far under the ground and
        // comes back from there. Never switched on: where the wall was never raised there is none
        const bool cIsSunk = pRef->position.z < -kSunk * .8f;
        if (cIsSunk || pRef->GetExtraDataList()->Contains(static_cast<ExtraDataType>(0x36))) // ExtraEnableStateParent
        {
            if (aIsOn != cIsSunk || (!aIsOn && pRef->IsDisabled()))
                return;
            if (switched >= aLeft)
            {
                aIsThere = false;
                return;
            }
            Move(pRef, pRef->position.x, pRef->position.y, pRef->position.z + (aIsOn ? kSunk : -kSunk));
            ++switched;
            return;
        }
        if (pRef->IsDisabled() == !aIsOn)
            return;
        if (switched >= aLeft)
        {
            aIsThere = false; // the rest the next time
            return;
        }
        aIsOn ? pRef->Enable() : pRef->Disable();
        ++switched;
    };
    // What appears comes before what goes, so there's no gap to look through
    for (const bool cIsOn : {true, false})
    {
        for (size_t i = 0; i < acBuilding.Pieces.size(); ++i)
            if (Building::IsSeen(acBuilding.Pieces[i], acShown.Look, acShown.Fire, acShown.Smokes, acShown.IsWorkedOn) == cIsOn)
                cSwitch(IdOf(Building::kPlugin, acBuilding.First + static_cast<uint32_t>(i)), cIsOn);
        for (const auto& gone : acBuilding.Goners)
        {
            if (!(gone.Looks & acShown.Look) != cIsOn)
                continue;
            const uint32_t cId = IdOf(Building::kFiles[gone.File], gone.FormId);
            // The door of a player's home stays, their things are behind it
            if (!cIsOn && IsHomeOfAPlayer(acBuilding.cpName))
                if (auto* pRef = cId ? Cast<TESObjectREFR>(TESForm::GetById(cId)) : nullptr; pRef && pRef->baseForm && pRef->baseForm->formType == FormType::Door)
                    continue;
            cSwitch(cId, cIsOn);
        }
    }
    return switched;
}

// Whoever stands where a wall or a floor has just been put up again is set down beside it
void RuinService::ClearOut(const Building& acBuilding) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    const auto cMove = [&](Actor* apActor)
    {
        if (!apActor || apActor->IsDisabled() || !apActor->parentCell || !IsInTamriel(apActor))
            return;
        const NiPoint3 cAt = apActor->position;
        // On the deck in front of it or on the road is fine: only the inner part counts
        if (acBuilding.DistanceTo(cAt.x, cAt.y) > 0.f || cAt.z > static_cast<float>(acBuilding.At.Z + acBuilding.High.Z) || cAt.z < static_cast<float>(acBuilding.At.Z + acBuilding.Low.Z) - 100.f)
            return;
        const Building::Hand* pBest = nullptr;
        float closest = 1e9f;
        for (const auto& hand : acBuilding.Hands)
            if (const float cAway = std::hypot(static_cast<float>(hand.At.X) - cAt.x, static_cast<float>(hand.At.Y) - cAt.y); cAway < closest)
            {
                closest = cAway;
                pBest = &hand;
            }
        if (!pBest || closest < 150.f)
            return;
        NiPoint3 to = cAt;
        to.x = static_cast<float>(pBest->At.X);
        to.y = static_cast<float>(pBest->At.Y);
        to.z = static_cast<float>(pBest->At.Z) + 10.f;
        apActor->ForcePosition(to);
        spdlog::info("Ruins: {:X} stood where {} is built up, set down beside it", apActor->formID, acBuilding.cpName);
    };
    cMove(pPlayer);
    if (!pLists)
        return;
    for (uint32_t i = 0; i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != pPlayer && pActor->GetExtension() && !pActor->GetExtension()->IsRemote())
            cMove(pActor);
    }
}

// It hurts to stand in it
void RuinService::Burn(const Building& acBuilding, uint8_t aFire) noexcept
{
    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->IsDead() || !IsInTamriel(pPlayer) || acBuilding.Is == Building::kWall)
        return;
    const NiPoint3 cAt = pPlayer->position;
    if (acBuilding.DistanceTo(cAt.x, cAt.y) > 0.f || cAt.z > static_cast<float>(acBuilding.At.Z + acBuilding.High.Z))
        return;
    // Not through the game's script function: its text argument crashed the game here (30/12). Fire hurts, the last point stays
    const float cHas = pPlayer->GetActorValue(ActorValueInfo::kHealth);
    if (const float cHurts = std::min(aFire > 1 ? 12.f : 5.f, cHas - 1.f); cHurts > 0.f)
        pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, cHas - cHurts); // this sets what is left
}

void RuinService::TellRain(const Building& acBuilding) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextRain)
        return;
    m_nextRain = cNow + 20s;
    const Sky* pSky = Sky::Get();
    TESWeather* pWeather = pSky ? pSky->GetWeather() : nullptr;
    // The flags the game's Weather.GetClassification reads, see TESWeather::IsCalm: 4 rain, 8 snow
    const uint8_t cFlags = pWeather ? reinterpret_cast<const uint8_t*>(pWeather)[0x664 + 0xB] : 0;
    const int32_t cKind = cFlags & 0x4 ? 2 : cFlags & 0x8 ? 3 : -1;
    if (cKind < 2)
        return;
    RequestRuinHit request{};
    request.Building = static_cast<uint16_t>(acBuilding.GetIndex());
    request.What = RequestRuinHit::kRain;
    request.Damage = cKind == 2 ? .8f : .3f;
    m_transport.Send(request);
}

void RuinService::Look() noexcept
{
    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || SharedCharacter::IsLoadingScreenUp() || !IsInTamriel(pPlayer) || Building::All().empty())
        return;
    if (!IdOf(Building::kPlugin, 1))
    {
        if (!m_isMissing)
            spdlog::warn("Ruins: {} isn't there, houses stay as they are", Building::kPlugin);
        m_isMissing = true;
        return;
    }
    std::scoped_lock lock(m_lock);
    const float cX = pPlayer->position.x, cY = pPlayer->position.y;
    uint32_t left = kAtOnce;
    const auto cAll = Building::All();
    const auto cIsNear = [&](const Building& acBuilding) { return std::hypot(static_cast<float>(acBuilding.At.X) - cX, static_cast<float>(acBuilding.At.Y) - cY) < kLoaded; };
    const auto cTreat = [&](size_t aIndex)
    {
        const auto& building = cAll[aIndex];
        const auto it = m_wanted.find(aIndex);
        const Shown cShown = it != m_wanted.end() ? it->second : Shown{Building::kWhole, 0, false, false};
        const auto cDone = m_done.find(aIndex);
        const bool cHasChanged = cDone == m_done.end() || cDone->second != cShown;
        // A new wall goes up around somebody: first they go
        const bool cGetsSolid = cDone != m_done.end() && cDone->second.Look == Building::kRuin && cShown.Look != Building::kRuin;
        if (cGetsSolid)
            ClearOut(building);
        bool isThere = false;
        const uint32_t cSwitched = Show(building, cShown, isThere, left);
        left -= std::min(left, cSwitched);
        if (isThere)
            m_done[aIndex] = cShown;
        if (cSwitched && cHasChanged)
            spdlog::info("Ruins: {} ({}) shows look {}, fire {}, smoke {}, scaffold {}: {} things switched", building.cpName, aIndex, cShown.Look, cShown.Fire, cShown.Smokes, cShown.IsWorkedOn, cSwitched);
    };
    // Those that aren't whole, and those that were a moment ago
    for (const auto& entry : m_wanted)
        if (left && cIsNear(cAll[entry.first]))
        {
            const auto cDone = m_done.find(entry.first);
            if (cDone == m_done.end() || cDone->second != entry.second)
                cTreat(entry.first);
            if (entry.second.Fire)
            {
                Burn(cAll[entry.first], entry.second.Fire);
                TellRain(cAll[entry.first]);
            }
        }
    for (auto it = m_done.begin(); it != m_done.end();)
    {
        const size_t cIndex = it->first;
        const bool cIsFar = !cIsNear(cAll[cIndex]);
        ++it;
        if (cIsFar)
            m_done.erase(cIndex); // the game loads it the way its save says
        else if (left && !m_wanted.contains(cIndex) && m_done[cIndex].Look != Building::kWhole)
            cTreat(cIndex);
        else if (left && !m_wanted.contains(cIndex) && (m_done[cIndex].Fire || m_done[cIndex].Smokes))
            cTreat(cIndex);
    }
    // And one after the other all that are close, in case the game or a save thinks otherwise
    for (size_t i = 0; i < cAll.size() && left; ++i)
    {
        m_turn = (m_turn + 1) % cAll.size();
        if (!cIsNear(cAll[m_turn]))
            continue;
        cTreat(m_turn);
        break;
    }
}

void RuinService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    // Every frame: the moment a swing of this player meets something
    if (PlayerCharacter* const pPlayer = PlayerCharacter::Get(); pPlayer && pPlayer->parentCell && m_transport.IsOnline())
    {
        const uint32_t cSwing = pPlayer->actorState.GetAttackState();
        if (const uint32_t cWas = std::exchange(m_swing, cSwing); cSwing == 3 && cWas != 3 && pPlayer->actorState.IsWeaponDrawn() && IsInTamriel(pPlayer) && !SharedCharacter::IsLoadingScreenUp())
            QueueMainLoopTask([this]() { Strike(); });
    }
    if (cNow < m_next)
        return;
    m_next = cNow + 500ms;
    if (!m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    QueueMainLoopTask([this]() { Look(); });
}

// Arrows and spells of this player that fly at a house
void RuinService::OnLaunched(const ProjectileLaunchedEvent& acEvent) noexcept
{
    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    if ((!acEvent.SpellID && !acEvent.AmmoID) || !pPlayer || acEvent.ShooterID != pPlayer->formID || !IsInTamriel(pPlayer) || !m_transport.IsOnline())
        return;
    // The way it flies until it meets one
    const float cPitch = acEvent.XAngle, cTurn = acEvent.ZAngle;
    const float cX = std::sin(cTurn) * std::cos(cPitch), cY = std::cos(cTurn) * std::cos(cPitch), cZ = -std::sin(cPitch);
    const auto cMeets = [&](float aFar)
    {
        size_t best = Building::All().size();
        float nearest = aFar;
        for (const auto& building : Building::All())
        {
            const float cAway = building.DistanceTo(acEvent.Origin.x, acEvent.Origin.y);
            if (cAway > nearest || cAway <= 0.f)
                continue;
            for (float way = std::max(0.f, cAway - kStep); way < std::min(nearest, cAway + 3000.f); way += kStep)
                if (building.Holds(acEvent.Origin.x + cX * way, acEvent.Origin.y + cY * way, acEvent.Origin.z + cZ * way, 0.f))
                {
                    best = building.GetIndex();
                    nearest = way;
                    break;
                }
        }
        return best;
    };
    if (!acEvent.SpellID)
    {
        const size_t cHit = cMeets(kFarthest);
        if (cHit >= Building::All().size() || Building::All()[cHit].Is == Building::kProp)
            return;
        RequestRuinHit request{};
        request.Building = static_cast<uint16_t>(cHit);
        request.What = RequestRuinHit::kBlow;
        request.Damage = static_cast<float>(std::clamp(DamageOf(TESForm::GetById(acEvent.WeaponID)), 5u, 40u));
        m_transport.Send(request);
        Struck(cHit);
        return;
    }
    auto* pSpell = Cast<MagicItem>(TESForm::GetById(acEvent.SpellID));
    if (!pSpell)
        return;
    float fire = 0.f, frost = 0.f, other = 0.f;
    bool isStream = false;
    for (EffectItem* pEffect : pSpell->listOfEffects)
    {
        if (!pEffect || !pEffect->pEffectSetting)
            continue;
        const float cStrength = pEffect->data.fMagnitude;
        if (HasKeyword(pEffect->pEffectSetting, kFireDamage))
            fire += cStrength;
        else if (HasKeyword(pEffect->pEffectSetting, kFrostDamage))
            frost += cStrength;
        else if (pEffect->pEffectSetting->eArchetype == EffectArchetypes::ArchetypeID::kValueModifier && pSpell->iHostileCount > 0)
            other += cStrength;
        isStream |= pEffect->pEffectSetting->castType == 2; // as long as the key is held
    }
    if (fire <= 0.f && frost <= 0.f && other <= 0.f)
        return;
    const size_t cHit = cMeets(isStream ? kFlames : kFarthest);
    if (cHit >= Building::All().size())
        return;
    RequestRuinHit request{};
    request.Building = static_cast<uint16_t>(cHit);
    request.What = fire > 0.f ? RequestRuinHit::kFire : frost > 0.f ? RequestRuinHit::kCold : RequestRuinHit::kBlow;
    request.Damage = std::max({fire, frost, other}) * (isStream ? 2.f : 1.f); // told once for about two seconds of it
    m_transport.Send(request);
    Struck(cHit);
    spdlog::info("Ruins: a spell with {} damage goes at {}", request.Damage, Building::All()[cHit].cpName);
}

void RuinService::Struck(size_t aBuilding) noexcept
{
    std::scoped_lock lock(m_lock);
    if (m_barOf != aBuilding)
        m_barHealth = -1; // the server says how it stands
    m_barOf = aBuilding;
    m_barUntil = Clock::now() + 5s;
}

void RuinService::Strike() noexcept
{
    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->IsDead() || !IsInTamriel(pPlayer))
        return;
    // 7 and 12: bows, 8: a staff, 9: a spell
    const int32_t cHolds = AskScript<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, static_cast<const Actor*>(pPlayer), 1);
    if (cHolds == 7 || cHolds == 8 || cHolds == 9 || cHolds == 12)
        return;
    // Where the weapon comes down: the first house or wall a step or two ahead, at the height of a swing or of a fence
    const float cTurn = pPlayer->rotation.z, cX = std::sin(cTurn), cY = std::cos(cTurn);
    const auto cAll = Building::All();
    size_t hit = cAll.size();
    NiPoint3 at{};
    std::vector<size_t> close;
    for (const auto& building : cAll)
        if (building.Is != Building::kProp && std::abs(static_cast<float>(building.At.X) - pPlayer->position.x) < 4000.f && std::abs(static_cast<float>(building.At.Y) - pPlayer->position.y) < 4000.f)
            close.push_back(building.GetIndex());
    {
        std::scoped_lock lock(m_lock);
        for (const float cAhead : {70.f, 120.f, 170.f})
            for (const float cHigh : {90.f, 30.f})
                for (const size_t cIndex : close)
                {
                    const auto cState = m_wanted.find(cIndex);
                    if (hit < cAll.size() || (cState != m_wanted.end() && cState->second.Look == Building::kRuin))
                        continue;
                    const float cAtX = pPlayer->position.x + cX * cAhead, cAtY = pPlayer->position.y + cY * cAhead, cAtZ = pPlayer->position.z + cHigh;
                    if (cAll[cIndex].Holds(cAtX, cAtY, cAtZ, 15.f))
                    {
                        hit = cIndex;
                        at.x = cAtX, at.y = cAtY, at.z = pPlayer->position.z;
                    }
                }
    }
    if (hit >= cAll.size())
        return;
    // Somebody stands there: the blow was for them
    if (ProcessLists* const pLists = ProcessLists::Get())
        for (uint32_t i = 0; i < pLists->highActorHandleArray.length; ++i)
        {
            Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
            if (pActor && pActor != pPlayer && !pActor->IsDead() && std::hypot(pActor->position.x - at.x, pActor->position.y - at.y) < 80.f && std::abs(pActor->position.z - at.z) < 150.f)
                return;
        }
    const uint32_t cDamage = DamageOf(pPlayer->GetEquippedWeapon(1));
    RequestRuinHit request{};
    request.Building = static_cast<uint16_t>(hit);
    request.What = RequestRuinHit::kBlow;
    request.Damage = cDamage ? static_cast<float>(std::clamp(cDamage * 2, 8u, 45u)) : 4.f;
    m_transport.Send(request);
    Struck(hit);
}

void RuinService::OnDraw() noexcept
{
    std::scoped_lock lock(m_lock);
    if (m_barHealth < 0 || m_barOf >= Building::All().size() || Clock::now() >= m_barUntil)
        return;
    for (const char* cpMenu : {"Loading Menu", "MapMenu", "InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "Journal Menu", "Dialogue Menu"})
        if (SharedCharacter::IsMenuOpen(cpMenu))
            return;
    const auto& building = Building::All()[m_barOf];
    std::string name = building.cpName;
    if (!name.empty())
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    const ImVec2 cSize = ImGui::GetIO().DisplaySize;
    BattleBoard::DrawGate(*ImGui::GetBackgroundDrawList(), cSize.x / 2.f, cSize.y, 140.f, name, m_barHealth ? std::to_string(m_barHealth) + "%" : "Down", static_cast<float>(m_barHealth) / 100.f, false, false);
}

std::string RuinService::Describe() noexcept
{
    std::scoped_lock lock(m_lock);
    std::string out;
    for (const auto& entry : m_done)
    {
        const auto& building = Building::All()[entry.first];
        auto* pShell = Cast<TESObjectREFR>(TESForm::GetById(IdOf(Building::kFiles[building.Goners[0].File], building.Goners[0].FormId)));
        uint32_t on = 0;
        for (size_t i = 0; i < building.Pieces.size(); ++i)
        {
            auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(IdOf(Building::kPlugin, building.First + static_cast<uint32_t>(i))));
            on += pRef && !pRef->IsDisabled() && pRef->GetNiNode() ? 1 : 0;
        }
        out += fmt::format("ruin {} look {} fire {} smoke {} scaffold {} shell {} pieces {} {}\n", entry.first, entry.second.Look, entry.second.Fire, entry.second.Smokes, entry.second.IsWorkedOn, pShell && !pShell->IsDisabled(), on, building.cpName);
    }
    return out;
}
