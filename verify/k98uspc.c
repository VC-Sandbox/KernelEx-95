/*
 *  k98uspc - how Windows 98 SE's Uniscribe classifies every UTF-16 code unit (GPL v2): for each of 0..FFFF one
 *  binary record of 32 bytes in the output file:
 *    0  ScriptItemize("c"): HRESULT low byte, item count, SCRIPT_ANALYSIS (4 bytes)
 *    6  the same in a right-to-left paragraph (uBidiLevel 1): hr, count, analysis of item 0, analysis of item 1
 *    16 ScriptItemize("AcA"): count (0xff on failure), then the first character and analysis of up to 2 more items
 *    26 ScriptIsComplex("c", SIC_COMPLEX) low byte, with SIC_ASCIIDIGIT|SIC_NEUTRAL
 *    28 ScriptBreak of "AcA" (the item analysis of 'A'): the 3 SCRIPT_LOGATTR bytes
 *    31 0x5a
 *    k98uspc [dll] [out]      (default USP10.DLL and k98uspc.bin beside the EXE)
 *  Build: i686-w64-mingw32-gcc -O1 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98uspc.exe k98uspc.c
 */
#include <windows.h>
#include <usp10.h>
#include <stdio.h>
#include <string.h>

static __typeof__(&ScriptItemize) pItemize;
static __typeof__(&ScriptIsComplex) pIsComplex;
static __typeof__(&ScriptBreak) pBreak;

int main(int argc, char** argv)
{
	char out[MAX_PATH], *s;
	FILE* f;
	HMODULE usp;
	unsigned c;
	GetModuleFileNameA(0, out, MAX_PATH);
	s = strrchr(out, '\\'); strcpy(s + 1, "k98uspc.bin");
	usp = LoadLibraryA(argc > 1 ? argv[1] : "USP10.DLL");
	if (!usp) return 2;
	pItemize = (void*) GetProcAddress(usp, "ScriptItemize");
	pIsComplex = (void*) GetProcAddress(usp, "ScriptIsComplex");
	pBreak = (void*) GetProcAddress(usp, "ScriptBreak");
	f = fopen(argc > 2 ? argv[2] : out, "wb");
	if (!f || !pItemize || !pIsComplex || !pBreak) return 1;
	for (c = 0; c < 0x10000; c++)
	{
		BYTE r[32];
		WCHAR t[4];
		SCRIPT_ITEM it[10];
		SCRIPT_CONTROL sc;
		SCRIPT_STATE ss;
		SCRIPT_LOGATTR la[3];
		int n = 0, i;
		HRESULT hr;
		memset(r, 0, sizeof r);
		t[0] = (WCHAR) c;
		memset(it, 0, sizeof it);
		hr = pItemize(t, 1, 10, NULL, NULL, it, &n);
		r[0] = (BYTE) hr; r[1] = (BYTE) n; memcpy(r + 2, &it[0].a, 4);
		memset(&sc, 0, sizeof sc); memset(&ss, 0, sizeof ss); ss.uBidiLevel = 1;
		memset(it, 0, sizeof it); n = 0;
		hr = pItemize(t, 1, 10, &sc, &ss, it, &n);
		r[6] = (BYTE) hr; r[7] = (BYTE) n; memcpy(r + 8, &it[0].a, 4); memcpy(r + 12, &it[1].a, 4);
		t[0] = 'A'; t[1] = (WCHAR) c; t[2] = 'A';
		memset(it, 0, sizeof it); n = 0;
		hr = pItemize(t, 3, 10, NULL, NULL, it, &n);
		r[16] = hr ? 0xff : (BYTE) n;
		for (i = 1; i < 3 && i < n; i++) { r[17 + (i - 1) * 4] = (BYTE) it[i].iCharPos; memcpy(r + 18 + (i - 1) * 4, &it[i].a, 2); }
		t[0] = (WCHAR) c;
		r[26] = (BYTE) pIsComplex(t, 1, SIC_COMPLEX);
		r[27] = (BYTE) pIsComplex(t, 1, SIC_COMPLEX | SIC_ASCIIDIGIT | SIC_NEUTRAL);
		t[0] = 'A'; t[1] = (WCHAR) c; t[2] = 'A';
		memset(it, 0, sizeof it); n = 0;
		pItemize(t, 1, 10, NULL, NULL, it, &n);
		memset(la, 0xee, sizeof la);
		pBreak(t, 3, &it[0].a, la);
		memcpy(r + 28, la, 3);
		r[31] = 0x5a;
		fwrite(r, 1, 32, f);
	}
	fclose(f);
	return 0;
}
