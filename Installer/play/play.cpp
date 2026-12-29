// The desktop icon "Skyrim Together". Gets everything ready for somebody who only wants to double click: Steam is running,
// Skyrim has been opened once, the starter save is there, and who they are is asked in a window, once. Then it starts the
// game with the STR_ variables that SharedWorldService.cpp reads, which load the save, connect and log in.
//
// In the folder SkyrimTogetherReborn, with next to it in install\: server.txt (address:port), password.txt (of the server)
// and STR_Start.ess. For another server: delete server.txt, then this asks for a join code or an address.

#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <wincrypt.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include "resource.h"

namespace fs = std::filesystem;
using std::wstring;

namespace
{
constexpr wchar_t kTitle[] = L"Skyrim Together";
constexpr wchar_t kHelpPage[] = L"https://github.com/Makwaio/skyrim-shared-world#something-doesnt-work";
constexpr wchar_t kDownloadPage[] = L"https://github.com/Makwaio/skyrim-shared-world/releases/latest";
constexpr wchar_t kOwnKey[] = L"Software\\SkyrimTogetherSharedWorld";
constexpr wchar_t kPathKey[] = L"Software\\TiltedPhoques\\TiltedEvolution\\Skyrim Special Edition"; // PathSelection.cpp reads it
constexpr wchar_t kSteamKey[] = L"Software\\Valve\\Steam";

HINSTANCE s_instance = nullptr;
HFONT s_headingFont = nullptr;

// ---------------------------------------------------------------- small things

std::string Trim(std::string aText)
{
    const auto cIsSpace = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    aText.erase(aText.begin(), std::find_if_not(aText.begin(), aText.end(), cIsSpace));
    aText.erase(std::find_if_not(aText.rbegin(), aText.rend(), cIsSpace).base(), aText.end());
    return aText;
}

// The first line of a small text file, nothing if there is none
std::string ReadLine(const fs::path& acPath)
{
    std::ifstream file(acPath, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (text.rfind("\xEF\xBB\xBF", 0) == 0)
        text.erase(0, 3);
    text = Trim(text);
    return Trim(text.substr(0, text.find('\n')));
}

bool WriteText(const fs::path& acPath, const std::string& acText)
{
    std::ofstream file(acPath, std::ios::binary | std::ios::trunc);
    file << acText;
    file.close();
    return static_cast<bool>(file);
}

wstring Widen(const std::string& acText)
{
    return wstring(acText.begin(), acText.end()); // only used for ASCII
}

bool Exists(const fs::path& acPath)
{
    std::error_code ec;
    return fs::exists(acPath, ec);
}

wstring ReadRegistry(HKEY aRoot, const wchar_t* acpKey, const wchar_t* acpName)
{
    wchar_t value[1024]{};
    DWORD size = sizeof(value);
    return RegGetValueW(aRoot, acpKey, acpName, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS ? value : L"";
}

DWORD ReadRegistryNumber(HKEY aRoot, const wchar_t* acpKey, const wchar_t* acpName)
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    return RegGetValueW(aRoot, acpKey, acpName, RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS ? value : 0;
}

void WriteRegistry(const wchar_t* acpKey, const wchar_t* acpName, const wstring& acValue)
{
    RegSetKeyValueW(HKEY_CURRENT_USER, acpKey, acpName, REG_SZ, acValue.c_str(), static_cast<DWORD>((acValue.size() + 1) * sizeof(wchar_t)));
}

void Open(const wchar_t* acpWhat)
{
    ShellExecuteW(nullptr, L"open", acpWhat, nullptr, nullptr, SW_SHOWNORMAL);
}

fs::path SkyrimDocuments()
{
    PWSTR documents = nullptr;
    fs::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_CREATE, nullptr, &documents)))
        path = fs::path(documents) / L"My Games" / L"Skyrim Special Edition";
    CoTaskMemFree(documents);
    return path;
}

// "1-7-104-0", the way the Address Library names its files
wstring VersionOf(const fs::path& acExe)
{
    DWORD unused = 0;
    const DWORD cSize = GetFileVersionInfoSizeW(acExe.c_str(), &unused);
    std::vector<char> data(cSize);
    VS_FIXEDFILEINFO* pInfo = nullptr;
    UINT length = 0;
    if (!cSize || !GetFileVersionInfoW(acExe.c_str(), 0, cSize, data.data()) || !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&pInfo), &length) || !pInfo)
        return {};
    wchar_t text[64];
    swprintf_s(text, L"%u-%u-%u-%u", HIWORD(pInfo->dwFileVersionMS), LOWORD(pInfo->dwFileVersionMS), HIWORD(pInfo->dwFileVersionLS), LOWORD(pInfo->dwFileVersionLS));
    return text;
}

