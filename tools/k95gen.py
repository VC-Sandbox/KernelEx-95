#!/usr/bin/env python3
"""k95gen.py OUT.c DIR98 DIR95 KEXLIST...: generate apilibs/kexbases/k95/k95_apilist.c - the API tables kexbases adds
on Windows 95 only, so that programs written for Windows 98 find the functions Windows 98 added.

For each DLL in DLLS, every function the Windows 98 DLL exports by name and the Windows 95 DLL does not is handled
like this (DIR98/DIR95 hold the two systems' DLLs, any file name case; only facts are read from them - names,
argument counts and the return value of Windows 98's own "not implemented" stubs - no code is copied):

  * already provided by KernelEx (a DECL_API in one of the KEXLIST apilist files)   -> nothing to do
  * implemented for Windows 95 in common/k95imp.c (K95IMP/O)                         -> that function
  * implemented for Windows 95 in apilibs/kexbases/k95/*.c (K95API)                  -> that function
    (a K95API is listed even when 95 has the function: it replaces 95's for programs, e.g. CryptReleaseContext)
  * Windows 98 itself only has a stub ("xor eax,eax / mov cl,N / jmp stub")          -> the same stub on 95:
    UNIMPL_FUNC with the same CL (argument count + return value code), so the call behaves exactly as on 98
  * a real function on Windows 98 that 95 cannot do yet                              -> a failing stub
    (ERROR_CALL_NOT_IMPLEMENTED, returns 0); listed in the generated file as "not implemented on 95"

Argument counts of real functions come from the llvm-mingw import libraries (_Name@N); a name without one is left
out (the program then reports it missing, as before).

Windows 98 functions that only fail (error 120) or only return 0 in SHELL32/ADVAPI32's own way (push 78h / call
SetLastError / xor eax,eax / ret N, or xor eax,eax / ret N) are reproduced the same way.

Each entry is marked: 'o' (override) when the Windows 95 DLL has the function too - a K95API that deliberately
replaces 95's own -, 's' when the Windows 95 DLL exports it only as a "not implemented" stub (kept only while the
installed DLL's export still is one: Internet Explorer 4's shell update brings real ones), or 'f' (fill-in) when
only 98 has it. kexbases keeps a fill-in only while the DLL installed on
the machine lacks that export (fill_apitable): Internet Explorer and Microsoft's 95 updates bring newer SHLWAPI,
WININET, COMCTL32, SETUPAPI, ... whose real functions must win, as they do on Windows 98. OPTIONAL DLLs are ones
Windows 95 itself does not have (KernelEx-95 serves its own from aux95 while none is installed)."""
import sys, os, re, struct, subprocess

LLVM = os.environ.get('LLVM', '/home/claude/tc/llvm-mingw-20250114-msvcrt-ubuntu-20.04-x86_64')
DLLS = ['KERNEL32', 'USER32', 'GDI32', 'ADVAPI32', 'SHELL32', 'COMCTL32', 'COMDLG32', 'IMM32', 'RASAPI32', 'SHLWAPI', 'NTDLL', 'WININET',
        'SETUPAPI', 'CFGMGR32', 'DESK.CPL', 'ICMUI', 'IPHLPAPI']
OPTIONAL = {'SETUPAPI', 'CFGMGR32', 'IPHLPAPI'}
# modules that are not DLLs (named with their extension). The reference folders hold Windows 98 SE's DESK.CPL as
# DESKW95.CPL (the CD's name, same exports) and no Windows 95 DESK.CPL: 95's exports (DESK.CPL 4.00.950, read from
# an installed Windows 95 OSR2) are listed here.
ALIASES98 = {'DESK.CPL': ['DESK.CPL', 'DESKW95.CPL']}
EXPORTS95 = {'DESK.CPL': ['CPlApplet', 'InstallScreenSaver']}

def module_file(dll):
    return dll if '.' in dll else dll + '.DLL'

def modident(dll):
    return re.sub(r'\W', '_', dll.lower())

def fprefix(dll):
    return re.sub(r'\W', '_', dll)

