
#include <TiltedReverse/Code/reverse/include/Debug.hpp>
#include "TargetConfig.h"
#include "launcher.h"

#include "loader/ExeLoader.h"
#include "loader/PathRerouting.h"

#include "Utils/Error.h"
#include "Utils/FileVersion.inl"

#include "oobe/PathSelection.h"
#include "oobe/PathArgument.h"
#include "oobe/SupportChecks.h"
#include "steam/SteamLoader.h"

#include "base/dialogues/win/TaskDialog.h"
#include "utils/Registry.h"

#include <BranchInfo.h>
#include <ModPack.h>
#include <TiltedCore/Filesystem.hpp>
#include <cwctype>
#include <thread>

// These symbols are defined within the client code skyrimtogetherclient
extern void InstallStartHook();
extern void RunTiltedApp();
extern void RunTiltedInit(const std::filesystem::path& acGamePath, const TiltedPhoques::String& aExeVersion);

// Defined in EarlyLoad.dll
bool __declspec(dllimport) EarlyInstallSucceeded();

HICON g_SharedWindowIcon = nullptr;

namespace launcher
{
static LaunchContext* g_context = nullptr;

LaunchContext* GetLaunchContext()
{
#if 0
    if (!g_context)
        __debugbreak();
#endif
    return g_context;
}

bool LaunchContext::GetLoaded()
{
    return isLoaded;
}

// Everything is nothing, life is worth living, just look to the stars
#define DIE_NOW(err)  \
    {                 \
        Die(err);     \
        return false; \
    }

void SetMaxstdio()
{
    const auto handle = GetModuleHandleW(L"API-MS-WIN-CRT-STDIO-L1-1-0.DLL");
    if (!handle)
        return;

    const auto setmaxstdioFunc = reinterpret_cast<decltype(&_setmaxstdio)>(GetProcAddress(handle, "_setmaxstdio"));

    if (!setmaxstdioFunc)
        return;

    setmaxstdioFunc(8192);
}

// Two copies out of one folder, one of them opened by hand while the other one restarted itself, moved the same new mods into place and
// kept each other's files open (31/12). One of these is there as long as a copy of this folder runs, the other one while mods are put into place
static std::wstring NameOfFolder(const wchar_t* apWhat)
{
    uint64_t sum = 14695981039346656037ull;
    for (const wchar_t c : std::filesystem::path(TiltedPhoques::GetPath()).wstring())
        sum = (sum ^ static_cast<uint64_t>(towlower(c == L'/' ? L'\\' : c))) * 1099511628211ull;
    return std::wstring(L"Local\\SkyrimTogether-") + apWhat + L"-" + std::to_wstring(sum);
}

// Every copy that runs holds one of these places. How many others do, 0 for none
static bool IsAnotherOpen(HANDLE& arMine)
{
    // As often as copies run it can be taken, so the first one that is free is ours and the others tell who else is there
    bool isAnother = false;
    for (const wchar_t* pPlace : {L"copy1", L"copy2", L"copy3", L"copy4"})
    {
        const HANDLE cHandle = CreateMutexW(nullptr, FALSE, NameOfFolder(pPlace).c_str());
        if (!cHandle)
            continue;
        if (const DWORD cGot = WaitForSingleObject(cHandle, 0); cGot != WAIT_OBJECT_0 && cGot != WAIT_ABANDONED)
        {
            isAnother = true;
            CloseHandle(cHandle);
        }
        else if (!arMine)
            arMine = cHandle; // kept until this game is gone
        else
        {
            ReleaseMutex(cHandle);
            CloseHandle(cHandle);
        }
    }
    return isAnother;
}

// On the screen while the new mods are put in place: over a minute of nothing looked like a failed start (31/12).
// Its own thread, so Windows doesn't call it stuck
struct InstallingNotice
{
    std::thread Thread;
    DWORD Id{0};

