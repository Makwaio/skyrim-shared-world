// Stands in for steam.exe in the installer test: "signed in" after 3 seconds
#include <windows.h>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    constexpr char kKey[] = "Software\\Valve\\Steam\\ActiveProcess";
    const DWORD cPid = GetCurrentProcessId();
    DWORD user = 0;
    RegSetKeyValueA(HKEY_CURRENT_USER, kKey, "pid", REG_DWORD, &cPid, sizeof(cPid));
    RegSetKeyValueA(HKEY_CURRENT_USER, kKey, "ActiveUser", REG_DWORD, &user, sizeof(user));
    Sleep(3000);
    user = 1234;
    RegSetKeyValueA(HKEY_CURRENT_USER, kKey, "ActiveUser", REG_DWORD, &user, sizeof(user));
    Sleep(600000);
    return 0;
}
