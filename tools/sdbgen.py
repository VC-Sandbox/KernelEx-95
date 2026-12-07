#!/usr/bin/env python3
"""sdbgen.py dbspec.ini out.sdb [out.reg] - clang port: writes a shim database (.sdb) and its .i.reg/.u.reg the
way util/sdbcreate/sdbcreate.cpp does - same tags, same order, same ini rules - without running sdbcreate.exe,
which needs Microsoft's APPHELP.DLL (Windows NT 6.0+). From util/sdbcreate/sdbdb/kexsdb.ini and its .mst
transforms it gives KernelEx.sdb, kexsdb.i.reg and kexsdb.u.reg byte for byte as in KernelEx 4.5.2.
The SDB tag format was read from the 4.5.2 KernelEx.sdb data file itself. Limits (asserted, so an ini outside them
fails instead of giving a wrong file): ASCII strings, 16-byte GUID keys, even-sized binary tags, no quoted values.

This file is part of KernelEx source code, licensed under the GNU General Public License version 2."""
import os, struct, sys, uuid

TAG_NAME, TAG_APP_NAME, TAG_MSI_TRANSFORM_FILE = 0x6001, 0x6006, 0x601F
TAG_MSI_TRANSFORM_TAGID = 0x401B
TAG_DATABASE, TAG_LIBRARY, TAG_FILE = 0x7001, 0x7002, 0x700C
TAG_MSI_TRANSFORM, TAG_MSI_TRANSFORM_REF, TAG_MSI_PACKAGE = 0x7010, 0x7011, 0x7012
TAG_FILE_BITS, TAG_EXE_ID, TAG_MSI_PACKAGE_ID = 0x9003, 0x9004, 0x9006
TAG_STRINGTABLE, TAG_INDEXES, TAG_INDEX = 0x7801, 0x7802, 0x7803
TAG_INDEX_TAG, TAG_INDEX_KEY, TAG_INDEX_FLAGS, TAG_INDEX_BITS = 0x3802, 0x3803, 0x4016, 0x9801
TAG_STRINGTABLE_ITEM = 0x8801

def read_ini(path):
    """GetPrivateProfile*: sections in file order, keys case-insensitive, first occurrence wins, values trimmed"""
    secs = {}
    cur = None
    for line in open(path, 'rb').read().decode('cp1252').splitlines():
        s = line.strip()
        if s.startswith('['):
            name = s[1:s.index(']')]
            cur = secs.setdefault(name, {})
        elif cur is not None and '=' in s and not s.startswith(';'):
            k, v = s.split('=', 1)
            assert not v.strip().startswith('"'), 'quoted ini values are not supported: ' + s
            cur.setdefault(k.strip().lower(), v.strip())
    return secs

class Db:
    def __init__(self):
        self.b = bytearray(struct.pack('<II4s', 2, 1, b'sdbf'))
        self.strings, self.strbuf = {}, bytearray()
        self.indexes, self.lists = [], []
    def tag(self, t, payload):
        off = len(self.b); self.b += struct.pack('<H', t) + payload; return off
    def begin(self, t):
        off = self.tag(t, b'\0\0\0\0'); self.lists.append((off, t, [])); return off
    def end(self, off):
        o, t, kids = self.lists.pop(); assert o == off
        struct.pack_into('<I', self.b, off + 2, len(self.b) - off - 6)
        for ix in self.indexes:
            if ix['on'] and ix['which'] == t:
                k = [v for (kt, v) in kids if kt == ix['key']]
                if k: ix['entries'].append((k[0], off))
    def note(self, t, key):
        if self.lists: self.lists[-1][2].append((t, key))
    def string(self, t, s):
        if s not in self.strings:
            data = (s + '\0').encode('utf-16le')
            self.strings[s] = 6 + len(self.strbuf)
            self.strbuf += struct.pack('<HI', TAG_STRINGTABLE_ITEM, len(data)) + data
        self.tag(t, struct.pack('<I', self.strings[s]))
        assert all(ord(c) < 0x80 for c in s[:8]), 'index key: ASCII only'
        k = 0
        for c in s.upper()[:8].ljust(8, '\0'): k = (k << 8) | ord(c)
        self.note(t, k)
    def binary(self, t, data):
        assert len(data) % 2 == 0, 'odd binary size: padding unknown'
        self.tag(t, struct.pack('<I', len(data)) + data)
        if len(data) == 16:
            q0, q1 = struct.unpack('<QQ', data); self.note(t, q0 ^ q1)
    def dword(self, t, v):
        self.tag(t, struct.pack('<I', v))
    def declare_indexes(self, decl):   # SdbDeclareIndex x n + SdbCommitIndexes
        lst = self.begin(TAG_INDEXES)
        for which, key, n, unique in decl:
            i = self.begin(TAG_INDEX)
            self.tag(TAG_INDEX_TAG, struct.pack('<H', which)); self.tag(TAG_INDEX_KEY, struct.pack('<H', key))
            if unique: self.dword(TAG_INDEX_FLAGS, 1)
            bits = self.tag(TAG_INDEX_BITS, struct.pack('<I', n * 12) + bytes(n * 12))
            self.end(i)
            self.indexes.append(dict(which=which, key=key, n=n, bits=bits + 6, entries=[], on=False))
        self.end(lst)
    def close(self):                  # SdbCloseDatabaseWrite: fill the index tables, append the string table
        for ix in self.indexes:
            e = sorted(ix['entries']); assert len(e) <= ix['n']
            e = [(0, 0)] * (ix['n'] - len(e)) + e
            for j, (k, tid) in enumerate(e): struct.pack_into('<QI', self.b, ix['bits'] + j * 12, k, tid)
        self.b += struct.pack('<HI', TAG_STRINGTABLE, len(self.strbuf)) + self.strbuf
        return bytes(self.b)

