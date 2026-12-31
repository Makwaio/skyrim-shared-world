#pragma once

#include <TiltedCore/Stl.hpp>
#include <Messages/Message.h>
#include <MetaMessage.h>

#include <Messages/AuthenticationResponse.h>
#include <Messages/AssignCharacterResponse.h>
#include <Messages/ServerReferencesMoveRequest.h>
#include <Messages/ServerTimeSettings.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/NotifyFactionsChanges.h>
#include <Messages/NotifyRemoveCharacter.h>
#include <Messages/NotifyQuestUpdate.h>
#include <Messages/NotifyPlayerList.h>
#include <Messages/NotifyPartyInfo.h>
#include <Messages/NotifyPartyInvite.h>
#include <Messages/NotifyPartyJoined.h>
#include <Messages/NotifyPartyLeft.h>
#include <Messages/NotifyActorValueChanges.h>
#include <Messages/NotifyActorMaxValueChanges.h>
#include <Messages/NotifyHealthChangeBroadcast.h>
#include <Messages/NotifyActivate.h>
#include <Messages/NotifyLockChange.h>
#include <Messages/AssignObjectsResponse.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/NotifyOwnershipTransfer.h>
#include <Messages/NotifyObjectInventoryChanges.h>
#include <Messages/NotifySpellCast.h>
#include <Messages/NotifyInterruptCast.h>
#include <Messages/NotifyAddTarget.h>
#include <Messages/NotifyRemoveSpell.h>
#include <Messages/NotifyProjectileLaunch.h>
#include <Messages/NotifyScriptAnimation.h>
#include <Messages/NotifyDrawWeapon.h>
#include <Messages/NotifyMount.h>
#include <Messages/NotifyNewPackage.h>
#include <Messages/NotifyRespawn.h>
#include <Messages/NotifySyncExperience.h>
#include <Messages/NotifyEquipmentChanges.h>
#include <Messages/NotifyInventorySnapshot.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/TeleportCommandResponse.h>
#include <Messages/StringCacheUpdate.h>
#include <Messages/NotifyPlayerRespawn.h>
#include <Messages/NotifyDialogue.h>
#include <Messages/NotifySubtitle.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifyVoiceText.h>
#include <Messages/NotifyNpcVoice.h>
#include <Messages/NotifyNpcsAway.h>
#include <Messages/NotifyJoint.h>
#include <Messages/NotifyDragonborn.h>
#include <Messages/NotifyLetter.h>
#include <Messages/NotifyHome.h>
#include <Messages/NotifyBlessing.h>
#include <Messages/NotifyStep.h>
#include <Messages/NotifyBattle.h>
#include <Messages/NotifyAround.h>
#include <Messages/NotifyBrawl.h>
#include <Messages/NotifyTakedown.h>
#include <Messages/NotifyPlayerDialogue.h>
#include <Messages/NotifyActorTeleport.h>
#include <Messages/NotifyPlayerLeft.h>
#include <Messages/NotifyPlayerJoined.h>
#include <Messages/NotifyPlayerLevel.h>
#include <Messages/NotifyPlayerCellChanged.h>
#include <Messages/NotifyTeleport.h>
#include <Messages/NotifyPlayerHealthUpdate.h>
#include <Messages/NotifySettingsChange.h>
#include <Messages/NotifyWeatherChange.h>
#include <Messages/NotifySetWaypoint.h>
#include <Messages/NotifyRemoveWaypoint.h>
#include <Messages/NotifySetTimeResult.h>
#include <Messages/NotifyActionEvents.h>
#include <Messages/NotifyTimeSkip.h>
#include <Messages/NotifyWorldChunk.h>
#include <Messages/NotifyWorldSaveRequest.h>
#include <Messages/NotifyCharacterData.h>
#include <Messages/NotifyAccountStatus.h>
#include <Messages/NotifyQuestRewards.h>
#include <Messages/NotifyMapUpdate.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/NotifyActorsKilled.h>
#include <Messages/NotifyTradeItem.h>
#include <Messages/NotifyWorldMarks.h>
#include <Messages/NotifyWorldDrops.h>
#include <Messages/NotifyQuestState.h>
#include <Messages/NotifyUpdateChunk.h>
#include <Messages/NotifyModPackChunk.h>
#include <Messages/NotifyModEffect.h>
#include <Messages/NotifyDodge.h>
#include <Messages/NotifyGates.h>
#include <Messages/NotifyRuins.h>
#include <Messages/NotifyShackles.h>
#include <Messages/NotifyCaptivity.h>
#include <Messages/NotifySpecial.h>
#include <Messages/NotifyHands.h>
#include <Messages/NotifySquad.h>
#include <Messages/NotifySight.h>
#include <Messages/NotifyOutposts.h>
#include <Messages/NotifyShadows.h>
#include <Messages/NotifyCut.h>
#include <Messages/NotifyExecution.h>
#include <Messages/NotifyWorldAreas.h>

