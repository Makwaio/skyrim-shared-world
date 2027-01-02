// Part of BattleService.cpp. Outposts (31/12/2026 11:30): soldiers put up a tower beside a road, and one of them climbs the ladder and
// looks out from up there. The server says where one stands and who belongs to it (NotifyOutposts), every game places the wood by itself, and
// whoever runs a soldier walks him there and up. Everybody who is on the ladder has his hands and feet on it, whoever runs him

#include <Structs/LookoutPlaces.h>

namespace
{
// Of the game's own scaffolds, all with the same middle but the ladder. The deck is 32 above that middle, the legs reach far below it
constexpr uint32_t kTowerBase = 0x63FD3, kTowerRoof = 0x63FBC, kTowerStakes = 0x63FD4, kTowerLadder = 0x305A4, kTowerLantern = 0x2D847, kTowerFire = 0x10ACC0;
constexpr float kTowerUp = 286.f, kDeckUp = 318.f;          // over the ground: the middle, and what one stands on
constexpr float kLadderBack = -272.f, kLadderUp = 29.f;     // where the ladder's own middle is
constexpr float kFootBack = -429.f, kFootUp = -8.f, kTopBack = -142.f, kTopUp = 317.f; // of its two ends
constexpr float kRung = 27.f;                               // from one to the next, straight up
constexpr float kClimbs = 62.f;                             // so far up in a second
constexpr float kWoodSeen = 13000.f;
constexpr float kAsideUp = 70.f; // between those who shoot from a ladder inside a gate (BattleSiege.inl)
constexpr int kRaises = 10;                                 // steps until the deck is where it belongs
constexpr auto kWoodTries = 1500ms;
constexpr float kTowerReach = 95.f;                         // from its wood, so close somebody strikes it
constexpr float kTowerTold = 1600.f;
std::atomic<bool> s_hasTowers{};

float TurnOf(const NotifyOutposts::Post& acPost) noexcept
{
    return static_cast<float>(acPost.Turn) * 0.01745329f;
}

// To the right of its middle, ahead (the ladder is behind) and over the ground
NiPoint3 OfTower(const NotifyOutposts::Post& acPost, float aSide, float aAhead, float aUp) noexcept
{
    NiPoint3 at{};
    at.x = static_cast<float>(acPost.X), at.y = static_cast<float>(acPost.Y), at.z = static_cast<float>(acPost.Z) + aUp;
    return Beside(at, TurnOf(acPost), aSide, aAhead);
}

// The other way round
NiPoint3 InTower(const NotifyOutposts::Post& acPost, const NiPoint3& acAt) noexcept
{
    const float cX = acAt.x - static_cast<float>(acPost.X), cY = acAt.y - static_cast<float>(acPost.Y), cSin = std::sin(TurnOf(acPost)), cCos = std::cos(TurnOf(acPost));
    NiPoint3 in{};
    in.x = cX * cCos - cY * cSin, in.y = cX * cSin + cY * cCos, in.z = acAt.z - static_cast<float>(acPost.Z);
    return in;
}

float LadderAt(float aUp) noexcept // how far back it is so high up
{
    return kFootBack + (kTopBack - kFootBack) * (aUp - kFootUp) / (kTopUp - kFootUp);
}

// Where he stands on it, his feet so high up. A little behind it, so that his knees have room
NiPoint3 OnLadder(const NotifyOutposts::Post& acPost, float aUp) noexcept
{
    return OfTower(acPost, 0.f, LadderAt(aUp) - 16.f, aUp);
}

bool HoldsBow(Actor* apActor) noexcept
{
    const int32_t cHeld = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, apActor, 1);
    return cHeld == kBowHeld || cHeld == kCrossbowHeld;
}
} // namespace

void BattleService::OnOutposts(const NotifyOutposts& acMessage) noexcept
{
    std::set<uint32_t> here;
    for (const NotifyOutposts::Post& post : acMessage.Posts)
    {
        here.insert(post.Id);
        Tower& tower = m_towers[post.Id];
        if (tower.Is.X != post.X || tower.Is.Y != post.Y)
            TakeTower(tower);
        tower.Is = post;
    }
    for (auto it = m_towers.begin(); it != m_towers.end();)
    {
        if (here.count(it->first) || it->second.IsSiege)
        {
            ++it;
            continue;
        }
        TakeTower(it->second);
        it = m_towers.erase(it);
    }
    s_hasTowers = !m_towers.empty();
    m_jobs.clear();
    for (const NotifyOutposts::Job& job : acMessage.Jobs)
        m_jobs[job.Who] = job;
    const auto cNow = Clock::now();
    for (const NotifyOutposts::Shout& shout : acMessage.Shouts)
        m_runners.push_back({shout.Who, shout.To, shout.Says.c_str(), cNow});
}

void BattleService::TakeWood(Tower::Piece& aPiece) noexcept
{
    auto* pRef = aPiece.Ref ? Cast<TESObjectREFR>(TESForm::GetById(aPiece.Ref)) : nullptr;
    // The numbers of what was made for a moment are given out again
    if (pRef && !pRef->IsDeleted() && pRef->IsTemporary() && pRef->baseForm && pRef->baseForm->formID == aPiece.Base)
    {
        pRef->Disable();
        pRef->Delete();
    }
    aPiece = {};
}

