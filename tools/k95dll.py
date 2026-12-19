#!/usr/bin/env python3
"""k95dll.py NAME DLL98 OUTDIR [IMPL.c ...]: the export file and the stubs of a DLL Windows 98 SE has and Windows 95
lacks, built by KernelEx for Windows 95 (aux95/, installed in the KernelEx folder, listed under KnownDLLs95).

Every function Windows 98's DLL exports gets an export with the same name and ordinal:
  * a function implemented in IMPL.c (declared "X95 <type> WINAPI x95_Name(...)", or
    "X95 <type> __cdecl x95_Name(...)" for the cdecl ones)                             -> that function
  * data implemented in IMPL.c (declared "X95DATA <type> x95_Name")                     -> that data
  * any other with an argument count in the llvm-mingw import library, or in MEASURED   -> a stub that fails the
    way the DLL reports errors (see FAIL below) and cleans the right number of bytes off the stack
  * one without an argument count is left out (a program importing it fails to load, as without the DLL)
Only facts are read from Windows 98's DLL: export names and ordinals (and, in MEASURED, an argument count where a
function cannot be called outside Windows 98: the "ret N" of its export). Writes OUTDIR/NAME.def and NAME_stubs.c."""
import sys, os, re, struct, subprocess

LLVM = os.environ.get('LLVM', '/home/claude/tc/llvm-mingw-20250114-msvcrt-ubuntu-20.04-x86_64')

