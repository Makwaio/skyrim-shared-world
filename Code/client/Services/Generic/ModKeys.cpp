#include <TiltedOnlinePCH.h>

#include <Services/ModKeys.h>

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

namespace ModKeys
{
namespace
{
using Clock = std::chrono::steady_clock;

struct Row
{
    const char *cpFileName, *cpTitle;
    int Default;
};
// In the order of Action
constexpr std::array<Row, kCount> s_rows{{
    {"special", "Special attack", VK_MBUTTON},
    {"weapon", "Special attack, 2nd key", 'Y'},
    {"claws", "Claws' special (hold)", VK_MBUTTON},
    {"kick", "Kick", 'X'},
    {"uppercut", "Fists: uppercut", 'Q'},
    {"flip", "Fists: somersault kick (hold)", 'C'},
    {"spin", "Fists: spinning kick", 'T'},
    {"grab", "Fists: grab, takedown", 'F'},
    {"sweep", "Fists: sweep", 'C'},
    {"palm", "Fists: palm push (hold)", 'Q'},
    {"body", "Fists: body blows", 'G'},
    {"style", "Fists: switch style (hold)", 'G'},
    {"talk", "Talk (hold)", 'V'},
    {"wheel", "Command wheel (hold)", 'N'},
    {"wartable", "War Table", 'K'},
    {"map", "Map: land colours", 'T'},
    {"hands", "Hold hands", 'U'},
    {"handover", "Hand things over", 'O'},
    {"joint", "Joint (hold: pass it)", 'H'},
    {"shackle", "Bind captive (hold: cut)", 'L'},
    {"chain", "Chain in hand", 'F'},
    {"chat", "Chat and mod menu", VK_F2},
    {"update", "Get mod update", VK_F7},
    {"partner", "Training partner", '0'},
    {"callyes", "Commanders: yes", VK_PRIOR},
    {"callno", "Commanders: no", VK_NEXT},
    {"backup", "Call for backup", VK_END},
}};

std::recursive_mutex s_lock;
std::array<std::atomic<int>, kCount> s_codes{};
std::array<bool, kCount> s_isChosen{};
std::array<int, kCount> s_own{}; // what was chosen in the menu, -1 nothing
std::atomic<uint32_t> s_version{0};
std::atomic<bool> s_isMicOpen{false};
std::atomic<int64_t> s_readAt{0};
bool s_isLoaded = false;

std::filesystem::path FileOf(const char* acpName)
{
    return std::filesystem::path(TiltedPhoques::GetPath()) / acpName;
}

bool IsKey(int aKey) noexcept
{
    return aKey > VK_RBUTTON && aKey < 0xFF && aKey != VK_ESCAPE && aKey != VK_CANCEL;
}

int CodeOfWord(const std::string& acWord) noexcept
{
    if (acWord.size() == 1)
        return std::toupper(static_cast<unsigned char>(acWord[0]));
    if (acWord == "mouse3")
        return VK_MBUTTON;
    if (acWord == "mouse4")
        return VK_XBUTTON1;
    if (acWord == "mouse5")
        return VK_XBUTTON2;
    if (!acWord.empty() && acWord.size() <= 3 && std::toupper(static_cast<unsigned char>(acWord[0])) == 'F')
    {
        const int cNumber = std::atoi(acWord.c_str() + 1);
        if (cNumber >= 1 && cNumber <= 12)
            return VK_F1 + cNumber - 1;
    }
    return 0;
}

// Defaults, then the older text files, then what was chosen in the menu
void Read() noexcept
{
    std::array<int, kCount> codes{};
    std::array<bool, kCount> chosen{};
    for (uint32_t i = 0; i < kCount; ++i)
        codes[i] = s_rows[i].Default;
    const auto cTake = [&](Action aAction, int aKey) {
        codes[aAction] = aKey;
        chosen[aAction] = true;
    };

    int key = 0;
    if (std::ifstream file(FileOf("talk-key.txt")); file >> key && IsKey(key))
        cTake(kTalk, key);
    key = 0;
    if (std::ifstream file(FileOf("command-wheel.txt")); file >> key && IsKey(key) && !IsNeeded(key))
        cTake(kWheel, key);
    std::string layout;
    if (std::ifstream file(FileOf("martial-arts.txt")); file && std::getline(file, layout) && layout.rfind("layout 2", 0) == 0)
    {
        for (std::string line; std::getline(file, line);)
        {
            std::istringstream words(line);
            std::string name, word;
            words >> name >> word;
            const int cCode = CodeOfWord(word);
            if (!cCode)
                continue;
            for (uint32_t i = 0; i < kCount; ++i)
            {
                // Only what is not the same as ever: the file is written with all of them in it
                if (name == s_rows[i].cpFileName && cCode != s_rows[i].Default)
                    cTake(static_cast<Action>(i), cCode);
            }
            // Its two words for two things each
            if (name == "special" && cCode != VK_MBUTTON)
                cTake(kClaws, cCode);
            if (name == "uppercut" && cCode != 'Q')
                cTake(kPalm, cCode);
            if (name == "sweep" && cCode != 'C')
                cTake(kFlip, cCode);
        }
    }
    for (uint32_t i = 0; i < kCount; ++i)
    {
        if (s_own[i] >= 0)
            cTake(static_cast<Action>(i), s_own[i]);
    }

    // The spinning kick is on V, and on T for whoever talks with V
    if (!chosen[kSpin] && codes[kTalk] != 'V')
        codes[kSpin] = 'V';

    bool isNew = false;
    for (uint32_t i = 0; i < kCount; ++i)
    {
        isNew |= s_codes[i].exchange(codes[i]) != codes[i] || s_isChosen[i] != chosen[i];
        s_isChosen[i] = chosen[i];
    }
    if (isNew)
        ++s_version;
}

void Load() noexcept
{
    s_own.fill(-1);
    std::ifstream file(FileOf("mod-keys.txt"));
    std::string name;
    for (int key = 0; file >> name >> key;)
    {
        if (name == "openmic")
            s_isMicOpen = key == 1;
        for (uint32_t i = 0; i < kCount; ++i)
        {
            if (name == s_rows[i].cpFileName && (key == 0 || IsKey(key)))
                s_own[i] = key;
        }
    }
    s_isLoaded = true;
}

void Save() noexcept
{
    std::ofstream file(FileOf("mod-keys.txt"), std::ios::trunc);
    if (s_isMicOpen)
        file << "openmic 1\n";
    for (uint32_t i = 0; i < kCount; ++i)
    {
        if (s_own[i] >= 0)
            file << s_rows[i].cpFileName << ' ' << s_own[i] << '\n';
    }
}

void Refresh() noexcept
{
    const int64_t cNow = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
    if (cNow - s_readAt < 2000)
        return;
    std::scoped_lock _(s_lock);
    if (!s_isLoaded)
        Load();
    Read();
    s_readAt = cNow;
}

// Tap and hold of one key, or two things that never happen at the same time
bool IsPair(Action aOne, Action aOther) noexcept
{
    constexpr std::pair<Action, Action> s_pairs[] = {{kSpecial, kClaws}, {kUpper, kPalm}, {kSweep, kFlip}, {kBody, kWheel}, {kBody, kStyle}, {kGrab, kChain}, {kSpin, kMapColors}};
    return std::any_of(std::begin(s_pairs), std::end(s_pairs),
                       [&](const auto& acPair) { return (acPair.first == aOne && acPair.second == aOther) || (acPair.first == aOther && acPair.second == aOne); });
}
} // namespace

int Code(Action aAction) noexcept
{
    Refresh();
    return aAction < kCount ? s_codes[aAction].load() : 0;
}

bool IsChosen(Action aAction) noexcept
{
    Refresh();
    std::scoped_lock _(s_lock);
    return aAction < kCount && s_isChosen[aAction];
}

void Set(Action aAction, int aKey) noexcept
{
    if (aAction >= kCount)
        return;
    Refresh();
    std::scoped_lock _(s_lock);
    s_own[aAction] = aKey;
    Save();
    Read();
    spdlog::info("Keys: {} is {} now", s_rows[aAction].cpFileName, NameOf(aKey));
}

void Reset() noexcept
{
    Refresh();
    std::scoped_lock _(s_lock);
    // Back to what the mod came with. The talk key of somebody who has it in the text file stays theirs
    s_own.fill(-1);
    s_isMicOpen = false;
    std::error_code error;
    std::filesystem::remove(FileOf("mod-keys.txt"), error);
    std::filesystem::remove(FileOf("command-wheel.txt"), error);
    std::filesystem::remove(FileOf("martial-arts.txt"), error);
    Read();
}

uint32_t Version() noexcept
{
    Refresh();
    return s_version;
}

uint32_t Button(int aKey) noexcept
{
    switch (aKey)
    {
    case 0: return 0;
    case VK_LBUTTON: return 256;
    case VK_RBUTTON: return 257;
    case VK_MBUTTON: return 258;
    case VK_XBUTTON1: return 259;
    case VK_XBUTTON2: return 260;
    case VK_PAUSE: return 0xC5;
    case VK_NUMLOCK: return 0x45;
    }
    uint32_t scan = MapVirtualKeyA(static_cast<UINT>(aKey), MAPVK_VK_TO_VSC_EX);
    if ((aKey >= VK_PRIOR && aKey <= VK_DOWN) || aKey == VK_INSERT || aKey == VK_DELETE || aKey == VK_DIVIDE || aKey == VK_RCONTROL || aKey == VK_RMENU)
        scan |= 0xE000; // the keys between the letters and the number pad
    return (scan & 0xFF) | ((scan & 0xFF00) ? 0x80 : 0);
}

int FromButton(uint32_t aButton) noexcept
{
    if (aButton >= 256)
    {
        constexpr int s_mouse[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
        return aButton - 256 < std::size(s_mouse) ? s_mouse[aButton - 256] : 0;
    }
    // Numbers that Windows would name by what num lock makes of them
    constexpr std::pair<uint32_t, int> s_pad[] = {{0x47, VK_NUMPAD7}, {0x48, VK_NUMPAD8}, {0x49, VK_NUMPAD9}, {0x4B, VK_NUMPAD4}, {0x4C, VK_NUMPAD5},
                                                  {0x4D, VK_NUMPAD6}, {0x4F, VK_NUMPAD1}, {0x50, VK_NUMPAD2}, {0x51, VK_NUMPAD3}, {0x52, VK_NUMPAD0},
                                                  {0x53, VK_DECIMAL}, {0x45, VK_NUMLOCK}, {0xC5, VK_PAUSE}};
    for (const auto& [button, key] : s_pad)
    {
        if (button == aButton)
            return key;
    }
    const UINT cScan = (aButton & 0x7F) | ((aButton & 0x80) ? 0xE000 : 0);
    return static_cast<int>(MapVirtualKeyA(cScan, MAPVK_VSC_TO_VK_EX));
}

std::string NameOf(int aKey)
{
    switch (aKey)
    {
    case 0: return "nothing";
    case VK_MBUTTON: return "Middle mouse";
    case VK_XBUTTON1: return "Mouse 4";
    case VK_XBUTTON2: return "Mouse 5";
    }
    if ((aKey >= 'A' && aKey <= 'Z') || (aKey >= '0' && aKey <= '9'))
        return std::string(1, static_cast<char>(aKey));
    if (aKey >= VK_F1 && aKey <= VK_F12)
        return "F" + std::to_string(aKey - VK_F1 + 1);
    const uint32_t cButton = Button(aKey);
    char name[64]{};
    const LONG cScan = static_cast<LONG>((cButton & 0x7F) << 16) | ((cButton & 0x80) ? 1 << 24 : 0);
    if (!cButton || GetKeyNameTextA(cScan, name, sizeof(name)) <= 0)
        return "Key " + std::to_string(aKey);
    return name;
}

const char* Title(Action aAction) noexcept
{
    return aAction < kCount ? s_rows[aAction].cpTitle : "";
}

std::string Shares(Action aAction)
{
    const int cKey = Code(aAction);
    std::string others;
    for (uint32_t i = 0; cKey && i < kCount; ++i)
    {
        const auto cOther = static_cast<Action>(i);
        if (cOther != aAction && Code(cOther) == cKey && !IsPair(aAction, cOther))
            others += (others.empty() ? "" : ", ") + std::string(s_rows[i].cpTitle);
    }
    return others;
}

bool IsMicOpen() noexcept
{
    Refresh();
    return s_isMicOpen;
}

void SetMicOpen(bool aIsOpen) noexcept
{
    Refresh();
    std::scoped_lock _(s_lock);
    s_isMicOpen = aIsOpen;
    Save();
    ++s_version;
    spdlog::info("Keys: the microphone is {}", aIsOpen ? "always open" : "on the talk key");
}

bool IsNeeded(int aKey) noexcept
{
    constexpr int s_keys[] = {'W', 'A', 'S', 'D', 'E', VK_SPACE, VK_TAB, VK_RETURN, VK_LWIN, VK_RWIN, VK_ESCAPE, VK_RCONTROL, VK_LBUTTON, VK_RBUTTON, VK_OEM_3};
    return std::find(std::begin(s_keys), std::end(s_keys), aKey) != std::end(s_keys);
}
} // namespace ModKeys
