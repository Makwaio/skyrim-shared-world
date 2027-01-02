// Part of BattleService.cpp, behind the others: what the watcher (NpcWatchService) has to know of a soldier's orders, and the few things it
// may do about them. All of them go through what is there already: GoRound, SendTo, the marks of the march. Nobody is set down anywhere here

namespace
{
constexpr float kIsOnTheWay = 300.f; // closer to where they're going than that they're there

// "Riverwood", empty for a place without a name
std::string NameOfPlace(size_t aPlace) noexcept
{
    if (aPlace >= BattleRoad::kPlaces)
        return {};
    std::string name = TownOf(aPlace);
    return name == "this place" ? std::string() : name;
}
} // namespace

const SquadStep* BattleService::StepOf(uint32_t aFormId) const noexcept
{
    const auto cWhose = m_party.find(aFormId);
    const auto cPlatoon = cWhose == m_party.end() ? m_platoons.end() : m_platoons.find(cWhose->second);
    if (cPlatoon == m_platoons.end())
        return nullptr;
    const auto& cMen = cPlatoon->second.Men;
    const auto cMan = std::find_if(cMen.begin(), cMen.end(), [&](const Man& acMan) { return acMan.FormId == aFormId; });
    const auto cJob = cMan == cMen.end() ? cPlatoon->second.Jobs.end() : cPlatoon->second.Jobs.find(cMan->Group);
    return cJob == cPlatoon->second.Jobs.end() || cJob->second.Steps.empty() ? nullptr : &cJob->second.Steps.front();
}

BattleService::Duty BattleService::DutyOf(Actor* apActor) noexcept
{
    Duty duty{};
    const uint32_t cId = apActor->formID;
    if (!IsASoldier(cId))
        return duty;
    duty.IsOurs = true;
    duty.IsParty = m_party.count(cId) != 0;
    duty.IsInBattle = m_isOn;
    const bool cIsCaptive = m_captives.count(cId) != 0 || m_tied.count(cId) != 0 || HasGivenUp(cId);
    duty.IsCalm = cIsCaptive || m_calm.count(cId) != 0 || m_crouching.count(cId) != 0;
    const auto cServer = ServerIdOf(cId);
    duty.IsPlaced = cIsCaptive || m_climbers.count(cId) != 0 || m_workers.count(cId) != 0 || m_inRows.count(cId) != 0 || m_crouching.count(cId) != 0 || m_retreating.count(cId) != 0 || m_garrisoned.count(cId) != 0 || (cServer && m_shadows.count(*cServer) != 0) ||
                    RiderService::StaysUp(apActor) || RiderService::IsGettingOn(apActor) || BrawlService::IsInHands(apActor) || NpcTalkService::IsWithSteel(cId) || m_world.ctx().at<ShackleService>().IsLeading(apActor) ||
                    m_world.ctx().at<NpcTalkService>().IsStandingStill(cId);
    const auto cGoes = [&](const NiPoint3& acTo, float aThere) {
        duty.To = acTo;
        duty.HasGoal = Flat(acTo, apActor->position) > aThere;
    };
    const auto it = m_fighters.find(cId);

    if (duty.IsParty)
    {
        const SquadStep* const pStep = StepOf(cId);
        const auto cMarch = m_marching.find(cId);
        if (cMarch == m_marching.end())
            return duty;
        if (cMarch->second.SentAt != Clock::time_point{})
            cGoes(cMarch->second.To, kIsOnTheWay);
        if (pStep && (pStep->What == SquadStep::kHold || pStep->What == SquadStep::kDefend))
        {
            duty.HasPost = true;
            duty.Post = pStep->What == SquadStep::kHold ? cMarch->second.Stand : PointOf(*pStep);
        }
        const bool cIsBack = !pStep || pStep->What == SquadStep::kFollow || pStep->What == SquadStep::kFallBack;
        duty.Where = cIsBack ? "your commander " + m_party.at(cId) : pStep->What == SquadStep::kHold ? "where you were told to hold" : pStep->Name.empty() ? "where you were sent" : std::string(pStep->Name.c_str());
        return duty;
    }
    if (const auto cOrder = m_orders.find(cId); cOrder != m_orders.end())
    {
        const Ordered& order = cOrder->second;
        NiPoint3 to = apActor->position;
        to.x = order.X, to.y = order.Y, to.z = order.Z;
        if (order.Next != Clock::time_point{})
            cGoes(to, kIsOnTheWay);
        duty.Where = order.IsFollowing ? "whoever leads you" : order.Way.empty() || order.Way.front().Name.empty() ? "where you were sent" : order.Way.front().Name;
        return duty;
    }
    if (it == m_fighters.end())
        return duty;
    const Fighter& fighter = it->second;

    // A post: of somebody who guards a place, or at an outpost beside the road
    if (!m_isOn && fighter.Watch >= 0)
    {
        const auto cPosts = BattleMuster::Outposts();
        const auto cNumber = static_cast<size_t>(fighter.Watch);
        if (fighter.Post)
            duty.Post = ToPoint(fighter.Post->At), duty.HasPost = true;
        else if (fighter.Watch < kGuards && cNumber / 4 < cPosts.size())
            duty.Post = ToPoint(cPosts[cNumber / 4].Men[cNumber % 4]), duty.HasPost = true;
        if (duty.HasPost)
            cGoes(duty.Post, kIsOnTheWay);
        duty.Where = "your post";
        return duty;
    }
    if (const Column* pColumn = ColumnOf(apActor))
    {
        const BattleRoad& road = *pColumn->pRoad;
        duty.Where = NameOfPlace(pColumn->To);
        if (pColumn->Halts || road.GetLap() > 0.) // they wait
        {
            duty.IsPlaced = true;
            return duty;
        }
        if (fighter.Way >= 0. && road.GetLength() - fighter.Way > kThere)
        {
            const auto cOn = road.At(fighter.Way + 600.);
            duty.To.x = cOn.X, duty.To.y = cOn.Y, duty.To.z = cOn.Z;
            duty.HasGoal = true;
        }
        return duty;
    }
    if (!m_isOn)
        return duty;
    const auto& ground = BattleGround::Of(m_battle.City);
    duty.Where = ground.cpName ? ground.cpName : "";
    // At a gate everybody has a place or a turn to wait for (BattleGates.cpp)
    if (HoldsInside(cId) || fighter.IsAtGate || fighter.pGap || fighter.LineSpot >= 0)
        duty.IsPlaced = true;
    else if (fighter.Goal < ground.Goals.size() && CanReach(ground.Goals, fighter.Goal))
        cGoes(ToPoint(ground.Goals[fighter.Goal]), kThere);
    return duty;
}

