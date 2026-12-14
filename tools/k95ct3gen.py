#!/usr/bin/env python3
"""k95ct3gen.py UnicodeData-2.1.9.txt PropList-2.1.9.txt OUT.h [K98CT3.LOG]

Builds the CT_CTYPE3 table KernelEx's GetStringTypeW/GetStringTypeExW answer with on Windows 95 when no SHLWAPI 5.0
(GetStringType3ExW, ordinal 35) is installed. The reference is what SHLWAPI 5.0 answers on Windows 98 SE, measured
for all 65536 UTF-16 code units with verify/k98ct3.c.

Input: the Unicode Character Database of Unicode 2.1 (Unicode, Inc.; free to use, copy and distribute under the
Unicode licence, see tools/unicode_LICENCE.txt):
  https://www.unicode.org/Public/2.1-Update4/UnicodeData-2.1.9.txt
  https://www.unicode.org/Public/2.1-Update4/PropList-2.1.9.txt
The raw files are not kept in the repository; their SHA-256 are checked below.

Rules (from the data):
  C3_SYMBOL     general category P*, S* or Z*, and the white-space controls U+0009..U+000D (PropList "White space");
                except: the dashes (PropList "Dash"), symbols (So) that have a compatibility decomposition (circled,
                parenthesized, squared forms), and modifier symbols (Sk) that are not a spacing clone of a diacritic
                (decomposition, followed down, does not start with U+0020).
  C3_HALFWIDTH  a character with a <narrow> decomposition, and the target of a <wide> decomposition.
  C3_FULLWIDTH  a character with a <wide> decomposition, and the target of a <narrow> decomposition.
  C3_KATAKANA   character name contains KATAKANA (not the CIRCLED KATAKANA symbols).
  C3_HIRAGANA   character name contains HIRAGANA; VERTICAL KANA REPEAT marks are both.
  C3_IDEOGRAPH  the CJK unified and compatibility ideographs.
Windows 98 SE's SHLWAPI 5.0 sets none of C3_NONSPACING, C3_DIACRITIC, C3_VOWELMARK, C3_KASHIDA, C3_LEXICAL, C3_ALPHA
and none of the surrogate bits for any character, so this table does not either.

These rules alone give 65338 of the 65536 answers of Windows 98 SE. The remaining 198 code units are listed in
MEASURED below, each with the value verify/k98ct3.c reads on Windows 98 SE; most of them show that Windows 98's
table follows Unicode 2.0 (no euro sign, U+FF9E/U+FF9F narrow forms of U+309B/U+309C, U+0E2F and U+3006 as symbols)
and that it leaves some blocks without symbols (Tibetan, parts of Letterlike Symbols). Every listed entry must change
the rule's answer; a stale entry stops the generator.

With K98CT3.LOG (the log verify/k98ct3.exe writes on Windows 98 SE) the result is compared with it code unit by code
unit and the generator fails on any difference.
"""
import hashlib, re, sys

SHA256 = {
    'UnicodeData-2.1.9.txt': '3dcee8b6b68151956fb799e4445c4e8948c0f4257d241b193ec3881b08c48137',
    'PropList-2.1.9.txt': 'c794fe1d60fbdb0ab8c76a151f56c3d4e51c57e0f779914a767f11bc213630f6',
}

SYMBOL, KATAKANA, HIRAGANA, HALFWIDTH, FULLWIDTH, IDEOGRAPH = 0x8, 0x10, 0x20, 0x40, 0x80, 0x100