std::vector<int> VersionNumbers(const wstring& acText)
{
    std::vector<int> numbers;
    int number = -1;
    for (const wchar_t c : acText + L"-")
    {
        if (c >= L'0' && c <= L'9')
            number = std::max(number, 0) * 10 + (c - L'0');
        else if (number >= 0)
        {
            numbers.push_back(number);
            number = -1;
        }
    }
    return numbers;
}

std::vector<DWORD> ProcessesNamed(const wchar_t* acpName)
{
    std::vector<DWORD> found;
    const HANDLE cSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (cSnapshot == INVALID_HANDLE_VALUE)
        return found;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(cSnapshot, &entry); more; more = Process32NextW(cSnapshot, &entry))
    {
        if (_wcsicmp(entry.szExeFile, acpName) == 0)
            found.push_back(entry.th32ProcessID);
    }
    CloseHandle(cSnapshot);
    return found;
}

// ---------------------------------------------------------------- windows

enum class Kind { Info, Warning };

enum class Pressed { Closed, First, Second };

// A message with one or two buttons
Pressed Tell(const wchar_t* acpHeading, const wstring& acText, const wchar_t* acpButton = L"OK", const wchar_t* acpOther = nullptr, Kind aKind = Kind::Warning)
{
    TASKDIALOG_BUTTON buttons[] = {{100, acpButton}, {101, acpOther}};
    TASKDIALOGCONFIG config{sizeof(config)};
    config.hInstance = s_instance;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    config.pszWindowTitle = kTitle;
    config.pszMainIcon = aKind == Kind::Info ? TD_INFORMATION_ICON : TD_WARNING_ICON;
    config.pszMainInstruction = acpHeading;
    config.pszContent = acText.c_str();
    config.pButtons = buttons;
    config.cButtons = acpOther ? 2 : 1;
    config.nDefaultButton = 100;
    int pressed = 0;
    if (FAILED(TaskDialogIndirect(&config, &pressed, nullptr, nullptr)))
    {
        const wstring cText = wstring(acpHeading) + L"\n\n" + acText;
        pressed = MessageBoxW(nullptr, cText.c_str(), kTitle, (acpOther ? MB_OKCANCEL : MB_OK) | (aKind == Kind::Info ? MB_ICONINFORMATION : MB_ICONWARNING) | MB_SETFOREGROUND) == IDOK ? 100 : 101;
    }
    return pressed == 100 ? Pressed::First : pressed == 101 ? Pressed::Second : Pressed::Closed;
}

void TellWithHelp(const wchar_t* acpHeading, const wstring& acText)
{
    if (Tell(acpHeading, acText, L"Close", L"Show me help") == Pressed::Second)
        Open(kHelpPage);
}

void Prepare(HWND aWindow)
{
    SendMessageW(aWindow, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(LoadImageW(s_instance, MAKEINTRESOURCEW(IDI_PLAY), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED)));
    SendMessageW(aWindow, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(LoadImageW(s_instance, MAKEINTRESOURCEW(IDI_PLAY), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED)));
    LOGFONTW font{};
    GetObjectW(reinterpret_cast<HFONT>(SendMessageW(aWindow, WM_GETFONT, 0, 0)), sizeof(font), &font);
    font.lfHeight = font.lfHeight * 3 / 2;
    font.lfWeight = FW_SEMIBOLD;
    if (!s_headingFont)
        s_headingFont = CreateFontIndirectW(&font);
    SendDlgItemMessageW(aWindow, IDC_HEADING, WM_SETFONT, reinterpret_cast<WPARAM>(s_headingFont), TRUE);
    // Also when Windows doesn't let this take over the keyboard, it has to be on top where people see it
    SetWindowPos(aWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetWindowPos(aWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    SetForegroundWindow(aWindow);
}

INT_PTR ErrorColor(WPARAM aDc, LPARAM aControl)
{
    if (GetDlgCtrlID(reinterpret_cast<HWND>(aControl)) != IDC_ERROR)
        return FALSE;
    SetTextColor(reinterpret_cast<HDC>(aDc), RGB(196, 43, 28));
    SetBkMode(reinterpret_cast<HDC>(aDc), TRANSPARENT);
    return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_BTNFACE));
}

