/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  MSCMS.DLL for Windows 95: the colour directory, standard colour space profiles, installed profiles, device
 *  associations, colour matching module registration and the internal functions. The registry layout is
 *  Windows 98 SE's (its SHELL2.INF and measurements with verify/k98icm.c, 98's MSCMS called as a black box):
 *    HKLM\Software\Microsoft\Windows\CurrentVersion\Setup        ICMPath = the colour directory
 *    HKLM\Software\Microsoft\Windows\CurrentVersion\ICM\<class>  one REG_BINARY value per installed profile:
 *        the file name = 12 bytes {the number of devices it is associated with, the header's manufacturer and
 *        model bytes}; <class> is
 *        mntr, prtr, scnr, link, abst, spac or nmcl (enumerated in the order mntr..nmcl, newest first)
 *    ...\ICM\RegisteredProfiles                                  the standard colour space profiles, "sRGB" = path
 *    ...\ICM\ICMatchers                                          colour matching modules, "<id>" = DLL
 *    printers: ...\Control\Print\Printers\<name>\PrinterDriverData  Files = REG_MULTI_SZ of the profile names
 *    monitors: the monitor's driver key, ICMProfile = the profile names (98 SE: REG_BINARY with a double zero)
 *    STI devices (98's still image service, served here): Services\Class\<device name>\DeviceData, ICMProfile the same
 *  Monitors are named by their device instance id (EnumerateMonitors lists them: Enum\MONITOR\... on Windows 95).
 *  95 only: Windows 95's own GDI (ICM 1.0) reads the monitor's ICMProfile as a string (its monitor INFs write
 *  REG_SZ), so a list of one profile is written as REG_SZ there and longer lists as 98 SE's binary list; both
 *  forms are read.
 */
#include "mscms.h"
#include <string.h>

#define ICMKEY "Software\\Microsoft\\Windows\\CurrentVersion\\ICM"
#define PRINTERS "System\\CurrentControlSet\\Control\\Print\\Printers"

enum { DEV_NONE, DEV_PRINTER, DEV_MONITOR, DEV_STI };

/* where a device is looked for (98 SE, its calls watched as a black box under wine and its answers measured):
 * monitors by their device instance id (case-sensitive), then printers, then STI - Windows 98's still image
 * service, whose device values live in Services\Class\<device name>\DeviceData (98 SE wrote the ICMProfile list
 * of the names DISPLAY and Monitor there and failed with error 0 for names without such a class key; 95 has no
 * STI, so its registry layout is served here). Monitor profiles are looked for in all three, printer profiles
 * among printers only, scanner profiles in STI only. */
#define LOOK_MON 1
#define LOOK_PRN 2
#define LOOK_STI 4
#define LOOK_ALL 7
#define CLASSKEY "System\\CurrentControlSet\\Services\\Class"

/* the device classes in the order Windows 98 SE enumerates installed profiles (results are prepended) */
static const DWORD classes[7] = { 'mntr', 'prtr', 'scnr', 'link', 'abst', 'spac', 'nmcl' };

void k95_sig_name(DWORD sig, char* s)
{
	s[0] = (char) (sig >> 24); s[1] = (char) (sig >> 16); s[2] = (char) (sig >> 8); s[3] = (char) sig; s[4] = 0;
}

void k95_now(BYTE* p)
{
	SYSTEMTIME t;
	GetLocalTime(&t);
	put16(p, t.wYear); put16(p + 2, t.wMonth); put16(p + 4, t.wDay);
	put16(p + 6, t.wHour); put16(p + 8, t.wMinute); put16(p + 10, t.wSecond);
}

static char* wtoa(LPCWSTR w)
{
	int n;
	char* a;
	if (!w)
		return NULL;
	n = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
	if (!n || !(a = (char*) k95_alloc(n)))
		return NULL;
	WideCharToMultiByte(CP_ACP, 0, w, -1, a, n, NULL, NULL);
	return a;
}

static const char* base_name(const char* p)
{
	const char* b = p;
	for ( ; *p ; p = CharNextA(p))
		if (*p == '\\' || *p == '/' || *p == ':')
			b = p + 1;
	return b;
}

/******************************** the colour directory ********************************/

/* Windows 98 SE reads Setup\ICMPath (SHELL2.INF writes it); Windows 95's GDI32 names that value too - when the
 * value is missing the directory is SYSTEM\COLOR, where Windows 95 keeps its ICM 1.0 profiles */
BOOL k95_color_dir(char* buf, DWORD size)
{
	HKEY k;
	char d[MAX_PATH];
	DWORD n = sizeof(d), type;
	d[0] = 0;
	if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\Setup", &k))
	{
		if (RegQueryValueExA(k, "ICMPath", NULL, &type, (BYTE*) d, &n) || type != REG_SZ)
			d[0] = 0;
		RegCloseKey(k);
	}
	if (!d[0])
	{
		n = GetSystemDirectoryA(d, MAX_PATH - 8);
		if (!n || n >= MAX_PATH - 8)
			return FALSE;
		strcat(d, "\\COLOR");
	}
	n = strlen(d);
	if (n > 3 && d[n - 1] == '\\')
		d[--n] = 0;
	if (n + 1 > size)
		return FALSE;
	strcpy(buf, d);
	return TRUE;
}

X95 BOOL WINAPI x95_GetColorDirectoryA(PCSTR machine, PSTR buf, PDWORD size)
{
	char d[MAX_PATH];
	DWORD n;
	if (machine || !size)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_color_dir(d, sizeof(d)))
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	n = strlen(d) + 1;
	if (!buf || *size < n)
	{
		*size = n;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(buf, d, n);
	*size = n;
	return TRUE;
}

/* an A answer string as a W one, sizes in bytes */
static BOOL out_w(const char* a, PWSTR buf, PDWORD size)
{
	DWORD n = MultiByteToWideChar(CP_ACP, 0, a, -1, NULL, 0) * sizeof(WCHAR);
	if (!buf || *size < n)
	{
		*size = n;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	MultiByteToWideChar(CP_ACP, 0, a, -1, buf, n / sizeof(WCHAR));
	*size = n;
	return TRUE;
}

X95 BOOL WINAPI x95_GetColorDirectoryW(PCWSTR machine, PWSTR buf, PDWORD size)
{
	char d[MAX_PATH];
	if (machine || !size)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!k95_color_dir(d, sizeof(d)))
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	return out_w(d, buf, size);
}

/******************************** standard colour space profiles ********************************/

static void id_name(DWORD id, char* s)
{
	if (id == LCS_WINDOWS_COLOR_SPACE)
		id = LCS_sRGB;
	k95_sig_name(id, s);
}

/* measured: the value named after the id under RegisteredProfiles; sRGB (and the Windows colour space) without a
 * value is the colour directory's "sRGB Color Space Profile.icm"; other ids without one ERROR_FILE_NOT_FOUND */
static BOOL std_profile(DWORD id, char* path)
{
	HKEY k;
	char name[8];
	DWORD n = MAX_PATH, type;
	id_name(id, name);
	if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, ICMKEY "\\RegisteredProfiles", &k))
	{
		LONG e = RegQueryValueExA(k, name, NULL, &type, (BYTE*) path, &n);
		RegCloseKey(k);
		if (!e && type == REG_SZ && path[0])
			return TRUE;
	}
	if (id == LCS_sRGB || id == LCS_WINDOWS_COLOR_SPACE)
	{
		if (!k95_color_dir(path, MAX_PATH - 32))
			return FALSE;
		strcat(path, "\\sRGB Color Space Profile.icm");
		return TRUE;
	}
	SetLastError(ERROR_FILE_NOT_FOUND);
	return FALSE;
}

