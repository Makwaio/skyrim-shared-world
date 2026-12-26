// Fake players for the shared world server: TPBots <host:port> <players> <seconds> [seed] [fuzz]
// They log in, load the world, walk around, kill, loot, trade, chat, drop out and come back, and check what they get.
#include <chrono>
#include <optional>
#include <functional>
#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/ScratchAllocator.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/ViewBuffer.hpp>
#include <glm/glm.hpp>
#include <EncodingPch.h>
#include <Structs/VoiceCodec.h>
#include <BuildInfo.h>
#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>

#include <TiltedConnect/Code/connect/include/Client.hpp>
#include <TiltedConnect/Code/connect/include/Packet.hpp>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace TiltedPhoques;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

static std::mt19937 s_random{1};
static uint32_t Roll(uint32_t aMax) { return aMax ? s_random() % aMax : 0; }
static uint32_t s_problems = 0;
static std::map<std::string, uint32_t> s_counts;
static void Count(const char* acName) { ++s_counts[acName]; }
static void Problem(const std::string& acText)
{
    ++s_problems;
    std::printf("PROBLEM %s\n", acText.c_str());
    std::fflush(stdout);
}

static std::string MakeWorld(uint32_t aSeed)
{
    std::string data = "TESV_SAVEGAME";
    data.append(reinterpret_cast<const char*>(&aSeed), 4);
    std::mt19937 random(aSeed);
    const size_t cSize = 200000 + random() % 2800000;
    while (data.size() < cSize)
    {
        const uint32_t cValue = random();
        data.append(reinterpret_cast<const char*>(&cValue), 4);
    }
    return data;
}

static std::string MakeCharacter(const std::string& acName, uint32_t aCounter)
{
    std::string data = "STRC";
    const uint32_t cVersion = 4;
    data.append(reinterpret_cast<const char*>(&cVersion), 4);
    data.append(reinterpret_cast<const char*>(&aCounter), 4);
    data += acName + "|";
    data.append(500 + aCounter % 90000, static_cast<char>('a' + aCounter % 26));
    return data;
}

// Outside the bot, so it survives a "crash"
struct AccountState
{
    std::string Name;
    uint32_t Counter{};     // of the last character sent
    uint32_t FullySent{};   // while the connection stayed up for a while after
    std::set<uint32_t> Rewards;
    uint32_t TradesGot{};
};

static const char* const kPlugins[] = {"Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm", "ccBGSSSE001-Fish.esm"};

struct Bot final : Client
{
    Bot(std::string aHost, AccountState& aAccount, bool aFuzz)
        : Host(std::move(aHost))
        , Account(aAccount)
        , Fuzz(aFuzz)
    {
    }

    template <class T> void SendMessage(const T& acMessage)
    {
        if (!IsConnected())
            return;
        static thread_local ScratchAllocator s_allocator(1 << 18);
        ScopedAllocator _{s_allocator};
        {
            Buffer buffer(1 << 16);
            Buffer::Writer writer(&buffer);
            writer.WriteBits(0, 8);
            acMessage.Serialize(writer);
            // Real messages with a few bits wrong or the end missing
            uint32_t size = static_cast<uint32_t>(writer.Size());
            if (Fuzz && LoggedIn && size > 3 && acMessage.GetOpcode() != kRequestWorldChunk && acMessage.GetOpcode() != kRequestCharacterSave && Roll(3) == 0)
            {
                for (uint32_t i = 0; i < 1 + Roll(6); ++i)
                    buffer.GetWriteData()[2 + Roll(size - 2)] ^= static_cast<uint8_t>(1u << Roll(8));
                if (Roll(4) == 0)
                    size = 2 + Roll(size - 2);
                Count("damaged messages sent");
            }
            PacketView packet(reinterpret_cast<char*>(buffer.GetWriteData()), size);
            Client::Send(&packet, kReliable);
        }
        s_allocator.Reset();
    }

    void Chat(const std::string& acText)
    {
        SendChatMessageRequest request{};
        request.MessageType = kGlobalChat;
        request.ChatMessage = String(acText.c_str(), acText.size());
        SendMessage(request);
    }

    void OnUpdate() override {}