def pe_exports(path):
    d = open(path, 'rb').read(); o = struct.unpack_from('<I', d, 60)[0]; opt = o + 24
    base = struct.unpack_from('<I', d, opt + 28)[0]
    ns = struct.unpack_from('<H', d, o + 6)[0]; osz = struct.unpack_from('<H', d, o + 20)[0]
    secs = sorted((struct.unpack_from('<8sIIII', d, opt + osz + i * 40) for i in range(ns)), key=lambda x: -x[2])
    def r2o(r):
        for n, vs, va, rs, ro in secs:
            if va <= r: return r - va + ro
    def s(r): x = r2o(r); return d[x:d.index(b'\0', x)].decode('latin-1')
    er, esz = struct.unpack_from('<II', d, opt + 96); e = r2o(er)
    eb, nf, nn, af, an, ao = struct.unpack_from('<IIIIII', d, e + 16)
    out = {}
    for i in range(nn):
        nm = s(struct.unpack_from('<I', d, r2o(an) + 4 * i)[0])
        rva = struct.unpack_from('<I', d, r2o(af) + 4 * struct.unpack_from('<H', d, r2o(ao) + 2 * i)[0])[0]
        fwd = er <= rva < er + esz
        out[nm] = (base + rva, None if fwd else d[r2o(rva):r2o(rva) + 16], fwd)
    return out

def stub_cl(code):
    """CL of a Windows 98 'not implemented' stub: 33 C0 (xor eax,eax) B1 nn (mov cl,nn) E9/EB (jmp) - KERNEL32's
    common stub; or 6A 78 (push 120) FF 15 xx xx xx xx (call [SetLastError]) 33 C0 (xor eax,eax) C2 nn 00 (ret nn) -
    the same failure (error 120, 0) written out, as SHELL32 and ADVAPI32 have them: CL = argument count."""
    if code and code[0:2] == b'\x33\xc0' and code[2] == 0xb1 and code[4] in (0xe9, 0xeb):
        return code[3]
    if code and code[0:4] == b'\x6a\x78\xff\x15' and code[8:11] == b'\x33\xc0\xc2' and code[12] == 0 \
            and code[11] % 4 == 0 and code[11] // 4 < 16:
        return code[11] // 4
    return None

def stub_zero(code):
    """argument count of a Windows 98 function that only returns 0 and leaves the last error alone:
    33 C0 (xor eax,eax) C2 nn 00 (ret nn) - SHELL32 has a few (FindExeDlgProc, InternalExtractIconListA, ...)."""
    if code and code[0:3] == b'\x33\xc0\xc2' and code[4] == 0 and code[3] % 4 == 0:
        return code[3] // 4
    return None

# K95API functions of an OPTIONAL DLL that stand in for "not implemented" stubs of a copy Microsoft's updates
# install on Windows 95 ('u': kept only while such a copy is installed and exports the name as a stub or not at
# all - e.g. CFGMGR32 4.10.1422, whose _Ex and W forms only return 2Ch) or that adjust that copy's real function ('o').
# aux95's own copy has them all, so neither kind is used without an installed copy.
# IPHLPAPI 4.00.1500 (Microsoft's update): GetAdaptersInfo, GetNetworkParams and GetInterfaceInfo only return
# ERROR_NOT_SUPPORTED; GetBestInterface fails (1003) and GetRTTAndHopCount leaves no last error.
OPTIONAL_OWN = {'CFGMGR32': ('u', {'CM_Reset_Children_Marks': 'o', 'CM_Get_Child': 'o'}),
                'IPHLPAPI': ('u', {'GetBestInterface': 'o', 'GetRTTAndHopCount': 'o'})}

# K95IMPO functions of common/k95imp.c: Microsoft's Active Accessibility 1.2.3 adds them to 95's USER32 but they work
# differently from 98's, so KernelEx-95's own always stay ('o')
FORCED = set()

def kind(e95, nm, dll=None):
    """'f' fill-in (only 98 has it), 's' replaces a 'not implemented' stub the Windows 95 DLL exports (kept only while
    the installed DLL's export is still such a stub), 'o' replaces a real Windows 95 function (always kept),
    'u' see OPTIONAL_OWN"""
    if dll in OPTIONAL_OWN:
        default, special = OPTIONAL_OWN[dll]
        return special.get(nm, default)
    if nm in FORCED:
        return 'o'
    if nm not in e95:
        return 'f'
    va, code, fwd = e95[nm]
    return 's' if not fwd and (stub_cl(code) is not None or stub_zero(code) is not None) else 'o'

