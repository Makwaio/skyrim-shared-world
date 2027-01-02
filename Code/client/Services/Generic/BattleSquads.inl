// Part of BattleService.cpp: whom each player leads. The server has the say who is in which group and what that one does (SquadService),
// every game sees to the men it runs itself, and the game of their player tells when a group is done. With it the wheel (SquadWheel)

namespace
{
constexpr uint32_t kMarchers = 0x809, kFirstMarch = 0xD00, kMostMarching = 64; // the faction, whose rank says which of the marks is theirs
constexpr size_t kMostFoes = 5;        // go for the same one
constexpr float kNearTarget = 12000.f; // the men have to be able to walk there
constexpr auto kTapped = 300ms;        // let go sooner than that, and the wheel stays open
constexpr float kMouse = 0.45f;

struct Reach
{
    float Hunts{}; // so far around the place they go for somebody by themselves
    float Leash{}; // and further away than this they're called back out of a fight
};
Reach ReachOf(uint8_t aKind) noexcept
{
    switch (aKind)
    {
    case SquadStep::kHold: return {600.f, 900.f};
    case SquadStep::kDefend: return {2200.f, 2600.f};
    case SquadStep::kAttack: return {3500.f, 6000.f};
    case SquadStep::kTake: return {1400.f, 1700.f};
    case SquadStep::kPatrol: return {1800.f, 2600.f};
    case SquadStep::kFallBack: return {0.f, 0.f};
    case SquadStep::kLineUp: return {0.f, 500.f};
    default: return {1200.f, 1500.f};
    }
}

SquadStep StepAt(uint8_t aKind, const NiPoint3& acAt, std::string aName = {}) noexcept
{
    SquadStep step;
    step.What = aKind;
    step.X = static_cast<int32_t>(acAt.x), step.Y = static_cast<int32_t>(acAt.y), step.Z = static_cast<int32_t>(acAt.z);
    step.Name = aName.c_str();
    return step;
}

NiPoint3 PointOf(const SquadStep& acStep) noexcept
{
    NiPoint3 at{};
    at.x = static_cast<float>(acStep.X), at.y = static_cast<float>(acStep.Y), at.z = static_cast<float>(acStep.Z);
    return at;
}

// Rings of 8, 14, 20 and so on around a place
NiPoint3 InRing(const NiPoint3& acMiddle, size_t aNumber, size_t aCount, float aFirst) noexcept
{
    size_t ring = 0, before = 0;
    while (aNumber >= before + 8 + ring * 6)
        before += 8 + ring * 6, ++ring;
    const size_t cPlaces = std::max<size_t>(1, std::min(8 + ring * 6, aCount - before));
    const float cAngle = 6.2831853f * static_cast<float>(aNumber - before) / static_cast<float>(cPlaces) + static_cast<float>(ring) * 0.4f, cFar = aFirst + static_cast<float>(ring) * 170.f;
    NiPoint3 at = acMiddle;
    at.x += std::sin(cAngle) * cFar, at.y += std::cos(cAngle) * cFar;
    return at;
}

// aSide to the right of somebody who looks to aAngle, aAhead in front
NiPoint3 Beside(NiPoint3 aAt, float aAngle, float aSide, float aAhead) noexcept
{
    const float cSin = std::sin(aAngle), cCos = std::cos(aAngle);
    aAt.x += cSin * aAhead + cCos * aSide, aAt.y += cCos * aAhead - cSin * aSide;
    return aAt;
}

// In rows behind their player, the more there are the wider
NiPoint3 InRow(const Actor* apLeader, size_t aNumber, size_t aCount) noexcept
{
    const size_t cWide = aCount > 30 ? 5 : aCount > 12 ? 4 : 2;
    return Beside(apLeader->position, apLeader->rotation.z, (static_cast<float>(aNumber % cWide) - static_cast<float>(cWide - 1) / 2.f) * 150.f, -220.f - 140.f * static_cast<float>(aNumber / cWide));
}

// Where somebody is: the city they stand in, or the closest place with soldiers of its own
size_t PlaceAt(const NiPoint3& acAt) noexcept
{
    const auto cGrounds = BattleGround::All();
    for (size_t i = 0; i < cGrounds.size(); ++i)
    {
        if (Flat(acAt, ToPoint(cGrounds[i].Middle)) <= cGrounds[i].Reach)
            return i;
    }
    size_t place = BattleRoad::kPlaces;
    float nearest = kNearTarget;
    for (const BattleMuster& post : BattleMuster::All())
    {
        if (const float cFar = Flat(acAt, ToPoint(post.Middle)); cFar < nearest)
            nearest = cFar, place = post.Hold;
    }
    return place;
}

std::string TownOf(size_t aPlace) noexcept
{
    const auto cGrounds = BattleGround::All();
    if (aPlace < cGrounds.size())
        return cGrounds[aPlace].cpName;
    const BattleMuster* pPost = aPlace < BattleRoad::kPlaces ? BattleMuster::At(aPlace) : nullptr;
    return pPost && pPost->cpTitle ? pPost->cpTitle : "this place";
}

std::filesystem::path KeyFile() noexcept
{
    return std::filesystem::path(TiltedPhoques::GetPath()) / "command-wheel.txt";
}

std::string KeyName(int aKey) noexcept
{
    return ModKeys::NameOf(aKey);
}

// Nobody can play without these
bool IsNeededKey(int aKey) noexcept
{
    static constexpr int s_keys[] = {'W', 'A', 'S', 'D', 'E', VK_SPACE, VK_TAB, VK_RETURN, VK_LWIN, VK_RWIN, VK_F2, VK_RCONTROL, VK_LBUTTON, VK_RBUTTON};
    return std::find(std::begin(s_keys), std::end(s_keys), aKey) != std::end(s_keys);
}

// What else the mod does with a key
const char* UseOf(int aKey) noexcept
{
    for (uint32_t i = 0; i < ModKeys::kCount; ++i)
    {
        const auto cAction = static_cast<ModKeys::Action>(i);
        if (cAction != ModKeys::kWheel && cAction != ModKeys::kBody && ModKeys::Code(cAction) == aKey)
            return ModKeys::Title(cAction);
    }
    return aKey == VK_F3 || aKey == VK_F4 || aKey == VK_F8 ? "the debug view" : nullptr;
}

bool IsMenuInTheWay() noexcept
{
    static const BSFixedString s_menus[] = {"MapMenu", "InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "StatsMenu", "Journal Menu", "Book Menu", "Lockpicking Menu", "Sleep/Wait Menu", "TweenMenu", "FavoritesMenu", "MessageBoxMenu", "Dialogue Menu", "Training Menu"};
    const UI* pUI = UI::Get();
    return !pUI || pUI->IsGamePaused() || std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acMenu) { return pUI->GetMenuOpen(acMenu); });
}
} // namespace

namespace
{
bool IsYes(const char* acpName, const Actor* apActor) noexcept // one of the game's own questions about somebody
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", acpName);
    if (!pFunction || !apActor)
        return false;
    const PapyrusFunction<bool, Actor> cFunction(pFunction);
    return cFunction(apActor);
}
} // namespace

bool BattleService::IsASoldier(uint32_t aFormId) const noexcept
{
    const auto it = m_roles.find(aFormId);
    return m_party.count(aFormId) || (it != m_roles.end() && (it->second.Is == Role::kRaider || it->second.Is == Role::kDefender));
}

uint8_t BattleService::FightDuty(uint32_t aFormId) const noexcept
{
    const auto it = m_roles.find(aFormId);
    // A player's own men do what that player ordered
    if (!m_isOn || m_party.count(aFormId) || it == m_roles.end() || (it->second.Is != Role::kRaider && it->second.Is != Role::kDefender))
        return 0;
    return m_calm.count(aFormId) || m_crouching.count(aFormId) || m_inRows.count(aFormId) ? 1 : 2;
}

bool BattleService::MayBeHeld(uint32_t aFormId) const noexcept
{
    if (m_party.count(aFormId) || m_climbers.count(aFormId) || m_workers.count(aFormId) || FightDuty(aFormId) == 1)
        return false;
    const auto it = m_fighters.find(aFormId);
    // Nor whoever has a place in the rows inside a locked gate: they go there and wait
    return it == m_fighters.end() || (!it->second.pGap && !it->second.Pushes && !(it->second.IsInside && it->second.LineSpot >= 0));
}

bool BattleService::HoldsGround(uint32_t aFormId) const noexcept
{
    const auto it = m_roles.find(aFormId);
    return m_isOn && it != m_roles.end() && (it->second.Is == Role::kDefender) != m_battle.AreWeAttacking;
}

bool BattleService::IsManOf(uint32_t aFormId, const Actor* apPlayer) const noexcept
{
    const auto it = m_party.find(aFormId);
    return apPlayer && it != m_party.end() && it->second == SaidName(apPlayer);
}

BattleService::Platoon* BattleService::MyPlatoon() noexcept
{
    const auto it = PlayerCharacter::Get() ? m_platoons.find(SaidName(PlayerCharacter::Get())) : m_platoons.end();
    return it == m_platoons.end() ? nullptr : &it->second;
}

namespace
{
// An order in a sentence, for whoever got it
std::string OrderSaid(const std::string& acWho, const SquadStep& acStep) noexcept
{
    const std::string cAt = acStep.Name.empty() ? std::string("the spot they showed you") : std::string(acStep.Name.c_str());
    std::string what;
    switch (acStep.What)
    {
    case SquadStep::kFollow: what = "follow them"; break;
    case SquadStep::kHold: what = "hold where you stand"; break;
    case SquadStep::kDefend: what = "defend " + cAt; break;
    case SquadStep::kAttack: what = "attack"; break;
    case SquadStep::kTake: what = "take " + cAt + " and keep it"; break;
    case SquadStep::kPatrol: what = "patrol " + cAt; break;
    case SquadStep::kFallBack: what = "fall back to them"; break;
    case SquadStep::kLineUp: what = "form ranks"; break;
    default: what = "do what they showed you"; break;
    }
    return fmt::format("Your commander {} told you to {}.", acWho, what);
}
} // namespace

