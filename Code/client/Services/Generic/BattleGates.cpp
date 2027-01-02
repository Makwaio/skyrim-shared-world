#include <TiltedOnlinePCH.h>

#include <Services/BattleService.h>
#include <Services/GateService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>

#include <AI/AIProcess.h>
#include <DefaultObjectManager.h>
#include <Forms/BGSAction.h>
#include <Games/Animation/ActorMediator.h>
#include <Games/Animation/TESActionData.h>
#include <PlayerCharacter.h>
#include <Structs/GateRows.h>
#include <World.h>

#include <array>
#include <cmath>

// Soldiers in front of a gate that is shut: they go there, hack at it, and push the ram when there is one
namespace
{
constexpr uint32_t kRightAttack = 0x13005; // the game's own action
// The marks of the legs in front of the gate, that nobody outside needs while it's shut. A ram has two of its own: for the man
// who leads it, and for those who come behind. With one mark for all, everybody ran back and forth between gate and ram
constexpr size_t kGateSpot = 31, kRamSpot = 30, kMostRams = 2;
constexpr size_t kWinchSpot = 23; // and 22: the two men of a trebuchet
constexpr std::array<size_t, 3> kOtherGates{26, 25, 24}; // the marks of the second, third and fourth gate they go for at once
constexpr float kBeside = 90.f;                       // nobody is put where the one before him stands
constexpr uint8_t kOurAlly = 2;  // BattleService::RelationOf
constexpr uint32_t kWithRam = 4; // one of so many goes with it, the others are at the gate before it gets there
constexpr float kAtGate = 420.f, kAtRam = 330.f;
constexpr size_t kGapSpot = 27;             // and 28, behind a gate that has just come down. Else for those at a second ram
constexpr double kBehindIt = -140., kPosts = 100., kCloseUp = 150., kNoLonger = 1600.; // of a gap
constexpr float kFightsOutside = 500.f, kBlocksIt = 300.f;
constexpr float kMoved = 150.f;            // a mark that is this far off is put there again
constexpr float kGotOn = 80.f;             // less than that isn't a step
constexpr auto kNoStep = 25s;              // so long without one on the way to the gate: he's stuck

#include <Services/Generic/GateLines.inl>
constexpr float kComesToLine = 4500.f, kInLine = 95.f, kAtTheGate = 2600.f; // whoever is further away stays where he is
constexpr double kLane = 150., kRamComes = 1100.; // the ram with its men needs so much on both sides of its way, once it is that close

constexpr uint32_t kWantsToBlock = 0x100; // in ActorState::flags2

bool Is(Actor* apActor, const char* acpName) noexcept // in the graph of his body
{
    BSFixedString name(acpName);
    bool is = false;
    return apActor->animationGraphHolder.GetVariableBool(&name, &is) && is;
}

bool Tell(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString event(acpEvent);
    return apActor->SendAnimationEvent(&event);
}
} // namespace

bool BattleService::Strike(Actor* apActor) noexcept
{
    auto* pAction = Cast<BGSAction>(TESForm::GetById(kRightAttack));
    if (!pAction)
        return false;
    TESActionData action(2, apActor, pAction, nullptr);
    using TPerform = uint8_t(ActorMediator*, TESActionData*);
    POINTER_SKYRIMSE(TPerform, s_perform, 38949);
    return s_perform.Get()(ActorMediator::Get(), &action) != 0;
}

// He stands right in front of his enemy and has done nothing for a while: the game's own mind is waiting for something that doesn't come
void BattleService::Nudge(Actor* apActor, Fighter& aFighter, Actor* apFoe, Clock::time_point aNow) const noexcept
{
    ++aFighter.Nudges;
    aFighter.NextNudge = aNow + 1400ms;
    const uint32_t cWeapon = apActor->actorState.GetWeaponState(), cFlags1 = apActor->actorState.flags1, cFlags2 = apActor->actorState.flags2;
    const char* pDid = "is busy";
    const float cTo = std::atan2(apFoe->position.x - apActor->position.x, apFoe->position.y - apActor->position.y);
    const float cOff = std::remainder(cTo - apActor->rotation.z, 6.2831853f);
    if (apActor->actorState.IsInFurniture() || apActor->actorState.IsKnockedDown() || apActor->actorState.IsBleedingOut())
        ;
    else if (cWeapon != 3)
    {
        PAPYRUS_FUNCTION(void, Actor, DrawWeapon);
        if (aFighter.Nudges > 1) // it hangs on its way out or back
            apActor->SetWeaponDrawnEx(true);
        else
            s_pDrawWeapon(apActor);
        pDid = "draws";
    }
    else
    {
        if (std::abs(cOff) > 0.35f)
            apActor->SetRotation(0.f, 0.f, cTo);
        // Two who hold up their shields wait for each other for ever, and out of that nobody can strike
        if (cFlags2 & kWantsToBlock || Is(apActor, "IsBlocking"))
        {
            Tell(apActor, "blockStop");
            apActor->actorState.flags2 &= ~kWantsToBlock;
        }
        if (aFighter.Nudges == 2)
            for (const char* cpEvent : {"attackStop", "recoilStop", "staggerStop"})
                Tell(apActor, cpEvent);
        if (aFighter.Nudges == 3) // his body has forgotten that the weapon is out: from the start
        {
            Tell(apActor, "IdleForceDefaultState");
            apActor->actorState.ClearWeaponState();
            apActor->SetWeaponDrawnEx(true);
            pDid = "draws anew";
        }
        else
            pDid = Strike(apActor) ? "strikes" : "can't strike";
    }
    if (aFighter.Nudges > 1 || *pDid != 's')
        spdlog::info("Battle: {:X} stood in front of {:X}, {:.0f} away, turned by {:.1f}, weapon {}, flags {:X} {:X}, {} ({})", apActor->formID, apFoe->formID, std::hypot(apFoe->position.x - apActor->position.x, apFoe->position.y - apActor->position.y), cOff, cWeapon, cFlags1, cFlags2, pDid, aFighter.Nudges);
}