# how each DLL fails: (return value, last error or None); per-name prefixes may override
FAIL = {
    'POWRPROF': ('0', 'ERROR_CALL_NOT_IMPLEMENTED'),
    'HID':      ('0', 'ERROR_CALL_NOT_IMPLEMENTED'),
    'CFGMGR32': ('0x34', None),                        # CR_CALL_NOT_IMPLEMENTED
    'OLEACC':   ('0x80004001', None),                  # E_NOTIMPL
    'SENSAPI':  ('0', 'ERROR_CALL_NOT_IMPLEMENTED'),
    'IPHLPAPI': ('50', None),                          # ERROR_NOT_SUPPORTED
    'SETUPAPI': ('0', 'ERROR_CALL_NOT_IMPLEMENTED'),
    'SHFOLDER': ('0x80004001', None),
    'CABINET':  ('0x80004001', None),                  # E_NOTIMPL (Extract, DeleteExtractedFiles)
    'USP10':    ('0x80004001', None),                  # E_NOTIMPL
    'STI':      ('0x80004001', None),                  # E_NOTIMPL (DllRegisterServer, DllUnregisterServer)
    'STREAMCI': ('0', 'ERROR_CALL_NOT_IMPLEMENTED'),   # all four exports are implemented
    'CTL3D32':  ('0', None),                           # all 25 exports are implemented
    'KSUSER':   ('1', None),                           # ERROR_INVALID_FUNCTION; all four exports are implemented
    'TWAIN_32': ('1', None),                           # TWRC_FAILURE; all five exports are implemented
    'MSCMS':    ('0', 'ERROR_CALL_NOT_IMPLEMENTED'),   # all 58 exports are implemented
}
# argument counts the import libraries lack (or have wrong), measured by calling Windows 98 SE's DLL (16 zero arguments pushed,
# the stack pointer compared before and after the call; SETUPAPI 5.00.1671.1)
MEASURED = {
    'SETUPAPI': {'AcquireSCMLock': 2, 'AddMiniIconToList': 2, 'AddTagToGroupOrderListEntry': 3, 'AppendStringToMultiSz': 6,
                 'AssertFail': 3, 'CaptureAndConvertAnsiArg': 2, 'CaptureStringArg': 2, 'CenterWindowRelativeToParent': 1,
                 'DelayedMove': 2, 'DelimStringToMultiSz': 3, 'DestroyTextFileReadBuffer': 1, 'DoInstallActionWithParams': 6,
                 'DuplicateString': 1, 'EnablePrivilege': 2, 'FileExists': 2, 'FreeStringArray': 2, 'GetNewInfName': 5,
                 'GetSetFileTimestamp': 5, 'GetVersionInfoFromImage': 3, 'InfIsFromOemLocation': 2, 'InstallStop': 1,
                 'LookUpStringInTable': 3, 'MemoryInitialize': 1, 'MultiByteToUnicode': 2, 'MultiSzFromSearchControl': 4,
                 'MyGetFileTitle': 1, 'OpenAndMapFileForRead': 5, 'OutOfMemory': 1, 'QueryMultiSzValueToArray': 6,
                 'QueryRegistryValue': 5, 'ReadAsciiOrUnicodeTextFile': 2, 'RegistryDelnode': 2, 'RetreiveFileSecurity': 2,
                 'RetrieveServiceConfig': 2, 'SearchForInfFile': 6, 'SetArrayToMultiSzValue': 5, 'ShouldDeviceBeExcluded': 3,
                 'StampFileSecurity': 2, 'StringTableAddString': 3, 'StringTableAddStringEx': 5, 'StringTableDestroy': 1,
                 'StringTableDuplicate': 1, 'StringTableEnum': 5, 'StringTableGetExtraData': 4, 'StringTableInitialize': 0,
                 'StringTableInitializeEx': 2, 'StringTableLookUpString': 3, 'StringTableLookUpStringEx': 5,
                 'StringTableSetExtraData': 4, 'StringTableStringFromId': 2, 'StringTableTrim': 1, 'TakeOwnershipOfFile': 1,
                 'UnmapAndCloseFile': 3, 'pSetupDiGetDeviceInfoContext': 3, 'pSetupDiSetDeviceInfoContext': 3,
                 'pSetupDirectoryIdToPath': 5, 'pSetupGetOsLoaderDriveAndPath': 4, 'pSetupGetVersionDatum': 2,
                 'pSetupSetSystemSourcePath': 1,
                 'SetupDiGetClassDevsExW': 6},          # 6 on 98 SE (the import library's 7 came with Windows 2000)
    # USP10 (98 SE CD's 1.0175 and a 1.0325.2180.1, the parity reference's version): `k98auxp args` under wine with 98 SE's
    # USP10.DLL as a black box measured 12 bytes for both
    'USP10': {'UspDllControl': 3},
    # POWRPROF 5.00.0910.1900: its DllMain fails outside Windows 98, so it cannot be called under wine; the counts are
    # the "ret N" of each export (as for DESK.CPL's InstallGraphicsDriver). DllInitialize is 98's entry point.
    'POWRPROF': {'DllInitialize': 3, 'GetAlarmRunPrograms': 4, 'SetAlarmRunPrograms': 2},
    # MSCMS 5.00.1977.1: the "ret N" of each export (the import library has no EnumerateMonitors and the Windows XP
    # counts, 24, for the two Internal functions; 98 SE's take 20 bytes)
    'MSCMS': {'EnumerateMonitors': 3, 'InternalGetDeviceConfig': 5, 'InternalSetDeviceConfig': 5},
}
OVERRIDE = {
    'HID': [(r'^HidP_', '0xC0110020', None)],          # HIDP_STATUS_NOT_IMPLEMENTED
    'SETUPAPI': [(r'^(SetupDiGetClassDevs|SetupDiCreateDeviceInfoList|SetupOpenInfFile|SetupOpenAppendInfFile|'
                  r'SetupOpenMasterInf|SetupOpenFileQueue|SetupDiOpenClassRegKey|SetupDiOpenDevRegKey|'
                  r'SetupDiCreateDevRegKey|SetupDiOpenDeviceInterfaceRegKey|SetupInitDefaultQueueCallback|'
                  r'SetupDiGetClassImageList)', '(DWORD) -1', 'ERROR_CALL_NOT_IMPLEMENTED'),
                 # Windows 98 SE's W exports are stubs too, except InstallHinfSectionW, SetupFreeSourceListW and
                 # SetupLogErrorW: what each returns was measured by calling 98 SE's DLL (16 zero arguments, also
                 # valid ones for some - the same answer): FALSE/NULL with ERROR_CALL_NOT_IMPLEMENTED, except these
                 (r'^(SetupDiCreateDeviceInfoListExW|SetupOpenAppendInfFileW|SetupDiOpenClassRegKeyExW|'
                  r'SetupDiGetClassImageListExW)$', '0', 'ERROR_CALL_NOT_IMPLEMENTED'),
                 (r'^(SetupDiCreateDevRegKeyW|SetupDiCreateDeviceInterfaceRegKeyW|SetupDiGetClassDevsExW|'
                  r'SetupDiGetClassDevsW|SetupGetLineCountW|SetupInitializeFileLogW|SetupOpenInfFileW)$',
                  '(DWORD) -1', 'ERROR_CALL_NOT_IMPLEMENTED'),
                 (r'^(SetupCopyErrorW|SetupDeleteErrorW|SetupPromptForDiskW|SetupRenameErrorW)$', '1',  # DPROMPT_CANCEL
                  'ERROR_CALL_NOT_IMPLEMENTED'),
                 (r'^(SetupDecompressOrCopyFileW|SetupGetFileCompressionInfoW)$', 'ERROR_CALL_NOT_IMPLEMENTED', None)],
    'OLEACC': [(r'^(GetRoleText|GetStateText|GetOleaccVersionInfo)', '0', None)],
    'POWRPROF': [(r'^CallNtPowerInformation$', '0xC0000002', None)],   # STATUS_NOT_IMPLEMENTED
}