// The server says everything there is each time
void BattleService::OnSquad(const NotifySquad& acMessage) noexcept
{
    const auto cNow = Clock::now();
    const std::string cWho(acMessage.Who.c_str());
    m_nextInfo = {};
    if (acMessage.Men.empty())
    {
        m_platoons.erase(cWho);
        return;
    }
    Platoon& platoon = m_platoons[cWho];
    platoon.Leader = acMessage.Leader;
    std::set<uint32_t> jobbed; // who had a job until now
    for (const Man& man : platoon.Men)
    {
        if (man.Group)
            jobbed.insert(man.Id);
    }
    std::vector<Man> men;
    std::set<uint32_t> numbers;
    for (const Man& man : platoon.Men)
    {
        if (std::any_of(acMessage.Men.begin(), acMessage.Men.end(), [&](const NotifySquad::Man& acMan) { return acMan.Id == man.Id; }))
            numbers.insert(man.Number);
    }
    for (const NotifySquad::Man& told : acMessage.Men)
    {
        const auto cBefore = std::find_if(platoon.Men.begin(), platoon.Men.end(), [&](const Man& acMan) { return acMan.Id == told.Id; });
        Man man;
        if (cBefore != platoon.Men.end())
            man = *cBefore;
        else
        {
            man.Id = told.Id;
            man.SeenAt = cNow;
            while (numbers.count(man.Number))
                ++man.Number;
            numbers.insert(man.Number);
        }
        man.Group = told.Group;
        man.IsCalm = told.IsCalm;
        men.push_back(std::move(man));
    }
    platoon.Men = std::move(men);
    std::map<uint8_t, Job> jobs;
    for (const NotifySquad::Group& group : acMessage.Groups)
    {
        if (group.Steps.empty())
            continue;
        const auto cBefore = platoon.Jobs.find(group.Id);
        Job job;
        if (cBefore != platoon.Jobs.end() && cBefore->second.Serial == group.Serial)
            job = std::move(cBefore->second);
        else
            job.Serial = group.Serial, job.Since = cNow;
        job.Steps.assign(group.Steps.begin(), group.Steps.end());
        // Told something new: they remember being told (NpcThere.inl)
        if (cBefore == platoon.Jobs.end() || cBefore->second.Serial != group.Serial)
        {
            std::vector<Actor*> told;
            for (const Man& man : platoon.Men)
            {
                if (man.Group == group.Id)
                    told.push_back(BodyOf(man.Id));
            }
            m_world.ctx().at<NpcTalkService>().NotedFor(told, OrderSaid(cWho, job.Steps.front()));
        }
        jobs.emplace(group.Id, std::move(job));
    }
    // and whoever is called back from a job to their commander
    std::vector<Actor*> back;
    for (const Man& man : platoon.Men)
    {
        if (!man.Group && jobbed.count(man.Id))
            back.push_back(BodyOf(man.Id));
    }
    if (!back.empty())
        m_world.ctx().at<NpcTalkService>().NotedFor(back, fmt::format("You are back with your commander {} and follow them.", cWho));
    platoon.Jobs = std::move(jobs);
}

void BattleService::ForgetSquads() noexcept
{
    m_platoons.clear();
    m_marching.clear();
    m_watchMarks.clear();
    m_party.clear();
    UpdateRanks({});
    std::scoped_lock _(m_drawLock);
    m_wheel.Close();
    m_wheel.Set({});
    TiltedPhoques::DInputHook::Get().HoldMouse(false);
}

// Whoever isn't led any more goes on with what they did before
void BattleService::UpdateRanks(const std::set<uint32_t>& acOwn) noexcept
{
    const auto* pMarchers = Find<TESFaction>(kMarchers);
    for (auto it = m_ranked.begin(); it != m_ranked.end();)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(*it));
        if (pActor && !pActor->IsDead() && (m_marching.count(*it) || m_watchMarks.count(*it) || (!acOwn.empty() && !acOwn.count(*it))))
        {
            ++it; // still is, or another game runs them now
            continue;
        }
        if (pActor && pMarchers && !pActor->IsDead())
        {
            pActor->SetFactionRank(pMarchers, -1);
            Call<Actor>("Actor", "EvaluatePackage", pActor);
        }
        it = m_ranked.erase(it);
    }
}

BattleService::Marching* BattleService::MarchingOf(const Actor* apActor) noexcept
{
    if (const auto it = m_marching.find(apActor->formID); it != m_marching.end())
        return &it->second;
    std::set<uint32_t> taken;
    for (const auto& [_, marching] : m_marching)
        taken.insert(marching.Slot);
    for (const auto& [_, mark] : m_watchMarks)
        taken.insert(mark);
    uint32_t slot = 0;
    while (taken.count(slot))
        ++slot;
    // A player's own men come first: somebody in the rows at a gate gives up his mark (LineUp)
    if (slot >= kMostMarching && m_isOn && !m_watchMarks.empty())
    {
        const auto cGives = m_watchMarks.begin();
        slot = cGives->second;
        if (const auto it = m_fighters.find(cGives->first); it != m_fighters.end())
        {
            it->second.LineSpot = -1;
            it->second.NoLine = Clock::now() + 60s;
        }
        m_watchMarks.erase(cGives);
    }
    if (slot >= kMostMarching)
        return nullptr; // two players with 50 men each, and this game runs them all
    Marching marching;
    marching.Slot = slot;
    marching.Stand = apActor->position;
    return &m_marching.emplace(apActor->formID, marching).first->second;
}

// To where he keeps watch, and there he stays
bool BattleService::SendToPost(Actor* apActor, const NiPoint3& acPlace) noexcept
{
    auto it = m_watchMarks.find(apActor->formID);
    if (it == m_watchMarks.end())
    {
        std::set<uint32_t> taken;
        for (const auto& [_, marching] : m_marching)
            taken.insert(marching.Slot);
        for (const auto& [_, mark] : m_watchMarks)
            taken.insert(mark);
        uint32_t slot = kMostMarching;
        while (slot > 0 && taken.count(slot - 1))
            --slot;
        if (!slot)
            return false;
        it = m_watchMarks.emplace(apActor->formID, slot - 1).first;
    }
    const auto* pMark = Find<TESObjectREFR>(kFirstMarch + it->second);
    const auto* pMarchers = Find<TESFaction>(kMarchers);
    TESObjectCELL* pCell = CellAt(apActor->GetWorldSpace(), acPlace);
    if (!pMark || !pMarchers || !pCell)
        return false;
    pMark->MoveTo(pCell, acPlace);
    apActor->SetFactionRank(pMarchers, static_cast<int8_t>(it->second));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
    m_ranked.insert(apActor->formID);
    return true;
}

void BattleService::MarchTo(Actor* apActor, Marching& aMarching, const NiPoint3& acTo, float aLeash, bool aIsCrowd, Clock::time_point aNow) noexcept
{
    const float cAway = Flat(apActor->position, acTo);
    if (cAway > aLeash && apActor->IsInCombat())
        apActor->StopCombat();
    const bool cWasSent = aMarching.SentAt != Clock::time_point{}, cMoved = Flat(aMarching.To, acTo) > 100.f;
    if (cWasSent && (cMoved ? aIsCrowd && aNow - aMarching.SentAt < 1s : cAway < 150.f || aNow - aMarching.SentAt < 4s))
        return;
    const auto* pMark = Find<TESObjectREFR>(kFirstMarch + aMarching.Slot);
    const auto* pMarchers = Find<TESFaction>(kMarchers);
    TESObjectCELL* pCell = CellAt(apActor->GetWorldSpace(), acTo);
    if (!pMark || !pMarchers)
    {
        static bool s_isTold = false;
        if (!std::exchange(s_isTold, true))
            spdlog::error("Squad: {} is too old, it has no marks for a player's men", kPlugin);
        return;
    }
    if (!pCell)
        return;
    pMark->MoveTo(pCell, acTo);
    apActor->SetFactionRank(pMarchers, static_cast<int8_t>(aMarching.Slot));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
    m_ranked.insert(apActor->formID);
    aMarching.To = acTo;
    aMarching.SentAt = aNow;
}

// Whoever has nobody to fight goes for the closest one around the place
void BattleService::Engage(Actor* apActor, Marching& aMarching, const std::vector<Actor*>& acFoes, std::map<uint32_t, size_t>& aAgainst, const NiPoint3& acAround, float aReach, Clock::time_point aNow) noexcept
{
    if (const Actor* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr; pTarget && !pTarget->IsDead())
    {
        ++aAgainst[pTarget->formID];
        // A wall in between, or somebody up on a roof
        if (Flat(aMarching.Fought, apActor->position) > kAStep || apActor->actorState.GetAttackState() != 0 || Flat(pTarget->position, apActor->position) < 250.f)
            aMarching.Fought = apActor->position, aMarching.FoughtAt = aNow;
        else if (aNow - aMarching.FoughtAt > 15s)
        {
            aMarching.Shuns = pTarget->formID;
            aMarching.ShunsUntil = aNow + 30s;
            aMarching.NextFoe = aNow + 4s;
            apActor->StopCombat();
        }
        return;
    }
    aMarching.Fought = apActor->position, aMarching.FoughtAt = aNow;
    if (aNow < aMarching.NextFoe)
        return;
    Actor* pBest = nullptr;
    float best = 1e9f;
    for (Actor* pFoe : acFoes)
    {
        const float cFar = Flat(pFoe->position, apActor->position);
        if (cFar < best && Flat(pFoe->position, acAround) < aReach && aAgainst[pFoe->formID] < kMostFoes && (pFoe->formID != aMarching.Shuns || aNow > aMarching.ShunsUntil))
            best = cFar, pBest = pFoe;
    }
    if (!pBest)
        return;
    ++aAgainst[pBest->formID];
    aMarching.NextFoe = aNow + 3s;
    apActor->StartCombat(pBest);
}

