#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <limits>
#include <optional>
#include <sstream>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "StringCache.h"
#include "Messages/StringCacheUpdate.h"

#include <catch2/catch.hpp>

#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <Structs/CityFloors.h>
#include <Structs/Vector2_NetQuantize.h>

#include <TiltedCore/Math.hpp>
#include <TiltedCore/Platform.hpp>

using namespace TiltedPhoques;

TEST_CASE("Encoding factory", "[encoding.factory]")
{
    Buffer buff(1000);

    {
        AuthenticationRequest request;
        request.Token = "TesSt";

        Buffer::Writer writer(&buff);
        request.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ClientMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == request.GetOpcode());

        auto pRequest = CastUnique<AuthenticationRequest>(std::move(pMessage));
        REQUIRE(pRequest->Token == request.Token);
    }

    {
        PartyAcceptInviteRequest request;
        request.InviterId = 123456;

        Buffer::Writer writer(&buff);
        request.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ClientMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == request.GetOpcode());

        auto pRequest = CastUnique<PartyAcceptInviteRequest>(std::move(pMessage));
        REQUIRE(pRequest->InviterId == request.InviterId);
    }
}

TEST_CASE("Static structures", "[encoding.static]")
{
    GIVEN("GameId")
    {
        GameId sendObjects, recvObjects;
        sendObjects.ModId = 1456987;
        sendObjects.BaseId = 0x789654;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }

    GIVEN("Vector3_NetQuantize")
    {
        Vector3_NetQuantize sendObjects, recvObjects;
        sendObjects.x = 142.56f;
        sendObjects.y = 45687.7f;
        sendObjects.z = -142.56f;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }

    GIVEN("Vector2_NetQuantize")
    {
        Vector2_NetQuantize sendObjects, recvObjects;
        sendObjects.x = 1000.89f;
        sendObjects.y = -485632.75f;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }

    GIVEN("Rotator2_NetQuantize")
    {
        Rotator2_NetQuantize sendObjects, recvObjects;
        sendObjects.x = 1.89f;
        sendObjects.y = TiltedPhoques::Pi * 2.0f;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }

    GIVEN("Rotator2_NetQuantize needing wrap")
    {
        // This test is a bit dangerous as floating errors can lead to sendObjects != recvObjects but the difference is minuscule so we don't care abut such cases
        Rotator2_NetQuantize sendObjects, recvObjects;
        sendObjects.x = -1.87f;
        sendObjects.y = static_cast<float>(TiltedPhoques::Pi) * 18.0f + 3.6f;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendObjects.Serialize(writer);

            Buffer::Reader reader(&buff);
            recvObjects.Deserialize(reader);

            REQUIRE(sendObjects == recvObjects);
        }
    }
}

TEST_CASE("Differential structures", "[encoding.differential]")
{
    GIVEN("Full ActionEvent")
    {
        ActionEvent sendAction, recvAction;

        sendAction.ActionId = 42;
        sendAction.State1 = 6547;
        sendAction.Tick = 48;
        sendAction.ActorId = 12345678;
        sendAction.EventName = "test";
        sendAction.IdleId = 87964;
        sendAction.State2 = 8963;
        sendAction.TargetEventName = "toast";
        sendAction.TargetId = 963741;
        sendAction.Type = 4;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.GenerateDifferential(recvAction, writer);

            Buffer::Reader reader(&buff);
            recvAction.ApplyDifferential(reader);

            REQUIRE(sendAction == recvAction);
        }

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.EventName = "Plot twist !";

            sendAction.GenerateDifferential(recvAction, writer);

            Buffer::Reader reader(&buff);
            recvAction.ApplyDifferential(reader);

            REQUIRE(sendAction == recvAction);
        }
    }

    GIVEN("A single cached event name")
    {
        ActionEvent sendAction, recvAction;

        TP_UNUSED(StringCache::Get().Add("test"))

        sendAction.ActionId = 42;
        sendAction.State1 = 6547;
        sendAction.Tick = 48;
        sendAction.ActorId = 12345678;
        sendAction.EventName = "test";
        sendAction.IdleId = 87964;
        sendAction.State2 = 8963;
        sendAction.TargetEventName = "toast";
        sendAction.TargetId = 963741;
        sendAction.Type = 4;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.GenerateDifferential(recvAction, writer);

            Buffer::Reader reader(&buff);
            recvAction.ApplyDifferential(reader);

            REQUIRE(sendAction == recvAction);
        }

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.EventName = "Plot twist !";

            sendAction.GenerateDifferential(recvAction, writer);

            Buffer::Reader reader(&buff);
            recvAction.ApplyDifferential(reader);

            REQUIRE(sendAction == recvAction);
        }
    }

    GIVEN("Full Mods")
    {
        Mods sendMods, recvMods;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);

        sendMods.ModList.push_back({"Hello", 42});
        sendMods.ModList.push_back({"Hi", 14});
        sendMods.ModList.push_back({"Test", 8});
        sendMods.ModList.push_back({"Toast", 49});

        sendMods.Serialize(writer);

        Buffer::Reader reader(&buff);
        recvMods.Deserialize(reader);

        REQUIRE(sendMods == recvMods);
    }

    GIVEN("AnimationVariables")
    {
        AnimationVariables vars, recvVars;
 
        vars.Booleans.resize(76);
        String testString("\xDE\xAD\xBE\xEF"
                          "\xDE\xAD\xBE\xEF\x76\xB");
        vars.String_to_VectorBool(testString, vars.Booleans);

        vars.Floats.push_back(1.f);
        vars.Floats.push_back(7.f);
        vars.Floats.push_back(12.f);
        vars.Floats.push_back(0.f);
        vars.Floats.push_back(145.f);
        vars.Floats.push_back(100.f);
        vars.Floats.push_back(-1.f);

        vars.Integers.push_back(0);
        vars.Integers.push_back(12000);
        vars.Integers.push_back(06);
        vars.Integers.push_back(7778);
        vars.Integers.push_back(41104539);

        Buffer buff(1000);
        {
            Buffer::Writer writer(&buff);

            vars.GenerateDiff(recvVars, writer);

            Buffer::Reader reader(&buff);
            recvVars.ApplyDiff(reader);

            REQUIRE(vars.Booleans == recvVars.Booleans);
            REQUIRE(vars.Floats == recvVars.Floats);
            REQUIRE(vars.Integers == recvVars.Integers);
        }

        vars.Booleans.resize(33);
        vars.Booleans[16] = false;
        vars.Booleans[17] = false;
        vars.Booleans[18] = false;
        vars.Booleans[19] = false;
        vars.Floats[3] = 42.f;
        vars.Integers[0] = 18;
        vars.Integers[3] = 0;

        {
            Buffer::Writer writer(&buff);

            vars.GenerateDiff(recvVars, writer);

            Buffer::Reader reader(&buff);
            recvVars.ApplyDiff(reader);

            REQUIRE(vars.Booleans == recvVars.Booleans);
            REQUIRE(vars.Floats == recvVars.Floats);
            REQUIRE(vars.Integers == recvVars.Integers);
        }
    }
}

