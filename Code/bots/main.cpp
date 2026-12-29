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
#include <Structs/BattleGround.h>
#include <Structs/BattleRoad.h>
#include <Structs/BattleSide.h>
#include <Structs/VoiceCodec.h>
#include <BuildInfo.h>
#include <ModPack.h>
#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <Messages/RequestModPack.h>
#include <Messages/NotifyModPackChunk.h>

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

static const char* const kPlugins[] = {"Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm", "ccBGSSSE001-Fish.esm", "TogetherDragonborn.esp", "TogetherDragonbornHome.esp"};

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

    // TPBots <host:port> 1 <seconds> <seed> mods <second>: downloads the mod pack, and connects again in the middle of it
    static inline bool Mods = false;
    uint32_t PackNumber{};
    uint32_t NextPiece{};
    uint32_t PiecesNow{};
    bool HasPack{};
    void OnPiece(const NotifyModPackChunk& acChunk)
    {
        // What a broken download already had may start a piece earlier
        if (acChunk.Index != NextPiece && !(PiecesNow == 0 && acChunk.Index <= NextPiece))
            Problem("mod pack piece " + std::to_string(acChunk.Index) + ", expected " + std::to_string(NextPiece));
        PackNumber = acChunk.Number;
        NextPiece = acChunk.Index + 1;
        ++PiecesNow;
        Count("mod pack pieces");
        HasPack = acChunk.Left == 0;
    }

    void OnConnected() override
    {
        if (Mods)
        {
            RequestModPack pack{};
            pack.PartNumber = PackNumber;
            pack.PartSize = uint64_t{NextPiece} * 48 * 1024;
            PiecesNow = 0;
            SendMessage(pack);
        }
        AuthenticationRequest request{};
        request.Version = BUILD_COMMIT;
        request.Username = String(("Bot " + Account.Name).c_str());
        uint16_t id = 0;
        const auto cHas = [&](const char* acpPlugin)
        {
            auto& entry = request.UserMods.ModList.emplace_back();
            entry.Filename = acpPlugin;
            entry.Id = id++;
            entry.IsLite = false;
        };
        for (const char* cpPlugin : kPlugins)
            cHas(cpPlugin);
        if (IsWar)
            cHas("TogetherBattles.esp");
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
        CharacterId.reset();
        Npcs.clear();
        Objects.clear();
        if (IsWar) // the server starts again in the middle of it
        {
            std::erase_if(s_men, [&](const auto& acMan) { return acMan.second.Owner == PlayerId; });
            m_townsmen.clear();
            m_coming.clear();
        }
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
        case kNotifyModPackChunk: OnPiece(*static_cast<NotifyModPackChunk*>(pMessage.get())); break;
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
            if (!IsWar && Roll(8) == 0)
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
            else if (response.Cookie == s_huldaCookie)
                s_hulda = response.ServerId;
            else if (response.Cookie == s_mikaelCookie)
                s_mikael = response.ServerId;
            else if (response.Owner)
                Npcs.push_back({response.ServerId, response.OwnershipEpoch});
            Assigned[response.Cookie] = {response.ServerId, response.OwnershipEpoch};
            Count("characters assigned");
            if (IsWar)
                OnFighter(response);
            break;
        }
        case kAssignObjectsResponse:
            for (const auto& object : static_cast<AssignObjectsResponse*>(pMessage.get())->Objects)
                Objects.push_back(object.ServerId);
            Count("objects assigned");
            break;
        case kNotifyTradeItem: ++Account.TradesGot; Count(static_cast<NotifyTradeItem*>(pMessage.get())->Returned ? "trades returned" : "trades received"); break;
        case kNotifySpawnEnemies:
            if (static_cast<NotifySpawnEnemies*>(pMessage.get())->Tag.ModId == NotifySpawnEnemies::kBattleTag)
                OnRaiders(*static_cast<NotifySpawnEnemies*>(pMessage.get()));
            else if (static_cast<NotifySpawnEnemies*>(pMessage.get())->Tag.ModId == NotifySpawnEnemies::kCaptiveTag)
                OnCaptives(*static_cast<NotifySpawnEnemies*>(pMessage.get()));
            else if (!IsWar)
                OnSpawn(*static_cast<NotifySpawnEnemies*>(pMessage.get()));
            break;
        case kNotifyBattle: OnBattle(*static_cast<NotifyBattle*>(pMessage.get())); break;
        case kNotifyDodge: Dodges.push_back(*static_cast<NotifyDodge*>(pMessage.get())); break;
        case kNotifyMount: Mounts.push_back(*static_cast<NotifyMount*>(pMessage.get())); break;
        case kNotifySettingsChange: Settings = static_cast<NotifySettingsChange*>(pMessage.get())->Settings; break;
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
            if (chat.PlayerName == "World" && SpokenAt != Clock::time_point{})
                std::printf("%s reads: %s\n", Account.Name.c_str(), cText.c_str());
            if (cText.find("pw-") != std::string::npos)
                Problem(Account.Name + ": saw a password in chat: " + cText);
            if (cText.find("damaged") != std::string::npos)
                Count("backups handed out");
            break;
        }
        case kCharacterSpawnRequest: Carries[static_cast<CharacterSpawnRequest*>(pMessage.get())->ServerId] = static_cast<CharacterSpawnRequest*>(pMessage.get())->InventoryContent; Epochs[static_cast<CharacterSpawnRequest*>(pMessage.get())->ServerId] = static_cast<CharacterSpawnRequest*>(pMessage.get())->OwnershipEpoch; Count(static_cast<CharacterSpawnRequest*>(pMessage.get())->IsPlayer ? "players seen" : "NPCs seen"); Others[static_cast<CharacterSpawnRequest*>(pMessage.get())->ServerId] = static_cast<CharacterSpawnRequest*>(pMessage.get())->IsPlayer; break;
        case kNotifyVoiceText:
        {
            const auto& voice = *static_cast<NotifyVoiceText*>(pMessage.get());
            std::printf("%s heard %u%s after %lld ms: \"%s\"\n", Account.Name.c_str(), voice.Id, voice.HasFailed ? " FAILED" : "", Since(), voice.Text.c_str());
            if (voice.Id != SpokenId)
                Problem(Account.Name + ": got the words of someone else");
            if (voice.Text.empty() || Npcs.empty())
                break;
            Tell(voice.Text.c_str(), "job:Innkeeper");
            break;
        }
        case kNotifyNpcTalk:
        {
            const auto& talk = *static_cast<NotifyNpcTalk*>(pMessage.get());
            std::printf("%s sees %u after %lld ms: \"%s\" %s\n", Account.Name.c_str(), talk.ServerId, Since(), talk.Text.c_str(), talk.Action.empty() ? "" : ("does " + std::string(talk.Action.c_str())).c_str());
            Count("things NPCs said and did");
            break;
        }
        case kNotifyJoint:
        {
            const auto& joint = *static_cast<NotifyJoint*>(pMessage.get());
            std::printf("%s sees %u hand a joint to %u after %lld ms, %u s left\n", Account.Name.c_str(), joint.FromId, joint.ToId, Since(), joint.Seconds);
            Count("joints handed over");
            break;
        }
        case kNotifyNpcVoice:
        {
            const auto& voice = *static_cast<NotifyNpcVoice*>(pMessage.get());
            Count("pieces of NPC voices");
            if (voice.Index == 0)
                Sound.clear();
            Sound.append(voice.Data.data(), voice.Data.size());
            if (voice.Index + 1 == voice.Count)
            {
                const auto cSamples = VoiceCodec::Decode(Sound);
                std::printf("%s hears %u for %zu ms\n", Account.Name.c_str(), voice.ServerId, cSamples.size() * 1000 / VoiceCodec::kRate);
                std::ofstream(Account.Name + ".raw", std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(cSamples.data()), cSamples.size() * 2);
            }
            break;
        }
        case kNotifyNpcsAway:
        {
            const auto& away = *static_cast<NotifyNpcsAway*>(pMessage.get());
            std::printf("%s: parts %u, talks over %u m", Account.Name.c_str(), away.Parts, away.TalkDistance);
            for (const auto& npc : away.Npcs)
                std::printf(", %X is %s", npc.Id.BaseId, npc.IsAway ? "away" : "back");
            std::printf("\n");
            break;
        }
        case kNotifyOwnershipTransfer:
        {
            const auto& transfer = *static_cast<NotifyOwnershipTransfer*>(pMessage.get());
            Epochs[transfer.ServerId] = transfer.OwnershipEpoch;
            std::erase_if(Npcs, [&](const auto& acNpc) { return acNpc.first == transfer.ServerId; });
            if (const auto it = s_men.find(transfer.ServerId); it != s_men.end())
                it->second.Owner = transfer.OwnerPlayerId;
            if (transfer.OwnerPlayerId == PlayerId)
            {
                Npcs.push_back({transfer.ServerId, transfer.OwnershipEpoch});
                Count("NPCs taken over");
            }
            break;
        }
        case kNotifyRemoveCharacter:
            Others.erase(static_cast<NotifyRemoveCharacter*>(pMessage.get())->ServerId);
            Gone.insert(static_cast<NotifyRemoveCharacter*>(pMessage.get())->ServerId);
            // With the player who had them. What the others can't see any more is still in the game of its owner
            if (const auto it = s_men.find(static_cast<NotifyRemoveCharacter*>(pMessage.get())->ServerId); IsWar && it != s_men.end() && it->second.Owner == PlayerId)
            {
                Count(it->second.IsDead ? "bodies the server took back" : "soldiers the server took back");
                s_men.erase(it);
                break;
            }
            if (const auto it = s_men.find(static_cast<NotifyRemoveCharacter*>(pMessage.get())->ServerId); it != s_men.end() && it->second.Owner != PlayerId && s_offline.contains(it->second.Owner))
            {
                Count("fighters gone with their player");
                s_men.erase(it);
            }
            break;
        case kNotifyDeathStateChange: Count("deaths of others seen"); break;
        case kNotifyEquipmentChanges: Dressed.push_back(*static_cast<NotifyEquipmentChanges*>(pMessage.get())); break;
        case kNotifyInventoryChanges: Moved.push_back(*static_cast<NotifyInventoryChanges*>(pMessage.get())); break;
        case kNotifyInventorySnapshot: Carries[static_cast<NotifyInventorySnapshot*>(pMessage.get())->ServerId] = static_cast<NotifyInventorySnapshot*>(pMessage.get())->CurrentInventory; ++Snapshots; break;
        case kNotifyQuestUpdate:
            Count("quest updates received");
            if (IsQuests)
                Updates.push_back(*static_cast<NotifyQuestUpdate*>(pMessage.get()));
            break;
        case kNotifyQuestState:
        {
            const auto& state = *static_cast<NotifyQuestState*>(pMessage.get());
            Count(state.JournalOnly ? "journals put in order" : "quests caught up");
            if (state.JournalOnly && state.State.Stages.empty())
                Problem(Account.Name + ": an order for the journal without anything in it");
            if (IsQuests)
                States.push_back(state);
            break;
        }
        default: break;
        }
    }

    void OnAuthenticated(const AuthenticationResponse& acResponse)
    {
        if (acResponse.Type != AuthenticationResponse::ResponseType::kAccepted)
            return Problem(Account.Name + ": refused by the server, " + std::to_string(static_cast<int>(acResponse.Type)));
        Online = true;
        Settings = acResponse.Settings;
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
        {
            Download.clear();
            InWorld = false;
        }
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
        enter.WorldSpaceId = GameId(0, s_world);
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

    // A battle for Whiterun (TPBots ... raid): everybody who stands there, in whoever's game, since all the players are in here
    struct Man
    {
        enum Part : uint8_t { kRaider, kGuard, kTownsman };
        Part Which{};
        size_t Person{};
        uint32_t Owner{};
        glm::vec3 At{};
        int32_t Health{};
        size_t Goal{};
        bool IsDead{}, IsInside{};
        bool IsCaptive{}; // gave up, or was one from the start
        bool IsGarrison{}, IsMarcher{}, IsFriend{}; // stands guard in a city that was taken, came on foot, is on the players' side
        Clock::time_point DiedAt{};

        [[nodiscard]] static bool IsPatrol(const NotifyBattle& acBattle, uint32_t aId)
        {
            return std::any_of(acBattle.Armies.begin(), acBattle.Armies.end(), [&](const auto& acArmy) { return std::find(acArmy.Members.begin(), acArmy.Members.end(), aId) != acArmy.Members.end(); });
        }
    };
    static inline bool IsWar = false;
    static inline bool IsAway = false; // nobody's game has the city's people
    static inline bool IsStaying = false; // and nobody goes in to help
    static inline float s_pace = 110.f; // of an army, units a second
    static inline uint32_t s_toKill = 0; // on the road
    static inline size_t s_city = 0;
    static const BattleGround& Ground() { return BattleGround::All()[s_city]; }
    static inline uint32_t s_world = 0x3C;
    static inline std::map<uint32_t, Man> s_men;
    static inline std::set<uint32_t> s_offline; // players who left
    static inline uint32_t s_killed[3]{};
    static inline size_t s_most = 0;
    static inline Clock::time_point s_firstRaider{};

    static glm::vec3 ToVec(const BattleGround::Point& acPoint) { return {static_cast<float>(acPoint.X), static_cast<float>(acPoint.Y), static_cast<float>(acPoint.Z)}; }
    static float Away(const glm::vec3& acA, const glm::vec3& acB) { return std::hypot(acA.x - acB.x, acA.y - acB.y); }
    static void Walk(glm::vec3& aAt, const glm::vec3& acTo, float aStep)
    {
        const float cAway = Away(aAt, acTo);
        aAt = cAway <= aStep ? acTo : aAt + (acTo - aAt) * (aStep / cAway);
    }

    void Assign(const Man& acMan, const GameId& acReference, const GameId& acBase, const GameId& acWorld, const GameId& acCell, const GameId& acTag)
    {
        AssignCharacterRequest request{};
        request.Cookie = ++Cookie + 1;
        request.ReferenceId = acReference;
        request.FormId = acBase;
        request.WorldSpaceId = acWorld;
        request.CellId = acCell;
        request.Position = acMan.At;
        request.SpawnTag = acTag;
        m_coming[request.Cookie] = acMan;
        SendMessage(request);
    }

    void OnFighter(const AssignCharacterResponse& acResponse)
    {
        const auto it = m_coming.find(acResponse.Cookie);
        if (it == m_coming.end())
            return;
        Man man = it->second;
        m_coming.erase(it);
        if (man.Which == Man::kTownsman)
            m_townsmen[man.Person] = acResponse.ServerId;
        if (!acResponse.Owner)
            return;
        man.Owner = PlayerId;
        man.IsDead = acResponse.IsDead;
        s_men.insert_or_assign(acResponse.ServerId, man);
        size_t standing = 0;
        for (const auto& [id, other] : s_men)
            standing += !other.IsDead && !other.IsInside;
        s_most = std::max(s_most, standing);
    }

    void OnRaiders(const NotifySpawnEnemies& acSpawn)
    {
        const glm::vec3 cAt(acSpawn.Position.x, acSpawn.Position.y, acSpawn.Position.z);
        // The game says no to a place next to its player, and the server has to ask again. It knows where everybody is, so that is rare
        if (Away(cAt, {X, Y, 0.f}) < 2500.f || Away(cAt, {X, Y, 0.f}) > 14000.f)
        {
            Count("groups refused");
            if (Away(cAt, {X, Y, 0.f}) < 1500.f)
                Problem("fighters " + std::to_string(Away(cAt, {X, Y, 0.f})) + " away from the player who has to make them, who is at " + std::to_string(X) + " " + std::to_string(Y));
            return;
        }
        uint32_t count = 0;
        for (const auto& member : acSpawn.Members)
        {
            count += member.Count;
            if (member.Count == 0 || member.Count > 6 || member.BaseId.ModId != std::size(kPlugins))
                Problem("odd fighters: " + std::to_string(member.Count) + " of mod " + std::to_string(member.BaseId.ModId));
            for (uint32_t i = 0; i < std::min(member.Count, 6u); ++i)
            {
                Man man{};
                const auto cWho = BattleSide::WhoIs(member.BaseId.BaseId);
                if (!cWho || cWho->Side >= BattleSide::All().size())
                    Problem("a soldier nobody knows: " + std::to_string(member.BaseId.BaseId));
                man.Which = acSpawn.Tag.BaseId & 1 ? Man::kGuard : Man::kRaider;
                man.IsMarcher = acSpawn.Tag.BaseId >= 1u << 11;
                man.IsFriend = cWho && cWho->Is == BattleSide::kFriend;
                man.IsGarrison = !man.IsMarcher && cWho && cWho->Is == BattleSide::kHolder;
                s_counts[(cWho ? std::string(BattleSide::All()[cWho->Side].cpKey) + " " : std::string()) + (!cWho ? "?" : cWho->Is == BattleSide::kRaider ? "raiders" : cWho->Is == BattleSide::kFriend ? "friends" : cWho->Is == BattleSide::kHolder ? "holders" : "foes")]++;
                if (cWho && cWho->Kind >= BattleSide::kCaptain)
                    s_counts[cWho->Kind == BattleSide::kLord ? "lords" : BattleSide::IsCaptain(cWho->Kind) ? "captains" : (cWho->Kind & ~BattleSide::kBetter) >= BattleSide::kElite ? "elites" : "better armor"]++;
                man.At = cAt + glm::vec3(static_cast<float>(Roll(600)) - 300.f, static_cast<float>(Roll(600)) - 300.f, 0.f);
                man.Health = 170;
                Assign(man, GameId(0xFFFFFFFF, 0x800 + Roll(1000000)), member.BaseId, acSpawn.WorldSpaceId, GameId(0, 0x1000), acSpawn.Tag);
            }
        }
        if (acSpawn.Tag.BaseId >= 1u << 11)
            s_counts["on the road, asked for"] += count;
        else if (!(acSpawn.Tag.BaseId & 1))
        {
            if (s_firstRaider == Clock::time_point{})
                s_firstRaider = Clock::now();
            if (Clock::now() - s_firstRaider < 5s)
                s_counts["raiders in the first 5 seconds"] += count;
            if (Clock::now() - s_firstRaider < 20s)
                s_counts["raiders in the first 20 seconds"] += count;
            s_counts["raiders asked for"] += count;
        }
        else
            s_counts["guards asked for"] += count;
        if (acSpawn.WorldSpaceId.BaseId != s_world && acSpawn.WorldSpaceId.BaseId != 0x3C)
            Problem("fighters in a world nobody is in");
    }

    // Those who gave up before, at work or in the jail
    void OnCaptives(const NotifySpawnEnemies& acSpawn)
    {
        for (const auto& member : acSpawn.Members)
        {
            const auto cWho = BattleSide::WhoIs(member.BaseId.BaseId);
            if (!cWho || cWho->Is != BattleSide::kPrisoner || member.Count != 1)
                Problem("an odd captive: " + std::to_string(member.BaseId.BaseId));
            Man man{};
            man.Which = Man::kGuard;
            man.IsCaptive = true;
            man.IsGarrison = true; // not let go by itself
            man.Health = 170;
            man.At = {acSpawn.Position.x, acSpawn.Position.y, acSpawn.Position.z};
            Count("captives asked for");
            Assign(man, GameId(0xFFFFFFFF, 0x800 + Roll(1000000)), member.BaseId, acSpawn.WorldSpaceId, GameId(0, 0x1000), acSpawn.Tag);
        }
    }
    void OnBattle(const NotifyBattle& acBattle)
    {
        for (const auto& captive : acBattle.Captives)
        {
            const auto it = s_men.find(captive.Id);
            if (it == s_men.end())
                continue;
            if (!it->second.IsCaptive)
                Count("soldiers who gave up");
            it->second.IsCaptive = true;
            if (!captive.Kneels && !std::exchange(it->second.IsGarrison, true))
                Count("of them captives after the battle");
        }
        const bool cIsNew = acBattle.State != Battle.State;
        const auto cNow = Clock::now();
        if (acBattle.State == 1 || acBattle.State == 2) // told every second
        {
            if (HeardAt != Clock::time_point{})
                s_longestWait = std::max(s_longestWait, cNow - HeardAt);
            HeardAt = cNow;
        }
        Battle = acBattle;
        if (cIsNew && acBattle.State == 1)
            HasSeenEnd = false;
        if (cIsNew)
            std::printf("%s: battle is in state %u, %u of %u raiders and %u of %u guards left\n", Account.Name.c_str(), acBattle.State, acBattle.AttackersLeft, acBattle.Attackers, acBattle.DefendersLeft, acBattle.Defenders);
        if (acBattle.State > 2)
            HasSeenEnd = true;
    }

    // Twice a second: what the game does with those it has
    void Fight()
    {
        const BattleGround& ground = Ground();
        const bool cIsOn = Battle.State == 1 || Battle.State == 2;
        // The people of the city, at home
        if (m_townsmen.empty() && !IsAway)
        {
            m_townsmen.resize(ground.People.size());
            for (size_t i = 0; i < ground.People.size(); ++i)
            {
                Man man{};
                man.Which = Man::kTownsman;
                man.Person = i;
                man.Health = 50;
                man.IsInside = true;
                man.At = ToVec(ground.People[i].Door);
                Assign(man, GameId(0, ground.People[i].Id), GameId(0, 0x13000 + static_cast<uint32_t>(i)), {}, GameId(0, 0x2000 + static_cast<uint32_t>(i)), {});
            }
        }
        // How smooth it is with so many around: the last one has a slow computer
        if (Clock::now() >= NextFrames)
        {
            NextFrames = Clock::now() + 5s;
            const auto cStanding = std::count_if(s_men.begin(), s_men.end(), [](const auto& acMan) { return !acMan.second.IsDead && !acMan.second.IsInside; });
            RequestBattle frames{};
            frames.City = static_cast<uint8_t>(s_city);
            frames.Frames = static_cast<uint8_t>(std::min<int64_t>(60, (IsSlow ? 1900 : 4200) / std::max<int64_t>(cStanding, 1)));
            frames.CityWorld = GameId(0, s_world);
            SendMessage(frames);
        }
        // Around the market and the gate
        Walk(m_me, m_to, cIsOn ? 180.f : 0.f);
        if (Away(m_me, m_to) < 10.f && cIsOn && !IsStaying)
            m_to = ToVec(ground.Goals[Roll(static_cast<uint32_t>(ground.Goals.size()))]);
        X = m_me.x;
        Y = m_me.y;
        if (cIsOn || Roll(10) == 0)
            EnterWorld();

        ClientReferencesMoveRequest move{};
        move.Tick = GetClock().GetCurrentTick();
        const auto cAdd = [&](uint32_t aId, const glm::vec3& acAt, bool aIsInside)
        {
            auto& update = move.Updates[aId];
            update.CellId = aIsInside ? GameId(0, ground.Inside.CellId) : GameId(0, 0x1000);
            update.WorldSpaceId = aIsInside ? GameId{} : GameId(0, s_world);
            update.Position = acAt;
        };
        if (CharacterId)
            cAdd(*CharacterId, m_me, false);

        const auto cNow = Clock::now();
        Man* pVictim = nullptr;
        float nearest = 1500.f;
        std::vector<uint32_t> done;
        for (auto& [id, man] : s_men)
        {
            if (man.Which == (AreWeAttacking() ? Man::kGuard : Man::kRaider) && !man.IsFriend && !man.IsDead && !man.IsCaptive && Away(man.At, m_me) < nearest)
            {
                nearest = Away(man.At, m_me);
                pVictim = &man;
            }
            if (man.Owner != PlayerId)
                continue;
            if (!man.IsDead && man.Health <= 0)
            {
                man.IsDead = true;
                man.DiedAt = cNow;
                ++s_killed[man.Which];
                RequestDeathStateChange death{};
                death.Id = id;
                death.OwnershipEpoch = EpochOf(id);
                death.IsDead = true;
                SendMessage(death);
                Count("kills sent");
            }
            if (man.IsCaptive && !man.IsDead)
            {
                cAdd(id, man.At, false);
                continue;
            }
            const BattleRoad* pRoad = man.IsMarcher && !man.IsDead && (!cIsOn || man.IsPatrol(Battle, id)) ? RoadOf(id, man) : nullptr;
            if (pRoad)
            {
                const double cWay = pRoad->Find(man.At.x, man.At.y, 0., pRoad->GetLength()) + s_pace / 2.f;
                const auto cPlace = pRoad->At(cWay);
                Walk(man.At, {cPlace.X, cPlace.Y, cPlace.Z}, s_pace * .55f);
                man.At.z = cPlace.Z;
                cAdd(id, man.At, false);
                continue;
            }
            if (man.IsDead || !cIsOn)
            {
                // Bodies are cleared away after a while, and everybody else once it's over
                if (man.Which != Man::kTownsman && (man.IsDead ? cNow - man.DiedAt > 20s : HasSeenEnd && !man.IsGarrison && !man.IsMarcher))
                    done.push_back(id);
                continue;
            }
            if (man.Which == Man::kTownsman)
            {
                const uint8_t cFate = man.Person < Battle.People.size() ? Battle.People[man.Person] : 0;
                if (cFate == 1 && man.IsInside)
                    man.IsInside = false; // out of the door
                if (cFate == 2)
                    man.IsInside = true; // through the door
                if (cFate != 1)
                    continue;
                Walk(man.At, ToVec(ground.Shelter), 180.f);
                cAdd(id, man.At, Away(man.At, ToVec(ground.Shelter)) < 100.f);
                continue;
            }
            // Whoever is closest, or on through the city
            Man* pEnemy = nullptr;
            float away = 2200.f;
            for (auto& [_, other] : s_men)
            {
                if (other.Which == Man::kTownsman && !Battle.CanChildrenDie && ground.People[other.Person].IsChild)
                    continue; // nobody goes for them
                if (other.IsDead || other.IsInside || other.IsCaptive || (other.Which == Man::kRaider) == (man.Which == Man::kRaider) || Away(other.At, man.At) >= away)
                    continue;
                away = Away(other.At, man.At);
                pEnemy = &other;
            }
            if (pEnemy && away < 150.f)
                pEnemy->Health -= static_cast<int32_t>(8 + Roll(12));
            else if (pEnemy)
                Walk(man.At, pEnemy->At, 190.f);
            else if (man.Which == Man::kRaider)
            {
                Walk(man.At, ToVec(ground.Goals[man.Goal]), 190.f);
                if (Away(man.At, ToVec(ground.Goals[man.Goal])) < 50.f)
                    man.Goal = man.Goal + 1 < ground.Goals.size() ? man.Goal + 1 : Roll(3) ? man.Goal : 1 + Roll(static_cast<uint32_t>(ground.Goals.size()) - 1); // most of them stay at the top
            }
            else // they hold what is closest to them, like in the game
            {
                const auto cClosest = std::min_element(ground.Goals.begin(), ground.Goals.end(), [&](const auto& acA, const auto& acB) { return Away(ToVec(acA), man.At) < Away(ToVec(acB), man.At); });
                if (Away(man.At, ToVec(*cClosest)) > 400.f)
                    Walk(man.At, ToVec(*cClosest), 190.f);
            }
            cAdd(id, man.At, false);
        }
        if (pVictim && !cIsOn && s_killed[Man::kRaider] < s_toKill && Roll(2))
            pVictim->Health = 0; // on the road
        if (pVictim && cIsOn && Roll(2))
            pVictim->Health -= 60; // the player's own sword
        SendMessage(move);
        for (const uint32_t cId : done)
        {
            RequestOwnershipTransfer let{};
            let.ServerId = cId;
            let.OwnershipEpoch = EpochOf(cId);
            SendMessage(let);
            s_men.erase(cId);
            Count("fighters let go");
        }
    }

    [[nodiscard]] bool AreWeAttacking() const { return Battle.AreWeAttacking; }
    // Where somebody who came on foot walks along, as the server says
    [[nodiscard]] const BattleRoad* RoadOf(uint32_t aId, const Man& acMan) const
    {
        for (const auto& army : Battle.Armies)
        {
            const bool cIsPatrol = army.Which >= NotifyBattle::Army::kPatrol;
            if (cIsPatrol ? std::find(army.Members.begin(), army.Members.end(), aId) != army.Members.end() : !acMan.IsPatrol(Battle, aId) && (army.Which == NotifyBattle::Army::kFriends) == acMan.IsFriend)
                return BattleRoad::Of(army.From, army.To);
        }
        return nullptr;
    }

    uint32_t EpochOf(uint32_t aId) const
    {
        for (const auto& [id, epoch] : Npcs)
        {
            if (id == aId)
                return epoch;
        }
        const auto it = Epochs.find(aId);
        return it == Epochs.end() ? 0 : it->second;
    }

    static inline Clock::duration s_longestWait{};
    Clock::time_point HeardAt{};
    NotifyBattle Battle{};
    std::vector<NotifyDodge> Dodges;
    std::vector<NotifyMount> Mounts;
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> Assigned; // id and epoch by cookie
    ServerSettings Settings{};
    bool HasSeenEnd{}, IsSlow{};
    Clock::time_point NextFrames{};
    std::map<uint32_t, Man> m_coming; // by cookie
    std::vector<uint32_t> m_townsmen;
    glm::vec3 m_me{}, m_to{};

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
        s_huldaCookie = request.Cookie;
        request.ReferenceId = GameId(0, 0x1A66C);
        request.WorldSpaceId = GameId(0, 0x3C);
        request.CellId = GameId(0, 0x1000);
        request.Position = glm::vec3(X, Y, 100.f);
        SendMessage(request);
        // And Mikael, for the two of them to talk
        request.Cookie = ++Cookie + 1;
        s_mikaelCookie = request.Cookie;
        request.ReferenceId = GameId(0, 0x1A670);
        SendMessage(request);
    }

    void Tell(const std::string& acText, const char* acpTraits)
    {
        const uint32_t cNpc = s_hulda ? s_hulda : Npcs.empty() ? 0 : Npcs.front().first;
        if (acText == "joint" || acText == "stolen joint") // from this player to Hulda, or from her when she may be someone else's
        {
            RequestJoint joint{};
            joint.FromId = acText == "joint" ? CharacterId.value_or(0) : cNpc;
            joint.ToId = acText == "joint" ? cNpc : CharacterId.value_or(0);
            joint.Form = GameId(0, 0x1C6D6);
            joint.Seconds = 9999;
            std::printf("%s hands a joint from %u to %u\n", Account.Name.c_str(), joint.FromId, joint.ToId);
            SpokenAt = Clock::now();
            SendMessage(joint);
            return;
        }
        std::printf("%s to %u: \"%s\"\n", Account.Name.c_str(), cNpc, acText.c_str());
        SpokenAt = Clock::now();
        RequestNpcTalk talk{};
        talk.ServerId = cNpc;
        talk.Text = acText.c_str();
        talk.Name = "Hulda";
        talk.Race = "Nord";
        talk.IsFemale = true;
        talk.PlayerRace = "Nord";
        talk.Place = "The Bannered Mare, Whiterun";
        talk.Traits = acpTraits;
        // "fight Take 200 gold and let me go": to a guard who attacks this player
        if (acText.rfind("fight ", 0) == 0)
        {
            talk.Text = acText.substr(6).c_str();
            talk.Traits = "guard,attacks,bounty:40,gold:5000,job:Warrior";
            talk.IsFighting = true;
        }
        talk.Carries = "joint";
        talk.Has = "3133B:3,6F993:9";
        talk.Places = "quiet:20001,2CC62,252CD";
        if (acText == "first" || acText == "chat") // they start by themselves
        {
            talk.Text = "is close by";
            talk.IsEvent = true;
            talk.IsFirst = acText == "first";
            if (acText == "chat")
            {
                talk.OtherId = s_mikael;
                talk.OtherName = "Mikael";
                talk.OtherRace = "Nord";
                talk.OtherTraits = "job:Bard";
            }
        }
        // "daily:chop", "daily:forge" and "daily:order": what a game asks by itself
        if (acText.rfind("daily:", 0) == 0)
        {
            talk.IsEvent = true;
            talk.Places = "block:7A1B2,forge:1A2AD";
            if (acText != "daily:chop")
                talk.Traits = "job:Blacksmith";
            if (acText == "daily:order") // Mikael is the smith for once
            {
                talk.Traits = "job:Innkeeper";
                talk.OtherId = s_mikael;
                talk.OtherName = "Mikael";
                talk.OtherRace = "Nord";
                talk.OtherTraits = "job:Blacksmith";
            }
        }
        SendMessage(talk);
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

    static Vector<QuestState::Role> RandomRoles()
    {
        Vector<QuestState::Role> roles{};
        for (uint32_t i = 0; i < Roll(4); ++i)
            roles.push_back({static_cast<uint16_t>(Roll(6)), GameId(0, 0x1A66C + Roll(8))});
        return roles;
    }

    // TPBots <host:port> 3 <seconds> <seed> quests
    static inline bool IsQuests = false;
    std::vector<NotifyQuestUpdate> Updates;
    std::vector<NotifyQuestState> States;

    void QuestUpdate(const GameId& acQuest, uint8_t aStatus, uint16_t aStage, const Vector<QuestState::Role>& acRoles = {})
    {
        RequestQuestUpdate update{};
        update.Id = acQuest;
        update.Status = aStatus;
        update.Stage = aStage;
        update.ClientQuestType = 2;
        update.Roles = acRoles;
        SendMessage(update);
    }

    void QuestReport(const GameId& acQuest, bool aIsRunning, const Vector<uint16_t>& acStages, const Vector<uint16_t>& acJournal, const Vector<QuestState::Role>& acRoles)
    {
        RequestQuestState report{};
        report.State.Id = acQuest;
        report.State.QuestType = 2;
        report.State.Running = aIsRunning;
        report.State.Completed = !aIsRunning;
        report.State.Stages = acStages;
        report.State.Journal = acJournal;
        report.State.Roles = acRoles;
        SendMessage(report);
    }

    // TPBots <host:port> 2 <seconds> <seed> pause
    std::set<uint32_t> Gone; // taken away by the server

    void Pause(bool aIsPaused, const Vector<uint32_t>& acIdle = {})
    {
        RequestGamePause pause{};
        pause.IsPaused = aIsPaused;
        pause.Idle = acIdle;
        SendMessage(pause);
    }

    void StandAt(float aX)
    {
        X = Y = aX;
        EnterWorld();
        if (!CharacterId)
            return;
        ClientReferencesMoveRequest move{};
        move.Tick = GetClock().GetCurrentTick();
        auto& update = move.Updates[*CharacterId];
        update.CellId = GameId(0, 0x1000);
        update.WorldSpaceId = GameId(0, 0x3C);
        update.Position = glm::vec3(X, Y, 100.f);
        SendMessage(move);
    }

    // TPBots <host:port> 3 <seconds> <seed> clothes
    std::map<uint32_t, Inventory> Carries; // what the server says somebody has
    std::vector<NotifyEquipmentChanges> Dressed;
    std::vector<NotifyInventoryChanges> Moved;
    uint32_t Snapshots = 0;
    void Meet(const GameId& acReference, const Inventory& acBelongings = {})
    {
        AssignCharacterRequest request{};
        request.CurrentActorData.InitialInventory = acBelongings;
        request.Cookie = ++Cookie + 1;
        request.ReferenceId = acReference;
        request.FormId = GameId(0, 0x39CF0);
        request.WorldSpaceId = GameId(0, 0x3C);
        request.CellId = GameId(0, 0x1000);
        request.Position = glm::vec3(X, Y, 100.f);
        SendMessage(request);
    }

    void AskFor(uint32_t aId)
    {
        RequestOwnershipClaim claim{};
        claim.ServerId = aId;
        claim.ExpectedOwnershipEpoch = EpochOf(aId);
        claim.ForCrime = true;
        SendMessage(claim);
    }

    void MeetAt(const GameId& acReference, float aX)
    {
        const float cX = X;
        X = Y = aX;
        Meet(acReference);
        X = Y = cX;
    }

    void Claim(uint32_t aId)
    {
        RequestOwnershipClaim claim{};
        claim.ServerId = aId;
        claim.ExpectedOwnershipEpoch = EpochOf(aId);
        SendMessage(claim);
    }

    // How the game says it: the first stages come before the start
    void StartsOver(const GameId& acQuest)
    {
        QuestUpdate(acQuest, RequestQuestUpdate::StageUpdate, 0);
        QuestUpdate(acQuest, RequestQuestUpdate::StageUpdate, 1);
        QuestUpdate(acQuest, RequestQuestUpdate::Started, 1, {{1, GameId(0, 0x1A66C)}});
    }
    void LetGo(uint32_t aId, OwnershipReleaseReason aReason)
    {
        RequestOwnershipTransfer let{};
        let.ServerId = aId;
        let.OwnershipEpoch = EpochOf(aId);
        let.Reason = aReason;
        SendMessage(let);
    }

    bool Runs(const Vector<uint32_t>& acIds) const
    {
        return std::all_of(acIds.begin(), acIds.end(), [&](uint32_t aId) { return std::any_of(Npcs.begin(), Npcs.end(), [&](const auto& acNpc) { return acNpc.first == aId; }); });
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
            auto& update = move.Updates[*CharacterId];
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
            if (quest.Status == RequestQuestUpdate::Started)
                quest.Roles = RandomRoles();
            SendMessage(quest);
            if (Roll(2))
                break;
            RequestQuestState state{};
            state.State.Id = quest.Id;
            state.State.QuestType = quest.ClientQuestType;
            state.State.Running = Roll(3) != 0;
            state.State.Completed = !state.State.Running;
            for (uint32_t i = 0; i < Roll(6); ++i)
            {
                state.State.Stages.push_back(static_cast<uint16_t>(Roll(30) * 10));
                if (Roll(2))
                    state.State.Journal.push_back(state.State.Stages.back());
            }
            if (Roll(8) == 0)
                state.State.Journal.push_back(static_cast<uint16_t>(Roll(65536))); // a line of a stage nobody has
            state.State.Roles = RandomRoles();
            SendMessage(state);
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
            // In trouble with someone another player has
            for (const auto& [id, isPlayer] : Others)
            {
                if (isPlayer || Roll(3))
                    continue;
                RequestOwnershipClaim claim{};
                claim.ServerId = id;
                claim.ExpectedOwnershipEpoch = Epochs[id];
                claim.ForCrime = true;
                SendMessage(claim);
                Count("NPCs asked for");
                break;
            }
            if (Roll(3) == 0)
            {
                Vector<uint32_t> idle;
                for (const auto& [id, epoch] : Npcs)
                {
                    if (Roll(3))
                        idle.push_back(id);
                }
                Pause(Roll(2) != 0, idle);
                Count("maps opened or closed");
            }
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
    uint32_t UploadId{}, UploadAt{}, PlayerId{}, Cookie{1};
    std::optional<uint32_t> CharacterId; // the first one on a server is number 0
    std::vector<std::pair<uint32_t, uint32_t>> Npcs;
    std::vector<uint32_t> Objects;
    std::map<uint32_t, bool> Others;
    std::map<uint32_t, uint32_t> Epochs;
    std::map<std::tuple<uint32_t, uint32_t, uint8_t>, AreaChange> Areas;
    uint32_t SpokenId{};
    std::string Sound;
    static inline uint32_t s_hulda = 0, s_huldaCookie = 0, s_mikael = 0, s_mikaelCookie = 0;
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
    if (argc == 2 && std::string(argv[1]) == "start") // what the game does before it starts, with LOCALAPPDATA somewhere else
        return ModPack::OnStart(), 0;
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
    if (argc > 6 && std::string(argv[5]) == "mods")
    {
        Bot::Mods = true;
        Bot& bot = *bots.front();
        const auto cStart = Clock::now();
        auto again = cStart + std::chrono::seconds(std::strtoul(argv[6], nullptr, 10));
        auto next = cStart + 5s;
        uint32_t last = 0;
        bot.Connect(bot.Host);
        while (Clock::now() < cEnd && !bot.HasPack)
        {
            bot.Update();
            if (Clock::now() >= again)
            {
                again = cEnd + 1h;
                std::printf("connecting again at piece %u\n", bot.NextPiece);
                bot.Connect(bot.Host);
            }
            if (Clock::now() >= next)
            {
                next += 5s;
                std::printf("piece %u, %u KB/s\n", bot.NextPiece, (bot.NextPiece - last) * 48 / 5);
                std::fflush(stdout);
                last = bot.NextPiece;
            }
            std::this_thread::sleep_for(5ms);
        }
        std::printf("%s, %u problems\n", bot.HasPack ? "has the whole pack" : "time is up", s_problems);
        return s_problems != 0;
    }
    // TPBots <host:port> 2 <seconds> <seed> voice <wav> ...: the first one says these to an NPC, everyone stands next to it
    // ... talk <text> ...: typed. +text: all of them at once
    const bool cIsTalk = argc > 6 && std::string(argv[5]) == "talk";
    if (cIsTalk || (argc > 6 && std::string(argv[5]) == "voice"))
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
                const std::string cWhat = argv[next++];
                if (!cIsTalk)
                    bots.front()->Speak(cWhat);
                for (auto& bot : bots)
                {
                    if (cIsTalk && (bot == bots.front() || cWhat[0] == '+'))
                        bot->Tell(cWhat[0] == '+' ? cWhat.substr(1) : cWhat, "job:Mercenary,cango,level:25,unseen");
                }
            }
            std::fflush(stdout);
            std::this_thread::sleep_for(2ms);
        }
        for (const auto& [name, count] : s_counts)
            std::printf("  %s: %u\n", name.c_str(), count);
        return s_problems ? 2 : 0;
    }
    // TPBots <host:port> 2 <seconds> <seed> circles: the leader's game keeps losing somebody
    if (argc > 5 && std::string(argv[5]) == "circles" && cPlayers >= 2)
    {
        Bot::Resting = true;
        Bot::RealWorldSize = 0;
        for (auto& bot : bots)
            bot->X = bot->Y = 500.f;
        const auto cCheck = [](bool aIsRight, const char* acpWhat) { std::printf("%s: %s\n", aIsRight ? "right" : "WRONG", acpWhat); if (!aIsRight) Problem(acpWhat); };
        const uint32_t cBase = 0x70000 + (Roll(200) << 8);
        const GameId cElk(0, cBase), cFlyer(0, cBase + 1);
        Bot *pLeader = nullptr, *pOther = nullptr;
        uint32_t elk = 0, flyer = 0, got = 0, met = 0, turn = 0, gotLate = 0, metLate = 0;
        constexpr uint32_t cTurns = 40;
        int step = 0;
        auto at = Clock::now();
        const auto cNewest = [](const Bot& acBot, uint32_t aNot) { return acBot.Npcs.empty() || acBot.Npcs.back().first == aNot ? 0u : acBot.Npcs.back().first; };
        while (Clock::now() < cEnd && step < 6)
        {
            bool isReady = true;
            for (auto& bot : bots)
            {
                bot->Tick();
                isReady &= bot->InWorld && bot->Online && bot->CharacterId && Clock::now() - bot->InWorldAt > 3s;
            }
            std::this_thread::sleep_for(2ms);
            if (!isReady || Clock::now() < at)
                continue;
            at = Clock::now() + 300ms;
            switch (step)
            {
            case 0:
                pLeader = bots[0]->Holder ? bots[0].get() : bots[1].get();
                pOther = bots[0]->Holder ? bots[1].get() : bots[0].get();
                pLeader->Npcs.clear();
                pOther->Npcs.clear();
                pLeader->StandAt(500.f);
                pOther->StandAt(700.f);
                ++step;
                at = Clock::now() + 2s;
                break;
            case 1:
                pOther->Meet(cElk);
                ++step;
                at = Clock::now() + 2s;
                break;
            case 2:
                if (!elk)
                {
                    elk = cNewest(*pOther, 0);
                    cCheck(elk != 0, "an elk in the other game");
                }
                // Found, taken over, lost, found...
                if (pLeader->Runs({elk}))
                {
                    ++got;
                    gotLate += turn > 25;
                    pLeader->LetGo(elk, OwnershipReleaseReason::Relinquish);
                }
                else
                    pLeader->Meet(cElk);
                if (++turn < cTurns)
                    break;
                std::printf("  the leader got the elk %u times in %u turns\n", got, cTurns);
                cCheck(got >= 3 && got <= 5 && gotLate == 0, "the elk goes back and forth a few times, then stays with the other one");
                cCheck(pOther->Runs({elk}) && !pLeader->Runs({elk}) && !pOther->Gone.count(elk), "and is still there");
                pOther->StandAt(40000.f);
                turn = 0;
                ++step;
                at = Clock::now() + 2s;
                break;
            case 3:
                // Somebody at the edge: too far from the other player for the server, though that game has them
                if (!flyer || pOther->Gone.count(flyer))
                {
                    if (const uint32_t cNew = cNewest(*pOther, flyer ? flyer : elk); cNew && cNew != elk && !pOther->Gone.count(cNew))
                        flyer = cNew;
                    else
                    {
                        ++met;
                        metLate += turn > 25;
                        pOther->MeetAt(cFlyer, 500.f);
                    }
                }
                else if (pLeader->Runs({flyer}))
                    pLeader->LetGo(flyer, OwnershipReleaseReason::Relinquish);
                else
                    pLeader->Claim(flyer);
                if (++turn < cTurns)
                    break;
                std::printf("  the one at the edge was made anew %u times in %u turns\n", met, cTurns);
                cCheck(met >= 3 && met <= 5 && metLate == 0, "the one at the edge is made anew a few times, then stays with the other one");
                cCheck(pOther->Runs({flyer}) && !pOther->Gone.count(flyer), "and is still there too");
                pOther->LetGo(flyer, OwnershipReleaseReason::Relinquish);
                ++step;
                at = Clock::now() + 2s;
                break;
            case 4:
                cCheck(pLeader->Runs({flyer}), "with nobody else there, the leader gets them all the same");
                ++step;
                break;
            case 5: ++step; break;
            }
            std::fflush(stdout);
        }
        if (step < 6)
            Problem("time was up at step " + std::to_string(step));
        std::printf("END circles, problems %u\n", s_problems);
        return s_problems ? 2 : 0;
    }
    // TPBots <host:port> 3 <seconds> <seed> clothes: a guard with six uniforms, dressed, shot at and tidied up; the third comes later
    if (argc > 5 && std::string(argv[5]) == "clothes" && cPlayers >= 3)
    {
        Bot::Resting = true;
        Bot::RealWorldSize = 0;
        const auto cCheck = [](bool aIsRight, const char* acpWhat) { std::printf("%s: %s\n", aIsRight ? "right" : "WRONG", acpWhat); if (!aIsRight) Problem(acpWhat); };
        constexpr uint32_t cHelmet = 0x21615, cCuirass = 0x2150D, cBoots = 0x86981, cShield = 0x21514, cSteel = 0x13954, cArrow = 0x1397F, cSword = 0x12EB7;
        const auto cItem = [](uint32_t aId, int32_t aCount, bool aWorn = false)
        {
            Inventory::Entry entry{};
            entry.BaseId = GameId(0, aId);
            entry.Count = aCount;
            entry.ExtraWorn = aWorn;
            return entry;
        };
        // How many of each, and how many of them are on
        using Counts = std::map<uint32_t, std::pair<int32_t, int32_t>>;
        const auto cCounts = [](const Inventory& acInventory)
        {
            Counts counts;
            for (const auto& entry : acInventory.Entries)
            {
                counts[entry.BaseId.BaseId].first += entry.Count;
                counts[entry.BaseId.BaseId].second += entry.IsWorn() ? entry.Count : 0;
            }
            return counts;
        };
        const auto cHas = [&](Bot* apBot, uint32_t aId) { const auto it = apBot->Carries.find(aId); return it == apBot->Carries.end() ? Counts{} : cCounts(it->second); };
        const auto cPrint = [&](const char* acpWho, const Counts& acCounts)
        {
            std::printf("  %s:", acpWho);
            for (const auto& [id, count] : acCounts)
                std::printf(" %X x%d (%d on)", id, count.first, count.second);
            std::printf("\n");
        };

        Bot *pOwner = bots[0].get(), *pOther = bots[1].get(), *pLate = bots[2].get();
        const GameId cGuard(0, 0x70000 + (Roll(200) << 8) + 0x57);
        Inventory belongings;
        belongings.Entries = {cItem(cHelmet, 6), cItem(cCuirass, 6), cItem(cBoots, 6), cItem(cShield, 2), cItem(cSteel, 2), cItem(cArrow, 60, true), cItem(cSword, 1, true)};
        Counts wanted = cCounts(belongings);
        uint32_t guard = 0;
        int step = 0;
        auto at = Clock::now();
        for (auto& bot : bots)
            bot->X = bot->Y = 500.f;
        while (Clock::now() < cEnd && step < 7)
        {
            bool isReady = true;
            for (auto& bot : bots)
            {
                bot->Tick();
                isReady &= bot->InWorld && bot->Online && bot->CharacterId && Clock::now() - bot->InWorldAt > 3s;
            }
            std::this_thread::sleep_for(2ms);
            if (!isReady || Clock::now() < at)
                continue;
            at = Clock::now() + 2s;
            switch (step++)
            {
            case 0:
                pOwner->Npcs.clear();
                pOwner->StandAt(500.f);
                pOther->StandAt(700.f);
                pLate->StandAt(90000.f);
                break;
            case 1: pOwner->Meet(cGuard, belongings); break;
            case 2:
            {
                guard = pOwner->Npcs.empty() ? 0 : pOwner->Npcs.back().first;
                cCheck(guard != 0, "a guard with six uniforms");
                cCheck(cHas(pOther, guard) == wanted, "the other one sees everything the guard has");
                cCheck(!pLate->Carries.count(guard), "the third is too far away to see them");
                // Puts on one of the six helmets, a cuirass and boots; only what's on goes along
                RequestEquipmentChanges dress{};
                dress.ServerId = guard;
                dress.OwnershipEpoch = pOwner->Npcs.empty() ? 0 : pOwner->Npcs.back().second;
                dress.ItemId = GameId(0, cHelmet);
                dress.Count = 1;
                dress.CurrentInventory.Entries = {cItem(cHelmet, 1, true), cItem(cCuirass, 1, true), cItem(cBoots, 1, true), cItem(cArrow, 60, true), cItem(cSword, 1, true)};
                pOther->Dressed.clear();
                pOwner->SendMessage(dress);
                belongings.UpdateEquipment(dress.CurrentInventory);
                wanted = cCounts(belongings);
                break;
            }
            case 3:
            {
                cCheck(pOther->Dressed.size() == 1 && pOther->Dressed.front().ServerId == guard, "the other one hears about it once");
                cCheck(!pOther->Dressed.empty() && cCounts(pOther->Dressed.front().CurrentInventory) == Counts{{cHelmet, {1, 1}}, {cCuirass, {1, 1}}, {cBoots, {1, 1}}, {cArrow, {60, 60}}, {cSword, {1, 1}}}, "with everything that is on");
                // An arrow is shot: the list has 60 with "on", the change comes without. And something that was never there goes.
                RequestInventoryChanges shot{};
                shot.ServerId = guard;
                shot.OwnershipEpoch = pOwner->Npcs.empty() ? 0 : pOwner->Npcs.back().second;
                pOther->Moved.clear();
                for (const auto& cGone : {cItem(cArrow, -1), cItem(0x3EADD, -3), cItem(cSword, 1), cItem(cSword, -1)})
                {
                    shot.Item = cGone;
                    pOwner->SendMessage(shot);
                }
                wanted[cArrow] = {59, 59};
                break;
            }
            case 4:
                cCheck(pOther->Moved.size() == 4, "the other one hears about the arrow and the rest");
                pLate->StandAt(600.f);
                break;
            case 5:
            {
                cPrint("the third sees", cHas(pLate, guard));
                cPrint("should be     ", wanted);
                cCheck(cHas(pLate, guard) == wanted, "whoever comes later sees 59 arrows, one helmet of six on, and nothing below zero");
                // Somebody the guard doesn't belong to can't tidy up
                RequestInventorySnapshot tidy{};
                tidy.ServerId = guard;
                tidy.OwnershipEpoch = pOwner->Npcs.empty() ? 0 : pOwner->Npcs.back().second;
                tidy.Spares = 99;
                pOther->SendMessage(tidy);
                // The game of the owner can
                TiltedPhoques::Map<GameId, uint32_t> slots{{GameId(0, cHelmet), 0x1002}, {GameId(0, cCuirass), 0x4}, {GameId(0, cBoots), 0x80}, {GameId(0, cShield), 0x200}};
                tidy.CurrentInventory = pLate->Carries[guard];
                tidy.Spares = tidy.CurrentInventory.TakeOutSpares(slots);
                std::printf("  %u pieces too many\n", tidy.Spares);
                cCheck(tidy.Spares == 16, "five uniforms and a shield too many");
                pOther->Snapshots = pLate->Snapshots = 0;
                pOwner->SendMessage(tidy);
                for (const uint32_t cId : {cHelmet, cCuirass, cBoots})
                    wanted[cId] = {1, 1};
                wanted[cShield] = {1, 0};
                break;
            }
            case 6:
                cPrint("now the third sees", cHas(pLate, guard));
                cCheck(pOther->Snapshots == 1 && pLate->Snapshots == 1, "both hear about it once, and nothing from the wrong one");
                cCheck(cHas(pOther, guard) == wanted && cHas(pLate, guard) == wanted, "one uniform is left, it is on, and the two steel helmets a player left are still there");
                break;
            }
            std::fflush(stdout);
        }
        if (step < 7)
            Problem("time was up at step " + std::to_string(step));
        std::printf("END clothes, problems %u\n", s_problems);
        return s_problems ? 2 : 0;
    }
    // TPBots <host:port> 2 <seconds, 150 or more> <seed> again: a quest that is done, and starts again from its beginning
    if (argc > 5 && std::string(argv[5]) == "again" && cPlayers >= 2)
    {
        Bot::IsQuests = Bot::Resting = true;
        Bot::RealWorldSize = 0;
        Bot &first = *bots[0], &second = *bots[1];
        const GameId cQuest(0, 0x25251 + (Roll(200) << 8));
        const auto cCheck = [](bool aIsRight, const char* acpWhat) { std::printf("%s: %s\n", aIsRight ? "right" : "WRONG", acpWhat); if (!aIsRight) Problem(acpWhat); };
        const auto cForget = [&] { for (auto& bot : bots) { bot->Updates.clear(); bot->States.clear(); } };
        const auto cTold = [&](const Bot& acBot, uint16_t aStage) {
            return std::any_of(acBot.States.begin(), acBot.States.end(), [&](const auto& acState) { return !acState.JournalOnly && acState.State.Id == cQuest && std::find(acState.State.Stages.begin(), acState.State.Stages.end(), aStage) != acState.State.Stages.end(); });
        };
        const Vector<QuestState::Role> cRoles{{1, GameId(0, 0x1A66C)}};
        int step = 0;
        auto at = Clock::now();
        while (Clock::now() < cEnd && step < 9)
        {
            bool isReady = true;
            for (auto& bot : bots)
            {
                bot->Tick();
                // For a minute and a half after coming in the server takes a quest that's over for one from an old world
                isReady &= bot->InWorld && bot->Online && Clock::now() - bot->InWorldAt > 93s;
            }
            std::this_thread::sleep_for(2ms);
            if (!isReady || Clock::now() < at)
                continue;
            at = Clock::now() + 1500ms;
            switch (step++)
            {
            case 0:
                first.StartsOver(cQuest);
                second.StartsOver(cQuest);
                break;
            case 1:
                first.QuestUpdate(cQuest, RequestQuestUpdate::StageUpdate, 200);
                first.QuestUpdate(cQuest, RequestQuestUpdate::Stopped, 200);
                second.QuestUpdate(cQuest, RequestQuestUpdate::Stopped, 200);
                break;
            case 2:
                first.StartsOver(cQuest);
                second.StartsOver(cQuest);
                break;
            case 3:
                cForget();
                first.QuestReport(cQuest, true, {0, 1}, {}, cRoles);
                second.QuestReport(cQuest, true, {0, 1}, {}, cRoles);
                break;
            case 4:
                cCheck(!cTold(first, 200) && !cTold(second, 200), "done again: nobody gets the ending of the last time");
                first.QuestUpdate(cQuest, RequestQuestUpdate::StageUpdate, 100);
                break;
            case 5:
                cForget();
                first.QuestReport(cQuest, true, {0, 1, 100}, {}, cRoles);
                second.QuestReport(cQuest, true, {0, 1}, {}, cRoles);
                break;
            case 6:
                cCheck(cTold(second, 100) && !cTold(second, 200) && !cTold(first, 200), "whoever is behind this time still gets what's missing");
                first.QuestUpdate(cQuest, RequestQuestUpdate::StageUpdate, 200);
                first.QuestUpdate(cQuest, RequestQuestUpdate::Stopped, 200);
                // The other game was still on its way through it
                second.QuestUpdate(cQuest, RequestQuestUpdate::StageUpdate, 0);
                break;
            case 7:
                second.QuestUpdate(cQuest, RequestQuestUpdate::Stopped, 1);
                cForget();
                at = Clock::now() + 500ms;
                break;
            case 8:
                second.QuestReport(cQuest, true, {0, 1}, {}, cRoles);
                at = Clock::now();
                for (const auto cUntil = Clock::now() + 1500ms; Clock::now() < cUntil;)
                {
                    for (auto& bot : bots)
                        bot->Tick();
                    std::this_thread::sleep_for(2ms);
                }
                cCheck(cTold(second, 200) && !second.States.back().State.Running, "a late first stage doesn't make it start over: whoever still has it gets the ending");
                break;
            }
            std::fflush(stdout);
        }
        if (step < 9)
            Problem("time was up at step " + std::to_string(step));
        std::printf("END again, problems %u\n", s_problems);
        return s_problems ? 2 : 0;
    }
    // TPBots <host:port> 2 <seconds> <seed> pause: a game stands still, and the people it runs go on in the other one
    if (argc > 5 && std::string(argv[5]) == "pause" && cPlayers >= 2)
    {
        Bot::Resting = true;
        Bot::RealWorldSize = 0;
        Bot &first = *bots[0], &second = *bots[1];
        for (auto& bot : bots)
            bot->X = bot->Y = 500.f;
        const auto cCheck = [](bool aIsRight, const char* acpWhat) { std::printf("%s: %s\n", aIsRight ? "right" : "WRONG", acpWhat); if (!aIsRight) Problem(acpWhat); };
        const uint32_t cBase = 0x60000 + (Roll(200) << 8);
        Vector<uint32_t> n; // the people, server ids
        int step = 0;
        constexpr int cSteps = 15;
        auto at = Clock::now();
        while (Clock::now() < cEnd && step < cSteps)
        {
            bool isReady = true;
            for (auto& bot : bots)
            {
                bot->Tick();
                isReady &= bot->InWorld && bot->Online && bot->CharacterId && Clock::now() - bot->InWorldAt > 3s;
            }
            std::this_thread::sleep_for(2ms);
            if (!isReady || Clock::now() < at)
                continue;
            at = Clock::now() + 2500ms;
            switch (step++)
            {
            case 0:
                first.Npcs.clear();
                first.StandAt(500.f);
                second.StandAt(700.f);
                for (uint32_t i = 0; i < 4; ++i)
                    first.Meet(GameId(0, cBase + i));
                first.Meet(GameId(0xFFFFFFFF, 0x800 + Roll(1000000))); // one the game made up on the way
                break;
            case 1:
                for (const auto& [id, epoch] : first.Npcs)
                    n.push_back(id);
                cCheck(n.size() == 5, "five people in the first game");
                if (n.size() != 5)
                    step = cSteps;
                break;
            case 2: first.Pause(true, {n[0], n[1], n[2], n[4]}); break;
            case 3:
                cCheck(second.Runs({n[0], n[1], n[2], n[4]}) && first.Runs({n[3]}) && !second.Runs({n[3]}), "it stands still: the others go on in the second game, who has business there stays");
                first.AskFor(n[0]);
                second.LetGo(n[1], OwnershipReleaseReason::DeclineGrant);
                break;
            case 4:
                cCheck(second.Runs({n[0]}), "a game that stands still gets nobody");
                cCheck(first.Runs({n[1]}) && !second.Runs({n[1]}), "one the second game hasn't got comes back, and isn't sent again right away");
                second.LetGo(n[2], OwnershipReleaseReason::Relinquish);
                break;
            case 5:
                cCheck(first.Runs({n[2]}) || second.Runs({n[2]}), "somebody let go of isn't lost, even if only a game that stands still is left");
                second.Pause(true, {n[0]});
                break;
            case 6: first.Pause(true, {n[3]}); break;
            case 7:
                cCheck(first.Runs({n[3]}) && second.Runs({n[0]}), "both stand still: nothing changes");
                second.Pause(false);
                break;
            case 8:
                cCheck(second.Runs({n[0], n[3]}), "the second one goes on, and gets who waited");
                first.Pause(false);
                break;
            case 9:
                cCheck(second.Runs({n[0], n[3]}) && first.Runs({n[1]}), "the first one goes on: nobody changes back");
                first.AskFor(n[0]);
                break;
            case 10:
                cCheck(first.Runs({n[0]}), "and can ask for people again");
                // walking away takes everybody out of sight, that's no loss
                cCheck(std::none_of(n.begin(), n.end(), [&](uint32_t aId) { return first.Gone.count(aId) || second.Gone.count(aId); }), "nobody was taken away while both were there");
                for (const Bot* pBot : {&first, &second})
                {
                    for (const uint32_t cId : pBot->Gone)
                        std::printf("  also taken away, not one of the five: %X (players %X and %X)\n", cId, first.CharacterId.value_or(0), second.CharacterId.value_or(0));
                }
                second.StandAt(60000.f);
                break;
            case 11: first.Pause(true, {n[0], n[1]}); break;
            case 12:
                cCheck(first.Runs({n[0], n[1]}), "nobody close: they stay");
                second.StandAt(700.f);
                break;
            case 13:
                cCheck(second.Runs({n[0]}), "somebody comes by: they go on there");
                first.Pause(false);
                break;
            case 14:
                for (const uint32_t cId : n)
                    cCheck(first.Runs({cId}) != second.Runs({cId}), "everybody is still there, in one game");
                break;
            }
            std::fflush(stdout);
        }
        if (step < cSteps)
            Problem("time was up at step " + std::to_string(step));
        std::printf("END pause, problems %u\n", s_problems);
        return s_problems ? 2 : 0;
    }
    // TPBots <host:port> 3 <seconds> <seed> quests: who a quest is about, and the order of the journal
    if (argc > 5 && std::string(argv[5]) == "quests" && cPlayers >= 3)
    {
        Bot::IsQuests = Bot::Resting = true;
        Bot::RealWorldSize = 0;
        Bot &first = *bots[0], &second = *bots[1], &third = *bots[2];
        const GameId cQuest(0, 0x4E4E1 + (Roll(200) << 8));
        const Vector<QuestState::Role> cFirst{{1, GameId(0, 0x1A66C)}, {5, GameId(0, 0x1A670)}}, cOther{{1, GameId(0, 0x1A67B)}, {5, GameId(0, 0x1A670)}};
        const Vector<uint16_t> cInOrder{10, 20}, cWrong{20, 10}, cStages{0, 10, 20};
        const auto cForget = [&] { for (auto& bot : bots) { bot->Updates.clear(); bot->States.clear(); } };
        const auto cSame = [](Vector<QuestState::Role> aLeft, const Vector<QuestState::Role>& acRight) { std::sort(aLeft.begin(), aLeft.end(), [](const auto& acA, const auto& acB) { return acA.Index < acB.Index; }); return aLeft == acRight; };
        const auto cCheck = [](bool aIsRight, const char* acpWhat) { std::printf("%s: %s\n", aIsRight ? "right" : "WRONG", acpWhat); if (!aIsRight) Problem(acpWhat); };
        const auto cJournals = [](const Bot& acBot) { return std::count_if(acBot.States.begin(), acBot.States.end(), [](const auto& acState) { return acState.JournalOnly; }); };
        int step = 0;
        auto at = Clock::now();
        while (Clock::now() < cEnd && step < 10)
        {
            bool isReady = true;
            for (auto& bot : bots)
            {
                bot->Tick();
                isReady &= bot->InWorld && bot->Online && Clock::now() - bot->InWorldAt > 3s;
            }
            std::this_thread::sleep_for(2ms);
            if (!isReady || Clock::now() < at)
                continue;
            at = Clock::now() + 2s;
            switch (step++)
            {
            case 0:
                cForget(); // what they got at login
                first.QuestUpdate(cQuest, RequestQuestUpdate::Started, 0, cFirst);
                break;
            case 1:
                cCheck(second.Updates.size() == 1 && cSame(second.Updates[0].Roles, cFirst) && third.Updates.size() == 1, "the others hear who the quest is about");
                cForget();
                // Started at the same moment, with somebody else in it
                second.QuestUpdate(cQuest, RequestQuestUpdate::Started, 0, cOther);
                break;
            case 2:
                cCheck(first.Updates.size() == 1 && cSame(first.Updates[0].Roles, cFirst), "the first one counts");
                cForget();
                first.QuestReport(cQuest, true, {0}, {}, cFirst);
                second.QuestReport(cQuest, true, {0}, {}, cOther);
                break;
            case 3:
                cCheck(second.States.size() == 1 && cSame(second.States[0].State.Roles, cFirst) && first.States.empty(), "the one with somebody else in it is told, the other not");
                cForget();
                first.QuestUpdate(cQuest, RequestQuestUpdate::StageUpdate, 10);
                first.QuestUpdate(cQuest, RequestQuestUpdate::StageUpdate, 20);
                break;
            case 4:
                cForget();
                first.QuestReport(cQuest, true, cStages, cInOrder, cFirst);
                second.QuestReport(cQuest, true, cStages, cWrong, cFirst);
                third.QuestReport(cQuest, true, cStages, cInOrder, cFirst);
                break;
            case 5:
                cCheck(cJournals(second) == 1 && second.States.back().State.Stages == cStages && cJournals(first) == 0 && cJournals(third) == 0, "only the journal with the old line last is put in order");
                cForget();
                second.QuestReport(cQuest, true, cStages, cInOrder, cFirst);
                break;
            case 6:
                cCheck(first.States.empty() && second.States.empty() && third.States.empty(), "then it's quiet");
                cForget();
                first.QuestUpdate(cQuest, RequestQuestUpdate::Stopped, 20);
                break;
            case 7:
                cForget();
                first.QuestReport(cQuest, false, cStages, cInOrder, {});
                third.QuestReport(cQuest, false, cStages, cWrong, {});
                break;
            case 8:
                cCheck(cJournals(third) >= 1 && cJournals(first) == 0 && std::none_of(third.States.begin(), third.States.end(), [](const auto& acState) { return !acState.JournalOnly; }), "also when the quest is over");
                cForget();
                // Comes in later, and knows nothing of it
                second.QuestReport(cQuest, false, {}, {}, {});
                break;
            case 9: cCheck(second.States.empty() && first.States.empty(), "a game without it is left alone"); break;
            }
            std::fflush(stdout);
        }
        if (step < 10)
            Problem("time was up at step " + std::to_string(step));
        std::printf("END quests, problems %u\n", s_problems);
        return s_problems ? 2 : 0;
    }
    // TPBots <host:port> 3 40 <seed> moves: the server needs Gameplay:bDodge and Gameplay:sQuickCast = someone, BOT<seed>x1
    if (argc > 5 && std::string(argv[5]) == "moves" && cPlayers >= 3)
    {
        Bot::IsQuests = Bot::Resting = true;
        Bot::RealWorldSize = 0;
        for (auto& bot : bots)
            bot->X = bot->Y = 100.f;
        Bot &first = *bots[0], &second = *bots[1];
        const auto cCheck = [](bool aIsRight, const char* acpWhat) { std::printf("%s: %s\n", aIsRight ? "right" : "WRONG", acpWhat); if (!aIsRight) Problem(acpWhat); };
        int step = 0;
        auto at = Clock::now();
        while (Clock::now() < cEnd && step < 4)
        {
            bool isReady = true;
            for (auto& bot : bots)
            {
                bot->Tick();
                isReady &= bot->InWorld && bot->Online && bot->CharacterId && Clock::now() - bot->InWorldAt > 3s;
            }
            std::this_thread::sleep_for(2ms);
            if (!isReady || Clock::now() < at)
                continue;
            at = Clock::now() + 2s;
            RequestDodge dodge{};
            switch (step++)
            {
            case 0:
                cCheck(first.Settings.DodgeEnabled && second.Settings.DodgeEnabled, "everybody may dodge");
                cCheck(!first.Settings.QuickCastEnabled && second.Settings.QuickCastEnabled, "only who is on the list casts with the hotkeys");
                dodge.Where = RequestDodge::kBack;
                first.SendMessage(dodge);
                break;
            case 1:
                cCheck(second.Dodges.size() == 1 && second.Dodges[0].Where == RequestDodge::kBack && second.Dodges[0].ActorId == first.CharacterId, "the other one sees it, and who it is");
                cCheck(first.Dodges.empty(), "the one who dodges isn't told");
                second.Dodges.clear();
                dodge.Where = 7;
                first.SendMessage(dodge);
                break;
            case 2:
                cCheck(second.Dodges.empty(), "a way that doesn't exist goes nowhere");
                dodge.Where = RequestDodge::kLeft;
                second.SendMessage(dodge);
                break;
            case 3: cCheck(first.Dodges.size() == 1 && first.Dodges[0].Where == RequestDodge::kLeft, "the other way round"); break;
            }
            std::fflush(stdout);
        }
        if (step < 4)
            Problem("time was up at step " + std::to_string(step));
        std::printf("END moves, problems %u\n", s_problems);
        return s_problems ? 2 : 0;
    }
    // TPBots <host:port> 3 60 <seed> riders: a soldier on a horse, for somebody who's there, somebody who comes later and somebody who takes over
    if (argc > 5 && std::string(argv[5]) == "riders" && cPlayers >= 3)
    {
        Bot::IsQuests = Bot::Resting = true;
        Bot::RealWorldSize = 0;
        for (auto& bot : bots)
            bot->X = bot->Y = 100.f;
        const auto cCheck = [](bool aIsRight, const char* acpWhat) { std::printf("%s: %s\n", aIsRight ? "right" : "WRONG", acpWhat); if (!aIsRight) Problem(acpWhat); };
        constexpr uint32_t cRiderCookie = 7001, cHorseCookie = 7002, cChairCookie = 7003;
        std::pair<uint32_t, uint32_t> rider, horse;
        const auto cSaw = [&](Bot& aBot, uint8_t aKind) { return std::count_if(aBot.Mounts.begin(), aBot.Mounts.end(), [&](const NotifyMount& acMount) { return acMount.Kind == aKind && acMount.RiderId == rider.first && acMount.MountId == horse.first; }); };
        const auto cSend = [&](Bot& aBot, uint8_t aKind, uint32_t aRider, uint32_t aRiderEpoch, uint32_t aMount, uint32_t aMountEpoch) {
            MountRequest request{};
            request.Kind = aKind;
            request.RiderId = aRider;
            request.RiderOwnershipEpoch = aRiderEpoch;
            request.MountId = aMount;
            request.MountOwnershipEpoch = aMountEpoch;
            aBot.SendMessage(request);
        };
        int step = 0;
        auto at = Clock::now();
        while (Clock::now() < cEnd && step < 8)
        {
            bool isReady = true;
            for (size_t i = 0; i < bots.size(); ++i)
            {
                if (i == 2 && step < 4) // comes later
                    continue;
                bots[i]->Tick();
                if (i == 0 && step > 6) // is gone
                    continue;
                isReady &= bots[i]->InWorld && bots[i]->Online && bots[i]->CharacterId && Clock::now() - bots[i]->InWorldAt > 3s;
            }
            std::this_thread::sleep_for(2ms);
            if (!isReady || Clock::now() < at)
                continue;
            at = Clock::now() + 5s;
            Bot &first = *bots[0], &second = *bots[1];
            switch (step++)
            {
            case 0:
                for (const uint32_t cCookie : {cRiderCookie, cHorseCookie, cChairCookie})
                {
                    AssignCharacterRequest request{};
                    request.Cookie = cCookie;
                    request.ReferenceId = GameId(0xFFFFFFFF, 0x900000 + cCookie);
                    request.FormId = GameId(0, cCookie == cHorseCookie ? 0x23AB2 : 0x3053F);
                    request.WorldSpaceId = GameId(0, 0x3C);
                    request.CellId = GameId(0, 0x1000);
                    request.Position = glm::vec3(first.X, first.Y, 100.f);
                    request.IsMount = cCookie == cHorseCookie;
                    first.SendMessage(request);
                }
                break;
            case 1:
                rider = first.Assigned[cRiderCookie];
                horse = first.Assigned[cHorseCookie];
                cCheck(rider.second && horse.second, "the rider and the horse are known");
                cSend(first, MountRequest::kRides, first.Assigned[cChairCookie].first, first.Assigned[cChairCookie].second, rider.first, rider.second); // nobody rides a man
                cSend(first, MountRequest::kRides, rider.first, rider.second, horse.first, horse.second);
                break;
            case 2:
                cCheck(cSaw(second, MountRequest::kRides) >= 1, "whoever is there sees the rider, again and again");
                cCheck(static_cast<size_t>(cSaw(second, MountRequest::kRides)) == second.Mounts.size(), "and nobody else on a horse");
                cCheck(first.Mounts.empty(), "the one whose rider it is isn't told");
                cSend(second, MountRequest::kGotOff, rider.first, rider.second, 0, 0);
                second.Mounts.clear();
                break;
            case 3:
                cCheck(cSaw(second, MountRequest::kRides) >= 1 && cSaw(second, MountRequest::kGotOff) == 0, "nobody else can take the rider off");
                break;
            case 4:
                cCheck(cSaw(*bots[2], MountRequest::kRides) >= 1, "whoever comes later sees the rider too");
                cSend(first, MountRequest::kGotOff, rider.first, rider.second, 0, 0);
                second.Mounts.clear();
                bots[2]->Mounts.clear();
                break;
            case 5:
                cCheck(cSaw(second, MountRequest::kGotOff) == 1 && cSaw(*bots[2], MountRequest::kGotOff) == 1, "everybody sees them get off");
                cCheck(second.Mounts.size() == 1 || second.Mounts.back().Kind == MountRequest::kGotOff, "and after that nothing more");
                cSend(first, MountRequest::kRides, rider.first, rider.second, horse.first, horse.second);
                break;
            case 6:
                std::printf("%s leaves\n", first.Account.Name.c_str());
                first.Leaving = true;
                first.Close();
                first.NextConnect = Clock::now() + 60s;
                break;
            case 7:
            {
                const auto cHas = [](const Bot& acBot, uint32_t aId) { return std::any_of(acBot.Npcs.begin(), acBot.Npcs.end(), [&](const auto& acNpc) { return acNpc.first == aId; }); };
                Bot& third = *bots[2];
                cCheck((cHas(second, rider.first) && cHas(second, horse.first)) || (cHas(third, rider.first) && cHas(third, horse.first)), "rider and horse go on in the same game");
                Bot& other = cHas(second, rider.first) ? third : second;
                cCheck(!other.Mounts.empty() && other.Mounts.back().Kind == MountRequest::kRides, "and the other one still sees them");
                break;
            }
            }
            std::fflush(stdout);
        }
        if (step < 8)
            Problem("time was up at step " + std::to_string(step));
        std::printf("END riders, problems %u\n", s_problems);
        return s_problems ? 2 : 0;
    }
    // TPBots <host:port> <players> <seconds> <seed> war <city> <closed or open> <where they come from> <percent of the way the first one stands at> <kills on the way> [away] [leave] [hang or hangs]:
    // hang: all games stand still for 90 s in the middle of it, hangs: only the last one
    // the others stand in the city, or with "away" far from everything. The army itself comes from the server's window (/battle march)
    if (argc > 10 && std::string(argv[5]) == "war")
    {
        const auto cHasWord = [&](const char* acpWord) { return std::any_of(argv + 11, argv + argc, [&](const char* acpArg) { return std::string(acpArg) == acpWord; }); };
        Bot::IsWar = Bot::Resting = true;
        Bot::IsAway = cHasWord("away");
        Bot::IsStaying = cHasWord("stay");
        Bot::RealWorldSize = 0;
        Bot::s_city = BattleGround::Find(argv[6]);
        if (Bot::s_city >= BattleGround::All().size())
            return std::printf("there's no city called %s\n", argv[6]), 1;
        const BattleGround& ground = Bot::Ground();
        Bot::s_world = std::string(argv[7]) == "open" ? 0x3C : ground.WorldId;
        const BattleRoad* pRoad = BattleRoad::Of(std::strtoul(argv[8], nullptr, 10), Bot::s_city);
        if (!pRoad)
            return std::printf("there's no road from there\n"), 1;
        Bot::s_toKill = std::strtoul(argv[10], nullptr, 10);
        const auto cMyPlace = pRoad->At(pRoad->GetLength() * std::strtod(argv[9], nullptr) / 100.);
        bots.back()->IsSlow = true;
        for (auto& bot : bots)
        {
            const bool cIsFirst = bot == bots.front();
            bot->m_me = bot->m_to = Bot::IsAway ? glm::vec3(20000.f, -80000.f, 0.f) : cIsFirst || Bot::IsStaying ? glm::vec3(cMyPlace.X, cMyPlace.Y, cMyPlace.Z) : Bot::ToVec(ground.Goals[1]);
            bot->X = bot->m_me.x;
            bot->Y = bot->m_me.y;
        }
        bool hasLeft = !cHasWord("leave") || cPlayers < 2;
        auto nextStep = Clock::now(), nextLine = nextStep, beganAt = Clock::time_point{}, overAt = beganAt;
        uint32_t onTheWay = 0;
        bool wasHung = false;
        while (Clock::now() < cEnd && (overAt == Clock::time_point{} || Clock::now() - overAt < 90s)) // long enough to see who stands guard afterwards
        {
            const auto cNow = Clock::now();
            const auto cSince = beganAt == Clock::time_point{} ? 0s : std::chrono::duration_cast<std::chrono::seconds>(cNow - beganAt);
            const bool cHangs = (cHasWord("hang") || cHasWord("hangs")) && cSince >= 60s && cSince < 150s;
            const auto cIsHung = [&](const auto& acBot) { return cHangs && (cHasWord("hang") || acBot == bots.back()); };
            if (!wasHung && cHangs)
                std::printf("HANGS now, %u raiders left\n", bots.front()->Battle.AttackersLeft);
            if (wasHung && !cHangs)
                std::printf("GOES ON, %u raiders left\n", bots.front()->Battle.AttackersLeft);
            wasHung = cHangs;
            for (auto& bot : bots)
            {
                if (!cIsHung(bot))
                    bot->Tick();
            }
            if (cNow >= nextStep)
            {
                nextStep = cNow + 500ms;
                for (auto& bot : bots)
                {
                    if (bot->InWorld && bot->Online && !cIsHung(bot))
                        bot->Fight();
                }
            }
            Bot& last = *bots.back();
            const Bot& sees = last.Battle.State || !bots.front()->Battle.State ? last : *bots.front();
            const bool cIsOn = sees.Battle.State == 1 || sees.Battle.State == 2;
            if (cIsOn && beganAt == Clock::time_point{})
                beganAt = cNow;
            if (beganAt == Clock::time_point{})
                onTheWay = Bot::s_killed[0];
            if (overAt == Clock::time_point{} && sees.HasSeenEnd)
                overAt = cNow;
            // The game of the last one closes in the middle of it, with everybody it had
            if (!hasLeft && beganAt != Clock::time_point{} && cNow - beganAt > 60s)
            {
                hasLeft = true;
                std::printf("%s leaves\n", last.Account.Name.c_str());
                Bot::s_offline.insert(last.PlayerId);
                last.Leaving = true;
                last.Close();
                last.m_townsmen.clear();
                last.m_coming.clear();
                last.NextConnect = cNow + 40s;
            }
            if (cNow >= nextLine)
            {
                nextLine = cNow + 10s;
                size_t walking = 0, standing[3]{}, garrison = 0, bodies = 0;
                double least = 1e9, most = 0.;
                for (const auto& [id, man] : Bot::s_men)
                {
                    garrison += !man.IsDead && man.IsGarrison;
                    ++(man.IsDead ? bodies : standing[man.Which]);
                    if (man.IsDead || !man.IsMarcher || Bot::Man::IsPatrol(bots.front()->Battle, id))
                        continue;
                    ++walking;
                    const double cWay = 100. * pRoad->Find(man.At.x, man.At.y, 0., pRoad->GetLength()) / pRoad->GetLength();
                    least = std::min(least, cWay);
                    most = std::max(most, cWay);
                }
                std::printf("%4lld s left: states", static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(cEnd - cNow).count()));
                for (auto& bot : bots)
                    std::printf(" %u%s", bot->Battle.State, bot->Online ? "" : "(offline)");
                std::printf(", around the first one");
                for (const auto& army : bots.front()->Battle.Armies)
                    std::printf(" %s%s %u from %u to %u", BattleSide::All()[army.Side].cpKey, army.Which >= NotifyBattle::Army::kPatrol ? "' patrol" : "", army.Count, army.From, army.To);
                std::printf(", on foot %zu between %.1f and %.1f %%, attackers %u of %u, defenders %u of %u, hold %u %%, raiders %zu guards %zu of them %zu garrison, bodies %zu, killed %u raiders %u guards %u people, belongs to %u\n", walking, walking ? least : 0., most, sees.Battle.AttackersLeft, sees.Battle.Attackers,
                    sees.Battle.DefendersLeft, sees.Battle.Defenders, sees.Battle.Hold, standing[0], standing[1], garrison, bodies, Bot::s_killed[0], Bot::s_killed[1], Bot::s_killed[2], Bot::s_city < sees.Battle.Owners.size() ? sees.Battle.Owners[Bot::s_city] : 255u);
            }
            std::fflush(stdout);
            std::this_thread::sleep_for(2ms);
        }
        const Bot& witness = bots.back()->HasSeenEnd ? *bots.back() : *bots.front();
        const NotifyBattle& end = witness.Battle;
        if (!Bot::IsAway)
        {
            if (!witness.HasSeenEnd)
                Problem("the battle never ended");
            else if (end.Attackers - end.AttackersLeft != Bot::s_killed[0] - onTheWay)
                Problem("the server counted " + std::to_string(end.Attackers - end.AttackersLeft) + " dead raiders, there were " + std::to_string(Bot::s_killed[0] - onTheWay));
            if (const auto cDead = static_cast<uint32_t>(std::count(end.People.begin(), end.People.end(), uint8_t{3})); witness.HasSeenEnd && cDead != Bot::s_killed[2])
                Problem("the server counted " + std::to_string(cDead) + " dead people, there were " + std::to_string(Bot::s_killed[2]));
        }
        for (auto& bot : bots)
        {
            if (bot->Battle.Relations.empty() && bot->Battle.Owners.size() != BattleGround::All().size())
                Problem(bot->Account.Name + " doesn't know whose cities they are");
            std::printf("%s: gold %u, things received %u\n", bot->Account.Name.c_str(), bot->Battle.Gold, bot->Account.TradesGot);
        }
        if (Bot::s_most > 128)
            Problem("too many at once");
        std::printf("END state %u, %u came to the city, killed on the way %u, there %u raiders, %u guards, %u people; most at once %zu; problems %u\n", end.State, end.Attackers, onTheWay, Bot::s_killed[0] - onTheWay, Bot::s_killed[1], Bot::s_killed[2], Bot::s_most, s_problems);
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