// Those who are against this player's men, or against the player while there are none
std::vector<Actor*> BattleService::FoesOf(const Actor* apOne, const NiPoint3& acAround, float aReach) noexcept
{
    std::vector<Actor*> foes;
    ForEachNear([&](Actor* apOther) {
        if (apOther == apOne || apOther->IsDead() || Flat(apOther->position, acAround) > aReach || m_party.count(apOther->formID) || m_captives.count(apOther->formID))
            return;
        if (RoleOf(apOther) == Role::kPerson || !Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apOther, const_cast<Actor*>(apOne)))
            return;
        foes.push_back(apOther);
    });
    return foes;
}

void BattleService::UpdateParty(Clock::time_point aNow) noexcept
{
    m_party.clear();
    std::set<uint32_t> own, led;
    if (!m_platoons.empty() || !m_ranked.empty())
    {
        for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
            own.insert(m_world.get<FormIdComponent>(entity).Id);
    }
    const bool cIsOn = m_transport.IsOnline() && PlayerCharacter::Get() && PlayerCharacter::Get()->parentCell && !SharedCharacter::IsLoadingScreenUp();
    if (cIsOn && !m_platoons.empty())
    {
        std::map<uint32_t, uint32_t> forms; // by their number on the server
        for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
            forms[m_world.get<LocalComponent>(entity).Id] = m_world.get<FormIdComponent>(entity).Id;
        for (const auto entity : m_world.view<FormIdComponent, RemoteComponent>())
            forms[m_world.get<RemoteComponent>(entity).Id] = m_world.get<FormIdComponent>(entity).Id;
        const std::string cSelf = SaidName(PlayerCharacter::Get());
        for (auto& [who, platoon] : m_platoons)
        {
            for (Man& man : platoon.Men)
            {
                const auto cForm = forms.find(man.Id);
                man.FormId = cForm == forms.end() ? 0 : cForm->second;
                if (man.FormId)
                    m_party[man.FormId] = who;
            }
        }
        for (auto& [who, platoon] : m_platoons)
            UpdatePlatoon(who, platoon, who == cSelf, forms, own, led, aNow);
    }
    for (auto it = m_marching.begin(); it != m_marching.end();)
        it = led.count(it->first) ? std::next(it) : m_marching.erase(it);
    // In a battle, on a march and behind a player nobody keeps watch any more
    std::erase_if(m_watchMarks, [&](const auto& acMark) {
        const auto cFighter = m_fighters.find(acMark.first);
        const bool cInLine = m_isOn && cFighter != m_fighters.end() && (cFighter->second.LineSpot >= 0 || cFighter->second.pGap); /* push61 */ // behind the gate (HoldGate)
        // Stuck on the way and walking round it (WalkRoad): the mark is what leads them, and it was taken away again at once (failed test of 1/1)
        if (cFighter != m_fighters.end() && aNow < cFighter->second.AroundUntil && own.count(acMark.first) && !led.count(acMark.first))
            return false;
        if (own.count(acMark.first) && !led.count(acMark.first) && (m_retreating.count(acMark.first) || m_garrisoned.count(acMark.first)))
            return false; // the bell: the way in, and their place in the rows
        if (own.count(acMark.first) && (m_workers.count(acMark.first) || m_climbers.count(acMark.first)))
            return false; // on his way to an outpost or a broken gate
        if (!m_isOn && cFighter != m_fighters.end() && own.count(acMark.first) && !led.count(acMark.first) && m_inRows.count(acMark.first))
            return false; // his place in the formation of an army that waits
        if (const auto cWalks = m_onPatrol.find(acMark.first); !m_isOn && cWalks != m_onPatrol.end() && cWalks->second >= NotifyBattle::Army::kMore && cFighter != m_fighters.end() && m_columns[cWalks->second].pRoad &&
                                                                 !m_columns[cWalks->second].Halts && cFighter->second.Goal != static_cast<size_t>(-1) && own.count(acMark.first) && !led.count(acMark.first))
            return false; // on the road, without the marks the first columns have there
        return !own.count(acMark.first) || led.count(acMark.first) || cFighter == m_fighters.end() || (!cInLine && (m_isOn || cFighter->second.Watch < 0));
    });
    if (cIsOn)
        UpdateRanks(own);
    if (aNow >= m_nextInfo)
        TellWheel(aNow);
}