X95 BOOL WINAPI x95_GetStandardColorSpaceProfileA(PCSTR machine, DWORD id, PSTR buf, PDWORD size)
{
	char path[MAX_PATH];
	DWORD n;
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	if (!size)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!std_profile(id, path))
		return FALSE;
	n = strlen(path) + 1;
	if (!buf || *size < n)
	{
		*size = n;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(buf, path, n);
	*size = n;
	return TRUE;
}

X95 BOOL WINAPI x95_GetStandardColorSpaceProfileW(PCWSTR machine, DWORD id, PWSTR buf, PDWORD size)
{
	char path[MAX_PATH];
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	if (!size)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!std_profile(id, path))
		return FALSE;
	return out_w(path, buf, size);
}

X95 BOOL WINAPI x95_SetStandardColorSpaceProfileA(PCSTR machine, DWORD id, PCSTR path)
{
	HKEY k;
	char name[8];
	LONG e;
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	if (!path)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	id_name(id, name);
	if ((e = RegCreateKeyA(HKEY_LOCAL_MACHINE, ICMKEY "\\RegisteredProfiles", &k)) != ERROR_SUCCESS)
	{
		SetLastError(e);
		return FALSE;
	}
	e = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) path, strlen(path) + 1);
	RegCloseKey(k);
	if (e)
	{
		SetLastError(e);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_SetStandardColorSpaceProfileW(PCWSTR machine, DWORD id, PCWSTR path)
{
	char* a;
	BOOL r;
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	if (!path)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(a = wtoa(path)))
		return FALSE;
	r = x95_SetStandardColorSpaceProfileA(NULL, id, a);
	k95_free(a);
	return r;
}

/******************************** installed profiles ********************************/

/* the header of the profile file <colour directory>\name (or a path); FALSE with ERROR_INVALID_PROFILE */
static BOOL file_header(const char* name, BYTE* hdr, BOOL* valid)
{
	PROFILE pr;
	HPROFILE h;
	K95PROF* p;
	BOOL ok = FALSE;
	extern BOOL WINAPI x95_CloseColorProfile(HPROFILE);
	pr.dwType = PROFILE_FILENAME;
	pr.pProfileData = (PVOID) name;
	pr.cbDataSize = strlen(name) + 1;
	if ((h = k95_open_profile(&pr, PROFILE_READ, FILE_SHARE_READ, OPEN_EXISTING, FALSE)) != NULL)
	{
		p = k95_prof_from_handle(h);
		if (k95_prof_header_ok(p))
		{
			memcpy(hdr, p->data, 128);
			ok = TRUE;
			if (valid)
				*valid = k95_required_tags(p);
		}
		x95_CloseColorProfile(h);
	}
	if (!ok)
		SetLastError(ERROR_INVALID_PROFILE);
	return ok;
}