bool BattleService::HoldsInside(uint32_t aFormId) const noexcept
{
    const auto it = m_roles.find(aFormId);
    return m_isOn && m_isShutIn && s_holdsGate && it != m_roles.end() && (it->second.Is == Role::kRaider || it->second.Is == Role::kDefender) && (it->second.Is == Role::kDefender) != m_battle.AreWeAttacking;
}

void BattleService::PickFront(const std::vector<const Actor*>& acFoes, Clock::time_point aNow) noexcept
{
    m_isShutIn = m_isOn && s_holdsGate && m_world.ctx().at<GateService>().IsShutIn(m_battle.City);
    if (!m_isShutIn)
    {
        m_pFront = nullptr;
        m_nextFront = aNow;
        return;
    }
    if (aNow < m_nextFront)
        return;
    m_nextFront = aNow + 3s;
    const CityGate* pBest = nullptr;
    size_t most = 0;
    for (const CityGate& acGate : CityGate::Of(m_battle.City))
    {
        size_t there = &acGate == m_pFront ? 4 : 0; // they don't run back and forth for one man
        there += std::count_if(acFoes.begin(), acFoes.end(), [&](const Actor* apFoe) { return acGate.IsOutside(apFoe->position.x, apFoe->position.y) && std::hypot(acGate.Outside.X - apFoe->position.x, acGate.Outside.Y - apFoe->position.y) < kAtTheGate; });
        if (there > most)
        {
            most = there;
            pBest = &acGate;
        }
    }
    if (pBest && pBest != m_pFront)
        spdlog::info("Battle: {} of them are in front of {}, those inside line up behind it", most, pBest->cpName);
    m_pFront = pBest;
}

bool BattleService::HoldGate(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    if (!m_pFront || aNow < aFighter.NoLine || m_healers.count(apActor->formID) || RiderService::StaysUp(apActor))
        return false;
    if (aFighter.LineSpot < 0 && std::hypot(m_pFront->Inside.X - apActor->position.x, m_pFront->Inside.Y - apActor->position.y) > kComesToLine)
        return false;
    return LineUp(apActor, aFighter, *m_pFront, false, aNow) != Line::kNone;
}

