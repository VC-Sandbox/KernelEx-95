#!/usr/bin/env python3
# mkupdates.py: writes updates.h for update95.c: Microsoft's updates in install order, each file with its address in the
# Internet Archive ("id_" = the file as Microsoft served it), its size and its SHA-1. Addresses are http: Windows 95 has no
# current https; the SHA-1 is what makes the file trustworthy.
import os
W = 'http://web.archive.org/web/%sid_/http://download.microsoft.com/%s'
IE = 'download/ie55sp2/Install/5.5_SP2/WIN98Me/EN-US/'
from filelist import FILES, IEFILES

def f(name): u, size, sha = FILES[name]; return (name, u if '://' in u or not u else W % tuple(u.split(' ')), size, sha)
def ie(): return [(n, W % (t, IE + n), size, sha) for n, t, size, sha in IEFILES]
EXE = ' /Q:A /R:N'
ITEMS = [
 ('DCOM95', 'DCOM95 1.3', 1, 0, ['%D\\dcom95.exe /R:N /Q:A'], ['v %S\\ole32.dll 4 71 3328'], [f('dcom95.exe')]),
 ('IE55', 'Internet Explorer 5.5 SP2 (with common controls, certificates, HTML Help)', 1, 0,
  ['writable %S\\msvcrt.dll', '%D\\IE5SETUP.EXE /Q:A /R:N /C:"ie5wzd /S:""#e"" /Q:A /R:N /M:1"'],
  ['v %S\\shdocvw.dll 5 50 4807', 'v %S\\comctl32.dll 5 81 0', 'v %S\\crypt32.dll 5 131 0', 'v %S\\hhctrl.ocx 4 74 0'], ie()),
 # after Internet Explorer: the Sockets 2 setup leaves its files write-protected, MSVCRT.DLL too, and then IE's setup fails
 # because it cannot replace that one ("writable" above, for a system that has Sockets 2 already). The package has no silent
 # command: with /Q:A it does nothing and returns 0. Its setup shows one OK box (autook)
 ('WS2', 'Windows Sockets 2 update', 1, 1, ['%D\\W95ws2setup.exe /Q /R:N /C:"setup.exe"'], ['v %S\\ws2_32.dll 4 10 0'], [f('W95ws2setup.exe')]),
 ('MSI', 'Windows Installer 2.0', 1, 0, ['%D\\InstMsiA.exe /Q'], ['v %S\\msi.dll 2 0 2600'], [f('InstMsiA.exe')]),
 ('VB5', 'Visual Basic 5.0 run-time', 0, 0, ['%D\\msvbvm50.exe' + EXE], ['v %S\\msvbvm50.dll 5 1 0'], [f('msvbvm50.exe')]),
 ('VC6', 'Visual C++ 6.0 run-time', 1, 0, ['%D\\VC6RedistSetup_enu.exe /Q /T:%X /C', '%X\\vcredist.exe' + EXE],
  ['v %S\\mfc42.dll 6 0 8447', 'v %S\\msvcrt.dll 6 0 8397'], [f('VC6RedistSetup_enu.exe')]),
 ('JET', 'Jet 4.0 SP8 (databases)', 0, 0, ['%D\\jet40sp8_9xnt.exe /Q:A /R:N /C:"jetsetup.exe /Q:A /R:N"'], ['v %S\\msjet40.dll 4 0 0'], [f('jet40sp8_9xnt.exe')]),
 ('MDAC', 'Data Access Components 2.6 SP2 (ADO, ODBC)', 1, 0, ['%D\\MDAC_TYP.EXE /Q:A /C:"dasetup.exe /q /n"'],
  ['v %C\\System\\ado\\msado15.dll 2 60 0'], [f('MDAC_TYP.EXE')]),
 ('DX8', 'DirectX 8.0a', 1, 0, ['%D\\DX80eng.exe /Q /T:%X /C', '%X\\DXSETUP.EXE /silent'], ['x 4.08.00.0400'], [f('DX80eng.exe')]),
 ('WMI', 'WMI Core 1.5 (Windows Management)', 1, 0, ['%D\\wmi9x.exe /S'], ['v %S\\wbem\\wbemcore.dll 1 10 0'], [f('wmi9x.exe')]),
 # the euro update refuses a Windows 95 with Active Accessibility: it goes first, and is not offered afterwards (NOTWITH)
 ('EURO', 'Euro currency support (fonts with the euro sign)', 1, 0, ['%D\\w95euro.exe' + EXE], ['s %F\\ARIAL.TTF 100000'], [f('w95euro.exe')]),
 ('MSAA', 'Active Accessibility 1.3 (window events)', 1, 0, ['%D\\MSAA_13_SDK.EXE /Q /T:%X /C', 'msaakit %X|%D\\msaardk.exe', '%D\\msaardk.exe' + EXE],
  ['v %S\\user32.dll 4 1 0'], [f('MSAA_13_SDK.EXE')]),
 ('TAHOMA', 'Tahoma font', 0, 0, ['%D\\tahoma32.exe' + EXE], ['e %F\\TAHOMA.TTF'], [f('tahoma32.exe')]),
 ('VERDANA', 'Verdana font', 0, 0, ['%D\\verdan32.exe' + EXE], ['e %F\\VERDANA.TTF'], [f('verdan32.exe')]),
 ('UNICOWS', 'Microsoft Layer for Unicode', 0, 0, ['%D\\unicows.exe /Q /T:%X /C', 'copy %X\\unicows.dll|%S\\unicows.dll'],
  ['v %S\\unicows.dll 1 1 3790'], [f('unicows.exe')]),
 ('DUN14', 'Dial-Up Networking 1.4 (asks questions, needs the Windows 95 CD)', 1, 0, ['%D\\dun14-95.exe' + EXE], ['v %S\\rasapi32.dll 4 10 0'], [f('dun14-95.exe')]),
]
NOTWITH = {'EURO': 'MSAA'}
OPTIONAL = ('DUN14',)      # not ticked
INI = {'IE55': 'IESETUP.INI|[Version]\r\nSignature="Active setup"\r\n[Options]\r\nIELiteMode=0\r\nConfirmFileList=0\r\nShell_Integration=1\r\n'}