void BattleService::TakeTower(Tower& aTower) noexcept
{
    for (Tower::Piece& piece : aTower.Wood)
        TakeWood(piece);
}

bool BattleService::HasTowers() noexcept
{
    return s_hasTowers;
}

uint32_t BattleService::TowerOf(uint32_t aRefId) const noexcept
{
    const auto it = std::find_if(m_towers.begin(), m_towers.end(), [&](const auto& acOne) {
        return std::any_of(acOne.second.Wood.begin(), acOne.second.Wood.end(), [&](const Tower::Piece& acPiece) { return acPiece.Ref && acPiece.Ref == aRefId; });
    });
    return it == m_towers.end() ? 0 : it->first;
}

uint32_t BattleService::TowerBefore(const TESObjectREFR* apWho) const noexcept
{
    for (const auto& [id, tower] : m_towers)
    {
        if (tower.IsSiege || !tower.Wood[0].Ref || Flat(apWho->position, OfTower(tower.Is, 0.f, 0.f, 0.f)) > 500.f)
            continue;
        // Its legs stand 115 to the sides and 160 ahead and behind
        const NiPoint3 cIn = InTower(tower.Is, apWho->position);
        const float cX = std::abs(cIn.x) - 115.f, cY = std::abs(cIn.y) - 160.f, cTurn = apWho->rotation.z - TurnOf(tower.Is);
        const bool cIsUnder = cX < 0.f && cY < 0.f, cLooks = std::sin(cTurn) * -cIn.x + std::cos(cTurn) * -cIn.y > 0.f;
        if (cIn.z > -120.f && cIn.z < 220.f && std::max(cX, cY) < kTowerReach && (cIsUnder || cLooks))
            return id;
    }
    return 0;
}

// What the bar on the screen says about one that isn't whole, or that is an enemy's and close
std::vector<BattleService::TowerLabel> BattleService::TowerLabels() const noexcept
{
    std::vector<TowerLabel> labels;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    for (const auto& [_, tower] : m_towers)
    {
        const NotifyOutposts::Post& is = tower.Is;
        const bool cIsWhole = is.Work >= 100 && is.Health >= 100 && !is.Burns;
        if (!pPlayer || tower.IsSiege || is.Side >= BattleSide::All().size() || cIsWhole || Flat(pPlayer->position, OfTower(is, 0.f, 0.f, 0.f)) > kTowerTold)
            continue;
        TowerLabel& label = labels.emplace_back();
        label.Name = std::string("Outpost of ") + BattleSide::All()[is.Side].cpName;
        label.IsMending = is.Work < 100;
        label.Part = static_cast<float>(is.Work < 100 ? is.Work : is.Health) / 100.f;
        label.Detail = is.Burns ? "It burns" : std::to_string(std::lround(label.Part * 100.f)) + (is.Work < 100 ? "% built" : "%") + (is.IsRazed ? ", " + std::to_string(is.Hands.size()) + (is.Hands.size() == 1 ? " man tears it down" : " men tear it down") : "");
    }
    return labels;
}

// A piece of it, set down where it belongs, or moved there
void BattleService::KeepWood(Tower::Piece& aPiece, uint32_t aBase, const NiPoint3& acAt, float aTurn) noexcept
{
    auto* pRef = aPiece.Ref ? Cast<TESObjectREFR>(TESForm::GetById(aPiece.Ref)) : nullptr;
    if (pRef && (pRef->IsDeleted() || !pRef->baseForm || pRef->baseForm->formID != aBase))
        pRef = nullptr;
    const float cOff = pRef ? std::abs(pRef->position.z - acAt.z) + Flat(pRef->position, acAt) : 0.f;
    if (pRef && cOff < 2.f)
        return;
    TESObjectCELL* pCell = CellAt(PlayerCharacter::Get()->GetWorldSpace(), acAt);
    if (!pCell || !pCell->IsAttached())
        return;
    if (!pRef)
    {
        aPiece = {};
        // One that was saved with this player's game, from another time
        for (TESObjectREFR* pOld : pCell->GetRefsByFormTypes({static_cast<FormType>(34), static_cast<FormType>(36)}))
        {
            if (pOld && pOld->IsTemporary() && !pOld->IsDeleted() && pOld->baseForm && pOld->baseForm->formID == aBase && Flat(pOld->position, acAt) < 60.f && std::abs(pOld->position.z - acAt.z) < 340.f)
            {
                pOld->Disable();
                pOld->Delete();
            }
        }
        TESForm* pBase = TESForm::GetById(aBase);
        pRef = pBase ? Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, PlayerCharacter::Get(), pBase, 1, false, true) : nullptr;
        if (!pRef)
            return;
        aPiece.Ref = pRef->formID;
        aPiece.Base = aBase;
        pRef->MoveTo(pCell, acAt);
    }
    else
    {
        pRef->Disable();
        Call<TESObjectREFR, float, float, float>("ObjectReference", "SetPosition", pRef, acAt.x, acAt.y, acAt.z);
    }
    Call<TESObjectREFR, float, float, float>("ObjectReference", "SetAngle", pRef, 0.f, 0.f, aTurn * 57.29578f);
    pRef->Enable();
}