BattleService::Line BattleService::LineUp(Actor* apActor, Fighter& aFighter, const CityGate& acGate, bool aIsOutside, Clock::time_point aNow) noexcept
{
    const auto cLine = std::find_if(std::begin(kGateLines), std::end(kGateLines), [&](const GateLine& acLine) { return acLine.Place == acGate.Place && acLine.Number == acGate.Number && acLine.IsOutside == aIsOutside; });
    if (cLine == std::end(kGateLines) || aNow < aFighter.NoLine)
        return Line::kNone;
    if (std::exchange(aFighter.pLineGate, &acGate) != &acGate)
        aFighter.LineSpot = -1;
    const auto cPlace = [&](int aSpot) {
        const LineSpot& cSpot = kLineSpots[cLine->First + aSpot];
        NiPoint3 at{};
        at.x = static_cast<float>(acGate.At.X + cSpot.X);
        at.y = static_cast<float>(acGate.At.Y + cSpot.Y);
        at.z = static_cast<float>(acGate.At.Z + cSpot.Z);
        return at;
    };
    // A ram on its last bit of the way gets a lane
    const auto cRam = aIsOutside ? m_world.ctx().at<GateService>().RamFor(acGate, *apActor, ~0u) : std::nullopt;
    const bool cHasRam = cRam && std::hypot(cRam->At.x - acGate.Outside.X, cRam->At.y - acGate.Outside.Y) < kRamComes;
    const auto cIsInLane = [&](int aSpot) {
        if (!cHasRam)
            return false;
        const NiPoint3 cAt = cPlace(aSpot);
        const auto cIsClose = [&](const CityGate::Point& acFrom, const CityGate::Point& acTo) {
            const double cX = acTo.X - acFrom.X, cY = acTo.Y - acFrom.Y, cPart = std::clamp(((cAt.x - acFrom.X) * cX + (cAt.y - acFrom.Y) * cY) / std::max(1., cX * cX + cY * cY), 0., 1.);
            return std::hypot(acFrom.X + cX * cPart - cAt.x, acFrom.Y + cY * cPart - cAt.y) < kLane;
        };
        bool is = cIsClose(acGate.Outside, acGate.At);
        for (size_t i = acGate.Way.size() > 6 ? acGate.Way.size() - 6 : 0; i + 1 < acGate.Way.size() && !is; ++i)
            is = cIsClose(acGate.Way[i], acGate.Way[i + 1]);
        return is;
    };
    if (aFighter.LineSpot >= 0 && cIsInLane(aFighter.LineSpot))
        aFighter.LineSpot = -1;
    const auto cAwayFrom = [&](const NiPoint3& acAt) { return std::hypot(acAt.x - apActor->position.x, acAt.y - apActor->position.y); };
    const auto cNotNow = [&](Clock::duration aWaits) {
        aFighter.LineSpot = -1;
        aFighter.NoLine = aNow + aWaits;
        return Line::kNone;
    };
    // Inside a locked gate they stand by strength (GateRows.h), and everybody closes up when somebody has fallen
    if (!aIsOutside)
    {
        RankRows(acGate, cLine->First, cLine->Count, aNow);
        const auto cMine = m_rowPlaces.find(apActor->formID);
        if (cMine == m_rowPlaces.end())
            return cNotNow(6s);
        if (aFighter.LineSpot < 0 || (aFighter.LineSpot != cMine->second && aNow >= aFighter.NextStep))
        {
            aFighter.LineSpot = static_cast<int8_t>(cMine->second);
            aFighter.NextStep = aNow + 6s;
            aFighter.LineSince = aNow;
            aFighter.NextLine = {};
        }
    }
    // A place nobody has yet, the first ones first. When one of those in front has fallen, one from behind takes his place
    const bool cStepsUp = aIsOutside && aFighter.LineSpot >= 6 && aNow >= aFighter.NextStep;
    if (aIsOutside && (aFighter.LineSpot < 0 || cStepsUp))
    {
        std::set<int> taken;
        for (const auto& [formId, other] : m_fighters)
        {
            if (other.LineSpot >= 0 && other.pLineGate == &acGate && !other.DiedAt && acGate.IsOutside(other.LineX, other.LineY) == aIsOutside)
                taken.insert(other.LineSpot);
        }
        // Also not where somebody stands whom another player's game moves
        const auto cIsTaken = [&](const NiPoint3& acAt) {
            return std::any_of(m_roles.begin(), m_roles.end(), [&](const auto& acOne) {
                const Actor* pOther = acOne.first == apActor->formID ? nullptr : Cast<Actor>(TESForm::GetById(acOne.first));
                return pOther && !pOther->IsDead() && !m_fighters.count(acOne.first) && std::hypot(pOther->position.x - acAt.x, pOther->position.y - acAt.y) < 50.f;
            });
        };
        PAPYRUS_FUNCTION(int32_t, Actor, GetEquippedItemType, int32_t);
        const auto cIsBow = [&](int32_t aHand) { const int32_t cHeld = s_pGetEquippedItemType(apActor, aHand); return cHeld == 7 || cHeld == 12; };
        const bool cShoots = cIsBow(0) || cIsBow(1); // those stand behind the others
        const int cWas = aFighter.LineSpot;
        for (int i = 0; i < (cStepsUp ? (cShoots ? 0 : cWas - 5) : static_cast<int>(cLine->Count)) && aFighter.LineSpot == cWas; ++i)
        {
            const int cSpot = cShoots ? cLine->Count - 1 - i : i;
            if (!taken.count(cSpot) && !cIsInLane(cSpot) && !cIsTaken(cPlace(cSpot)))
                aFighter.LineSpot = static_cast<int8_t>(cSpot);
        }
        aFighter.NextStep = aNow + 6s;
        if (aFighter.LineSpot < 0)
            return cNotNow(12s);
        if (aFighter.LineSpot != cWas)
        {
            aFighter.LineSince = aNow;
            aFighter.NextLine = {};
        }
    }
    const NiPoint3 cStand = cPlace(aFighter.LineSpot);
    aFighter.LineX = cStand.x;
    aFighter.LineY = cStand.y;
    aFighter.MovedAt = aNow;
    aFighter.Stuck = 0;
    if (aNow - std::exchange(aFighter.LineSeen, aNow) > 5s) // he had somebody to fight
        aFighter.LineSince = aNow;
    if (const float cAway = cAwayFrom(cStand); cAway > (aFighter.LineSpot < cLine->AtDoor ? 60.f : kInLine))
    {
        if (aNow - aFighter.LineSince > 75s) // he doesn't get there
        {
            spdlog::info("Battle: {:X} can't get to place {} {} {}, {:.0f} away", apActor->formID, aFighter.LineSpot, aIsOutside ? "in front of" : "behind", acGate.cpName, cAway);
            return cNotNow(60s);
        }
        if (aNow >= aFighter.NextLine)
        {
            aFighter.NextLine = aNow + 7s;
            if (!SendToPost(apActor, cStand))
                return cNotNow(20s);
        }
        return Line::kWalks;
    }
    aFighter.LineSince = aNow;
    if (!apActor->actorState.IsWeaponDrawn() && aNow >= aFighter.NextLine)
    {
        aFighter.NextLine = aNow + 4s;
        PAPYRUS_FUNCTION(void, Actor, DrawWeapon);
        s_pDrawWeapon(apActor);
    }
    const float cTurn = std::atan2(static_cast<float>(acGate.At.X) - apActor->position.x, static_cast<float>(acGate.At.Y) - apActor->position.y);
    if (apActor->actorState.GetAttackState() == 0 && std::abs(std::remainder(cTurn - apActor->rotation.z, 6.2831853f)) > 0.3f)
        apActor->SetRotation(0.f, 0.f, cTurn);
    return aFighter.LineSpot < cLine->AtDoor ? Line::kAtDoor : Line::kStands;
}

