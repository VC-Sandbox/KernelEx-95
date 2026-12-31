# Testing

The aim is simple: **a program under KernelEx 95 should get the same answers as on Windows 98 SE.** So the same
test program runs on both systems, and the two logs are compared. Most tests only log values. Some, such as `k98api.c` and
`k452test.c`, also have OK/FAIL lines; compare those with Windows 98 SE too.

## The test programs

They are in `verify/`. Each `k98*.c` covers one subject and writes a log, usually beside the program or in the current
folder. The comment at the top says what it measures and how to build it. Most build like this:

```bash
i686-w64-mingw32-gcc -Os -march=i486 -Wl,--subsystem,console:4.0 -Wl,--major-os-version,4 \
    -Wl,--disable-dynamicbase -o K98WT.EXE verify/k98wt.c
```

## Comparing

1. Run the program on Windows 98 SE, and on Windows 95 with KernelEx 95.
2. Compare the logs, for example with `diff`.
3. Look at every line that differs. Handles, addresses, dates and times always do. Anything else is a bug, or is already
   explained in [WIN95.md](../WIN95.md).

For functions Windows 98 SE lacks too, the reference is Windows 98 SE with the original KernelEx 4.5.2.

## Before a change goes in

- The tests for the changed part give Windows 98 SE's answers.
- Windows 98 SE with your build behaves as before. `k452test.c`, `k98api.c`, `k98aux.c`, `k98shlw.c` and `k98utf.c` cover most
  of it.
- Setups are tried in both orders: KernelEx 95 before Microsoft's updates, and after them.
- A few real programs from the [compatibility list](COMPATIBILITY.md) still run.

## Virtual machines

- QEMU, VMware and others work. Keep a snapshot of a clean system for each Windows version.
- On an AMD Zen 2 processor, and maybe others, Windows 9x crashes at random in virtual machines. Install
  [ZENFIX9X](https://github.com/VC-Sandbox/zenfix9x) first, or you will chase crashes that are not KernelEx 95's.
- Debug messages of the driver can be sent to QEMU's debug console, see
  [Diagnostics](../WIN95.md#diagnostics).
