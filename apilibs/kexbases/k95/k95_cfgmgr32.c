/*
 *  KernelEx - Windows 95 port (GPL v2)
 *
 *  CFGMGR32 functions for Windows 95 (see k95.h). Windows 95 has no CFGMGR32.DLL; KernelEx-95 serves its own
 *  (aux95/cfgmgr32) while none is installed. A Microsoft update installs CFGMGR32 4.10.1422 on some 95 machines
 *  (the parity test machine has it): its plain A functions are real (CONFIGMG), but every _Ex and W form is a stub
 *  that returns 2Ch, and CM_Reset_Children_Marks and CM_Get_Child leave the last error alone where Windows 98 SE's
 *  set it to 0
 *  (verify/k98auxp.c: s98r8 against u95l). For programs KernelEx runs the functions below take the place of those
 *  stubs (table kind 'u', tools/k95gen.py OPTIONAL_OWN: only while such a copy is installed) and answer as Windows 98
 *  SE's CFGMGR32 does. Its code shows (read from the file, nothing copied) that every _Ex form it has is "machine
 *  handle ? CR_CALL_NOT_IMPLEMENTED (last error untouched) : the plain function", and that its W forms and
 *  CM_Connect_MachineA/W/CM_Disconnect_Machine only return CR_CALL_NOT_IMPLEMENTED; measured on 98 SE:
 *  CM_Reset_Children_Marks(_Ex) and CM_Remove_Unmarked_Children(_Ex) (machine case included) and CM_Get_Version_Ex.
 *  The plain functions are the installed DLL's own (CONFIGMG). Native Windows 95 programs keep the installed DLL as
 *  it is, and with aux95's own copy none of the 'u' entries is used.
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

/* the other _Ex forms: CR_CALL_NOT_IMPLEMENTED for a machine handle (the last error untouched), else the installed
 * DLL's plain function (Windows 98 SE's CFGMGR32) */
#define CM_EX(machine, name, type, args) \
	type plain = (machine) ? NULL : (type) cm_proc(name); \
	if (!plain) \
		return CR_CALL_NOT_IMPLEMENTED; \
	return plain args

typedef DWORD (WINAPI* cm_locate_t)(DWORD*, LPCSTR, ULONG);
typedef DWORD (WINAPI* cm_ulong_t)(ULONG*, DWORD, ULONG);
typedef DWORD (WINAPI* cm_id_t)(DWORD, char*, ULONG, ULONG);
typedef DWORD (WINAPI* cm_status_t)(ULONG*, ULONG*, DWORD, ULONG);
typedef DWORD (WINAPI* cm_prop_t)(DWORD, ULONG, ULONG*, void*, ULONG*, ULONG);
typedef DWORD (WINAPI* cm_listsize_t)(ULONG*, LPCSTR, ULONG);
typedef DWORD (WINAPI* cm_list_t)(LPCSTR, char*, ULONG, ULONG);
typedef DWORD (WINAPI* cm_key_t)(DWORD, REGSAM, ULONG, DWORD, HKEY*, ULONG);
typedef DWORD (WINAPI* cm_d1_t)(DWORD);
typedef DWORD (WINAPI* cm_d2_t)(DWORD, DWORD);
typedef DWORD (WINAPI* cm_d3_t)(DWORD, DWORD, DWORD);
typedef DWORD (WINAPI* cm_d4_t)(DWORD, DWORD, DWORD, DWORD);
typedef DWORD (WINAPI* cm_d5_t)(DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD (WINAPI* cm_d6_t)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);

