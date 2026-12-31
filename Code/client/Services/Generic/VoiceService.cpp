#include <TiltedOnlinePCH.h>
#include <Services/ModKeys.h>
#include <Services/ControlsMenu.h>

#include <Services/ImguiService.h>
#include <Services/NpcTalkService.h>
#include <Services/BattleService.h>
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
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <thread>

#pragma comment(lib, "winmm.lib")

namespace
{
constexpr size_t kLongest = VoiceCodec::kRate * 20;
constexpr size_t kShortest = VoiceCodec::kRate * 4 / 10; // a tap on the key
constexpr auto kStaysOpen = 60s;                        // the microphone, after it was used last
constexpr size_t kJustBefore = VoiceCodec::kRate * 4 / 10; // from before the key went down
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

constexpr auto kLooksEvery = 100ms;
constexpr auto kEarAgain = 15s;         // no microphone, or it was pulled out
constexpr auto kOpenWait = 12s;
constexpr size_t kUnlooked = OpenEar::kRate * 6; // a call by name is short, longer talk with nobody in sight isn't for here

// Its own window in front, no menu, no text field, no other screen of the mod
bool IsPlaying() noexcept
{
    if (ControlsMenu::IsCapturing() || World::Get().GetOverlayService().GetActive())
        return false;
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    if (process != GetCurrentProcessId())
        return false;
    const auto* pUi = UI::Get();
    static const BSFixedString s_menus[] = {"Console", "RaceSex Menu", "Crafting Menu", "Loading Menu", "Main Menu", "Journal Menu", "InventoryMenu", "MagicMenu", "MapMenu", "StatsMenu", "TweenMenu", "FavoritesMenu",
                                            "ContainerMenu", "BarterMenu", "GiftMenu", "Lockpicking Menu", "Book Menu", "Training Menu", "Sleep/Wait Menu", "MessageBoxMenu"}; // in the talk menu they can be spoken to
    return pUi && std::none_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acMenu) { return pUi->GetMenuOpen(acMenu); });
}