def find_dll(d, name):
    for alias in ALIASES98.get(name.upper(), [name]):
        for f in os.listdir(d):
            if f.upper() in (alias.upper(), 'SYS_' + alias.upper()):
                return os.path.join(d, f)
    raise SystemExit('%s not found in %s' % (name, d))

def k95api_names(folder):
    out = {}
    for f in sorted(os.listdir(folder)):
        if f.endswith('.c') and f != 'k95_apilist.c':
            txt = open(os.path.join(folder, f)).read()
            found = 0
            # the DLL may be a list ("SHELL32|COMCTL32"): one function serving the same name in several DLLs
            for m in re.finditer(r'K95API\("([\w|.]+)",\s*[\w*]+,\s*(\w+),\s*(\d+),', txt):
                out[m.group(2)] = (m.group(1).upper(), int(m.group(3)))
                found += 1
            # K95APIX: one DLL's export under a function of another name (two DLLs export the same name with
            # different answers, e.g. DllCanUnloadNow of SHELL32 and DESK.CPL): key "DLL!export"
            for m in re.finditer(r'K95APIX\("([\w.]+)",\s*[\w*]+,\s*(\w+),\s*(\w+),\s*(\d+),', txt):
                out['%s!%s' % (m.group(1).upper(), m.group(2))] = (m.group(1).upper(), int(m.group(4)), m.group(3))
                found += 1
            # every K95API must be written out: one built by a macro (name##A) would silently stay a failing stub
            if found != len(re.findall(r'\bK95APIX?\(', txt)):
                raise SystemExit('%s: a K95API this script cannot read (built by a macro?) - write each one out' % f)
            for m in re.finditer(r'K95CDECL\("(\w+)",\s*(\w+)\)', txt):     # cdecl: symbol _k95_<name>
                out[m.group(2)] = (m.group(1).upper(), None)
    return out

def stdcall_sizes(dll):
    lib = os.path.join(LLVM, 'i686-w64-mingw32', 'lib', 'lib%s.a' % dll.lower())
    if not os.path.exists(lib):
        return {}
    out = subprocess.run([os.path.join(LLVM, 'bin', 'llvm-nm'), lib], capture_output=True, text=True).stdout
    return {m.group(1): int(m.group(2)) for m in re.finditer(r' T _(\w+)@(\d+)$', out, re.M)}

def kex_names(files):
    names = {}
    for f in files:
        txt = open(f, encoding='latin-1').read()
        dll = re.search(r'DECL_TAB\("(\w+)\.dll"', txt, re.I)
        tab = (dll.group(1).upper() if dll else os.path.basename(os.path.dirname(f)).upper())
        names.setdefault(tab, set()).update(re.findall(r'DECL_API\("(\w+)"', txt))
    return names

def aux95_stubs(here, dll):
    """An OPTIONAL DLL's aux95 copy: {export: (target symbol)} from its .def and {k95stub_X: (params, body)} from its
    generated stubs - fill-ins fail exactly as the aux95 copy does (CONFIGRET 0x34, INVALID_HANDLE_VALUE, ...)."""
    d = os.path.join(here, '..', 'aux95', dll.lower())
    defs = dict(re.findall(r'^\s*(\w+)=(\w+)\s+@\d+', open(os.path.join(d, dll.lower() + '.def')).read(), re.M))
    stubs = {m.group(1): (m.group(2), m.group(3)) for m in re.finditer(
        r'^DWORD WINAPI (k95stub_\w+)\(([^)]*)\) (\{.*\})$', open(os.path.join(d, dll.lower() + '_stubs.c')).read(), re.M)}
    return defs, stubs

def k95imp_names(path):
    txt = open(path).read()
    FORCED.update(re.findall(r'^K95IMPO\("\w+",\s*\w+,\s*(\w+),', txt, re.M))
    return {m.group(2): (m.group(1).upper(), int(m.group(3))) for m in
            re.finditer(r'K95IMPO?\("(\w+)",\s*\w+,\s*(\w+),\s*(\d+),', txt)}

