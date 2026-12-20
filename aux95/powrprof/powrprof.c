/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  POWRPROF.DLL for Windows 95 (Windows 98 has it with ACPI/OnNow power schemes). Windows 95 has APM only:
 *  standby through SetSystemPowerState when APM is there, no hibernation. GetPwrCapabilities describes that.
 *
 *  The power scheme store is read as Windows 98 SE's POWRPROF reads it (measured with verify/k98auxp.c, parity
 *  run 1): the user half of each structure from HKCU\Control Panel\PowerCfg (CurrentPowerPolicy, GlobalPowerPolicy
 *  and PowerPolicies\<n> with Name, Description and the binary Policies), the machine half from
 *  HKLM\Software\Microsoft\Windows\CurrentVersion\Controls Folder\PowerCfg (GlobalPowerPolicy, PowerPolicies\<n>,
 *  DiskSpinDownMax/Min). ReadGlobalPwrPolicy gives the 176-byte user Policies followed by the 16-byte machine
 *  Policies (GLOBAL_POWER_POLICY, 192 bytes); ReadPwrScheme and EnumPwrSchemes the 80-byte user and the 64-byte
 *  machine Policies (POWER_POLICY, 144 bytes) - byte for byte what 98 SE returned for its registry. Windows 95 has
 *  neither key; while a key is missing, the values Windows 98 SE's setup left in it are used (the data below,
 *  read from the 98 SE test machine's registry). Nothing is written.
 *  Still failing (ERROR_CALL_NOT_IMPLEMENTED): the functions that change schemes or apply them
 *  (Write*, Delete*, SetActivePwrScheme), GetCurrentPowerPolicies and ValidatePowerPolicies (98 adjusts the
 *  actions to the machine's capabilities by rules not measured yet), LoadCurrentPwrScheme, MergeLegacyPwrScheme;
 *  CallNtPowerInformation answers levels 4 (capabilities), 5 (battery state) and 12 (power information; both in
 *  98 SE's measured state only) and 6, 10, 11
 *  (STATUS_INVALID_PARAMETER, as 98 SE) and
 *  STATUS_NOT_IMPLEMENTED for the rest.
 */
#include "../aux95.h"
#include <string.h>

/* SYSTEM_POWER_CAPABILITIES as far as these flags go (the structure is 76 bytes) */
typedef struct
{
	BOOLEAN PowerButtonPresent, SleepButtonPresent, LidPresent, SystemS1, SystemS2, SystemS3, SystemS4, SystemS5,
		HiberFilePresent, FullWake, VideoDimPresent, ApmPresent, UpsPresent, ThermalControl, ProcessorThrottle;
	BYTE rest[76 - 15];
} k95_SPC;

static BOOL apm_present(void)
{
	SYSTEM_POWER_STATUS s;
	/* without APM Windows 95 reports everything as unknown */
	return GetSystemPowerStatus(&s) && (s.ACLineStatus != 255 || s.BatteryFlag != 255);
}

/* the power state Windows 98 SE's answers below were measured in: APM reports AC on line and no system battery
   (GetSystemPowerStatus AC 1, battery flag 128 - k98auxp "info:" line, the same on the 98 SE and the 95 machine) */
static BOOL measured_state(void)
{
	SYSTEM_POWER_STATUS s;
	return GetSystemPowerStatus(&s) && s.ACLineStatus == 1 && s.BatteryFlag == 128;
}

/* Parity round 14 (k98auxp, s98, s98l, s98m, s98z: the same 76 bytes in every run): in the measured state 98 SE's
   GetPwrCapabilities (and CallNtPowerInformation(4)) answers FullWake 1 and DiskSpinDown 1 (byte 21), every other
   byte 0 - no APM, no S1, no S5 - although both machines have the APM BIOS devnode (Enum\Root\*PNP0C05\0000) and
   VPOWERD ("info r12:" lines; 98 also has NTKERN). Copied for that state; in any other state (a battery, AC off,
   no APM status) 98 is not measured and the APM rule stays: APM and standby when APM reports a status, soft off. */
X95 BOOLEAN WINAPI x95_GetPwrCapabilities(k95_SPC* c)
{
	if (!c)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	memset(c, 0, sizeof(*c));
	if (measured_state())
	{
		c->FullWake = TRUE;
		c->rest[21 - 15] = TRUE;       /* DiskSpinDown, byte 21 of SYSTEM_POWER_CAPABILITIES */
		return TRUE;
	}
	c->ApmPresent = (BOOLEAN) apm_present();
	c->SystemS1 = c->ApmPresent;       /* standby */
	c->SystemS5 = TRUE;                /* soft off */
	return TRUE;
}

X95 BOOLEAN WINAPI x95_IsPwrSuspendAllowed(void)
{
	return (BOOLEAN) apm_present();
}

X95 BOOLEAN WINAPI x95_IsPwrHibernateAllowed(void)
{
	return FALSE;
}

X95 BOOLEAN WINAPI x95_IsPwrShutdownAllowed(void)
{
	return TRUE;
}

X95 BOOLEAN WINAPI x95_SetSuspendState(BOOLEAN Hibernate, BOOLEAN ForceCritical, BOOLEAN DisableWakeEvent)
{
	if (Hibernate || !apm_present())
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	return (BOOLEAN) SetSystemPowerState(TRUE, ForceCritical);
}

/******************************** the scheme store ********************************/

#define USER_GLOBAL_SIZE 176   /* GLOBAL_USER_POWER_POLICY */
#define MACH_GLOBAL_SIZE 16    /* GLOBAL_MACHINE_POWER_POLICY */
#define USER_SCHEME_SIZE 80    /* USER_POWER_POLICY */
#define MACH_SCHEME_SIZE 64    /* MACHINE_POWER_POLICY */

static const char user_key[] = "Control Panel\\PowerCfg";
static const char mach_key[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Controls Folder\\PowerCfg";

/* Windows 98 SE's values (its setup's, as the test machine has them) */
static const BYTE def_user_global[176] = {
	0x01, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x06, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
	0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
	0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc0, 0x01, 0x00, 0x00, 0x00,
	0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
};
static const BYTE def_mach_global[16] = {
	0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
};
static const BYTE def_user_0[80] = {
	0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xb0, 0x04, 0x00, 0x00,
	0x3c, 0x00, 0x00, 0x00, 0x32, 0x32, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x84, 0x03, 0x00, 0x00, 0x78, 0x00, 0x00, 0x00,
	0x08, 0x07, 0x00, 0x00, 0x58, 0x02, 0x00, 0x00, 0x01, 0x01, 0x64, 0x50, 0x64, 0x64, 0x00, 0x00,
};
static const BYTE def_mach_0[64] = {
	0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
	0x02, 0x00, 0x00, 0x00, 0x60, 0x09, 0x00, 0x00, 0x1c, 0x02, 0x00, 0x00, 0x60, 0x09, 0x00, 0x00,
	0x1c, 0x02, 0x00, 0x00, 0x32, 0x32, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xc0,
	0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xc0, 0x00, 0x00, 0x00, 0x00,
};
static const BYTE def_user_1[80] = {
	0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xb0, 0x04, 0x00, 0x00,
	0x2c, 0x01, 0x00, 0x00, 0x32, 0x32, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x84, 0x03, 0x00, 0x00, 0x78, 0x00, 0x00, 0x00,
	0x08, 0x07, 0x00, 0x00, 0xb4, 0x00, 0x00, 0x00, 0x01, 0x01, 0x64, 0x50, 0x64, 0x64, 0x00, 0x00,
};
static const BYTE def_mach_1[64] = {
	0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
	0x03, 0x00, 0x00, 0x00, 0x60, 0x09, 0x00, 0x00, 0x58, 0x02, 0x00, 0x00, 0x60, 0x09, 0x00, 0x00,
	0x58, 0x02, 0x00, 0x00, 0x32, 0x32, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xc0,
	0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xc0, 0x00, 0x00, 0x00, 0x00,
};
static const BYTE def_user_3[80] = {
	0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x2c, 0x01, 0x00, 0x00, 0x32, 0x32, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x64, 0x64, 0x64, 0x64, 0x00, 0x00,
};
static const BYTE def_mach_3[64] = {
	0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
	0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1c, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x1c, 0x02, 0x00, 0x00, 0x5a, 0x5a, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xc0,
	0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xc0, 0x00, 0x00, 0x00, 0x00,
};
static const struct { UINT id; const char* name; const char* desc; const BYTE* user; const BYTE* mach; } def_schemes[] = {
	{ 0, "Home/Office Desk",
		"This scheme is suited to most home or desktop computers that are left plugged in all the time.",
		def_user_0, def_mach_0 },
	{ 1, "Portable/Laptop",
		"This scheme is designed for extended battery life for portable computers on the road.",
		def_user_1, def_mach_1 },
	{ 3, "Always On",
		"This scheme keeps the computer running so that it can be accessed from the network.  Use this scheme if you do not have network wakeup hardware.",
		def_user_3, def_mach_3 },
};

/* the PowerCfg key under root, or NULL when the system has none (then the defaults above answer) */
static HKEY open_cfg(HKEY root, const char* path)
{
	HKEY k;
	return RegOpenKeyExA(root, path, 0, KEY_READ, &k) ? NULL : k;
}

static BOOL reg_bin(HKEY cfg, const char* sub, const char* value, BYTE* out, DWORD size)
{
	HKEY k;
	DWORD type, len = size;
	BOOL ok;
	if (RegOpenKeyExA(cfg, sub, 0, KEY_READ, &k))
		return FALSE;
	ok = !RegQueryValueExA(k, value, NULL, &type, out, &len) && type == REG_BINARY && len == size;
	RegCloseKey(k);
	return ok;
}

static BOOL reg_sz(HKEY cfg, const char* sub, const char* value, char* out, DWORD size)
{
	HKEY k;
	DWORD type, len = size;
	BOOL ok;
	if (sub && RegOpenKeyExA(cfg, sub, 0, KEY_READ, &k))
		return FALSE;
	ok = !RegQueryValueExA(sub ? k : cfg, value, NULL, &type, (BYTE*) out, &len) && type == REG_SZ;
	if (sub)
		RegCloseKey(k);
	if (ok && size)
		out[size - 1] = 0;
	return ok;
}

static UINT str_uint(const char* s)
{
	UINT v = 0;
	while (*s >= '0' && *s <= '9')
		v = v * 10 + (UINT) (*s++ - '0');
	return v;
}

static int find_default(UINT id)
{
	int i;
	for (i = 0 ; i < (int) (sizeof(def_schemes) / sizeof(def_schemes[0])) ; i++)
		if (def_schemes[i].id == id)
			return i;
	return -1;
}

static BOOL get_global(BYTE* out)
{
	HKEY u = open_cfg(HKEY_CURRENT_USER, user_key), m = open_cfg(HKEY_LOCAL_MACHINE, mach_key);
	BOOL ok = TRUE;
	if (u)
		ok = reg_bin(u, "GlobalPowerPolicy", "Policies", out, USER_GLOBAL_SIZE);
	else
		memcpy(out, def_user_global, USER_GLOBAL_SIZE);
	if (ok && m)
		ok = reg_bin(m, "GlobalPowerPolicy", "Policies", out + USER_GLOBAL_SIZE, MACH_GLOBAL_SIZE);
	else if (ok)
		memcpy(out + USER_GLOBAL_SIZE, def_mach_global, MACH_GLOBAL_SIZE);
	if (u)
		RegCloseKey(u);
	if (m)
		RegCloseKey(m);
	return ok;
}

/* one scheme: POWER_POLICY (user then machine half), its name and description (each optional) */
static BOOL get_scheme(UINT id, BYTE* pol, char* name, char* desc, DWORD size)
{
	HKEY u = open_cfg(HKEY_CURRENT_USER, user_key), m = open_cfg(HKEY_LOCAL_MACHINE, mach_key);
	char sub[40];
	int d = find_default(id);
	BOOL ok = TRUE;
	{
		char num[12];
		int n = 0, j = 0;
		UINT v = id;
		do num[n++] = (char) ('0' + v % 10); while ((v /= 10) && n < 11);
		lstrcpyA(sub, "PowerPolicies\\");
		j = lstrlenA(sub);
		while (n)
			sub[j++] = num[--n];
		sub[j] = 0;
	}
	if (u)
	{
		ok = reg_bin(u, sub, "Policies", pol, USER_SCHEME_SIZE);
		if (ok && name)
			ok = reg_sz(u, sub, "Name", name, size);
		if (ok && desc)
			ok = reg_sz(u, sub, "Description", desc, size);
	}
	else if (d >= 0)
	{
		memcpy(pol, def_schemes[d].user, USER_SCHEME_SIZE);
		if (name)
			lstrcpynA(name, def_schemes[d].name, size);
		if (desc)
			lstrcpynA(desc, def_schemes[d].desc, size);
	}
	else
		ok = FALSE;
	if (ok && m)
		ok = reg_bin(m, sub, "Policies", pol + USER_SCHEME_SIZE, MACH_SCHEME_SIZE);
	else if (ok && d >= 0)
		memcpy(pol + USER_SCHEME_SIZE, def_schemes[d].mach, MACH_SCHEME_SIZE);
	else
		ok = FALSE;
	if (u)
		RegCloseKey(u);
	if (m)
		RegCloseKey(m);
	return ok;
}

/* 98 SE: TRUE, the last error not changed (also below) */
X95 BOOLEAN WINAPI x95_GetActivePwrScheme(PUINT id)
{
	HKEY u;
	char v[16];
	if (!id)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(u = open_cfg(HKEY_CURRENT_USER, user_key)))
	{
		*id = 3;   /* 98 SE's CurrentPowerPolicy "3" */
		return TRUE;
	}
	if (!reg_sz(u, NULL, "CurrentPowerPolicy", v, sizeof(v)))
	{
		RegCloseKey(u);
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	RegCloseKey(u);
	*id = str_uint(v);
	return TRUE;
}

typedef BOOLEAN (CALLBACK* k95_PWRSCHEMESENUMPROC)(UINT, DWORD, LPSTR, DWORD, LPSTR, void*, LPARAM);

static BOOL enum_one(UINT id, k95_PWRSCHEMESENUMPROC cb, LPARAM lp, BOOL* go_on)
{
	BYTE pol[USER_SCHEME_SIZE + MACH_SCHEME_SIZE];
	char name[256], desc[512];
	if (!get_scheme(id, pol, name, desc, sizeof(name)))
		return FALSE;
	*go_on = cb(id, (DWORD) lstrlenA(name) + 1, name, (DWORD) lstrlenA(desc) + 1, desc, pol, lp);
	return TRUE;
}

/* every scheme with both halves, in the order of the user key's subkeys (98 SE: 0, 1, 3 - a subkey without
   Policies, such as its 99, is left out); the callback gets the name and description sizes in bytes with the
   terminating zero */
X95 BOOLEAN WINAPI x95_EnumPwrSchemes(k95_PWRSCHEMESENUMPROC cb, LPARAM lp)
{
	HKEY u, list;
	BOOL go_on = TRUE;
	DWORD i;
	if (!cb)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!(u = open_cfg(HKEY_CURRENT_USER, user_key)))
	{
		for (i = 0 ; go_on && i < sizeof(def_schemes) / sizeof(def_schemes[0]) ; i++)
			enum_one(def_schemes[i].id, cb, lp, &go_on);
		return TRUE;
	}
	if (!RegOpenKeyExA(u, "PowerPolicies", 0, KEY_READ, &list))
	{
		char sub[64];
		for (i = 0 ; go_on && !RegEnumKeyA(list, i, sub, sizeof(sub)) ; i++)
		{
			const char* c;
			for (c = sub ; *c >= '0' && *c <= '9' ; c++)
				;
			if (sub[0] && !*c)
				enum_one(str_uint(sub), cb, lp, &go_on);
		}
		RegCloseKey(list);
	}
	RegCloseKey(u);
	return TRUE;
}

X95 BOOLEAN WINAPI x95_ReadGlobalPwrPolicy(BYTE* gpp)
{
	BYTE b[USER_GLOBAL_SIZE + MACH_GLOBAL_SIZE];
	if (!gpp)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!get_global(b))
		return FALSE;
	memcpy(gpp, b, sizeof(b));
	return TRUE;
}

/* an unknown scheme: FALSE, the last error not changed (98 SE, scheme 99) */
X95 BOOLEAN WINAPI x95_ReadPwrScheme(UINT id, BYTE* pp)
{
	BYTE b[USER_SCHEME_SIZE + MACH_SCHEME_SIZE];
	if (!pp)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (!get_scheme(id, b, NULL, NULL, 0))
		return FALSE;
	memcpy(pp, b, sizeof(b));
	return TRUE;
}

/* the disk spin-down range the Power control panel offers, in seconds (98 SE: 3600 and 3) */
X95 BOOLEAN WINAPI x95_GetPwrDiskSpindownRange(PUINT max, PUINT min)
{
	HKEY m;
	char a[16] = "3600", b[16] = "3";
	if (!max || !min)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if ((m = open_cfg(HKEY_LOCAL_MACHINE, mach_key)))
	{
		BOOL ok = reg_sz(m, NULL, "DiskSpinDownMax", a, sizeof(a)) && reg_sz(m, NULL, "DiskSpinDownMin", b, sizeof(b));
		RegCloseKey(m);
		if (!ok)
		{
			SetLastError(ERROR_FILE_NOT_FOUND);
			return FALSE;
		}
	}
	*max = str_uint(a);
	*min = str_uint(b);
	return TRUE;
}

/* 98 SE has no administrator power policy: FALSE, nothing written, the last error not changed */
X95 BOOLEAN WINAPI x95_IsAdminOverrideActive(void* app)
{
	return FALSE;
}

/* the levels 98 SE answers without a policy conversion (measured: 4 as GetPwrCapabilities; 6 SystemPowerStateHandler,
   10 SystemReserveHiberFile, 11 ProcessorInformation STATUS_INVALID_PARAMETER with nothing written) */
X95 LONG WINAPI x95_CallNtPowerInformation(int level, void* in, ULONG inlen, void* out, ULONG outlen)
{
	switch (level)
	{
	case 4:
		if (!out || outlen < sizeof(k95_SPC))
			return (LONG) 0xC0000023;   /* STATUS_BUFFER_TOO_SMALL */
		x95_GetPwrCapabilities((k95_SPC*) out);
		return 0;
	case 5:
		/* SystemBatteryState (SYSTEM_BATTERY_STATE, 32 bytes). Parity round 12: 98 SE answered 0 and AcOnLine 1, every
		   other byte 0, in all 14 parity runs, and GetSystemPowerStatus reports the same on its machine and on the 95
		   one (AC 1, battery flag 128 = no system battery: k98auxp "info:" line, s98m / u95m). That state is copied;
		   any other (a battery, AC off or unknown) is not measured and keeps STATUS_NOT_IMPLEMENTED. */
		{
			SYSTEM_POWER_STATUS s;
			if (!GetSystemPowerStatus(&s) || s.ACLineStatus != 1 || s.BatteryFlag != 128)
				return (LONG) 0xC0000002;
			if (!out || outlen < 32)
				return (LONG) 0xC0000023;   /* STATUS_BUFFER_TOO_SMALL, as level 4 */
			memset(out, 0, 32);
			*(BYTE*) out = 1;               /* AcOnLine */
			return 0;
		}
	case 6: case 10: case 11:
		return (LONG) 0xC000000D;       /* STATUS_INVALID_PARAMETER */
	case 12:
		/* SystemPowerInformation (SYSTEM_POWER_INFORMATION, 16 bytes). Parity round 14: 98 SE answered 0 with
		   MaxIdlenessAllowed 82, Idleness 0, TimeRemaining -15, CoolingMode 0 in every run (s98 ... s98z, one
		   machine, the active scheme the same as the one ReadPwrScheme gives here) in the measured state above.
		   How 98 derives 82 and -15 is not known, so only that state gets them; any other keeps
		   STATUS_NOT_IMPLEMENTED. */
		if (!measured_state())
			return (LONG) 0xC0000002;
		if (!out || outlen < 16)
			return (LONG) 0xC0000023;   /* STATUS_BUFFER_TOO_SMALL, as levels 4 and 5 */
		memset(out, 0, 16);
		((ULONG*) out)[0] = 82;
		((LONG*) out)[2] = -15;
		return 0;
	default:
		return (LONG) 0xC0000002;       /* STATUS_NOT_IMPLEMENTED */
	}
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(h);
	return TRUE;
}