// So much of it as their work has come to: the deck goes up step by step, then the roof, the stakes, the ladder, and the lantern last
void BattleService::KeepTower(Tower& aTower) noexcept
{
    const NotifyOutposts::Post& is = aTower.Is;
    const float cTurn = TurnOf(is);
    if (aTower.IsSiege) // no roof over those who shoot, no spikes in the way of those inside
    {
        KeepWood(aTower.Wood[0], kTowerBase, OfTower(is, 0.f, 0.f, kTowerUp), cTurn);
        KeepWood(aTower.Wood[3], kTowerLadder, OfTower(is, 0.f, kLadderBack, kLadderUp), cTurn);
        return;
    }
    const int cWork = is.Work, cStep = std::min(kRaises, cWork * kRaises / 60);
    const float cSinks = static_cast<float>(kRaises - cStep) * 27.f;
    // What it lost when somebody tore it down or burnt it
    static constexpr int s_from[] = {0, 70, 80, 90, 100};
    for (size_t i = 0; i < aTower.Wood.size(); ++i)
    {
        if (aTower.Wood[i].Ref && (i < std::size(s_from) ? cWork < s_from[i] : !is.Burns))
            TakeWood(aTower.Wood[i]);
    }
    KeepWood(aTower.Wood[0], kTowerBase, OfTower(is, 0.f, 0.f, kTowerUp - cSinks), cTurn);
    if (cWork >= 70)
        KeepWood(aTower.Wood[1], kTowerRoof, OfTower(is, 0.f, 0.f, kTowerUp), cTurn);
    if (cWork >= 80)
        KeepWood(aTower.Wood[2], kTowerStakes, OfTower(is, 0.f, 0.f, kTowerUp), cTurn);
    if (cWork >= 90)
        KeepWood(aTower.Wood[3], kTowerLadder, OfTower(is, 0.f, kLadderBack, kLadderUp), cTurn);
    if (cWork >= 100)
        KeepWood(aTower.Wood[4], kTowerLantern, OfTower(is, 78.f, 118.f, kDeckUp + 2.f), cTurn);
    if (is.Burns)
    {
        KeepWood(aTower.Wood[5], kTowerFire, OfTower(is, 0.f, 0.f, kDeckUp - 6.f), cTurn);
        KeepWood(aTower.Wood[6], kTowerFire, OfTower(is, 0.f, -20.f, -10.f), cTurn);
    }
}

// Who has stood between the legs or the spikes for some seconds is put where the footpath ends
void BattleService::FreeFromTowers(Clock::time_point aNow) noexcept
{
    static std::map<uint32_t, Clock::time_point> s_since;
    std::set<uint32_t> in;
    for (const auto& [_, tower] : m_towers)
    {
        if (!tower.Wood[0].Ref || tower.IsSiege) // nobody is moved from under a ladder inside a gate
            continue;
        const NotifyOutposts::Post& is = tower.Is;
        for (const auto& [id, fighter] : m_fighters)
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(id));
            const auto cClimbs = m_climbers.find(id);
            if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || pActor->IsInCombat() || (cClimbs != m_climbers.end() && cClimbs->second.Is != Climber::kGoes))
                continue;
            const NiPoint3 cIn = InTower(is, pActor->position);
            if (cIn.x < -115.f || cIn.x > 190.f || std::abs(cIn.y) > 210.f || cIn.z < -160.f || cIn.z > 200.f)
                continue;
            in.insert(id);
            const auto [since, isNew] = s_since.try_emplace(id, aNow);
            if (isNew || aNow - since->second < 6s)
                continue;
            NiPoint3 out = OfTower(is, -260.f, 0.f, 60.f);
            const auto& places = LookoutPlace::All();
            const auto cPlace = std::find_if(places.begin(), places.end(), [&](const LookoutPlace& acOne) { return std::hypot(static_cast<float>(acOne.X - is.X), static_cast<float>(acOne.Y - is.Y)) < 300.f; });
            if (const BattleRoad* pPath = cPlace == places.end() ? nullptr : BattleRoad::Spur(cPlace->Id, false))
            {
                const auto cEnd = pPath->At(pPath->GetLength());
                out.x = cEnd.X, out.y = cEnd.Y, out.z = cEnd.Z + 20.f;
            }
            spdlog::info("Outpost: {:X} stood in the frame of {} at {:.0f} {:.0f}, he's put outside", id, is.Id, cIn.x, cIn.y);
            pActor->ForcePosition(out);
            since->second = aNow + 20s;
        }
    }
    std::erase_if(s_since, [&](const auto& acOne) { return !in.count(acOne.first) && acOne.second < aNow; });
}

