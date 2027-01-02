#include <Services/PlayerService.h>
#include <Services/GoreService.h>
#include <Interface/UI.h>
#include <Services/GoldDrops.h>

#include <World.h>

#include <Events/UpdateEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/GridCellChangeEvent.h>
#include <Events/CellChangeEvent.h>
#include <Events/PlayerDialogueEvent.h>
#include <Events/PlayerLevelEvent.h>
#include <Events/PartyJoinedEvent.h>
#include <Events/PartyLeftEvent.h>
#include <Events/BeastFormChangeEvent.h>

#include <Messages/PlayerRespawnRequest.h>
#include <Messages/NotifyPlayerRespawn.h>
#include <Messages/ShiftGridCellRequest.h>
#include <Messages/EnterExteriorCellRequest.h>
#include <Messages/EnterInteriorCellRequest.h>
#include <Messages/PlayerDialogueRequest.h>
#include <Messages/PlayerLevelRequest.h>

#include <Structs/ServerSettings.h>
#include <Games/Skyrim/MovingLimit.h>

#include <PlayerCharacter.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESGlobal.h>
#include <Games/Overrides.h>
#include <Games/References.h>
#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <EquipManager.h>
#include <Forms/TESRace.h>

PlayerService::PlayerService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&PlayerService::OnUpdate>(this);
    m_connectedConnection = m_dispatcher.sink<ConnectedEvent>().connect<&PlayerService::OnConnected>(this);
    m_disconnectedConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&PlayerService::OnDisconnected>(this);
    m_settingsConnection = m_dispatcher.sink<ServerSettings>().connect<&PlayerService::OnServerSettingsReceived>(this);
    m_notifyRespawnConnection = m_dispatcher.sink<NotifyPlayerRespawn>().connect<&PlayerService::OnNotifyPlayerRespawn>(this);
    m_gridCellChangeConnection = m_dispatcher.sink<GridCellChangeEvent>().connect<&PlayerService::OnGridCellChangeEvent>(this);
    m_cellChangeConnection = m_dispatcher.sink<CellChangeEvent>().connect<&PlayerService::OnCellChangeEvent>(this);
    m_playerDialogueConnection = m_dispatcher.sink<PlayerDialogueEvent>().connect<&PlayerService::OnPlayerDialogueEvent>(this);
    m_playerLevelConnection = m_dispatcher.sink<PlayerLevelEvent>().connect<&PlayerService::OnPlayerLevelEvent>(this);
    m_partyJoinedConnection = aDispatcher.sink<PartyJoinedEvent>().connect<&PlayerService::OnPartyJoinedEvent>(this);
    m_partyLeftConnection = aDispatcher.sink<PartyLeftEvent>().connect<&PlayerService::OnPartyLeftEvent>(this);
}

void PlayerService::OnUpdate(const UpdateEvent&) noexcept
{
    RunRespawnUpdates();
    RunPostDeathUpdates();
    RunDifficultyUpdates();
    RunLevelUpdates();
    RunBeastFormDetection();
}

void PlayerService::OnConnected(const ConnectedEvent& acEvent) noexcept
{
    // TODO: SkyrimTogether.esm
    TESGlobal* pKillMove = Cast<TESGlobal>(TESForm::GetById(0x100F19));
    pKillMove->f = 0.f;

    TESGlobal* pWorldEncountersEnabled = Cast<TESGlobal>(TESForm::GetById(0xB8EC1));
    pWorldEncountersEnabled->f = 0.f;
}

void PlayerService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    PlayerCharacter::Get()->SetDifficulty(m_previousDifficulty);
    m_serverDifficulty = m_previousDifficulty = 6;
    GameplayFormulas::SetDamagePercent(0, 0);
    MovingLimit::Set(0);

    ToggleDeathSystem(false);

    TESGlobal* pKillMove = Cast<TESGlobal>(TESForm::GetById(0x100F19));
    pKillMove->f = 1.f;

    // Restore to the default value (150 in skyrim, 175 in fallout 4)
    float* greetDistance = Settings::GetGreetDistance();
    *greetDistance = 150.f;

    TESGlobal* pWorldEncountersEnabled = Cast<TESGlobal>(TESForm::GetById(0xB8EC1));
    pWorldEncountersEnabled->f = 1.f;
}