std::vector<int16_t> ReadWav(const std::string& acPath) noexcept
{
    std::ifstream file(acPath, std::ios::binary);
    const std::string cData((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const size_t cAt = cData.find("data");
    std::vector<int16_t> samples;
    if (cAt == std::string::npos || cAt + 8 > cData.size())
        return samples;
    samples.resize((cData.size() - cAt - 8) / 2);
    std::memcpy(samples.data(), cData.data() + cAt + 8, samples.size() * 2);
    return samples;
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
    CloseEar();
}

// In a thread of its own: opening a microphone can take a while, some headsets switch over first. So it stays open for a
// minute after it was used last, and the moment before the key counts too: nobody loses their first word.
void VoiceService::Record(std::shared_ptr<Recording> apRecording) noexcept
{
    struct Room
    {
        std::mutex Lock;
        std::shared_ptr<Recording> pNow;
        bool IsRunning{};
    };
    static Room s_room;
    {
        std::lock_guard _(s_room.Lock);
        s_room.pNow = std::move(apRecording);
        if (std::exchange(s_room.IsRunning, true))
            return; // open already, that thread takes it from here
    }

    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = VoiceCodec::kRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = VoiceCodec::kRate * 2;

    constexpr size_t kBuffers = 16;
    std::vector<int16_t> sound(kBuffers * kBuffer);
    WAVEHDR headers[kBuffers]{};
    HWAVEIN device{};
    MMRESULT result = waveInOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    const bool cIsOpen = result == MMSYSERR_NOERROR;
    for (size_t i = 0; i < kBuffers && result == MMSYSERR_NOERROR; ++i)
    {
        headers[i].lpData = reinterpret_cast<LPSTR>(sound.data() + i * kBuffer);
        headers[i].dwBufferLength = static_cast<DWORD>(kBuffer * sizeof(int16_t));
        result = waveInPrepareHeader(device, &headers[i], sizeof(WAVEHDR));
        if (result == MMSYSERR_NOERROR)
            result = waveInAddBuffer(device, &headers[i], sizeof(WAVEHDR));
    }
    if (result == MMSYSERR_NOERROR)
        result = waveInStart(device);

    std::vector<int16_t> before; // what was there just before the key went down
    std::shared_ptr<Recording> pTaken;
    std::chrono::steady_clock::time_point released{}, used = std::chrono::steady_clock::now(), heard = used;
    size_t next = 0;
    while (result == MMSYSERR_NOERROR)
    {
        const auto cNow = std::chrono::steady_clock::now();
        {
            std::lock_guard _(s_room.Lock);
            if (s_room.pNow && s_room.pNow != pTaken)
            {
                if (pTaken) // can't be, the last one is over before the next begins
                    pTaken->IsDone = true;
                pTaken = s_room.pNow;
                released = {};
                heard = cNow;
                const size_t cBefore = std::min(before.size(), pTaken->Samples.size());
                std::copy_n(before.end() - cBefore, cBefore, pTaken->Samples.begin());
                pTaken->Before = cBefore;
                pTaken->Filled = cBefore;
                before.clear();
            }
            else if (!pTaken && cNow - used > kStaysOpen)
            {
                s_room.IsRunning = false; // whoever comes now opens it again
                break;
            }
        }
        bool isNew = false;
        for (; result == MMSYSERR_NOERROR && headers[next].dwFlags & WHDR_DONE; next = (next + 1) % kBuffers)
        {
            isNew = true;
            const size_t cCount = headers[next].dwBytesRecorded / sizeof(int16_t);
            const int16_t* pSound = sound.data() + next * kBuffer;
            if (pTaken)
            {
                const size_t cAt = pTaken->Filled, cTakes = std::min(cCount, pTaken->Samples.size() - cAt);
                std::copy_n(pSound, cTakes, pTaken->Samples.begin() + cAt);
                pTaken->Filled = cAt + cTakes;
            }
            else
            {
                before.insert(before.end(), pSound, pSound + cCount);
                if (before.size() > kJustBefore)
                    before.erase(before.begin(), before.end() - kJustBefore);
            }
            headers[next].dwFlags &= ~WHDR_DONE;
            result = waveInAddBuffer(device, &headers[next], sizeof(WAVEHDR));
        }
        if (isNew)
            heard = cNow;
        else if (cNow - heard > 2s) // pulled out, Windows doesn't always say so
        {
            result = MMSYSERR_NODRIVER;
            break;
        }
        if (pTaken)
        {
            if (!pTaken->IsHeld && released == std::chrono::steady_clock::time_point{})
                released = cNow;
            if (pTaken->Filled >= pTaken->Samples.size() || (released != std::chrono::steady_clock::time_point{} && cNow - released >= kTail))
            {
                std::lock_guard _(s_room.Lock);
                if (s_room.pNow == pTaken)
                    s_room.pNow.reset();
                pTaken->IsDone = true;
                pTaken.reset();
                used = cNow;
            }
        }
        std::this_thread::sleep_for(10ms);
    }

    if (cIsOpen)
    {
        waveInReset(device);
        for (auto& header : headers)
            waveInUnprepareHeader(device, &header, sizeof(header));
        waveInClose(device);
    }
    if (result != MMSYSERR_NOERROR)
    {
        spdlog::warn("Microphone: error {}", result);
        std::lock_guard _(s_room.Lock);
        s_room.IsRunning = false;
        for (const auto& pLost : {pTaken, std::exchange(s_room.pNow, nullptr)})
        {
            if (!pLost || pLost->IsDone)
                continue;
            pLost->HasFailed = pLost->Filled <= pLost->Before + kShortest; // what was said until then still counts
            pLost->IsDone = true;
        }
    }
}

// Not while something else gets the letters: another window, the F2 screen, the console, a name being typed
bool VoiceService::IsKeyDown(int aKey) noexcept
{
    if (!aKey || ControlsMenu::IsCapturing() || !(GetAsyncKeyState(aKey) & 0x8000) || World::Get().GetOverlayService().GetActive())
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

int VoiceService::TalkKey() noexcept
{
    return ModKeys::Code(ModKeys::kTalk);
}

void VoiceService::OnUpdate(const UpdateEvent&) noexcept
{
    ControlsMenu::Tick();
    if (ModKeys::IsMicOpen() && !m_recording)
        return OpenUpdate();
    if (m_ear || m_sign != Sign::kNone)
    {
        CloseEar();
        m_sign = Sign::kNone;
        m_wasDown = true; // the key isn't pressed for this
    }
    const bool cIsDown = m_transport.IsOnline() && IsKeyDown(TalkKey());
    if (cIsDown && !m_wasDown && !m_recording)
    {
        m_recording = std::make_shared<Recording>();
        m_recording->Samples.resize(kLongest);
        m_sent = m_index = 0;
        std::thread(&VoiceService::Record, m_recording).detach();
        m_state = State::kIdle; // "Listening..." shows once it does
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
            if (cFilled)
                m_state = State::kListening;
            // From the first word on, so whoever it is meant for can listen
            if (m_transport.IsOnline() && cFilled >= std::max(m_recording->Before + kShortest, m_sent + kPiece) && (m_index || HasSound(pSamples, cFilled)))
                Send(pSamples, cFilled, false);
            return;
        }
        const auto pRecording = std::move(m_recording);
        m_recording.reset();
        spdlog::info("Microphone: {} ms, {} pieces sent before the end", cFilled * 1000 / VoiceCodec::kRate, m_index);
        if (pRecording->HasFailed)
            Show(State::kNoMicrophone, 5s);
        else if (!m_index && cFilled < pRecording->Before + kShortest)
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
    if (m_openId && acMessage.Id == m_openId)
        return OnOpenText(acMessage);
    if (acMessage.Id != m_id)
        return;
    if (acMessage.HasFailed)
        return Show(State::kNoHelper, 5s);
    if (acMessage.Text.empty())
        return Show(State::kNothing, 3s);

    spdlog::info("Microphone: heard \"{}\"", acMessage.Text.c_str());
    // From here on it is the same as typing it
    const bool cIsOrder = m_world.ctx().at<BattleService>().IsOrder(acMessage.Text.c_str());
    if (!m_world.ctx().at<BattleService>().IsForCommanders(acMessage.Text.c_str()) && !m_world.ctx().at<NpcTalkService>().Say(acMessage.Text.c_str()) && !cIsOrder)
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
    CloseEar();
    m_sign = Sign::kNone;
    Show(State::kIdle, 0s);
}

// ---------------------------------------------------------------- the open microphone

void VoiceService::Take(Ear& aEar, OpenEar& aOpen, const int16_t* apFrame, float aPlayed) noexcept
{
    if (!aEar.Takes)
    {
        aOpen.Forget();
        aOpen.Done.clear();
        aEar.IsSpeaking = false;
        return;
    }
    aEar.IsSpeaking = aOpen.Feed(apFrame, aPlayed);
    if (aOpen.Done.empty())
        return;
    std::scoped_lock _(aEar.Lock);
    for (auto& stretch : aOpen.Done)
        aEar.Done.push_back(std::move(stretch));
    aOpen.Done.clear();
}

void VoiceService::HearRoom(std::shared_ptr<Ear> apEar) noexcept
{
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = OpenEar::kRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = OpenEar::kRate * 2;

    constexpr size_t kBuffers = 25; // half a second
    std::vector<int16_t> samples(kBuffers * OpenEar::kFrame);
    std::array<WAVEHDR, kBuffers> headers{};
    HWAVEIN device{};
    MMRESULT result = waveInOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    if (result == MMSYSERR_NOERROR)
    {
        for (size_t i = 0; i < kBuffers && result == MMSYSERR_NOERROR; ++i)
        {
            headers[i].lpData = reinterpret_cast<LPSTR>(samples.data() + i * OpenEar::kFrame);
            headers[i].dwBufferLength = static_cast<DWORD>(OpenEar::kFrame * sizeof(int16_t));
            result = waveInPrepareHeader(device, &headers[i], sizeof(WAVEHDR));
            if (result == MMSYSERR_NOERROR)
                result = waveInAddBuffer(device, &headers[i], sizeof(WAVEHDR));
        }
        if (result == MMSYSERR_NOERROR)
            result = waveInStart(device);
        OpenEar open;
        auto last = std::chrono::steady_clock::now();
        for (size_t next = 0; result == MMSYSERR_NOERROR && apEar->IsOn;)
        {
            if (!(headers[next].dwFlags & WHDR_DONE))
            {
                if (std::chrono::steady_clock::now() - last > 3s) // pulled out
                    result = MMSYSERR_NODRIVER;
                std::this_thread::sleep_for(5ms);
                continue;
            }
            last = std::chrono::steady_clock::now();
            if (headers[next].dwBytesRecorded == OpenEar::kFrame * sizeof(int16_t))
                Take(*apEar, open, samples.data() + next * OpenEar::kFrame, apEar->Played);
            headers[next].dwFlags &= ~WHDR_DONE;
            result = waveInAddBuffer(device, &headers[next], sizeof(WAVEHDR));
            next = (next + 1) % kBuffers;
        }
        waveInReset(device);
        for (auto& header : headers)
            waveInUnprepareHeader(device, &header, sizeof(header));
        waveInClose(device);
    }
    if (result != MMSYSERR_NOERROR)
    {
        spdlog::warn("Open microphone: error {}", result);
        apEar->HasFailed = true;
    }
    apEar->IsSpeaking = false;
}

// Only how loud it is: what comes out of the speakers and back in isn't the player
void VoiceService::HearPc(std::shared_ptr<Ear> apEar) noexcept
{
    const bool cIsMine = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    IMMDeviceEnumerator* pDevices = nullptr;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&pDevices));
    while (pDevices && apEar->IsOn)
    {
        IMMDevice* pDevice = nullptr;
        IAudioClient* pClient = nullptr;
        IAudioCaptureClient* pCapture = nullptr;
        WAVEFORMATEX* pFormat = nullptr;
        LPWSTR pId = nullptr;
        const bool cIsReady = SUCCEEDED(pDevices->GetDefaultAudioEndpoint(eRender, eConsole, &pDevice)) && SUCCEEDED(pDevice->GetId(&pId)) &&
                              SUCCEEDED(pDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&pClient))) && SUCCEEDED(pClient->GetMixFormat(&pFormat)) &&
                              pFormat->wBitsPerSample == 32 && SUCCEEDED(pClient->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, pFormat, nullptr)) &&
                              SUCCEEDED(pClient->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&pCapture))) && SUCCEEDED(pClient->Start());
        auto last = std::chrono::steady_clock::now(), checked = last;
        double sum = 0;
        size_t count = 0;
        for (bool isGood = cIsReady; isGood && apEar->IsOn;)
        {
            const auto cNow = std::chrono::steady_clock::now();
            UINT32 size = 0;
            while ((isGood = SUCCEEDED(pCapture->GetNextPacketSize(&size))) && size)
            {
                BYTE* pData = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(pCapture->GetBuffer(&pData, &frames, &flags, nullptr, nullptr)))
                {
                    isGood = false;
                    break;
                }
                const auto* pSamples = reinterpret_cast<const float*>(pData);
                for (size_t i = 0; i < frames; ++i)
                {
                    float one = 0;
                    if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                        for (size_t c = 0; c < pFormat->nChannels; ++c)
                            one += pSamples[i * pFormat->nChannels + c];
                    sum += static_cast<double>(one) * one;
                    if (++count >= pFormat->nSamplesPerSec / 50)
                    {
                        apEar->Played = static_cast<float>(std::sqrt(sum / count)) * 32768.f / std::max<float>(1.f, pFormat->nChannels > 1 ? 2.f : 1.f);
                        sum = 0;
                        count = 0;
                    }
                }
                pCapture->ReleaseBuffer(frames);
                last = cNow;
            }
            if (cNow - last > 60ms) // nothing plays, then nothing comes
                apEar->Played = 0.f;
            if (cNow - checked > 5s) // another headset
            {
                checked = cNow;
                IMMDevice* pNow = nullptr;
                LPWSTR pNowId = nullptr;
                if (SUCCEEDED(pDevices->GetDefaultAudioEndpoint(eRender, eConsole, &pNow)) && SUCCEEDED(pNow->GetId(&pNowId)))
                    isGood = isGood && wcscmp(pNowId, pId) == 0;
                CoTaskMemFree(pNowId);
                if (pNow)
                    pNow->Release();
            }
            std::this_thread::sleep_for(5ms);
        }
        if (cIsReady)
            pClient->Stop();
        if (pCapture)
            pCapture->Release();
        if (pClient)
            pClient->Release();
        if (pDevice)
            pDevice->Release();
        CoTaskMemFree(pFormat);
        CoTaskMemFree(pId);
        apEar->Played = 0.f;
        for (int i = 0; i < 20 && apEar->IsOn && !cIsReady; ++i)
            std::this_thread::sleep_for(250ms);
    }
    if (pDevices)
        pDevices->Release();
    if (cIsMine)
        CoUninitialize();
}