def main(a):
    if len(a) not in (2, 3): sys.exit('Usage: sdbgen.py dbspec.ini out.sdb [out.reg]')
    ini = os.path.abspath(a[0]); secs = read_ini(ini); sdbname = os.path.basename(a[1])
    n = (len(secs) + 15) & ~15
    db = Db()
    db.declare_indexes([(TAG_MSI_TRANSFORM, TAG_NAME, n, True), (TAG_MSI_PACKAGE, TAG_MSI_PACKAGE_ID, n, False),
                        (TAG_MSI_PACKAGE, TAG_EXE_ID, n, True)])
    for ix in db.indexes: ix['on'] = True
    tid = {}
    dbl = db.begin(TAG_DATABASE)
    lib = db.begin(TAG_LIBRARY)
    for s, kv in secs.items():
        if 'transform' not in kv: sys.exit('Section %s does not specify file!' % s)
        path = os.path.join(os.path.dirname(ini), kv['transform'])
        fname = os.path.basename(path); name = os.path.splitext(fname)[0]
        if name.lower() in tid: continue
        f = db.begin(TAG_FILE); db.string(TAG_NAME, fname); db.binary(TAG_FILE_BITS, open(path, 'rb').read()); db.end(f)
        t = db.begin(TAG_MSI_TRANSFORM); db.string(TAG_NAME, name); db.string(TAG_MSI_TRANSFORM_FILE, fname)
        db.dword(TAG_MSI_TRANSFORM_TAGID, f); db.end(t)
        tid[name.lower()] = t
    db.end(lib)
    regi, regu = ['REGEDIT4\n\n'], ['REGEDIT4\n\n']
    key = 'HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Custom\\'
    for s, kv in secs.items():
        name = os.path.splitext(os.path.basename(kv['transform']))[0]
        app = kv.get('appname', s); pc = kv.get('productcode', '')
        g = uuid.UUID(pc)   # SdbGUIDFromString: {xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}
        assert pc.startswith('{') and pc.endswith('}') and len(pc) == 38, s
        p = db.begin(TAG_MSI_PACKAGE); db.string(TAG_NAME, s); db.string(TAG_APP_NAME, app)
        db.binary(TAG_MSI_PACKAGE_ID, g.bytes_le)
        r = db.begin(TAG_MSI_TRANSFORM_REF); db.string(TAG_NAME, name); db.dword(TAG_MSI_TRANSFORM_TAGID, tid[name.lower()])
        db.end(r); db.end(p)
        regi.append('[%s%s]\n"%s"="%s"\n\n' % (key, pc, sdbname, app))
        regu.append('[-%s%s]\n\n' % (key, pc))
    db.end(dbl)
    for ix in db.indexes: ix['on'] = False
    open(a[1], 'wb').write(db.close())
    if len(a) == 3:
        base = os.path.splitext(a[2])[0]
        for suf, txt in (('.i.reg', regi), ('.u.reg', regu)):
            open(base + suf, 'wb').write(''.join(txt).replace('\n', '\r\n').encode('cp1252'))

main(sys.argv[1:])