// Where everybody who waits inside has their place: the weakest in front, then the stronger ones, and whoever shoots at the very back
void BattleService::RankRows(const CityGate& acGate, uint16_t aFirst, uint8_t aCount, Clock::time_point aNow) noexcept
{
    if (m_pRowsAt == &acGate && aNow < m_nextRows)
        return;
    m_pRowsAt = &acGate;
    m_nextRows = aNow + 3s;
    PAPYRUS_FUNCTION(int32_t, Actor, GetEquippedItemType, int32_t);
    std::vector<GateRows::Man> men;
    for (const auto& [formId, _] : m_roles)
    {
        const auto cGarrisoned = m_garrisoned.find(formId); // at the bell, with or without a battle (BattleGarrison.inl)
        if ((!HoldsInside(formId) && (cGarrisoned == m_garrisoned.end() || cGarrisoned->second != acGate.Place)) || m_healers.count(formId) || m_climbers.count(formId) || m_orders.count(formId) || m_marching.count(formId))
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || pActor->actorState.IsBleedingOut() || RiderService::StaysUp(pActor) ||
            std::hypot(acGate.Inside.X - pActor->position.x, acGate.Inside.Y - pActor->position.y) > kComesToLine)
            continue;
        // Bow or crossbow in a hand, a staff or a spell in the right one. Whoever has once is one: they change to the blade up close
        const int32_t cLeft = s_pGetEquippedItemType(pActor, 0), cRight = s_pGetEquippedItemType(pActor, 1);
        if (cRight == 7 || cRight == 12 || cLeft == 7 || cLeft == 12)
            m_bowmen.insert(formId);
        men.push_back({formId, static_cast<int>(pActor->GetLevel()), m_bowmen.count(formId) || cRight == 8 || cRight == 9});
    }
    std::vector<int> spots;
    for (int i = 0; i < static_cast<int>(aCount); ++i)
    {
        const LineSpot& cSpot = kLineSpots[aFirst + i];
        NiPoint3 at{};
        at.x = static_cast<float>(acGate.At.X + cSpot.X);
        at.y = static_cast<float>(acGate.At.Y + cSpot.Y);
        if (!IsUnderLadder(at))
            spots.push_back(i);
    }
    m_rowPlaces = GateRows::Place(std::move(men), spots);
}

// The height of the ground inside a gate: that of the place in a row that is closest
float BattleService::GroundBehind(const CityGate& acGate, float aX, float aY) const noexcept
{
    float height = static_cast<float>(acGate.Inside.Z), best = 600.f;
    for (const GateLine& acLine : kGateLines)
    {
        if (acLine.Place != acGate.Place || acLine.Number != acGate.Number || acLine.IsOutside)
            continue;
        for (int i = 0; i < static_cast<int>(acLine.Count); ++i)
        {
            const LineSpot& cSpot = kLineSpots[acLine.First + i];
            const float cAway = std::hypot(static_cast<float>(acGate.At.X + cSpot.X) - aX, static_cast<float>(acGate.At.Y + cSpot.Y) - aY);
            if (cAway < best)
            {
                best = cAway;
                height = static_cast<float>(acGate.At.Z + cSpot.Z);
            }
        }
    }
    return height;
}

void BattleService::TurnToBeside(Actor* apActor, Fighter& aFighter, Actor* apFoe, Clock::time_point aNow) noexcept
{
    PushOn(apActor, aFighter, false, aNow);
    if (aFighter.CalmUntil != Clock::time_point{}) // whoever is called off has none
    {
        apActor->SetActorValue(ActorValueInfo::kAggression, std::max(aFighter.Temper, 1.f));
        apActor->SetActorValue(ActorValueInfo::kAssistance, 1.f);
        aFighter.CalmUntil = {};
    }
    // Without an end to the fight in between: with it he'd put his weapon away first
    if (apActor->IsInCombat())
        apActor->SetCombatTargetEx(apFoe);
    if (apActor->GetCombatTarget() != apFoe)
        apActor->StartCombat(apFoe);
    aFighter.NextTurn = aNow + 1500ms;
    aFighter.MovedAt = aFighter.FightAt = aNow;
    aFighter.Stuck = 0;
    if (aFighter.Against != apFoe->formID)
    {
        aFighter.Against = apFoe->formID;
        aFighter.ActedAt = aNow;
        aFighter.Nudges = 0;
        aFighter.FoeHealth = apFoe->GetActorValue(ActorValueInfo::kHealth);
        aFighter.ActX = apActor->position.x;
        aFighter.ActY = apActor->position.y;
    }
}

bool BattleService::IsStorming(uint32_t aFormId) const noexcept
{
    const auto it = m_roles.find(aFormId);
    if (it == m_roles.end() || (it->second.Is != Role::kRaider && it->second.Is != Role::kDefender))
        return false;
    return m_isOn ? (it->second.Is == Role::kDefender) == m_battle.AreWeAttacking : !m_onPatrol.count(aFormId);
}

// Asked again and again, else somebody else gets his place
bool BattleService::IsAtWinch(Actor* apActor) const noexcept
{
    const auto cRole = m_roles.find(apActor->formID);
    if (cRole == m_roles.end() || m_healers.count(apActor->formID) || RiderService::StaysUp(apActor))
        return false;
    uint32_t sides = 0;
    for (uint8_t i = 0; i < 32; ++i)
        sides |= cRole->second.Side == i || RelationOf(cRole->second.Side, i) == kOurAlly ? 1u << i : 0u;
    return m_world.ctx().at<GateService>().WinchFor(apActor, sides).has_value();
}

bool BattleService::GoesWithRam(const Actor* apActor) const noexcept
{
    const auto cRole = m_roles.find(apActor->formID);
    if (apActor->formID % kWithRam != 0 || cRole == m_roles.end())
        return false;
    uint32_t sides = 0;
    for (uint8_t i = 0; i < 32; ++i)
        sides |= cRole->second.Side == i || RelationOf(cRole->second.Side, i) == kOurAlly ? 1u << i : 0u;
    return m_world.ctx().at<GateService>().NeedsHim(m_battle.City, *apActor, sides);
}

