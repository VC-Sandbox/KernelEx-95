#!/usr/bin/env python3
"""
k95locgen.py S98.log[,S98b.log...] W95.log[,W95b.log...] OUT.h [S98VALS.log,...] - generates apilibs/kexbases/k95/k95loctab.h, Windows 98 SE's locale
answers that Windows 95's differ from, for KernelEx's locale functions on Windows 95 (apilibs/kexbases/k95/k95_locale.c).

Inputs are logs of verify/k98loc.c: one or more (comma-separated) from stock Windows 98 SE, W95.log from Windows 95
with KernelEx disabled for the probe (95's own answers). Only these measured answers are used - no Microsoft file is
read. Written out:
  - every GetLocaleInfoA(LCID, LCTYPE | LOCALE_NOUSEROVERRIDE) answer 98 SE gives where 95 gives another one or none
    (the bytes are in the locale's own ANSI code page on both systems, so they do not depend on the system's);
    LOCALE_FONTSIGNATURE only where both logs hold it whole (the probe prints it in hex); left out: strings the log
    cannot hold exactly (length mismatch; LOCALE_SCOUNTRY and 1013h return the length plus 2 on 98 SE and 95 alike,
    which is kept);
  - the LCIDs IsValidLocale(LCID_SUPPORTED) accepts on one system only;
  - the order of 98 SE's EnumSystemLocalesA(LCID_SUPPORTED) list, and the LCIDs it has and 95's lacks.
With several 98 SE logs: a value is taken when the logs that hold it agree; an LCID whose IsValidLocale(LCID_SUPPORTED)
answer differs between the 98 SE logs is left to 95 entirely (validity and values). French Monaco 180C was refused
only in the first parity-1 run (s98, round-1 probe) and valid in every fresh-boot run since (s98b = s98r, s98e,
s98f), so the table is now generated from s98r + s98f; EnumSystemLocalesA lists it in neither of its lists.
Answers 95 gives and 98 SE does not are not in the table: in the 98 SE logs every locale of a primary language from 11h
up answers nothing at all (Japanese, Russian, ...), even dumped by a child process of its own and in the range runs
(k98loc_r11/r13/r19/r20); this generator reports them. Parity round 12 showed why: the probe fills KERNEL32's shared
NLS heap (32 KB on 98 SE) before it reaches them, so they are not a rule of 98 SE and k95_locale.c no longer copies it
(95 answers them with its own data); likewise the "removed" list (Serbian Latin 081A) is only used for
EnumSystemLocalesA, whose 98 SE lists come from the registry.

Parity round 13: more 95 logs after the first add 95's values only (for a locale the first one has none of, its
heap being full: u95n has Dutch ... Serbian Cyrillic); the validity and EnumSystemLocalesA lists stay the first's.
S98VALS logs (fresh-boot runs whose heap probe had made the nodes of 040B ... 0401 first: s98n, s98r10) add 98 SE's
values only, and only for a locale the main 98 logs answered nothing for (Macedonian 042F in full, the new LCTYPEs
of Dutch, Norwegian, Polish, Russian, Swedish, Turkish, Serbian Cyrillic); where those logs disagree, nothing.

  python3 -I tools/k95locgen.py logs/s98r/k98loc.log,logs/s98f/k98loc.log \
      logs/u95b/k98loc_off.log,logs/u95n/k98loc_off.log apilibs/kexbases/k95/k95loctab.h \
      logs/s98n/k98loc.log,logs/s98r10/k98loc.log
"""
import re, sys

FONTSIG = 0x58


def parse(path):
    data = open(path, 'rb').read().replace(b'\r\n', b'\n')
    vals, valid, enum = {}, {}, {}
    for raw in data.split(b'\n'):
        s = raw.decode('latin-1')
        m = re.match(r" ([0-9a-f]{4}) ([0-9a-f]{3,4}) A (\d+) hex((?: [0-9a-f]{2})*)$", s)
        if m:
            b = bytes(int(x, 16) for x in m.group(4).split())
            vals[(int(m.group(1), 16), int(m.group(2), 16))] = (int(m.group(3)), b, True)
            continue
        m = re.match(r" ([0-9a-f]{4}) ([0-9a-f]{3,4}) A (\d+) '(.*)'$", s)
        if m:
            b = m.group(4).encode('latin-1')
            vals[(int(m.group(1), 16), int(m.group(2), 16))] = (int(m.group(3)), b, False)
            continue
        m = re.match(r"valid ([0-9a-f]{4}) sup (\d) inst (\d)", s)
        if m:
            valid[int(m.group(1), 16)] = (int(m.group(2)), int(m.group(3)))
            continue
        m = re.match(r"EnumSystemLocalesA (installed|supported):(.*)$", s)
        if m:
            enum[m.group(1)] = [int(x, 16) for x in m.group(2).split()]
    return vals, valid, enum


def cstr(b):
    out = '"'
    for c in b:
        if 32 <= c < 127 and c not in (34, 92, 63):
            out += chr(c)
        else:
            out += '\\%03o' % c
    return out + '"'


def merge_vals(paths, what):
    """values of several logs: a value where the logs that hold it agree (they disagree: reported, left out)"""
    out, bad = {}, []
    sets = [parse(x)[0] for x in paths]
    for k in sorted({k for v in sets for k in v}):
        got = {v[k] for v in sets if k in v and (k[1] != FONTSIG or v[k][2])}
        if len(got) > 1:
            bad.append(k)
        elif got:
            out[k] = got.pop()
    if bad:
        print('%s logs disagree on (left out):' % what, ' '.join('%04x/%x' % k for k in bad))
    return out