K95API("CFGMGR32", DWORD, CM_Locate_DevNode_ExA, 16, (DWORD* pdn, LPCSTR id, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Locate_DevNodeA", cm_locate_t, (pdn, id, f));
}

/* parity round 12 (k98auxp "r11: CM_Get_Child_Ex(no machine)", the root devnode): 98 SE answers CR_SUCCESS with the
 * last error 0 (s98m), 4.10.1422's plain CM_Get_Child leaves it untouched (u95m). 98's _Ex form only calls its plain
 * function (no SetLastError import in 98's CFGMGR32), so the 0 is the plain function's, as for the marks functions
 * above. Parity round 14 (k98auxp "r12:" lines, s98z against u95z): 98 SE's plain CM_Get_Child sets the last error to
 * 0 for every measured outcome - CR_SUCCESS (root), CR_NO_SUCH_DEVNODE (a devnode without children),
 * CR_INVALID_DEVNODE (a bad handle) and CR_INVALID_FLAG (flags 0x80) - and so does the _Ex form without a machine
 * handle (leaf, bad devnode); 4.10.1422 leaves it untouched in all of them. Both now set it to 0 after the
 * installed DLL's answer; with a machine handle the last error stays untouched (CR_CALL_NOT_IMPLEMENTED, measured). */
typedef DWORD (WINAPI* cm_rel_t)(DWORD*, DWORD, ULONG);

static DWORD cm_child(DWORD* pdn, DWORD dn, ULONG f)
{
	cm_rel_t plain = (cm_rel_t) cm_proc("CM_Get_Child");
	DWORD cr;
	if (!plain)
		return CR_CALL_NOT_IMPLEMENTED;
	cr = plain(pdn, dn, f);
	SetLastError(0);
	return cr;
}

/* 'o': CFGMGR32 4.10.1422's leaves the last error untouched */
K95API("CFGMGR32", DWORD, CM_Get_Child, 12, (DWORD* pdn, DWORD dn, ULONG f))
{
	return cm_child(pdn, dn, f);
}

K95API("CFGMGR32", DWORD, CM_Get_Child_Ex, 16, (DWORD* pdn, DWORD dn, ULONG f, HANDLE m))
{
	return m ? CR_CALL_NOT_IMPLEMENTED : cm_child(pdn, dn, f);
}

K95API("CFGMGR32", DWORD, CM_Get_Sibling_Ex, 16, (DWORD* pdn, DWORD dn, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_Sibling", cm_rel_t, (pdn, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Parent_Ex, 16, (DWORD* pdn, DWORD dn, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_Parent", cm_rel_t, (pdn, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Depth_Ex, 16, (ULONG* depth, DWORD dn, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_Depth", cm_ulong_t, (depth, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_Size_Ex, 16, (ULONG* len, DWORD dn, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_Device_ID_Size", cm_ulong_t, (len, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_ExA, 20, (DWORD dn, char* buf, ULONG len, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_Device_IDA", cm_id_t, (dn, buf, len, f));
}

K95API("CFGMGR32", DWORD, CM_Get_DevNode_Status_Ex, 20, (ULONG* status, ULONG* problem, DWORD dn, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_DevNode_Status", cm_status_t, (status, problem, dn, f));
}

K95API("CFGMGR32", DWORD, CM_Get_DevNode_Registry_Property_ExA, 28, (DWORD dn, ULONG prop, ULONG* type, void* buf,
		ULONG* len, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_DevNode_Registry_PropertyA", cm_prop_t,
			(dn, prop, type, buf, len, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_List_Size_ExA, 16, (ULONG* len, LPCSTR filter, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_Device_ID_List_SizeA", cm_listsize_t, (len, filter, f));
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_List_ExA, 20, (LPCSTR filter, char* buf, ULONG len, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Get_Device_ID_ListA", cm_list_t, (filter, buf, len, f));
}

K95API("CFGMGR32", DWORD, CM_Open_DevNode_Key_Ex, 28, (DWORD dn, REGSAM sam, ULONG profile, DWORD disposition,
		HKEY* key, ULONG f, HANDLE m))
{
	CM_EX(m, "CM_Open_DevNode_Key", cm_key_t,
			(dn, sam, profile, disposition, key, f));
}

/* CM_Get_Version returns the Configuration Manager version in AX (a WORD); 98 SE: AX = CR_CALL_NOT_IMPLEMENTED for a
 * machine handle */
K95API("CFGMGR32", DWORD, CM_Get_Version_Ex, 4, (HANDLE m))
{
	DWORD (WINAPI* f)(void);
	if (m)
		return CR_CALL_NOT_IMPLEMENTED;
	f = (DWORD (WINAPI*)(void)) cm_proc("CM_Get_Version");
	return f ? (WORD) f() : 0;
}

/* the other _Ex forms Windows 98 SE's CFGMGR32 has as "machine handle ? CR_CALL_NOT_IMPLEMENTED : the plain function"
 * and CFGMGR32 4.10.1422 only as 2Ch stubs (argument bytes as on both; the arguments are passed through as they are) */
K95API("CFGMGR32", DWORD, CM_Add_Empty_Log_Conf_Ex, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Add_Empty_Log_Conf", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Add_ID_ExA, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Add_IDA", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Add_Res_Des_Ex, 28, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, HANDLE m))
{
	CM_EX(m, "CM_Add_Res_Des", cm_d6_t, (a0, a1, a2, a3, a4, a5));
}

K95API("CFGMGR32", DWORD, CM_Create_DevNode_ExA, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Create_DevNodeA", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Delete_Class_Key_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Delete_Class_Key", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Delete_DevNode_Key_Ex, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Delete_DevNode_Key", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Detect_Resource_Conflict_Ex, 28, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, HANDLE m))
{
	CM_EX(m, "CM_Detect_Resource_Conflict", cm_d6_t, (a0, a1, a2, a3, a4, a5));
}

K95API("CFGMGR32", DWORD, CM_Disable_DevNode_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Disable_DevNode", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Enable_DevNode_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Enable_DevNode", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Enumerate_Classes_Ex, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Enumerate_Classes", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Enumerate_Enumerators_ExA, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Enumerate_EnumeratorsA", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Free_Log_Conf_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Free_Log_Conf", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Free_Res_Des_Ex, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Free_Res_Des", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Get_Class_Key_Name_ExA, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Get_Class_Key_NameA", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Get_Class_Name_ExA, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Get_Class_NameA", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Get_First_Log_Conf_Ex, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Get_First_Log_Conf", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Get_Global_State_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Get_Global_State", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Get_HW_Prof_Flags_ExA, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Get_HW_Prof_FlagsA", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Get_Hardware_Profile_Info_ExA, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Get_Hardware_Profile_InfoA", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Get_Next_Log_Conf_Ex, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Get_Next_Log_Conf", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Get_Next_Res_Des_Ex, 24, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, HANDLE m))
{
	CM_EX(m, "CM_Get_Next_Res_Des", cm_d5_t, (a0, a1, a2, a3, a4));
}

K95API("CFGMGR32", DWORD, CM_Get_Res_Des_Data_Ex, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Get_Res_Des_Data", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Get_Res_Des_Data_Size_Ex, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Get_Res_Des_Data_Size", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Modify_Res_Des_Ex, 28, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, HANDLE m))
{
	CM_EX(m, "CM_Modify_Res_Des", cm_d6_t, (a0, a1, a2, a3, a4, a5));
}

K95API("CFGMGR32", DWORD, CM_Move_DevNode_Ex, 16, (DWORD a0, DWORD a1, DWORD a2, HANDLE m))
{
	CM_EX(m, "CM_Move_DevNode", cm_d3_t, (a0, a1, a2));
}

K95API("CFGMGR32", DWORD, CM_Open_Class_Key_ExA, 28, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, HANDLE m))
{
	CM_EX(m, "CM_Open_Class_KeyA", cm_d6_t, (a0, a1, a2, a3, a4, a5));
}

K95API("CFGMGR32", DWORD, CM_Query_Arbitrator_Free_Data_Ex, 24, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, HANDLE m))
{
	CM_EX(m, "CM_Query_Arbitrator_Free_Data", cm_d5_t, (a0, a1, a2, a3, a4));
}

K95API("CFGMGR32", DWORD, CM_Query_Arbitrator_Free_Size_Ex, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Query_Arbitrator_Free_Size", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Query_Remove_SubTree_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Query_Remove_SubTree", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Reenumerate_DevNode_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Reenumerate_DevNode", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Register_Device_Driver_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Register_Device_Driver", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Remove_SubTree_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Remove_SubTree", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Run_Detection_Ex, 8, (DWORD a0, HANDLE m))
{
	CM_EX(m, "CM_Run_Detection", cm_d1_t, (a0));
}

K95API("CFGMGR32", DWORD, CM_Set_DevNode_Registry_Property_ExA, 24, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, HANDLE m))
{
	CM_EX(m, "CM_Set_DevNode_Registry_PropertyA", cm_d5_t, (a0, a1, a2, a3, a4));
}

K95API("CFGMGR32", DWORD, CM_Set_HW_Prof_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Set_HW_Prof", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Set_HW_Prof_Flags_ExA, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, HANDLE m))
{
	CM_EX(m, "CM_Set_HW_Prof_FlagsA", cm_d4_t, (a0, a1, a2, a3));
}

K95API("CFGMGR32", DWORD, CM_Setup_DevNode_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Setup_DevNode", cm_d2_t, (a0, a1));
}

K95API("CFGMGR32", DWORD, CM_Uninstall_DevNode_Ex, 12, (DWORD a0, DWORD a1, HANDLE m))
{
	CM_EX(m, "CM_Uninstall_DevNode", cm_d2_t, (a0, a1));
}

/* Windows 98 SE's CFGMGR32 has these only as "mov eax,34h / ret N" (CR_CALL_NOT_IMPLEMENTED, the last error
 * untouched: its W forms and remote machines), CFGMGR32 4.10.1422 as "mov eax,2Ch / ret N" with the same N */
K95API("CFGMGR32", DWORD, CM_Add_IDW, 12, (DWORD a0, DWORD a1, DWORD a2))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Add_ID_ExW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Connect_MachineA, 8, (DWORD a0, DWORD a1))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Connect_MachineW, 8, (DWORD a0, DWORD a1))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Create_DevNodeW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Create_DevNode_ExW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Disconnect_Machine, 4, (DWORD a0))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Enumerate_EnumeratorsW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Enumerate_Enumerators_ExW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Class_Key_NameW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Class_Key_Name_ExW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Class_NameW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Class_Name_ExW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_DevNode_Registry_PropertyW, 24, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_DevNode_Registry_Property_ExW, 28, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD a6))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Device_IDW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_ExW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_ListW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_List_ExW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_List_SizeW, 12, (DWORD a0, DWORD a1, DWORD a2))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Device_ID_List_Size_ExW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_HW_Prof_FlagsW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_HW_Prof_Flags_ExW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Hardware_Profile_InfoW, 12, (DWORD a0, DWORD a1, DWORD a2))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Get_Hardware_Profile_Info_ExW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Locate_DevNodeW, 12, (DWORD a0, DWORD a1, DWORD a2))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Locate_DevNode_ExW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Open_Class_KeyW, 24, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Open_Class_Key_ExW, 28, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5, DWORD a6))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Set_DevNode_Registry_PropertyW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Set_DevNode_Registry_Property_ExW, 24, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Set_HW_Prof_FlagsW, 16, (DWORD a0, DWORD a1, DWORD a2, DWORD a3))
{
	return CR_CALL_NOT_IMPLEMENTED;
}

K95API("CFGMGR32", DWORD, CM_Set_HW_Prof_Flags_ExW, 20, (DWORD a0, DWORD a1, DWORD a2, DWORD a3, DWORD a4))
{
	return CR_CALL_NOT_IMPLEMENTED;
}