void PlayerService::OnServerSettingsReceived(const ServerSettings& acSettings) noexcept
{
    m_previousDifficulty = *Settings::GetDifficulty();
    PlayerCharacter::Get()->SetDifficulty(acSettings.Difficulty);
    m_serverDifficulty = acSettings.Difficulty;
    GameplayFormulas::SetDamagePercent(acSettings.DamageDealtPercent, acSettings.DamageTakenPercent);
    MovingLimit::Set(acSettings.MovingCharacters);

    if (!acSettings.GreetingsEnabled)
    {
        float* greetDistance = Settings::GetGreetDistance();
        *greetDistance = 0.f;
    }

    ToggleDeathSystem(acSettings.DeathSystemEnabled);

    // Stays on after disconnecting: the shared world is loaded offline, and its loot is generated then
    GoldDrops::SetMultiplier(acSettings.GoldDropMultiplier);
}

void PlayerService::OnNotifyPlayerRespawn(const NotifyPlayerRespawn& acMessage) const noexcept
{
    PlayerCharacter::Get()->PayGold(acMessage.GoldLost);

    std::string message = fmt::format("You died and lost {} gold.", acMessage.GoldLost);
    Utils::ShowHudMessage(String(message));
}

void PlayerService::OnGridCellChangeEvent(const GridCellChangeEvent& acEvent) const noexcept
{
    uint32_t baseId = 0;
    uint32_t modId = 0;

    if (m_world.GetModSystem().GetServerModId(acEvent.WorldSpaceId, modId, baseId))
    {
        ShiftGridCellRequest request;
        request.WorldSpaceId = GameId(modId, baseId);
        request.PlayerCell = acEvent.PlayerCell;
        request.CenterCoords = acEvent.CenterCoords;
        request.Cells = acEvent.Cells;

        m_transport.Send(request);
    }
}

void PlayerService::OnCellChangeEvent(const CellChangeEvent& acEvent) const noexcept
{
    if (acEvent.WorldSpaceId)
    {
        EnterExteriorCellRequest message;
        message.CellId = acEvent.CellId;
        message.WorldSpaceId = acEvent.WorldSpaceId;
        message.CurrentCoords = acEvent.CurrentCoords;

        m_transport.Send(message);
    }
    else
    {
        EnterInteriorCellRequest message;
        message.CellId = acEvent.CellId;

        m_transport.Send(message);
    }
}

void PlayerService::OnPlayerDialogueEvent(const PlayerDialogueEvent& acEvent) const noexcept
{
    if (!m_transport.IsConnected())
        return;

    const auto& partyService = m_world.GetPartyService();
    if (!partyService.IsInParty())
        return;

    PlayerDialogueRequest request{};
    request.Text = acEvent.Text;

    m_transport.Send(request);
}

void PlayerService::OnPlayerLevelEvent(const PlayerLevelEvent& acEvent) const noexcept
{
    if (!m_transport.IsConnected())
        return;

    PlayerLevelRequest request{};
    request.NewLevel = PlayerCharacter::Get()->GetLevel();

    m_transport.Send(request);
}

void PlayerService::OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept
{
    // TODO: this can be done a bit prettier
    if (acEvent.IsLeader)
    {
        TESGlobal* pWorldEncountersEnabled = Cast<TESGlobal>(TESForm::GetById(0xB8EC1));
        pWorldEncountersEnabled->f = 1.f;
    }
}

