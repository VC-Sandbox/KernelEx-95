/*
 *  k98sysr - the cursors, icons and bitmaps USER32 itself has (GPL v2): which numbers load without a module, their size
 *  and hot spot, whether a second call gives the same handle, and the error for numbers that do not exist.
 *  Windows 98 SE has the hand cursor (IDC_HAND, 32649); Windows 95 does not (k95_syscur.c).
 *
 *    k98sysr            (log k98sysr.log beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98sysr.exe k98sysr.c -lgdi32 -luser32
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE* f;

static void info(const char* what, int id, HANDLE h, HANDLE again)
{
	ICONINFO i;
	BITMAP m, c;
	memset(&m, 0, sizeof(m)); memset(&c, 0, sizeof(c));
	if (!GetIconInfo((HICON) h, &i))
	{
		fprintf(f, "%s %d: loads, GetIconInfo fails %lu, same %d\n", what, id, GetLastError(), h == again);
		return;
	}
	GetObjectA(i.hbmMask, sizeof(m), &m);
	if (i.hbmColor) GetObjectA(i.hbmColor, sizeof(c), &c);
	fprintf(f, "%s %d: icon %d hot %lu,%lu mask %ldx%ld color %d same %d\n", what, id, i.fIcon, i.xHotspot, i.yHotspot,
		m.bmWidth, m.bmHeight, i.hbmColor != NULL, h == again);
	DeleteObject(i.hbmMask);
	if (i.hbmColor) DeleteObject(i.hbmColor);
}

int main(void)
{
	static const int cur[][2] = {{1, 130}, {32500, 32670}}, bmp[][2] = {{32730, 32768}};
	char path[MAX_PATH], *p;
	int r, id;
	HANDLE h;
	GetModuleFileNameA(NULL, path, sizeof(path));
	p = strrchr(path, '\\'); strcpy(p ? p + 1 : path, "k98sysr.log");
	if (!(f = fopen(path, "w"))) return 1;
	for (r = 0; r < 2; r++)
		for (id = cur[r][0]; id <= cur[r][1]; id++)
		{
			SetLastError(0xdead);
			h = LoadCursorA(NULL, MAKEINTRESOURCEA(id));
			if (h) info("cursor", id, h, LoadCursorA(NULL, MAKEINTRESOURCEA(id)));
			else if (id == 32600 || id == 5) fprintf(f, "cursor %d: none, error %lu\n", id, GetLastError());
			h = LoadIconA(NULL, MAKEINTRESOURCEA(id));
			if (h) info("icon", id, h, LoadIconA(NULL, MAKEINTRESOURCEA(id)));
		}
	for (id = bmp[0][0]; id <= bmp[0][1]; id++)
		if ((h = LoadBitmapA(NULL, MAKEINTRESOURCEA(id))) != NULL)
		{
			BITMAP b;
			GetObjectA(h, sizeof(b), &b);
			fprintf(f, "bitmap %d: %ldx%ld\n", id, b.bmWidth, b.bmHeight);
			DeleteObject(h);
		}
	h = LoadImageA(NULL, MAKEINTRESOURCEA(32649), IMAGE_CURSOR, 0, 0, LR_SHARED | LR_DEFAULTSIZE);
	fprintf(f, "LoadImage hand shared: %s, same as LoadCursor %d\n", h ? "loads" : "none", h == LoadCursorA(NULL, MAKEINTRESOURCEA(32649)));
	h = LoadImageA(NULL, MAKEINTRESOURCEA(32649), IMAGE_CURSOR, 0, 0, 0);
	fprintf(f, "LoadImage hand, no flags: %s, same as LoadCursor %d\n", h ? "loads" : "none", h == LoadCursorA(NULL, MAKEINTRESOURCEA(32649)));
	/* 98 without KernelEx has no W functions: 0 */
	fprintf(f, "LoadCursorW hand: same as A %d\n", LoadCursorW(NULL, MAKEINTRESOURCEW(32649)) == LoadCursorA(NULL, MAKEINTRESOURCEA(32649)));
	h = LoadCursorA(NULL, MAKEINTRESOURCEA(32649));
	if (h)
	{
		HCURSOR o = SetCursor((HCURSOR) h);
		HCURSOR n = SetCursor(o);
		int d = DestroyCursor((HCURSOR) h);
		HCURSOR c = CopyCursor((HCURSOR) h);
		fprintf(f, "hand: SetCursor gives it back %d, DestroyCursor %d, afterwards loads the same %d, CopyCursor %d\n", n == h, d,
			LoadCursorA(NULL, MAKEINTRESOURCEA(32649)) == h, c != NULL);
	}
	fclose(f);
	return 0;
}