using TiltedPhoques::UniquePtr;

struct ServerMessageFactory
{
    UniquePtr<ServerMessage> Extract(TiltedPhoques::Buffer::Reader& aReader) const noexcept;

    template <class T> static auto Visit(T&& func)
    {
        auto s_visitor = CreateMessageVisitor<
            AuthenticationResponse, AssignCharacterResponse, ServerReferencesMoveRequest, ServerTimeSettings, CharacterSpawnRequest, NotifyInventoryChanges, NotifyInventorySnapshot, StringCacheUpdate, NotifyFactionsChanges, NotifyRemoveCharacter, NotifyQuestUpdate, NotifyPlayerList, NotifyPartyInfo, NotifyPartyInvite,
            NotifyActorValueChanges, NotifyPartyJoined, NotifyPartyLeft, NotifyActorMaxValueChanges, NotifyHealthChangeBroadcast, NotifyActivate, NotifyLockChange, AssignObjectsResponse, NotifyDeathStateChange, NotifyOwnershipTransfer, NotifyObjectInventoryChanges, NotifySpellCast,
            NotifyProjectileLaunch, NotifyInterruptCast, NotifyAddTarget, NotifyScriptAnimation, NotifyDrawWeapon, NotifyMount, NotifyNewPackage, NotifyRespawn, NotifySyncExperience, NotifyEquipmentChanges, NotifyChatMessageBroadcast, TeleportCommandResponse, NotifyPlayerRespawn, NotifyDialogue,
            NotifySubtitle, NotifyPlayerDialogue, NotifyActorTeleport, NotifyPlayerLeft, NotifyPlayerJoined, NotifyDialogue, NotifySubtitle, NotifyPlayerDialogue, NotifyPlayerLevel, NotifyPlayerCellChanged, NotifyTeleport, NotifyPlayerHealthUpdate, NotifySettingsChange,
            NotifyWeatherChange, NotifySetWaypoint, NotifyRemoveWaypoint, NotifySetTimeResult, NotifyRemoveSpell, NotifyActionEvents, NotifyTimeSkip, NotifyWorldChunk, NotifyWorldSaveRequest, NotifyCharacterData, NotifyAccountStatus, NotifyQuestRewards, NotifyMapUpdate, NotifySpawnEnemies, NotifyActorsKilled, NotifyTradeItem, NotifyWorldMarks, NotifyWorldDrops, NotifyQuestState, NotifyUpdateChunk, NotifyWorldAreas, NotifyModPackChunk, NotifyModEffect, NotifyDodge, NotifyGates, NotifyRuins, NotifyShackles, NotifyCaptivity, NotifySpecial, NotifyCut, NotifyExecution, NotifyHands, NotifyNpcTalk, NotifyVoiceText, NotifyNpcVoice, NotifyNpcsAway, NotifyJoint, NotifyDragonborn, NotifyLetter, NotifyHome, NotifyStep, NotifyBlessing, NotifyBattle, NotifyAround, NotifyBrawl, NotifyTakedown, NotifySight, NotifyOutposts, NotifyShadows, NotifySquad>;

        return s_visitor(std::forward<T>(func));
    }
};