void VoiceService::HearFile(std::shared_ptr<Ear> apEar) noexcept
{
    OpenEar open;
    const auto cStart = std::chrono::steady_clock::now();
    for (size_t i = 0; i + OpenEar::kFrame <= apEar->File.size() && apEar->IsOn; i += OpenEar::kFrame)
    {
        double sum = 0;
        for (size_t j = i; j < i + OpenEar::kFrame && j < apEar->FilePlayed.size(); ++j)
            sum += static_cast<double>(apEar->FilePlayed[j]) * apEar->FilePlayed[j];
        Take(*apEar, open, apEar->File.data() + i, static_cast<float>(std::sqrt(sum / OpenEar::kFrame)));
        std::this_thread::sleep_until(cStart + std::chrono::milliseconds((i / OpenEar::kFrame + 1) * 20));
    }
    apEar->IsSpeaking = false;
}

void VoiceService::OpenFile(const std::string& acPath, const std::string& acPlayed) noexcept
{
    CloseEar();
    m_ear = std::make_shared<Ear>();
    m_ear->File = ReadWav(acPath);
    m_ear->FilePlayed = ReadWav(acPlayed);
    m_isMuted = false;
    std::thread(&VoiceService::HearFile, m_ear).detach();
}

void VoiceService::CloseEar() noexcept
{
    if (m_ear)
        m_ear->IsOn = false;
    m_ear.reset();
    m_looks.clear();
    m_waiting.clear();
    m_openId = 0;
}