wstring TextOf(HWND aWindow, int aItem)
{
    wchar_t text[512]{};
    GetDlgItemTextW(aWindow, aItem, text, static_cast<int>(std::size(text)));
    return text;
}

bool IsAscii(const wstring& acText)
{
    return std::all_of(acText.begin(), acText.end(), [](const wchar_t c) { return c >= 32 && c < 127; });
}

std::string Narrow(const wstring& acText)
{
    std::string text;
    for (const wchar_t c : acText)
        text += static_cast<char>(c);
    return Trim(text);
}

// The server keeps letters, digits, - and _ of a name (WorldStoreService::AccountKey)
const wchar_t* WhatsWrong(const wstring& acName, const wstring& acSecret)
{
    if (acName.empty())
        return L"Type a name first.";
    if (acName.size() > 32 || !std::all_of(acName.begin(), acName.end(), [](const wchar_t c) { return c < 127 && (isalnum(static_cast<int>(c)) || c == L'-' || c == L'_'); }))
        return L"The name has to be one word: only letters and numbers, no spaces.";
    if (acSecret.empty())
        return L"Type a password too.";
    if (!IsAscii(acSecret))
        return L"Use only normal letters, numbers and signs in the password.";
    if (acSecret.size() < 4)
        return L"The password needs at least 4 letters or numbers.";
    return nullptr;
}

struct Login
{
    std::string Name;
    std::string Secret;
    bool Again{}; // asked before, and the game didn't get in with it
};

INT_PTR CALLBACK LoginProc(HWND aWindow, UINT aMessage, WPARAM aParam, LPARAM aData)
{
    switch (aMessage)
    {
    case WM_INITDIALOG:
    {
        SetWindowLongPtrW(aWindow, DWLP_USER, aData);
        Prepare(aWindow);
        const auto& cLogin = *reinterpret_cast<Login*>(aData);
        SetDlgItemTextW(aWindow, IDC_TEXT, cLogin.Again ? L"Please type your name and password again. It has to be the same name and password as before." : L"New here? Make up a name and a password and remember them.\nPlayed here before? Type the same ones as last time.");
        SetDlgItemTextW(aWindow, IDC_NAME, Widen(cLogin.Name).c_str());
        SendDlgItemMessageW(aWindow, IDC_NAME, EM_SETLIMITTEXT, 32, 0);
        SendDlgItemMessageW(aWindow, IDC_SECRET, EM_SETLIMITTEXT, 64, 0);
        SetFocus(GetDlgItem(aWindow, cLogin.Name.empty() ? IDC_NAME : IDC_SECRET));
        return FALSE;
    }
    case WM_CTLCOLORSTATIC: return ErrorColor(aParam, aData);
    case WM_COMMAND:
        if (HIWORD(aParam) == EN_CHANGE)
            SetDlgItemTextW(aWindow, IDC_ERROR, L"");
        switch (LOWORD(aParam))
        {
        case IDC_SHOW:
        {
            const HWND cEdit = GetDlgItem(aWindow, IDC_SECRET);
            SendMessageW(cEdit, EM_SETPASSWORDCHAR, IsDlgButtonChecked(aWindow, IDC_SHOW) ? 0 : 0x25CF, 0);
            InvalidateRect(cEdit, nullptr, TRUE);
            return TRUE;
        }
        case IDOK:
        {
            const wstring cName = Widen(Narrow(TextOf(aWindow, IDC_NAME)));
            const wstring cSecret = TextOf(aWindow, IDC_SECRET);
            const wchar_t* pWrong = IsAscii(TextOf(aWindow, IDC_NAME)) ? WhatsWrong(cName, cSecret) : WhatsWrong(L"?", cSecret);
            if (pWrong)
            {
                SetDlgItemTextW(aWindow, IDC_ERROR, pWrong);
                MessageBeep(MB_ICONWARNING);
                return TRUE;
            }
            auto& login = *reinterpret_cast<Login*>(GetWindowLongPtrW(aWindow, DWLP_USER));
            login.Name = Narrow(cName);
            login.Secret = Narrow(cSecret);
            EndDialog(aWindow, IDOK);
            return TRUE;
        }
        case IDCANCEL: EndDialog(aWindow, IDCANCEL); return TRUE;
        }
    }
    return FALSE;
}

