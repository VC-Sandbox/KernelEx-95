/*
 *  k98mon - monitor and display API, GetSystemMetrics 0..90, GetSysColor 0..30 and the wheel settings, as Windows
 *  98 SE answers them (GPL v2). Windows 95 has one display and no multi-monitor API; KernelEx 95 answers for
 *  programs (common/k95imp.c, apilibs/kexbases/k95/k95_user32.c). Run on 98 SE and on 95 + KernelEx with the same
 *  display driver, resolution and mouse, and diff the logs. Prints:
 *    GetSystemMetrics 0..90 and GetSysColor 0..30 (one line each);
 *    MonitorFromPoint/Rect/Window with each flag (inside, outside the screen, NULL window, bad window);
 *    GetMonitorInfoA with cbSize MONITORINFO, MONITORINFOEXA, 0 and a bad handle; EnumDisplayMonitors (NULL, a
 *    clip rectangle, one outside, a window DC);
 *    EnumDisplayDevicesA for adapters 0..2 and for the children of "\\.\DISPLAY1" 0..2 (all fields), bad cb;
 *    EnumDisplaySettingsExA / EnumDisplaySettingsA with ENUM_CURRENT_SETTINGS, ENUM_REGISTRY_SETTINGS, mode 0,
 *    EDS_RAWMODE, the names NULL, "\\.\DISPLAY1", "DISPLAY", "\\.\DISPLAY2";
 *    ChangeDisplaySettingsExA with CDS_TEST and the current mode: NULL / "\\.\DISPLAY1" / "\\.\DISPLAY2" names, a
 *    non-NULL hwnd (nothing is changed: CDS_TEST only tests);
 *    SPI_GETWHEELSCROLLLINES (NULL and a buffer), SPI_SETWHEELSCROLLLINES 5 then back without SPIF_UPDATEINIFILE,
 *    and the registered wheel messages.
 *  Every line: the call, the return value, the last error (set to 0xDEAD before each call) and the out fields.
 *    k98mon            (log k98mon.log in the current directory)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98mon.exe k98mon.c -luser32 -lgdi32
 */
#define WINVER 0x0500
#define _WIN32_WINNT 0x0500
#define _WIN32_WINDOWS 0x0410
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* g;
#define P(...) do { fprintf(g, __VA_ARGS__); fprintf(g, "\n"); fflush(g); } while (0)
#define E() SetLastError(0xDEAD)

static BOOL CALLBACK mon_cb(HMONITOR m, HDC dc, LPRECT rc, LPARAM tag)
{
	P("  enum %s: monitor %s dc %s rect %ld,%ld,%ld,%ld", (const char*) tag, m ? "set" : "NULL", dc ? "set" : "NULL",
			rc->left, rc->top, rc->right, rc->bottom);
	return TRUE;
}

static void mon_info(const char* what, HMONITOR m, DWORD cb)
{
	MONITORINFOEXA mi;
	BOOL r;
	memset(&mi, 0xcc, sizeof(mi));
	mi.cbSize = cb;
	E();
	r = GetMonitorInfoA(m, (LPMONITORINFO) &mi);
	if (r)
		P("GetMonitorInfoA(%s, cb %lu) = %d err %lu: mon %ld,%ld,%ld,%ld work %ld,%ld,%ld,%ld flags %lx dev '%.32s'",
				what, cb, r, GetLastError(), mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right,
				mi.rcMonitor.bottom, mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom, mi.dwFlags,
				cb == sizeof(MONITORINFOEXA) ? mi.szDevice : "-");
	else
		P("GetMonitorInfoA(%s, cb %lu) = %d err %lu", what, cb, r, GetLastError());
}

static void dev(const char* name, DWORD i, DWORD cb)
{
	DISPLAY_DEVICEA dd;
	BOOL r;
	memset(&dd, 0, sizeof(dd));
	dd.cb = cb;
	E();
	r = EnumDisplayDevicesA(name, i, &dd, 0);
	P("EnumDisplayDevicesA(%s, %lu, cb %lu) = %d err %lu", name ? name : "NULL", i, cb, r, GetLastError());
	if (r)
		P("  name '%s' string '%s' flags %08lx id '%s' key '%s'", dd.DeviceName, dd.DeviceString, dd.StateFlags,
				dd.DeviceID, dd.DeviceKey);
}