void VoiceService::OpenUpdate() noexcept
{
    const auto cNow = Clock::now();
    const bool cIsDown = IsKeyDown(TalkKey());
    if (cIsDown && !m_wasDown)
    {
        m_isMuted = !m_isMuted;
        spdlog::info("Open microphone: {}", m_isMuted ? "muted" : "open again");
    }
    m_wasDown = cIsDown;
    if (m_state != State::kIdle && cNow > m_until)
        m_state = State::kIdle;

    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (m_isMuted || !m_transport.IsOnline())
    {
        CloseEar(); // and Windows shows that nobody listens
        m_sign = m_isMuted && m_transport.IsOnline() && IsPlaying() ? Sign::kMuted : Sign::kNone;
        return;
    }
    if (m_ear && m_ear->HasFailed)
    {
        CloseEar();
        m_earAgain = cNow + kEarAgain;
        Show(State::kNoMicrophone, 5s);
    }
    if (!m_ear && cNow >= m_earAgain)
    {
        m_ear = std::make_shared<Ear>();
        std::thread(&VoiceService::HearRoom, m_ear).detach();
        std::thread(&VoiceService::HearPc, m_ear).detach();
    }
    if (!m_ear)
        return;

    const bool cTakes = pPlayer && pPlayer->parentCell && (IsPlaying() || !m_ear->File.empty());
    m_ear->Takes = cTakes;
    m_sign = !cTakes ? Sign::kNone : m_ear->IsSpeaking ? Sign::kHears : Sign::kOpen;
    if (!cTakes)
    {
        m_looks.clear();
        m_waiting.clear();
        return;
    }

    if (cNow >= m_nextLook)
    {
        m_nextLook = cNow + kLooksEvery;
        const auto cAhead = m_world.ctx().at<NpcTalkService>().WhoIsAhead();
        m_looks.push_back({cNow, cAhead.Look, cAhead.Far, cAhead.LookName});
        while (!m_looks.empty() && cNow - m_looks.front().At > 18s)
            m_looks.pop_front();
        std::scoped_lock _(m_signLock);
        m_signName = cAhead.Talk && cAhead.Since < 25.f && (cAhead.Look == cAhead.Talk || (!cAhead.Look && cAhead.IsInFront)) ? cAhead.TalkName : std::string();
    }

    {
        std::scoped_lock _(m_ear->Lock);
        for (auto& stretch : m_ear->Done)
        {
            if (stretch.IsPlayed)
                spdlog::info("Open microphone: {} ms were the speakers ({:.2f})", stretch.Samples.size() * 1000 / OpenEar::kRate, stretch.LikePlayed);
            else
                m_waiting.push_back(std::move(stretch));
        }
        m_ear->Done.clear();
    }
    while (m_waiting.size() > 2)
        m_waiting.pop_front();
    if (m_openId && cNow > m_openUntil)
        m_openId = 0;
    if (!m_openId && !m_waiting.empty())
    {
        const OpenEar::Stretch cStretch = std::move(m_waiting.front());
        m_waiting.pop_front();
        SendOpen(cStretch);
    }
}

