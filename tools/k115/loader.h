/* Maps kstuff-dr-1.15's loader ELF into this process so its internal functions
 * can be called directly. Imports resolve to host libc by name, or to a stub. */
#ifndef LOADER_H
#define LOADER_H
#include <stdint.h>
#define K115_BASE 0x400000UL
/* Call before k115_load: resolve an import to this instead of host libc. */
void k115_import(const char *name, void *target);
int k115_load(const char *path);
void k115_patch_ret(uint64_t va);                 /* make a function return 0 */
void k115_patch_jump(uint64_t va, void *target);  /* redirect a function */
#define K115_FN(va) ((void *)(uintptr_t)(va))
#endif