std::string BattleService::DoingOf(Actor* apActor) noexcept
{
    const uint32_t cId = apActor->formID;
    if (!IsASoldier(cId))
        return {};
    const Duty cDuty = DutyOf(apActor);
    const std::string cWhere = cDuty.Where;
    if (m_captives.count(cId) || m_tied.count(cId) || HasGivenUp(cId))
        return "a prisoner who gave up";
    if (cDuty.IsParty)
    {
        const std::string cBy = " by order of your commander " + m_party.at(cId);
        const SquadStep* const pStep = StepOf(cId);
        const std::string cAt = pStep && !pStep->Name.empty() ? std::string(pStep->Name.c_str()) : std::string("the spot you were shown");
        switch (pStep ? pStep->What : uint8_t{SquadStep::kFollow})
        {
        case SquadStep::kHold: return "holding your ground" + cBy;
        case SquadStep::kDefend: return "defending " + cAt + cBy;
        case SquadStep::kAttack: return "attacking" + cBy;
        case SquadStep::kTake: return "taking " + cAt + cBy;
        case SquadStep::kPatrol: return "patrolling " + cAt + cBy;
        case SquadStep::kFallBack: return "falling back to your commander " + m_party.at(cId);
        case SquadStep::kLineUp: return "standing in ranks" + cBy;
        default: return "following your commander " + m_party.at(cId);
        }
    }
    if (const auto it = m_orders.find(cId); it != m_orders.end())
    {
        const std::string cBy = it->second.Leader ? " by order of your commander" : " because " + it->second.Who + " told you to";
        return it->second.IsFollowing ? "following" + cBy : (cDuty.HasGoal ? "going to " : "staying at ") + cWhere + cBy;
    }
    if (m_workers.count(cId) || m_climbers.count(cId))
        return "at work on a ladder or a watchtower by order of your commander";
    if (m_retreating.count(cId))
        return "going in through the gate because the garrison bell rang";
    if (m_garrisoned.count(cId))
        return "waiting in the ranks behind the gate because the garrison bell rang";
    const std::string cOf = WhoseSoldier(apActor), cFor = cOf.empty() ? std::string() : " for " + cOf;
    if (m_isOn)
    {
        const auto cRole = m_roles.find(cId);
        const bool cComes = cRole != m_roles.end() && (cRole->second.Is == Role::kDefender) == m_battle.AreWeAttacking;
        return (cComes ? "attacking " : "defending ") + (cWhere.empty() ? std::string("this place") : cWhere) + cFor + " under your commander";
    }
    if (cDuty.HasPost)
        return (cDuty.HasGoal ? "on the way to your post" : "standing guard at your post") + cFor;
    if (const Column* pColumn = ColumnOf(apActor))
    {
        if (pColumn->pRoad->GetLap() > 0.)
            return "on duty with your company" + (cWhere.empty() ? std::string() : " at " + cWhere) + cFor;
        return (pColumn->Halts ? "halted on the march" : "marching") + (cWhere.empty() ? std::string(" where your orders send you") : " to " + cWhere) + cFor + " by order of your commander";
    }
    return {};
}