# (first, last, value measured on Windows 98 SE, why the rules differ)
MEASURED = [
    (0x0027, 0x0027, 0x0040, 'apostrophe: no symbol (as the dashes)'),
    (0x00AD, 0x00AD, 0x0008, 'soft hyphen: a symbol although a dash'),
    (0x00B5, 0x00B5, 0x0008, 'micro sign: a symbol'),
    (0x01C0, 0x01C3, 0x0008, 'click letters: symbols'),
    (0x037A, 0x037A, 0x0008, 'Greek ypogegrammeni (Lm): a symbol'),
    (0x037E, 0x037E, 0x0000, 'Greek question mark: no symbol'),
    (0x0482, 0x0482, 0x0000, 'Cyrillic thousands sign: no symbol'),
    (0x055A, 0x055A, 0x0000, 'Armenian apostrophe: no symbol'),
    (0x0964, 0x0965, 0x0000, 'Devanagari danda: no symbol'),
    (0x0970, 0x0970, 0x0000, 'Devanagari abbreviation sign: no symbol'),
    (0x09F2, 0x09F3, 0x0000, 'Bengali rupee: no symbol'),
    (0x09FA, 0x09FA, 0x0000, 'Bengali isshar: no symbol'),
    (0x0B70, 0x0B70, 0x0000, 'Oriya isshar: no symbol'),
    (0x0E2F, 0x0E2F, 0x0008, 'Thai paiyannoi: a symbol (Po in Unicode 2.0)'),
    (0x0E46, 0x0E46, 0x0008, 'Thai maiyamok: a symbol'),
    (0x0F01, 0x0F17, 0x0000, 'Tibetan (added in Unicode 2.0): no symbols'),
    (0x0F1A, 0x0F1F, 0x0000, 'Tibetan'),
    (0x0F34, 0x0F34, 0x0000, 'Tibetan'),
    (0x0F36, 0x0F36, 0x0000, 'Tibetan'),
    (0x0F38, 0x0F38, 0x0000, 'Tibetan'),
    (0x0F3A, 0x0F3D, 0x0000, 'Tibetan'),
    (0x0F85, 0x0F85, 0x0000, 'Tibetan'),
    (0x10FB, 0x10FB, 0x0000, 'Georgian paragraph separator: no symbol'),
    (0x1FBE, 0x1FBE, 0x0008, 'Greek prosgegrammeni: a symbol'),
    (0x200C, 0x200C, 0x0008, 'zero width non-joiner: a symbol'),
    (0x2010, 0x2010, 0x0008, 'hyphen: a symbol although a dash'),
    (0x2018, 0x2019, 0x0088, 'single quotation marks: full-width (no <wide> decomposition)'),
    (0x201C, 0x201D, 0x0088, 'double quotation marks: full-width'),
    (0x2027, 0x2027, 0x0000, 'hyphenation point: no symbol'),
    (0x2043, 0x2043, 0x0000, 'hyphen bullet: no symbol'),
    (0x20AC, 0x20AC, 0x0000, 'euro sign (Unicode 2.1): unknown to the table'),
    (0x20D0, 0x20E1, 0x0008, 'combining marks for symbols: symbols'),
    (0x2104, 0x2104, 0x0000, 'letterlike symbols without decomposition: no symbol'),
    (0x2108, 0x2108, 0x0000, 'letterlike symbols'),
    (0x2114, 0x2114, 0x0000, 'letterlike symbols'),
    (0x211E, 0x211F, 0x0000, 'letterlike symbols'),
    (0x2123, 0x2123, 0x0000, 'letterlike symbols'),
    (0x2125, 0x2125, 0x0000, 'letterlike symbols'),
    (0x2127, 0x2127, 0x0000, 'letterlike symbols'),
    (0x2129, 0x2129, 0x0000, 'letterlike symbols'),
    (0x2132, 0x2132, 0x0000, 'letterlike symbols'),
    (0x2190, 0x2193, 0x0008, 'arrows: not full-width though targets of <narrow>'),
    (0x2212, 0x2212, 0x0008, 'minus sign: a symbol although a dash'),
    (0x221E, 0x221E, 0x0000, 'infinity: no symbol'),
    (0x2502, 0x2502, 0x0008, 'box drawing: not full-width though target of <narrow>'),
    (0x25A0, 0x25A0, 0x0008, 'black square: not full-width'),
    (0x25AD, 0x25AD, 0x0000, 'white rectangle: no symbol'),
    (0x25CB, 0x25CB, 0x0008, 'white circle: not full-width'),
    (0x25EF, 0x25EF, 0x0000, 'large circle: no symbol'),
    (0x3003, 0x3004, 0x0000, 'ditto mark, JIS symbol: no symbol'),
    (0x3005, 0x3005, 0x0100, 'ideographic iteration mark: ideograph'),
    (0x3006, 0x3007, 0x0008, 'ideographic closing mark, number zero: symbols (Unicode 2.0)'),
    (0x3036, 0x3036, 0x0008, 'circled postal mark: a symbol'),
    (0x3099, 0x309A, 0x0030, 'combining voiced marks: not full-width (Unicode 2.0: U+FF9E/U+FF9F narrow U+309B/U+309C)'),
    (0x309B, 0x309C, 0x00B0, 'voiced sound marks: full-width, no symbol (Unicode 2.0)'),
    (0x30FC, 0x30FC, 0x0030, 'prolonged sound mark: not full-width'),
    (0x3190, 0x3191, 0x0000, 'kanbun linking marks: no symbol'),
    (0x32C0, 0x32CB, 0x0008, 'ideographic telegraph symbols: symbols'),
    (0x3358, 0x3370, 0x0008, 'ideographic telegraph symbols'),
    (0x33E0, 0x33FE, 0x0008, 'ideographic telegraph symbols'),
    (0xFB29, 0xFB29, 0x0000, 'Hebrew alternative plus sign: no symbol'),
    (0xFF07, 0xFF07, 0x0080, 'full-width apostrophe: no symbol (as U+0027)'),
    (0xFF65, 0xFF65, 0x0048, 'half-width katakana middle dot: no katakana'),
    (0xFFE4, 0xFFE4, 0x0088, 'full-width broken bar: a symbol'),
    (0xFFE9, 0xFFEC, 0x0040, 'half-width arrows: no symbol'),
    (0xFFFC, 0xFFFD, 0x0000, 'object replacement, replacement character: no symbol'),
]