void PlayerService::OnPartyLeftEvent(const PartyLeftEvent& acEvent) noexcept
{
    // TODO: this can be done a bit prettier
    if (World::Get().GetTransport().IsConnected())
    {
        TESGlobal* pWorldEncountersEnabled = Cast<TESGlobal>(TESForm::GetById(0xB8EC1));
        pWorldEncountersEnabled->f = 0.f;
    }
}

static std::chrono::steady_clock::time_point s_diedAt{};

void PlayerService::RunRespawnUpdates() noexcept
{
    if (!m_isDeathSystemEnabled)
        return;

    static bool s_startTimer = false;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    // Killed on the ground or in somebody's hands, the game doesn't always bring them to their knees: without any health they are dead all the same
    static std::chrono::steady_clock::time_point s_aliveAt{};
    static bool s_isLying = false;
    const float cHealth = pPlayer->GetActorValue(ActorValueInfo::kHealth);
    const bool cIsOut = pPlayer->actorState.IsBleedingOut();
    if (cIsOut || !s_startTimer)
        s_isLying = false;
    if (cHealth > 0.f || cIsOut || !pPlayer->GetNiNode() || !m_transport.IsConnected())
        s_aliveAt = std::chrono::steady_clock::now();
    else if (!s_startTimer && std::chrono::steady_clock::now() - s_aliveAt > 300ms)
    {
        s_isLying = true;
        spdlog::info("This player has no health left and isn't on their knees, knock state {}", pPlayer->actorState.GetKnockState());
    }
    if (s_isLying && s_startTimer && cHealth > pPlayer->GetActorPermanentValue(ActorValueInfo::kHealth) * 0.1f) // somebody healed them, what comes back by itself is less
        s_isLying = false;
    // A death stays a death until there's health again: a pose that is put on somebody who is down (the ropes of a prisoner) takes them
    // off their knees for a moment, and that must not start the wait over or call it off (failed test of 1/1: down for ten minutes)
    const bool cIsStillDown = s_startTimer && cHealth <= 0.f;
    if (!cIsOut && !s_isLying && !cIsStillDown)
    {
        m_cachedMainSpellId = pPlayer->magicItems[0] ? pPlayer->magicItems[0]->formID : 0;
        m_cachedSecondarySpellId = pPlayer->magicItems[1] ? pPlayer->magicItems[1]->formID : 0;
        m_cachedPowerId = pPlayer->equippedShout ? pPlayer->equippedShout->formID : 0;
        pPlayer->NoteWhereOutdoors();

        s_startTimer = false;
        return;
    }

    if (!s_startTimer)
    {
        s_startTimer = true;
        m_respawnDeadline = std::chrono::steady_clock::now() + 5s;
        FadeOutGame(true, true, 3.0f, true, 2.0f);
        spdlog::info("This player died at {:.0f} {:.0f} {:.0f}", pPlayer->position.x, pPlayer->position.y, pPlayer->position.z);

        // If a player dies not by its health reaching 0, getting it up from its bleedout state isn't possible
        // just by setting its health back to max. Therefore, put it to 0.
        if (pPlayer->GetActorValue(ActorValueInfo::kHealth) > 0.f)
            pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 0);

        pPlayer->PayCrimeGoldToAllFactions();
    }

    const auto cNow = std::chrono::steady_clock::now();
    if (cNow >= m_respawnDeadline)
    {
        pPlayer->RespawnPlayer();

        m_transport.Send(PlayerRespawnRequest());
        s_diedAt = std::chrono::steady_clock::now();
        spdlog::info("This player is back after a death, at {:.0f} {:.0f} {:.0f}", pPlayer->position.x, pPlayer->position.y, pPlayer->position.z);

        s_startTimer = false;

        auto* pEquipManager = EquipManager::Get();
        TESForm* pSpell = TESForm::GetById(m_cachedMainSpellId);
        if (pSpell)
            pEquipManager->EquipSpell(pPlayer, pSpell, 0);
        pSpell = TESForm::GetById(m_cachedSecondarySpellId);
        if (pSpell)
            pEquipManager->EquipSpell(pPlayer, pSpell, 1);
        pSpell = TESForm::GetById(m_cachedPowerId);
        if (pSpell)
            pEquipManager->EquipShout(pPlayer, pSpell);

        m_knockdownDeadline = std::chrono::steady_clock::now() + 1500ms;
        m_knockdownStart = true;
    }
}

