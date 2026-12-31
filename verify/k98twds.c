/*
 *  k98twds - a TWAIN 1.x test data source for k98twn (GPL v2). k98twn copies it into WINDOWS\TWAIN_32\K98TEST\ as
 *  K98TEST.DS, where a TWAIN source manager (TWAIN_32.DLL) finds it. It scans nothing: it answers its identity,
 *  opens and closes, gives a fixed answer to every other triplet and logs each call (the triplet, whether the
 *  source manager gave the application's identity with an Id, the Id of its own identity) to K98TWDS.LOG beside
 *  itself, which k98twn copies into its own log.
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -shared -Wl,--kill-at -Wl,--subsystem,windows:4.0
 *         -o K98TEST.DS k98twds.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#pragma pack(push, 2)
typedef struct { WORD MajorNum, MinorNum, Language, Country; char Info[34]; } TW_VERSION;
typedef struct { DWORD Id; TW_VERSION Version; WORD ProtocolMajor, ProtocolMinor; DWORD SupportedGroups;
	char Manufacturer[34], ProductFamily[34], ProductName[34]; } TW_IDENTITY;
typedef struct { WORD ConditionCode, Reserved; } TW_STATUS;
#pragma pack(pop)

static HINSTANCE self;
static DWORD own_id;
static int opened;

static void note(const char* fmt, DWORD a, DWORD b, DWORD c, DWORD d)
{
	char path[MAX_PATH], *s;
	FILE* f;
	GetModuleFileNameA(self, path, MAX_PATH);
	s = strrchr(path, '\\');
	strcpy(s ? s + 1 : path, "K98TWDS.LOG");
	f = fopen(path, "a");
	if (!f)
		return;
	fprintf(f, fmt, a, b, c, d);
	fclose(f);
}

__declspec(dllexport) WORD WINAPI DS_Entry(TW_IDENTITY* origin, DWORD dg, WORD dat, WORD msg, void* data)
{
	note("  DS_Entry(DG %lx, DAT %lx, MSG %lx) origin %s\n", dg, dat, msg,
		(DWORD) (!origin ? "NULL" : origin->Id ? "with Id" : "Id 0"));
	if (dg == 1 && dat == 3)   /* DG_CONTROL / DAT_IDENTITY */
	{
		TW_IDENTITY* id = (TW_IDENTITY*) data;
		switch (msg)
		{
		case 1:   /* MSG_GET */
			if (id)
			{
				DWORD keep = id->Id;
				memset(id, 0, sizeof(*id));
				id->Id = keep;
				id->Version.MajorNum = 1;
				id->Version.MinorNum = 2;
				id->Version.Language = 2;   /* TWLG_ENGLISH */
				id->Version.Country = 1;    /* TWCY_USA */
				strcpy(id->Version.Info, "k98twds 1.2");
				id->ProtocolMajor = 1;
				id->ProtocolMinor = 9;
				id->SupportedGroups = 1 | 2;
				strcpy(id->Manufacturer, "KernelEx 95 probe");
				strcpy(id->ProductFamily, "k98twn");
				strcpy(id->ProductName, "K98 Test Source");
			}
			return 0;
		case 0x401:   /* MSG_OPENDS */
			own_id = id ? id->Id : 0;
			note("  OPENDS: own Id %s, name %s\n", (DWORD) (own_id ? "set" : "0"), (DWORD) (id ? id->ProductName : "?"), 0, 0);
			opened++;
			return 0;
		case 0x402:   /* MSG_CLOSEDS */
			opened--;
			return 0;
		}
		return 1;
	}
	if (dg == 1 && dat == 8 && msg == 1 && data)   /* DAT_STATUS / MSG_GET */
	{
		((TW_STATUS*) data)->ConditionCode = 0x4242;
		((TW_STATUS*) data)->Reserved = 0;
		return 0;
	}
	if (dg == 1 && dat == 1 && data)   /* DAT_CAPABILITY: a marker, and TWRC_DATANOTAVAILABLE */
	{
		*(DWORD*) data = 0x5a5a5a5a;
		return 9;
	}
	return 1;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	if (reason == DLL_PROCESS_ATTACH)
		self = inst;
	return TRUE;
}
