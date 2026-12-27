// Stands in for SkyrimTogether.exe in the installer test: writes down what it was started with and shows a window for a while.
// FAKE_MODE=quit: closes again right away, like a game that an antivirus stops.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>

int WINAPI WinMain(HINSTANCE aInstance, HINSTANCE, LPSTR, int)
{
    char path[1024];
    GetModuleFileNameA(nullptr, path, sizeof(path));
    std::strcpy(std::strrchr(path, '\\'), "\\env.txt");
    FILE* pFile = std::fopen(path, "w");
    char folder[1024];
    GetCurrentDirectoryA(sizeof(folder), folder);
    std::fprintf(pFile, "cwd=%s\n", folder);
    for (const char* pName : {"STR_AUTOLOAD", "STR_AUTOCONNECT", "STR_PASSWORD", "STR_AUTOLOGIN"})
    {
        char value[512] = "(none)";
        GetEnvironmentVariableA(pName, value, sizeof(value));
        std::fprintf(pFile, "%s=%s\n", pName, value);
    }
    std::fclose(pFile);

    char mode[16] = "";
    GetEnvironmentVariableA("FAKE_MODE", mode, sizeof(mode));
    if (std::strcmp(mode, "quit") == 0)
    {
        Sleep(1500);
        return 3;
    }
    Sleep(4000);
    CreateWindowA("STATIC", "Skyrim (fake)", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 640, 400, nullptr, nullptr, aInstance, nullptr);
    const ULONGLONG cEnd = GetTickCount64() + 6000;
    while (GetTickCount64() < cEnd)
    {
        MSG message;
        while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageA(&message);
        Sleep(20);
    }
    return 0;
}