static void mode(const char* name, DWORD i, DWORD fl, BOOL ex)
{
	DEVMODEA dm;
	BOOL r;
	memset(&dm, 0, sizeof(dm));
	dm.dmSize = sizeof(dm);
	E();
	r = ex ? EnumDisplaySettingsExA(name, i, &dm, fl) : EnumDisplaySettingsA(name, i, &dm);
	P("EnumDisplaySettings%s(%s, %ld, %lx) = %d err %lu: fields %08lx %lux%lux%lu %luHz flags %lx", ex ? "ExA" : "A",
			name ? name : "NULL", (long) i, fl, r, GetLastError(), dm.dmFields, dm.dmPelsWidth, dm.dmPelsHeight,
			dm.dmBitsPerPel, dm.dmDisplayFrequency, dm.dmDisplayFlags);
	if (r && (dm.dmFields & DM_LOGPIXELS))
		P("  dmLogPixels %u", dm.dmLogPixels);
}

static void change(const char* name, HWND hwnd)
{
	DEVMODEA dm;
	LONG r;
	memset(&dm, 0, sizeof(dm));
	dm.dmSize = sizeof(dm);
	dm.dmPelsWidth = GetSystemMetrics(SM_CXSCREEN);
	dm.dmPelsHeight = GetSystemMetrics(SM_CYSCREEN);
	dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
	E();
	r = ChangeDisplaySettingsExA(name, &dm, hwnd, CDS_TEST, NULL);
	P("ChangeDisplaySettingsExA(%s, current size, hwnd %s, CDS_TEST) = %ld err %lu", name ? name : "NULL",
			hwnd ? "set" : "NULL", r, GetLastError());
}