void BattleService::UpdatePlatoon(const std::string& acWho, Platoon& aPlatoon, bool aIsMine, const std::map<uint32_t, uint32_t>& acForms, const std::set<uint32_t>& acOwn, std::set<uint32_t>& aLed, Clock::time_point aNow) noexcept
{
    const auto cBody = acForms.find(aPlatoon.Leader);
    Actor* pLeader = aIsMine ? PlayerCharacter::Get() : cBody != acForms.end() ? Cast<Actor>(TESForm::GetById(cBody->second)) : Speaker(acWho);

    // Who is here
    std::map<uint8_t, std::vector<std::pair<Man*, Actor*>>> groups;
    std::vector<uint32_t> lost;
    Actor* pJudge = nullptr; // whoever is against him is against them all
    for (Man& man : aPlatoon.Men)
    {
        auto* pActor = man.FormId ? Cast<Actor>(TESForm::GetById(man.FormId)) : nullptr;
        // A kill goes to one of those who fought the fallen
        if (auto* pFoe = man.Target ? Cast<Actor>(TESForm::GetById(man.Target)) : nullptr; pFoe && pFoe->IsDead() && m_counted.insert(man.Target).second)
            ++man.Kills;
        man.Target = 0;
        man.Health = -1.f;
        if (!pActor)
        {
            if (aIsMine && aNow - man.SeenAt > 30min)
                lost.push_back(man.Id);
            continue;
        }
        man.SeenAt = aNow;
        if (man.Name.empty())
            man.Name = SaidName(pActor);
        if (pActor->IsDead())
        {
            man.Health = 0.f;
            if (std::exchange(man.IsDown, true))
                continue;
            if (aIsMine)
                Answer("One of your men has fallen.");
            if (pActor->GetWorldSpace()) // the map remembers where
            {
                const auto cIs = m_roles.find(man.FormId);
                m_world.ctx().at<TerritoryService>().MarkFallen(cIs != m_roles.end() ? cIs->second.Side : uint8_t{0xFF}, pActor->position);
            }
            continue;
        }
        const float cMost = pActor->GetActorPermanentValue(ActorValueInfo::kHealth);
        man.Health = cMost > 0.f ? std::clamp(pActor->GetActorValue(ActorValueInfo::kHealth) / cMost, 0.f, 1.f) : 1.f;
        if (const Actor* pFoe = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr; pFoe && !pFoe->IsDead())
            man.Target = pFoe->formID;
        const bool cHasJob = aPlatoon.Jobs.count(man.Group) != 0;
        groups[cHasJob ? man.Group : uint8_t{0}].emplace_back(&man, pActor);
        if (acOwn.count(man.FormId)) // on a horse too: the march packages carry them
        {
            aLed.insert(man.FormId);
            if (m_orders.count(man.FormId))
                Release(man.FormId); // what somebody else said before
            pJudge = pActor;
        }
    }
    if (!lost.empty())
        Send(RequestSquad::kIsLost, std::move(lost));

    // Whom they could go for
    if (pJudge && aNow >= aPlatoon.NextLook)
    {
        aPlatoon.NextLook = aNow + 1s;
        aPlatoon.Foes.clear();
        for (const Actor* pFoe : FoesOf(pJudge, pJudge->position, 8000.f))
            aPlatoon.Foes.push_back(pFoe->formID);
    }
    std::vector<Actor*> foes;
    for (const uint32_t cId : aPlatoon.Foes)
    {
        if (auto* pFoe = Cast<Actor>(TESForm::GetById(cId)); pFoe && !pFoe->IsDead())
            foes.push_back(pFoe);
    }
    std::map<uint32_t, size_t> against;

    for (auto& [id, men] : groups)
    {
        const auto cJob = aPlatoon.Jobs.find(id);
        Job* pJob = cJob == aPlatoon.Jobs.end() ? nullptr : &cJob->second;
        const SquadStep cFollow{};
        const SquadStep& step = pJob ? pJob->Steps.front() : cFollow;
        const Reach cReach = ReachOf(step.What);
        const size_t cCount = men.size();
        NiPoint3 middle = PointOf(step);
        Actor* pTarget = nullptr;
        if (step.What == SquadStep::kAttack)
        {
            const auto cForm = step.Target == SquadStep::kNobody ? acForms.end() : acForms.find(step.Target);
            pTarget = cForm == acForms.end() ? nullptr : Cast<Actor>(TESForm::GetById(cForm->second));
            if (pTarget && pTarget->IsDead())
                pTarget = nullptr;
            if (pTarget)
                pJob->Last = pTarget->position, pJob->HasLast = true;
            if (pJob->HasLast)
                middle = pJob->Last;
        }
        if (step.What == SquadStep::kPatrol)
            middle = NextRound(*pJob, step, men.front().second->position, aNow);
        size_t there = 0;
        for (size_t i = 0; i < cCount; ++i)
        {
            const auto& [pMan, pActor] = men[i];
            const bool cIsBack = step.What == SquadStep::kFollow || step.What == SquadStep::kFallBack;
            if (cIsBack && (!pLeader || pLeader->GetWorldSpace() != pActor->GetWorldSpace()))
                continue; // the player is inside a house or far away: they wait here
            NiPoint3 to = middle;
            switch (step.What)
            {
            case SquadStep::kFollow:
            case SquadStep::kFallBack: to = InRow(pLeader, i, cCount); break;
            case SquadStep::kDefend: to = InRing(middle, i, cCount, 220.f); break;
            case SquadStep::kTake: to = InRing(middle, i, cCount, 110.f); break; // close enough to count for the flag
            case SquadStep::kAttack: to = InRing(middle, i, cCount, 150.f); break;
            case SquadStep::kPatrol: to = Beside(middle, 0.f, i % 2 ? 70.f : -70.f, -130.f * static_cast<float>(i / 2)); break;
            case SquadStep::kLineUp:
                to = Beside(middle, static_cast<float>(step.Angle) / 1000.f, (static_cast<float>(i % 10) - static_cast<float>(std::min<size_t>(cCount, 10) - 1) / 2.f) * 130.f, 280.f + 150.f * static_cast<float>(i / 10));
                break;
            }
            Marching* pMarching = aLed.count(pActor->formID) ? MarchingOf(pActor) : nullptr;
            if (pMarching && pJob && pMarching->Serial != pJob->Serial)
            {
                pMarching->Serial = pJob->Serial;
                pMarching->Stand = pActor->position;
                pMarching->SentAt = {};
                pMarching->NextFoe = {};
                pMarching->Back.clear();
                pMarching->Blocked = pMarching->Still = 0;
                if (step.What != SquadStep::kAttack && step.What != SquadStep::kHold)
                    pActor->StopCombat(); // first they go there
            }
            else if (pMarching && !pJob && pMarching->Serial)
                pMarching->Serial = 0, pMarching->SentAt = {}, pMarching->NextFoe = {};
            if (step.What == SquadStep::kHold)
                to = pMarching ? pMarching->Stand : pActor->position;
            there += Flat(pActor->position, to) < 350.f;
            if (!pMarching)
                continue;
            if (ServesOutpost(pActor, pMan->Id, aNow)) // keeps watch up there, builds or repairs
                continue;
            if (NpcTalkService::IsSteered(pActor->formID)) // doing what their player asked them for in talk: the march waits
            {
                pMarching->SentAt = {};
                continue;
            }

            // Weapons away, or out again
            const bool cIsCalm = pMan->IsCalm || step.What == SquadStep::kFallBack;
            if (cIsCalm)
            {
                const auto [it, isNew] = m_calm.try_emplace(pActor->formID, Calm{{}, pActor->GetActorValue(ActorValueInfo::kAggression)});
                it->second.Until = aNow + 5s;
                if (isNew)
                {
                    Soothe(pActor, 0.f);
                    pActor->StopCombat();
                }
                if (pMan->IsCalm && !pMarching->IsAway)
                    Call<Actor>("Actor", "SheatheWeapon", pActor);
            }
            else if (m_calm.count(pActor->formID))
            {
                EndCalm(pActor->formID);
                if (pMarching->IsAway)
                    Call<Actor>("Actor", "DrawWeapon", pActor);
            }
            pMarching->IsAway = pMan->IsCalm;

            if (!cIsCalm && pTarget && pActor->GetCombatTarget() != pTarget && aNow >= pMarching->NextFoe && Flat(pTarget->position, pActor->position) < 6000.f)
            {
                pMarching->NextFoe = aNow + 4s;
                pActor->StartCombat(pTarget);
            }
            else if (!cIsCalm && !pTarget && cReach.Hunts > 0.f)
            {
                // Behind their player only while that one fights
                const bool cHunts = step.What != SquadStep::kFollow || pLeader->IsInCombat();
                const NiPoint3 cAround = step.What == SquadStep::kFollow ? pLeader->position : step.What == SquadStep::kHold ? to : middle;
                if (cHunts)
                    Engage(pActor, *pMarching, foes, against, cAround, cReach.Hunts, aNow);
            }
            // Stuck on something: he walks to the nearest road and comes back from there. Nobody is set down anywhere (1/1/2027: "your
            // party cannot have soldiers who teleport to you"). Blocked again, he tries the walkable surface of the whole land, then a step
            // to one side and round it
            static std::map<uint32_t, std::pair<NiPoint3, Clock::time_point>> s_stood;
            static std::map<uint32_t, Clock::time_point> s_seen;
            auto& stood = s_stood[pActor->formID];
            const NiPoint3 cHere = pActor->position;
            if (auto& seen = s_seen[pActor->formID]; aNow - std::exchange(seen, aNow) > 2s)
                stood = {cHere, aNow}; // they waited: that's not being stuck
            const float cToGo = Flat(cHere, to);
            if (cToGo < 500.f || pActor->IsInCombat())
                pMarching->Back.clear(), pMarching->Blocked = pMarching->Still = 0;
            if ((cToGo < 700.f && pMarching->Back.empty()) || pActor->IsInCombat() || Flat(stood.first, cHere) > 60.f)
                stood = {cHere, aNow};
            else if (aNow - stood.second > 8s)
            {
                stood.second = aNow;
                pMarching->Back.clear();
                // Not one step since the last try: it isn't the way, something holds him (a test of 1/1: six men, each try the same spot).
                // A walk the talk left on him is taken off, then his march is given anew, and then he is put back on the walkable ground
                // right where he stands. That moves him a few steps at most, never towards anybody
                pMarching->Still = Flat(pMarching->TriedAt, cHere) < 60.f ? pMarching->Still + 1 : 0;
                pMarching->TriedAt = cHere;
                Call<Actor>("Actor", "ClearKeepOffsetFromActor", pActor);
                const bool cIsRiding = IsYes("IsOnMount", pActor), cIsLoaded = pActor->GetNiNode() != nullptr;
                if (pMarching->Still == 1)
                {
                    if (const auto* pMarchers = Find<TESFaction>(kMarchers))
                    {
                        pActor->SetFactionRank(pMarchers, -1);
                        Call<Actor>("Actor", "EvaluatePackage", pActor);
                    }
                }
                else if (pMarching->Still >= 2 && cIsLoaded && !cIsRiding)
                    Call<TESObjectREFR>("ObjectReference", "MoveToNearestNavmeshLocation", pActor);
                if (pMarching->Still)
                    spdlog::info("Squad: {:X} has not moved in {} tries: loaded {}, riding {}, in a fight {}, down {}, weapon out {}", pActor->formID, pMarching->Still, cIsLoaded, cIsRiding, pActor->IsInCombat(),
                                 pActor->actorState.IsKnockedDown() || pActor->actorState.IsBleedingOut(), pActor->actorState.IsWeaponDrawn());
                const uint32_t cTry = pMarching->Blocked++ % 4;
                std::vector<BattleRoad::Place> way;
                if (const TESWorldSpace* pWorld = pActor->GetWorldSpace(); pWorld && pWorld->formID == 0x3C && cTry < 2)
                {
                    const BattleRoad::Place cFrom{cHere.x, cHere.y, cHere.z}, cEnd{to.x, to.y, to.z};
                    if (cTry == 0)
                        way = BattleRoad::Way(cFrom, cEnd);
                    if (way.size() < 3)
                        way = LongWay(cFrom, cEnd);
                }
                for (size_t n = 1; way.size() > 2 && n < way.size(); ++n)
                    pMarching->Back.emplace_back(glm::vec3(way[n].X, way[n].Y, way[n].Z));
                if (pMarching->Back.empty()) // no road to go by: round it, to one side and then the other
                {
                    const float cX = (to.x - cHere.x) / std::max(cToGo, 1.f), cY = (to.y - cHere.y) / std::max(cToGo, 1.f), cSide = cTry % 2 ? -1.f : 1.f;
                    NiPoint3 aside = cHere;
                    aside.x += cSide * cY * 350.f - cX * 100.f;
                    aside.y += -cSide * cX * 350.f - cY * 100.f;
                    pMarching->Back.push_back(aside);
                    pMarching->Back.push_back(to);
                }
                pMarching->BackAt = 0;
                pMarching->BackSince = aNow;
                pMarching->SentAt = {};
                // Somebody this game hasn't loaded can't walk: nobody sees him, he gets on by as far as a slow walk in that time
                if (!cIsLoaded)
                {
                    const NiPoint3 cNext = pMarching->Back.front();
                    const float cFar = Flat(cHere, cNext), cStep = std::min(cFar, 600.f);
                    NiPoint3 on = cHere;
                    if (cFar > 1.f)
                        on.x += (cNext.x - cHere.x) / cFar * cStep, on.y += (cNext.y - cHere.y) / cFar * cStep;
                    on.z = cHere.z + (cFar > 1.f ? (cNext.z - cHere.z) * cStep / cFar : 0.f) + 60.f;
                    if (TESObjectCELL* pCell = CellAt(pActor->GetWorldSpace(), on))
                        pActor->MoveTo(pCell, on);
                }
                spdlog::info("Squad: {:X} is stuck {:.0f} from his place, walks {} points{}", pActor->formID, cToGo, pMarching->Back.size(), way.size() > 2 ? " by the road" : " round it");
            }
            NiPoint3 aim = to;
            if (!pMarching->Back.empty())
            {
                while (pMarching->BackAt < pMarching->Back.size() && Flat(cHere, pMarching->Back[pMarching->BackAt]) < 300.f)
                    ++pMarching->BackAt;
                // Over once walked, when where he belongs is somewhere else by now, or after a good while
                if (pMarching->BackAt >= pMarching->Back.size() || Flat(pMarching->Back.back(), to) > 6000.f || aNow - pMarching->BackSince > 5min)
                    pMarching->Back.clear();
                else
                {
                    aim = pMarching->BackAt + 1 == pMarching->Back.size() ? to : pMarching->Back[pMarching->BackAt];
                    if (const float cFar = Flat(cHere, aim); cFar > 4000.f) // only what's loaded around them can be walked to
                    {
                        aim.x = cHere.x + (aim.x - cHere.x) * 4000.f / cFar;
                        aim.y = cHere.y + (aim.y - cHere.y) * 4000.f / cFar;
                        aim.z = cHere.z + (aim.z - cHere.z) * 4000.f / cFar;
                    }
                }
            }
            MarchTo(pActor, *pMarching, aim, cReach.Leash, cCount > 12, aNow);
        }
        if (there && pJob && pJob->ThereAt == Clock::time_point{})
            pJob->ThereAt = aNow;
        if (!aIsMine || !pJob || aNow - pJob->ToldAt < 5s)
            continue;

        // Their player's game says when they're done
        const bool cHasNext = pJob->Steps.size() > 1, cAreThere = pJob->ThereAt != Clock::time_point{};
        const auto cSince = aNow - pJob->Since;
        bool isDone = cHasNext && cSince > 5min;
        switch (step.What)
        {
        case SquadStep::kAttack:
        {
            const bool cHasFoe = pTarget || std::any_of(foes.begin(), foes.end(), [&](const Actor* apFoe) { return Flat(apFoe->position, middle) < cReach.Hunts; });
            if (cHasFoe || pJob->QuietSince == Clock::time_point{})
                pJob->QuietSince = aNow;
            isDone = aNow - pJob->QuietSince > 6s || cSince > 10min;
            break;
        }
        case SquadStep::kFallBack: isDone = cSince > 20s || (cSince > 2s && there == cCount); break;
        case SquadStep::kTake:
            if (step.Flag >= 0 && cHasNext)
                isDone = isDone || IsOurs(step.Place, step.Flag, men.front().second->formID);
            else
                isDone = isDone || (cHasNext && cAreThere && aNow - pJob->ThereAt > 15s);
            break;
        case SquadStep::kPatrol: isDone = isDone || (cHasNext && pJob->Rounds > 0); break;
        case SquadStep::kHold: isDone = isDone || (cHasNext && cSince > 20s); break;
        default: isDone = isDone || (cHasNext && cAreThere && aNow - pJob->ThereAt > 4s); break;
        }
        if (!isDone)
            continue;
        pJob->ToldAt = aNow;
        RequestSquad request;
        request.What = RequestSquad::kIsDone;
        request.Group = id;
        request.Serial = pJob->Serial;
        m_transport.Send(request);
    }
}