def read_ucd(path):
    rows = [l.rstrip('\r\n').split(';') for l in open(path, encoding='latin-1') if l.strip()]
    d = {}
    i = 0
    while i < len(rows):
        r = rows[i]
        c = int(r[0], 16)
        if r[1].endswith(', First>'):
            last = int(rows[i + 1][0], 16)
            for x in range(c, last + 1):
                d[x] = (r[1][1:-8].upper(), r[2], '')
            i += 2
            continue
        d[c] = (r[1], r[2], r[5])
        i += 1
    return d


def read_prop(path, name):
    s, on = set(), False
    for l in open(path, encoding='latin-1'):
        if l.startswith('Property dump'):
            on = ('(%s)' % name) in l
            continue
        if on and l.strip() and not l.startswith('*'):
            a = l.split()[0]
            if '..' in a:
                x, y = a.split('..')
                s.update(range(int(x, 16), int(y, 16) + 1))
            else:
                s.add(int(a, 16))
    return s


def rules(d, dash, white):
    def spacing_clone(c):
        dec = d[c][2].split()
        if dec and dec[0].startswith('<'):
            dec = dec[1:]
        if not dec:
            return False
        return dec[0] == '0020' or spacing_clone(int(dec[0], 16))

    t = [0] * 65536
    for c, (name, cat, dec) in d.items():
        if dec.startswith('<wide>'):
            t[c] |= FULLWIDTH
            t[int(dec.split()[1], 16)] |= HALFWIDTH
        elif dec.startswith('<narrow>'):
            t[c] |= HALFWIDTH
            t[int(dec.split()[1], 16)] |= FULLWIDTH
    for c, (name, cat, dec) in d.items():
        v = 0
        if (cat[0] in 'PSZ' or (cat == 'Cc' and c in white)) and c not in dash \
                and not (cat == 'So' and dec.startswith('<')) and not (cat == 'Sk' and not spacing_clone(c)):
            v |= SYMBOL
        if 'KATAKANA' in name and not name.startswith('CIRCLED'):
            v |= KATAKANA
        if 'HIRAGANA' in name:
            v |= HIRAGANA
        if 'VERTICAL KANA REPEAT' in name:
            v |= KATAKANA | HIRAGANA
        if name.startswith('CJK') and 'IDEOGRAPH' in name:
            v |= IDEOGRAPH
        t[c] |= v
    return t


