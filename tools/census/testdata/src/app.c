/* SPDX-License-Identifier: LGPL-2.1-or-later */
typedef unsigned long DWORD; typedef void* HANDLE;
__declspec(dllimport) HANDLE __stdcall CreateThread(void*,DWORD,DWORD(__stdcall*)(void*),void*,DWORD,DWORD*);
__declspec(dllimport) DWORD __stdcall GetTickCount(void);
int __stdcall MaxOf(int,int);
static DWORD __stdcall th(void*p){return 0;}
int __stdcall start(void){ CreateThread(0,0,th,0,0,0); return (int)GetTickCount() + MaxOf(1,2); }