X95 BOOL WINAPI x95_InstallColorProfileA(PCSTR machine, PCSTR path)
{
	BYTE hdr[128], val[12];
	BOOL valid = FALSE;
	char dst[MAX_PATH], cls[8], key[64];
	const char* name;
	HKEY k;
	LONG e;
	if (machine || !path)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!file_header(path, hdr, &valid))
		return FALSE;
	if (!valid)
	{
		SetLastError(ERROR_INVALID_PROFILE);
		return FALSE;
	}
	name = base_name(path);
	if (!k95_color_dir(dst, MAX_PATH) || strlen(dst) + strlen(name) + 2 > MAX_PATH)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	k95_sig_name(be32(hdr + 12), cls);
	strcpy(key, ICMKEY "\\");
	strcat(key, cls);
	if ((e = RegCreateKeyA(HKEY_LOCAL_MACHINE, key, &k)) != ERROR_SUCCESS)
	{
		SetLastError(e);
		return FALSE;
	}
	/* 98 SE (its calls watched as a black box): a profile already installed under its class is TRUE at once -
	 * no copy, its association count kept - with error 0 */
	{
		DWORD t, nn = sizeof(val);
		if (!RegQueryValueExA(k, name, NULL, &t, val, &nn))
		{
			RegCloseKey(k);
			SetLastError(0);
			return TRUE;
		}
	}
	CreateDirectoryA(dst, NULL);
	strcat(dst, "\\");
	strcat(dst, name);
	if (lstrcmpiA(dst, path) && strchr(path, '\\'))
		CopyFileA(path, dst, FALSE);
	/* measured: the number of devices the profile is associated with (0 when installed), then the header's
	 * manufacturer and model bytes */
	memset(val, 0, 4);
	memcpy(val + 4, hdr + 48, 8);
	e = RegSetValueExA(k, name, 0, REG_BINARY, val, sizeof(val));
	RegCloseKey(k);
	if (e)
	{
		SetLastError(e);
		return FALSE;
	}
	SetLastError(0);                         /* measured: 98 SE leaves 0 */
	return TRUE;
}

X95 BOOL WINAPI x95_InstallColorProfileW(PCWSTR machine, PCWSTR path)
{
	char* a;
	BOOL r;
	if (machine || !path)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(a = wtoa(path)))
		return FALSE;
	r = x95_InstallColorProfileA(NULL, a);
	k95_free(a);
	return r;
}

/* the names of a device's profiles as a double-zero list (caller frees); NULL when it has none or is unknown */
static char* device_list(const char* device, int* kind, char* where, DWORD* err, int look);
static BOOL use_count(const char* name, DWORD cls, int add, DWORD* count);

X95 BOOL WINAPI x95_UninstallColorProfileA(PCSTR machine, PCSTR path, BOOL del)
{
	BYTE hdr[128];
	char file[MAX_PATH], cls[8], key[64];
	const char* name;
	HKEY k;
	LONG e;
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	if (!path)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	name = base_name(path);
	if (!k95_color_dir(file, MAX_PATH) || strlen(file) + strlen(name) + 2 > MAX_PATH)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	strcat(file, "\\");
	strcat(file, name);
	if (!file_header(file, hdr, NULL))
		return FALSE;
	/* measured: a profile still associated with a device stays (FALSE, the last error left alone) */
	{
		DWORD c = 0;
		if (use_count(name, be32(hdr + 12), 0, &c) && c)
			return FALSE;
	}
	k95_sig_name(be32(hdr + 12), cls);
	strcpy(key, ICMKEY "\\");
	strcat(key, cls);
	if ((e = RegOpenKeyA(HKEY_LOCAL_MACHINE, key, &k)) == ERROR_SUCCESS)
	{
		e = RegDeleteValueA(k, name);
		RegCloseKey(k);
	}
	if (e)
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	if (del)
		DeleteFileA(file);
	return TRUE;
}

X95 BOOL WINAPI x95_UninstallColorProfileW(PCWSTR machine, PCWSTR path, BOOL del)
{
	char* a;
	BOOL r;
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	if (!path)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(a = wtoa(path)))
		return FALSE;
	r = x95_UninstallColorProfileA(NULL, a, del);
	k95_free(a);
	return r;
}

/******************************** enumerating ********************************/

typedef struct { char* buf; DWORD len, cap, count; } NAMES;

/* results are put in front, as Windows 98 SE's list comes out */
static BOOL names_prepend(NAMES* n, const char* s)
{
	DWORD l = strlen(s) + 1;
	if (n->len + l + 1 > n->cap)
	{
		char* b = (char*) k95_realloc(n->buf, n->len + l + 256);
		if (!b)
			return FALSE;
		n->buf = b;
		n->cap = n->len + l + 256;
	}
	memmove(n->buf + l, n->buf, n->len);
	memcpy(n->buf, s, l);
	n->len += l;
	n->count++;
	return TRUE;
}