struct Server
{
    std::string Address;
    std::string Password;
};

bool IsAddress(const std::string& acText)
{
    const size_t cColon = acText.rfind(':');
    if (cColon == std::string::npos || cColon == 0 || acText.size() - cColon < 2 || acText.size() - cColon > 6)
        return false;
    return std::all_of(acText.begin() + cColon + 1, acText.end(), [](unsigned char c) { return isdigit(c); }) &&
           std::all_of(acText.begin(), acText.begin() + cColon, [](unsigned char c) { return isalnum(c) || c == '.' || c == '-' || c == '_'; });
}

// A join code is "STR|address:port|password" in Base64
bool FromJoinCode(const std::string& acCode, Server& aServer)
{
    std::string code;
    std::copy_if(acCode.begin(), acCode.end(), std::back_inserter(code), [](unsigned char c) { return !isspace(c) && c != '"'; });
    char text[512]{};
    DWORD size = sizeof(text) - 1;
    if (!CryptStringToBinaryA(code.c_str(), 0, CRYPT_STRING_BASE64, reinterpret_cast<BYTE*>(text), &size, nullptr, nullptr))
        return false;
    const std::string cText(text, size);
    const size_t cEnd = cText.find('|', 4);
    if (cText.rfind("STR|", 0) != 0 || cEnd == std::string::npos || !IsAddress(cText.substr(4, cEnd - 4)))
        return false;
    aServer = {cText.substr(4, cEnd - 4), cText.substr(cEnd + 1)};
    return true;
}

INT_PTR CALLBACK ServerProc(HWND aWindow, UINT aMessage, WPARAM aParam, LPARAM aData)
{
    switch (aMessage)
    {
    case WM_INITDIALOG:
        SetWindowLongPtrW(aWindow, DWLP_USER, aData);
        Prepare(aWindow);
        return TRUE;
    case WM_CTLCOLORSTATIC: return ErrorColor(aParam, aData);
    case WM_COMMAND:
        if (HIWORD(aParam) == EN_CHANGE)
            SetDlgItemTextW(aWindow, IDC_ERROR, L"");
        if (LOWORD(aParam) == IDOK)
        {
            auto& server = *reinterpret_cast<Server*>(GetWindowLongPtrW(aWindow, DWLP_USER));
            const std::string cText = Narrow(TextOf(aWindow, IDC_ADDRESS));
            if (IsAddress(cText))
                server = {cText, Narrow(TextOf(aWindow, IDC_SECRET))};
            else if (!FromJoinCode(cText, server))
            {
                SetDlgItemTextW(aWindow, IDC_ERROR, L"That isn't a complete join code or address. Copy all of it and try again.");
                return TRUE;
            }
            EndDialog(aWindow, IDOK);
            return TRUE;
        }
        if (LOWORD(aParam) == IDCANCEL)
            EndDialog(aWindow, IDCANCEL);
    }
    return FALSE;
}

// A window with a moving bar that stays until something is the case
struct Wait
{
    const wchar_t* Heading;
    wstring Text;
    std::function<bool()> IsDone;
    bool Quiet{}; // closing the window only hides it: there is nothing to cancel
};