// Whether a flag belongs to this soldier's side or a friend of it
bool BattleService::IsOurs(int32_t aPlace, int32_t aFlag, uint32_t aSoldier) const noexcept
{
    const auto cMine = m_roles.find(aSoldier);
    return std::any_of(m_flags.begin(), m_flags.end(), [&](const NotifyBattle::Flag& acFlag) {
        return acFlag.Place == aPlace && acFlag.Index == aFlag && cMine != m_roles.end() && (acFlag.Side == cMine->second.Side || (acFlag.Side < BattleSide::All().size() && cMine->second.Side < BattleSide::All().size() && RelationOf(cMine->second.Side, acFlag.Side) == kAlly));
    });
}

// Round after round: past the flags and through the streets of a place, or in a square around where they were told
NiPoint3 BattleService::NextRound(Job& aJob, const SquadStep& acStep, const NiPoint3& acAt, Clock::time_point aNow) noexcept
{
    if (aJob.Way.empty())
    {
        if (acStep.Place >= 0)
        {
            const auto cPlace = static_cast<size_t>(acStep.Place);
            const auto cGrounds = BattleGround::All();
            const BattleMuster* pPost = BattleMuster::At(cPlace);
            if (cPlace < cGrounds.size())
            {
                for (const auto& goal : cGrounds[cPlace].Goals)
                    aJob.Way.push_back(ToPoint(goal));
            }
            else if (pPost)
            {
                for (const auto& pole : BattleMuster::FlagsAt(cPlace, pPost->Poles.size()))
                    aJob.Way.push_back(ToPoint(pole));
                for (size_t i = 0; i < pPost->Ring.size(); i += std::max<size_t>(1, pPost->Ring.size() / 4))
                    aJob.Way.push_back(ToPoint(pPost->Ring[i]));
            }
        }
        if (aJob.Way.size() < 2)
        {
            aJob.Way.clear();
            for (const auto& [x, y] : {std::pair{900.f, 0.f}, std::pair{0.f, 900.f}, std::pair{-900.f, 0.f}, std::pair{0.f, -900.f}})
                aJob.Way.push_back(Beside(PointOf(acStep), 0.f, x, y));
        }
        aJob.Leg = 0; // the closest first
        for (size_t i = 1; i < aJob.Way.size(); ++i)
        {
            if (Flat(aJob.Way[i], acAt) < Flat(aJob.Way[aJob.Leg], acAt))
                aJob.Leg = i;
        }
        aJob.LegSince = aNow;
        aJob.Legs = 0;
    }
    if (Flat(aJob.Way[aJob.Leg], acAt) < 400.f || aNow - aJob.LegSince > 90s)
    {
        aJob.Leg = (aJob.Leg + 1) % aJob.Way.size();
        aJob.LegSince = aNow;
        aJob.Rounds = ++aJob.Legs / static_cast<uint32_t>(aJob.Way.size());
    }
    return aJob.Way[aJob.Leg];
}

// ---- What their player says --------------------------------------------------------------------------------------------------

void BattleService::Send(uint8_t aWhat, std::vector<uint32_t> aMen, const SquadStep& acStep) noexcept
{
    if (aMen.empty() || !m_transport.IsOnline())
        return;
    RequestSquad request;
    request.What = aWhat;
    request.Men.assign(aMen.begin(), aMen.end());
    request.Step = acStep;
    request.Step.Angle = static_cast<int32_t>(PlayerCharacter::Get()->rotation.z * 1000.f);
    m_transport.Send(request);
}

// Soldiers around the player who would come along, the closest first. Or the one in front of them
std::vector<uint32_t> BattleService::Recruits(const Actor* apSpeaker, bool aIsOne) noexcept
{
    const float cSin = std::sin(apSpeaker->rotation.z), cCos = std::cos(apSpeaker->rotation.z);
    std::vector<std::pair<float, uint32_t>> found;
    std::map<uint32_t, uint32_t> numbers;
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
        numbers[m_world.get<FormIdComponent>(entity).Id] = m_world.get<LocalComponent>(entity).Id;
    for (const auto entity : m_world.view<FormIdComponent, RemoteComponent>())
        numbers[m_world.get<FormIdComponent>(entity).Id] = m_world.get<RemoteComponent>(entity).Id;
    const uint8_t cSworn = m_world.ctx().at<TerritoryService>().GetSworn();
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        const auto cNumber = numbers.find(apActor->formID);
        // Commanders stay with their own men, and so does everybody of another side than the player's
        if (const auto cKnown = m_roles.find(apActor->formID); cKnown != m_roles.end() && (cKnown->second.Rank == 2 || (cSworn < BattleSide::All().size() && cKnown->second.Side < BattleSide::All().size() && cKnown->second.Side != cSworn && !m_world.ctx().at<TerritoryService>().TrustsMe(cKnown->second.Side))))
            return;
        if ((cRole != Role::kRaider && cRole != Role::kDefender) || apActor->IsDead() || m_party.count(apActor->formID) || m_captives.count(apActor->formID) || cNumber == numbers.end())
            return;
        const float cX = apActor->position.x - apSpeaker->position.x, cY = apActor->position.y - apSpeaker->position.y, cFar = std::hypot(cX, cY);
        const float cAhead = cFar > 1.f ? (cX * cSin + cY * cCos) / cFar : 1.f;
        if (cFar > 1500.f || (aIsOne && (cAhead < 0.7f || cFar > 700.f)) || Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apActor, const_cast<Actor*>(apSpeaker)))
            return;
        found.emplace_back(cFar * (aIsOne ? 2.f - cAhead : 1.f), cNumber->second); // straight ahead counts as nearer
    });
    std::sort(found.begin(), found.end());
    std::vector<uint32_t> men;
    for (const auto& [_, number] : found)
        men.push_back(number);
    if (aIsOne && men.size() > 1)
        men.resize(1);
    return men;
}

// Whom the player means: the one in front of them, or the nearest commander of an enemy
Actor* BattleService::Marked(const Actor* apSpeaker, bool aIsCommander, bool aIsFoe) noexcept
{
    const float cSin = std::sin(apSpeaker->rotation.z), cCos = std::cos(apSpeaker->rotation.z);
    Actor* pBest = nullptr;
    float best = 1e9f;
    ForEachNear([&](Actor* apOther) {
        const float cX = apOther->position.x - apSpeaker->position.x, cY = apOther->position.y - apSpeaker->position.y, cFar = std::hypot(cX, cY);
        const auto* pExtension = apOther->GetExtension();
        if (apOther == apSpeaker || apOther->IsDead() || cFar > 3500.f || cFar < 1.f || m_party.count(apOther->formID) || (!aIsFoe && pExtension && pExtension->IsPlayer()))
            return;
        float counts = cFar;
        if (aIsCommander)
        {
            const auto it = m_roles.find(apOther->formID);
            if (it == m_roles.end() || !it->second.Rank)
                return;
            counts -= static_cast<float>(it->second.Rank) * 4000.f;
        }
        else
        {
            const float cAhead = (cX * cSin + cY * cCos) / cFar;
            if (cAhead < 0.85f)
                return;
            counts *= 2.f - cAhead;
        }
        if (counts < best && ((!aIsFoe && !aIsCommander) || Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apOther, const_cast<Actor*>(apSpeaker))))
            best = counts, pBest = apOther;
    });
    return pBest;
}

SquadStep BattleService::StepAgainst(const Actor* apTarget, std::string aName) const noexcept
{
    SquadStep step = StepAt(SquadStep::kAttack, apTarget->position, aName.empty() ? SaidName(apTarget) : aName);
    const auto cView = m_world.view<FormIdComponent>();
    const auto it = std::find_if(cView.begin(), cView.end(), [&](const auto aEntity) { return cView.template get<FormIdComponent>(aEntity).Id == apTarget->formID; });
    if (it != cView.end())
        step.Target = Utils::GetServerId(*it).value_or(SquadStep::kNobody);
    return step;
}