    explicit InstallingNotice(bool aShow)
    {
        if (!aShow)
            return;
        const HANDLE cReady = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        Thread = std::thread(
            [this, cReady]
            {
                Id = GetCurrentThreadId();
                constexpr int cWide = 520, cHigh = 110;
                const HWND cWindow = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"\nInstalling the update, this can take two minutes.\n\nThe game opens by itself. Please don't start it again.", WS_POPUP | WS_BORDER | WS_VISIBLE | SS_CENTER,
                                                     (GetSystemMetrics(SM_CXSCREEN) - cWide) / 2, (GetSystemMetrics(SM_CYSCREEN) - cHigh) / 2, cWide, cHigh, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
                MSG message{};
                PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE); // the queue exists before anyone posts to it
                SetEvent(cReady);
                while (GetMessageW(&message, nullptr, 0, 0) > 0)
                    DispatchMessageW(&message);
                if (cWindow)
                    DestroyWindow(cWindow);
            });
        WaitForSingleObject(cReady, INFINITE);
        CloseHandle(cReady);
    }

    ~InstallingNotice()
    {
        if (!Thread.joinable())
            return;
        PostThreadMessageW(Id, WM_QUIT, 0, 0);
        Thread.join();
    }
};

// False: this copy has to close, the other one goes on
static bool PutModsInPlace(bool aIsRestart)
{
    // Our test games run two at a time out of one folder
    wchar_t test[4]{};
    const bool cIsTest = GetEnvironmentVariableW(L"STR_TESTDIR", test, _countof(test));
    const HANDLE cPlacing = CreateMutexW(nullptr, FALSE, NameOfFolder(L"placing").c_str());
    const DWORD cGot = cPlacing ? WaitForSingleObject(cPlacing, cIsTest ? 120'000 : 0) : WAIT_OBJECT_0;
    if (cGot != WAIT_OBJECT_0 && cGot != WAIT_ABANDONED)
    {
        // Another copy is starting this very moment, after an update as a rule
        CloseHandle(cPlacing);
        if (!aIsRestart)
            MessageBoxW(nullptr, L"Skyrim Together is just starting, or putting an update in place. It opens by itself in a moment, there's nothing to do.", L"Skyrim Together", MB_ICONINFORMATION | MB_SETFOREGROUND);
        return false;
    }
    static HANDLE s_mine = nullptr;
    bool isAnother = IsAnotherOpen(s_mine);
    // A game that was closed a moment ago needs a while until it's really gone
    for (const uint64_t cUntil = GetTickCount64() + 15'000; isAnother && (!cIsTest || ModPack::HasStaged()) && GetTickCount64() < cUntil;)
    {
        if (s_mine)
        {
            ReleaseMutex(s_mine);
            CloseHandle(s_mine);
            s_mine = nullptr;
        }
        Sleep(500);
        isAnother = IsAnotherOpen(s_mine);
    }
    const bool cHasStaged = ModPack::HasStaged(), cCanGoOn = !isAnother || (cIsTest && !cHasStaged);
    if (!isAnother)
    {
        const InstallingNotice cNotice(cHasStaged && !cIsTest);
        ModPack::OnStart();
    }
    if (cPlacing)
    {
        ReleaseMutex(cPlacing);
        CloseHandle(cPlacing);
    }
    if (!cCanGoOn && !aIsRestart)
        MessageBoxW(nullptr, cHasStaged ? L"New mods from the server are ready, but another Skyrim Together is still open and uses the old ones.\n\nClose that game, then start again."
                                        : L"Skyrim Together is already open.\n\nIf you just updated, it's starting again by itself, that takes a minute. If you can't see it anywhere, end SkyrimTogether.exe in the Task Manager and start again.",
                    L"Skyrim Together", MB_ICONINFORMATION | MB_SETFOREGROUND);
    return cCanGoOn;
}

int StartUp(int argc, char** argv)
{
    // Started by the version before an update (UpdateService): it has to be gone first
    wchar_t waitFor[16]{};
    const bool cIsRestart = GetEnvironmentVariableW(L"STR_WAIT_FOR", waitFor, _countof(waitFor));
    if (cIsRestart)
    {
        if (HANDLE hOther = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(waitFor, nullptr, 10)))
        {
            WaitForSingleObject(hOther, 60000);
            CloseHandle(hOther);
        }
        SetEnvironmentVariableW(L"STR_WAIT_FOR", nullptr);
        Sleep(1000);
    }
    // Mods by others that came from a server, while no game has them open
    if (!PutModsInPlace(cIsRestart))
        return 0;

    bool askSelect = (GetAsyncKeyState(VK_SPACE) & 0x8000);
    if (!HandleArguments(argc, argv, askSelect))
        return -1;

    // TODO(Force): Make some InitSharedResources func.
    g_SharedWindowIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(102));

#if (!IS_MASTER)
    TiltedPhoques::Debug::CreateConsole();
#endif

    SetMaxstdio();

    if (!EarlyInstallSucceeded())
        DIE_NOW(L"Early load install failed. Tell Force about this.");

    auto LC = std::make_unique<LaunchContext>();
    g_context = LC.get();

    {
        const wchar_t* ec = nullptr;
        const auto status = oobe::ReportModCompatabilityStatus();
        switch (status)
        {
        case oobe::CompatabilityStatus::kDX11Unsupported: ec = L"Device does not support DirectX 11"; break;
        case oobe::CompatabilityStatus::kOldOS: ec = L"Operating system unsupported. Please upgrade to Windows 8.1 or greater"; break;
        }

        if (ec)
            DIE_NOW(ec);
    }

    if (!oobe::SelectInstall(askSelect))
        DIE_NOW(L"Failed to select game install.");

    // Bind path environment.
    loader::InstallPathRouting(LC->gamePath);
    steam::Load(LC->gamePath);

    if (!LoadProgram(*LC))
        return 3;

    InstallStartHook();
    // Initialize all hooks before calling game init
    // TiltedPhoques::Initializer::RunAll();
    RunTiltedInit(LC->gamePath, LC->Version);

    // This shouldn't return until the game is killed
    LC->gameMain();
    return 0;
}

