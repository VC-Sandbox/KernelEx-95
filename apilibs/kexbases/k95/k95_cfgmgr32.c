/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  CFGMGR32 functions for Windows 95 (see k95.h). Windows 95 has no CFGMGR32.DLL; KernelEx-95 serves its own
 *  (aux95/cfgmgr32) while none is installed. A Microsoft update installs CFGMGR32 4.10.1422 on some 95 machines
 *  (the parity test machine has it): its plain A functions are real (CONFIGMG), but every _Ex and W form is a stub
 *  that returns 2Ch, and CM_Reset_Children_Marks leaves the last error alone where Windows 98 SE's sets it to 0
 *  (verify/k98auxp.c: s98r8 against u95l). For programs KernelEx runs the _Ex forms below take the place of those
 *  stubs (table kind 'u', tools/k95gen.py OPTIONAL_OWN: only while such a copy is installed) and answer as aux95's
 *  copy - and so Windows 98 SE as far as measured - does: the machine handle is ignored and the plain function of
 *  the installed DLL answers, except CM_Reset_Children_Marks_Ex and CM_Remove_Unmarked_Children_Ex, which give
 *  CR_CALL_NOT_IMPLEMENTED for a machine handle with the last error untouched and set it to 0 otherwise (measured on
 *  98 SE). The W forms stay the installed copy's stubs. Native Windows 95 programs keep the installed DLL as it is.
 */

#include "k95.h"

#define CR_CALL_NOT_IMPLEMENTED 0x34

/* the installed CFGMGR32's own export (the caller imports CFGMGR32, so it is loaded); NULL when it has none */
static FARPROC cm_proc(const char* name)
{
	HMODULE m = GetModuleHandleA("CFGMGR32.DLL");
	return m ? GetProcAddress(m, name) : NULL;
}

typedef DWORD (WINAPI* cm_marks_t)(DWORD, ULONG);

/* Windows 98 SE: CR_INVALID_FLAG / CR_INVALID_DEVNODE / CR_SUCCESS, each with the last error set to 0 */
static DWORD cm_marks(const char* name, DWORD dn, ULONG flags)
{
	cm_marks_t f = (cm_marks_t) cm_proc(name);
	DWORD cr;
	if (!f)
		return CR_CALL_NOT_IMPLEMENTED;
	cr = f(dn, flags);
	SetLastError(0);
	return cr;
}

/* 'o': CFGMGR32 4.10.1422's leaves the last error untouched */
K95API("CFGMGR32", DWORD, CM_Reset_Children_Marks, 8, (DWORD dnDevInst, ULONG ulFlags))
{
	return cm_marks("CM_Reset_Children_Marks", dnDevInst, ulFlags);
}

K95API("CFGMGR32", DWORD, CM_Reset_Children_Marks_Ex, 12, (DWORD dnDevInst, ULONG ulFlags, HANDLE hMachine))
{
	return hMachine ? CR_CALL_NOT_IMPLEMENTED : cm_marks("CM_Reset_Children_Marks", dnDevInst, ulFlags);
}

K95API("CFGMGR32", DWORD, CM_Remove_Unmarked_Children_Ex, 12, (DWORD dnDevInst, ULONG ulFlags, HANDLE hMachine))
{
	return hMachine ? CR_CALL_NOT_IMPLEMENTED : cm_marks("CM_Remove_Unmarked_Children", dnDevInst, ulFlags);
}

/* the other _Ex forms: the plain function, the machine handle ignored (as aux95's copy) */
#define CM_PLAIN(name, type, args) \
	type plain = (type) cm_proc(name); \
	if (!plain) \
		return CR_CALL_NOT_IMPLEMENTED; \
	return plain args

typedef DWORD (WINAPI* cm_locate_t)(DWORD*, LPCSTR, ULONG);
typedef DWORD (WINAPI* cm_rel_t)(DWORD*, DWORD, ULONG);
typedef DWORD (WINAPI* cm_ulong_t)(ULONG*, DWORD, ULONG);
typedef DWORD (WINAPI* cm_id_t)(DWORD, char*, ULONG, ULONG);
typedef DWORD (WINAPI* cm_status_t)(ULONG*, ULONG*, DWORD, ULONG);
typedef DWORD (WINAPI* cm_prop_t)(DWORD, ULONG, ULONG*, void*, ULONG*, ULONG);
typedef DWORD (WINAPI* cm_listsize_t)(ULONG*, LPCSTR, ULONG);
typedef DWORD (WINAPI* cm_list_t)(LPCSTR, char*, ULONG, ULONG);
typedef DWORD (WINAPI* cm_key_t)(DWORD, REGSAM, ULONG, DWORD, HKEY*, ULONG);

K95API("CFGMGR32", DWORD, CM_Locate_DevNode_ExA, 16, (DWORD* pdn, LPCSTR id, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Locate_DevNodeA", cm_locate_t, (pdn, id, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Child_Ex, 16, (DWORD* pdn, DWORD dn, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_Child", cm_rel_t, (pdn, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Sibling_Ex, 16, (DWORD* pdn, DWORD dn, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_Sibling", cm_rel_t, (pdn, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Parent_Ex, 16, (DWORD* pdn, DWORD dn, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_Parent", cm_rel_t, (pdn, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Depth_Ex, 16, (ULONG* depth, DWORD dn, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_Depth", cm_ulong_t, (depth, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_Size_Ex, 16, (ULONG* len, DWORD dn, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_Device_ID_Size", cm_ulong_t, (len, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_ExA, 20, (DWORD dn, char* buf, ULONG len, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_Device_IDA", cm_id_t, (dn, buf, len, f));
}

K95API("CFGMGR32", DWORD, CM_Get_DevNode_Status_Ex, 20, (ULONG* status, ULONG* problem, DWORD dn, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_DevNode_Status", cm_status_t, (status, problem, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_DevNode_Registry_Property_ExA, 28, (DWORD dn, ULONG prop, ULONG* type, void* buf,
		ULONG* len, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_DevNode_Registry_PropertyA", cm_prop_t,
			(dn, prop, type, buf, len, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_List_Size_ExA, 16, (ULONG* len, LPCSTR filter, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_Device_ID_List_SizeA", cm_listsize_t, (len, filter, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_List_ExA, 20, (LPCSTR filter, char* buf, ULONG len, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Get_Device_ID_ListA", cm_list_t, (filter, buf, len, f));
}

K95API("CFGMGR32", DWORD, CM_Open_DevNode_Key_Ex, 28, (DWORD dn, REGSAM sam, ULONG profile, DWORD disposition,
		HKEY* key, ULONG f, HANDLE m))
{
	CM_PLAIN("CM_Open_DevNode_Key", cm_key_t,
			(dn, sam, profile, disposition, key, f));
}

/* CM_Get_Version returns the Configuration Manager version in AX (a WORD) */
K95API("CFGMGR32", DWORD, CM_Get_Version_Ex, 4, (HANDLE m))
{
	DWORD (WINAPI* f)(void) = (DWORD (WINAPI*)(void)) cm_proc("CM_Get_Version");
	return f ? (WORD) f() : 0;
}
