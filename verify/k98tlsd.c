/*
 *  k98tlsd - test DLL for k98tls (GPL v2): a static-TLS directory (16-byte template "TLSDATA1" + 8 data bytes,
 *  8 bytes zero fill) with one TLS callback, as MSVC's __declspec(thread) produces. Records every callback and
 *  DllMain call (reason, thread, the slot value fs:[2Ch][index] seen at that moment).
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -shared -nostdlib -Wl,-e,_DllEntry@12
 *         -Wl,--subsystem,windows:4.0 -o K98TLSD.DLL k98tlsd.c -lkernel32
 */
#include <windows.h>

DWORD _tls_index = 0xdeadbeef;
char _tls_start[16] __attribute__((section(".tls"))) = "TLSDATA1abcdefg";
char _tls_end __attribute__((section(".tls$ZZZ"))) = 0;

typedef struct { char who; DWORD reason, tid, idx; void* slot; DWORD first; } ev_t;
static ev_t ev[64];
static volatile LONG nev;

static void* slot_now(void)
{
	void** arr;
	if (_tls_index >= 0x1000) return (void*) -1;
	__asm__ __volatile__("movl %%fs:0x2c, %0" : "=r" (arr));
	if (!arr) return (void*) -2;
	return arr[_tls_index];
}

static void rec(char who, DWORD reason)
{
	LONG n = InterlockedIncrement((LONG*) &nev) - 1;
	if (n < 64) {
		void* s = slot_now();
		ev[n].who = who; ev[n].reason = reason; ev[n].tid = GetCurrentThreadId(); ev[n].idx = _tls_index;
		ev[n].slot = s;
		ev[n].first = (s && !IsBadReadPtr(s, 4)) ? *(DWORD*) s : 0;
	}
}

static void NTAPI tls_cb(PVOID h, DWORD reason, PVOID p) { rec('C', reason); }
PIMAGE_TLS_CALLBACK tls_cbs[2] = { tls_cb, 0 };
const IMAGE_TLS_DIRECTORY32 _tls_used = { (DWORD) _tls_start, (DWORD) &_tls_end, (DWORD) &_tls_index,
	(DWORD) tls_cbs, 8, 0 };

__declspec(dllexport) DWORD tls_index(void) { return _tls_index; }
__declspec(dllexport) void* tls_slot(void) { return slot_now(); }
__declspec(dllexport) int tls_events(ev_t** p) { *p = ev; return nev; }
__declspec(dllexport) DWORD tls_template(void) { return (DWORD) _tls_start; }

BOOL WINAPI DllEntry(HINSTANCE h, DWORD r, LPVOID p) { rec('M', r); return TRUE; }