// Something said that is for a player's own men. Their game passes it on, the others only know that it's not for the soldiers around.
// False when it's nothing of that
bool BattleService::TellPlatoon(const std::string& acWho, Actor* apSpeaker, const std::vector<std::string>& acWords, const std::string& acWhat, Do aDo, const std::optional<Stop>& acStop, bool aIsTake, uint32_t aCount, bool aIsRest, bool aIsSame, bool aFollows) noexcept
{
    const bool cIsMine = SaidName(PlayerCharacter::Get()) == acWho;
    // "you lot, come with me" by somebody who leads nobody yet means: join me
    if (aDo == Do::kJoin || (aDo == Do::kFollow && cIsMine && m_isManyMeant && !m_platoons.count(acWho)))
    {
        if (!cIsMine)
            return true;
        const bool cIsOne = !aCount && !m_isManyMeant;
        auto men = Recruits(apSpeaker, cIsOne);
        spdlog::info("Squad: asked to join, {}, {} there", cIsOne ? "one" : "many", men.size());
        const Platoon* pMine = MyPlatoon();
        const size_t cHave = pMine ? pMine->Men.size() : 0;
        men.resize(std::min({men.size(), aCount ? static_cast<size_t>(aCount) : men.size(), NotifySquad::kMostMen - std::min(cHave, NotifySquad::kMostMen)}));
        Answer(men.empty() ? cHave >= NotifySquad::kMostMen ? "You already lead as many as anybody can." : "Nobody there to join you. Look at a soldier near you and say: join me" : std::to_string(men.size()) + " joined, you lead " + std::to_string(cHave + men.size()) + " now" + (cIsOne ? ". For everybody near, say: all of you, join me" : ""));
        Send(RequestSquad::kRecruit, std::move(men));
        return true;
    }
    const auto cPlatoon = m_platoons.find(acWho);
    if (cPlatoon == m_platoons.end())
    {
        if (aDo == Do::kLeave && cIsMine)
            Answer("Nobody is with you.");
        if (aDo == Do::kWheel && cIsMine)
            Answer("You lead nobody. Say: recruit");
        return aDo == Do::kLeave || aDo == Do::kDefend || aDo == Do::kPatrol || aDo == Do::kWheel; // these only mean something to one's own men
    }
    if (aDo == Do::kSneak || aDo == Do::kStand || aDo == Do::kJump)
        return false; // each game does that by itself
    if (!cIsMine)
        return true;

    // Who: "group 2", "the rest", "you 8", or all of them
    std::vector<std::pair<float, const Man*>> all;
    for (const Man& man : cPlatoon->second.Men)
    {
        const auto* pActor = man.FormId ? Cast<Actor>(TESForm::GetById(man.FormId)) : nullptr;
        all.emplace_back(pActor ? Flat(pActor->position, apSpeaker->position) : 1e9f, &man);
    }
    std::sort(all.begin(), all.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });
    uint32_t group = 0;
    for (size_t i = 0; i + 1 < acWords.size(); ++i)
    {
        if (acWords[i] == "group")
            group = CountOf(acWords[i + 1]);
    }
    const auto cWasPicked = [&](const Man& acMan) { return std::find(m_told.begin(), m_told.end(), acMan.Id) != m_told.end(); };
    std::vector<uint32_t> men;
    const bool cIsSame = aIsSame && !m_told.empty() && (!aCount || aCount == m_told.size());
    for (const bool cAreFree : {true, false}) // with a number those who have nothing to do go first
    {
        for (const auto& [_, pMan] : all)
        {
            if ((pMan->Group == 0) != cAreFree)
                continue;
            const bool cIsMeant = group ? pMan->Group == group : aIsRest ? !cWasPicked(*pMan) : cIsSame ? cWasPicked(*pMan) : !aCount || men.size() < aCount;
            if (cIsMeant)
                men.push_back(pMan->Id);
        }
    }
    if (men.empty())
    {
        Answer("None of your men are left for that.");
        return true;
    }
    m_told = men;
    SquadStep step = StepAt(SquadStep::kFollow, apSpeaker->position);
    std::string answer;
    switch (aDo)
    {
    case Do::kLeave: Answer(std::to_string(men.size()) + " left"); Send(RequestSquad::kDismiss, std::move(men)); return true;
    case Do::kCalm: Send(RequestSquad::kCalm, std::move(men)); return true;
    case Do::kDraw: Send(RequestSquad::kDraw, std::move(men)); return true;
    case Do::kGo:
    {
        NiPoint3 at{};
        at.x = acStop->X, at.y = acStop->Y, at.z = acStop->Z;
        const bool cIsPatrol = acWhat.rfind("patrol", 0) == 0;
        step = StepAt(cIsPatrol ? SquadStep::kPatrol : aIsTake ? SquadStep::kTake : SquadStep::kDefend, at, acStop->Name);
        step.Place = acStop->Place;
        step.Flag = aIsTake ? acStop->Flag : -1;
        answer = aFollows ? "Then " + acStop->Name + "." : std::to_string(men.size()) + " to " + acStop->Name + ".";
        break;
    }
    case Do::kWheel: // "take point" and nothing else: what the wheel would do
    {
        const auto cCommand = acWhat == "wheel take" ? SquadWheel::kTake : acWhat == "wheel hall" ? SquadWheel::kHall : acWhat == "wheel patrol" ? SquadWheel::kPatrol : SquadWheel::kAttack;
        SquadWheel::Info info;
        LookForChoices(info, &cPlatoon->second);
        const auto& options = info.Options[cCommand];
        if (options.empty())
        {
            Answer(info.Why[cCommand] + ".");
            return true;
        }
        // Not where others of them already go
        const auto cFree = std::find_if(options.begin(), options.end(), [&](const SquadWheel::Option& acOption) {
            return std::none_of(cPlatoon->second.Jobs.begin(), cPlatoon->second.Jobs.end(), [&](const auto& acJob) {
                const SquadStep& other = acJob.second.Steps.front();
                return cCommand == SquadWheel::kTake && other.What == SquadStep::kTake && other.Place == acOption.Step.Place && other.Flag == acOption.Step.Flag;
            });
        });
        const SquadWheel::Option& option = cFree == options.end() ? options.front() : *cFree;
        step = option.Step;
        answer = (aFollows ? std::string("Then") : std::to_string(men.size())) + (cCommand == SquadWheel::kAttack ? " against " : cCommand == SquadWheel::kPatrol ? " on patrol, " : " to ") + option.Name + ".";
        break;
    }
    case Do::kHold: step.What = SquadStep::kHold; break;
    case Do::kDefend: step = StepAt(SquadStep::kDefend, apSpeaker->position, "here"); break;
    case Do::kPatrol: step = StepAt(SquadStep::kPatrol, apSpeaker->position, "around here"); break;
    case Do::kRetreat: step.What = SquadStep::kFallBack; break;
    case Do::kLine:
    case Do::kForward: step.What = SquadStep::kLineUp; break;
    case Do::kCharge: step = StepAt(SquadStep::kAttack, Beside(apSpeaker->position, apSpeaker->rotation.z, 0.f, 800.f)); break;
    case Do::kAttack:
    {
        const bool cIsCommander = acWhat.find("commander") != std::string::npos || acWhat.find("captain") != std::string::npos;
        const Actor* pTarget = Marked(apSpeaker, cIsCommander, false);
        if (!pTarget)
        {
            Answer(cIsCommander ? "No commander of theirs in sight." : "Look at the one you mean.");
            return true;
        }
        step = StepAgainst(pTarget, {});
        break;
    }
    default: break;
    }
    if (!answer.empty())
        Answer(answer);
    Send(aFollows ? RequestSquad::kThen : RequestSquad::kOrder, std::move(men), step);
    return true;
}

// ---- The wheel -----------------------------------------------------------------------------------------------------------------