    void OnConnected() override
    {
        AuthenticationRequest request{};
        request.Version = BUILD_COMMIT;
        request.Username = String(("Bot " + Account.Name).c_str());
        uint16_t id = 0;
        for (const char* cpPlugin : kPlugins)
        {
            auto& entry = request.UserMods.ModList.emplace_back();
            entry.Filename = cpPlugin;
            entry.Id = id++;
            entry.IsLite = false;
        }
        request.Level = 5;
        request.PlayerTime.TimeScale = 20.f;
        request.PlayerTime.Year = 201;
        request.PlayerTime.Month = 7;
        request.PlayerTime.Day = 20;
        request.PlayerTime.Time = 9.f;
        SendMessage(request);
        Count("connects");
    }

    void OnDisconnected(EDisconnectReason aReason) override
    {
        Online = LoggedIn = InWorld = Holder = false;
        CharacterId = 0;
        Npcs.clear();
        Objects.clear();
        Areas.clear();
        if (!Leaving && aReason != kAborted)
        {
            Count("lost connections");
            NextConnect = Clock::now() + 2s;
        }
        Leaving = false;
    }

    void OnConsume(const void* apData, uint32_t aSize) override
    {
        ServerMessageFactory factory;
        ViewBuffer buffer(static_cast<uint8_t*>(const_cast<void*>(apData)), aSize);
        Buffer::Reader reader(&buffer);
        auto pMessage = factory.Extract(reader);
        if (!pMessage)
            return Problem(Account.Name + ": couldn't read a message from the server");

        switch (pMessage->GetOpcode())
        {
        case kAuthenticationResponse: OnAuthenticated(*static_cast<AuthenticationResponse*>(pMessage.get())); break;
        case kNotifyAccountStatus: OnAccount(*static_cast<NotifyAccountStatus*>(pMessage.get())); break;
        case kNotifyWorldChunk: OnWorldChunk(*static_cast<NotifyWorldChunk*>(pMessage.get())); break;
        case kNotifyCharacterData: OnCharacter(*static_cast<NotifyCharacterData*>(pMessage.get())); break;
        case kNotifyWorldSaveRequest:
        {
            const uint32_t cId = static_cast<NotifyWorldSaveRequest*>(pMessage.get())->TransferId;
            Count("save requests");
            if (!Holder)
                Problem(Account.Name + ": asked to save the world without holding it");
            Upload.clear();
            if (Roll(8) == 0)
            {
                Count("save requests not answered");
                break;
            }
            Upload = MakeWorld(s_random());
            UploadId = cId;
            UploadAt = 0;
            break;
        }
        case kNotifyQuestRewards:
        {
            RequestQuestRewards ack{};
            for (const auto& reward : static_cast<NotifyQuestRewards*>(pMessage.get())->Rewards)
            {
                if (!Account.Rewards.insert(reward.Id).second)
                    Count("rewards offered twice");
                ack.Received.push_back(reward.Id);
            }
            Count("reward messages");
            SendMessage(ack);
            break;
        }
        case kAssignCharacterResponse:
        {
            const auto& response = *static_cast<AssignCharacterResponse*>(pMessage.get());
            if (response.Cookie == 1)
                CharacterId = response.ServerId;
            else if (response.Owner)
                Npcs.push_back({response.ServerId, response.OwnershipEpoch});
            Count("characters assigned");
            break;
        }
        case kAssignObjectsResponse:
            for (const auto& object : static_cast<AssignObjectsResponse*>(pMessage.get())->Objects)
                Objects.push_back(object.ServerId);
            Count("objects assigned");
            break;
        case kNotifyTradeItem: ++Account.TradesGot; Count(static_cast<NotifyTradeItem*>(pMessage.get())->Returned ? "trades returned" : "trades received"); break;
        case kNotifySpawnEnemies: OnSpawn(*static_cast<NotifySpawnEnemies*>(pMessage.get())); break;
        case kNotifyActorsKilled: Count("reminded of kills"); break;
        case kNotifyMapUpdate: Count("map updates"); break;
        case kNotifyWorldAreas:
            for (const auto& change : static_cast<NotifyWorldAreas*>(pMessage.get())->Changes)
            {
                Count("changes in places received");
                Areas[{change.Id.ModId, change.Id.BaseId, change.Slot()}] = change;
            }
            break;
        case kNotifyChatMessageBroadcast:
        {
            const auto& chat = *static_cast<NotifyChatMessageBroadcast*>(pMessage.get());
            const std::string cText(chat.ChatMessage.c_str(), chat.ChatMessage.size());
            if (cText.find("pw-") != std::string::npos)
                Problem(Account.Name + ": saw a password in chat: " + cText);
            if (cText.find("damaged") != std::string::npos)
                Count("backups handed out");
            break;
        }
        case kCharacterSpawnRequest: Count(static_cast<CharacterSpawnRequest*>(pMessage.get())->IsPlayer ? "players seen" : "NPCs seen"); Others[static_cast<CharacterSpawnRequest*>(pMessage.get())->ServerId] = static_cast<CharacterSpawnRequest*>(pMessage.get())->IsPlayer; break;
        case kNotifyVoiceText:
        {
            const auto& voice = *static_cast<NotifyVoiceText*>(pMessage.get());
            std::printf("%s heard %u%s after %lld ms: \"%s\"\n", Account.Name.c_str(), voice.Id, voice.HasFailed ? " FAILED" : "", Since(), voice.Text.c_str());
            if (voice.Id != SpokenId)
                Problem(Account.Name + ": got the words of someone else");
            if (voice.Text.empty() || Npcs.empty())
                break;
            RequestNpcTalk talk{};
            talk.ServerId = Npcs.front().first;
            talk.Text = voice.Text;
            talk.Name = "Hulda";
            talk.Race = "Nord";
            talk.IsFemale = true;
            talk.PlayerRace = "Nord";
            talk.Place = "The Bannered Mare, Whiterun";
            talk.Traits = "job:Innkeeper";
            talk.Carries = "joint";
            talk.Has = "3133B:3,6F993:9";
            SendMessage(talk);
            break;
        }
        case kNotifyNpcTalk:
        {
            const auto& talk = *static_cast<NotifyNpcTalk*>(pMessage.get());
            std::printf("%s sees %u after %lld ms: \"%s\" %s\n", Account.Name.c_str(), talk.ServerId, Since(), talk.Text.c_str(), talk.Action.empty() ? "" : ("does " + std::string(talk.Action.c_str())).c_str());
            Count("things NPCs said and did");
            break;
        }
        case kNotifyNpcVoice: Count("pieces of NPC voices"); break;
        case kNotifyRemoveCharacter: Others.erase(static_cast<NotifyRemoveCharacter*>(pMessage.get())->ServerId); break;
        default: break;
        }
    }

