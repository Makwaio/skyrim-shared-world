#pragma once

#include <Messages/Message.h>
#include <MetaMessage.h>

#include <Messages/AuthenticationRequest.h>
#include <Messages/AssignCharacterRequest.h>
#include <Messages/ClientReferencesMoveRequest.h>
#include <Messages/EnterInteriorCellRequest.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/RequestFactionsChanges.h>
#include <Messages/RequestQuestUpdate.h>
#include <Messages/PartyInviteRequest.h>
#include <Messages/PartyAcceptInviteRequest.h>
#include <Messages/PartyLeaveRequest.h>
#include <Messages/PartyCreateRequest.h>
#include <Messages/PartyChangeLeaderRequest.h>
#include <Messages/PartyKickRequest.h>
#include <Messages/PartyInviteRequest.h>
#include <Messages/RequestActorValueChanges.h>
#include <Messages/RequestActorMaxValueChanges.h>
#include <Messages/RequestHealthChangeBroadcast.h>
#include <Messages/ActivateRequest.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/AssignObjectsRequest.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/ShiftGridCellRequest.h>
#include <Messages/RequestOwnershipTransfer.h>
#include <Messages/EnterExteriorCellRequest.h>
#include <Messages/RequestOwnershipClaim.h>
#include <Messages/RequestObjectInventoryChanges.h>
#include <Messages/SpellCastRequest.h>
#include <Messages/InterruptCastRequest.h>
#include <Messages/AddTargetRequest.h>
#include <Messages/RemoveSpellRequest.h>
#include <Messages/ProjectileLaunchRequest.h>
#include <Messages/ScriptAnimationRequest.h>
#include <Messages/DrawWeaponRequest.h>
#include <Messages/MountRequest.h>
#include <Messages/NewPackageRequest.h>
#include <Messages/RequestRespawn.h>
#include <Messages/SyncExperienceRequest.h>
#include <Messages/RequestEquipmentChanges.h>
#include <Messages/RequestInventorySnapshot.h>
#include <Messages/SendChatMessageRequest.h>
#include <Messages/TeleportCommandRequest.h>
#include <Messages/SetTimeCommandRequest.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/RequestTimeSkip.h>
#include <Messages/RequestWorldChunk.h>
#include <Messages/RequestCharacterSave.h>
#include <Messages/RequestQuestRewards.h>
#include <Messages/RequestMapUpdate.h>
#include <Messages/RequestTradeItem.h>
#include <Messages/RequestWorldMarks.h>
#include <Messages/RequestWorldDrops.h>
#include <Messages/RequestQuestState.h>
#include <Messages/RequestWorldAreas.h>
#include <Messages/RequestModPack.h>
#include <Messages/RequestModEffect.h>
#include <Messages/RequestDodge.h>
#include <Messages/RequestGate.h>
#include <Messages/RequestRuinHit.h>
#include <Messages/RequestShackle.h>
#include <Messages/RequestCaptivity.h>
#include <Messages/RequestSpecial.h>
#include <Messages/RequestHands.h>
#include <Messages/RequestCut.h>
#include <Messages/RequestExecution.h>
#include <Messages/RequestJoint.h>
#include <Messages/RequestSoul.h>
#include <Messages/RequestBattle.h>
#include <Messages/RequestGamePause.h>
#include <Messages/RequestAround.h>
#include <Messages/RequestBrawl.h>
#include <Messages/RequestTakedown.h>
#include <Messages/PlayerRespawnRequest.h>
#include <Messages/DialogueRequest.h>
#include <Messages/SubtitleRequest.h>
#include <Messages/RequestNpcTalk.h>
#include <Messages/RequestVoice.h>
#include <Messages/PlayerDialogueRequest.h>
#include <Messages/PlayerLevelRequest.h>
#include <Messages/TeleportRequest.h>
#include <Messages/RequestPlayerHealthUpdate.h>
#include <Messages/RequestWeatherChange.h>
#include <Messages/RequestCurrentWeather.h>
#include <Messages/RequestSetWaypoint.h>
#include <Messages/RequestRemoveWaypoint.h>
#include <Messages/RequestSquad.h>
#include <Messages/RequestSight.h>

using TiltedPhoques::UniquePtr;

struct ClientMessageFactory
{
    UniquePtr<ClientMessage> Extract(TiltedPhoques::Buffer::Reader& aReader) const noexcept;

    template <class T> static auto Visit(T&& func)
    {
        auto s_visitor = CreateMessageVisitor<
            AuthenticationRequest, AssignCharacterRequest, ClientReferencesMoveRequest, EnterInteriorCellRequest, RequestInventoryChanges, RequestInventorySnapshot, RequestFactionsChanges, RequestQuestUpdate, PartyInviteRequest, PartyAcceptInviteRequest, PartyLeaveRequest, PartyCreateRequest,
            PartyChangeLeaderRequest, PartyKickRequest, RequestActorValueChanges, RequestActorMaxValueChanges, EnterExteriorCellRequest, RequestHealthChangeBroadcast, ActivateRequest, LockChangeRequest, AssignObjectsRequest, RequestDeathStateChange, ShiftGridCellRequest,
            RequestOwnershipTransfer, RequestOwnershipClaim, RequestObjectInventoryChanges, SpellCastRequest, ProjectileLaunchRequest, InterruptCastRequest, AddTargetRequest, ScriptAnimationRequest, DrawWeaponRequest, MountRequest, NewPackageRequest, RequestRespawn, SyncExperienceRequest,
            RequestEquipmentChanges, SendChatMessageRequest, TeleportCommandRequest, PlayerRespawnRequest, DialogueRequest, SubtitleRequest, PlayerDialogueRequest, PlayerLevelRequest, TeleportRequest, RequestPlayerHealthUpdate, RequestWeatherChange, RequestCurrentWeather, RequestSetWaypoint,
            RequestRemoveWaypoint, RemoveSpellRequest, SetTimeCommandRequest, RequestActionEvents, RequestTimeSkip, RequestWorldChunk, RequestCharacterSave, RequestQuestRewards, RequestMapUpdate, RequestTradeItem, RequestWorldMarks, RequestWorldDrops, RequestQuestState, RequestWorldAreas, RequestModPack, RequestModEffect, RequestDodge, RequestGate, RequestRuinHit, RequestShackle, RequestCaptivity, RequestSpecial, RequestCut, RequestExecution, RequestHands, RequestNpcTalk, RequestVoice, RequestJoint, RequestSoul, RequestBattle, RequestGamePause, RequestAround, RequestBrawl, RequestTakedown, RequestSight, RequestSquad>;

        return s_visitor(std::forward<T>(func));
    }
};