// What an earlier visit left in this player's save, wherever that was: the lights and rings of points that have been moved since stood beside the
// new ones (31/12/2026 20:02), and the wood of outposts that are gone. One square of the land around at a time
void BattleService::TakeOldLights(const PlayerCharacter* apPlayer, TESWorldSpace* apWorld) noexcept
{
    constexpr int cWide = 5;
    constexpr float cSquare = 4096.f, cStands = 900.f;
    static int s_turn = 0;
    s_turn = (s_turn + 1) % (cWide * cWide);
    NiPoint3 at = apPlayer->position;
    at.x += static_cast<float>(s_turn % cWide - cWide / 2) * cSquare;
    at.y += static_cast<float>(s_turn / cWide - cWide / 2) * cSquare;
    TESObjectCELL* pCell = CellAt(apWorld, at);
    if (!pCell || !pCell->IsAttached())
        return;
    std::set<uint32_t> ours;
    for (const auto& [_, shown] : m_shown)
        ours.insert({shown.Pillar, shown.Nobodys, shown.Ring, shown.Before});
    std::vector<uint32_t> old;
    for (const TESObjectREFR* pOld : pCell->GetRefsByFormTypes({static_cast<FormType>(34), static_cast<FormType>(36)})) // statics, movable or not
    {
        if (!pOld || !pOld->IsTemporary() || pOld->IsDeleted() || !pOld->baseForm || ours.count(pOld->formID))
            continue;
        const uint32_t cBase = pOld->baseForm->formID;
        const bool cIsWood = cBase == kTowerBase || cBase == kTowerRoof || cBase == kTowerStakes || cBase == kTowerLadder;
        const bool cHasTower = cIsWood && std::any_of(m_towers.begin(), m_towers.end(), [&](const auto& acOne) {
            return std::hypot(static_cast<float>(acOne.second.Is.X) - pOld->position.x, static_cast<float>(acOne.second.Is.Y) - pOld->position.y) < cStands;
        });
        if (cBase == kFlagPost || IsLight(pOld->baseForm) || (cIsWood && !cHasTower))
            old.push_back(pOld->formID);
    }
    for (const uint32_t cRef : old)
        Take(cRef);
    if (!old.empty())
        spdlog::info("Battle: {} old lights, posts and pieces of wood taken away at {:.0f} {:.0f}", old.size(), at.x, at.y);
}

