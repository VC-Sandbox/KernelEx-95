/*
 *  k98ronc - RunOnce values with long names (GPL v2). Inventory item RUNONCE. Measured before: Windows 95 does not run
 *  a RunOnce value whose name is longer than about 30 characters (30 ran, 39 and 44 did not); 98 runs them. Not yet
 *  known, and needed before anything is changed: the exact limit, whether a long name only skips that value or ends
 *  the whole pass, whether 95 deletes or keeps the value, the order, and when each system deletes a value (before or
 *  after running it; '!' names).
 *    k98ronc setup     copies itself to C:\K98RONC and writes the values below (HKLM and HKCU RunOnce)
 *    (restart, log on, wait until the desktop is idle)
 *    k98ronc report    prints the run log in order and the K98 values still in both keys - diff 98 SE against 95
 *    k98ronc clean     removes C:\K98RONC and every K98 value left
 *  Each value runs "C:\K98RONC\K98RONC.EXE ran <key> <length>", which appends to C:\K98RONC\RUN.LOG: the key, the name
 *  length, whether its own value is still there while it runs, and how many K98 values are left in that key.
 *  HKLM: names of 10, 20, 29, 30, 31, 32, 33, 34, 35, 36, 38, 39, 40, 48, 64, 128, 200, 255 characters, a 10-character
 *  value after each (so a pass that ends at a long name shows), and "!" + 40 characters (deleted after it runs on 98).
 *  HKCU: 10, 30, 31, 33, 39, 64 characters with the same 10-character followers.
 *  Since the KernelEx 95 fix (WIN95.md, RUNONCE): report also prints, before "done", how many records of long names
 *  KernelEx left in HKLM/HKCU Software\KernelEx\RunOnce95 ("[rec]" lines; 0 on 98 and after a 95 start that renamed
 *  them). On 95 run setup once as a KernelEx program (default: every line should equal 98 SE's) and once with
 *  KernelEx disabled for K98RONC.EXE ("off": the long names must stay as 95 leaves them, [left] lines as before).
 *    k98ronc setupx    the other start-up keys, for a separate restart: HKLM RunServicesOnce and RunOnce\Setup, names
 *                      of 10, 31, 32 and 40 characters each followed by a 10-character one (not covered by the fix;
 *                      measures whether 95 skips long names there as well)
 *    k98ronc reportx   "[ranx]" run log (RUNX.LOG) and "[leftx]" values still there; "clean" removes these too
 *  Build: i686-w64-mingw32-gcc -O1 -march=i486 -mno-sse -Wl,--subsystem,console:4.0 -o k98ronc.exe k98ronc.c
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define DIR "C:\\K98RONC"
#define EXE DIR "\\K98RONC.EXE"
#define LOG DIR "\\RUN.LOG"
#define LOGX DIR "\\RUNX.LOG"
#define RUNONCE "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define RSO "Software\\Microsoft\\Windows\\CurrentVersion\\RunServicesOnce"
#define ROS RUNONCE "\\Setup"
#define RECORDS "Software\\KernelEx\\RunOnce95"

static const int hklm_len[] = { 10, 20, 29, 30, 31, 32, 33, 34, 35, 36, 38, 39, 40, 48, 64, 128, 200, 255 };
static const int hkcu_len[] = { 10, 30, 31, 33, 39, 64 };
static const int x_len[] = { 10, 31, 32, 40 };

/* "K98" + two running letters + the length in digits + '_' padding, total len characters; bang: starts with '!' */
static void make_name(char* out, int seq, int len, BOOL bang)
{
	char head[32];
	int n;
	sprintf(head, "%sK98%c%c%d", bang ? "!" : "", 'A' + seq / 26 % 26, 'A' + seq % 26, len);
	n = (int) strlen(head);
	strcpy(out, head);
	while (n < len)
		out[n++] = '_';
	out[len] = 0;
}

static int write_values(HKEY root, const char* rootname, const int* lens, int count, int* seq)
{
	HKEY k;
	char name[300], cmd[MAX_PATH + 64];
	int i;
	if (RegCreateKeyA(root, RUNONCE, &k))
	{
		printf("cannot open %s RunOnce\n", rootname);
		return 1;
	}
	for (i = 0; i < count; i++)
	{
		LONG r;
		make_name(name, (*seq)++, lens[i], FALSE);
		sprintf(cmd, EXE " ran %s %d", rootname, lens[i]);
		r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) cmd, (DWORD) strlen(cmd) + 1);
		printf("%s %3d %s: %ld\n", rootname, lens[i], name, r);
		make_name(name, (*seq)++, 10, FALSE);
		sprintf(cmd, EXE " ran %s after%d", rootname, lens[i]);
		r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) cmd, (DWORD) strlen(cmd) + 1);
		printf("%s  10 %s (after %d): %ld\n", rootname, name, lens[i], r);
	}
	if (root == HKEY_LOCAL_MACHINE)
	{
		LONG r;
		make_name(name, (*seq)++, 41, TRUE);
		sprintf(cmd, EXE " ran %s bang41", rootname);
		r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) cmd, (DWORD) strlen(cmd) + 1);
		printf("%s  41 %s: %ld\n", rootname, name, r);
	}
	RegCloseKey(k);
	return 0;
}