    void OnAuthenticated(const AuthenticationResponse& acResponse)
    {
        if (acResponse.Type != AuthenticationResponse::ResponseType::kAccepted)
            return Problem(Account.Name + ": refused by the server, " + std::to_string(static_cast<int>(acResponse.Type)));
        Online = true;
        PlayerId = acResponse.PlayerId;
        EnterWorld();
        AssignCharacterRequest request{};
        request.Cookie = 1;
        request.ReferenceId = GameId(0, 0x14);
        request.WorldSpaceId = GameId(0, 0x3C);
        request.CellId = GameId(0, 0x1000 + Roll(50));
        request.Position = glm::vec3(X, Y, 100.f);
        SendMessage(request);
    }

    void OnAccount(const NotifyAccountStatus& acStatus)
    {
        const bool cWas = LoggedIn;
        LoggedIn = acStatus.LoggedIn;
        Holder = acStatus.IsWorldHolder;
        if (!acStatus.ResumeToken.empty())
            Token.assign(acStatus.ResumeToken.c_str(), acStatus.ResumeToken.size());
        if (!LoggedIn && !Token.empty() && Resuming)
        {
            if (TriedToken)
            {
                Count("codes refused");
                Resuming = false;
                Token.clear();
            }
            else
            {
                TriedToken = true;
                Chat("!resume " + Token);
                return;
            }
        }
        if (!LoggedIn)
        {
            static const char* const kLogin[] = {"!login ", "!Login ", "!LOGIN ", "!logn "};
            Chat("!register " + Account.Name + " pw-" + Account.Name);
            Chat(kLogin[Roll(4)] + Account.Name + " pw-" + Account.Name);
            Chat("!login " + Account.Name + " pw-" + Account.Name);
            return;
        }
        if (!cWas && Resuming)
        {
            Resuming = false;
            Count("came back with a code");
            Chat("!questsync");
            InWorld = true;
            InWorldAt = Clock::now();
        }
    }