def main():
    outp, dir98, dir95 = sys.argv[1:4]; kexlist = sys.argv[4:]
    kex = kex_names(kexlist)
    here = os.path.dirname(os.path.abspath(__file__))
    imp = k95imp_names(os.path.join(here, '..', 'common', 'k95imp.c'))
    api = k95api_names(os.path.join(here, '..', 'apilibs', 'kexbases', 'k95'))
    lines = ['/* GENERATED by tools/k95gen.py - do not edit. Windows 95 port (GPL v2). */',
             '/* API tables kexbases adds on Windows 95 only: the functions Windows 98 added to these DLLs. */',
             '#include "common.h"', '#include "kexcoresdk.h"', '']
    tables = []; report = []; total = 0
    for dll in DLLS:
        e98 = pe_exports(find_dll(dir98, module_file(dll)))
        if dll in EXPORTS95:
            e95 = {nm: (0, None, True) for nm in EXPORTS95[dll]}   # names only (no code: never a stub)
        else:
            e95 = {} if dll in OPTIONAL else pe_exports(find_dll(dir95, module_file(dll)))
        sizes = stdcall_sizes(dll); entries = []
        auxdef, auxstub = aux95_stubs(here, dll) if dll in OPTIONAL else ({}, {})
        own = {nm for nm, v in api.items() if '!' not in nm and dll in v[0].split('|')}
        for key, v in api.items():
            if key.startswith(dll + '!'):
                own.add(key.split('!', 1)[1])
        # an export whose name is decorated ("_SHGetInstanceExplorer@4") is implemented under the bare name
        undec = {nm: re.sub(r'@\d+$', '', nm) for nm in set(e98) - set(e95) if re.search(r'@\d+$', nm)}
        for nm, bare in undec.items():
            if bare in own:
                own.discard(bare)
                own.add(nm)
                api[nm] = api[bare]
        for nm in sorted((set(e98) - set(e95)) | own):
            if nm in kex.get(dll, ()):
                continue
            if nm in own and dll + '!' + nm in api:
                n, ident = api[dll + '!' + nm][1:]
                lines.append('extern "C" void k95sym_%s(void) __asm__("_k95_%s@%d");' % (ident, ident, n))
                entries.append((nm, 'k95sym_%s' % ident)); report.append('%s.%s: k95/*.c' % (dll, nm)); continue
            if nm in own:
                ident = re.sub(r'@\d+$', '', nm)
                if api[nm][1] is None:
                    lines.append('extern "C" void k95sym_%s(void) __asm__("_k95_%s");' % (ident, ident))
                else:
                    lines.append('extern "C" void k95sym_%s(void) __asm__("_k95_%s@%d");' % (ident, ident, api[nm][1]))
                entries.append((nm, 'k95sym_%s' % ident)); report.append('%s.%s: k95/*.c' % (dll, nm)); continue
            if dll in OPTIONAL:
                # the same failure as the aux95 copy; a function aux95 implements (x95_) has no fill-in here
                tgt = auxdef.get(nm)
                if tgt in auxstub:
                    params, body = auxstub[tgt]
                    lines.append('extern "C" DWORD WINAPI %s_%s(%s) %s /* as aux95 */' % (fprefix(dll), nm, params, body))
                    entries.append((nm, '%s_%s' % (fprefix(dll), nm))); continue
                report.append('%s.%s: left out (%s)' % (dll, nm, 'aux95 implements it' if tgt else 'not in aux95'))
                continue
            va, code, fwd = e98[nm]
            if nm in imp and imp[nm][0] == dll:
                lines.append('extern "C" void k95sym_%s(void) __asm__("_%s@%d");' % (nm, nm, imp[nm][1]))
                entries.append((nm, 'k95sym_%s' % nm)); report.append('%s.%s: k95imp.c' % (dll, nm)); continue
            cl = None if fwd else stub_cl(code)
            if cl is not None:
                lines.append('UNIMPL_FUNC(%s_%s, 0x%02x); /* as on Windows 98 */' % (fprefix(dll), nm, cl))
                entries.append((nm, '%s_%s_stub' % (fprefix(dll), nm))); continue
            nz = None if fwd else stub_zero(code)
            if nz is not None:
                lines.append('extern "C" DWORD WINAPI %s_%s(%s) { return 0; } /* as on Windows 98: 0, last error kept */'
                             % (fprefix(dll), nm, ', '.join('DWORD a%d' % i for i in range(nz)) or 'void'))
                entries.append((nm, '%s_%s' % (fprefix(dll), nm))); continue
            if nm in sizes and sizes[nm] % 4 == 0 and sizes[nm] // 4 < 16:
                lines.append('UNIMPL_FUNC(%s_%s, %d); /* real on Windows 98 - not implemented on 95 */' % (fprefix(dll), nm, sizes[nm] // 4))
                entries.append((nm, '%s_%s_stub' % (fprefix(dll), nm))); report.append('%s.%s: not implemented on 95' % (dll, nm)); continue
            report.append('%s.%s: left out (no argument count)' % (dll, nm))
        # names Windows 95 exports only as a "not implemented" stub while Windows 98's are real: no table entry is
        # generated for them (95 has the name), so a K95API must replace them; list the ones still without one
        for nm in sorted(set(e95) & set(e98)):
            if nm in own or nm in kex.get(dll, ()) or e95[nm][2] or e98[nm][2]:
                continue
            if kind(e95, nm) == 's' and stub_cl(e98[nm][1]) is None and stub_zero(e98[nm][1]) is None:
                report.append('%s.%s: real on Windows 98 - Windows 95 has only a stub' % (dll, nm))
        if entries:
            lines.append('')
            lines.append('static const apilib_named_api k95_%s_named_apis[] =' % modident(dll))
            lines.append('{')
            for nm, fn in sorted(entries):
                lines.append('\tDECL_API("%s", %s),' % (nm, fn))
            lines.append('};')
            lines.append('/* per entry: o = override (95 has it too), s = replaces 95\'s "not implemented" stub (dropped once the installed')
            lines.append(' * DLL has a real function), f = fill-in (dropped while the installed DLL has it)%s */'
                         % (', u = stands in for a stub of an installed Microsoft copy (dropped without one)'
                            if dll in OPTIONAL_OWN else ''))
            lines.append('static const char k95_%s_kinds[] = "%s";' % (modident(dll), ''.join(kind(e95, nm, dll if nm in own else None) for nm, fn in sorted(entries))))
            lines.append('')
            tables.append(dll); total += len(entries)
    lines.append('static const apilib_unnamed_api k95_no_ordinal_apis[] = { { 0, 0 } };')
    lines.append('')
    lines.append('/* the tables, terminated by an empty entry; fill_apitable() appends them on Windows 95 */')
    lines.append('extern "C" const apilib_api_table k95_api_tables[] =')
    lines.append('{')
    for dll in tables:
        lines.append('\t{ "%s", k95_%s_named_apis, sizeof(k95_%s_named_apis) / sizeof(apilib_named_api), '
                     'k95_no_ordinal_apis, 0 },' % (module_file(dll), modident(dll), modident(dll)))
    lines.append('\t{ NULL, NULL, 0, NULL, 0 }')
    lines.append('};')
    lines.append('')
    lines.append('/* the kinds of each table\'s entries, in the order of k95_api_tables */')
    lines.append('extern "C" const char* const k95_api_kinds[] =')
    lines.append('{')
    for dll in tables:
        lines.append('\tk95_%s_kinds,' % modident(dll))
    lines.append('\tNULL')
    lines.append('};')
    lines.append('')
    lines.append('/* room for the entries fill_apitable() keeps */')
    lines.append('extern "C" apilib_named_api k95_kept_apis[%d];' % total)
    lines.append('apilib_named_api k95_kept_apis[%d];' % total)
    lines.append('extern "C" const int k95_kept_apis_size = %d;' % total)
    lines.append('')
    lines.append('/* report:')
    lines += [' *   ' + r for r in report]
    lines.append(' */')
    open(outp, 'w', newline='\r\n').write('\n'.join(lines) + '\n')
    print('%s: %d tables, %d notes' % (outp, len(tables), len(report)))

main()