def c(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\r', '\\r').replace('\n', '\\n') + '"'
o = ['/* made by mkupdates.py - do not edit */']
for id, name, rs, ok, cmd, chk, files in ITEMS:
    o.append('static const FILEREC f_%s[] = {' % id)
    o += ['\t{ %s, %s, %d, "%s" },' % (c(n), c(u), z, h) for n, u, z, h in files] + ['};', 'static const CHECK c_%s[] = {' % id]
    for k in chk:
        p = k.split(' ')
        if p[0] == 'v': o.append("\t{ 'v', %s, V(%s, %s, %s, 0) }," % (c(p[1]), p[2], p[3], p[4]))
        else: o.append("\t{ '%s', %s, %s, 0 }," % (p[0], c(p[1]), p[2] if len(p) > 2 else 0))
    o.append('};')
o.append('static const ITEM items[] = {')
for id, name, rs, ok, cmd, chk, files in ITEMS:
    cmds = ', '.join(c(x) for x in cmd) + ', NULL' * (4 - len(cmd))
    o.append('\t{ "%s", %s, %d, %d, { %s }, c_%s, %d, f_%s, %d, %s, %d, %d },' % (id, c(name), rs, ok, cmds, id, len(chk), id, len(files), c(INI[id]) if id in INI else 'NULL', int(id in OPTIONAL), [x[0] for x in ITEMS].index(NOTWITH[id]) if id in NOTWITH else -1))
o.append('};')
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'updates.h'), 'w').write('\n'.join(o) + '\n')