def read_log(path):
    t, seen = [None] * 65536, False
    for l in open(path, encoding='latin-1'):
        l = l.strip()
        if l == 'CT_CTYPE3':
            seen = True
            continue
        m = re.match(r'([0-9a-f]{4})-([0-9a-f]{4}) ([0-9a-f]{4})$', l)
        if seen and m:
            a, b, v = (int(x, 16) for x in m.groups())
            for c in range(a, b + 1):
                t[c] = v
    if None in t:
        sys.exit('%s: not a complete k98ct3 log' % path)
    return t


def main():
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    ucd, prop, outp = sys.argv[1:4]
    for p in (ucd, prop):
        h = hashlib.sha256(open(p, 'rb').read()).hexdigest()
        base = p.replace('\\', '/').split('/')[-1]
        if SHA256.get(base) != h:
            sys.exit('%s: not the expected Unicode 2.1.9 file (SHA-256 %s)' % (p, h))
    d = read_ucd(ucd)
    t = rules(d, read_prop(prop, 'Dash'), read_prop(prop, 'White space'))
    ruled = list(t)
    for a, b, v, why in MEASURED:
        if all(ruled[c] == v for c in range(a, b + 1)):
            sys.exit('stale MEASURED entry %04X-%04X (%s): the rules already give %04x' % (a, b, why, v))
        for c in range(a, b + 1):
            t[c] = v
    nmeasured = sum(1 for c in range(65536) if t[c] != ruled[c])
    print('k95ct3gen: rules alone %d of 65536, %d code units measured on Windows 98 SE' % (65536 - nmeasured, nmeasured))
    if len(sys.argv) == 5:
        ref = read_log(sys.argv[4])
        rule_ok = sum(1 for c in range(65536) if ruled[c] == ref[c])
        diff = [c for c in range(65536) if t[c] != ref[c]]
        print('k95ct3gen: vs %s: rules alone %d, table %d of 65536' % (sys.argv[4], rule_ok, 65536 - len(diff)))
        if diff:
            sys.exit('differs at ' + ' '.join('%04X' % c for c in diff[:40]))
    runs = []
    for c in range(65536):
        if not runs or runs[-1][1] != t[c]:
            runs.append((c, t[c]))
    out = ['/* GENERATED by tools/k95ct3gen.py - do not edit. Windows 95 port (GPL v2). */',
           '/* CT_CTYPE3 as SHLWAPI 5.0 (GetStringType3ExW) answers on Windows 98 SE: rules over the Unicode 2.1.9',
           '   Character Database (Copyright (c) 1991-1999 Unicode, Inc., see tools/unicode_LICENCE.txt) plus the',
           '   %d code units measured on Windows 98 SE with verify/k98ct3.c. Runs: first code unit, C3_* value. */' % nmeasured,
           '#define CT3_NRUNS %d' % len(runs),
           'static const WORD ct3_first[CT3_NRUNS] = {']
    def emit(items):
        line = '\t'
        for item in items:
            if len(line) + len(item) > 116:
                out.append(line.rstrip())
                line = '\t'
            line += item + ' '
        out.append(line.rstrip())
        out.append('};')
    emit(['0x%04x,' % c for c, v in runs])
    out.append('static const WORD ct3_value[CT3_NRUNS] = {')
    emit(['0x%04x,' % v for c, v in runs])
    out += ['',
            '/* the C3_* value of code unit c: the value of the last run whose first code unit is <= c */',
            'static WORD ct3_lookup(WCHAR c)',
            '{',
            '\tint lo = 0, hi = CT3_NRUNS - 1;',
            '\twhile (lo < hi)',
            '\t{',
            '\t\tint mid = (lo + hi + 1) >> 1;',
            '\t\tif (ct3_first[mid] <= c)',
            '\t\t\tlo = mid;',
            '\t\telse',
            '\t\t\thi = mid - 1;',
            '\t}',
            '\treturn ct3_value[lo];',
            '}']
    open(outp, 'w', newline='\n').write('\n'.join(out) + '\n')
    print('k95ct3gen: %d runs -> %s' % (len(runs), outp))


if __name__ == '__main__':
    main()