// The bones of a player far from where the player is, for whatever reason: nobody sees them, not even themselves. In every
// game, for its own player and for the others, since each game has its own copy of the body.
static void BringBodiesBack() noexcept
{
    struct Away
    {
        std::chrono::steady_clock::time_point Since{};
        int Tries = 0;
    };
    static std::unordered_map<uint32_t, Away> s_away;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 500ms;

    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
    {
        s_away.clear();
        return;
    }

    static BSFixedString s_middle("NPC COM [COM ]");
    constexpr size_t kLocalPlace = 0x6C; // of a node, from the one above it
    constexpr float kTooFar = 250.f;
    const auto check = [&](Actor* apActor)
    {
        NiNode* pBody = apActor ? apActor->GetNiNode() : nullptr;
        const auto* pMiddle = pBody ? reinterpret_cast<const uint8_t*>(pBody->GetByName(s_middle)) : nullptr;
        if (!pMiddle || !apActor->currentProcess || apActor->IsDead() || apActor->actorState.IsBleedingOut())
            return;
        const auto* pPlace = reinterpret_cast<const float*>(pMiddle + kLocalPlace);
        const float cAway = std::hypot(pPlace[0], pPlace[1], pPlace[2]);
        if (!(cAway > kTooFar))
        {
            if (const auto cIt = s_away.find(apActor->formID); cIt != s_away.end())
            {
                if (cIt->second.Tries)
                    spdlog::info("The body of {:X} is back where they are, after {} tries", apActor->formID, cIt->second.Tries);
                s_away.erase(cIt);
            }
            return;
        }
        auto& away = s_away.try_emplace(apActor->formID, Away{cNow, 0}).first->second;
        const bool cIsOther = apActor != PlayerCharacter::Get();
        if (cNow - away.Since < (cIsOther ? 700ms : 2000ms) || away.Tries >= (cIsOther ? 6 : 3))
            return;
        ++away.Tries;
        if (cIsOther && away.Tries % 3 != 0) // another player's: their animations start over at their place, and nothing limp is left to be thrown about
        {
            away.Since = cNow + 800ms;
            spdlog::warn("The body of {:X} is {:.0f} away from where they are (state {}), their animations start over (try {})", apActor->formID, cAway, apActor->actorState.GetKnockState(), away.Tries);
            apActor->actorState.SetKnockState(0);
            if (apActor->animationGraphHolder.IsReady())
                apActor->animationGraphHolder.RevertAnimationGraphManager();
            return;
        }
        away.Since = cNow + 6s; // time to fall and get up
        spdlog::warn("The body of {:X} is {:.0f} away from where they are (state {}), bringing it back (try {})", apActor->formID, cAway, apActor->actorState.GetKnockState(), away.Tries);
        apActor->actorState.SetKnockState(0);
        apActor->currentProcess->KnockExplosion(apActor, &apActor->position, 0.f);
    };

    check(PlayerCharacter::Get());
    for (const auto view = World::Get().view<FormIdComponent, PlayerComponent>(); const auto entity : view)
    {
        if (auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id)); pActor && pActor != PlayerCharacter::Get())
            check(pActor);
    }
}

