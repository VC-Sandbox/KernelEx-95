#!/usr/bin/env python3
"""cpu486check.py [--allow FILE:FUNCTION:WHAT]... BINARY...: no instruction a 486 lacks.

KernelEx runs on every CPU Windows 9x runs on, the 486 included (with or without CPUID). Each BINARY is
disassembled - a .dll with llvm-objdump (OBJDUMP, AT&T syntax), a Watcom .obj with wdis (WDIS, Intel syntax; LE
VxDs cannot be read by llvm-objdump, and VxDs link no libraries, so their objects are all their code) - and every
instruction a 486 does not have is reported:
  P5:  cpuid, cmpxchg8b, rdtsc, rdmsr, wrmsr, rsm, CR4
  P6+: cmov*, fcmov*, fcomi/fucomi (both forms), ud0/1/2, multi-byte NOP (0F 1F), sysenter/sysexit, rdpmc,
       syscall/sysret, rdtscp
  MMX/3DNow (any MM register, emms, femms, pf*), SSE and later (any XMM register, mxcsr, prefetch*, fences,
       movnti, clflush, fxsave/fxrstor, fisttp, popcnt/lzcnt/tzcnt/movbe/rdrand/rdseed/crc32, xgetbv, endbr32)
  undecodable bytes in a DLL's code ((bad)/<unknown>)
'pause' (F3 90) is allowed: older CPUs run it as NOP.

Code that runs only after a CPUID check is allowed per function: --allow kexbases.dll:__Z11get_cpuinfov:cpuid
(WHAT is a mnemonic or a class: sse, mmx, cr4, nop; FUNCTION may be *). Exit status 1 on anything else."""
import os, re, subprocess, sys

BAD_MNEM = re.compile(r'(cpuid|cmpxchg8b|rdtscp?|rdmsr|wrmsr|rsm|rdpmc|sysenter|sysexitl?|syscall|sysretl?|ud[012]'
                      r'|cmov[a-z]+|fcmov[a-z]+|fu?com(i|pi|ip)|emms|femms|pf[a-z0-9]+|pavgusb|pi2f[dw]|pmulhrw|pswapd'
                      r'|prefetch[a-z0-9]*|[slm]fence|movnti[lq]?|clflush(opt)?|fxsave|fxrstor|(ld|st)mxcsr'
                      r'|fisttp[a-z]*|(popcnt|lzcnt|tzcnt|movbe|rdrand|rdseed)[lwq]?|crc32[bwlq]?|xgetbv|endbr32)')
PREFIXES = {'rep', 'repe', 'repz', 'repne', 'repnz', 'lock', 'data16', 'addr16', 'cs', 'ds', 'es', 'ss', 'fs', 'gs'}

def tool(env, default):
    return os.environ.get(env, default)

def disassemble(path):
    """yield (function, address, bytes, mnemonic, operands) for every instruction"""
    if path.lower().endswith('.obj'):
        out = subprocess.run([tool('WDIS', 'wdis'), path], capture_output=True, text=True, check=True).stdout
        func = '?'
        for line in out.splitlines():
            m = re.match(r'^[0-9A-F]{4,8}\t+([A-Za-z_][\w@$?]*):\s*$', line)   # routine label (L$n: local)
            if m and not m.group(1).startswith('L$'):
                func = m.group(1); continue
            m = re.match(r'^([0-9A-F]{4,8})  ((?:[0-9A-F]{2} )*[0-9A-F]{2})\t+(\S+)\s*(.*)$', line)
            if m:
                yield func, m.group(1), m.group(2).lower(), m.group(3).lower(), m.group(4).strip().lower()
    else:
        out = subprocess.run([tool('OBJDUMP', 'llvm-objdump'), '-d', path], capture_output=True, text=True,
                             check=True).stdout
        func = '?'
        for line in out.splitlines():
            m = re.match(r'^[0-9a-f]+ <(.+)>:$', line)
            if m:
                func = m.group(1); continue
            m = re.match(r'^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )*[0-9a-f]{2})\s*(?:\t(.*))?$', line)
            if m:
                words = (m.group(3) or '').split()
                while words and words[0] in PREFIXES:
                    words = words[1:]
                mnem = words[0] if words else ''
                yield func, m.group(1), m.group(2), mnem, ' '.join(words[1:])

def classify(byts, mnem, ops):
    """the class of a non-486 instruction, or None"""
    b = byts.split()
    while b and b[0] in ('66', '67', 'f2', 'f3', '2e', '3e', '26', '36', '64', '65'):
        b = b[1:]
    if b[:2] == ['0f', '1f'] or (mnem.startswith('nop') and ops):
        return 'nop'
    if mnem in ('(bad)', '<unknown>'):
        return 'undecodable'
    if re.search(r'\bxmm[0-9]+\b', ops) or 'mxcsr' in mnem:
        return 'sse'
    if re.search(r'\bmm[0-7]\b', ops):
        return 'mmx'
    if re.search(r'\bcr4\b', ops):
        return 'cr4'
    if BAD_MNEM.fullmatch(mnem):
        return mnem
    return None

def main(argv):
    allow, files = [], []
    it = iter(argv)
    for a in it:
        if a == '--allow':
            allow.append(next(it).split(':', 2))
        else:
            files.append(a)
    bad = 0
    for path in files:
        base = os.path.basename(path).lower()
        hits, allowed = [], 0
        for func, addr, byts, mnem, ops in disassemble(path):
            what = classify(byts, mnem, ops)
            if not what:
                continue
            if any(f.lower() == base and fn in ('*', func) and w in (what, mnem) for f, fn, w in allow):
                allowed += 1
            else:
                hits.append('  %s <%s>: %s %s %s' % (addr, func, byts, mnem, ops))
        print('%s: %d non-486 instructions%s' % (path, len(hits), ' (%d allowed, after a CPUID check)' % allowed
                                                 if allowed else ''))
        for h in hits[:10]:
            print(h)
        bad += len(hits)
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