def pe_exports(path):
    d = open(path, 'rb').read(); o = struct.unpack_from('<I', d, 60)[0]; opt = o + 24
    ns = struct.unpack_from('<H', d, o + 6)[0]; osz = struct.unpack_from('<H', d, o + 20)[0]
    secs = sorted((struct.unpack_from('<8sIIII', d, opt + osz + i * 40) for i in range(ns)), key=lambda x: -x[2])
    def r2o(r):
        for n, vs, va, rs, ro in secs:
            if va <= r: return r - va + ro
    er, esz = struct.unpack_from('<II', d, opt + 96); e = r2o(er)
    eb, nf, nn, af, an, ao = struct.unpack_from('<IIIIII', d, e + 16)
    def s(r): x = r2o(r); return d[x:d.index(b'\0', x)].decode('latin-1')
    named = {}
    for i in range(nn):
        idx = struct.unpack_from('<H', d, r2o(ao) + 2 * i)[0]
        named[s(struct.unpack_from('<I', d, r2o(an) + 4 * i)[0])] = eb + idx
    return named

def stdcall_sizes(dll):
    lib = os.path.join(LLVM, 'i686-w64-mingw32', 'lib', 'lib%s.a' % dll.lower())
    if not os.path.exists(lib):
        return {}
    out = subprocess.run([os.path.join(LLVM, 'bin', 'llvm-nm'), lib], capture_output=True, text=True).stdout
    return {m.group(1): int(m.group(2)) for m in re.finditer(r' T _(\w+)@(\d+)$', out, re.M)}

def main():
    name, dll98, outdir = sys.argv[1].upper(), sys.argv[2], sys.argv[3]
    impl, data = set(), set()
    for f in sys.argv[4:]:
        txt = open(f).read()
        impl |= set(re.findall(r'X95\s+[\w\s\*]+?(?:WINAPI|__cdecl)\s+x95_(\w+)\s*\(', txt))
        data |= set(re.findall(r'X95DATA\s+[\w\s\*]+?\bx95_(\w+)', txt))
    impl |= data
    exports = pe_exports(dll98)
    sizes = stdcall_sizes(name)
    ret, err = FAIL[name]
    deflines = ['; GENERATED by tools/k95dll.py - do not edit. Windows 95 port (GPL v2).',
                'LIBRARY %s.DLL' % name, 'EXPORTS']
    stubs = ['/* GENERATED by tools/k95dll.py - do not edit. Windows 95 port (GPL v2). */',
             '/* %s functions Windows 98 SE has and this Windows 95 DLL does not implement: they fail cleanly. */' % name,
             '#include <windows.h>', '']
    missing = []
    for fn, ordn in sorted(exports.items(), key=lambda x: x[1]):
        if fn in impl:
            deflines.append('\t%s=x95_%s @%d%s' % (fn, fn, ordn, ' DATA' if fn in data else ''))
            continue
        m = re.match(r'^_(\w+)@(\d+)$', fn)
        if fn not in sizes and m:
            sizes[fn] = int(m.group(2))                 # a decorated export name carries its argument size
        if fn in MEASURED.get(name, {}):              # a measured count wins over the import library's
            sizes[fn] = 4 * MEASURED[name][fn]
        if fn not in sizes:
            missing.append(fn)
            continue
        r, e = ret, err
        for pat, r2, e2 in OVERRIDE.get(name, []):
            if re.search(pat, fn):
                r, e = r2, e2
        n = sizes[fn] // 4
        args = ', '.join('DWORD a%d' % i for i in range(n)) or 'void'
        body = ('SetLastError(%s); ' % e if e else '') + 'return (DWORD) %s;' % r
        cname = re.sub(r'\W', '_', fn)
        stubs.append('DWORD WINAPI k95stub_%s(%s) { %s }' % (cname, args, body))
        deflines.append('\t%s=k95stub_%s @%d' % ('"%s"' % fn if '@' in fn else fn, cname, ordn))
    stubs.append('')
    stubs.append('/* left out (no argument count known): %s */' % (' '.join(missing) or 'none'))
    open(os.path.join(outdir, '%s.def' % name.lower()), 'w').write('\n'.join(deflines) + '\n')
    open(os.path.join(outdir, '%s_stubs.c' % name.lower()), 'w').write('\n'.join(stubs) + '\n')
    print('%s: %d exports, %d implemented, %d stubs, %d left out' % (name, len(exports), len(impl & set(exports)),
          len(exports) - len(impl & set(exports)) - len(missing), len(missing)))

main()
