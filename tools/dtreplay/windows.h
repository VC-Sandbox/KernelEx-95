/*
 *  KernelEx - Windows 95 port (GPL v2)
 *  The few Win32 types, constants and functions k95_dtengine.h uses, for a native (host) build of tools/dtreplay.c.
 *  The functions are implemented by dtreplay.c with a width table instead of a real DC.
 */
#ifndef SHIM_WINDOWS_H
#define SHIM_WINDOWS_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef int BOOL; typedef unsigned int UINT; typedef int INT; typedef int32_t LONG; typedef uint32_t DWORD;
typedef unsigned char BYTE; typedef uint16_t WCHAR; typedef uint16_t WORD; typedef char* LPSTR; typedef const char* LPCSTR;
typedef WCHAR* LPWSTR; typedef const WCHAR* LPCWSTR; typedef void* HANDLE; typedef intptr_t HGDIOBJ;
typedef HGDIOBJ HDC, HPEN, HFONT; typedef uint32_t COLORREF;
#define WINAPI
#define CONST const
#define TRUE 1
#define FALSE 0
typedef struct { LONG cx, cy; } SIZE, *LPSIZE;
typedef struct { LONG left, top, right, bottom; } RECT, *LPRECT;
typedef struct { LONG x, y; } POINT;
typedef struct { UINT cbSize; int iTabLength, iLeftMargin, iRightMargin; UINT uiLengthDrawn; } DRAWTEXTPARAMS, *LPDRAWTEXTPARAMS;
typedef struct { LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth, tmMaxCharWidth; } TEXTMETRICA;
#define DT_TOP 0
#define DT_LEFT 0
#define DT_CENTER 1
#define DT_RIGHT 2
#define DT_VCENTER 4
#define DT_BOTTOM 8
#define DT_WORDBREAK 0x10
#define DT_SINGLELINE 0x20
#define DT_EXPANDTABS 0x40
#define DT_TABSTOP 0x80
#define DT_NOCLIP 0x100
#define DT_EXTERNALLEADING 0x200
#define DT_CALCRECT 0x400
#define DT_NOPREFIX 0x800
#define DT_INTERNAL 0x1000
#define DT_EDITCONTROL 0x2000
#define DT_PATH_ELLIPSIS 0x4000
#define DT_END_ELLIPSIS 0x8000
#define DT_MODIFYSTRING 0x10000
#define DT_RTLREADING 0x20000
#define DT_WORD_ELLIPSIS 0x40000
#define DT_NOFULLWIDTHCHARBREAK 0x80000
#define ETO_CLIPPED 4
#define ETO_OPAQUE 2
#define ETO_RTLREADING 0x80
#define GM_COMPATIBLE 1
#define PS_SOLID 0
#define SYSTEM_FONT 13
#define OBJ_FONT 6
#define OPAQUE 2
#define ERROR_NOT_ENOUGH_MEMORY 8
#define MAKELONG(a, b) ((LONG) (((WORD) (a)) | ((DWORD) ((WORD) (b))) << 16))
#define LOWORD(l) ((WORD) (l))
#define HIWORD(l) ((WORD) ((DWORD) (l) >> 16))
BOOL GetTextMetricsA(HDC, TEXTMETRICA*);
int GetGraphicsMode(HDC);
BOOL GetWindowExtEx(HDC, SIZE*);
BOOL GetViewportExtEx(HDC, SIZE*);
HPEN CreatePen(int, int, COLORREF);
HGDIOBJ SelectObject(HDC, HGDIOBJ);
BOOL DeleteObject(HGDIOBJ);
BOOL MoveToEx(HDC, int, int, POINT*);
BOOL LineTo(HDC, int, int);
COLORREF GetTextColor(HDC);
HGDIOBJ GetStockObject(int);
HGDIOBJ GetCurrentObject(HDC, UINT);
LONG GetDialogBaseUnits(void);
int GetBkMode(HDC);
BOOL GetTextExtentPoint32W(HDC, LPCWSTR, int, LPSIZE);
static inline HANDLE GetProcessHeap(void) { return 0; }
static inline void* HeapAlloc(HANDLE h, DWORD f, size_t n) { (void) h; (void) f; return malloc(n); }
static inline BOOL HeapFree(HANDLE h, DWORD f, void* p) { (void) h; (void) f; free(p); return 1; }
static inline BOOL IsDBCSLeadByte(BYTE b) { (void) b; return 0; }
static inline int lstrlenA(const char* s) { return (int) strlen(s); }
static inline int lstrlenW(const WCHAR* s) { int n = 0; while (s[n]) n++; return n; }
static inline void SetLastError(DWORD e) { (void) e; }
#endif
