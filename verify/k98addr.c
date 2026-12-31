/*
 *  k98addr - INF AddReg value types through SETUPAPI and through 16-bit SETUPX (GPL v2). Inventory item SETUPX.
 *  Measured before: 95's SETUPX stores an AddReg line with the flag 0x00010001 (FLG_ADDREG_TYPE_DWORD) as a 1-byte
 *  REG_BINARY, 98's as REG_DWORD (SoftGPU's settings). SETUPX is 16-bit and runs in Windows 95's own processes
 *  (RUNDLL.EXE, the hardware wizard), never inside a program KernelEx runs, so KernelEx 95 leaves it as it is (see
 *  WIN95.md). Programs KernelEx runs that install INFs through SETUPAPI get KernelEx's SETUPAPI on a 95 without
 *  Microsoft's one (aux95/setupapi); this probe compares both paths with 98's:
 *    k98addr           writes %TEMP%\K98ADDR.INF, installs section ApiInst with SETUPAPI's InstallHinfSectionA and
 *                      section SetupxInst with "RUNDLL.EXE SETUPX.DLL,InstallHinfSection", then prints every value
 *                      under HKCU\Software\K98AddReg\Api and \Setupx (type, length, bytes) and removes the keys.
 *  Lines (same in both sections): DWORD flag 0x10001 with 1 number (1, 0x1234, 0x12345678, -1), with 2/4/5 byte
 *  fields and with no data; REG_BINARY 0x1 with 1 and 5 bytes; REG_MULTI_SZ 0x10000 and APPEND 0x10008; REG_EXPAND_SZ
 *  0x20000; REG_NONE 0x20001; REG_SZ 0; NOCLOBBER 0x2 over an existing value; a type number 0x00040001 (type 4 in
 *  the high word, binary data) - diff 98 SE against 95 (plain 95: KernelEx's SETUPAPI; 95 with Microsoft's
 *  SETUPAPI update: Microsoft's).
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98addr.exe k98addr.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char* const lines[] = {
	"d1,0x00010001,1", "d1234,0x00010001,0x1234", "d12345678,0x00010001,0x12345678", "dneg,0x00010001,-1",
	"dbytes2,0x00010001,1,2", "dbytes4,0x00010001,1,2,3,4", "dbytes5,0x00010001,1,2,3,4,5", "dnodata,0x00010001",
	"bin1,0x00000001,1", "bin5,0x00000001,1,2,3,4,5", "multi,0x00010000,\"a\",\"b\"", "multi,0x00010008,\"c\"",
	"expand,0x00020000,\"e\"", "none,0x00020001,1,2", "sz,0,\"text\"", "keep,0x00000002,\"new\"",
	"type4,0x00040001,1,2,3,4" };

static void dump(const char* sub)
{
	HKEY k;
	char key[128], name[64];
	BYTE data[64];
	DWORD i;
	sprintf(key, "Software\\K98AddReg\\%s", sub);
	if (RegOpenKeyExA(HKEY_CURRENT_USER, key, 0, KEY_READ, &k))
	{
		printf("[%s] key missing\n", sub);
		return;
	}
	for (i = 0; ; i++)
	{
		DWORD nl = sizeof(name), dl = sizeof(data), t, j;
		LONG r = RegEnumValueA(k, i, name, &nl, NULL, &t, data, &dl);
		if (r)
			break;
		printf("[%s] %-10s type %lu len %2lu:", sub, name[0] ? name : "(default)", t, dl);
		for (j = 0; j < dl && j < 24; j++)
			printf(" %02x", data[j]);
		printf("\n");
	}
	RegCloseKey(k);
}

static void del(const char* sub)
{
	char key[128];
	sprintf(key, "Software\\K98AddReg\\%s", sub);
	RegDeleteKeyA(HKEY_CURRENT_USER, key);
}

int main(void)
{
	char tmp[MAX_PATH], inf[MAX_PATH], shortinf[MAX_PATH], cmd[MAX_PATH * 2];
	FILE* f;
	HKEY k;
	int i, s;
	HMODULE sa;
	typedef VOID (WINAPI *IHS)(HWND, HINSTANCE, PCSTR, INT);
	IHS ihs;
	STARTUPINFOA si;
	PROCESS_INFORMATION pi;
	printf("k98addr version %08lx\n", GetVersion());
	GetTempPathA(sizeof(tmp), tmp);
	sprintf(inf, "%sK98ADDR.INF", tmp);
	f = fopen(inf, "wb");
	if (!f)
	{
		printf("cannot write %s\n", inf);
		return 1;
	}
	fprintf(f, "[Version]\r\nSignature=\"$CHICAGO$\"\r\n\r\n[ApiInst]\r\nAddReg=ApiLines\r\n\r\n[SetupxInst]\r\nAddReg=SetupxLines\r\n");
	for (s = 0; s < 2; s++)
	{
		fprintf(f, "\r\n[%sLines]\r\n", s ? "Setupx" : "Api");
		for (i = 0; i < (int) (sizeof(lines) / sizeof(lines[0])); i++)
			fprintf(f, "HKCU,Software\\K98AddReg\\%s,%s\r\n", s ? "Setupx" : "Api", lines[i]);
	}
	fclose(f);
	if (!GetShortPathNameA(inf, shortinf, sizeof(shortinf)))
		strcpy(shortinf, inf);
	for (s = 0; s < 2; s++)
	{
		/* an existing value for the NOCLOBBER line */
		del(s ? "Setupx" : "Api");
		sprintf(cmd, "Software\\K98AddReg\\%s", s ? "Setupx" : "Api");
		if (!RegCreateKeyA(HKEY_CURRENT_USER, cmd, &k))
		{
			RegSetValueExA(k, "keep", 0, REG_SZ, (const BYTE*) "old", 4);
			RegCloseKey(k);
		}
	}
	sa = LoadLibraryA("SETUPAPI.DLL");
	ihs = sa ? (IHS) GetProcAddress(sa, "InstallHinfSectionA") : NULL;
	if (!ihs)
		printf("[Api] no SETUPAPI InstallHinfSectionA (%lu)\n", GetLastError());
	else
	{
		sprintf(cmd, "ApiInst 128 %s", shortinf);
		ihs(NULL, NULL, cmd, SW_SHOWNORMAL);
		dump("Api");
	}
	sprintf(cmd, "RUNDLL.EXE SETUPX.DLL,InstallHinfSection SetupxInst 128 %s", shortinf);
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
	{
		printf("[Setupx] wait %lu\n", WaitForSingleObject(pi.hProcess, 60000));
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		Sleep(500);
		dump("Setupx");
	}
	else
		printf("[Setupx] RUNDLL.EXE not started (%lu)\n", GetLastError());
	del("Api");
	del("Setupx");
	RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\K98AddReg");
	DeleteFileA(inf);
	printf("done\n");
	return 0;
}
