#include <Services/NpcTalkService.h>
#include <Services/WorldStoreService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <ChatMessageTypes.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifyNpcVoice.h>
#include <Messages/NotifyVoiceText.h>
#include <Messages/RequestNpcTalk.h>
#include <Messages/RequestVoice.h>
#include <Setting.h>
#include <Structs/VoiceCodec.h>

#include <httplib.h>
#include <set>
#include <thread>

namespace
{
Console::Setting uHelperPort{"TalkingNpcs:uHelperPort", "Port of the program on this PC that answers for NPCs (npchelper.py uses 8350). 0 turns talking NPCs off", 0u};

constexpr uint32_t kMaxWaiting = 2;
constexpr size_t kMaxText = 500;
constexpr uint32_t kMostGold = 200;
constexpr size_t kVoiceChunk = 32 * 1024;
constexpr size_t kMaxVoice = VoiceCodec::kRate / 2 * 21; // the longest a game sends is 20 seconds

std::string Cut(const String& acText, size_t aMax) noexcept
{
    size_t size = std::min(acText.size(), aMax);
    while (size && size < acText.size() && (static_cast<uint8_t>(acText[size]) & 0xC0) == 0x80)
        --size; // not half a letter
    return std::string(acText.c_str(), size);
}

std::string FromBase64(const std::string& acText) noexcept
{
    static constexpr char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(acText.size() / 4 * 3);
    uint32_t bits = 0;
    int count = 0;
    for (const char c : acText)
    {
        const char* cpAt = c ? std::strchr(kLetters, c) : nullptr;
        if (!cpAt)
            break;
        bits = (bits << 6) | static_cast<uint32_t>(cpAt - kLetters);
        if ((count += 6) >= 8)
            out.push_back(static_cast<char>((bits >> (count -= 8)) & 0xFF));
    }
    return out;
}

bool HasWord(const String& acList, const char* acpWord) noexcept
{
    const std::string cList = "," + std::string(acList.c_str()) + ",";
    return cList.find(fmt::format(",{},", acpWord)) != std::string::npos;
}

// The helper only proposes, this is what an NPC can do at all. Children do nothing of the kind, whatever the AI says.
bool IsAllowed(const std::string& acAction, bool aIsChild, bool aIsGuard) noexcept
{
    static const std::set<std::string> s_kinds{"joint", "blunt", "bong", "gourd pipe", "long pipe", "bone pipe"};
    if (aIsChild)
        return false;
    // Small jobs: paid by hand, and what they asked for goes to them
    uint32_t item = 0, count = 0, gold = 0;
    char rest = 0;
    if (std::sscanf(acAction.c_str(), "paid %u%c", &gold, &rest) == 1)
        return gold <= kMostGold;
    if (std::sscanf(acAction.c_str(), "trade %x %u %u%c", &item, &count, &gold, &rest) == 3)
        return item && item < 0x800000 && count && count <= 20 && gold <= kMostGold;
    for (const std::string cWhose : {"smoke theirs ", "smoke own ", "take "})
    {
        if (acAction.rfind(cWhose, 0) == 0)
            return s_kinds.count(acAction.substr(cWhose.size())) != 0;
    }
    return acAction == "follow" || acAction == "come" || acAction == "stay" || acAction == "fight" || (acAction == "arrest" && aIsGuard);
}
} // namespace

NpcTalkService::NpcTalkService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_talkConnection = aDispatcher.sink<PacketEvent<RequestNpcTalk>>().connect<&NpcTalkService::OnTalk>(this);
    m_voiceConnection = aDispatcher.sink<PacketEvent<RequestVoice>>().connect<&NpcTalkService::OnVoice>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&NpcTalkService::OnUpdate>(this);
}