// Whoever is still in front of the gap doesn't fight somebody behind the wall: in a fight he goes straight at him and ends up at the wall beside the
// gate (seen 31/12, half of 34 men a minute later). Only who stands in the gap itself, or right in front of it, fights those who block it
bool BattleService::RunsOn(const Actor* apActor, const Fighter& acFighter, const Actor* apFoe) const noexcept
{
    if (!acFighter.pGap)
        return false;
    const CityGate& cGap = *acFighter.pGap;
    const float cOff = std::hypot(apFoe->position.x - apActor->position.x, apFoe->position.y - apActor->position.y);
    if (cGap.IsOutside(apFoe->position.x, apFoe->position.y))
        return cOff > kFightsOutside;
    const double cX = cGap.Outside.X - cGap.Inside.X, cY = cGap.Outside.Y - cGap.Inside.Y, cLength = std::max(1., std::hypot(cX, cY));
    const double cBeside = std::abs((apActor->position.y - cGap.At.Y) * cX - (apActor->position.x - cGap.At.X) * cY) / cLength;
    return cOff > kBlocksIt || cBeside > kPosts * 1.4;
}

/* push61 */
// Two on both sides of the wall, and the line between them doesn't go through the gap: neither reaches the other
bool BattleService::IsWallBetween(const CityGate& acGap, const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    const double cX = acGap.Outside.X - acGap.Inside.X, cY = acGap.Outside.Y - acGap.Inside.Y, cLength = std::max(1., std::hypot(cX, cY));
    const auto cOut = [&](const NiPoint3& acAt) { return ((acAt.x - acGap.At.X) * cX + (acAt.y - acGap.At.Y) * cY) / cLength; };
    const auto cSide = [&](const NiPoint3& acAt) { return ((acAt.y - acGap.At.Y) * cX - (acAt.x - acGap.At.X) * cY) / cLength; };
    const double cA = cOut(acA), cB = cOut(acB);
    if ((cA > 0.) == (cB > 0.))
        return false;
    return std::abs(cSide(acA) + (cSide(acB) - cSide(acA)) * cA / (cA - cB)) > (acGap.IsCity || acGap.IsWall ? kPosts * 1.3 : 85.); // beside a village gate stand towers, 80 from its middle
}

const CityGate* BattleService::GapFor(const Actor* apActor) const noexcept
{
    const auto& cGates = m_world.ctx().at<GateService>();
    if (cGates.InTheWay(m_battle.City, apActor->position))
        return nullptr;
    const CityGate* pGap = cGates.GapNear(m_battle.City, apActor->position);
    if (!pGap || std::hypot(pGap->At.X - apActor->position.x, pGap->At.Y - apActor->position.y) > kNoLonger * 0.8 || !pGap->IsOutside(apActor->position.x, apActor->position.y))
        return nullptr;
    uint32_t sides = 0;
    const auto cRole = m_roles.find(apActor->formID);
    for (uint8_t i = 0; i < 32; ++i)
        sides |= cRole == m_roles.end() || cRole->second.Side == i || RelationOf(cRole->second.Side, i) == kOurAlly ? 1u << i : 0u;
    return cGates.GoesOn(m_battle.City, *apActor, sides) ? nullptr : pGap; // the ram goes in as well
}

// Runs with the weapon in the hand, and no fight of the game's own takes him anywhere. Only what he does at the moment gets it, so this is for calling again
// and again (KeepsOut in RiderService does the same for those on a horse)
void BattleService::PushOn(Actor* apActor, Fighter& aFighter, bool aDoes, Clock::time_point aNow) noexcept
{
    using TUpdateIgnoring = void(AIProcess*, Actor*, void*);
    POINTER_SKYRIMSE(TUpdateIgnoring, s_updateIgnoring, 39181);
    constexpr uint32_t kOwnPace = 0x2000, kIgnoresCombat = 0x100000, kWeaponOut = 0x800000;
    if (!std::exchange(aFighter.Pushes, aDoes) && !aDoes)
        return;
    if (!aDoes && aFighter.CalmUntil != Clock::time_point{})
        aFighter.CalmUntil = aNow; // his temper back at the next look
    AIProcess* pProcess = apActor->currentProcess;
    if (!pProcess || !pProcess->package)
        return;
    if (aDoes)
    {
        aFighter.PushedAt = aNow;
        pProcess->packageFlags |= kOwnPace | kIgnoresCombat | kWeaponOut;
        pProcess->packageInterrupts = 0; // or he stops to watch the others
        pProcess->packagePace = 2;       // runs
    }
    else
        pProcess->packageFlags &= ~kIgnoresCombat;
    s_updateIgnoring.Get()(pProcess, apActor, nullptr);
}