// Somebody who holds a walking key and doesn't move a step: an animation can keep them, after a death above all (14:02, 28/12: standing, all
// controls on, not one step for minutes). First the animation is let go, then a fall. Without a death shortly before it takes longer and there is no
// fall, since they may just walk against a wall.
static void FreeTheStuck() noexcept
{
    static std::chrono::steady_clock::time_point s_since{};
    static NiPoint3 s_place{};
    static int s_tries = 0;
    const auto cNow = std::chrono::steady_clock::now();
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const auto* pControls = PlayerControls::GetInstance();
    UI* pUI = UI::Get();
    constexpr uint32_t cParalysis = 53;
    const auto* pWalks = pControls ? reinterpret_cast<const float*>(&pControls->Data) : nullptr; // sideways and forward
    const bool cAble = pMe && pWalks && pMe->GetNiNode() && pMe->currentProcess && !pMe->IsDead() && !pMe->actorState.IsBleedingOut() && !pMe->actorState.IsKnockedDown() &&
                       !pMe->actorState.IsInFurniture() && !(pMe->GetActorValue(cParalysis) > 0.f) && !(pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")));
    if (!cAble || std::abs(pWalks[0]) + std::abs(pWalks[1]) < 0.3f)
    {
        s_since = cNow;
        if (pMe)
            s_place = pMe->position;
        return;
    }
    if (std::hypot(pMe->position.x - s_place.x, pMe->position.y - s_place.y, pMe->position.z - s_place.z) > 4.f)
    {
        s_since = cNow;
        s_place = pMe->position;
        s_tries = 0;
        return;
    }
    const bool cDied = s_diedAt.time_since_epoch().count() && cNow - s_diedAt < 10min;
    if (cNow - s_since < (cDied ? 2s : 6s) || s_tries >= (cDied ? 4 : 1))
        return;
    s_since = cNow;
    ++s_tries;
    static BSFixedString s_stand("IdleForceDefaultState");
    const bool cStands = pMe->SendAnimationEvent(&s_stand);
    const bool cFalls = cDied && s_tries > 1;
    if (cFalls)
        pMe->currentProcess->KnockExplosion(pMe, &pMe->position, 0.f);
    spdlog::warn("This player holds a walking key and doesn't move (try {}, died lately {}, state {:X} {:X}, controls on {}): animation let go {}, falls {}", s_tries, cDied, pMe->actorState.flags1, pMe->actorState.flags2,
                 BSInputEnableManager::IsMovementControlsEnabled(), cStands, cFalls);
}

// Doesn't seem to respawn quite yet
void PlayerService::RunPostDeathUpdates() noexcept
{
    // NoConsole: whoever may not type commands here doesn't keep a god mode from before either. The one after a death stays.
    if (!m_godmodeStart && m_transport.IsConnected() && !m_world.GetServerSettings().ConsoleCommandsAllowed && PlayerCharacter::IsGodMode())
    {
        PlayerCharacter::SetGodMode(false);
        spdlog::info("God mode turned off, this server doesn't allow it for this player");
    }

    if (!m_isDeathSystemEnabled)
        return;

    // If a player dies in ragdoll, it gets stuck.
    // This code ragdolls the player again upon respawning.
    // It also makes the player invincible for 10 seconds.
    const auto cNow = std::chrono::steady_clock::now();
    // A far town loads for a while: they are only thrown down and get up once it's there
    if (m_knockdownStart)
    {
        UI* pLoading = UI::Get();
        if (pLoading && pLoading->GetMenuOpen(BSFixedString("Loading Menu")))
            m_knockdownDeadline = cNow + 1500ms;
    }
    if (m_knockdownStart && cNow >= m_knockdownDeadline)
    {
        PlayerCharacter* pPlayer = PlayerCharacter::Get();

        PlayerCharacter::SetGodMode(true);
        m_godmodeStart = true;

        World::Get().ctx().at<GoreService>().TestCut(pPlayer->formID, 0, 0.f); // whole again first: with the head gone they don't get up
        pPlayer->currentProcess->KnockExplosion(pPlayer, &pPlayer->position, 0.f);

        FadeOutGame(false, true, 0.5f, true, 2.f);

        m_godmodeDeadline = std::chrono::steady_clock::now() + 10s;
        m_knockdownStart = false;
    }

    if (m_godmodeStart && cNow >= m_godmodeDeadline)
    {
        PlayerCharacter::SetGodMode(false);

        m_godmodeStart = false;
    }

    // Teleported while still on the ground: the place that loads never finishes getting up, and the game goes on taking the
    // player for knocked down, minutes later still (27/12). Thrown down once more, they get up the usual way.
    static std::chrono::steady_clock::time_point s_downSince{};
    static int s_tries = 0;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    constexpr uint32_t cParalysis = 53;
    UI* pUI = UI::Get();
    if (!pMe || !pMe->GetNiNode() || !pMe->currentProcess || pMe->IsDead() || pMe->actorState.IsBleedingOut() || m_knockdownStart || !pMe->actorState.IsKnockedDown() || pMe->GetActorValue(cParalysis) > 0.f ||
        (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu"))))
    {
        if (pMe && !pMe->actorState.IsKnockedDown())
            s_tries = 0;
        s_downSince = cNow;
    }
    else if (cNow - s_downSince > 15s && s_tries < 3)
    {
        ++s_tries;
        s_downSince = cNow;
        // On their feet and only counted as down: that goes away by itself no more, and a new fall doesn't start either (05:40, 27/12)
        static BSFixedString s_head("NPC Head [Head]"), s_hips("NPC Pelvis [Pelv]");
        constexpr size_t kWorldHeight = 0xA8; // of a node
        const auto* pHead = reinterpret_cast<const uint8_t*>(pMe->GetNiNode()->GetByName(s_head));
        const auto* pHips = reinterpret_cast<const uint8_t*>(pMe->GetNiNode()->GetByName(s_hips));
        const float cHeight = pHead && pHips ? *reinterpret_cast<const float*>(pHead + kWorldHeight) - *reinterpret_cast<const float*>(pHips + kWorldHeight) : 0.f;
        const bool cStands = cHeight > 35.f;
        spdlog::info("This player has been on the ground for 15 seconds (state {}, head {:.0f} above the hips), {} (try {})", pMe->actorState.GetKnockState(), cHeight, cStands ? "stands already, falling once more" : "getting up again", s_tries);
        World::Get().ctx().at<GoreService>().TestCut(pMe->formID, 0, 0.f); // whole again first: with the head gone they don't get up
        pMe->actorState.SetKnockState(0);
        // Also those who stand: only the count would be gone, while the bones stay tied to the spot of the fall. Every door
        // then leaves the body behind, and it glides back for minutes (11:00, 27/12). A real fall lets go of them.
        pMe->currentProcess->KnockExplosion(pMe, &pMe->position, 0.f);
    }
    BringBodiesBack();
    FreeTheStuck();
}

void PlayerService::RunDifficultyUpdates() const noexcept
{
    if (!m_transport.IsConnected())
        return;

    PlayerCharacter::Get()->SetDifficulty(m_serverDifficulty);
}

void PlayerService::RunLevelUpdates() const noexcept
{
    // The LevelUp hook is kinda weird, so ehh, just check periodically, doesn't really cost anything.

    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 1000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    static uint16_t oldLevel = PlayerCharacter::Get()->GetLevel();

    uint16_t newLevel = PlayerCharacter::Get()->GetLevel();
    if (newLevel != oldLevel)
    {
        PlayerLevelRequest request{};
        request.NewLevel = newLevel;

        m_transport.Send(request);

        oldLevel = newLevel;
    }
}

void PlayerService::RunBeastFormDetection() const noexcept
{
    static uint32_t lastRaceFormID = 0;
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 250ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer->race)
        return;

    if (pPlayer->race->formID == lastRaceFormID)
        return;

    if (pPlayer->race->formID == 0x200283A || pPlayer->race->formID == 0xCDD84)
        m_world.GetDispatcher().trigger(BeastFormChangeEvent());

    lastRaceFormID = pPlayer->race->formID;
}

void PlayerService::ToggleDeathSystem(bool aSet) noexcept
{
    m_isDeathSystemEnabled = aSet;

    PlayerCharacter::Get()->SetPlayerRespawnMode(aSet);
}
