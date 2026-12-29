/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  K95API: a function Windows 98 has and Windows 95 lacks, implemented for programs on Windows 95.
 *  tools/k95gen.py finds every K95API in apilibs/kexbases/k95/*.c and puts it into the Windows 95 API tables
 *  (k95_apilist.c), which kexbases adds only on Windows 95 - Windows 98/ME never see these functions.
 *  The symbol is _k95_<name>@<N>, so it never collides with the import library's _<name>@<N>.
 */
#ifndef __K95_H
#define __K95_H

#include <windows.h>
#include "kexcoresdk.h"

/* A function of Windows looked up from here must be Windows' own one. The normal GetProcAddress gives it only while
 * KERNEL32 finds kexbases.dll among the process's modules; in a process that has not loaded kexbases (Explorer) the
 * caller counts as the EXE, and GetProcAddress answers with KernelEx's replacement: ImageList_Read called itself
 * until the stack was full (Explorer's start after Office XP's setup). */
static inline PROC k95_real_proc(HMODULE h, LPCSTR name)
{
	return h ? kexGetProcAddress(h, name) : NULL;
}
#define GetProcAddress(h, name) k95_real_proc(h, name)

#define K95API(dll, ret, name, N, params) \
	extern "C" ret WINAPI k95_##name params __asm__("_k95_" #name "@" #N); \
	extern "C" ret WINAPI k95_##name params

/* the same for an export whose name another DLL's K95API already uses with other answers (tools/k95gen.py lists
 * export "name" of this DLL with function k95_<func>) */
#define K95APIX(dll, ret, name, func, N, params) \
	extern "C" ret WINAPI k95_##func params __asm__("_k95_" #func "@" #N); \
	extern "C" ret WINAPI k95_##func params

/* DLLVERSIONINFO (DllGetVersion of COMCTL32, SHLWAPI) */
typedef struct { DWORD cbSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformID; } k95_dllversion;

/* kexGetVersion() & 0x8000ffff == 0x80000004 is the run-time test used elsewhere; here GetVersion is enough */
static inline BOOL k95_is_win95(void)
{
	DWORD v = GetVersion();
	return LOBYTE(LOWORD(v)) == 4 && HIBYTE(LOWORD(v)) == 0;
}

/* a registry key name as Windows 98 takes it: one backslash at its end is ignored (k95_regname.c). name itself, or the
 * shortened copy in buf (as long as name) */
LPCSTR k95_regname(LPCSTR name, char* buf);
#define K95_REGNAME(name) k95_regname(name, (char*) ((name) ? alloca(lstrlenA(name) + 1) : NULL))
extern "C" LONG WINAPI k95_RegOpenKeyExA(HKEY, LPCSTR, DWORD, REGSAM, PHKEY) __asm__("_k95_RegOpenKeyExA@20");
extern "C" LONG WINAPI k95_RegOpenKeyA(HKEY, LPCSTR, PHKEY) __asm__("_k95_RegOpenKeyA@12");
extern "C" LONG WINAPI k95_RegCreateKeyExA(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD)
		__asm__("_k95_RegCreateKeyExA@36");
extern "C" LONG WINAPI k95_RegCreateKeyA(HKEY, LPCSTR, PHKEY) __asm__("_k95_RegCreateKeyA@12");
extern "C" LONG WINAPI k95_RegDeleteKeyA(HKEY, LPCSTR) __asm__("_k95_RegDeleteKeyA@8");

/* per-process state of the k95 functions: kexbases.dll is in the shared arena (all its sections are shared by
 * every process), so anything that belongs to one process lives here - KernelEx process storage, created on
 * first use. cs guards the whole block. */
#define K95_MAX_CRYPTREF 64
#define K95_MAX_RASWATCH 16
#define K95_MAX_WW 64
#define K95_MAX_STES 32
/* a MEM_WRITE_WATCH reservation (k95_kernel32.c): lk = pages locked by VKRNLEX.VXD (their Dirty bit is tracked),
 * wr = written since the last reset; both NULL when the VxD does not track (every committed page counts as
 * written) */