// Every picture: whoever is on a ladder goes on, and now and then the wood is looked after
void BattleService::UpdateOutposts(Clock::time_point aNow) noexcept
{
    const float cDelta = std::min(std::chrono::duration<float>(aNow - std::exchange(m_climbedAt, aNow)).count(), 0.1f);
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (pPlayer && pPlayer->parentCell && !SharedCharacter::IsLoadingScreenUp())
        UpdateSiege(aNow);
    if (m_towers.empty() && m_climbers.empty() && m_runners.empty())
        return;
    if (!pPlayer || !pPlayer->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;
    for (auto it = m_climbers.begin(); it != m_climbers.end();)
    {
        if (Climb(it->first, it->second, cDelta, aNow))
            ++it;
        else
            it = m_climbers.erase(it);
    }
    if (aNow < m_nextWood)
        return;
    m_nextWood = aNow + kWoodTries;
    const TESWorldSpace* pWorld = pPlayer->GetWorldSpace();
    const bool cIsOutside = pWorld && pWorld->formID == 0x3C;
    for (auto& [_, tower] : m_towers)
    {
        NiPoint3 at = OfTower(tower.Is, 0.f, 0.f, 0.f);
        if (cIsOutside && Flat(at, pPlayer->position) < kWoodSeen)
            KeepTower(tower);
    }
    if (cIsOutside)
        FreeFromTowers(aNow);
    RunAndTell(aNow);
}

// To where he's needed, the weapon away, and to work
void BattleService::WorkAt(Actor* apActor, const NiPoint3& acStand, float aTurn, const char* acpDoes, Clock::time_point aNow) noexcept
{
    Worker& worker = m_workers[apActor->formID];
    if (Flat(apActor->position, acStand) > 75.f)
    {
        if (aNow >= worker.NextStep)
        {
            worker.NextStep = aNow + 5s;
            SendToPost(apActor, acStand);
        }
        return;
    }
    if (aNow < worker.NextStep)
        return;
    if (apActor->actorState.IsWeaponDrawn())
        Call<Actor>("Actor", "SheatheWeapon", apActor);
    else
    {
        apActor->SetRotation(0.f, 0.f, aTurn);
        m_world.ctx().at<NpcTalkService>().Perform(apActor, Mixed(apActor->formID + static_cast<uint32_t>(worker.Turns++)) % 5 == 0 ? "brow" : acpDoes);
    }
    worker.NextStep = aNow + 17s;
}

// To his place at a house or a wall, the weapon out, and at it
void BattleService::SmashAt(Actor* apActor, const NiPoint3& acStand, float aTurn, Clock::time_point aNow) noexcept
{
    Worker& worker = m_workers[apActor->formID];
    if (Flat(apActor->position, acStand) > 110.f)
    {
        if (aNow >= worker.NextStep)
        {
            worker.NextStep = aNow + 4s;
            SendToPost(apActor, acStand);
        }
        return;
    }
    if (aNow < worker.NextStep)
        return;
    if (!apActor->actorState.IsWeaponDrawn())
    {
        Call<Actor>("Actor", "DrawWeapon", apActor);
        worker.NextStep = aNow + 2s;
        return;
    }
    apActor->SetRotation(0.f, 0.f, aTurn);
    const uint32_t cChance = Mixed(apActor->formID + static_cast<uint32_t>(worker.Turns++));
    BSFixedString swing(cChance % 4 == 0 ? "attackPowerStartInPlace" : "attackStart");
    apActor->SendAnimationEvent(&swing);
    worker.NextStep = aNow + std::chrono::milliseconds(1400 + cChance % 700); // not all at the same moment
}

// Whom the server wants up there, or at work. True: nothing else leads him
bool BattleService::ServesOutpost(Actor* apActor, uint32_t aNumber, Clock::time_point aNow) noexcept
{
    if (m_towers.empty() && m_jobs.empty() && m_workers.empty() && m_climbers.empty())
        return false;
    if (const auto it = m_climbers.find(apActor->formID); it != m_climbers.end() && it->second.IsSiege)
    {
        if (it->second.Is != Climber::kGoes)
            return true; // they come down first (Climb)
        m_climbers.erase(it); // still walking there: whoever wants them now has them
        m_watchMarks.erase(apActor->formID);
        return false;
    }
    if (const auto it = m_climbers.find(apActor->formID); it != m_climbers.end() && it->second.Is != Climber::kGoes)
        return true; // he can't do anything else on the way up or down
    if (!aNumber || apActor->IsInCombat())
    {
        if (m_climbers.erase(apActor->formID) + m_workers.erase(apActor->formID))
            m_watchMarks.erase(apActor->formID);
        return false;
    }
    if (const auto cJob = m_jobs.find(aNumber); cJob != m_jobs.end())
    {
        static constexpr const char* s_does[] = {"hammer 14", "pick", "throw 5"};
        NiPoint3 stand{};
        stand.x = static_cast<float>(cJob->second.X), stand.y = static_cast<float>(cJob->second.Y), stand.z = static_cast<float>(cJob->second.Z);
        if (cJob->second.Does == NotifyOutposts::Job::kThrough) // walk there, nothing else
        {
            Worker& worker = m_workers[apActor->formID];
            if (Flat(apActor->position, stand) > 90.f && aNow >= worker.NextStep)
            {
                worker.NextStep = aNow + 3s;
                SendToPost(apActor, stand);
            }
        }
        else if (cJob->second.Does == NotifyOutposts::Job::kSmash)
            SmashAt(apActor, stand, static_cast<float>(cJob->second.Turn) * 0.01745329f, aNow);
        else
            WorkAt(apActor, stand, static_cast<float>(cJob->second.Turn) * 0.01745329f, s_does[std::min<size_t>(cJob->second.Does, std::size(s_does) - 1)], aNow);
        return true;
    }
    for (auto& [id, tower] : m_towers)
    {
        const NotifyOutposts::Post& is = tower.Is;
        if (is.Burns)
            continue;
        if (is.Watch == aNumber && is.Work >= 100)
        {
            if (!tower.Wood[3].Ref)
                return false; // the ladder isn't there yet
            Climber& climber = m_climbers[apActor->formID];
            if (climber.Tower != id)
                climber = {id, aNumber};
            return true;
        }
        const auto cHand = std::find(is.Hands.begin(), is.Hands.end(), aNumber);
        if (cHand == is.Hands.end())
            continue;
        // Three on each side of it, with their faces to the wood, and clear of it: whoever stands between the legs and the spikes when they
        // are set down doesn't get out any more (seen in the test game, 31/12)
        static constexpr float s_spots[][2] = {{-190.f, -60.f}, {258.f, -60.f}, {-190.f, 75.f}, {258.f, 75.f}, {-50.f, 280.f}, {60.f, 280.f}};
        const auto& spot = s_spots[static_cast<size_t>(cHand - is.Hands.begin()) % std::size(s_spots)];
        NiPoint3 stand = OfTower(is, spot[0], spot[1], 20.f);
        const NiPoint3 cMiddle = OfTower(is, 0.f, 0.f, 0.f);
        WorkAt(apActor, stand, std::atan2(cMiddle.x - stand.x, cMiddle.y - stand.y), is.IsRazed ? "pick" : "hammer 14", aNow);
        return true;
    }
    if (m_workers.erase(apActor->formID) + m_climbers.erase(apActor->formID)) // done with it: back to what he did
    {
        m_watchMarks.erase(apActor->formID);
        if (const auto it = m_marching.find(apActor->formID); it != m_marching.end())
            it->second.SentAt = {}; // and back behind his player
        m_world.ctx().at<NpcTalkService>().Perform(apActor, "stop");
    }
    return false;
}

// One picture further on his way up, out there or down again. False: it's over
bool BattleService::Climb(uint32_t aFormId, Climber& aClimber, float aDelta, Clock::time_point aNow) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    const auto cTower = m_towers.find(aClimber.Tower);
    const auto cFree = [&]() {
        if (pActor && aClimber.Is != Climber::kGoes)
            Call<Actor, bool>("Actor", "SetDontMove", pActor, false);
        m_watchMarks.erase(aFormId);
        return false;
    };
    if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || cTower == m_towers.end() || !IsOwn(aFormId))
        return cFree();
    const NotifyOutposts::Post& is = cTower->second.Is;
    // A ladder inside a gate: theirs while the city is shut, the fight is at that gate and no player wants them
    const bool cIsHis = aClimber.IsSiege ? m_isOn && m_isShutIn && (!m_pFront || cTower->second.pGate == m_pFront) && !m_orders.count(aFormId) && !m_marching.count(aFormId) : !is.Burns && is.Watch == aClimber.Number;
    if (is.Work < 90 && aClimber.Is != Climber::kGoes) // it's down, and he with it
    {
        if (auto* pWood = cTower->second.Wood[0].Ref ? Cast<TESObjectREFR>(TESForm::GetById(cTower->second.Wood[0].Ref)) : nullptr)
            Call<TESObjectREFR, Actor*, float>("ObjectReference", "PushActorAway", pWood, pActor, 1.5f);
        return cFree();
    }
    const auto cFace = [&](float aTurn) {
        const float cBy = std::remainder(aTurn - pActor->rotation.z, 6.2831853f);
        if (std::abs(cBy) > 0.02f)
            pActor->SetRotation(0.f, 0.f, pActor->rotation.z + std::clamp(cBy, -3.f * aDelta, 3.f * aDelta));
    };
    switch (aClimber.Is)
    {
    case Climber::kGoes:
    {
        if (!cIsHis || (!aClimber.IsSiege && pActor->IsInCombat()))
            return cFree();
        const NiPoint3 cFoot = OfTower(is, 0.f, kFootBack - 26.f, 10.f);
        if (aClimber.Since == Clock::time_point{})
            aClimber.Since = aNow;
        if (const float cOff = Flat(pActor->position, cFoot); aClimber.IsSiege && cOff > 70.f && aNow - aClimber.Since > 40s)
        {
            spdlog::info("Siege: {:X} didn't get to the ladder from {:.0f} {:.0f}", aFormId, pActor->position.x, pActor->position.y);
            m_noClimb[aFormId] = aNow + 60s; // nobody is put there
            if (++cTower->second.Misses >= 3) // nobody finds the way to this one: the others stay in their rows for a while
            {
                cTower->second.Misses = 0;
                cTower->second.NoUseUntil = aNow + 5min;
                spdlog::info("Siege: nobody gets to the ladder {}, it is left for five minutes", is.Id);
            }
            return cFree();
        }
        else if (cOff > 70.f && cOff < 900.f && aNow - aClimber.Since > 40s) // he can't get there
        {
            spdlog::info("Outpost: {:X} didn't find to the ladder of {} from {:.0f} {:.0f}, he's put there", aFormId, is.Id, pActor->position.x, pActor->position.y);
            pActor->ForcePosition(OnLadder(is, 0.f));
            return true;
        }
        if (Flat(pActor->position, cFoot) > 70.f)
        {
            if (aNow >= aClimber.Next)
            {
                aClimber.Next = aNow + 5s;
                SendToPost(pActor, cFoot);
            }
            return true;
        }
        if (pActor->actorState.IsWeaponDrawn())
        {
            if (aNow >= aClimber.Next)
            {
                aClimber.Next = aNow + 3s;
                Call<Actor>("Actor", "SheatheWeapon", pActor);
            }
            return true;
        }
        // One after the other on a ladder
        if (aClimber.IsSiege && std::any_of(m_climbers.begin(), m_climbers.end(), [&](const auto& acOne) {
                return acOne.first != aFormId && acOne.second.Tower == aClimber.Tower && (acOne.second.Is == Climber::kComes || (acOne.second.Is == Climber::kClimbs && acOne.second.Up < 150.f));
            }))
            return true;
        m_world.ctx().at<NpcTalkService>().Perform(pActor, "stop");
        Call<Actor, bool>("Actor", "SetDontMove", pActor, true);
        aClimber.Is = Climber::kClimbs;
        aClimber.Up = 0.f;
        aClimber.From = pActor->position;
        aClimber.Since = aNow;
        spdlog::info("Outpost: {:X} climbs up to {}", aFormId, is.Id);
        return true;
    }
    case Climber::kClimbs:
    case Climber::kComes:
    {
        const bool cIsUpwards = aClimber.Is == Climber::kClimbs;
        cFace(TurnOf(is));
        if (cIsUpwards && !cIsHis)
        {
            aClimber.Is = Climber::kComes;
            return true;
        }
        aClimber.Up += (cIsUpwards ? 1.f : -1.15f) * kClimbs * aDelta;
        NiPoint3 at = OnLadder(is, std::clamp(aClimber.Up, 0.f, kDeckUp));
        const float cSince = std::chrono::duration<float>(aNow - aClimber.Since).count();
        if (cIsUpwards && cSince < 0.5f) // from where he stood to the first rung
        {
            const float cPart = cSince / 0.5f;
            at.x = aClimber.From.x + (at.x - aClimber.From.x) * cPart, at.y = aClimber.From.y + (at.y - aClimber.From.y) * cPart, at.z = std::max(at.z, aClimber.From.z);
        }
        if (aClimber.Up >= kDeckUp) // over the edge, and up there he walks to the middle
        {
            aClimber.Off = std::min(1.f, aClimber.Off + aDelta * 0.8f);
            const float cAside = aClimber.IsSiege ? (static_cast<float>(aClimber.Spot) - 1.f) * kAsideUp : 0.f;
            const NiPoint3 cEdge = OnLadder(is, kDeckUp), cOut = OfTower(is, cAside, 20.f, kDeckUp + 2.f);
            at.x = cEdge.x + (cOut.x - cEdge.x) * aClimber.Off, at.y = cEdge.y + (cOut.y - cEdge.y) * aClimber.Off, at.z = cOut.z;
            aClimber.Up = kDeckUp;
        }
        pActor->ForcePosition(at);
        if (cIsUpwards && aClimber.Off >= 1.f)
        {
            aClimber.Is = Climber::kUp;
            aClimber.Next = aNow + 1s;
            aClimber.Turn = TurnOf(is);
            spdlog::info("Outpost: {:X} is up in {}", aFormId, is.Id);
            cTower->second.Misses = 0;
        }
        if (!cIsUpwards && aClimber.Up <= 0.f)
        {
            spdlog::info("Outpost: {:X} is down again", aFormId);
            return cFree();
        }
        return true;
    }
    case Climber::kUp:
    {
        const NiPoint3 cIn = InTower(is, pActor->position);
        if (cIn.z < kDeckUp - 60.f) // something threw him off
            return cFree();
        const bool cIsHurt = pActor->IsInCombat() && pActor->GetCombatTarget() && !HoldsBow(pActor);
        if (!cIsHis || (cIsHurt && Flat(pActor->GetCombatTarget()->position, pActor->position) < 1500.f)) // whoever has no bow goes down to fight
        {
            pActor->StopCombat(); // first he gets down
            m_world.ctx().at<NpcTalkService>().Perform(pActor, "stop");
            aClimber.Is = Climber::kComes;
            aClimber.Off = 0.f;
            aClimber.Up = kDeckUp - 1.f;
            aClimber.Since = aNow;
            return true;
        }
        if (pActor->IsInCombat())
            return true;
        if (aClimber.IsSiege && aNow >= aClimber.NextShot)
        {
            aClimber.NextShot = aNow + 3s;
            Actor* pFoe = BesiegerFor(pActor, *cTower->second.pGate);
            if (const int8_t cSees = pFoe ? 1 : 0; cSees != aClimber.Sees) // whether the wall is in the way, for the tests
            {
                aClimber.Sees = cSees;
                spdlog::info("Siege: {:X} up there sees {}", aFormId, pFoe ? "a besieger" : "no besieger");
            }
            if (pFoe)
            {
                pActor->StartCombat(pFoe);
                return true;
            }
        }
        cFace(aClimber.Turn);
        if (aNow < aClimber.Next)
            return true;
        // To another side now and then, and most of the time out towards the road and the ones they know of
        const uint32_t cMix = Mixed(aFormId + static_cast<uint32_t>(aNow.time_since_epoch().count() >> 30));
        static constexpr const char* s_looks[] = {"horizon", "look", "far", "horizon", "arms", "horizon", "brow", "behind 20"};
        if (!aClimber.HasTurned)
        {
            aClimber.Turn = std::remainder(TurnOf(is) + static_cast<float>(cMix % 7) * 0.9f - 2.7f, 6.2831853f);
            aClimber.Next = aNow + 2s;
        }
        else
        {
            m_world.ctx().at<NpcTalkService>().Perform(pActor, s_looks[cMix / 7 % std::size(s_looks)]);
            aClimber.Next = aNow + std::chrono::milliseconds(9000 + cMix % 9000);
        }
        aClimber.HasTurned = !aClimber.HasTurned;
        return true;
    }
    }
    return cFree();
}

