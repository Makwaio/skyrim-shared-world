#include <TiltedOnlinePCH.h>

#include <Services/ImguiService.h>
#include <Services/NpcTalkService.h>
#include <Services/OverlayService.h>
#include <Services/TransportService.h>
#include <Services/VoiceService.h>

#include <ChatMessageTypes.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyVoiceText.h>
#include <Messages/RequestVoice.h>
#include <Messages/SendChatMessageRequest.h>
#include <Structs/VoiceCodec.h>

#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <imgui.h>
#include <mmsystem.h>
#include <thread>

#pragma comment(lib, "winmm.lib")

namespace
{
constexpr int kTalkKey = 'V';
constexpr size_t kLongest = VoiceCodec::kRate * 20;
constexpr size_t kShortest = VoiceCodec::kRate * 4 / 10; // a tap on the key
constexpr auto kTail = 250ms;                            // the last word isn't cut off
constexpr auto kWait = 60s;                              // the helper may have to start its program first
constexpr size_t kPiece = VoiceCodec::kRate / 4;            // what is said goes to the server this often
constexpr size_t kLongestPiece = VoiceCodec::kRate * 2;
constexpr size_t kBuffer = VoiceCodec::kRate / 10;
constexpr double kSilence = 120.; // the loudest tenth of a second is quieter than this: no speech in it

bool HasSound(const int16_t* apSamples, size_t aCount) noexcept
{
    constexpr size_t kPart = VoiceCodec::kRate / 10;
    for (size_t i = 0; i + kPart <= aCount; i += kPart)
    {
        double sum = 0;
        for (size_t j = i; j < i + kPart; ++j)
            sum += static_cast<double>(apSamples[j]) * apSamples[j];
        if (std::sqrt(sum / kPart) > kSilence)
            return true;
    }
    return false;
}
} // namespace

VoiceService::VoiceService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_drawConnection = aImgui.OnDraw.connect<&VoiceService::OnDraw>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&VoiceService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&VoiceService::OnDisconnected>(this);
    m_textConnection = aDispatcher.sink<NotifyVoiceText>().connect<&VoiceService::OnText>(this);
}

VoiceService::~VoiceService() noexcept
{
    if (m_recording)
        m_recording->IsHeld = false;
}

// In a thread of its own: opening a microphone can take a while, some headsets switch over first
void VoiceService::Record(std::shared_ptr<Recording> apRecording) noexcept
{
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = VoiceCodec::kRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = VoiceCodec::kRate * 2;

    std::vector<int16_t>& samples = apRecording->Samples;
    HWAVEIN device{};
    MMRESULT result = waveInOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    if (result == MMSYSERR_NOERROR)
    {
        // Many small buffers next to each other: the full ones can be sent while the rest is still being spoken
        std::vector<WAVEHDR> headers(samples.size() / kBuffer);
        for (size_t i = 0; i < headers.size() && result == MMSYSERR_NOERROR; ++i)
        {
            headers[i].lpData = reinterpret_cast<LPSTR>(samples.data() + i * kBuffer);
            headers[i].dwBufferLength = static_cast<DWORD>(kBuffer * sizeof(int16_t));
            result = waveInPrepareHeader(device, &headers[i], sizeof(WAVEHDR));
            if (result == MMSYSERR_NOERROR)
                result = waveInAddBuffer(device, &headers[i], sizeof(WAVEHDR));
        }
        if (result == MMSYSERR_NOERROR)
            result = waveInStart(device);
        if (result == MMSYSERR_NOERROR)
        {
            size_t full = 0;
            const auto cListen = [&](auto aGoesOn)
            {
                while (full < headers.size() && aGoesOn())
                {
                    for (; full < headers.size() && headers[full].dwFlags & WHDR_DONE; ++full)
                        apRecording->Filled = (full + 1) * kBuffer;
                    std::this_thread::sleep_for(10ms);
                }
            };
            cListen([&] { return apRecording->IsHeld.load(); });
            const auto cEnd = std::chrono::steady_clock::now() + kTail;
            cListen([&] { return std::chrono::steady_clock::now() < cEnd; });
        }
        waveInReset(device);
        size_t bytes = 0;
        for (auto& header : headers)
        {
            bytes += header.dwBytesRecorded;
            waveInUnprepareHeader(device, &header, sizeof(header));
        }
        waveInClose(device);
        apRecording->Filled = bytes / sizeof(int16_t);
    }
    if (result != MMSYSERR_NOERROR)
    {
        spdlog::warn("Microphone: error {}", result);
        apRecording->HasFailed = true;
        apRecording->Filled = 0;
    }
    apRecording->IsDone = true;
}