bool LoadProgram(LaunchContext& LC)
{
    auto content = TiltedPhoques::LoadFile(LC.exePath);
    if (content.empty())
        DIE_NOW(L"Failed to mount game executable");

    LC.Version = QueryFileVersion(LC.exePath.c_str());
    if (LC.Version.empty())
        DIE_NOW(L"Failed to query game version");
    LC.SetLoaded();

    ExeLoader loader(CurrentTarget.exeLoadSz);
    if (!loader.Load(reinterpret_cast<uint8_t*>(content.data())))
        DIE_NOW(L"Fatal error while mapping executable");

    LC.gameMain = loader.GetEntryPoint();
    return true;
}

void InitClient()
{
    // Jump into client code.
    RunTiltedApp();
}

bool HandleArguments(int aArgc, char** aArgv, bool& aAskSelect)
{
    for (int i = 1; i < aArgc; i++)
    {
        if (std::strcmp(aArgv[i], "-r") == 0)
            aAskSelect = true;
        else if (std::strcmp(aArgv[i], "--exePath") == 0)
        {
            if (i + 1 >= aArgc)
            {
                SetLastError(ERROR_BAD_PATHNAME);
                Die(L"No exe path specified", true);
                return false;
            }

            if (!oobe::PathArgument(aArgv[i + 1]))
            {
                SetLastError(ERROR_BAD_ARGUMENTS);
                Die(L"Failed to parse path argument", true);
                return false;
            }
        }
    }

    return true;
}
} // namespace launcher

// CreateProcess in suspended mode.
// Inject usvfs_64.dll -> invoke InitHooks
// (https://github.com/ModOrganizer2/usvfs/blob/f8051c179dee114b7e06c5dab2482977c285d611/src/usvfs_dll/usvfs.cpp#L352)
// Resume proc

// InjectDLLRemoteThread ->SkipInit