// Right before a picture: hands and feet of everybody on a ladder where the rungs are, whichever game moves them
void BattleService::PoseOnLadders() noexcept
{
    if (std::none_of(m_towers.begin(), m_towers.end(), [](const auto& acOne) { return acOne.second.Wood[3].Ref != 0; }) || SharedCharacter::IsLoadingScreenUp() || !PlayerCharacter::Get())
        return;
    const auto cPose = [&](Actor* apActor) {
        for (const auto& [_, tower] : m_towers)
        {
            if (!tower.Wood[3].Ref || Flat(apActor->position, OfTower(tower.Is, 0.f, 0.f, 0.f)) > 600.f)
                continue;
            const NiPoint3 cIn = InTower(tower.Is, apActor->position);
            if (apActor->IsDead() || !apActor->GetNiNode() || apActor->actorState.IsWeaponDrawn() || std::abs(cIn.x) > 45.f || cIn.z < 8.f || cIn.z > kDeckUp + 4.f || std::abs(LadderAt(cIn.z) - 16.f - cIn.y) > 45.f)
                continue;
            const float cAt = (cIn.z - kFootUp) / kRung; // his feet, in rungs
            // One after the other: a limb rests for two rungs, then it takes two at once
            const auto cLimb = [&](float aOff, float aHigh, float aSide, float aBehind, float aOver) {
                const float cPart = (cAt - aOff) * 0.5f, cWhole = std::floor(cPart), cGoes = std::clamp((cPart - cWhole - 0.5f) * 2.f, 0.f, 1.f);
                const float cUp = std::min((cWhole * 2.f + aOff + cGoes * cGoes * (3.f - 2.f * cGoes) * 2.f + aHigh) * kRung + kFootUp, kTopUp + 30.f);
                const NiPoint3 cSpot = OfTower(tower.Is, aSide, LadderAt(cUp) - aBehind - std::sin(cGoes * 3.14159f) * 7.f, cUp + aOver);
                return glm::vec3{cSpot.x, cSpot.y, cSpot.z};
            };
            const float cHow = std::clamp(std::min((cIn.z - 8.f) / 25.f, (kDeckUp + 4.f - cIn.z) / 25.f), 0.f, 1.f), cTurn = TurnOf(tower.Is);
            HandsService::Climb(apActor, cLimb(0.f, 3.2f, -19.f, 1.f, 0.f), cLimb(1.f, 3.2f, 19.f, 1.f, 0.f), cLimb(1.f, 0.7f, -9.f, 9.f, 9.f), cLimb(0.f, 0.7f, 9.f, 9.f, 9.f), {std::sin(cTurn), std::cos(cTurn), 0.f}, cHow, m_onLadder[apActor->formID]);
            return;
        }
    };
    cPose(PlayerCharacter::Get());
    ForEachNear(cPose);
}