static BOOL header_match(const ENUMTYPEA* e, const BYTE* h)
{
	DWORD f = e->dwFields;
	if ((f & ET_CMMTYPE) && e->dwCMMType != be32(h + 4)) return FALSE;
	if ((f & ET_CLASS) && e->dwClass != be32(h + 12)) return FALSE;
	if ((f & ET_DEVICECLASS) && e->dwDeviceClass != be32(h + 12)) return FALSE;
	if ((f & ET_DATACOLORSPACE) && e->dwDataColorSpace != be32(h + 16)) return FALSE;
	if ((f & ET_CONNECTIONSPACE) && e->dwConnectionSpace != be32(h + 20)) return FALSE;
	if ((f & ET_SIGNATURE) && e->dwSignature != be32(h + 36)) return FALSE;
	if ((f & ET_PLATFORM) && e->dwPlatform != be32(h + 40)) return FALSE;
	if ((f & ET_PROFILEFLAGS) && e->dwProfileFlags != be32(h + 44)) return FALSE;
	if ((f & ET_MANUFACTURER) && e->dwManufacturer != be32(h + 48)) return FALSE;
	if ((f & ET_MODEL) && e->dwModel != be32(h + 52)) return FALSE;
	if ((f & ET_ATTRIBUTES) && (e->dwAttributes[0] != be32(h + 56) || e->dwAttributes[1] != be32(h + 60))) return FALSE;
	if ((f & ET_RENDERINGINTENT) && e->dwRenderingIntent != be32(h + 64)) return FALSE;
	if ((f & ET_CREATOR) && e->dwCreator != be32(h + 80)) return FALSE;
	return TRUE;
}

static BOOL name_matches(const ENUMTYPEA* e, const char* name)
{
	char path[MAX_PATH];
	BYTE hdr[128];
	if (!k95_color_dir(path, MAX_PATH) || strlen(path) + strlen(name) + 2 > MAX_PATH)
		return FALSE;
	strcat(path, "\\");
	strcat(path, name);
	return file_header(path, hdr, NULL) && header_match(e, hdr);
}