// What there is to show and to choose from
constexpr int32_t kWheelOutpost = -7, kWheelMend = -8; // no point of a place but something to do where the player stands
// Whom they can go for and where they can go from here, the likeliest first. For the wheel, and for its words when somebody says them
void BattleService::LookForChoices(SquadWheel::Info& info, const Platoon* pMine) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    info.Near = static_cast<uint32_t>(Recruits(pPlayer, false).size());
    info.Most = static_cast<uint32_t>(NotifySquad::kMostMen);
    auto& options = info.Options;

    // Whom to go for
    if (const Actor* pTarget = Marked(pPlayer, false, true))
        options[SquadWheel::kAttack].push_back({SaidName(pTarget).empty() ? "the one in front of you" : SaidName(pTarget), StepAgainst(pTarget, {})});
    if (const Actor* pCommander = Marked(pPlayer, true, true))
        options[SquadWheel::kAttack].push_back({"their commander", StepAgainst(pCommander, "their commander")});
    if (const auto cFoes = FoesOf(pPlayer, pPlayer->position, 5000.f); !cFoes.empty())
    {
        const Actor* pNearest = *std::min_element(cFoes.begin(), cFoes.end(), [&](const Actor* apA, const Actor* apB) { return Flat(apA->position, pPlayer->position) < Flat(apB->position, pPlayer->position); });
        options[SquadWheel::kAttack].push_back({cFoes.size() == 1 ? "the only enemy near" : "all " + std::to_string(cFoes.size()) + " enemies near", StepAt(SquadStep::kAttack, pNearest->position)});
    }
    if (options[SquadWheel::kAttack].empty())
        info.Why[SquadWheel::kAttack] = "No enemy near you";

    // Where to
    options[SquadWheel::kDefend].push_back({"where you stand", StepAt(SquadStep::kDefend, pPlayer->position, "their place")});
    const size_t cPlace = pPlayer->GetWorldSpace() ? PlaceAt(pPlayer->position) : BattleRoad::kPlaces;
    const BattleMuster* pPost = cPlace < BattleRoad::kPlaces ? BattleMuster::At(cPlace) : nullptr;
    const std::string cTown = TownOf(cPlace);
    const auto cAdd = [&](SquadWheel::Command aCommand, uint8_t aKind, const BattleGround::Point& acAt, const std::string& acName, const std::string& acShown, int32_t aFlag) {
        const NiPoint3 cAt = ToPoint(acAt);
        if (Flat(cAt, pPlayer->position) > kNearTarget)
            return;
        SquadStep step = StepAt(aKind, cAt, acName);
        step.Place = static_cast<int32_t>(cPlace);
        step.Flag = aFlag;
        options[aCommand].push_back({acShown, step});
    };
    if (pPost)
    {
        const auto cOne = pMine ? std::find_if(pMine->Men.begin(), pMine->Men.end(), [](const Man& acMan) { return acMan.FormId != 0; }) : std::vector<Man>::const_iterator{};
        const uint32_t cSoldier = pMine && cOne != pMine->Men.end() ? cOne->FormId : 0;
        size_t count = 0;
        for (const NotifyBattle::Flag& flag : m_flags)
        {
            if (flag.Place == cPlace)
                count = flag.Count;
        }
        struct Point
        {
            bool IsOurs{};
            float Far{};
            size_t Index{};
        };
        std::vector<Point> points;
        const auto cSpots = BattleMuster::FlagsAt(cPlace, count ? count : pPost->Poles.size());
        for (size_t i = 0; i < cSpots.size(); ++i)
            points.push_back({IsOurs(static_cast<int32_t>(cPlace), static_cast<int32_t>(i), cSoldier), Flat(ToPoint(cSpots[i]), pPlayer->position), i});
        std::sort(points.begin(), points.end(), [](const Point& acA, const Point& acB) { return acA.IsOurs != acB.IsOurs ? acB.IsOurs : acA.Far < acB.Far; });
        for (const Point& point : points)
        {
            const auto cFlag = std::find_if(m_flags.begin(), m_flags.end(), [&](const NotifyBattle::Flag& acFlag) { return acFlag.Place == cPlace && acFlag.Index == point.Index; });
            const std::string cName = std::string("point ") + static_cast<char>('A' + point.Index);
            const std::string cWhose = point.IsOurs ? ", already yours" : cFlag != m_flags.end() && cFlag->Side < BattleSide::All().size() ? ", held by " + PeopleOf(cFlag->Side) : "";
            cAdd(SquadWheel::kTake, SquadStep::kTake, cSpots[point.Index], cName, cName + " of " + cTown + cWhose, static_cast<int32_t>(point.Index));
        }
        std::sort(points.begin(), points.end(), [](const Point& acA, const Point& acB) { return acA.IsOurs != acB.IsOurs ? acA.IsOurs : acA.Far < acB.Far; });
        for (const Point& point : points)
        {
            const std::string cName = std::string("point ") + static_cast<char>('A' + point.Index);
            cAdd(SquadWheel::kDefend, SquadStep::kDefend, cSpots[point.Index], cName, cName + " of " + cTown, static_cast<int32_t>(point.Index));
        }
        if (cPlace < BattleGround::All().size())
        {
            const BattleGround& ground = BattleGround::All()[cPlace];
            const std::string cHall = ground.cpTop ? ground.cpTop : "the town hall";
            if (!ground.Yard.empty())
                cAdd(SquadWheel::kDefend, SquadStep::kDefend, ground.Yard.front(), "the gate", "the gate of " + cTown, -1);
            cAdd(SquadWheel::kDefend, SquadStep::kDefend, ground.Shelter, cHall, cHall, -1);
            cAdd(SquadWheel::kHall, SquadStep::kTake, ground.Shelter, cHall, cHall + " in " + cTown, -1);
        }
        else if (!cSpots.empty()) // a village has its main flag there
            cAdd(SquadWheel::kHall, SquadStep::kTake, cSpots.back(), "the middle of " + cTown, "the main flag of " + cTown, static_cast<int32_t>(cSpots.size() - 1));
        cAdd(SquadWheel::kPatrol, SquadStep::kPatrol, pPost->Middle, cTown, "all of " + cTown, -1);
    }
    if (const auto* pWorld = pPlayer->GetWorldSpace(); pWorld && pWorld->formID == 0x3C && pMine)
    {
        SquadStep build = StepAt(SquadStep::kDefend, pPlayer->position, "an outpost"), mend = StepAt(SquadStep::kDefend, pPlayer->position, "what's broken");
        build.Flag = kWheelOutpost;
        mend.Flag = kWheelMend;
        options[SquadWheel::kDefend].push_back({"build an outpost here", build});
        options[SquadWheel::kDefend].push_back({"repair what's broken here", mend});
    }
    options[SquadWheel::kPatrol].push_back({"around here", StepAt(SquadStep::kPatrol, pPlayer->position, "their area")});
    if (options[SquadWheel::kTake].empty())
        info.Why[SquadWheel::kTake] = "No capture point near you";
    if (options[SquadWheel::kHall].empty())
        info.Why[SquadWheel::kHall] = "No town hall near you";
    SquadStep out;
    out.Flag = 1; // see OnWheel
    options[SquadWheel::kCalm] = {{"weapons away", {}}, {"weapons out again", out}};
    if (m_battle.Commands < WarBalance::kSides)
        options[SquadWheel::kPower].push_back({WarBalance::kPower[m_battle.Commands].Name, {}});
    SquadStep backup{};
    backup.Flag = -9; // backup65: see OnWheel
    options[SquadWheel::kPower].push_back({"send a courier for backup", backup});
    if (!info.Men.empty() && std::all_of(info.Men.begin(), info.Men.end(), [](const SquadWheel::Soldier& acSoldier) { return acSoldier.IsCalm; }))
        std::swap(options[SquadWheel::kCalm][0], options[SquadWheel::kCalm][1]);
}

void BattleService::TellWheel(Clock::time_point aNow) noexcept
{
    m_nextInfo = aNow + 1s;
    SquadWheel::Info info;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Platoon* pMine = MyPlatoon();
    if (pMine && m_transport.IsOnline())
    {
        for (const Man& man : pMine->Men)
            info.Men.push_back({(man.Name.empty() ? std::string("Soldier") : man.Name) + " " + std::to_string(man.Number), man.Health, man.Kills, pMine->Jobs.count(man.Group) ? man.Group : uint8_t{0}, man.IsCalm});
        std::sort(info.Men.begin(), info.Men.end(), [](const auto& acA, const auto& acB) { return acA.Group < acB.Group; });
        for (const auto& [id, job] : pMine->Jobs)
        {
            static constexpr std::pair<uint8_t, const char*> s_jobs[] = {{SquadWheel::kFollow, "With you"}, {SquadWheel::kHold, "Holding here"}, {SquadWheel::kDefend, "Defending "}, {SquadWheel::kAttack, "Attacking "}, {SquadWheel::kTake, "Taking "}, {SquadWheel::kPatrol, "Patrolling "}, {SquadWheel::kFallBack, "Falling back"}, {SquadWheel::kFollow, "Lined up"}};
            const SquadStep& step = job.Steps.front();
            if (step.What >= std::size(s_jobs))
                continue;
            std::string text = s_jobs[step.What].second;
            if (step.What == SquadStep::kTake)
            {
                const auto cOne = std::find_if(pMine->Men.begin(), pMine->Men.end(), [&, cId = id](const Man& acMan) { return acMan.Group == cId && acMan.FormId; });
                if (cOne != pMine->Men.end() && IsOurs(step.Place, step.Flag, cOne->FormId))
                    text = "Holding ";
            }
            if (!text.empty() && text.back() == ' ')
                text += step.Name.empty() ? "them" : step.Name.c_str();
            info.Jobs.push_back({id, step.What == SquadStep::kTake && step.Flag < 0 ? uint8_t{SquadWheel::kHall} : s_jobs[step.What].first, text + (job.Steps.size() > 1 ? ", then " + std::string(job.Steps[1].Name.c_str()) : std::string())});
        }
    }
    bool isOpen = false;
    {
        std::scoped_lock _(m_drawLock);
        isOpen = m_wheel.IsOpen();
    }
    if (isOpen && pPlayer)
    {
        m_nextInfo = aNow + 500ms;
        LookForChoices(info, pMine);
    }
    std::scoped_lock _(m_drawLock);
    m_wheel.Set(std::move(info));
}

void BattleService::OnWheel(const SquadWheel::Order& acOrder) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (acOrder.What == SquadWheel::kDefend && acOrder.Where && (acOrder.Where->Step.Flag == kWheelOutpost || acOrder.Where->Step.Flag == kWheelMend))
    {
        RequestSquad request;
        request.What = acOrder.Where->Step.Flag == kWheelOutpost ? RequestSquad::kOutpost : RequestSquad::kMend;
        if (m_transport.IsOnline())
            m_transport.Send(request);
        return;
    }
    std::vector<uint32_t> men;
    if (acOrder.What == SquadWheel::kRecruit)
    {
        men = Recruits(pPlayer, false);
        men.resize(std::min<size_t>(men.size(), acOrder.Count));
        spdlog::info("Wheel: takes in {}", men.size());
        return Send(RequestSquad::kRecruit, std::move(men));
    }
    if (acOrder.What == SquadWheel::kPower)
    {
        if (!m_transport.IsOnline())
            return;
        if (acOrder.Where && acOrder.Where->Step.Flag == -9) // backup65
        {
            SendChatMessageRequest call;
            call.MessageType = ChatMessageType::kGlobalChat; // "!war" is for the server, nobody reads it in the chat
            call.ChatMessage = "!war call backup";
            m_transport.Send(call);
            return;
        }
        RequestSquad request;
        request.What = RequestSquad::kPower;
        m_transport.Send(request);
        return;
    }
    const Platoon* pMine = MyPlatoon();
    if (!pMine)
        return;
    // Of those who are meant whoever is closest to where they go
    const SquadStep cWhere = acOrder.Where ? acOrder.Where->Step : SquadStep{};
    const NiPoint3 cTo = cWhere.X || cWhere.Y ? PointOf(cWhere) : pPlayer->position;
    std::vector<std::pair<float, uint32_t>> found;
    for (const Man& man : pMine->Men)
    {
        const uint8_t cGroup = pMine->Jobs.count(man.Group) ? man.Group : uint8_t{0};
        if ((acOrder.From == SquadWheel::kFree && cGroup) || (acOrder.From == SquadWheel::kGroup && cGroup != acOrder.Group))
            continue;
        const auto* pActor = man.FormId ? Cast<Actor>(TESForm::GetById(man.FormId)) : nullptr;
        found.emplace_back(!pActor ? 1e9f : Flat(pActor->position, cTo), man.Id);
    }
    std::sort(found.begin(), found.end());
    if (!acOrder.IsAll && found.size() > acOrder.Count)
        found.resize(acOrder.Count);
    for (const auto& [_, id] : found)
        men.push_back(id);
    m_told = men; // "the rest" are the others
    spdlog::info("Wheel: {} for {} men, {}", SquadWheel::NameOf(acOrder.What), men.size(), acOrder.Where ? acOrder.Where->Name : "");
    SquadStep step = cWhere;
    switch (acOrder.What)
    {
    case SquadWheel::kDismiss: return Send(RequestSquad::kDismiss, std::move(men));
    case SquadWheel::kCalm: return Send(cWhere.Flag == 1 ? RequestSquad::kDraw : RequestSquad::kCalm, std::move(men));
    case SquadWheel::kFollow:
    case SquadWheel::kRegroup: step = StepAt(SquadStep::kFollow, pPlayer->position); break;
    case SquadWheel::kHold: step = StepAt(SquadStep::kHold, pPlayer->position); break;
    case SquadWheel::kFallBack: step = StepAt(SquadStep::kFallBack, pPlayer->position); break;
    default: break;
    }
    Send(RequestSquad::kOrder, std::move(men), step);
}