// Not while something else gets the letters: another window, the F2 screen, the console, a name being typed
bool VoiceService::IsKeyDown(int aKey) noexcept
{
    if (!(GetAsyncKeyState(aKey) & 0x8000) || World::Get().GetOverlayService().GetActive())
        return false;
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    if (process != GetCurrentProcessId())
        return false;
    const auto* pUi = UI::Get();
    // Made once: the game counts how often each is in use, and these are never given back
    static const BSFixedString s_menus[] = {"Console", "RaceSex Menu", "Crafting Menu", "Loading Menu", "Main Menu"};
    for (const auto& cName : s_menus)
    {
        if (pUi && pUi->GetMenuOpen(cName))
            return false;
    }
    return true;
}

void VoiceService::OnUpdate(const UpdateEvent&) noexcept
{
    const bool cIsDown = m_transport.IsOnline() && IsKeyDown(kTalkKey);
    if (cIsDown && !m_wasDown && !m_recording)
    {
        m_recording = std::make_shared<Recording>();
        m_recording->Samples.resize(kLongest);
        m_sent = m_index = 0;
        std::thread(&VoiceService::Record, m_recording).detach();
        m_state = State::kListening;
    }
    m_wasDown = cIsDown;

    if (m_recording)
    {
        if (!cIsDown)
            m_recording->IsHeld = false;
        const bool cIsDone = m_recording->IsDone;
        const size_t cFilled = m_recording->Filled;
        const int16_t* pSamples = m_recording->Samples.data();
        if (!cIsDone)
        {
            // From the first word on, so whoever it is meant for can listen
            if (m_transport.IsOnline() && cFilled >= std::max(kShortest, m_sent + kPiece) && (m_index || HasSound(pSamples, cFilled)))
                Send(pSamples, cFilled, false);
            return;
        }
        const auto pRecording = std::move(m_recording);
        m_recording.reset();
        spdlog::info("Microphone: {} ms, {} pieces sent before the end", cFilled * 1000 / VoiceCodec::kRate, m_index);
        if (pRecording->HasFailed)
            Show(State::kNoMicrophone, 5s);
        else if (!m_index && cFilled < kShortest)
            Show(State::kIdle, 0s);
        else if (!m_index && !HasSound(pSamples, cFilled))
            Show(State::kNothing, 3s);
        else
            Send(pSamples, cFilled, true);
        return;
    }

    if (m_state != State::kIdle && Clock::now() > m_until)
        m_state = State::kIdle;
}

void VoiceService::Show(State aState, std::chrono::milliseconds aFor) noexcept
{
    m_until = Clock::now() + aFor;
    m_state = aState;
}

// Whatever hasn't been sent yet of what was said so far
void VoiceService::Send(const int16_t* apSamples, size_t aCount, bool aIsAll) noexcept
{
    if (!m_transport.IsOnline())
        return Show(State::kIdle, 0s);

    auto& talks = m_world.ctx().at<NpcTalkService>();
    if (!m_index)
        ++m_id;
    for (bool isLast = false; !isLast;)
    {
        const size_t cSize = std::min(kLongestPiece, aCount - m_sent);
        isLast = m_sent + cSize == aCount;
        RequestVoice request{};
        request.Id = m_id;
        request.Index = m_index;
        request.Count = isLast && aIsAll ? m_index + 1 : 0;
        const std::string cData = VoiceCodec::Encode(apSamples + m_sent, cSize);
        request.Data = String(cData.data(), cData.size());
        if (m_index == 0)
            request.Names = talks.NamesAround().c_str();
        m_transport.Send(request);
        if (m_index == 0 && !aIsAll)
            talks.Listen();
        ++m_index;
        m_sent += cSize;
    }
    if (aIsAll)
        Show(State::kWaiting, kWait);
}