X95 BOOL WINAPI x95_EnumColorProfilesA(PCSTR machine, PENUMTYPEA e, PBYTE buf, PDWORD size, PDWORD count)
{
	NAMES n = { NULL, 0, 0, 0 };
	DWORD i, need;
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	if (!e || !size || IsBadReadPtr(e, 12) || e->dwSize < sizeof(ENUMTYPEA))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if ((e->dwFields & ET_DEVICENAME) && e->pDeviceName)
	{
		int kind;
		DWORD err;
		char* list = device_list(e->pDeviceName, &kind, NULL, &err, LOOK_ALL), *s;
		/* measured: a device without profiles (or unknown) is TRUE at once, with a count of 0; for an unknown
		 * one 98 SE leaves error 0 (from STI) */
		if (!list || !*list)
		{
			k95_free(list);
			if (count)
				*count = 0;
			if (kind == DEV_NONE)
				SetLastError(0);
			return TRUE;
		}
		for (s = list ; *s ; s += strlen(s) + 1)
			if (name_matches(e, s) && !names_prepend(&n, s))
				break;
		k95_free(list);
	}
	else
		for (i = 0 ; i < 7 ; i++)
		{
			HKEY k;
			char key[64], cls[8], name[MAX_PATH];
			DWORD j;
			k95_sig_name(classes[i], cls);
			strcpy(key, ICMKEY "\\");
			strcat(key, cls);
			if (RegOpenKeyA(HKEY_LOCAL_MACHINE, key, &k))
				continue;
			for (j = 0 ; ; j++)
			{
				DWORD nn = sizeof(name), type;
				if (RegEnumValueA(k, j, name, &nn, NULL, &type, NULL, NULL))
					break;
				if (name_matches(e, name))
					names_prepend(&n, name);
			}
			RegCloseKey(k);
		}
	need = n.len + 1;
	if (count)
		*count = n.count;
	if (!buf || *size < need)
	{
		*size = need;
		k95_free(n.buf);
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	if (n.len)
		memcpy(buf, n.buf, n.len);
	buf[n.len] = 0;
	*size = need;
	k95_free(n.buf);
	return TRUE;
}

X95 BOOL WINAPI x95_EnumColorProfilesW(PCWSTR machine, PENUMTYPEW ew, PBYTE buf, PDWORD size, PDWORD count)
{
	ENUMTYPEA e;
	char* dev = NULL;
	DWORD na = 0, nw, c = 0;
	BYTE* a;
	BOOL r;
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	if (!ew || !size || IsBadReadPtr(ew, 12) || ew->dwSize < sizeof(ENUMTYPEW))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	memcpy(&e, ew, sizeof(e));
	e.dwSize = sizeof(e);
	if ((ew->dwFields & ET_DEVICENAME) && ew->pDeviceName && !(dev = wtoa(ew->pDeviceName)))
		return FALSE;
	e.pDeviceName = dev;
	r = x95_EnumColorProfilesA(NULL, &e, NULL, &na, &c);
	if (r)
	{
		/* a device without profiles */
		k95_free(dev);
		if (count)
			*count = c;
		return TRUE;
	}
	if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || !(a = (BYTE*) k95_alloc(na)))
	{
		k95_free(dev);
		return FALSE;
	}
	r = x95_EnumColorProfilesA(NULL, &e, a, &na, &c);
	k95_free(dev);
	if (!r)
	{
		k95_free(a);
		return FALSE;
	}
	nw = MultiByteToWideChar(CP_ACP, 0, (char*) a, na, NULL, 0) * sizeof(WCHAR);
	if (count)
		*count = c;
	if (!buf || *size < nw)
	{
		*size = nw;
		k95_free(a);
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	MultiByteToWideChar(CP_ACP, 0, (char*) a, na, (LPWSTR) buf, nw / sizeof(WCHAR));
	*size = nw;
	k95_free(a);
	return TRUE;
}

/******************************** devices ********************************/


/* monitors: Enum\MONITOR\<model>\<instance> keys with a Driver value; the id is MONITOR\<model>\<instance>, the
 * driver key Services\Class\<Driver> (Windows 95 and 98 keep them there). 98 SE lists the present monitors only
 * (SetupDiGetClassDevs with DIGCF_PRESENT): a device is present when Config Manager has a devnode for it
 * (HKEY_DYN_DATA\Config Manager\Enum\*, HardWareKey = its Enum path, the id as Config Manager spells it); without
 * that key every monitor of the registry is listed. */
typedef BOOL (*MONFN)(const char* id, const char* driver, void* ctx);

/* the id of a present device whose Enum path is path (case-insensitive), copied to id; FALSE when it is absent.
 * *have is set when Config Manager's list could be read at all. */
static BOOL present_id(const char* path, char* id, DWORD size, BOOL* have)
{
	HKEY cm, d;
	char sub[MAX_PATH], hw[300];
	DWORD i, n, type;
	BOOL found = FALSE;
	*have = FALSE;
	if (RegOpenKeyA(HKEY_DYN_DATA, "Config Manager\\Enum", &cm))
		return FALSE;
	*have = TRUE;
	for (i = 0 ; !found && !RegEnumKeyA(cm, i, sub, sizeof(sub)) ; i++)
	{
		if (RegOpenKeyA(cm, sub, &d))
			continue;
		n = sizeof(hw) - 1;
		memset(hw, 0, sizeof(hw));
		if (!RegQueryValueExA(d, "HardWareKey", NULL, &type, (BYTE*) hw, &n) && type == REG_SZ
		    && hw[0] && !lstrcmpiA(hw, path) && strlen(hw) < size)
		{
			strcpy(id, hw);
			found = TRUE;
		}
		RegCloseKey(d);
	}
	RegCloseKey(cm);
	return found;
}

static void each_monitor(MONFN fn, void* ctx)
{
	HKEY e, m, inst;
	char model[128], id[128], drv[128], path[300], pid[300];
	DWORD i, j, n, type;
	if (RegOpenKeyA(HKEY_LOCAL_MACHINE, "Enum\\MONITOR", &e))
		return;
	for (i = 0 ; !RegEnumKeyA(e, i, model, sizeof(model)) ; i++)
	{
		if (RegOpenKeyA(e, model, &m))
			continue;
		for (j = 0 ; !RegEnumKeyA(m, j, id, sizeof(id)) ; j++)
		{
			if (RegOpenKeyA(m, id, &inst))
				continue;
			n = sizeof(drv) - 1;
			memset(drv, 0, sizeof(drv));
			if (!RegQueryValueExA(inst, "Driver", NULL, &type, (BYTE*) drv, &n) && type == REG_SZ && drv[0])
			{
				char full[300];
				BOOL have;
				wsprintfA(path, "MONITOR\\%s\\%s", model, id);
				wsprintfA(full, CLASSKEY "\\%s", drv);
				if (present_id(path, pid, sizeof(pid), &have) || !have)
				{
					if (!fn(have ? pid : path, full, ctx))
					{
						RegCloseKey(inst);
						RegCloseKey(m);
						RegCloseKey(e);
						return;
					}
				}
			}
			RegCloseKey(inst);
		}
		RegCloseKey(m);
	}
	RegCloseKey(e);
}

typedef struct { const char* id; char* key; BOOL found; } FINDMON;

static BOOL find_mon(const char* id, const char* driver, void* ctx)
{
	FINDMON* f = (FINDMON*) ctx;
	if (lstrcmpA(id, f->id))
		return TRUE;
	strcpy(f->key, driver);
	f->found = TRUE;
	return FALSE;
}

/* the registry key and value of a device's list, looked for where look says */
static int device_key(const char* device, char* key, const char** value, int look)
{
	FINDMON f;
	HKEY k;
	if (look & LOOK_MON)
	{
		f.id = device;
		f.key = key;
		f.found = FALSE;
		each_monitor(find_mon, &f);
		if (f.found)
		{
			*value = "ICMProfile";
			return DEV_MONITOR;
		}
	}
	if (strlen(device) >= 200)
		return DEV_NONE;
	if (look & LOOK_PRN)
	{
		strcpy(key, PRINTERS "\\");
		strcat(key, device);
		if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, key, &k))
		{
			RegCloseKey(k);
			strcat(key, "\\PrinterDriverData");
			*value = "Files";
			return DEV_PRINTER;
		}
	}
	/* a name with an empty part (\\.\DISPLAY1, a leading, trailing or double backslash) is no class key: 98 SE
	 * fails it with error 0, whatever 95's registry makes of such a path */
	if ((look & LOOK_STI) && device[0] && device[0] != '\\' && device[strlen(device) - 1] != '\\'
	    && !strstr(device, "\\\\"))
	{
		strcpy(key, CLASSKEY "\\");
		strcat(key, device);
		if (!RegOpenKeyA(HKEY_LOCAL_MACHINE, key, &k))
		{
			RegCloseKey(k);
			strcat(key, "\\DeviceData");
			*value = "ICMProfile";
			return DEV_STI;
		}
	}
	return DEV_NONE;
}

