/*
 *  msgwtest.c: build-machine check of the message-only window emulation of Windows 95 (the "message-only windows"
 *  part of apilibs/kexbases/k95/k95_user32.c, with User32/SetParent_fix.c, User32/GetAncestor.c and the
 *  GetWindowLong/SetWindowLong part of User32/thuni_layer.c as kexbases has them on 95), run under Wine:
 *  verify/k98msgw.c is compiled against the emulation. Wine knows HWND_MESSAGE itself; the emulation never passes it
 *  on, so the log shows the emulation's answers (Wine's metrics: the minimum tracking size is 123x34 there, 112x27 on
 *  98 at 640x480).
 *    sed -n '/[*] message-only windows [*]/,$p' apilibs/kexbases/k95/k95_user32.c > DIR/msgw_slice.inc
 *    i686-w64-mingw32-g++ -static -O1 -fpermissive -w -mwindows -IDIR -o DIR/msgwtest.exe tools/msgwtest.c
 *    (in DIR) xvfb-run -a wine msgwtest.exe; compare k98msgw.log with 98 SE's
 */
#include <windows.h>
#include <string.h>

#define __K95_H
#define K95API(dll, ret, name, N, params) extern "C" ret WINAPI k95_##name params
static inline BOOL k95_is_win95(void) { return TRUE; }
#include "msgw_slice.inc"

/* thuni_layer.c: GetWindowLongA/SetWindowLongA on 95 */
extern "C" LONG WINAPI t_GetWindowLongA(HWND h, int i)
{
	LONG r = GetWindowLongA(h, i);
	if (i == GWL_STYLE || i == GWL_EXSTYLE)
		r = k95_msgwnd_get(h, i, r);
	return r;
}

extern "C" LONG WINAPI t_SetWindowLongA(HWND h, int i, LONG v)
{
	DWORD k = 0;
	LONG r;
	if (i == GWL_STYLE || i == GWL_EXSTYLE)
		k = k95_msgwnd_set(h, i, &v);
	r = SetWindowLongA(h, i, v);
	if (k)
		r = k95_msgwnd_shown(i, r, k);
	return r;
}

/* SetParent_fix.c on 95 (without 4.5.2's checks of system windows and loops) */
extern "C" HWND WINAPI t_SetParent(HWND c, HWND p)
{
	DWORD kind;
	HWND r;
	if (p == (HWND) -3)
		return k95_msgwnd_to_root(c);
	if ((kind = k95_msgwnd_leaving(c)) != 0) {
		r = SetParent(c, p);
		if (r)
			k95_msgwnd_left(c, kind);
		return r;
	}
	return SetParent(c, p);
}

/* GetAncestor.c on 95 */
extern "C" HWND WINAPI t_GetAncestor(HWND h, UINT f)
{
	if (f == GA_ROOT && GetParent(h) == NULL)
		return h;
	if ((f == GA_ROOT || f == GA_ROOTOWNER) && k95_is_message_root(GetParent(h)))
		return h;
	return GetAncestor(h, f);
}

static FARPROC t_GetProcAddress(HMODULE m, LPCSTR n)
{
	if (!strcmp(n, "GetAncestor"))
		return (FARPROC) t_GetAncestor;
	return GetProcAddress(m, n);
}

/* ---- the probe against the emulation (its log is k98msgw.log beside this EXE) */
#define GetProcAddress t_GetProcAddress
#define GetWindowLongA t_GetWindowLongA
#define SetWindowLongA t_SetWindowLongA
#define SetParent t_SetParent
#define CreateWindowExA k95_CreateWindowExA
#define GetParent k95_GetParent
#define FindWindowExA k95_FindWindowExA
#define FindWindowA k95_FindWindowA
#define EnumWindows k95_EnumWindows
#define EnumThreadWindows k95_EnumThreadWindows
#define EnumChildWindows k95_EnumChildWindows
#include "../verify/k98msgw.c"