/* K98 values in the key: count, and whether one whose data ends with " <tag>" is there */
static int k98_values(HKEY root, const char* tag, BOOL* own, BOOL print)
{
	HKEY k;
	char name[300], data[MAX_PATH + 64];
	DWORD i;
	int n = 0;
	size_t tl = tag ? strlen(tag) : 0;
	if (own)
		*own = FALSE;
	if (RegOpenKeyExA(root, RUNONCE, 0, KEY_READ, &k))
		return 0;
	for (i = 0; ; i++)
	{
		DWORD nl = sizeof(name), dl = sizeof(data) - 1, t;
		if (RegEnumValueA(k, i, name, &nl, NULL, &t, (BYTE*) data, &dl))
			break;
		data[dl] = 0;
		if (!strstr(name, "K98"))
			continue;
		n++;
		if (print)
			printf("[left] %s %3lu %s\n", root == HKEY_LOCAL_MACHINE ? "HKLM" : "HKCU", (DWORD) strlen(name), name);
		if (own && tag && strlen(data) > tl && !strcmp(data + strlen(data) - tl, tag) && data[strlen(data) - tl - 1] == ' ')
			*own = TRUE;
	}
	RegCloseKey(k);
	return n;
}

static int ran(const char* rootname, const char* tag)
{
	HKEY root = !strcmp(rootname, "HKLM") ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
	BOOL own;
	int left = k98_values(root, tag, &own, FALSE);
	FILE* f = fopen(LOG, "a");
	if (f)
	{
		fprintf(f, "%s %s own value %s, %d K98 values left\n", rootname, tag, own ? "still there" : "deleted", left);
		fclose(f);
	}
	return 0;
}

/* values in KernelEx 95's record of long RunOnce names (none on 98) */
static int records(HKEY root)
{
	HKEY k;
	char name[300];
	DWORD i, nl;
	if (RegOpenKeyExA(root, RECORDS, 0, KEY_READ, &k))
		return 0;
	for (i = 0 ; nl = sizeof(name), !RegEnumValueA(k, i, name, &nl, NULL, NULL, NULL, NULL) ; i++)
		;
	RegCloseKey(k);
	return (int) i;
}

/* setupx: RunServicesOnce and RunOnce\Setup (HKLM) */
static int write_x(const char* path, const char* id, int* seq)
{
	HKEY k;
	char name[300], cmd[MAX_PATH + 64];
	int i;
	if (RegCreateKeyA(HKEY_LOCAL_MACHINE, path, &k))
	{
		printf("cannot open %s\n", id);
		return 1;
	}
	for (i = 0; i < (int) (sizeof(x_len) / sizeof(x_len[0])); i++)
	{
		LONG r;
		make_name(name, (*seq)++, x_len[i], FALSE);
		sprintf(cmd, EXE " ranx %s %d", id, x_len[i]);
		r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) cmd, (DWORD) strlen(cmd) + 1);
		printf("%s %3d %s: %ld\n", id, x_len[i], name, r);
		make_name(name, (*seq)++, 10, FALSE);
		sprintf(cmd, EXE " ranx %s after%d", id, x_len[i]);
		r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) cmd, (DWORD) strlen(cmd) + 1);
		printf("%s  10 %s (after %d): %ld\n", id, name, x_len[i], r);
	}
	RegCloseKey(k);
	return 0;
}

/* K98 values of an HKLM key: count; print them; delete them */
static int x_values(const char* path, const char* id, BOOL print, BOOL del)
{
	HKEY k;
	char name[300];
	DWORD i;
	int n = 0;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, del ? KEY_ALL_ACCESS : KEY_READ, &k))
		return 0;
	for (i = 0; ; )
	{
		DWORD nl = sizeof(name);
		if (RegEnumValueA(k, i, name, &nl, NULL, NULL, NULL, NULL))
			break;
		if (!strstr(name, "K98"))
		{
			i++;
			continue;
		}
		n++;
		if (print)
			printf("[leftx] %s %3lu %s\n", id, (DWORD) strlen(name), name);
		if (!del || RegDeleteValueA(k, name))
			i++;
	}
	RegCloseKey(k);
	return n;
}

/* RunOnce\Setup, when setupx created it and nothing else is in it */
static void remove_empty_setup(void)
{
	HKEY k;
	DWORD subkeys = 1, values = 1;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, ROS, 0, KEY_READ, &k))
		return;
	if (RegQueryInfoKeyA(k, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL))
		subkeys = 1;
	RegCloseKey(k);
	if (!subkeys && !values)
		RegDeleteKeyA(HKEY_LOCAL_MACHINE, ROS);
}

static const char* x_path(const char* id)
{
	return !strcmp(id, "RSO") ? RSO : !strcmp(id, "ROS") ? ROS : NULL;
}

