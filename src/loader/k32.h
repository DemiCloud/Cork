/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Minimal KERNEL32 API surface for the loader's bound imports. */
#ifndef CORK_LOADER_K32_H
#define CORK_LOADER_K32_H

void *GetStdHandle(unsigned long n) __attribute__((stdcall));
int WriteFile(void *h, const void *buf, unsigned long n,
	      unsigned long *written, void *ovl) __attribute__((stdcall));
void ExitProcess(unsigned code) __attribute__((stdcall));
void SetLastError(unsigned long e) __attribute__((stdcall));

/* Set by ReadFile; timeGetTime then advances at least 1 ms. */
extern volatile unsigned k32_io_pending;

struct k32_entry {
	const char *name;
	void *fn;
};

/* Per-area tables, each ended by { 0, 0 }; one file per area. */
extern const struct k32_entry k32_misc_table[];
extern const struct k32_entry k32_mem_table[];
extern const struct k32_entry k32_str_table[];
extern const struct k32_entry k32_file_table[];
extern const struct k32_entry k32_mod_table[];
extern const struct k32_entry k32_time_table[];
extern const struct k32_entry k32_thread_table[], k32_ext_table[];
extern const struct k32_entry crtdll_table[], comdlg_table[], ddraw_table[], dsound_table[], dinput_table[];
/* Flush ReadFile's read-ahead (rewinds the DOS file pointer). */
void k32_rc_sync(void);

/* CloseHandle hook: nonzero if h is a file-mapping handle (k32_ext.c). */
int k32_map_close(void *h);
unsigned GetTickCount(void) __attribute__((stdcall));
void *k32_lookup_ord(const char *dll, unsigned ord);
/* USER32 built-ins (u32.c). */
extern const struct k32_entry u32_table[];
extern const struct k32_entry u32x_table[], gdix_table[], advx_table[], shlx_table[], comdlgx_table[];
extern const struct k32_entry comctl_table[], winspool_table[];
void *comctl_ordinal(unsigned ord);
long hook_call(int type, int code, unsigned wp, long lp);
extern const struct k32_entry gdi_table[], ver_table[], adv_table[], shl_table[], winmm_table[];
/* Queue a message / WM_QUIT for GetMessageA (u32.c). */
int u32_post(void *hwnd, unsigned msg, unsigned wp, long lp);
void u32_post_quit(void);
/* Let another thread run (explicit switch). */
void thr_yield(void);
/* Print where each live thread is parked (watchdog report). */
void thr_dump(void);

void *HeapAlloc(void *h, unsigned long flags, unsigned long n) __attribute__((stdcall));
int HeapFree(void *h, unsigned long flags, void *p) __attribute__((stdcall));
unsigned long GetFullPathNameA(const char *name, unsigned long n, char *buf,
			       char **filepart) __attribute__((stdcall));
void *CreateFileA(const char *name, unsigned long access, unsigned long share,
		  void *sa, unsigned long disp, unsigned long flags,
		  void *tmpl) __attribute__((stdcall));
int ReadFile(void *h, void *buf, unsigned long n, unsigned long *got,
	     void *ovl) __attribute__((stdcall));
int CloseHandle(void *h) __attribute__((stdcall));

/* CloseHandle hook: nonzero if h is a thread or mutex handle. */
int k32_close_sync(void *h);

/* Resolve a KERNEL32 import by (dll, name); NULL if unknown. */
void *k32_lookup(const char *dll, const char *name);

/* Nonzero if `dll` is implemented by the loader itself. */
int k32_is_builtin(const char *dll);

#endif

extern const struct k32_entry ole32_table[], dplayx_table[];
