/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  The system cursors Windows 98's USER32 has and Windows 95's lacks: the hand (IDC_HAND, 32649) and the eleven for
 *  scrolling with the wheel button (32652-32662). verify/k98sysr.c lists the others: the same on both. Programs written
 *  for 98 use the hand without a check; Outlook 2003 could not open any item without it.
 *
 *  Own drawings (tools/mkcursors.py) with Windows 98's hot spots, in KernelEx's resources: USER32 then treats them like its
 *  own, with the same handle at every call; DestroyCursor refuses them as it refuses the system's.
 */
#include "k95.h"

static BOOL k95_new_cursor(LPCSTR name)
{
	DWORD id = (DWORD) name;
	return id == 32649 || (id >= 32652 && id <= 32662);
}

static HCURSOR k95_cursors[12];		/* last handle of each, of any process: only a hint for DestroyCursor */

static HCURSOR k95_load_cursor(LPCSTR name)
{
	MEMORY_BASIC_INFORMATION mi;
	DWORD id = (DWORD) name;
	HCURSOR h;
	if (!VirtualQuery((void*) k95_new_cursor, &mi, sizeof(mi)))
		return NULL;
	h = LoadCursorA((HINSTANCE) mi.AllocationBase, name);
	if (h)
		k95_cursors[id == 32649 ? 11 : id - 32652] = h;
	return h;
}

K95API("USER32", HCURSOR, LoadCursorA, 8, (HINSTANCE hInstance, LPCSTR lpCursorName))
{
	DWORD e = GetLastError();
	HCURSOR h = LoadCursorA(hInstance, lpCursorName);
	if (!h && !hInstance && k95_new_cursor(lpCursorName) && (h = k95_load_cursor(lpCursorName)) != NULL)
		SetLastError(e);
	return h;
}

/* Windows 98 gives its system cursors to LoadImage only with LR_SHARED */
K95API("USER32", HANDLE, LoadImageA, 24, (HINSTANCE hInst, LPCSTR name, UINT type, int cx, int cy, UINT fuLoad))
{
	DWORD e = GetLastError();
	HANDLE h = LoadImageA(hInst, name, type, cx, cy, fuLoad);
	if (!h && !hInst && type == IMAGE_CURSOR && (fuLoad & LR_SHARED) && !(fuLoad & LR_LOADFROMFILE)
			&& k95_new_cursor(name) && (h = k95_load_cursor(name)) != NULL)
		SetLastError(e);
	return h;
}

K95API("USER32", BOOL, DestroyCursor, 4, (HCURSOR hCursor))
{
	int i;
	for (i = 0; hCursor && i < 12; i++)
		if (k95_cursors[i] == hCursor && k95_load_cursor((LPCSTR) (i == 11 ? 32649 : 32652 + i)) == hCursor)
			return FALSE;
	return DestroyCursor(hCursor);
}