int main(void)
{
	int i;
	POINT pt;
	RECT rc;
	UINT v, old;
	BOOL r;
	HWND w;
	HDC dc;
	HMONITOR m;
	const char* names[] = { NULL, "\\\\.\\DISPLAY1", "DISPLAY", "\\\\.\\DISPLAY2" };
	g = fopen("k98mon.log", "w");
	if (!g)
		return 1;
	P("version %08lx", GetVersion());
	for (i = 0 ; i <= 90 ; i++)
	{
		E();
		v = GetSystemMetrics(i);
		P("GetSystemMetrics(%d) = %d err %lu", i, (int) v, GetLastError());
	}
	for (i = 0 ; i <= 30 ; i++)
		P("GetSysColor(%d) = %06lx brush %s", i, GetSysColor(i), GetSysColorBrush(i) ? "set" : "NULL");

	pt.x = 10; pt.y = 10;
	for (i = 0 ; i < 3 ; i++)
	{
		pt.x = 10; pt.y = 10;
		E(); m = MonitorFromPoint(pt, i);
		P("MonitorFromPoint(10,10, %d) = %s err %lu", i, m ? "monitor" : "NULL", GetLastError());
		pt.x = -500; pt.y = 20000;
		E(); m = MonitorFromPoint(pt, i);
		P("MonitorFromPoint(-500,20000, %d) = %s err %lu", i, m ? "monitor" : "NULL", GetLastError());
		SetRect(&rc, -100, -100, -10, -10);
		E(); m = MonitorFromRect(&rc, i);
		P("MonitorFromRect(outside, %d) = %s err %lu", i, m ? "monitor" : "NULL", GetLastError());
		SetRect(&rc, -100, -100, 10, 10);
		E(); m = MonitorFromRect(&rc, i);
		P("MonitorFromRect(overlapping, %d) = %s err %lu", i, m ? "monitor" : "NULL", GetLastError());
		E(); m = MonitorFromWindow(NULL, i);
		P("MonitorFromWindow(NULL, %d) = %s err %lu", i, m ? "monitor" : "NULL", GetLastError());
		E(); m = MonitorFromWindow((HWND) 0x1234, i);
		P("MonitorFromWindow(bad, %d) = %s err %lu", i, m ? "monitor" : "NULL", GetLastError());
		E(); m = MonitorFromWindow(GetDesktopWindow(), i);
		P("MonitorFromWindow(desktop, %d) = %s err %lu", i, m ? "monitor" : "NULL", GetLastError());
	}
	pt.x = 1; pt.y = 1;
	m = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
	mon_info("primary", m, sizeof(MONITORINFO));
	mon_info("primary", m, sizeof(MONITORINFOEXA));
	mon_info("primary", m, 0);
	mon_info("primary", m, sizeof(MONITORINFO) + 1);
	mon_info("NULL", NULL, sizeof(MONITORINFO));
	mon_info("bad", (HMONITOR) 0x4321, sizeof(MONITORINFO));
	E(); r = EnumDisplayMonitors(NULL, NULL, mon_cb, (LPARAM) "all");
	P("EnumDisplayMonitors(all) = %d err %lu", r, GetLastError());
	SetRect(&rc, 5, 6, 50, 60);
	E(); r = EnumDisplayMonitors(NULL, &rc, mon_cb, (LPARAM) "clip");
	P("EnumDisplayMonitors(clip) = %d err %lu", r, GetLastError());
	SetRect(&rc, -50, -60, -5, -6);
	E(); r = EnumDisplayMonitors(NULL, &rc, mon_cb, (LPARAM) "outside");
	P("EnumDisplayMonitors(outside) = %d err %lu", r, GetLastError());
	E(); r = EnumDisplayMonitors(NULL, NULL, NULL, 0);
	P("EnumDisplayMonitors(no callback) = %d err %lu", r, GetLastError());
	w = CreateWindowExA(0, "STATIC", "k98mon", WS_POPUP | WS_VISIBLE, 100, 100, 200, 100, NULL, NULL, NULL, NULL);
	dc = GetDC(w);
	E(); r = EnumDisplayMonitors(dc, NULL, mon_cb, (LPARAM) "window dc");
	P("EnumDisplayMonitors(window dc) = %d err %lu", r, GetLastError());
	ReleaseDC(w, dc);
	E(); m = MonitorFromWindow(w, MONITOR_DEFAULTTONULL);
	P("MonitorFromWindow(visible window, NULL) = %s err %lu", m ? "monitor" : "NULL", GetLastError());

	for (i = 0 ; i < 3 ; i++)
		dev(NULL, i, sizeof(DISPLAY_DEVICEA));
	dev(NULL, 0, sizeof(DISPLAY_DEVICEA) - 4);
	dev(NULL, 0, sizeof(DISPLAY_DEVICEA) + 4);
	for (i = 0 ; i < 3 ; i++)
		dev("\\\\.\\DISPLAY1", i, sizeof(DISPLAY_DEVICEA));
	dev("DISPLAY", 0, sizeof(DISPLAY_DEVICEA));
	/* the monitor of the adapter by the name EnumDisplayDevicesA gave it (98 SE: "\\.\Display1"): is the
	 * monitor's name built from the name passed in? */
	dev("\\\\.\\Display1", 0, sizeof(DISPLAY_DEVICEA));

	for (i = 0 ; i < 4 ; i++)
	{
		mode(names[i], ENUM_CURRENT_SETTINGS, 0, TRUE);
		mode(names[i], ENUM_REGISTRY_SETTINGS, 0, TRUE);
		mode(names[i], 0, 0, TRUE);
		mode(names[i], 0, EDS_RAWMODE, TRUE);
	}
	mode(NULL, ENUM_CURRENT_SETTINGS, 0, FALSE);
	mode(NULL, ENUM_REGISTRY_SETTINGS, 0, FALSE);
	mode(NULL, 0, 0, FALSE);
	mode("\\\\.\\DISPLAY1", 0, 0, FALSE);
	for (i = 0 ; i < 4 ; i++)
		change(names[i], NULL);
	change(NULL, w);
	DestroyWindow(w);

	/* wheel */
	E(); r = SystemParametersInfoA(SPI_GETWHEELSCROLLLINES, 0, NULL, 0);
	P("SPI_GETWHEELSCROLLLINES(NULL) = %d err %lu", r, GetLastError());
	old = 0xdead;
	E(); r = SystemParametersInfoA(SPI_GETWHEELSCROLLLINES, 0, &old, 0);
	P("SPI_GETWHEELSCROLLLINES = %d err %lu value %u", r, GetLastError(), old);
	E(); r = SystemParametersInfoA(SPI_SETWHEELSCROLLLINES, 5, NULL, 0);
	P("SPI_SETWHEELSCROLLLINES(5) = %d err %lu", r, GetLastError());
	v = 0xdead;
	E(); r = SystemParametersInfoA(SPI_GETWHEELSCROLLLINES, 0, &v, 0);
	P("SPI_GETWHEELSCROLLLINES = %d err %lu value %u", r, GetLastError(), v);
	E(); r = SystemParametersInfoA(SPI_SETWHEELSCROLLLINES, old == 0xdead ? 3 : old, NULL, 0);
	P("SPI_SETWHEELSCROLLLINES(back) = %d err %lu", r, GetLastError());
	{
		UINT wv = 0xdead;
		E(); r = SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &wv, 0);
		P("SPI_GETWHEELSCROLLLINES (W) = %d err %lu value %u", r, GetLastError(), wv);
	}
	E(); v = GetSystemMetrics(SM_MOUSEWHEELPRESENT);
	P("SM_MOUSEWHEELPRESENT = %u err %lu", v, GetLastError());
	P("MSWHEEL window %s", FindWindowA("MouseZ", "Magellan MSWHEEL") ? "present" : "absent");
	fclose(g);
	return 0;
}