void VoiceService::SendOpen(const OpenEar::Stretch& acStretch) noexcept
{
    auto& talks = m_world.ctx().at<NpcTalkService>();
    const size_t cSize = acStretch.Samples.size();
    const auto cFrom = Clock::now() - std::chrono::milliseconds(cSize * 1000 / OpenEar::kRate + 200);
    // Whom they looked at for most of it
    std::map<uint32_t, int> counts;
    int all = 0;
    for (const auto& cLook : m_looks)
    {
        if (cLook.At < cFrom)
            continue;
        ++all;
        ++counts[cLook.FormId];
    }
    m_openLook = 0;
    m_openLookName.clear();
    int most = 0;
    for (const auto& [id, count] : counts)
    {
        if (id && count > most)
        {
            most = count;
            m_openLook = id;
        }
    }
    float distance = 0.f;
    for (const auto& cLook : m_looks)
    {
        if (cLook.FormId == m_openLook && m_openLook)
        {
            m_openLookName = cLook.Name;
            distance = cLook.Far;
        }
    }
    const auto cAhead = talks.WhoIsAhead();
    // The answer may have come while they spoke
    const float cSince = std::max(0.f, cAhead.Since - static_cast<float>(cSize) / OpenEar::kRate);
    m_openTalk = cAhead.Talk;
    m_openTalkName = cAhead.TalkName;
    const std::string cNames = talks.NamesAround();
    if (cNames.empty() || (!m_openLook && (!m_openTalk || cSince > 25.f) && cSize > kUnlooked))
    {
        spdlog::info("Open microphone: {} ms, nobody here to hear it", cSize * 1000 / OpenEar::kRate);
        return;
    }
    std::string about = "~open";
    if (m_openLook)
        about += fmt::format("~look={},{},{:.0f}", m_openLookName, most * 100 / std::max(all, 1), distance);
    if (m_openTalk)
        about += fmt::format("~talk={},{:.0f},{}", m_openTalkName, cSince, cAhead.IsInFront ? 1 : 0);
    if (cAhead.HasAsked)
        about += "~ask=1";
    about += "~~" + cNames;

    m_openId = ++m_id;
    m_openUntil = Clock::now() + kOpenWait;
    uint32_t index = 0;
    for (size_t sent = 0; sent < cSize; ++index)
    {
        const size_t cPiece = std::min(kLongestPiece, cSize - sent);
        RequestVoice request{};
        request.Id = m_id;
        request.Index = index;
        request.Count = sent + cPiece == cSize ? index + 1 : 0;
        const std::string cData = VoiceCodec::Encode(acStretch.Samples.data() + sent, cPiece);
        request.Data = String(cData.data(), cData.size());
        if (index == 0)
            request.Names = about.c_str();
        m_transport.Send(request);
        sent += cPiece;
    }
    spdlog::info("Open microphone: {} ms sent", cSize * 1000 / OpenEar::kRate);
}

