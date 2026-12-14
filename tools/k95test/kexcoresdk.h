/* tools/k95test: stand-in for common/kexcoresdk.h when k95 sources are built into host test programs (wine).
 * Only the process storage functions the tested files use; k95rntest.c defines them. (GPL v2) */
#ifndef K95TEST_KEXCORESDK_H
#define K95TEST_KEXCORESDK_H
extern "C" int kexPsAllocIndex(void);
extern "C" void* kexPsGetValue(int index);
extern "C" int kexPsSetValue(int index, void* value);
#endif