TEST_CASE("Packets", "[encoding.packets]")
{
    SECTION("AuthenticationRequest")
    {
        Buffer buff(1000);

        AuthenticationRequest sendMessage, recvMessage;
        sendMessage.Token = "TesSt";
        sendMessage.UserMods.ModList.push_back({"Hello", 42});
        sendMessage.UserMods.ModList.push_back({"Hi", 14});
        sendMessage.UserMods.ModList.push_back({"Test", 8});
        sendMessage.UserMods.ModList.push_back({"Toast", 49});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("RequestQuestRewards")
    {
        Buffer buff(1000);

        RequestQuestRewards sendMessage, recvMessage;
        QuestReward claw{};
        claw.RewardKind = QuestReward::kQuestItem;
        claw.Quest = GameId(0, 0x39645);
        claw.Stage = 7;
        claw.Form = GameId(0, 0x39647);
        claw.QuestName = "The Golden Claw";
        sendMessage.Found.push_back(claw);
        sendMessage.Received.push_back(16);

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
        REQUIRE(recvMessage.Found[0].RewardKind == QuestReward::kQuestItem);
    }

    SECTION("RequestMapUpdate")
    {
        Buffer buff(1000);

        RequestMapUpdate sendMessage, recvMessage;
        sendMessage.Found.push_back({GameId(0, 0x17731), true});
        sendMessage.Found.push_back({GameId(4, 0x1A4E2), false});
        sendMessage.HasPosition = true;
        sendMessage.MapWorld = GameId(0, 0x3C);
        sendMessage.Position.x = -110592.f;
        sendMessage.Position.y = 129433.f;
        sendMessage.Position.z = -4096.f;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
        REQUIRE(std::abs(recvMessage.Position.x + 110592.f) < 2.f);
        REQUIRE(std::abs(recvMessage.Position.y - 129433.f) < 2.f);
    }

    SECTION("NotifySpawnEnemies")
    {
        Buffer buff(1000);

        NotifySpawnEnemies sendMessage, recvMessage;
        sendMessage.Tag = GameId(0xFFFFFFF0, 77);
        sendMessage.WorldSpaceId = GameId(0, 0x3C);
        sendMessage.Position.x = -20480.f;
        sendMessage.Position.y = 5000.f;
        sendMessage.Position.z = -300.f;
        sendMessage.WaitForCombat = true;
        sendMessage.Members.push_back({GameId(0, 0x3053F), 2, true});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyBattle")
    {
        Buffer buff(1000);

        NotifyBattle sendMessage, recvMessage;
        sendMessage.State = 2;
        sendMessage.Side = 1;
        sendMessage.AreWeAttacking = true;
        sendMessage.IsHost = true;
        sendMessage.CityWorld = GameId(0, 0x1A26F);
        sendMessage.Attackers = 500;
        sendMessage.AttackersLeft = 499;
        sendMessage.Defenders = 30;
        sendMessage.DefendersLeft = 1;
        sendMessage.Seconds = 3599;
        sendMessage.Gold = 5550;
        for (uint8_t i = 0; i < 37; ++i)
            sendMessage.People.push_back(i % 5);
        sendMessage.CanChildrenDie = true;
        sendMessage.From = 7;
        sendMessage.Hold = 100;
        sendMessage.Volunteers.push_back({GameId(0, 0x1A67E), GameId(0, 0x13989)});
        sendMessage.Armies.push_back({9, NotifyBattle::Army::kEnemies, 14, 0, 50, {}});
        sendMessage.Armies.push_back({3, NotifyBattle::Army::kPatrolToo, 0, 4, 2, {17, 0x12345}});
        sendMessage.Captives.push_back({0x12346, true});
        sendMessage.Captives.push_back({18, false});
        for (uint8_t i = 0; i < 9; ++i)
            sendMessage.Owners.push_back(i % 4);
        sendMessage.Contested = 0x81;
        sendMessage.Threats.push_back({8, 12, 86400});
        for (uint8_t i = 0; i < 78; ++i)
            sendMessage.Relations.push_back(i % 3);
        sendMessage.CityWorth.push_back({105, 7, 1260, 9, 20, 20});
        sendMessage.SideWorth.push_back({250, 0, 3000, 24, 61, 90});
        sendMessage.Treasury.push_back(1234567);

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("RequestGamePause")
    {
        Buffer buff(8000);

        RequestGamePause sendMessage, recvMessage;
        sendMessage.IsPaused = true;
        for (uint32_t i = 0; i < 40; ++i)
            sendMessage.Idle.push_back(i << 20 | 0x21);

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }
    SECTION("MountRequest")
    {
        Buffer buff(1000);

        MountRequest sendMessage, recvMessage;
        sendMessage.Kind = MountRequest::kRides;
        sendMessage.RiderId = 0x100012;
        sendMessage.RiderOwnershipEpoch = 3;
        sendMessage.MountId = 0x100013;
        sendMessage.MountOwnershipEpoch = 1;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }


    SECTION("NotifyMount")
    {
        Buffer buff(1000);

        NotifyMount sendMessage, recvMessage;
        sendMessage.Kind = MountRequest::kGotOff;
        sendMessage.RiderId = 0x100012;
        sendMessage.MountId = 0x100013;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }
    SECTION("RequestDodge")
    {
        Buffer buff(1000);

        RequestDodge sendMessage, recvMessage;
        sendMessage.ActorId = 0x54321;
        sendMessage.Where = RequestDodge::kBack;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("RequestExecution")
    {
        Buffer buff(1000);

        RequestExecution sendMessage, recvMessage;
        sendMessage.Kind = RequestExecution::kTest;
        sendMessage.City = 8;
        sendMessage.Who = 0x12345678;
        sendMessage.By = 77;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyExecution")
    {
        Buffer buff(1000);

        NotifyExecution sendMessage, recvMessage;
        sendMessage.Blocks = 0x1FF;
        sendMessage.Shows.push_back({4, NotifyExecution::kChop, 1136, 0x12345678, 12, 0, {1, 0, 0xFFFFFFF0, 5}, {{7, 0}, {0xFFFFFFF1, 1}}, {{9, NotifyExecution::kBlocks}}, 600});
        sendMessage.Shows.push_back({});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("RequestCut")
    {
        Buffer buff(1000);

        RequestCut sendMessage, recvMessage;
        sendMessage.ActorId = 123456;
        sendMessage.ById = 77;
        sendMessage.Weapon = 4;
        sendMessage.IsPower = true;
        sendMessage.Parts = 0x3FF;
        sendMessage.Armor = 612;
        sendMessage.Height = 93;
        sendMessage.Side = 2;
        sendMessage.Way = 200;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyCut")
    {
        Buffer buff(1000);

        NotifyCut sendMessage, recvMessage;
        sendMessage.ActorId = 123456;
        sendMessage.Parts = 0x201;
        sendMessage.IsOld = true;
        sendMessage.Way = 200;
        sendMessage.Force = 255;
        sendMessage.Seed = 0xF2345678;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("RequestSpecial")
    {
        Buffer buff(1000);

        RequestSpecial sendMessage, recvMessage;
        sendMessage.Kind = RequestSpecial::kLanded;
        sendMessage.Move = 8;
        sendMessage.Blow = 3;
        sendMessage.ById = 77;
        sendMessage.TargetId = 123456;
        sendMessage.Amount = 640;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifySpecial")
    {
        Buffer buff(1000);

        NotifySpecial sendMessage, recvMessage;
        sendMessage.Kind = NotifySpecial::kFreeze;
        sendMessage.Move = 3;
        sendMessage.Blow = 1;
        sendMessage.ById = 77;
        sendMessage.TargetId = 123456;
        sendMessage.Amount = 30;
        sendMessage.More = 15;
        sendMessage.Ms = 10000;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyDodge")
    {
        Buffer buff(1000);

        NotifyDodge sendMessage, recvMessage;
        sendMessage.ActorId = 0x12345;
        sendMessage.Where = RequestDodge::kRight;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifySettingsChange")
    {
        Buffer buff(1000);

        NotifySettingsChange sendMessage, recvMessage;
        sendMessage.Settings.GoldDropMultiplier = 3;
        sendMessage.Settings.QuickCastEnabled = true;
        sendMessage.Settings.NpcJumpAttackEnabled = true;
        sendMessage.Settings.NpcArmsByDistanceEnabled = true;
        sendMessage.Settings.DoubleJumpEnabled = true;
        sendMessage.Settings.MovingCharacters = 256;
        sendMessage.Settings.SpecialEnergyPerMinute = 20;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage.Settings == recvMessage.Settings);
        REQUIRE(recvMessage.Settings.QuickCastEnabled);
        REQUIRE(!recvMessage.Settings.DodgeEnabled);
        REQUIRE(!recvMessage.Settings.NpcDodgeEnabled);
        REQUIRE(recvMessage.Settings.NpcJumpAttackEnabled);
        REQUIRE(recvMessage.Settings.NpcArmsByDistanceEnabled);
        REQUIRE(recvMessage.Settings.DoubleJumpEnabled);
        REQUIRE(recvMessage.Settings.MovingCharacters == 256);
        REQUIRE(recvMessage.Settings.SpecialEnergyPerMinute == 20);
    }
    SECTION("RequestBattle")
    {
        Buffer buff(1000);

        RequestBattle sendMessage, recvMessage;
        sendMessage.City = 3;
        sendMessage.Frames = 58;
        sendMessage.CityWorld = GameId(0, 0x3C);

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyWorldMarks")
    {
        Buffer buff(1000);

        NotifyWorldMarks sendMessage, recvMessage;
        sendMessage.Marks.push_back({GameId(0, 0xD1EF4), WorldMark::kTaken, true, false});
        sendMessage.Marks.push_back({GameId(4, 0x13482), WorldMark::kOpen, false, true});
        sendMessage.Marks.push_back({GameId(0, 0xB71B1), WorldMark::kRolled, false, true, 0, GameId(0, 0x3EADD)});
        sendMessage.Marks.push_back({GameId(0, 0xFE3B3), WorldMark::kTaken, false, true});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyQuestState")
    {
        Buffer buff(1000);

        NotifyQuestState sendMessage, recvMessage;
        sendMessage.State.Id = GameId(0, 0x46EF2);
        sendMessage.State.QuestType = 1;
        sendMessage.State.Running = true;
        sendMessage.State.Stages = {10, 30, 200};
        sendMessage.State.Objectives.push_back({10, 3});
        sendMessage.State.Objectives.push_back({400, 1});
        sendMessage.State.Roles.push_back({33, GameId(0, 0x1B136)});
        sendMessage.State.Journal = {10, 200, 30};
        sendMessage.JournalOnly = true;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("RequestQuestUpdate")
    {
        Buffer buff(1000);

        RequestQuestUpdate sendMessage, recvMessage;
        sendMessage.Id = GameId(0, 0x4E4E1);
        sendMessage.Stage = 5;
        sendMessage.Status = RequestQuestUpdate::Started;
        sendMessage.ClientQuestType = 7;
        sendMessage.Roles.push_back({9, GameId(0, 0x1B136)});
        sendMessage.Roles.push_back({10, GameId(0, 0x14)});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
        REQUIRE(recvMessage.Roles.size() == 2);
    }

    SECTION("NotifyQuestUpdate")
    {
        Buffer buff(1000);

        NotifyQuestUpdate sendMessage, recvMessage;
        sendMessage.Id = GameId(4, 0x3533);
        sendMessage.Stage = 0;
        sendMessage.Status = NotifyQuestUpdate::StageUpdate;
        sendMessage.ClientQuestType = 6;
        recvMessage.Roles.push_back({1, GameId(0, 1)}); // has to be gone afterwards

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }
    SECTION("NotifyWorldDrops")
    {
        Buffer buff(1000);

        NotifyWorldDrops sendMessage, recvMessage;
        WorldDrop drop{};
        drop.Id = 0xF1234567;
        drop.Kind = WorldDrop::kWasThere;
        drop.Cell = GameId(0, 0xB6BE6);
        drop.From = GameId(0, 0xB6FEE);
        drop.Position[1] = -3873.5f;
        drop.Rotation[2] = 1.5f;
        drop.Item.BaseId = GameId(0, 0x13987);
        drop.Item.Count = 1;
        drop.Item.ExtraPoisonId = GameId(0xFFFFFFFF, 0xF8C);
        drop.Item.ExtraPoisonCount = 2;
        drop.Item.PoisonEffects.push_back({7.f, 0, 3, 11.f, GameId(0, 0x3EB42)});
        sendMessage.Drops.push_back(drop);
        WorldDrop gone{};
        gone.Id = 5;
        gone.Kind = WorldDrop::kGone;
        sendMessage.Drops.push_back(gone);

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
        REQUIRE(recvMessage.Drops[0].Item.PoisonEffects.size() == 1);
    }

    SECTION("NotifyWorldAreas")
    {
        Buffer buff(10000);
        NotifyWorldAreas sendMessage, recvMessage;
        AreaChange moved{};
        moved.Id = GameId(2, 0x1234);
        moved.Kind = AreaChange::kMoved;
        moved.Keep = true;
        moved.Position[0] = -1534.5f;
        moved.Rotation[2] = 3.f;
        AreaChange cleared{};
        cleared.Id = GameId(0, 0x5678);
        cleared.Kind = AreaChange::kCleared;
        cleared.Interior = true;
        sendMessage.Changes = {moved, cleared};

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);
        Buffer::Reader reader(&buff);
        uint64_t trash;
        reader.ReadBits(trash, 8);
        recvMessage.DeserializeRaw(reader);
        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyActorsKilled")
    {
        Buffer buff(1000);

        NotifyActorsKilled sendMessage, recvMessage;
        sendMessage.Actors.push_back({GameId(0, 0xDC551), true});
        sendMessage.Actors.push_back({GameId(4, 0x13482), false});
        NotifyActorsKilled::Entry body{GameId(0, 0x1A0BF), true, true};
        Inventory::Entry gold{};
        gold.BaseId = GameId(0, 0xF);
        gold.Count = 28;
        body.Body.Entries.push_back(gold);
        sendMessage.Actors.push_back(body);
        sendMessage.Actors.push_back({GameId(0, 0x1A0C3), false});
        NotifyActorsKilled::Entry gone{GameId(0, 0x9CCDA), false};
        gone.Alive = gone.IsGone = true;
        sendMessage.Actors.push_back(gone);
        NotifyActorsKilled::Entry carried{GameId(0, 0x1A66E), false};
        carried.HasPlace = true;
        carried.World = GameId(0, 0x3C);
        carried.Position.x = 22100.f;
        carried.Position.y = -2900.f;
        carried.Position.z = -3400.f;
        sendMessage.Actors.push_back(carried);

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("RequestTradeItem")
    {
        Buffer buff(1000);

        RequestTradeItem sendMessage, recvMessage;
        sendMessage.TargetServerId = 0x40001;
        sendMessage.Item.BaseId = GameId(0, 0x12EB7);
        sendMessage.Item.Count = 3;
        sendMessage.Item.ExtraHealth = 1.5f;
        sendMessage.Item.ExtraEnchantId = GameId(0xFFFFFFFF, 0x1234);
        sendMessage.Item.EnchantData.Effects.push_back({10.f, 0, 5, 1.f, GameId(0, 0x4605A)});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyTradeItem")
    {
        Buffer buff(1000);

        NotifyTradeItem sendMessage, recvMessage;
        sendMessage.PlayerName = "PlayerName";
        sendMessage.Returned = true;
        sendMessage.Item.BaseId = GameId(0, 0x12EB7);
        sendMessage.Item.Count = 3;
        sendMessage.Item.ExtraHealth = 1.5f;
        sendMessage.Item.ExtraEnchantId = GameId(0xFFFFFFFF, 0x1234);
        sendMessage.Item.EnchantData.Effects.push_back({10.f, 0, 5, 1.f, GameId(0, 0x4605A)});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyMapUpdate")
    {
        Buffer buff(1000);

        NotifyMapUpdate sendMessage, recvMessage;
        sendMessage.Locations.push_back({GameId(0, 0x17731), true});
        sendMessage.HasPlayers = true;
        NotifyMapUpdate::PlayerSpot spot{};
        spot.Name = "PlayerName";
        spot.MapWorld = GameId(0, 0x3C);
        spot.Position.x = 14105.f;
        spot.Position.y = -61438.f;
        spot.Position.z = 5774.f;
        sendMessage.Players.push_back(spot);

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("RequestTimeSkip")
    {
        Buffer buff(1000);

        RequestTimeSkip sendMessage, recvMessage;
        sendMessage.Hours = 7.5f;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("NotifyTimeSkip")
    {
        Buffer buff(1000);

        NotifyTimeSkip sendMessage, recvMessage;
        sendMessage.Hours = 7.5f;
        sendMessage.ReadyCount = 1;
        sendMessage.RequiredCount = 2;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("AuthenticationResponse")
    {
        Buffer buff(1000);

        AuthenticationResponse sendMessage, recvMessage;
        sendMessage.Type = AuthenticationResponse::ResponseType::kAccepted;
        sendMessage.UserMods.ModList.push_back({"Hello", 42});
        sendMessage.UserMods.ModList.push_back({"Hi", 14});
        sendMessage.UserMods.ModList.push_back({"Test", 8});
        sendMessage.UserMods.ModList.push_back({"Toast", 49});

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    SECTION("AssignCharacterRequest")
    {
        Buffer buff(1000);

        ActionEvent sendAction;
        sendAction.ActionId = 42;
        sendAction.State1 = 6547;
        sendAction.Tick = 48;
        sendAction.ActorId = 12345678;
        sendAction.EventName = "test";
        sendAction.IdleId = 87964;
        sendAction.State2 = 8963;
        sendAction.TargetEventName = "toast";
        sendAction.TargetId = 963741;
        sendAction.Type = 4;

        AssignCharacterRequest sendMessage, recvMessage;
        sendMessage.Cookie = 14523698;
        sendMessage.AppearanceBuffer = "toto";
        sendMessage.CellId.BaseId = 45;
        sendMessage.FormId.ModId = 48;
        sendMessage.ReferenceId.BaseId = 456799;
        sendMessage.ReferenceId.ModId = 4079;
        sendMessage.LatestAction = sendAction;
        sendMessage.Position.x = -452.4f;
        sendMessage.Position.y = 452.4f;
        sendMessage.Position.z = 125452.4f;
        sendMessage.Rotation.x = -1.87f;
        sendMessage.Rotation.y = 45.35f;

        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    GIVEN("ClientReferencesMoveRequest")
    {
        ClientReferencesMoveRequest sendMessage, recvMessage;
        sendMessage.Tick = 1712345678901;
        auto& move = sendMessage.Updates[1];
        move.Position.x = 1234.5f;
        move.Direction = 0.75f;
        move.HasLookAt = true;
        move.LookOffset.x = -320.f;
        move.LookOffset.y = 215.f;
        move.LookOffset.z = -48.f;

        AnimationVariables vars;
        vars.Booleans.resize(76);
        String testString("\xDE\xAD\xBE\xEF\x76\xB");
        vars.String_to_VectorBool(testString, vars.Booleans);

        vars.Floats.push_back(1.f);
        vars.Floats.push_back(7.f);
        vars.Floats.push_back(12.f);
        vars.Floats.push_back(0.f);
        vars.Floats.push_back(145.f);
        vars.Floats.push_back(100.f);
        vars.Floats.push_back(-1.f);

        vars.Integers.push_back(0);
        vars.Integers.push_back(12000);
        vars.Integers.push_back(06);
        vars.Integers.push_back(7778);
        vars.Integers.push_back(41104539);

        move.Variables = vars;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(recvMessage.Tick == sendMessage.Tick);
        REQUIRE(recvMessage.Updates[1] == sendMessage.Updates[1]);
    }

    GIVEN("RequestActionEvents")
    {
        ActionEvent firstAction;
        firstAction.Tick = 1712345678901;
        firstAction.ActionId = 42;
        firstAction.TargetId = 963741;
        firstAction.State1 = 6547;
        firstAction.EventName = "jumpStandingStart";

        ActionEvent secondAction = firstAction;
        secondAction.Tick += 120;
        secondAction.ActionId = 43;
        secondAction.EventName = "attackStart";
        secondAction.TargetEventName = "toast";

        RequestActionEvents sendMessage, recvMessage;
        sendMessage.Actions[1] = {firstAction, secondAction};
        sendMessage.Actions[7] = {secondAction};

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    GIVEN("NotifyActionEvents")
    {
        ActionEvent action;
        action.Tick = 1712345678901;
        action.ActionId = 42;
        action.EventName = "blockStart";

        NotifyActionEvents sendMessage;
        sendMessage.Actions[3] = {action, action};

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ServerMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == sendMessage.GetOpcode());
        REQUIRE(*CastUnique<NotifyActionEvents>(std::move(pMessage)) == sendMessage);
    }

    GIVEN("RequestInventorySnapshot")
    {
        Inventory::Entry armor;
        armor.BaseId.BaseId = 0x12E46;
        armor.Count = 1;
        armor.ExtraWorn = true;

        Inventory::Entry gold;
        gold.BaseId.BaseId = 0xF;
        gold.Count = 250;

        RequestInventorySnapshot sendMessage;
        sendMessage.ServerId = 0x10042;
        sendMessage.OwnershipEpoch = 7;
        sendMessage.CurrentInventory.Entries = {armor, gold};
        sendMessage.CurrentInventory.CurrentMagicEquipment.RightHandSpell.BaseId = 0x12FCD;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ClientMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == sendMessage.GetOpcode());
        REQUIRE(*CastUnique<RequestInventorySnapshot>(std::move(pMessage)) == sendMessage);
    }

    GIVEN("NotifyInventorySnapshot")
    {
        Inventory::Entry armor;
        armor.BaseId.BaseId = 0x12E46;
        armor.Count = 1;
        armor.ExtraWornLeft = true;

        NotifyInventorySnapshot sendMessage;
        sendMessage.ServerId = 0x10042;
        sendMessage.OwnershipEpoch = 7;
        sendMessage.CurrentInventory.Entries = {armor};
        sendMessage.CurrentInventory.CurrentMagicEquipment.Shout.BaseId = 0x13E07;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);

        const ServerMessageFactory factory;
        auto pMessage = factory.Extract(reader);

        REQUIRE(pMessage);
        REQUIRE(pMessage->GetOpcode() == sendMessage.GetOpcode());
        REQUIRE(*CastUnique<NotifyInventorySnapshot>(std::move(pMessage)) == sendMessage);
    }
}

TEST_CASE("Belongings", "[encoding.inventory]")
{
    const auto cItem = [](const uint32_t aId, const int32_t aCount, const bool aWorn = false)
    {
        Inventory::Entry entry;
        entry.BaseId.BaseId = aId;
        entry.Count = aCount;
        entry.ExtraWorn = aWorn;
        return entry;
    };
    const auto cAll = [](const Inventory& acInventory, const uint32_t aId, const bool aWornOnly)
    {
        int32_t count = 0;
        for (const auto& entry : acInventory.Entries)
        {
            if (entry.BaseId.BaseId == aId && (!aWornOnly || entry.IsWorn()))
                count += entry.Count;
        }
        return count;
    };

    SECTION("Taken away, whatever it was marked with")
    {
        Inventory inventory;
        inventory.Entries = {cItem(0x1397F, 60, true), cItem(0x1397F, 2), cItem(0xF, 80)};
        inventory.AddOrRemoveEntry(cItem(0x1397F, -1));
        REQUIRE(cAll(inventory, 0x1397F, false) == 61);
        REQUIRE(cAll(inventory, 0x1397F, true) == 60);
        inventory.AddOrRemoveEntry(cItem(0x1397F, -11));
        REQUIRE(cAll(inventory, 0x1397F, false) == 50);
        inventory.AddOrRemoveEntry(cItem(0x1397F, -100, true));
        REQUIRE(cAll(inventory, 0x1397F, false) == 0);
        inventory.AddOrRemoveEntry(cItem(0x135B8, -1));
        REQUIRE(inventory.Entries.size() == 1);
        for (const auto& entry : inventory.Entries)
            REQUIRE(entry.Count > 0);
    }

    SECTION("One of five is on")
    {
        Inventory inventory;
        inventory.Entries = {cItem(0x21615, 5), cItem(0x2150D, 1), cItem(0x1397F, 62)};
        Inventory worn;
        worn.Entries = {cItem(0x21615, 1, true), cItem(0x1397F, 62, true)};
        for (int i = 0; i < 3; ++i)
        {
            inventory.UpdateEquipment(worn);
            REQUIRE(cAll(inventory, 0x21615, false) == 5);
            REQUIRE(cAll(inventory, 0x21615, true) == 1);
            REQUIRE(cAll(inventory, 0x2150D, true) == 0);
            REQUIRE(cAll(inventory, 0x1397F, true) == 62);
            REQUIRE(inventory.Entries.size() == 4);
        }
        inventory.UpdateEquipment({});
        REQUIRE(cAll(inventory, 0x21615, true) == 0);
        REQUIRE(cAll(inventory, 0x21615, false) == 5);
        REQUIRE(inventory.Entries.size() == 3);
    }

    SECTION("Spare uniforms")
    {
        constexpr uint32_t cHelmet = 0x21615, cCuirass = 0x2150D, cBoots = 0x86981, cShield = 0x21514, cSleep = 0x10D2B1, cSteel = 0x13954;
        const TiltedPhoques::Map<GameId, uint32_t> cOutfit{{GameId(0, cHelmet), 0x1002}, {GameId(0, cCuirass), 0x4}, {GameId(0, cBoots), 0x80}, {GameId(0, cShield), 0x200}};
        const TiltedPhoques::Map<GameId, uint32_t> cNight{{GameId(0, cSleep), 0x4}};
        const auto cPlain = [&](const uint32_t aId, const int32_t aCount, const bool aWorn = false)
        {
            auto entry = cItem(aId, aCount, aWorn);
            entry.BaseId.ModId = 0;
            return entry;
        };
        Inventory guard;

        // 37057: six uniforms, two shields, and two steel helmets a player has left
        guard.Entries = {cPlain(cShield, 2), cPlain(cHelmet, 5), cPlain(cHelmet, 1, true), cPlain(cBoots, 6, true), cPlain(cCuirass, 5), cPlain(cCuirass, 1, true), cPlain(cSleep, 4), cPlain(cSteel, 2)};
        REQUIRE(guard.TakeOutSpares(cOutfit) == 16);
        REQUIRE(guard.TakeOutSpares(cNight) == 0);
        for (const uint32_t cId : {cHelmet, cCuirass, cBoots, cShield})
            REQUIRE(cAll(guard, cId, false) == 1);
        for (const uint32_t cId : {cHelmet, cCuirass, cBoots})
            REQUIRE(cAll(guard, cId, true) == 1);
        REQUIRE(cAll(guard, cSleep, false) == 4);
        REQUIRE(cAll(guard, cSteel, false) == 2);
        REQUIRE(guard.TakeOutSpares(cOutfit) == 0);

        // Something a player left: a helmet like the guard's own, or a helmet and a shield
        guard.Entries = {cPlain(cHelmet, 2), cPlain(cBoots, 1), cPlain(cCuirass, 1), cPlain(cShield, 1)};
        REQUIRE(guard.TakeOutSpares(cOutfit) == 0);
        guard.Entries = {cPlain(cHelmet, 3), cPlain(cBoots, 1), cPlain(cCuirass, 1), cPlain(cShield, 2)};
        REQUIRE(guard.TakeOutSpares(cOutfit) == 0);
        REQUIRE(cAll(guard, cHelmet, false) == 3);

        // An improved, a named and a quest item stay, even between spare uniforms
        auto improved = cPlain(cHelmet, 1);
        improved.ExtraHealth = 1.5f;
        auto named = cPlain(cBoots, 1);
        named.CustomName = "Old boots";
        auto quest = cPlain(cCuirass, 1);
        quest.IsQuestItem = true;
        guard.Entries = {improved, named, quest, cPlain(cHelmet, 3), cPlain(cBoots, 3), cPlain(cCuirass, 3), cPlain(cShield, 3)};
        guard.TakeOutSpares(cOutfit);
        for (const auto& cKept : {improved, named, quest})
            REQUIRE(std::count(guard.Entries.begin(), guard.Entries.end(), cKept) == 1);
        for (const uint32_t cId : {cHelmet, cCuirass, cBoots, cShield})
            REQUIRE(cAll(guard, cId, false) >= 1);

        RequestInventorySnapshot sendMessage;
        sendMessage.ServerId = 0x10042;
        sendMessage.OwnershipEpoch = 7;
        sendMessage.CurrentInventory = guard;
        sendMessage.Spares = 16;
        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);
        Buffer::Reader reader(&buff);
        const ClientMessageFactory factory;
        auto pMessage = factory.Extract(reader);
        REQUIRE(pMessage);
        REQUIRE(*CastUnique<RequestInventorySnapshot>(std::move(pMessage)) == sendMessage);
    }
    SECTION("What's on comes along with a change of clothes")
    {
        NotifyEquipmentChanges sendMessage;
        sendMessage.ServerId = 0x10042;
        sendMessage.OwnershipEpoch = 7;
        sendMessage.ItemId.BaseId = 0x21615;
        sendMessage.Count = 1;
        sendMessage.CurrentInventory.Entries = {cItem(0x21615, 1, true), cItem(0x2150D, 1, true)};

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);
        Buffer::Reader reader(&buff);
        const ServerMessageFactory factory;
        auto pMessage = factory.Extract(reader);
        REQUIRE(pMessage);
        REQUIRE(*CastUnique<NotifyEquipmentChanges>(std::move(pMessage)) == sendMessage);
    }
}
TEST_CASE("StringCache", "[encoding.string_cache]")
{
    SECTION("Messages")
    {
        StringCacheUpdate update;
        update.Values.push_back("Hello");
        update.Values.push_back("Bye");

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        update.Serialize(writer);

        Buffer::Reader reader(&buff);

        uint64_t trash;
        reader.ReadBits(trash, 8); // pop opcode

        StringCacheUpdate recvUpdate;
        recvUpdate.DeserializeRaw(reader);

        REQUIRE(update == recvUpdate);
    }
}

TEST_CASE("Damaged messages", "[encoding.damaged]")
{
    // A count that says far more follows than the message has: it used to end the server (an exception out of a
    // noexcept function, no memory, or a loop that never ends)
    Buffer buff(200);
    {
        Buffer::Writer writer(&buff);
        for (int i = 0; i < 20; ++i)
            Serialization::WriteVarInt(writer, 0xFFFFFFFFFFull);
    }
    {
        Buffer::Reader reader(&buff);
        Factions factions;
        factions.Deserialize(reader);
        REQUIRE(factions.NpcFactions.size() <= 200);
    }
    {
        Buffer::Reader reader(&buff);
        ActorValues values;
        values.Deserialize(reader);
        REQUIRE(values.ActorValuesList.size() <= 200);
    }
    {
        Buffer::Reader reader(&buff);
        AnimationVariables variables;
        variables.ApplyDiff(reader);
        REQUIRE(variables.Integers.size() <= 1600);
    }
    {
        Buffer::Reader reader(&buff);
        Inventory inventory;
        inventory.Deserialize(reader);
        REQUIRE(inventory.Entries.size() <= 200);
    }

    // As many as there really are still arrive
    Factions many;
    for (uint32_t i = 0; i < 600; ++i)
    {
        many.NpcFactions.emplace_back();
        many.NpcFactions.back().Id = GameId(0, i);
    }
    Buffer big(20000);
    Buffer::Writer writer(&big);
    many.Serialize(writer);
    Buffer::Reader reader(&big);
    Factions back;
    back.Deserialize(reader);
    REQUIRE(back == many);
}

TEST_CASE("City floors", "[encoding.city_floors]")
{
    CityFloors floors;
    // two squares under a terrace at -3000 (the ground is at -3350), the second without a walkway right above it
    std::istringstream good("CityFloors1 64 130 2\n10 -20 -3350 -3005 0 0 -3000\n11 -20 -3350 -3005 -1 0 -3000\n");
    REQUIRE(floors.Read(good));
    REQUIRE(floors.Count() == 2);

    const auto cAbove = floors.WhereFrom(650.f, -1250.f, -3357.f);
    REQUIRE(cAbove);
    REQUIRE(cAbove->X == 650.f);
    REQUIRE(cAbove->Y == -1250.f);
    REQUIRE(cAbove->Z == -3000.f);
    const auto cBeside = floors.WhereFrom(710.f, -1250.f, -3357.f);
    REQUIRE(cBeside);
    REQUIRE(cBeside->X == 672.f);
    REQUIRE(cBeside->Y == -1248.f);

    REQUIRE(!floors.WhereFrom(650.f, -1250.f, -3000.f)); // on the terrace
    REQUIRE(!floors.WhereFrom(650.f, -1250.f, -3080.f)); // on a step of it
    REQUIRE(!floors.WhereFrom(650.f, -1250.f, -3600.f)); // in a cellar
    REQUIRE(!floors.WhereFrom(800.f, -1250.f, -3357.f)); // next to it
    REQUIRE(!floors.WhereFrom(650.f, std::numeric_limits<float>::quiet_NaN(), -3357.f));

    std::istringstream other("something else"), broken("CityFloors1 64 130 2\n10 -20 -3350 -3005 0 0 -3000\n11 -20"), wild("CityFloors1 64 130 1\n10 -20 -3350 -3005 99 0 -3000\n");
    REQUIRE(!floors.Read(other));
    REQUIRE(!floors.Read(broken));
    REQUIRE(floors.Count() == 0);
    REQUIRE(!floors.Read(wild));
    REQUIRE(!floors.WhereFrom(650.f, -1250.f, -3357.f));
}