// "!attack To Whiterun!": out loud, then one of his men answers. False: somebody else talks right now, he tries again
bool BattleService::YellOrder(Actor* apWho, const std::string& acOrder, bool aIsLate, Clock::time_point aNow) noexcept
{
    struct Order
    {
        const char* cpWhat;
        WarWords::Word Is, Else; // Else: recorded long ago
    };
    static constexpr Order s_orders[] = {
        {"attack", WarWords::kOrderAttack, WarWords::kMoveOut}, {"move", WarWords::kOrderMove, WarWords::kMoveOut}, {"patrol", WarWords::kOrderMove, WarWords::kMoveOut},
        {"guard", WarWords::kOrderGuard, WarWords::kMoveOut},   {"hide", WarWords::kOrderHide, WarWords::kMoveOut}, {"help", WarWords::kOrderHelp, WarWords::kMoveOut},
        {"garrison", WarWords::kOrderHome, WarWords::kMoveOut}, {"stop", WarWords::kOrderStop, WarWords::kWait},
    };
    const size_t cEnd = std::min(acOrder.find(' '), acOrder.size());
    const std::string cWhat = acOrder.substr(1, cEnd - 1), cMore = cEnd + 1 < acOrder.size() ? acOrder.substr(cEnd) : std::string{};
    const auto* pOrder = std::find_if(std::begin(s_orders), std::end(s_orders), [&](const Order& acOne) { return cWhat == acOne.cpWhat; });
    if (pOrder == std::end(s_orders))
        pOrder = &s_orders[1];
    const auto cWho = m_roles.find(apWho->formID);
    const uint8_t cSworn = m_world.ctx().at<TerritoryService>().GetSworn();
    const uint8_t cSide = cWho != m_roles.end() && cWho->second.Side < BattleSide::All().size() ? cWho->second.Side : cSworn < BattleSide::All().size() ? cSworn : uint8_t{2};
    if (CallOut(apWho, cSide, pOrder->Is, cMore) || CallOut(apWho, cSide, pOrder->Else, cMore))
    {
        m_replies.push_back({apWho->formID, cSide, aNow + 2800ms});
        return true;
    }
    if (!aIsLate)
        return false;
    if (const auto* pPlayer = PlayerCharacter::Get(); pPlayer && Flat(apWho->position, pPlayer->position) < kHearsCall) // no voice: at least everybody reads it
    {
        NotifyChatMessageBroadcast line{};
        line.MessageType = kSystemMessage;
        const std::string cName = SaidName(apWho);
        line.PlayerName = cName.empty() ? "Commander" : cName.c_str();
        line.ChatMessage = (std::string(WarWords::kCalls[pOrder->Is].Lines[0]) + cMore).c_str();
        m_pDispatcher->trigger(line);
    }
    return true;
}