static char* device_list(const char* device, int* kind, char* where, DWORD* err, int look)
{
	char key[300];
	const char* value;
	HKEY k;
	DWORD n = 0, type;
	char* list;
	*kind = device_key(device, key, &value, look);
	if (where)
		strcpy(where, key);
	if (*kind == DEV_NONE)
	{
		*err = ERROR_FILE_NOT_FOUND;
		return NULL;
	}
	if (RegOpenKeyA(HKEY_LOCAL_MACHINE, key, &k))
	{
		if (*kind == DEV_STI)                /* no DeviceData yet: no profiles */
			return (char*) k95_alloc(2);
		*err = ERROR_FILE_NOT_FOUND;
		return NULL;
	}
	if (RegQueryValueExA(k, value, NULL, &type, NULL, &n))
		n = 0;
	if (!(list = (char*) k95_alloc(n + 2)))
	{
		RegCloseKey(k);
		return NULL;
	}
	if (n && RegQueryValueExA(k, value, NULL, &type, (BYTE*) list, &n))
		n = 0;                               /* changed in between (n may now be larger than the buffer) */
	RegCloseKey(k);
	list[n] = list[n + 1] = 0;
	if (n && type == REG_SZ)
		list[strlen(list) + 1] = 0;          /* one name (Windows 95's ICM 1.0 form) */
	return list;
}

static DWORD list_len(const char* l)
{
	const char* s = l;
	while (*s)
		s += strlen(s) + 1;
	return s - l + 1;
}

static BOOL list_has(const char* l, const char* name)
{
	for ( ; *l ; l += strlen(l) + 1)
		if (!lstrcmpiA(l, name))
			return TRUE;
	return FALSE;
}

static BOOL write_list(int kind, const char* key, const char* l)
{
	HKEY k;
	DWORD n = list_len(l), type = kind == DEV_PRINTER ? REG_MULTI_SZ : REG_BINARY;
	LONG e;
	if (kind == DEV_MONITOR && k95_is_win95() && n > 1 && strlen(l) + 2 == n)
	{
		type = REG_SZ;                       /* 95: one profile as the string Windows 95's GDI reads */
		n--;
	}
	if ((e = RegCreateKeyA(HKEY_LOCAL_MACHINE, key, &k)) != ERROR_SUCCESS)
	{
		SetLastError(e);
		return FALSE;
	}
	e = RegSetValueExA(k, kind == DEV_PRINTER ? "Files" : "ICMProfile", 0, type, (const BYTE*) l, n);
	RegCloseKey(k);
	if (e)
	{
		SetLastError(e);
		return FALSE;
	}
	return TRUE;
}

/* measured: the profile must be readable in the colour directory (ERROR_INVALID_PROFILE); printers take monitor
 * profiles; scanner profiles go to STI devices only (see device_key); other classes are refused (203). 98 SE
 * leaves error 0 after an association or disassociation it made. */