void NpcTalkService::OnTalk(const PacketEvent<RequestNpcTalk>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    Player* pPlayer = acMessage.pPlayer;
    const auto cPort = uHelperPort.value_as<uint16_t>();
    if (!cPort || packet.Text.empty() || packet.Name.empty())
        return;

    auto& store = m_world.GetWorldStoreService();
    if (!pPlayer->GetCharacter() || (store.IsEnabled() && !store.IsInWorld(pPlayer)))
        return;

    const auto cEntity = static_cast<entt::entity>(packet.ServerId);
    if (!m_world.valid(cEntity))
        return;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(cEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(cEntity);
    if (!pCharacter || pCharacter->IsPlayer() || pCharacter->IsDead() || !pCell || !pCell->IsInRange(pPlayer->GetCellComponent(), false))
        return;

    const bool cIsChild = HasWord(packet.Traits, "child"), cIsGuard = HasWord(packet.Traits, "guard");
    if (cIsChild && packet.IsEvent)
        return;

    auto& waiting = m_waiting[pPlayer->GetConnectionId()];
    if (waiting >= kMaxWaiting)
        return;

    // The same NPC in every run of the server: server ids and mod numbers change, plugin names don't
    std::string key = fmt::format("temp{:x}", packet.ServerId), mod;
    if (const auto* pForm = m_world.try_get<FormIdComponent>(cEntity); pForm && WorldFiles::ModIdToName(m_world, pForm->Id.ModId, mod))
        key = fmt::format("{}_{:x}", mod, pForm->Id.BaseId);

    const auto& calendar = m_world.GetCalendarService();
    const auto [cHour, cMinute] = calendar.GetTime();
    const auto [cDay, cMonth, cYear] = calendar.GetDate();
    const auto cWorld = store.WorldDir().u8string();

    const httplib::Params cParams{
        {"world", std::string(cWorld.begin(), cWorld.end())},
        {"key", key},
        {"npc", Cut(packet.Name, 64)},
        {"race", Cut(packet.Race, 64)},
        {"sex", packet.IsFemale ? "female" : "male"},
        {"combat", packet.IsFighting ? "1" : "0"},
        {"player", Cut(pPlayer->GetUsername(), 64)},
        {"player_race", Cut(packet.PlayerRace, 64)},
        {"player_sex", packet.IsPlayerFemale ? "female" : "male"},
        {"place", Cut(packet.Place, 128)},
        {"nearby", Cut(packet.Nearby, 256)},
        {"traits", Cut(packet.Traits, 256)},
        {"carries", cIsChild ? std::string() : Cut(packet.Carries, 128)},
        {"event", packet.IsEvent ? "1" : "0"},
        {"has", cIsChild ? std::string() : Cut(packet.Has, 4000)},
        {"hour", std::to_string(cHour)},
        {"minute", std::to_string(cMinute)},
        {"day", std::to_string(cDay)},
        {"month", std::to_string(cMonth)},
        {"text", Cut(packet.Text, kMaxText)},
    };

    ++waiting;
    spdlog::info("{} talks to {} ({})", pPlayer->GetUsername().c_str(), packet.Name.c_str(), key);

    NotifyNpcTalk notify{};
    notify.ServerId = packet.ServerId;
    notify.PlayerServerId = World::ToInteger(*pPlayer->GetCharacter());
    GameServer::Get()->SendToPlayersInRange(notify, cEntity);

    std::thread(&NpcTalkService::Ask, m_inbox, Talk{packet.ServerId, pPlayer->GetConnectionId(), packet.Name, cIsChild, cIsGuard, packet.IsEvent}, cPort, httplib::detail::params_to_query_str(cParams)).detach();
}

// In a thread of its own. The helper sends one sentence per line, as soon as it has it.
void NpcTalkService::Ask(std::shared_ptr<Inbox> apInbox, Talk aTalk, uint16_t aPort, std::string aBody) noexcept
{
    const auto put = [&](std::string aText, bool aIsEnd, bool aHasFailed)
    {
        std::lock_guard _(apInbox->Lock);
        apInbox->Lines.push_back({aTalk, std::move(aText), aIsEnd, aHasFailed});
    };

    std::string rest;
    bool hasLine = false;
    int status = 0;
    httplib::Client client("127.0.0.1", aPort);
    client.set_connection_timeout(2);
    client.set_read_timeout(120); // the backup may have to start first
    httplib::Request request;
    request.method = "POST";
    request.path = "/talk";
    request.set_header("Content-Type", "application/x-www-form-urlencoded");
    request.body = std::move(aBody);
    request.response_handler = [&](const httplib::Response& acResponse)
    {
        status = acResponse.status;
        return status == 200;
    };
    request.content_receiver = [&](const char* acpData, size_t aSize, uint64_t, uint64_t)
    {
        rest.append(acpData, aSize);
        for (size_t end; (end = rest.find('\n')) != std::string::npos; rest.erase(0, end + 1))
        {
            hasLine = true;
            put(rest.substr(0, end), false, false);
        }
        return rest.size() < 1024 * 1024; // a sentence of speech is up to 150 KB
    };
    const auto cResult = client.send(request);
    if (!hasLine)
        spdlog::warn("No answer for {}: {}", aTalk.Name.c_str(), status ? std::to_string(status) : httplib::to_string(cResult.error()));
    put({}, true, !hasLine);
}

// What a player says out loud. The text goes back to their game, which does with it what it does with typed text.
void NpcTalkService::OnVoice(const PacketEvent<RequestVoice>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    Player* pPlayer = acMessage.pPlayer;
    auto& voice = m_voices[pPlayer->GetConnectionId()];
    const auto refuse = [&]()
    {
        NotifyVoiceText notify{};
        notify.Id = packet.Id;
        notify.HasFailed = true;
        pPlayer->Send(notify);
    };
    const auto& store = m_world.GetWorldStoreService();
    const auto cPort = uHelperPort.value_as<uint16_t>();
    if (!cPort || voice.IsBusy || !pPlayer->GetCharacter() || (store.IsEnabled() && !store.IsInWorld(pPlayer)))
    {
        if (packet.Index == 0)
            refuse();
        return;
    }
    if (packet.Index == 0)
        voice = {packet.Id, 0, {}, Cut(packet.Names, 256), false};
    if (packet.Id != voice.Id || packet.Index != voice.Next || packet.Index >= packet.Count || voice.Data.size() + packet.Data.size() > kMaxVoice)
    {
        voice = {};
        return;
    }
    voice.Data.append(packet.Data.data(), packet.Data.size());
    if (++voice.Next < packet.Count)
        return;

    voice.IsBusy = true;
    std::thread(&NpcTalkService::Hear, m_inbox, Spoken{pPlayer->GetConnectionId(), packet.Id, {}, false}, cPort, std::move(voice.Data), std::move(voice.Names)).detach();
}

void NpcTalkService::Hear(std::shared_ptr<Inbox> apInbox, Spoken aSpoken, uint16_t aPort, std::string aData, std::string aNames) noexcept
{
    const auto cSamples = VoiceCodec::Decode(aData);
    httplib::Client client("127.0.0.1", aPort);
    client.set_connection_timeout(2);
    client.set_read_timeout(60);
    const std::string cPath = "/hear?" + httplib::detail::params_to_query_str({{"names", aNames}});
    const auto cResult = client.Post(cPath, reinterpret_cast<const char*>(cSamples.data()), cSamples.size() * sizeof(int16_t), "application/octet-stream");
    aSpoken.HasFailed = !cResult || cResult->status != 200;
    if (!aSpoken.HasFailed)
        aSpoken.Text = cResult->body;
    else
        spdlog::warn("Speech not understood: {}", cResult ? std::to_string(cResult->status) : httplib::to_string(cResult.error()));
    std::lock_guard _(apInbox->Lock);
    apInbox->Texts.push_back(std::move(aSpoken));
}

void NpcTalkService::OnUpdate(const UpdateEvent&) noexcept
{
    std::deque<Heard> lines;
    std::deque<Spoken> texts;
    {
        std::lock_guard _(m_inbox->Lock);
        lines.swap(m_inbox->Lines);
        texts.swap(m_inbox->Texts);
    }

    for (const auto& text : texts)
    {
        m_voices.erase(text.Player);
        if (Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(text.Player))
        {
            NotifyVoiceText notify{};
            notify.Id = text.Id;
            notify.Text = Cut(text.Text.c_str(), kMaxText).c_str();
            notify.HasFailed = text.HasFailed;
            pPlayer->Send(notify);
        }
    }

    for (const auto& line : lines)
    {
        Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(line.From.Player);
        const auto cEntity = static_cast<entt::entity>(line.From.ServerId);
        const bool cIsThere = m_world.valid(cEntity) && m_world.all_of<CharacterComponent, CellIdComponent>(cEntity) && !m_world.get<CharacterComponent>(cEntity).IsDead();
        auto& answer = m_answers[line.From.ServerId];

        if (!line.IsEnd)
        {
            if (!cIsThere || line.Text.empty())
                continue;
            NotifyNpcTalk notify{};
            notify.ServerId = line.From.ServerId;
            notify.PlayerServerId = pPlayer && pPlayer->GetCharacter() ? World::ToInteger(*pPlayer->GetCharacter()) : 0;
            if (line.Text[0] == '#') // for this player only: a job they got or finished
            {
                NotifyChatMessageBroadcast chat{};
                chat.MessageType = kSystemMessage;
                chat.PlayerName = "World";
                chat.ChatMessage = line.Text.substr(1).c_str();
                if (pPlayer)
                    pPlayer->Send(chat);
                continue;
            }
            if (line.Text[0] == '~') // how the next line sounds
            {
                const std::string cVoice = FromBase64(line.Text.substr(1));
                NotifyNpcVoice voice{};
                voice.ServerId = line.From.ServerId;
                voice.Count = static_cast<uint32_t>((cVoice.size() + kVoiceChunk - 1) / kVoiceChunk);
                for (; voice.Index < voice.Count; ++voice.Index)
                {
                    voice.Data = String(cVoice.data() + voice.Index * kVoiceChunk, std::min(kVoiceChunk, cVoice.size() - voice.Index * kVoiceChunk));
                    GameServer::Get()->SendToPlayersInRange(voice, cEntity);
                }
                continue;
            }
            if (line.Text[0] == '!') // what it does, not what it says
            {
                const std::string cAction = line.Text.substr(1);
                if (!IsAllowed(cAction, line.From.IsChild, line.From.IsGuard))
                {
                    spdlog::warn("{} can't {}", line.From.Name.c_str(), cAction);
                    continue;
                }
                spdlog::info("{} decides to {}", line.From.Name.c_str(), cAction);
                notify.Action = cAction.c_str();
                GameServer::Get()->SendToPlayersInRange(notify, cEntity);
                continue;
            }
            notify.Text = line.Text.c_str();
            GameServer::Get()->SendToPlayersInRange(notify, cEntity);
            answer += (answer.empty() ? "" : " ") + line.Text;
            continue;
        }

        if (auto it = m_waiting.find(line.From.Player); it != m_waiting.end() && --it->second == 0)
            m_waiting.erase(it);

        NotifyChatMessageBroadcast chat{};
        if (line.HasFailed && pPlayer && !line.From.IsEvent)
        {
            chat.MessageType = kSystemMessage;
            chat.PlayerName = "World";
            chat.ChatMessage = line.From.Name + " has nothing to say right now.";
            pPlayer->Send(chat);
        }
        else if (!answer.empty() && cIsThere)
        {
            chat.MessageType = kLocalChat;
            chat.PlayerName = line.From.Name;
            chat.ChatMessage = answer.c_str();
            GameServer::Get()->SendToPlayersInRange(chat, cEntity);
        }
        m_answers.erase(line.From.ServerId);
    }
}
