// stands in for SkyrimTogether.exe: writes its STR_ variables, shows a window
#include <windows.h>
#include <stdio.h>
#include <initializer_list>
int WINAPI WinMain(HINSTANCE i,HINSTANCE,LPSTR,int){ char self[1024]; GetModuleFileNameA(0,self,1024); char*s=strrchr(self,'\\'); strcpy(s,"\\env.txt"); FILE*f=fopen(self,"w"); char cwd[1024]; GetCurrentDirectoryA(1024,cwd); fprintf(f,"cwd=%s\n",cwd);
 for(const char*n:{"STR_AUTOLOAD","STR_AUTOCONNECT","STR_PASSWORD","STR_AUTOLOGIN"}){ char v[512]="(none)"; GetEnvironmentVariableA(n,v,512); fprintf(f,"%s=%s\n",n,v);} fclose(f);
 char m[16]=""; GetEnvironmentVariableA("FAKE_MODE",m,16); if(!strcmp(m,"quit")){Sleep(1500);return 3;}
 Sleep(4000); CreateWindowA("STATIC","Skyrim (fake)",WS_OVERLAPPEDWINDOW|WS_VISIBLE,50,50,640,400,0,0,i,0); MSG msg; SetTimer(0,1,6000,0); while(GetMessageA(&msg,0,0,0)>0){ if(msg.message==WM_TIMER) return 0; DispatchMessageA(&msg);} return 0; }