// To the middle in front of the gap first when he stands beside the posts, then through it, then on from where he is. All at once they'd have to find
// a way across the whole town, and stand there until they have one. True: that's all he does for now
bool BattleService::GoThrough(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    const CityGate& cGap = *aFighter.pGap;
    const double cX = cGap.Outside.X - cGap.Inside.X, cY = cGap.Outside.Y - cGap.Inside.Y, cLength = std::max(1., std::hypot(cX, cY));
    const double cAwayX = apActor->position.x - cGap.At.X, cAwayY = apActor->position.y - cGap.At.Y;
    const double cOut = (cAwayX * cX + cAwayY * cY) / cLength, cBeside = std::abs(cAwayY * cX - cAwayX * cY) / cLength;
    if (cOut < kBehindIt || aNow > aFighter.GapUntil || std::hypot(cAwayX, cAwayY) > kNoLonger)
    {
        if (aNow > aFighter.GapUntil)
            spdlog::info("Battle: {:X} isn't through {} yet, {:.0f} in front of it and {:.0f} beside", apActor->formID, cGap.cpName, cOut, cBeside);
        aFighter.pGap = nullptr;
        aFighter.IsAtGate = false;
        aFighter.MovedAt = {}; // looked at anew, from here
        return true;
    }
    if (s_pushesOn > 0)
    {
        // On both sides of these gates stands a round tower, and the walk map knows nothing of it: whoever takes the straight way from beside the gap pushes against
        // it and stays there (31/12, Aurora: 20 of 60 a minute after the gate broke). So he goes round it: out from the wall, to the middle in front of the gap,
        // then through it, each to a spot of his own behind it. The gates of the big cities have none, there it's only the corner of the wall
        constexpr double kTower = 157., kRound = 104.; // from the middle of the gap, and how close he comes to its own middle
        const double cSigned = (cAwayY * cX - cAwayX * cY) / cLength, cBehind = -std::hypot(cGap.Inside.X - cGap.At.X, cGap.Inside.Y - cGap.At.Y);
        const double cOwn = static_cast<double>((apActor->formID * 2654435761u >> 16) % 100) - 50.;
        const auto cPasses = [&](double aDeep, double aSide) { // the straight way there
            const double cD = aDeep - cOut, cS = aSide - cSigned, cSquare = std::max(1., cD * cD + cS * cS);
            for (const double cTower : {-kTower, kTower})
            {
                const double cPart = std::clamp((-cOut * cD + (cTower - cSigned) * cS) / cSquare, 0., 1.);
                if (cPart > 0.02 && std::hypot(cOut + cD * cPart, cSigned + cS * cPart - cTower) < kRound)
                    return false;
            }
            return true;
        };
        const bool cHasTowers = !cGap.IsCity && !cGap.IsWall && s_gapWay != 9;
        const bool cIsAtWall = cHasTowers ? cOut > 0. && !(cOut < 90. && std::abs(cSigned) < 80.) && !cPasses(cBehind, cOwn) : cOut > -20. && cOut < kCloseUp && std::abs(cSigned) > kPosts;
        double deep = cBehind, side = cOwn;
        if (cIsAtWall)
        {
            deep = cHasTowers ? 165. : 110.;
            side = std::copysign(cHasTowers ? 15. + std::abs(cOwn) * 0.5 : 45., cSigned);
            if (cHasTowers && !cPasses(deep, side)) // he stands right beside the tower
                side = cSigned;
        }
        const double cDeep = deep, cSide = side;
        const size_t cWay = !cIsAtWall ? 1001 : cSide == cSigned ? 1003 : 1000;
        if (s_gapWay > 0 && aFighter.GateSpot == cWay && aNow - aFighter.GapSince < 3s) // on his way
        {
            aFighter.Stuck = 0;
            aFighter.MovedAt = aNow;
            return true;
        }
        aFighter.Stuck = 0;
        aFighter.MovedAt = aNow;
        if (aFighter.GateSpot == cWay && aNow < aFighter.NextGate)
            return true;
        NiPoint3 to{};
        to.x = static_cast<float>(cGap.At.X + cX / cLength * cDeep - cY / cLength * cSide);
        to.y = static_cast<float>(cGap.At.Y + cY / cLength * cDeep + cX / cLength * cSide);
        to.z = static_cast<float>(cIsAtWall ? (cGap.At.Z + cGap.Outside.Z) / 2. : cGap.Inside.Z);
        aFighter.GateSpot = cWay;
        aFighter.NextGate = aNow + 4s;
        if (SendToPost(apActor, to))
            return true;
    }
    const bool cIsBeside = cOut > 0. && cOut < kCloseUp && cBeside > kPosts; // else along the wall, never through
    const auto& cTo = cIsBeside ? cGap.Outside : cGap.Inside;
    const size_t cSpot = cIsBeside ? cGap.Number ? kOtherGates[(cGap.Number - 1) % kOtherGates.size()] : kGateSpot : kGapSpot + cGap.Number % 2;
    aFighter.Stuck = 0;
    aFighter.MovedAt = aNow;
    if (aFighter.GateSpot != cSpot || aNow >= aFighter.NextGate)
    {
        aFighter.GateSpot = cSpot;
        aFighter.NextGate = aNow + 3s;
        NiPoint3 to{};
        to.x = static_cast<float>(cTo.X);
        to.y = static_cast<float>(cTo.Y);
        to.z = static_cast<float>(cTo.Z);
        LeadTo(apActor, cSpot, to);
    }
    return true;
}