static BOOL associate(const char* machine, const char* profile, const char* device, BOOL add)
{
	char key[300], path[MAX_PATH], *list, *n;
	const char* name;
	BYTE hdr[128];
	DWORD err = 0, cls, len;
	int kind;
	BOOL r;
	if (!profile || !device)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	name = base_name(profile);
	if (!k95_color_dir(path, MAX_PATH) || strlen(path) + strlen(name) + 2 > MAX_PATH)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	strcat(path, "\\");
	strcat(path, name);
	if (add)
	{
		if (!file_header(path, hdr, NULL))
			return FALSE;
		cls = be32(hdr + 12);
		if (cls != 'mntr' && cls != 'prtr' && cls != 'scnr')
		{
			SetLastError(ERROR_ENVVAR_NOT_FOUND);
			return FALSE;
		}
	}
	/* measured: a printer profile is looked for among printers only (ERROR_FILE_NOT_FOUND), a monitor profile
	 * among monitors, printers and STI devices, a scanner profile among STI devices only (not found: error 0) */
	list = device_list(device, &kind, key, &err, !add ? LOOK_ALL : cls == 'prtr' ? LOOK_PRN : cls == 'scnr' ? LOOK_STI
	                   : LOOK_ALL);
	if (add && !list && kind == DEV_NONE)
	{
		SetLastError(cls == 'prtr' ? ERROR_FILE_NOT_FOUND : 0);
		return FALSE;
	}
	if (!list)
	{
		SetLastError(err ? err : ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	len = list_len(list);
	if (add)
	{
		if (list_has(list, name))
		{
			k95_free(list);
			return TRUE;                     /* already in the list: the count stays */
		}
		if (!(n = (char*) k95_alloc(len + strlen(name) + 2)))
		{
			k95_free(list);
			return FALSE;
		}
		memcpy(n, list, len - 1);
		strcpy(n + len - 1, name);
		n[len + strlen(name)] = 0;
	}
	else
	{
		char* s, *d;
		if (!list_has(list, name))
		{
			k95_free(list);
			SetLastError(ERROR_PROFILE_NOT_ASSOCIATED_WITH_DEVICE);
			return FALSE;
		}
		if (!(n = (char*) k95_alloc(len)))
		{
			k95_free(list);
			return FALSE;
		}
		for (s = list, d = n ; *s ; s += strlen(s) + 1)
			if (lstrcmpiA(s, name))
			{
				strcpy(d, s);
				d += strlen(s) + 1;
			}
		*d = 0;
	}
	r = write_list(kind, key, n);
	k95_free(n);
	k95_free(list);
	if (r)
	{
		BYTE h2[128];
		DWORD c;
		if (add || file_header(path, h2, NULL))
			use_count(name, be32((add ? hdr : h2) + 12), add ? 1 : -1, &c);
	}
	if (r)
		SetLastError(0);
	return r;
}

X95 BOOL WINAPI x95_AssociateColorProfileWithDeviceA(PCSTR machine, PCSTR profile, PCSTR device)
{
	return associate(machine, profile, device, TRUE);
}

X95 BOOL WINAPI x95_DisassociateColorProfileFromDeviceA(PCSTR machine, PCSTR profile, PCSTR device)
{
	return associate(machine, profile, device, FALSE);
}

static BOOL associate_w(PCWSTR machine, PCWSTR profile, PCWSTR device, BOOL add)
{
	char *p, *d;
	BOOL r;
	if (!profile || !device)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (machine)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	p = wtoa(profile);
	d = wtoa(device);
	r = p && d && associate(NULL, p, d, add);
	k95_free(p);
	k95_free(d);
	return r;
}

X95 BOOL WINAPI x95_AssociateColorProfileWithDeviceW(PCWSTR machine, PCWSTR profile, PCWSTR device)
{
	return associate_w(machine, profile, device, TRUE);
}

X95 BOOL WINAPI x95_DisassociateColorProfileFromDeviceW(PCWSTR machine, PCWSTR profile, PCWSTR device)
{
	return associate_w(machine, profile, device, FALSE);
}

/* the association count in the installed profile's registry value: read it, or add 1 or -1 (not below 0) */
static BOOL use_count(const char* name, DWORD cls, int add, DWORD* count)
{
	HKEY k;
	char key[64], c[8];
	BYTE val[12];
	DWORD n = sizeof(val), type, v;
	BOOL ok = FALSE;
	k95_sig_name(cls, c);
	strcpy(key, ICMKEY "\\");
	strcat(key, c);
	if (RegOpenKeyA(HKEY_LOCAL_MACHINE, key, &k))
		return FALSE;
	if (!RegQueryValueExA(k, name, NULL, &type, val, &n) && type == REG_BINARY && n == sizeof(val))
	{
		v = val[0] | val[1] << 8 | val[2] << 16 | (DWORD) val[3] << 24;
		if (add > 0 || (add < 0 && v))
		{
			v += add;
			val[0] = (BYTE) v; val[1] = (BYTE) (v >> 8); val[2] = (BYTE) (v >> 16); val[3] = (BYTE) (v >> 24);
			RegSetValueExA(k, name, 0, REG_BINARY, val, sizeof(val));
		}
		*count = v;
		ok = TRUE;
	}
	RegCloseKey(k);
	return ok;
}

/* EnumerateMonitors(buffer, &size, &count): the monitors' device instance ids as a double-zero list (measured on
 * 98 SE under wine: size includes both zeros; a NULL size is ERROR_INVALID_PARAMETER) */
typedef struct { NAMES n; } MONS;

static BOOL mon_add(const char* id, const char* driver, void* ctx)
{
	NAMES* n = (NAMES*) ctx;
	DWORD l = strlen(id) + 1;
	char* b = (char*) k95_realloc(n->buf, n->len + l + 1);
	if (!b)
		return FALSE;
	n->buf = b;
	memcpy(b + n->len, id, l);
	n->len += l;
	n->count++;
	return TRUE;
}

X95 BOOL WINAPI x95_EnumerateMonitors(PBYTE buf, PDWORD size, PDWORD count)
{
	NAMES n = { NULL, 0, 0, 0 };
	DWORD need;
	if (!size || !count)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	each_monitor(mon_add, &n);
	need = n.len + 1;
	*count = n.count;
	if (!buf || *size < need)
	{
		*size = need;
		k95_free(n.buf);
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	if (n.len)
		memcpy(buf, n.buf, n.len);
	buf[n.len] = 0;
	*size = need;
	k95_free(n.buf);
	SetLastError(0);                         /* measured: 98 SE leaves 0 */
	return TRUE;
}

/******************************** colour matching modules ********************************/

static void cmm_name(DWORD id, char* s)
{
	k95_sig_name(id, s);
}

/* a module is usable when its DLL loads, has the ICM 2.0 module entry points (Microsoft's CMM documentation) and
 * its CMGetInfo(CMM_IDENT) is the id; measured: a missing DLL, a program that is not a module and 98 SE's
 * ICM32.DLL under another id are ERROR_INVALID_CMM */
static BOOL cmm_valid(const char* dll, DWORD id)
{
	typedef DWORD (WINAPI* GETINFO)(DWORD);
	GETINFO gi;
	static const char* const need[] = { "CMGetInfo", "CMCreateTransform", "CMCreateTransformExt", "CMDeleteTransform",
		"CMTranslateRGBs", "CMCheckRGBs", "CMCreateMultiProfileTransform", "CMTranslateColors", "CMCheckColors" };
	HMODULE m;
	DWORD i;
	BOOL ok = TRUE;
	UINT em = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
	m = LoadLibraryA(dll);
	SetErrorMode(em);
	if (!m)
		return FALSE;
	for (i = 0 ; ok && i < sizeof(need) / sizeof(need[0]) ; i++)
		if (!GetProcAddress(m, need[i]))
			ok = FALSE;
	/* measured: 98 SE's own ICM32.DLL registered under another id is refused - the module must name that id */
	if (ok && (!(gi = (GETINFO) GetProcAddress(m, "CMGetInfo")) || gi(CMM_IDENT) != id))
		ok = FALSE;
	FreeLibrary(m);
	return ok;
}

X95 BOOL WINAPI x95_RegisterCMMA(PCSTR machine, DWORD id, PCSTR dll)
{
	HKEY k;
	char name[8];
	LONG e;
	if (machine || !dll)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!id || !cmm_valid(dll, id))
	{
		SetLastError(ERROR_INVALID_CMM);
		return FALSE;
	}
	cmm_name(id, name);
	if ((e = RegCreateKeyA(HKEY_LOCAL_MACHINE, ICMKEY "\\ICMatchers", &k)) != ERROR_SUCCESS)
	{
		SetLastError(e);
		return FALSE;
	}
	e = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE*) dll, strlen(dll) + 1);
	RegCloseKey(k);
	if (e)
	{
		SetLastError(e);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_RegisterCMMW(PCWSTR machine, DWORD id, PCWSTR dll)
{
	char* a;
	BOOL r;
	if (machine || !dll)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(a = wtoa(dll)))
		return FALSE;
	r = x95_RegisterCMMA(NULL, id, a);
	k95_free(a);
	return r;
}

/* measured: the machine name is not looked at; a module that is not registered is ERROR_FILE_NOT_FOUND */
X95 BOOL WINAPI x95_UnregisterCMMA(PCSTR machine, DWORD id)
{
	HKEY k;
	char name[8];
	LONG e;
	cmm_name(id, name);
	if ((e = RegOpenKeyA(HKEY_LOCAL_MACHINE, ICMKEY "\\ICMatchers", &k)) == ERROR_SUCCESS)
	{
		e = RegDeleteValueA(k, name);
		RegCloseKey(k);
	}
	if (e)
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	return TRUE;
}

X95 BOOL WINAPI x95_UnregisterCMMW(PCWSTR machine, DWORD id)
{
	return x95_UnregisterCMMA(NULL, id);
}

/* measured: the default module ('Win ') can be selected; any other id, 0 too, is ERROR_INVALID_CMM unless it is
 * registered with a usable DLL (transforms keep using KernelEx's module) */
X95 BOOL WINAPI x95_SelectCMM(DWORD id)
{
	HKEY k;
	char name[8], dll[MAX_PATH];
	DWORD n = sizeof(dll), type;
	BOOL ok = FALSE;
	if (id == CMM_WINDOWS_DEFAULT)
		return TRUE;
	cmm_name(id, name);
	if (id && !RegOpenKeyA(HKEY_LOCAL_MACHINE, ICMKEY "\\ICMatchers", &k))
	{
		if (!RegQueryValueExA(k, name, NULL, &type, (BYTE*) dll, &n) && type == REG_SZ)
			ok = cmm_valid(dll, id);
		RegCloseKey(k);
	}
	if (!ok)
		SetLastError(ERROR_INVALID_CMM);
	return ok;
}

/******************************** internal and spooler functions ********************************/

/* Windows 98 SE's ICM property pages use these; with zero arguments 98 SE answers ERROR_INVALID_PARAMETER
 * (measured; the argument bytes are the "ret 14h" of its exports) */
X95 BOOL WINAPI x95_InternalGetDeviceConfig(DWORD a, DWORD b, DWORD c, DWORD d, DWORD e)
{
	SetLastError(ERROR_INVALID_PARAMETER);
	return FALSE;
}

X95 BOOL WINAPI x95_InternalSetDeviceConfig(DWORD a, DWORD b, DWORD c, DWORD d, DWORD e)
{
	SetLastError(ERROR_INVALID_PARAMETER);
	return FALSE;
}

/* Windows NT spooler helpers; measured on 98 SE: GenerateCopyFilePaths FALSE with the last error left alone,
 * SpoolerCopyFileEvent TRUE, for the events 1, 2, 3 and 5 (COPYFILE_EVENT_SET_PRINTER_DATAEX, _DELETE_PRINTER,
 * _SET_PRINTER_DATA, _DELETE_PRINTER_CONNECTION) with ERROR_FILE_NOT_FOUND whatever the names (98 SE's MSCMS
 * called as a black box under wine: the other event numbers leave the error alone) */
X95 BOOL WINAPI x95_GenerateCopyFilePaths(DWORD a, DWORD b, DWORD c, DWORD d, DWORD e, DWORD f, DWORD g, DWORD h, DWORD i)
{
	return FALSE;
}

X95 BOOL WINAPI x95_SpoolerCopyFileEvent(DWORD a, DWORD b, DWORD c)
{
	if (c == 1 || c == 2 || c == 3 || c == 5)
		SetLastError(ERROR_FILE_NOT_FOUND);
	return TRUE;
}
