/*
 *  k98ccw - do the common controls answer their W (Unicode) messages? (GPL v2). Creates a list view, tree view,
 *  header, tab control, status bar, toolbar, tooltip and ComboBoxEx with the installed COMCTL32, sets text with the
 *  W messages and reads it back with W and A.
 *  Measured on 98 SE (COMCTL32 5.80): every W message works.
 *  Windows 95's COMCTL32 4.70 answers none of them (0, nothing inserted) for the list view, tree view, header, tab
 *  control, status bar, toolbar and tooltip; Unicode programs that drive these controls need Microsoft's COMCTL32
 *  update or Internet Explorer 5 on 95. KernelEx-95 does not translate them.
 *  Build: i686-w64-mingw32-gcc -O2 -march=i586 -mno-sse -Wl,--subsystem,console:4.0 -o k98ccw.exe k98ccw.c
 *         -lcomctl32
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
static HWND mk(const char* cls, DWORD style) { return CreateWindowExA(0, cls, "", WS_POPUP | style, 0, 0, 300, 200, NULL, NULL, GetModuleHandleA(NULL), NULL); }
#define P(fmt, ...) printf(fmt "\n", __VA_ARGS__)
int main(void)
{
	INITCOMMONCONTROLSEX ic = { sizeof(ic), 0x3FFF }; HWND h; LRESULT r; WCHAR wb[64]; char ab[64];
	InitCommonControls();
	{ BOOL (WINAPI *icx)(INITCOMMONCONTROLSEX*) = (void*) GetProcAddress(GetModuleHandleA("COMCTL32.DLL"), "InitCommonControlsEx"); if (icx) icx(&ic); }
	/* list view */
	h = mk(WC_LISTVIEWA, LVS_REPORT);
	{ LVCOLUMNW c = { LVCF_TEXT | LVCF_WIDTH, 0, 100, L"ColW" }; r = SendMessageW(h, LVM_INSERTCOLUMNW, 0, (LPARAM) &c); P("LVM_INSERTCOLUMNW %ld", (long) r); }
	{ LVITEMW it = { LVIF_TEXT | LVIF_PARAM, 0, 0, 0, 0, L"ItemW", 0, 0, 0x77 }; r = SendMessageW(h, LVM_INSERTITEMW, 0, (LPARAM) &it); P("LVM_INSERTITEMW %ld count %ld", (long) r, (long) SendMessageA(h, LVM_GETITEMCOUNT, 0, 0)); }
	{ LVITEMA it = { LVIF_TEXT, 1, 0, 0, 0, "ItemA" }; r = SendMessageA(h, LVM_INSERTITEMA, 0, (LPARAM) &it); P("LVM_INSERTITEMA %ld", (long) r); }
	{ LVITEMW it = { LVIF_TEXT, 1, 0, 0, 0, L"SetW" }; r = SendMessageW(h, LVM_SETITEMW, 0, (LPARAM) &it); P("LVM_SETITEMW %ld", (long) r); }
	{ LVITEMW it = { LVIF_TEXT, 1, 0, 0, 0, wb, 64 }; wb[0] = 0; r = SendMessageW(h, LVM_GETITEMW, 0, (LPARAM) &it); P("LVM_GETITEMW %ld '%S'", (long) r, wb); }
	{ LVITEMW it = { 0, 0, 0, 0, 0, wb, 64 }; wb[0] = 0; r = SendMessageW(h, LVM_GETITEMTEXTW, 1, (LPARAM) &it); P("LVM_GETITEMTEXTW %ld '%S'", (long) r, wb); }
	{ LVITEMW it = { 0, 0, 0, 0, 0, L"TxtW" }; r = SendMessageW(h, LVM_SETITEMTEXTW, 1, (LPARAM) &it); P("LVM_SETITEMTEXTW %ld", (long) r); }
	{ LVFINDINFOW f = { LVFI_STRING, L"TxtW" }; r = SendMessageW(h, LVM_FINDITEMW, -1, (LPARAM) &f); P("LVM_FINDITEMW %ld", (long) r); }
	{ r = SendMessageW(h, LVM_GETSTRINGWIDTHW, 0, (LPARAM) L"Width"); P("LVM_GETSTRINGWIDTHW %ld", (long) r); }
	{ LVITEMA it = { LVIF_TEXT, 1, 0, 0, 0, ab, 64 }; ab[0] = 0; r = SendMessageA(h, LVM_GETITEMA, 0, (LPARAM) &it); P("LVM_GETITEMA %ld '%s'", (long) r, ab); }
	DestroyWindow(h);
	/* tree view */
	h = mk(WC_TREEVIEWA, 0);
	{ TVINSERTSTRUCTW is; HTREEITEM hi; memset(&is, 0, sizeof(is)); is.hInsertAfter = TVI_LAST; is.item.mask = TVIF_TEXT; is.item.pszText = L"NodeW";
	  hi = (HTREEITEM) SendMessageW(h, TVM_INSERTITEMW, 0, (LPARAM) &is); P("TVM_INSERTITEMW %s count %ld", hi ? "ok" : "0", (long) SendMessageA(h, TVM_GETCOUNT, 0, 0));
	  { TVINSERTSTRUCTA ia; memset(&ia, 0, sizeof(ia)); ia.hInsertAfter = TVI_LAST; ia.item.mask = TVIF_TEXT; ia.item.pszText = "NodeA"; hi = (HTREEITEM) SendMessageA(h, TVM_INSERTITEMA, 0, (LPARAM) &ia); }
	  { TVITEMW t; memset(&t, 0, sizeof(t)); t.mask = TVIF_TEXT; t.hItem = hi; t.pszText = L"SetW"; r = SendMessageW(h, TVM_SETITEMW, 0, (LPARAM) &t); P("TVM_SETITEMW %ld", (long) r); }
	  { TVITEMW t; memset(&t, 0, sizeof(t)); t.mask = TVIF_TEXT; t.hItem = hi; t.pszText = wb; t.cchTextMax = 64; wb[0] = 0; r = SendMessageW(h, TVM_GETITEMW, 0, (LPARAM) &t); P("TVM_GETITEMW %ld '%S'", (long) r, wb); } }
	DestroyWindow(h);
	/* header */
	h = mk(WC_HEADERA, 0);
	{ HDITEMW hd; memset(&hd, 0, sizeof(hd)); hd.mask = HDI_TEXT | HDI_WIDTH; hd.cxy = 50; hd.pszText = L"HdrW"; r = SendMessageW(h, HDM_INSERTITEMW, 0, (LPARAM) &hd); P("HDM_INSERTITEMW %ld count %ld", (long) r, (long) SendMessageA(h, HDM_GETITEMCOUNT, 0, 0)); }
	{ HDITEMA ha; memset(&ha, 0, sizeof(ha)); ha.mask = HDI_TEXT; ha.pszText = "HdrA"; SendMessageA(h, HDM_INSERTITEMA, 1, (LPARAM) &ha); }
	{ HDITEMW hd; memset(&hd, 0, sizeof(hd)); hd.mask = HDI_TEXT; hd.pszText = L"SetW"; r = SendMessageW(h, HDM_SETITEMW, 0, (LPARAM) &hd); P("HDM_SETITEMW %ld", (long) r); }
	{ HDITEMW hd; memset(&hd, 0, sizeof(hd)); hd.mask = HDI_TEXT; hd.pszText = wb; hd.cchTextMax = 64; wb[0] = 0; r = SendMessageW(h, HDM_GETITEMW, 0, (LPARAM) &hd); P("HDM_GETITEMW %ld '%S'", (long) r, wb); }
	DestroyWindow(h);
	/* tab */
	h = mk(WC_TABCONTROLA, 0);
	{ TCITEMW t; memset(&t, 0, sizeof(t)); t.mask = TCIF_TEXT; t.pszText = L"TabW"; r = SendMessageW(h, TCM_INSERTITEMW, 0, (LPARAM) &t); P("TCM_INSERTITEMW %ld count %ld", (long) r, (long) SendMessageA(h, TCM_GETITEMCOUNT, 0, 0)); }
	{ TCITEMA t; memset(&t, 0, sizeof(t)); t.mask = TCIF_TEXT; t.pszText = "TabA"; SendMessageA(h, TCM_INSERTITEMA, 1, (LPARAM) &t); }
	{ TCITEMW t; memset(&t, 0, sizeof(t)); t.mask = TCIF_TEXT | TCIF_PARAM; t.pszText = L"SetW"; t.lParam = 5; r = SendMessageW(h, TCM_SETITEMW, 0, (LPARAM) &t); P("TCM_SETITEMW %ld", (long) r); }
	{ TCITEMW t; memset(&t, 0, sizeof(t)); t.mask = TCIF_TEXT | TCIF_PARAM; t.pszText = wb; t.cchTextMax = 64; wb[0] = 0; r = SendMessageW(h, TCM_GETITEMW, 0, (LPARAM) &t); P("TCM_GETITEMW %ld '%S' param %ld", (long) r, wb, (long) t.lParam); }
	DestroyWindow(h);
	/* status bar */
	h = mk(STATUSCLASSNAMEA, 0);
	r = SendMessageW(h, SB_SETTEXTW, 0, (LPARAM) L"StatW"); P("SB_SETTEXTW %ld", (long) r);
	wb[0] = 0; r = SendMessageW(h, SB_GETTEXTW, 0, (LPARAM) wb); P("SB_GETTEXTW %lx '%S'", (long) r, wb);
	r = SendMessageW(h, SB_GETTEXTLENGTHW, 0, 0); P("SB_GETTEXTLENGTHW %lx", (long) r);
	ab[0] = 0; SendMessageA(h, SB_GETTEXTA, 0, (LPARAM) ab); P("SB_GETTEXTA '%s'", ab);
	DestroyWindow(h);
	/* toolbar */
	h = mk(TOOLBARCLASSNAMEA, 0);
	SendMessageA(h, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
	r = SendMessageW(h, TB_ADDSTRINGW, 0, (LPARAM) L"BtnW\0"); P("TB_ADDSTRINGW %ld", (long) r);
	{ TBBUTTON b = { 0, 100, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0 }; r = SendMessageW(h, TB_ADDBUTTONSW, 1, (LPARAM) &b); P("TB_ADDBUTTONSW %ld count %ld", (long) r, (long) SendMessageA(h, TB_BUTTONCOUNT, 0, 0)); }
	wb[0] = 0; r = SendMessageW(h, TB_GETBUTTONTEXTW, 100, (LPARAM) wb); P("TB_GETBUTTONTEXTW %ld '%S'", (long) r, wb);
	DestroyWindow(h);
	/* tooltips */
	h = CreateWindowExA(0, TOOLTIPS_CLASSA, "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, GetModuleHandleA(NULL), NULL);
	{ TOOLINFOW ti; HWND o = mk("STATIC", 0); memset(&ti, 0, 44); ti.cbSize = 44; ti.uFlags = TTF_IDISHWND; ti.hwnd = o; ti.uId = (UINT_PTR) o; ti.lpszText = L"TipW";
	  r = SendMessageW(h, TTM_ADDTOOLW, 0, (LPARAM) &ti); P("TTM_ADDTOOLW %ld count %ld", (long) r, (long) SendMessageA(h, TTM_GETTOOLCOUNT, 0, 0));
	  ti.lpszText = wb; wb[0] = 0; SendMessageW(h, TTM_GETTEXTW, 0, (LPARAM) &ti); P("TTM_GETTEXTW '%S'", wb); }
	DestroyWindow(h);
	/* ComboBoxEx */
	h = mk(WC_COMBOBOXEXA, CBS_DROPDOWNLIST);
	P("ComboBoxEx %s", h ? "created" : "no class");
	if (h) {
	  COMBOBOXEXITEMW c; memset(&c, 0, sizeof(c)); c.mask = CBEIF_TEXT | CBEIF_LPARAM; c.iItem = -1; c.pszText = L"CbW"; c.lParam = 9;
	  r = SendMessageW(h, CBEM_INSERTITEMW, 0, (LPARAM) &c); P("CBEM_INSERTITEMW %ld count %ld", (long) r, (long) SendMessageA(h, CB_GETCOUNT, 0, 0));
	  memset(&c, 0, sizeof(c)); c.mask = CBEIF_LPARAM; c.iItem = 0; c.lParam = 10; r = SendMessageW(h, CBEM_SETITEMW, 0, (LPARAM) &c); P("CBEM_SETITEMW %ld", (long) r);
	  memset(&c, 0, sizeof(c)); c.mask = CBEIF_TEXT | CBEIF_LPARAM; c.iItem = 0; c.pszText = wb; c.cchTextMax = 64; wb[0] = 0; r = SendMessageW(h, CBEM_GETITEMW, 0, (LPARAM) &c); P("CBEM_GETITEMW %ld '%S' %ld", (long) r, wb, (long) c.lParam); }
	return 0;
}