INT_PTR CALLBACK WaitProc(HWND aWindow, UINT aMessage, WPARAM aParam, LPARAM aData)
{
    switch (aMessage)
    {
    case WM_INITDIALOG:
    {
        SetWindowLongPtrW(aWindow, DWLP_USER, aData);
        Prepare(aWindow);
        const auto& cWait = *reinterpret_cast<Wait*>(aData);
        SetDlgItemTextW(aWindow, IDC_HEADING, cWait.Heading);
        SetDlgItemTextW(aWindow, IDC_TEXT, cWait.Text.c_str());
        if (cWait.Quiet)
            ShowWindow(GetDlgItem(aWindow, IDCANCEL), SW_HIDE);
        SendDlgItemMessageW(aWindow, IDC_BAR, PBM_SETMARQUEE, TRUE, 25);
        SetTimer(aWindow, 1, 500, nullptr);
        SetFocus(aWindow); // not on Cancel: somebody who is typing would press it with Enter
        return FALSE;
    }
    case WM_TIMER:
        if (reinterpret_cast<Wait*>(GetWindowLongPtrW(aWindow, DWLP_USER))->IsDone())
            EndDialog(aWindow, IDOK);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(aParam) == IDCANCEL)
            EndDialog(aWindow, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

bool WaitFor(Wait aWait)
{
    return DialogBoxParamW(s_instance, MAKEINTRESOURCEW(IDD_WAIT), nullptr, WaitProc, reinterpret_cast<LPARAM>(&aWait)) == IDOK;
}

// ---------------------------------------------------------------- the steps

struct Place
{
    fs::path Here; // Data\SkyrimTogetherReborn
    fs::path Data;
    fs::path Game;
};

void TellAntivirus(const wstring& acWhat)
{
    TellWithHelp(L"A part of Skyrim Together is missing",
        L"This is gone: " + acWhat + L"\n\nAlmost always the antivirus took it away, because it doesn't know this program. "
        L"Open your antivirus, look for \"Quarantine\" or \"History\", and restore it there. Then run the installer again.");
}

bool HasAllFiles(const Place& acPlace)
{
    for (const wchar_t* pName : {L"SkyrimTogether.exe", L"EarlyLoad.dll", L"TPProcess.exe", L"libcef.dll", L"d3dcompiler_47.dll"})
    {
        if (!Exists(acPlace.Here / pName))
        {
            TellAntivirus(pName);
            return false;
        }
    }
    return true;
}

// The Address Library that came with the installer says for which Skyrim this was made
bool IsRightVersion(const Place& acPlace)
{
    const wstring cVersion = VersionOf(acPlace.Game / L"SkyrimSE.exe");
    if (cVersion.empty() || Exists(acPlace.Data / L"SKSE" / L"Plugins" / (L"versionlib-" + cVersion + L".bin")))
        return true;
    std::vector<int> newest;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(acPlace.Data / L"SKSE" / L"Plugins", ec))
    {
        const wstring cName = entry.path().filename().wstring();
        if (cName.rfind(L"versionlib-", 0) == 0)
            newest = std::max(newest, VersionNumbers(cName));
    }
    if (newest.empty())
        TellAntivirus(L"the Address Library");
    else if (VersionNumbers(cVersion) < newest)
        TellWithHelp(L"Your Skyrim is too old", L"Open Steam, click Library, and let Skyrim update. In Steam: right click Skyrim, Properties, Updates. When it's done, start this again.");
    else if (Tell(L"Skyrim was updated", L"Steam put a newer Skyrim on this PC, and this Skyrim Together doesn't know it yet. Look if there is a new installer. If there isn't, ask the person who runs your server.", L"Look for a new installer", L"Close") == Pressed::First)
        Open(kDownloadPage);
    return false;
}

bool IsSteamReady()
{
    const DWORD cPid = ReadRegistryNumber(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"pid");
    if (!cPid || !ReadRegistryNumber(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser"))
        return false;
    const auto cRunning = ProcessesNamed(L"steam.exe");
    return std::find(cRunning.begin(), cRunning.end(), cPid) != cRunning.end();
}

// Without Steam the game closes again without saying why
bool StartSteam()
{
    if (IsSteamReady())
        return true;
    const wstring cSteam = ReadRegistry(HKEY_CURRENT_USER, kSteamKey, L"SteamExe");
    if (cSteam.empty() || !Exists(cSteam))
    {
        TellWithHelp(L"Steam isn't on this PC", L"Skyrim needs Steam. Install Steam, sign in, and start this again.");
        return false;
    }
    if (ProcessesNamed(L"steam.exe").empty())
        ShellExecuteW(nullptr, L"open", cSteam.c_str(), nullptr, fs::path(cSteam).parent_path().c_str(), SW_SHOWNORMAL);
    int calm = 0; // it says it's ready a moment before it is
    return WaitFor({L"Starting Steam...", L"If Steam asks you to sign in, do that now. Skyrim starts by itself after that.", [&calm]() { calm = IsSteamReady() ? calm + 1 : 0; return calm > 8; }});
}

// Skyrim's own launcher makes its settings files and picks the graphics, without them the game won't start
bool HasRunOnce()
{
    const fs::path cSettings = SkyrimDocuments() / L"SkyrimPrefs.ini";
    if (Exists(cSettings))
        return true;
    if (Tell(L"Skyrim has to be opened once first", L"This is only needed the very first time.\n\nClick OK and wait for the Skyrim window with PLAY on it. Don't click PLAY, click EXIT. After that this carries on by itself.", L"OK", L"Cancel", Kind::Info) != Pressed::First)
        return false;
    Open(L"steam://rungameid/489830");
    int calm = 0;
    return WaitFor({L"Waiting for Skyrim...", L"In the Skyrim window with PLAY on it, click EXIT.\nThis can take a few minutes the first time.",
        [&]() { calm = Exists(cSettings) && ProcessesNamed(L"SkyrimSELauncher.exe").empty() && ProcessesNamed(L"SkyrimSE.exe").empty() ? calm + 1 : 0; return calm > 6; }});
}

// The game has to be in a save before it can connect
void PutStarterSave(const Place& acPlace)
{
    const fs::path cFrom = acPlace.Here / L"install" / L"STR_Start.ess";
    const fs::path cTo = SkyrimDocuments() / L"Saves" / L"STR_Start.ess";
    std::error_code ec;
    const auto cSize = fs::file_size(cFrom, ec);
    if (ec || fs::file_size(cTo, ec) == cSize)
        return;
    fs::create_directories(cTo.parent_path(), ec);
    fs::copy_file(cFrom, cTo, fs::copy_options::overwrite_existing, ec);
}

BOOL CALLBACK FindGameWindow(HWND aWindow, LPARAM aData)
{
    auto& search = *reinterpret_cast<std::pair<DWORD, bool>*>(aData);
    DWORD pid = 0;
    GetWindowThreadProcessId(aWindow, &pid);
    RECT area{};
    if (pid == search.first && IsWindowVisible(aWindow) && GetWindowRect(aWindow, &area) && area.right - area.left > 200 && area.bottom - area.top > 100)
        search.second = true;
    return !search.second;
}

bool HasWindow(DWORD aPid)
{
    std::pair<DWORD, bool> search{aPid, false};
    EnumWindows(FindGameWindow, reinterpret_cast<LPARAM>(&search));
    return search.second;
}

bool IsRunning(const Place& acPlace)
{
    for (const DWORD cPid : ProcessesNamed(L"SkyrimTogether.exe"))
    {
        wchar_t path[1024]{};
        DWORD size = static_cast<DWORD>(std::size(path));
        const HANDLE cProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, cPid);
        const bool cSame = cProcess && QueryFullProcessImageNameW(cProcess, 0, path, &size) && _wcsicmp(path, (acPlace.Here / L"SkyrimTogether.exe").c_str()) == 0;
        if (cProcess)
            CloseHandle(cProcess);
        if (cSame)
            return true;
    }
    return false;
}

bool GetServer(const Place& acPlace, Server& aServer)
{
    const fs::path cAddress = acPlace.Here / L"install" / L"server.txt";
    const fs::path cPassword = acPlace.Here / L"install" / L"password.txt";
    aServer = {ReadLine(cAddress), ReadLine(cPassword)};
    if (!aServer.Address.empty())
        return true;
    if (DialogBoxParamW(s_instance, MAKEINTRESOURCEW(IDD_SERVER), nullptr, ServerProc, reinterpret_cast<LPARAM>(&aServer)) != IDOK)
        return false;
    std::error_code ec;
    fs::create_directories(cAddress.parent_path(), ec);
    WriteText(cAddress, aServer.Address);
    WriteText(cPassword, aServer.Password);
    return true;
}

// The game leaves a ticket behind that gets it back in. Without one, for this server, somebody has to say who they are.
bool GetLogin(const Server& acServer, Login& aLogin)
{
    if (ReadLine(SkyrimDocuments() / L"Saves" / L"STR_Ticket.txt") == acServer.Address)
        return true;
    const wstring cAsked = ReadRegistry(HKEY_CURRENT_USER, kOwnKey, L"Server");
    const wstring cName = ReadRegistry(HKEY_CURRENT_USER, kOwnKey, L"Name");
    if (cAsked == Widen(acServer.Address) && IsAscii(cName))
    {
        aLogin.Name = Narrow(cName);
        aLogin.Again = !cName.empty();
    }
    if (DialogBoxParamW(s_instance, MAKEINTRESOURCEW(IDD_LOGIN), nullptr, LoginProc, reinterpret_cast<LPARAM>(&aLogin)) != IDOK)
        return false;
    WriteRegistry(kOwnKey, L"Server", Widen(acServer.Address));
    WriteRegistry(kOwnKey, L"Name", Widen(aLogin.Name));
    return true;
}

int Play()
{
    Place place;
    wchar_t self[1024]{};
    GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    place.Here = fs::path(self).parent_path();
    place.Data = place.Here.parent_path();
    place.Game = place.Data.parent_path();

    if (!Exists(place.Game / L"SkyrimSE.exe"))
    {
        TellWithHelp(L"Can't find Skyrim", L"Skyrim isn't where it was when Skyrim Together was installed. Install Skyrim Special Edition in Steam, then run the Skyrim Together installer again.");
        return 1;
    }
    if (IsRunning(place))
    {
        Tell(L"Skyrim Together is already open", L"Look for it at the bottom of your screen. If you only just started it: it takes a minute or two.\n\nIf it's stuck, restart your PC and try again.", L"OK", nullptr, Kind::Info);
        return 0;
    }
    if (!HasAllFiles(place) || !IsRightVersion(place) || !StartSteam() || !HasRunOnce())
        return 1;

    Server server;
    Login login;
    if (!GetServer(place, server) || !GetLogin(server, login))
        return 1;
    PutStarterSave(place);

    // The mods come as one file of about 750 MB and take 1.6 GB more once they're unpacked. Better said now than after the download
    const bool cIsFirst = !Exists(place.Here / L"install" / L"mods.txt");
    ULARGE_INTEGER free{};
    if (cIsFirst && GetDiskFreeSpaceExW(place.Game.c_str(), &free, nullptr, nullptr) && free.QuadPart < (2600ull << 20))
    {
        Tell(L"The disk is almost full", L"The first time, the game downloads the mods of the server. For that you need about 3 GB of free space on the disk Skyrim is on:\n" + place.Game.wstring() + L"\n\nMake some space and start this again.");
        return 1;
    }

    // Otherwise the game asks where SkyrimSE.exe is
    WriteRegistry(kPathKey, L"TitlePath", place.Game.wstring());
    WriteRegistry(kPathKey, L"TitleExe", (place.Game / L"SkyrimSE.exe").wstring());

    SetEnvironmentVariableA("STR_AUTOLOAD", "STR_Start");
    SetEnvironmentVariableA("STR_AUTOCONNECT", server.Address.c_str());
    SetEnvironmentVariableA("STR_PASSWORD", server.Password.c_str());
    SetEnvironmentVariableA("STR_AUTOLOGIN", login.Name.empty() ? nullptr : (login.Name + " " + login.Secret).c_str());

    const fs::path cExe = place.Here / L"SkyrimTogether.exe";
    wstring command = L"\"" + cExe.wstring() + L"\"";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(cExe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, place.Game.c_str(), &startup, &process))
    {
        const DWORD cError = GetLastError();
        if (cError == ERROR_FILE_NOT_FOUND || cError == ERROR_ACCESS_DENIED || cError == ERROR_VIRUS_INFECTED || cError == ERROR_VIRUS_DELETED)
            TellAntivirus(L"SkyrimTogether.exe");
        else
            TellWithHelp(L"Windows won't start Skyrim Together", L"Restart your PC and try again. If it still doesn't work, send a picture of this message to the person who runs your server.\n\nError " + std::to_wstring(cError));
        return 1;
    }
    AllowSetForegroundWindow(process.dwProcessId);

    const ULONGLONG cStart = GetTickCount64();
    bool isGone = false;
    WaitFor({L"Skyrim is starting...",
        cIsFirst ? L"The first time the game downloads the mods, about 750 MB. The bar at the top shows how long that takes. \"Update ready\"? Press F7, or close Skyrim and open this again."
                 : L"It takes a minute or two, and you get into the world by yourself. You don't have to click anything.",
        [&]()
        {
            isGone = WaitForSingleObject(process.hProcess, 0) == WAIT_OBJECT_0;
            return isGone || HasWindow(process.dwProcessId) || GetTickCount64() - cStart > 180000;
        },
        true});
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    if (isGone && !IsRunning(place))
    {
        TellWithHelp(L"Skyrim closed again", L"Try it one more time. If it happens again, restart your PC. If you have an antivirus, look there if it stopped \"SkyrimTogether.exe\" and allow it.");
        return 1;
    }
    return 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE aInstance, HINSTANCE, PWSTR, int)
{
    s_instance = aInstance;
    // Double clicked twice: the window of the first one is enough
    const HANDLE cMutex = CreateMutexW(nullptr, TRUE, L"SkyrimTogetherSharedWorldPlay");
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        if (const HWND cOther = FindWindowW(L"#32770", kTitle))
            SetForegroundWindow(cOther);
        return 0;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);
    const int cResult = Play();
    CloseHandle(cMutex);
    return cResult;
}