// "" isn't for anybody here, "~name~words" is for that one, without a name for the men they lead
void VoiceService::OnOpenText(const NotifyVoiceText& acMessage) noexcept
{
    m_openId = 0;
    const std::string cText(acMessage.Text.c_str());
    if (acMessage.HasFailed)
    {
        spdlog::info("Open microphone: the server can't understand speech right now");
        return;
    }
    if (cText == "!rest")
        return Show(State::kEnough, 5s);
    const size_t cEnd = cText.size() > 1 && cText[0] == '~' ? cText.find('~', 1) : std::string::npos;
    if (cEnd == std::string::npos)
        return;
    const std::string cWho = cText.substr(1, cEnd - 1), cWords = cText.substr(cEnd + 1);
    spdlog::info("Open microphone: heard \"{}\" for {}", cWords, cWho.empty() ? "their men" : cWho.c_str());
    const bool cIsForCommanders = m_world.ctx().at<BattleService>().IsForCommanders(cWords);
    if (cIsForCommanders ? false : cWho.empty() ? !m_world.ctx().at<BattleService>().IsOrder(cWords) : !m_world.ctx().at<NpcTalkService>().Say(cWords, cWho == m_openLookName ? m_openLook : cWho == m_openTalkName ? m_openTalk : 0))
        return;
    SendChatMessageRequest chat{};
    chat.MessageType = kGlobalChat;
    chat.ChatMessage = cWords.c_str();
    m_transport.Send(chat);
}