void BattleService::ReadWheelKey() noexcept
{
    m_wheelKey = ModKeys::Code(ModKeys::kWheel);
    m_wheel.SetKey(KeyName(m_wheelKey));
}

// The next key that goes down is the new one
void BattleService::AskForKey() noexcept
{
    for (int key = 1; key < 0xFF; ++key)
    {
        const bool cIsDown = (GetAsyncKeyState(key) & 0x8000) != 0, cWasDown = m_keysDown[key];
        m_keysDown[key] = cIsDown;
        if (!cIsDown || cWasDown || key == VK_LBUTTON || key == VK_RBUTTON || key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU) // those come as the left or the right one too
            continue;
        if (key == VK_ESCAPE)
            return m_wheel.SetKey(KeyName(m_wheelKey));
        if (IsNeededKey(key))
            return m_wheel.SetKey(KeyName(m_wheelKey), KeyName(key) + " is needed for the game. The wheel stays on " + KeyName(m_wheelKey) + ".");
        m_wheelKey = key;
        ModKeys::Set(ModKeys::kWheel, key);
        const char* pUse = UseOf(key);
        spdlog::info("Wheel: opens with {} from now on", KeyName(key));
        m_isWheelDown = true, m_wheelDownAt = Clock::now(), m_closesWheel = false;
        return m_wheel.SetKey(KeyName(key), "The wheel opens with " + KeyName(key) + " now." + (pUse ? std::string(" Careful, it's also for ") + pUse + "." : std::string()));
    }
}

// Every picture
void BattleService::UpdateWheel(Clock::time_point aNow) noexcept
{
    auto& input = TiltedPhoques::DInputHook::Get();
    std::vector<SquadWheel::Order> orders;
    bool isNew = false;
    {
        std::scoped_lock _(m_drawLock);
        const bool cWasOpen = m_wheel.IsOpen();
        BrawlService::NoteWheel(cWasOpen);
        if (const int cKey = ModKeys::Code(ModKeys::kWheel); cKey != m_wheelKey) // changed in the Controls list
        {
            m_wheelKey = cKey;
            m_wheel.SetKey(KeyName(cKey));
        }
        const bool cIsKeyDown = m_transport.IsOnline() && VoiceService::IsKeyDown(m_wheelKey) && !BrawlService::IsWaitingFor(m_wheelKey);
        if (!cWasOpen && !cIsKeyDown && !m_isWheelDown)
            return;
        const PlayerCharacter* pPlayer = PlayerCharacter::Get();
        const bool cCan = m_transport.IsOnline() && pPlayer && pPlayer->parentCell && !m_world.GetOverlayService().GetActive() && !SharedCharacter::IsLoadingScreenUp() && !IsMenuInTheWay();
        const bool cIsPressed = cIsKeyDown && !m_isWheelDown, cIsLetGo = !cIsKeyDown && m_isWheelDown;
        m_isWheelDown = cIsKeyDown;
        if (!cCan)
            m_wheel.Close();
        else if (cIsPressed && !cWasOpen)
        {
            m_wheel.Open();
            m_wheelDownAt = aNow;
            m_closesWheel = false;
            isNew = true;
        }
        else if (cIsPressed && !m_wheel.IsAskingForKey())
            m_closesWheel = true; // it stayed open after a tap
        if (m_wheel.IsOpen())
        {
            const auto cMouse = input.TakeMouse();
            if (cWasOpen) // what it did before isn't meant
            {
                m_wheel.Move(static_cast<float>(cMouse.X) * kMouse, static_cast<float>(cMouse.Y) * kMouse);
                m_wheel.Scroll(cMouse.Wheel / WHEEL_DELTA);
                const bool cWasAsking = m_wheel.IsAskingForKey();
                for (int i = 0; i < cMouse.Left; ++i)
                {
                    if (const auto cOrder = m_wheel.Click())
                        orders.push_back(*cOrder);
                }
                for (int i = 0; i < cMouse.Right; ++i)
                    m_wheel.NextTarget();
                if (m_wheel.IsAskingForKey())
                {
                    if (!cWasAsking)
                    {
                        for (int key = 0; key < 0xFF; ++key)
                            m_keysDown[key] = (GetAsyncKeyState(key) & 0x8000) != 0;
                    }
                    AskForKey();
                }
            }
            if (cIsLetGo && (m_closesWheel || aNow - m_wheelDownAt > kTapped))
            {
                if (const auto cOrder = m_wheel.LetGo())
                    orders.push_back(*cOrder);
            }
        }
        input.HoldMouse(m_wheel.IsOpen());
    }
    for (const auto& order : orders)
        OnWheel(order);
    if (isNew)
        TellWheel(aNow);
}

// open, close, move <x> <y>, scroll <n>, click, go (as if the key was let go), next, state
void BattleService::TestWheel(const std::string& acWhat) noexcept
{
    std::optional<SquadWheel::Order> order;
    float x = 0.f, y = 0.f;
    int steps = 0;
    {
        std::scoped_lock _(m_drawLock);
        if (acWhat == "open")
            m_wheel.Open(), m_nextInfo = {};
        else if (acWhat == "close")
            m_wheel.Close();
        else if (sscanf_s(acWhat.c_str(), "move %f %f", &x, &y) == 2)
            m_wheel.Move(x, y);
        else if (sscanf_s(acWhat.c_str(), "scroll %d", &steps) == 1)
            m_wheel.Scroll(steps);
        else if (acWhat == "click")
            order = m_wheel.Click();
        else if (acWhat == "go")
            order = m_wheel.LetGo();
        else if (acWhat == "next")
            m_wheel.NextTarget();
        TiltedPhoques::DInputHook::Get().HoldMouse(m_wheel.IsOpen());
    }
    if (order)
        OnWheel(*order);
    if (acWhat != "state")
        return;
    for (const auto& [who, platoon] : m_platoons)
    {
        spdlog::info("Squad: {} leads {} men, {} foes near, {} of them march here", who, platoon.Men.size(), platoon.Foes.size(), m_marching.size());
        for (const auto& [id, job] : platoon.Jobs)
            spdlog::info("Squad:   group {} does {} {} and {} more", id, job.Steps.front().What, job.Steps.front().Name.c_str(), job.Steps.size() - 1);
        for (const Man& man : platoon.Men)
        {
            const auto* pActor = man.FormId ? Cast<Actor>(TESForm::GetById(man.FormId)) : nullptr;
            const auto cMarching = m_marching.find(man.FormId);
            spdlog::info("Squad:   {:X} {:X} {} {} group {}{} health {:.2f} at {:.0f} {:.0f} {:.0f}{} against {:X}, {}", man.Id, man.FormId, man.Name, man.Number, man.Group, man.IsCalm ? " calm" : "", man.Health, pActor ? pActor->position.x : 0.f, pActor ? pActor->position.y : 0.f, pActor ? pActor->position.z : 0.f,
                pActor && pActor->IsInCombat() ? " fights" : "", man.Target, cMarching == m_marching.end() ? std::string("not ours") : fmt::format("{:.0f} to go, mark {}", pActor ? Flat(pActor->position, cMarching->second.To) : 0.f, cMarching->second.Slot));
        }
    }
}

// ---- Said instead of pointed at --------------------------------------------------------------------------------------------

// "Group two, take point B." in the words of Obey, see SquadWords
std::string BattleService::InOurWords(const std::string& acWho, const std::string& acText) const noexcept
{
    const auto cPlatoon = m_platoons.find(acWho);
    if (cPlatoon == m_platoons.end())
        return SquadWords::Rewrite(acText, 0, 0);
    const auto& men = cPlatoon->second.Men;
    return SquadWords::Rewrite(acText, men.size(), static_cast<size_t>(std::count_if(men.begin(), men.end(), [&](const Man& acMan) { return !cPlatoon->second.Jobs.count(acMan.Group); })));
}

// Whether this would be an order to the player's own men, who hear it from anywhere. Nobody does anything yet
bool BattleService::IsOrder(const std::string& acText) noexcept
{
    if (!PlayerCharacter::Get())
        return false;
    NotifyChatMessageBroadcast said{};
    said.MessageType = kLocalChat;
    said.PlayerName = SaidName(PlayerCharacter::Get()).c_str();
    said.ChatMessage = acText.c_str();
    m_isAsking = true;
    m_isAsked = false;
    OnOrder(said);
    m_isAsking = false;
    return m_isAsked;
}