// True: that's all they do for now
bool BattleService::StormGate(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    GateService& cGates = m_world.ctx().at<GateService>();
    const CityGate* pGate = cGates.InTheWay(m_battle.City, apActor->position);
    const int8_t cHadSpot = std::exchange(aFighter.LineSpot, int8_t{-1}); // unless he stays in his row
    // Through the gate: whoever pushed the ram pushes it on to the barracks
    const bool cIsOpen = !pGate;
    // Their own rams and those of whoever is on their side
    uint32_t sides = 0;
    const auto cRole = m_roles.find(apActor->formID);
    const uint8_t cSide = cRole == m_roles.end() ? uint8_t{0xFF} : cRole->second.Side;
    for (uint8_t i = 0; i < 32; ++i)
        sides |= cSide == 0xFF || cSide == i || RelationOf(cSide, i) == kOurAlly ? 1u << i : 0u;
    // Two of them stay with their trebuchet
    if (const auto cWinch = cRole == m_roles.end() ? std::nullopt : cGates.WinchFor(apActor, sides))
    {
        cGates.Leave(apActor->formID);
        aFighter.Stuck = 0;
        aFighter.MovedAt = aNow;
        const size_t cPlace = kWinchSpot - cWinch->Slot;
        if (std::hypot(cWinch->At.x - apActor->position.x, cWinch->At.y - apActor->position.y) < 45.f)
            apActor->SetRotation(0.f, 0.f, cWinch->Turn);
        else if (!std::exchange(aFighter.IsAtGate, true) || aFighter.GateSpot != cPlace || std::hypot(aFighter.GateX - cWinch->At.x, aFighter.GateY - cWinch->At.y) > 40.f || aNow > aFighter.NextGate)
        {
            aFighter.GateSpot = cPlace;
            aFighter.GateX = cWinch->At.x;
            aFighter.GateY = cWinch->At.y;
            aFighter.NextGate = aNow + 6s;
            // Where nobody sees it he's there at once: at a gate that is shut he'd have to walk back through the whole battle
            if (std::hypot(cWinch->At.x - apActor->position.x, cWinch->At.y - apActor->position.y) > 1200.f && PutUnseen(apActor, cWinch->At))
                spdlog::info("Gates: {:X} is at the trebuchet, nobody saw him walk", apActor->formID);
            LeadTo(apActor, cPlace, cWinch->At);
        }
        return true;
    }
    if (cIsOpen)
        pGate = cGates.GoesOn(m_battle.City, *apActor, sides);
    else if (const auto cSquad = m_squad.find(apActor->formID); const CityGate* pPick = cGates.PickGate(m_battle.City, apActor->position, (cSquad == m_squad.end() ? apActor->formID : cSquad->second.Leader) * 2654435761u >> 16, sides, aFighter.pGate, aFighter.NoWay))
        pGate = pPick;
    if (!cIsOpen && pGate && std::exchange(aFighter.pGate, pGate) != pGate)
        aFighter.IsAtGate = false; // told anew where to go
    if (!pGate)
    {
        cGates.Leave(apActor->formID);
        if (aFighter.pGap)
            return GoThrough(apActor, aFighter, aNow);
        if (!std::exchange(aFighter.IsAtGate, false))
            return false;
        spdlog::info("Battle: the way is open, {:X} goes on", apActor->formID);
        SetApproach(false);
        const auto cAway = [&](const CityGate::Point& acAt) { return std::hypot(acAt.X - apActor->position.x, acAt.Y - apActor->position.y); };
        if (const CityGate* pGap = cGates.GapNear(m_battle.City, apActor->position); pGap && cAway(pGap->At) < kNoLonger * 0.8 && pGap->IsOutside(apActor->position.x, apActor->position.y))
        {
            aFighter.pGap = pGap;
            aFighter.GapUntil = aNow + 30s;
            aFighter.GateSpot = 0;
            return GoThrough(apActor, aFighter, aNow);
        }
        SendTo(apActor, aFighter, 0, aNow);
        return true;
    }
    NiPoint3 to{};
    to.x = static_cast<float>(pGate->Outside.X);
    to.y = static_cast<float>(pGate->Outside.Y);
    to.z = static_cast<float>(pGate->Outside.Z);
    // Some go with the ram, everybody close to it does
    const auto cPick = cGates.RamFor(*pGate, *apActor, sides);
    const std::optional<NiPoint3> cRam = cPick ? std::optional<NiPoint3>(cPick->At) : std::nullopt;
    const size_t cRamSpot = kRamSpot - 2 * std::min(cPick ? cPick->Number : 0, kMostRams - 1);
    const auto cAway = [&](const NiPoint3& acAt) { return std::hypot(acAt.x - apActor->position.x, acAt.y - apActor->position.y); };
    const bool cPushes = cRam && (cIsOpen || apActor->formID % kWithRam == 0 || (cAway(*cRam) < kAtRam * 2.f && !cPick->IsFull));
    if (cPushes)
    {
        // Eight of them have their hands on it, the others come behind
        float turn = 0.f;
        NiPoint3 lead{};
        const auto cCrew = cGates.Push(apActor, *pGate, cPick->Id, lead, turn);
        aFighter.Stuck = 0;
        aFighter.MovedAt = aNow;
        if (cCrew == GateService::Crew::kWalks)
        {
            aFighter.IsAtGate = true;
            return true;
        }
        if (cCrew == GateService::Crew::kLeads)
        {
            if (cAway(lead) < 40.f)
                apActor->SetRotation(0.f, 0.f, turn);
            else if (!std::exchange(aFighter.IsAtGate, true) || std::hypot(aFighter.GateX - lead.x, aFighter.GateY - lead.y) > 40.f || aNow > aFighter.NextGate)
            {
                aFighter.GateSpot = cRamSpot;
                aFighter.GateX = lead.x;
                aFighter.GateY = lead.y;
                aFighter.NextGate = aNow + 3s;
                LeadTo(apActor, cRamSpot, lead);
            }
            return true;
        }
        to.x = cRam->x - std::sin(turn) * 420.f;
        to.y = cRam->y - std::cos(turn) * 420.f;
        to.z = cRam->z;
    }
    else
        cGates.Leave(apActor->formID);
    if (std::hypot(apActor->position.x - aFighter.GateWasX, apActor->position.y - aFighter.GateWasY) > kGotOn || aFighter.GateMovedAt == Clock::time_point{} || cAway(to) < kAtGate * 2.f || apActor->IsInCombat())
    {
        aFighter.GateWasX = apActor->position.x;
        aFighter.GateWasY = apActor->position.y;
        aFighter.GateMovedAt = aNow;
    }
    else if (aNow - aFighter.GateMovedAt > kNoStep)
    {
        aFighter.GateMovedAt = aNow;
        // The point of the way that is closest to the gate and out of everybody's sight, if it's closer than where he stands
        const CityGate::Point* pBest = nullptr;
        const uint32_t cMixed = (apActor->formID + aFighter.Stuck) * 2654435761u;
        const auto cSpotAt = [](const CityGate::Point& acPoint) {
            NiPoint3 at{};
            at.x = static_cast<float>(acPoint.X);
            at.y = static_cast<float>(acPoint.Y);
            at.z = static_cast<float>(acPoint.Z);
            return at;
        };
        for (const auto& point : pGate->Way)
        {
            const NiPoint3 cAt = cSpotAt(point);
            if (std::hypot(cAt.x - to.x, cAt.y - to.y) < cAway(to) - 500.f && !IsSeen(cAt))
                pBest = &point;
        }
        spdlog::info("Battle: {:X} gets nowhere on the way to {}, stands at {:.0f} {:.0f} {:.0f}{}", apActor->formID, pGate->cpName, apActor->position.x, apActor->position.y, apActor->position.z, pBest ? ", goes on closer to it" : "");
        NiPoint3 beside = pBest ? cSpotAt(*pBest) : NiPoint3{};
        beside.x += (static_cast<float>(cMixed >> 24) / 127.5f - 1.f) * kBeside;
        beside.y += (static_cast<float>(cMixed >> 16 & 0xFF) / 127.5f - 1.f) * kBeside;
        beside.z += 20.f;
        if (pBest && PutUnseen(apActor, beside))
            aFighter.IsAtGate = false; // told anew where to go
        else
        {
            // Then another gate. When he got nowhere to any of them he goes on from outside of this one, and tries them all again
            aFighter.NoWay |= 1u << (pGate->Number & 31u);
            const auto cGatesHere = CityGate::Of(m_battle.City);
            if (std::all_of(cGatesHere.begin(), cGatesHere.end(), [&](const CityGate& acGate) { return (aFighter.NoWay >> (acGate.Number & 31u) & 1u) != 0; }))
            {
                aFighter.NoWay = 0;
                NiPoint3 outside = cSpotAt(pGate->Outside);
                outside.x += (static_cast<float>(cMixed >> 24) / 127.5f - 1.f) * kBeside;
                outside.y += (static_cast<float>(cMixed >> 16 & 0xFF) / 127.5f - 1.f) * kBeside;
                outside.z += 20.f;
                if (PutUnseen(apActor, outside))
                    spdlog::info("Battle: {:X} goes on from outside of {}", apActor->formID, pGate->cpName);
            }
            aFighter.IsAtGate = false;
        }
    }
    // Those who reach the wood in front, the others in rows behind them, and not a heap of everybody who hacks at the air
    if (!cPushes && s_linesUp && cAway(to) < kAtGate * 2.f)
    {
        aFighter.LineSpot = cHadSpot;
        const Line cIs = LineUp(apActor, aFighter, *pGate, true, aNow);
        if (cIs != Line::kNone)
        {
            aFighter.IsAtGate = true;
            aFighter.GateSpot = 0; // told anew when he leaves it
            if (cIs != Line::kAtDoor || aNow < aFighter.NextSwing || !apActor->actorState.IsWeaponDrawn() || apActor->actorState.GetAttackState())
                return true;
            aFighter.NextSwing = aNow + 1700ms + std::chrono::milliseconds(apActor->formID * 37 % 1300);
            Strike(apActor);
            return true;
        }
    }
    const size_t cSpot = cPushes ? cRamSpot - 1 : pGate->Number ? kOtherGates[(pGate->Number - 1) % kOtherGates.size()] : kGateSpot;
    aFighter.Stuck = 0;
    aFighter.MovedAt = aNow;
    if (!std::exchange(aFighter.IsAtGate, true) || aFighter.GateSpot != cSpot || std::hypot(aFighter.GateX - to.x, aFighter.GateY - to.y) > kMoved || (cAway(to) > kAtGate && aNow > aFighter.NextGate))
    {
        aFighter.GateSpot = cSpot;
        aFighter.GateX = to.x;
        aFighter.GateY = to.y;
        aFighter.NextGate = aNow + 8s;
        LeadTo(apActor, cSpot, to);
        return true;
    }
    if (cPushes || cAway(to) > kAtGate || aNow < aFighter.NextSwing)
        return true;
    // There. Bows shoot at whoever is on the wall, everybody else hacks at the wood
    aFighter.NextSwing = aNow + 2200ms + std::chrono::milliseconds(apActor->formID * 37 % 1300);
    if (!apActor->actorState.IsWeaponDrawn())
    {
        PAPYRUS_FUNCTION(void, Actor, DrawWeapon);
        s_pDrawWeapon(apActor);
        return true;
    }
    if (apActor->actorState.GetAttackState())
        return true;
    apActor->SetRotation(0.f, 0.f, std::atan2(static_cast<float>(pGate->At.X) - apActor->position.x, static_cast<float>(pGate->At.Y) - apActor->position.y));
    Strike(apActor);
    return true;
}