void VoiceService::DrawOpen() noexcept
{
    const Sign cSign = m_sign;
    if (cSign == Sign::kNone)
        return;
    std::string text = cSign == Sign::kMuted ? "Microphone muted" : cSign == Sign::kHears ? "Hearing you" : "Microphone open";
    if (cSign != Sign::kMuted)
    {
        std::scoped_lock _(m_signLock);
        if (!m_signName.empty())
            text += ", " + m_signName + " listens";
    }
    const auto& io = ImGui::GetIO();
    ImFont* pFont = io.Fonts->Fonts.Size > 1 ? io.Fonts->Fonts[1] : ImGui::GetFont();
    const float cFontSize = std::max(13.f, io.DisplaySize.y / 65.f);
    const ImVec2 cSize = pFont->CalcTextSizeA(cFontSize, FLT_MAX, 0.f, text.c_str());
    const ImVec2 cAt(io.DisplaySize.x * 0.985f - cSize.x, io.DisplaySize.y * 0.965f);
    auto* pDrawList = ImGui::GetBackgroundDrawList();
    const ImU32 cColor = cSign == Sign::kMuted ? IM_COL32(150, 150, 150, 220) : cSign == Sign::kHears ? IM_COL32(255, 120, 100, 255) : IM_COL32(130, 200, 130, 220);
    pDrawList->AddCircleFilled(ImVec2(cAt.x - cFontSize * 0.7f, cAt.y + cFontSize * 0.55f), cFontSize * 0.28f, cColor);
    pDrawList->AddText(pFont, cFontSize, ImVec2(cAt.x + 1.f, cAt.y + 1.f), IM_COL32(0, 0, 0, 220), text.c_str());
    pDrawList->AddText(pFont, cFontSize, cAt, IM_COL32(200, 200, 200, 220), text.c_str());
}

void VoiceService::OnDraw() noexcept
{
    DrawOpen();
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
    case State::kEnough: cpText = "The open microphone rests for a while, press the talk key off and type with the chat key"; break;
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