    void OnWorldChunk(const NotifyWorldChunk& acChunk)
    {
        if (acChunk.Kind != 0)
            return;
        if (acChunk.Index == 0)
            Download.clear();
        Download.append(acChunk.Data.c_str(), acChunk.Data.size());
        if (acChunk.Index + 1 != acChunk.Count)
            return;
        Count("worlds downloaded");
        uint32_t seed = 0;
        if (Download.size() > 17)
            std::memcpy(&seed, Download.data() + 13, 4);
        if (Download != MakeWorld(seed) && Download.size() < 3500000 && Download.size() != RealWorldSize)
            Problem(Account.Name + ": the world came in damaged, " + std::to_string(Download.size()) + " bytes");
    }

    void OnCharacter(const NotifyCharacterData& acData)
    {
        if (acData.CharacterMode == NotifyCharacterData::kStored)
        {
            if (acData.Index == 0)
                Character.clear();
            Character.append(acData.Data.c_str(), acData.Data.size());
            if (acData.Index + 1 != acData.Count)
                return;
            uint32_t counter = 0;
            if (Character.size() > 12)
                std::memcpy(&counter, Character.data() + 8, 4);
            if (Fuzz)
                Count("characters received by a damaged player");
            else if (Character != MakeCharacter(Account.Name, counter))
                Problem(Account.Name + ": got a damaged character or someone else's");
            else if (counter < Account.FullySent)
                Problem(Account.Name + ": character went back in time, " + std::to_string(counter) + " after " + std::to_string(Account.FullySent));
            Count("characters received");
        }
        else if (Account.FullySent)
            Problem(Account.Name + ": has a character, but the server wants a new one (mode " + std::to_string(acData.CharacterMode) + ")");
        else
            Count("new characters");

        if (acData.CharacterMode == NotifyCharacterData::kKeepCurrent)
        {
            Chat("!questsync");
            InWorld = true;
            InWorldAt = Clock::now();
            return;
        }
        // Like the game: out to load the world, back with the code
        Resuming = true;
        TriedToken = false;
        Leaving = true;
        Close();
        NextConnect = Clock::now() + std::chrono::milliseconds(300 + Roll(4000));
    }

    void OnSpawn(const NotifySpawnEnemies& acSpawn)
    {
        Count(acSpawn.NearId ? "company asked for" : "roaming groups asked for");
        for (const auto& member : acSpawn.Members)
        {
            if (member.Count == 0 || member.Count > 6)
                Problem("odd number of enemies: " + std::to_string(member.Count));
            for (uint32_t i = 0; i < std::min(member.Count, 6u); ++i)
            {
                AssignCharacterRequest request{};
                request.Cookie = ++Cookie + 1;
                request.ReferenceId = GameId(0xFFFFFFFF, 0x800 + Roll(100000));
                request.FormId = member.BaseId;
                request.WorldSpaceId = GameId(0, 0x3C);
                request.CellId = GameId(0, 0x1000);
                request.Position = glm::vec3(X, Y, 100.f);
                request.SpawnTag = acSpawn.Tag;
                SendMessage(request);
            }
        }
    }

    void EnterWorld()
    {
        const int32_t cX = static_cast<int32_t>(std::floor(X / 4096.f)), cY = static_cast<int32_t>(std::floor(Y / 4096.f));
        EnterExteriorCellRequest enter{};
        enter.WorldSpaceId = GameId(0, 0x3C);
        enter.CellId = GameId(0, 0x1000 + ((cX * 31 + cY) & 0xFFF));
        enter.CurrentCoords = GridCellCoords(cX, cY);
        SendMessage(enter);
        ShiftGridCellRequest shift{};
        shift.WorldSpaceId = enter.WorldSpaceId;
        shift.PlayerCell = enter.CellId;
        shift.CenterCoords = enter.CurrentCoords;
        for (int i = 0; i < 25; ++i)
            shift.Cells.push_back(GameId(0, 0x1000 + (((cX + i % 5 - 2) * 31 + cY + i / 5 - 2) & 0xFFF)));
        SendMessage(shift);
    }

    void SendCharacter()
    {
        const std::string cBlob = MakeCharacter(Account.Name, ++Account.Counter);
        constexpr size_t kChunk = 48 * 1024;
        const uint32_t cCount = static_cast<uint32_t>((cBlob.size() + kChunk - 1) / kChunk);
        for (uint32_t i = 0; i < cCount; ++i)
        {
            RequestCharacterSave request{};
            request.SaveId = Account.Counter;
            request.Index = i;
            request.Count = cCount;
            request.Data = String(cBlob.data() + i * kChunk, std::min(kChunk, cBlob.size() - i * kChunk));
            SendMessage(request);
        }
        CharacterSentAt = Clock::now();
        Count("characters sent");
    }