// Somebody has seen many of an enemy: he runs up to the player and says it, or calls it down from up there
void BattleService::RunAndTell(Clock::time_point aNow) noexcept
{
    for (size_t i = 0; i < m_runners.size(); ++i)
    {
        Runner& runner = m_runners[i];
        Actor* pWho = Utils::GetByServerId<Actor>(runner.Who);
        Actor* pTo = runner.To ? Utils::GetByServerId<Actor>(runner.To) : nullptr;
        if (runner.Says.starts_with('!')) // a commander, and what he was told
        {
            if (!pWho || pWho->IsDead() || !pWho->GetNiNode() || YellOrder(pWho, runner.Says, aNow - runner.At > 12s, aNow))
                m_runners.erase(m_runners.begin() + static_cast<std::ptrdiff_t>(i--));
            continue;
        }
        const bool cIsOver = !pWho || pWho->IsDead() || !pWho->GetNiNode() || pWho->IsInCombat() || aNow - runner.At > 45s || (runner.To && !pTo);
        const bool cIsThere = !cIsOver && (!pTo || Flat(pWho->position, pTo->position) < 260.f);
        if (!cIsOver && !cIsThere)
        {
            if (IsOwn(pWho->formID) && aNow >= runner.Next)
            {
                runner.Next = aNow + 5s;
                NpcTalkService::WalkBehind(pWho, pTo, 0.f, 130.f); // they run as long as it's far
            }
            continue;
        }
        if (cIsThere)
        {
            const uint8_t cSide = m_world.ctx().at<TerritoryService>().GetSworn();
            m_nextCall = {}; // nothing else is as urgent
            CallOut(pWho, cSide < BattleSide::All().size() ? cSide : uint8_t{2}, pTo ? WarWords::kAlarm : WarWords::kLookout);
            m_world.ctx().at<NpcTalkService>().Perform(pWho, "far");
            spdlog::info("Outpost: {:X} tells of it: {}", pWho->formID, runner.Says);
        }
        if (pWho && runner.Next != Clock::time_point{} && IsOwn(pWho->formID))
            NpcTalkService::WalkAlone(pWho);
        m_runners.erase(m_runners.begin() + static_cast<std::ptrdiff_t>(i--));
    }
}