def main():
    s98s, w95, outp = sys.argv[1:4]
    logs = [parse(x) for x in s98s.split(',')]
    w95s = w95.split(',')
    wv, wvalid, wenum = parse(w95s[0])
    if len(w95s) > 1:
        # more 95 logs: values only (a locale the first one has none for because 95's NLS heap was full)
        more = merge_vals(w95s, '95')
        for k in more:
            wv.setdefault(k, more[k])
    extra = merge_vals(sys.argv[4].split(','), '98 SE values-only') if len(sys.argv) > 4 else {}
    # LCIDs IsValidLocale(LCID_SUPPORTED) answers differently in the 98 SE logs: left to 95
    unstable = sorted({lc for v in logs for lc in v[1]
                       if len({l[1].get(lc, (0, 0))[0] for l in logs}) > 1})
    svalid = logs[0][1]
    senum = logs[0][2]
    for l in logs[1:]:
        if l[2] != senum:
            sys.exit('the 98 SE logs list different EnumSystemLocalesA entries')
    sv, conflicts = {}, []
    for k in sorted({k for l in logs for k in l[0]}):
        got = {l[0][k] for l in logs if k in l[0] and (k[1] != FONTSIG or l[0][k][2])}
        if len(got) > 1:
            conflicts.append(k)
        elif got:
            sv[k] = got.pop()
    # values-only 98 SE logs: the locales the main logs answered nothing for (their NLS heap was full first)
    have = {k[0] for k in sv}
    for k in extra:
        if k[0] not in have:
            sv[k] = extra[k]
    rows, skipped = [], []
    for (lc, t), (n, b, hexed) in sorted(sv.items()):
        if lc in unstable:
            continue
        w = wv.get((lc, t))
        if t == FONTSIG:
            # binary: only when both logs hold it whole (hex), copied as n bytes
            if not hexed or n != len(b) or (w and not w[2]):
                continue
            if w and w[1] == b and w[0] == n:
                continue
            rows.append((lc, t, n, b))
            continue
        if n not in (len(b) + 1, len(b) + 2):   # LOCALE_SCOUNTRY and 1013h count one more on both systems
            skipped.append((lc, t))
            continue
        if w and w[1] == b and w[0] == n:
            continue
        rows.append((lc, t, n, b))
    silent = sorted({lc for lc in wvalid if wvalid[lc][0] and not any(k[0] == lc for k in sv)
                     and any(k[0] == lc for k in wv)})
    added = sorted(lc for lc in svalid if svalid[lc][0] and not (wvalid.get(lc, (0, 0))[0]) and lc not in unstable)
    removed = sorted(lc for lc in wvalid if wvalid[lc][0] and not (svalid.get(lc, (0, 0))[0]) and lc not in unstable)
    master = senum['supported']
    enum_added = [lc for lc in master if lc not in wenum['supported']]
    lines = ['/* GENERATED by tools/k95locgen.py from verify/k98loc.c logs (Windows 98 SE, and Windows 95 with',
             ' * KernelEx off) - do not edit. Windows 95 port (GPL v2). Measured answers only, no Microsoft file. */',
             '/* GetLocaleInfoA(LCID, LCTYPE | LOCALE_NOUSEROVERRIDE) strings of 98 SE that 95 lacks or answers',
             ' * differently, sorted by LCID and LCTYPE; bytes in the locale\'s ANSI code page; n is the length the',
             ' * function returns (the string, its zero and, for LOCALE_SCOUNTRY and 1013h, one zero more - as 95;',
             ' * for LOCALE_FONTSIGNATURE 58h the n bytes of the binary value) */',
             'typedef struct { unsigned short lcid, type, n; const char* s; } k95loc_val;',
             '#define K95LOC_NVALS %d' % len(rows),
             'static const k95loc_val k95loc_vals[K95LOC_NVALS] = {']
    for lc, t, n, b in rows:
        lines.append('\t{ 0x%04x, 0x%04x, %d, %s },' % (lc, t, n, cstr(b)))
    lines += ['};',
              '/* IsValidLocale(LCID_SUPPORTED): accepted by 98 SE only / by 95 only */',
              '#define K95LOC_NADDED %d' % len(added),
              'static const unsigned short k95loc_added[K95LOC_NADDED] = { %s };' % ', '.join('0x%04x' % x for x in added),
              '#define K95LOC_NREMOVED %d' % len(removed),
              'static const unsigned short k95loc_removed[K95LOC_NREMOVED ? K95LOC_NREMOVED : 1] = { %s };'
              % (', '.join('0x%04x' % x for x in removed) or '0'),
              '/* EnumSystemLocalesA(LCID_SUPPORTED) of 98 SE in its order, and the entries 95\'s list lacks */',
              '#define K95LOC_NORDER %d' % len(master),
              'static const unsigned short k95loc_order[K95LOC_NORDER] = {']
    for i in range(0, len(master), 12):
        lines.append('\t' + ' '.join('0x%04x,' % x for x in master[i:i + 12]))
    lines += ['};',
              '#define K95LOC_NENUMADDED %d' % len(enum_added),
              'static const unsigned short k95loc_enumadded[K95LOC_NENUMADDED] = { %s };'
              % ', '.join('0x%04x' % x for x in enum_added)]
    open(outp, 'w', newline='\n').write('\n'.join(lines) + '\n')
    print('%d values, %d skipped (length), added %s, removed %s, enum added %s' % (
        len(rows), len(skipped), ['%04x' % x for x in added], ['%04x' % x for x in removed],
        ['%04x' % x for x in enum_added]))
    print('LCIDs 95 answers and 98 SE does not (left to 95):', ' '.join('%04x' % x for x in silent))
    print('LCIDs whose validity differs between the 98 SE logs (left to 95):', ' '.join('%04x' % x for x in unstable))
    print('values the 98 SE logs disagree on (left out):', ' '.join('%04x/%x' % k for k in conflicts))


main()
