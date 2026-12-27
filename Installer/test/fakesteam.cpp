// stands in for steam.exe: "signs in" after 3 seconds
#include <windows.h>
int WINAPI WinMain(HINSTANCE,HINSTANCE,LPSTR,int){ DWORD p=GetCurrentProcessId(),u=0; const char*k="Software\\Valve\\Steam\\ActiveProcess"; RegSetKeyValueA(HKEY_CURRENT_USER,k,"pid",REG_DWORD,&p,4); RegSetKeyValueA(HKEY_CURRENT_USER,k,"ActiveUser",REG_DWORD,&u,4); Sleep(3000); u=1234; RegSetKeyValueA(HKEY_CURRENT_USER,k,"ActiveUser",REG_DWORD,&u,4); Sleep(600000); return 0; }