static int ranx(const char* id, const char* tag)
{
	const char* path = x_path(id);
	FILE* f;
	if (!path)
		return 1;
	f = fopen(LOGX, "a");
	if (f)
	{
		fprintf(f, "%s %s, %d K98 values left\n", id, tag, x_values(path, id, FALSE, FALSE));
		fclose(f);
	}
	return 0;
}

static void reportx(void)
{
	char line[256];
	FILE* f = fopen(LOGX, "r");
	int n = 0;
	printf("k98ronc x version %08lx\n", GetVersion());
	if (f)
	{
		while (fgets(line, sizeof(line), f))
			printf("[ranx] %2d %s", ++n, line);
		fclose(f);
	}
	if (!n)
		printf("[ranx] nothing\n");
	x_values(RSO, "RSO", TRUE, FALSE);
	x_values(ROS, "ROS", TRUE, FALSE);
	printf("done\n");
}

static int copy_self(void)
{
	char self[MAX_PATH];
	CreateDirectoryA(DIR, NULL);
	GetModuleFileNameA(NULL, self, sizeof(self));
	if (lstrcmpiA(self, EXE) && !CopyFileA(self, EXE, FALSE))
	{
		printf("cannot copy to %s\n", EXE);
		return 1;
	}
	return 0;
}

static void report(void)
{
	char line[256];
	FILE* f = fopen(LOG, "r");
	int n = 0;
	printf("k98ronc version %08lx\n", GetVersion());
	if (f)
	{
		while (fgets(line, sizeof(line), f))
		{
			printf("[ran] %2d %s", ++n, line);
		}
		fclose(f);
	}
	if (!n)
		printf("[ran] nothing\n");
	k98_values(HKEY_LOCAL_MACHINE, NULL, NULL, TRUE);
	k98_values(HKEY_CURRENT_USER, NULL, NULL, TRUE);
	printf("[rec] HKLM RunOnce95 records: %d\n", records(HKEY_LOCAL_MACHINE));
	printf("[rec] HKCU RunOnce95 records: %d\n", records(HKEY_CURRENT_USER));
	printf("done\n");
}

static void clean_key(HKEY root)
{
	HKEY k;
	char name[300];
	if (RegOpenKeyExA(root, RUNONCE, 0, KEY_ALL_ACCESS, &k))
		return;
	for (;;)
	{
		DWORD i, nl;
		BOOL found = FALSE;
		for (i = 0; ; i++)
		{
			nl = sizeof(name);
			if (RegEnumValueA(k, i, name, &nl, NULL, NULL, NULL, NULL))
				break;
			if (strstr(name, "K98"))
			{
				found = TRUE;
				break;
			}
		}
		if (!found || RegDeleteValueA(k, name))
			break;
	}
	RegCloseKey(k);
}

int main(int argc, char** argv)
{
	if (argc > 3 && !strcmp(argv[1], "ran"))
	{
		char tag[64];
		_snprintf(tag, sizeof(tag) - 1, "%s", argv[3]);
		tag[sizeof(tag) - 1] = 0;
		return ran(argv[2], tag);
	}
	if (argc > 3 && !strcmp(argv[1], "ranx"))
	{
		char tag[64];
		_snprintf(tag, sizeof(tag) - 1, "%s", argv[3]);
		tag[sizeof(tag) - 1] = 0;
		return ranx(argv[2], tag);
	}
	if (argc > 1 && !strcmp(argv[1], "setupx"))
	{
		int seq = 0;
		DeleteFileA(LOGX);
		if (copy_self() || write_x(RSO, "RSO", &seq) || write_x(ROS, "ROS", &seq))
			return 1;
		printf("restart, wait for the desktop, then: k98ronc reportx\n");
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "reportx"))
	{
		reportx();
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "setup"))
	{
		char self[MAX_PATH];
		int seq = 0;
		CreateDirectoryA(DIR, NULL);
		DeleteFileA(LOG);
		GetModuleFileNameA(NULL, self, sizeof(self));
		if (lstrcmpiA(self, EXE) && !CopyFileA(self, EXE, FALSE))
		{
			printf("cannot copy to %s\n", EXE);
			return 1;
		}
		if (write_values(HKEY_LOCAL_MACHINE, "HKLM", hklm_len, sizeof(hklm_len) / sizeof(hklm_len[0]), &seq)
				|| write_values(HKEY_CURRENT_USER, "HKCU", hkcu_len, sizeof(hkcu_len) / sizeof(hkcu_len[0]), &seq))
			return 1;
		printf("restart, wait for the desktop, then: k98ronc report\n");
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "report"))
	{
		report();
		return 0;
	}
	if (argc > 1 && !strcmp(argv[1], "clean"))
	{
		clean_key(HKEY_LOCAL_MACHINE);
		clean_key(HKEY_CURRENT_USER);
		x_values(RSO, "RSO", FALSE, TRUE);
		x_values(ROS, "ROS", FALSE, TRUE);
		remove_empty_setup();
		DeleteFileA(LOGX);
		DeleteFileA(LOG);
		DeleteFileA(EXE);
		RemoveDirectoryA(DIR);
		printf("clean\n");
		return 0;
	}
	printf("k98ronc setup | report | setupx | reportx | clean\n");
	return 1;
}