void VoiceService::SendFile(const std::string& acPath) noexcept
{
    std::ifstream file(acPath, std::ios::binary);
    const std::string cData((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const size_t cAt = cData.find("data");
    if (cAt == std::string::npos || cAt + 8 > cData.size())
        return;
    std::vector<int16_t> samples(std::min((cData.size() - cAt - 8) / 2, kLongest));
    std::memcpy(samples.data(), cData.data() + cAt + 8, samples.size() * 2);
    if (m_recording)
        return;
    // As if it was spoken now: the pieces come from OnUpdate
    m_recording = std::make_shared<Recording>();
    m_sent = m_index = 0;
    m_state = State::kListening;
    std::thread(
        [pRecording = m_recording, samples = std::move(samples)]() mutable
        {
            const size_t cAll = samples.size();
            pRecording->Samples = std::move(samples);
            const auto cStart = std::chrono::steady_clock::now();
            while (pRecording->Filled < cAll)
            {
                std::this_thread::sleep_for(50ms);
                const auto cPassed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - cStart).count();
                pRecording->Filled = std::min(cAll, static_cast<size_t>(cPassed) * VoiceCodec::kRate / 1000);
            }
            pRecording->IsDone = true;
        })
        .detach();
}

void VoiceService::OnText(const NotifyVoiceText& acMessage) noexcept
{
    if (acMessage.Id != m_id)
        return;
    if (acMessage.HasFailed)
        return Show(State::kNoHelper, 5s);
    if (acMessage.Text.empty())
        return Show(State::kNothing, 3s);

    spdlog::info("Microphone: heard \"{}\"", acMessage.Text.c_str());
    // From here on it is the same as typing it
    if (!m_world.ctx().at<NpcTalkService>().Say(acMessage.Text.c_str()))
        return Show(State::kNobody, 3s);
    SendChatMessageRequest chat{};
    chat.MessageType = kGlobalChat;
    chat.ChatMessage = acMessage.Text;
    m_transport.Send(chat);
    Show(State::kIdle, 0s);
}

void VoiceService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    if (m_recording)
        m_recording->IsHeld = false;
    Show(State::kIdle, 0s);
}

void VoiceService::OnDraw() noexcept
{
    const State cState = m_state;
    const char* cpText = nullptr;
    switch (cState)
    {
    case State::kListening: cpText = "Listening..."; break;
    case State::kWaiting: cpText = "..."; break;
    case State::kNothing: cpText = "Didn't catch that"; break;
    case State::kNobody: cpText = "Nobody close enough to hear you"; break;
    case State::kNoMicrophone: cpText = "No microphone, check the Windows sound and privacy settings"; break;
    case State::kNoHelper: cpText = "The server can't understand speech right now, use F2 to type"; break;
    default: return;
    }
    const auto& io = ImGui::GetIO();
    ImFont* pFont = io.Fonts->Fonts.Size > 1 ? io.Fonts->Fonts[1] : ImGui::GetFont();
    const float cFontSize = std::max(16.f, io.DisplaySize.y / 45.f);
    const ImVec2 cSize = pFont->CalcTextSizeA(cFontSize, FLT_MAX, 0.f, cpText);
    const ImVec2 cAt((io.DisplaySize.x - cSize.x) / 2.f, io.DisplaySize.y * 0.89f);
    auto* pDrawList = ImGui::GetBackgroundDrawList();
    pDrawList->AddText(pFont, cFontSize, ImVec2(cAt.x + 2.f, cAt.y + 2.f), IM_COL32(0, 0, 0, 230), cpText);
    pDrawList->AddText(pFont, cFontSize, cAt, cState == State::kListening ? IM_COL32(255, 120, 100, 255) : IM_COL32(210, 210, 210, 255), cpText);
}