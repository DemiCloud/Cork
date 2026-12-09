/* SPDX-License-Identifier: LGPL-2.1-or-later */
typedef unsigned long DWORD;
DWORD __stdcall GetTickCount(void) { static DWORD t; return t += 10; }
int __stdcall MaxOf(int a, int b) { return a > b ? a : b; }
int __stdcall DllMain(void*h,unsigned long r,void*p){return 1;}