bool BattleService::AreComrades(const Actor* apOne, const Actor* apOther) noexcept
{
    const auto cOne = m_roles.find(apOne->formID), cOther = m_roles.find(apOther->formID);
    const auto cIsSoldier = [&](const auto& acIt) { return acIt != m_roles.end() && (acIt->second.Is == Role::kRaider || acIt->second.Is == Role::kDefender) && acIt->second.Side < BattleSide::All().size(); };
    if (!cIsSoldier(cOne) || !cIsSoldier(cOther) || m_conjured.count(apOne->formID) || m_conjured.count(apOther->formID))
        return false;
    if (m_isOn ? cOne->second.Is != cOther->second.Is : RelationOf(cOne->second.Side, cOther->second.Side) != kAlly)
        return false;
    // Two players may lead men of the same side against each other
    const auto cOneWhose = m_party.find(apOne->formID), cOtherWhose = m_party.find(apOther->formID);
    const bool cIsOneLed = cOneWhose != m_party.end(), cIsOtherLed = cOtherWhose != m_party.end();
    if ((cIsOneLed || cIsOtherLed) && (!cIsOneLed || !cIsOtherLed || cOneWhose->second != cOtherWhose->second))
        return false;
    // Somebody told him to go for that one
    if (std::any_of(m_hunted.begin(), m_hunted.end(), [&](const auto& acOne) { return acOne.first == apOther; }))
        return false;
    const SquadStep* const pStep = StepOf(apOne->formID);
    const auto cServer = ServerIdOf(apOther->formID);
    return !pStep || pStep->What != SquadStep::kAttack || !cServer || pStep->Target != *cServer;
}

bool BattleService::GetsOn(Actor* apActor) noexcept
{
    const uint32_t cId = apActor->formID;
    const auto cNow = Clock::now();
    const Duty cDuty = DutyOf(apActor);
    if (!cDuty.HasGoal || cDuty.IsPlaced)
        return false;
    if (cDuty.IsParty) // UpdatePlatoon has him walk by the nearest road after eight seconds. All there is to do is to say it anew
        return GoesOn(apActor);
    const auto it = m_fighters.find(cId);
    if (it == m_fighters.end())
        return false;
    if (cNow < it->second.AroundUntil) // on a way round already
        return true;
    return GoRound(apActor, it->second, cDuty.To, cNow);
}

bool BattleService::GoesOn(Actor* apActor) noexcept
{
    const uint32_t cId = apActor->formID;
    if (const auto it = m_marching.find(cId); it != m_marching.end())
    {
        it->second.SentAt = it->second.NextFoe = {};
        return true;
    }
    if (m_party.count(cId))
        return false;
    if (const auto it = m_orders.find(cId); it != m_orders.end())
    {
        it->second.Next = {};
        return true;
    }
    const auto it = m_fighters.find(cId);
    if (it == m_fighters.end())
        return false;
    Fighter& fighter = it->second;
    if (!m_isOn)
        fighter.Goal = static_cast<size_t>(-1); // WalkRoad and KeepWatch send him again
    else if (fighter.Goal < BattleGround::Of(m_battle.City).Goals.size())
        SendTo(apActor, fighter, fighter.Goal, Clock::now());
    else
        return false;
    return true;
}

bool BattleService::GoesBack(Actor* apActor) noexcept
{
    const Duty cDuty = DutyOf(apActor);
    if (!cDuty.HasPost)
        return false;
    if (apActor->IsInCombat())
        apActor->StopCombat();
    if (const auto it = m_fighters.find(apActor->formID); it != m_fighters.end())
    {
        it->second.Chases = 0;
        it->second.ChaseUntil = {};
        it->second.NextHunt = Clock::now() + kHuntAgain;
    }
    return GoesOn(apActor);
}