typedef struct { BYTE* base; DWORD size; DWORD* lk; DWORD* wr; } k95_wwreg;
typedef struct
{
	CRITICAL_SECTION cs;
	LANGID mui_lang;                                                          /* InitMUILanguage */
	struct { ULONG_PTR h; LONG n; } cryptref[K95_MAX_CRYPTREF];               /* CryptContextAddRef */
	struct { HANDLE conn, ev; DWORD flags; int count; BOOL present; } ras[K95_MAX_RASWATCH];
	HANDLE ras_thread;                                                        /* RasConnectionNotification */
	void* edf_proc;                                                           /* EnumDateFormatsExA */
	DWORD edf_cal;
	k95_wwreg ww[K95_MAX_WW];                                                 /* MEM_WRITE_WATCH regions */
	int ww_count;                                                             /* regions in ww */
	int ww_mode;                                                              /* 0 unknown, 1 VxD tracks, -1 not */
	HANDLE ww_vxd;                                                            /* VKRNLEX.VXD when ww_mode is 1 */
	DWORD thread_ref_tls;                                                     /* SHGet/SetThreadRef: TLS index + 1 */
	HANDLE block_thread;                                                      /* BlockInput: the hook thread */
	DWORD block_tid, block_caller, block_next;
	struct { DWORD tid; HHOOK get, call; HMENU menu; UINT id; } nbp[8];            /* MNS_NOTIFYBYPOS hooks */
	void* hashlog;                                                            /* CryptDuplicateHash records */
	void* keylog;                                                             /* CryptDuplicateKey records */
	struct { DWORD tid; HANDLE th; DWORD es; } stes[K95_MAX_STES];               /* SetThreadExecutionState */
	HANDLE stes_keeper;                                                       /* its idle-reset thread */
	DWORD* ecp_list;                                                          /* EnumSystemCodePagesA: the */
	int ecp_n;                                                                /* system's list being collected */
	DWORD* esl_list;                                                          /* EnumSystemLocalesA: the same */
	int esl_n;
	LONG icm_on_seen;                                                         /* SetICMMode(ICM_ON) called */
	DWORD gc_tls_hook, gc_tls_gen;                                           /* gradient captions: TLS index + 1 of */
	                                                                          /* the thread's hook and checked generation */
	BOOL gc_loaded;                                                           /* gradient captions: parameters read */
	LONG gc_prm[8];                                                           /* (k95_gradcap.c) */
	DWORD imp_tls;                                                            /* Advapi32/security.c: TLS index + 1 */
	int dt_mode;                                                              /* k95_drawtext.c: 0 unknown, 1 on, -1 off */
} k95_proc;

k95_proc* k95_get_proc(void);   /* NULL only when out of memory */
k95_proc* k95_peek_proc(void);  /* NULL when this process has none yet (never creates it) */
extern "C" void k95_ww_detach(void);   /* kexbases' DLL_PROCESS_DETACH: write-watch locks back (k95_kernel32.c) */
/* the W text to draw for an A string in a TrueType ANSI font, as 98 SE's code page 1252 gives it (k95_eurotext.c;
 * NULL: draw the A string); a result other than buf is HeapFree'd by the caller */
extern "C" LPWSTR k95_euro_text(HDC hdc, LPCSTR s, int n, LPWSTR buf, int bufn);
/* the other direction: the A bytes 98 SE draws for W text in a raster ANSI font (NULL: draw the W text) */
extern "C" LPSTR k95_euro_textA(HDC hdc, LPCWSTR s, int n, LPSTR buf, int bufn);
/* GetTextExtentPoint32A with that conversion (k95_eurotext.c) */
extern "C" BOOL k95_extent32A(HDC hdc, LPCSTR s, int n, LPSIZE size);
extern "C" BOOL k95_charwidthA(HDC hdc, UINT first, UINT last, LPINT buf);

/* WININIT.INI DIRNUL lines written by KernelEx programs (k95_dirnul.c): kexbases' process attach / detach */
extern "C" void k95_dirnul_attach(void);

/* gradient title bars for KernelEx programs (k95_gradcap.c): the calling thread's caption hook, and a change of
 * SPI_SETGRADIENTCAPTIONS or of colours 27/28 (repaints every caption) */
extern "C" void k95_gradcap_thread(void);
extern "C" void k95_gradcap_changed(void);
extern "C" void k95_dirnul_detach(void);

/* VirtualAlloc with MEM_WRITE_WATCH for Windows 95 (k95_kernel32.c); also used by VirtualAllocEx_new */
extern "C" LPVOID WINAPI k95_VirtualAlloc(LPVOID, SIZE_T, DWORD, DWORD) __asm__("_k95_VirtualAlloc@16");
extern "C" BOOL WINAPI k95_VirtualFree(LPVOID, SIZE_T, DWORD) __asm__("_k95_VirtualFree@12");

/* RegNotifyChangeKeyValue (k95_regnotify.c): this process wrote a value of key k (sub FALSE) or of a subkey below k
 * (sub TRUE); the LAST_SET watches on k it concerns are signalled */
extern "C" void k95_rn_written(HKEY k, BOOL sub);

/* RunOnce values with long names (k95_runonce.c): RegSetValueExA_fix wrote a value with a name of 32 or more
 * characters; it is recorded when it is in HKLM's or HKCU's RunOnce key */
extern "C" void k95_runonce_written(HKEY hKey, LPCSTR name, DWORD type, const BYTE* data, DWORD cb);

#endif