    static long long Since() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - SpokenAt).count(); }

    // Someone to talk to, the same for every bot
    void MeetHulda()
    {
        AssignCharacterRequest request{};
        request.Cookie = ++Cookie + 1;
        request.ReferenceId = GameId(0, 0x1A66C);
        request.FormId = GameId(0, 0x13BA3);
        request.WorldSpaceId = GameId(0, 0x3C);
        request.CellId = GameId(0, 0x1000);
        request.Position = glm::vec3(X, Y, 100.f);
        SendMessage(request);
    }

    // The way VoiceService::Send does it
    void Speak(const std::string& acFile)
    {
        std::ifstream file(acFile, std::ios::binary);
        const std::string cData((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const size_t cAt = cData.find("data");
        if (cAt == std::string::npos)
            return Problem("can't read " + acFile);
        std::vector<int16_t> samples((cData.size() - cAt - 8) / 2);
        std::memcpy(samples.data(), cData.data() + cAt + 8, samples.size() * 2);
        const std::string cSound = VoiceCodec::Encode(samples.data(), samples.size());
        constexpr size_t kChunk = 32 * 1024;
        ++SpokenId;
        SpokenAt = Clock::now();
        const auto cCount = static_cast<uint32_t>((cSound.size() + kChunk - 1) / kChunk);
        for (uint32_t i = 0; i < cCount; ++i)
        {
            RequestVoice request{};
            request.Id = SpokenId;
            request.Index = i;
            request.Count = cCount;
            request.Data = String(cSound.data() + i * kChunk, std::min(kChunk, cSound.size() - i * kChunk));
            if (i == 0)
                request.Names = "Hulda, Mikael, Saadia";
            SendMessage(request);
        }
        std::printf("%s says %s, %u pieces\n", Account.Name.c_str(), acFile.c_str(), cCount);
    }

    void SendRubbish()
    {
        std::string data(1 + Roll(300), '\0');
        for (auto& c : data)
            c = static_cast<char>(s_random());
        data[0] = 0;
        if (data.size() > 1 && Roll(3))
            data[1] = static_cast<char>(Roll(kClientOpcodeMax + 2)); // a real kind of message with nonsense in it
        if (data.size() > 1 && data[1] == kAuthenticationRequest)
            return;
        PacketView packet(data.data(), static_cast<uint32_t>(data.size()));
        Client::Send(&packet, kReliable);
        Count("rubbish sent");
    }

    Inventory::Entry RandomItem()
    {
        Inventory::Entry item{};
        item.BaseId = GameId(0, 0x12EB7 + Roll(20));
        item.Count = 1 + Roll(5);
        if (Roll(4) == 0)
        {
            item.BaseId = GameId(0xFFFFFFFF, 0x900 + Roll(10)); // a home-made potion
            Inventory::EffectItem effect{};
            effect.Magnitude = 10.f + Roll(5);
            effect.Duration = 60;
            effect.EffectId = GameId(0, 0x3EB15);
            item.EnchantData.Effects.push_back(effect);
        }
        return item;
    }

    void Play()
    {
        switch (Roll(17))
        {
        case 0:
        case 1:
        {
            X = X * 0.9f + static_cast<float>(Roll(9000)) - 4500.f;
            Y = Y * 0.9f + static_cast<float>(Roll(9000)) - 4500.f;
            if (Roll(20) == 0)
            {
                X = static_cast<float>(Roll(300000)) - 150000.f;
                Y = static_cast<float>(Roll(250000)) - 125000.f;
            }
            EnterWorld();
            break;
        }
        case 2:
        case 3:
        {
            if (!CharacterId)
                break;
            ClientReferencesMoveRequest move{};
            move.Tick = GetClock().GetCurrentTick();
            auto& update = move.Updates[CharacterId];
            update.CellId = GameId(0, 0x1000);
            update.WorldSpaceId = GameId(0, 0x3C);
            update.Position = glm::vec3(X, Y, 100.f);
            SendMessage(move);
            break;
        }
        case 4: SendCharacter(); break;
        case 5:
        {
            RequestMapUpdate map{};
            map.HasPosition = true;
            map.MapWorld = GameId(0, 0x3C);
            map.Position = glm::vec3(X, Y, 100.f);
            if (Roll(4) == 0)
            {
                MapLocation location{};
                location.Marker = GameId(0, 0x17760 + Roll(300));
                location.CanTravel = Roll(2) != 0;
                map.Found.push_back(location);
            }
            SendMessage(map);
            break;
        }
        case 6:
        {
            RequestQuestUpdate quest{};
            quest.Id = GameId(Roll(5), 0x39645 + Roll(60));
            quest.Stage = static_cast<uint16_t>(Roll(30) * 10);
            quest.Status = static_cast<uint8_t>(Roll(4));
            quest.ClientQuestType = static_cast<uint8_t>(Roll(10));
            SendMessage(quest);
            break;
        }
        case 7:
        {
            RequestQuestRewards rewards{};
            QuestReward reward{};
            reward.RewardKind = static_cast<uint8_t>(Roll(5));
            reward.Quest = GameId(0, 0x39645 + Roll(60));
            reward.Stage = static_cast<uint16_t>(Roll(10) * 10);
            reward.Form = GameId(0, 0x12EB7 + Roll(40));
            reward.Count = 1 + Roll(3);
            reward.QuestName = Roll(3) ? "A quest\twith a tab" : "";
            rewards.Found.push_back(reward);
            if (Roll(5) == 0)
                SendMessage(rewards);
            break;
        }
        case 8:
        case 9:
        {
            // An NPC of the game's own near here, from the table of ordinary enemies or just anyone
            AssignCharacterRequest request{};
            request.Cookie = ++Cookie + 1;
            request.ReferenceId = GameId(0, Roll(2) ? 0x1BDB1 + Roll(400) : 0x34F54 + Roll(40000));
            request.FormId = GameId(0, 0x39CF0 + Roll(50));
            request.WorldSpaceId = GameId(0, 0x3C);
            request.CellId = GameId(0, 0x1000);
            request.Position = glm::vec3(X, Y, 100.f);
            request.CurrentActorData.InitialInventory.Entries.push_back(RandomItem());
            SendMessage(request);
            break;
        }
        case 10:
        {
            if (Npcs.empty())
                break;
            const auto cNpc = Npcs[Roll(static_cast<uint32_t>(Npcs.size()))];
            RequestDeathStateChange death{};
            death.Id = cNpc.first;
            death.OwnershipEpoch = cNpc.second;
            death.IsDead = Roll(5) != 0;
            SendMessage(death);
            Count("kills sent");
            break;
        }
        case 11:
        {
            AssignObjectsRequest request{};
            for (uint32_t i = 0; i < 1 + Roll(4); ++i)
            {
                ObjectData object{};
                object.Id = GameId(0, 0x20000 + Roll(500));
                object.CellId = GameId(0, 0x1000);
                object.WorldSpaceId = GameId(0, 0x3C);
                object.CurrentCoords = GridCellCoords(static_cast<int32_t>(std::floor(X / 4096.f)), static_cast<int32_t>(std::floor(Y / 4096.f)));
                object.CurrentInventory.Entries.push_back(RandomItem());
                request.Objects.push_back(object);
            }
            SendMessage(request);
            break;
        }
        case 12:
        {
            if (Objects.empty())
                break;
            RequestInventoryChanges change{};
            change.ServerId = Objects[Roll(static_cast<uint32_t>(Objects.size()))];
            change.Item = RandomItem();
            if (Roll(2))
                change.Item.Count = -change.Item.Count;
            SendMessage(change);
            break;
        }
        case 13:
        {
            RequestTradeItem trade{};
            trade.TargetServerId = Roll(100000);
            for (const auto& [id, isPlayer] : Others)
            {
                if (isPlayer && Roll(2))
                    trade.TargetServerId = id;
            }
            trade.Item = RandomItem();
            SendMessage(trade);
            Count("trades sent");
            break;
        }
        case 14:
        {
            static const char* const kLines[] = {"hello", "!world", "!saveworld", "!resync", "!Logn me pw-x", "", "!", "! ", "!resume", "!register", "!gold", "\xF0\x9F\x90\x89 dragon"};
            if (Roll(6) == 0)
                Chat(kLines[Roll(12)]);
            break;
        }
        case 15:
        {
            LockChangeRequest lock{};
            lock.Id = GameId(0, 0x20000 + Roll(500));
            lock.CellId = GameId(0, 0x1000);
            lock.IsLocked = Roll(2) != 0;
            lock.LockLevel = static_cast<uint8_t>(Roll(100));
            SendMessage(lock);
            break;
        }
        case 16:
        {
            if (Clock::now() - InWorldAt < 3s)
                break;
            RequestWorldAreas areas{};
            for (uint32_t i = 0; i < 1 + Roll(5); ++i)
            {
                AreaChange change{};
                change.Id = GameId(Roll(5), 0x30000 + Roll(60));
                change.Kind = static_cast<uint8_t>(Roll(4));
                change.Interior = Roll(2) != 0;
                if (change.Kind == AreaChange::kMoved)
                {
                    for (float& value : change.Position)
                        value = static_cast<float>(Roll(9000)) - 4500.f;
                    for (float& value : change.Rotation)
                        value = static_cast<float>(Roll(6));
                }
                Areas[{change.Id.ModId, change.Id.BaseId, change.Slot()}] = change;
                areas.Changes.push_back(change);
            }
            SendMessage(areas);
            Count("changes in places sent");
            break;
        }
        }
    }

    void Tick()
    {
        const auto cNow = Clock::now();
        if (!Online && NextConnect && cNow >= *NextConnect)
        {
            NextConnect = cNow + 15s;
            if (!Token.empty())
            {
                Resuming = true;
                TriedToken = false;
            }
            Connect(Host);
        }
        Update();
        if (!Online)
            return;
        NextConnect.reset();

        // The upload, a few pieces at a time like the game
        while (!Upload.empty() && IsConnected())
        {
            const auto cStatus = GetConnectionStatus();
            if (cStatus.m_cbPendingReliable + cStatus.m_cbSentUnackedReliable > 192 * 1024)
                break;
            constexpr size_t kChunk = 48 * 1024;
            RequestWorldChunk chunk{};
            chunk.TransferId = UploadId;
            chunk.Kind = 0;
            chunk.Count = static_cast<uint32_t>((Upload.size() + kChunk - 1) / kChunk);
            if (UploadAt >= chunk.Count)
            {
                chunk.Kind = 1;
                chunk.Count = 1;
                SendMessage(chunk);
                Upload.clear();
                Count("worlds uploaded");
                break;
            }
            chunk.Index = UploadAt++;
            chunk.Data = String(Upload.data() + chunk.Index * kChunk, std::min(kChunk, Upload.size() - chunk.Index * kChunk));
            SendMessage(chunk);
        }

        if (CharacterSentAt && cNow - *CharacterSentAt > 2s)
        {
            Account.FullySent = Account.Counter;
            CharacterSentAt.reset();
        }
        if (Fuzz && LoggedIn && Roll(4) == 0)
            SendRubbish();
        if (Resting || !LoggedIn || !InWorld || cNow < NextAct)
            return;
        NextAct = cNow + std::chrono::milliseconds(10 + Roll(60));
        Play();

        if (Roll(1200) == 0)
        {
            Count("left and came back");
            Leaving = true;
            Close();
            if (Roll(2))
                Token.clear(); // a new game: logs in with the password
            Resuming = false;
            NextConnect = cNow + std::chrono::milliseconds(100 + Roll(3000));
        }
    }

    std::string Host;
    AccountState& Account;
    bool Fuzz;
    bool Online{}, LoggedIn{}, InWorld{}, Holder{}, Resuming{}, TriedToken{}, Leaving{};
    std::string Token, Download, Character, Upload;
    uint32_t UploadId{}, UploadAt{}, PlayerId{}, CharacterId{}, Cookie{1};
    std::vector<std::pair<uint32_t, uint32_t>> Npcs;
    std::vector<uint32_t> Objects;
    std::map<uint32_t, bool> Others;
    std::map<std::tuple<uint32_t, uint32_t, uint8_t>, AreaChange> Areas;
    uint32_t SpokenId{};
    static inline Clock::time_point SpokenAt{};
    static inline bool Resting = false; // nobody does anything new, what was sent arrives
    float X{static_cast<float>(Roll(8000)) - 4000.f}, Y{static_cast<float>(Roll(8000)) - 4000.f};
    std::optional<Clock::time_point> NextConnect{Clock::now()};
    std::optional<Clock::time_point> CharacterSentAt;
    Clock::time_point NextAct{}, InWorldAt{};
    static inline size_t RealWorldSize = 0;
};

int main(int argc, char** argv)
{
    if (argc < 4)
        return std::printf("TPBots <host:port> <players> <seconds> [seed] [fuzz] [size of the server's first world]\n"), 1;
    const uint32_t cPlayers = std::strtoul(argv[2], nullptr, 10);
    const auto cEnd = Clock::now() + std::chrono::seconds(std::strtoul(argv[3], nullptr, 10));
    s_random.seed(argc > 4 ? std::strtoul(argv[4], nullptr, 10) : 1);
    const bool cFuzz = argc > 5 && std::string(argv[5]) == "fuzz";
    if (argc > 6)
        Bot::RealWorldSize = std::strtoull(argv[6], nullptr, 10);

    std::vector<std::unique_ptr<AccountState>> accounts;
    std::vector<std::unique_ptr<Bot>> bots;
    for (uint32_t i = 0; i < cPlayers; ++i)
    {
        accounts.push_back(std::make_unique<AccountState>());
        accounts.back()->Name = "bot" + std::to_string(argc > 4 ? std::strtoul(argv[4], nullptr, 10) : 1) + "x" + std::to_string(i);
        bots.push_back(std::make_unique<Bot>(argv[1], *accounts.back(), cFuzz && i >= cPlayers / 2));
    }
    // TPBots <host:port> 2 <seconds> <seed> voice <wav> ...: the first one says these to an NPC, both stand next to it
    if (argc > 6 && std::string(argv[5]) == "voice")
    {
        Bot::Resting = true;
        Bot::RealWorldSize = 0;
        size_t next = 6;
        bool hasMet = false;
        auto at = Clock::now();
        for (auto& bot : bots)
            bot->X = bot->Y = 100.f;
        while (Clock::now() < cEnd)
        {
            bool isReady = true;
            for (auto& bot : bots)
            {
                bot->Tick();
                isReady &= bot->InWorld && bot->Online && Clock::now() - bot->InWorldAt > 3s;
            }
            if (isReady && !hasMet)
            {
                hasMet = true;
                at = Clock::now() + 3s;
                bots.front()->MeetHulda();
            }
            if (hasMet && next < static_cast<size_t>(argc) && Clock::now() > at)
            {
                at = Clock::now() + 14s;
                bots.front()->Speak(argv[next++]);
            }
            std::fflush(stdout);
            std::this_thread::sleep_for(2ms);
        }
        for (const auto& [name, count] : s_counts)
            std::printf("  %s: %u\n", name.c_str(), count);
        return s_problems ? 2 : 0;
    }
    auto lastReport = Clock::now();
    while (Clock::now() < cEnd)
    {
        for (auto& bot : bots)
            bot->Tick();
        std::this_thread::sleep_for(2ms);
        if (Clock::now() - lastReport > 30s)
        {
            lastReport = Clock::now();
            uint32_t online = 0, inWorld = 0;
            for (auto& bot : bots)
            {
                online += bot->Online;
                inWorld += bot->InWorld;
            }
            std::printf("%lld s left, online %u, in the world %u, problems %u\n", static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(cEnd - lastReport).count()), online, inWorld, s_problems);
            std::fflush(stdout);
        }
    }
    Bot::Resting = true;
    for (const auto cRestEnd = Clock::now() + 4s; Clock::now() < cRestEnd; std::this_thread::sleep_for(2ms))
    {
        for (auto& bot : bots)
            bot->Tick();
    }
    // Everybody who has been there for a while knows the same about every place
    Bot* pFirst = nullptr;
    for (auto& bot : bots)
    {
        if (!bot->InWorld || !bot->Online || bot->Fuzz || Clock::now() - bot->InWorldAt < 8s)
            continue;
        if (!pFirst)
        {
            pFirst = bot.get();
            continue;
        }
        Count("compared places with someone else");
        uint32_t different = 0;
        for (const auto& [key, change] : pFirst->Areas)
        {
            const auto it = bot->Areas.find(key);
            different += it == bot->Areas.end() || !(it->second == change);
        }
        if (different || pFirst->Areas.size() != bot->Areas.size())
            Problem(bot->Account.Name + " and " + pFirst->Account.Name + " disagree about places: " + std::to_string(different) + " of " + std::to_string(pFirst->Areas.size()) + ", other has " + std::to_string(bot->Areas.size()));
    }
    uint32_t inWorld = 0;
    for (auto& bot : bots)
        inWorld += bot->InWorld;
    std::printf("END in the world %u of %u, problems %u\n", inWorld, cPlayers, s_problems);
    for (const auto& [name, count] : s_counts)
        std::printf("  %s: %u\n", name.c_str(), count);
    return s_problems ? 2 : 0;
}
