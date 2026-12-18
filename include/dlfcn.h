/* dlfcn.h - dynamic loading declarations for POSIX CCCC targets */

#ifndef __DLFCN_H
#define __DLFCN_H


/* RTLD_LAZY/RTLD_NOW/RTLD_LOCAL/RTLD_GLOBAL, and any of RTLD_NOLOAD/
 * RTLD_NODELETE/RTLD_FIRST/RTLD_DEEPBIND/RTLD_BINDING_MASK the host libdl
 * has, are derived from the real host <dlfcn.h> this cccc binary was built
 * against (init_dlfcn_macros(), src/core/preprocess.c) rather than hand-
 * transcribed here -- #1152 was exactly a hand-transcription bug: glibc's
 * RTLD_GLOBAL (0x100) was used unconditionally, but 0x100 is RTLD_FIRST on
 * macOS, a different flag entirely. A flag the host libdl doesn't have is
 * simply never injected, so using it here is a compile error rather than a
 * silently wrong integer.
 *
 * NOT provided: the dlsym() pseudo-handles (RTLD_NEXT/RTLD_DEFAULT/
 * RTLD_SELF/RTLD_MAIN_ONLY). cccc_rt_dlsym (src/core/vm.c) resolves its handle
 * argument through the VM's own dynamic-library registry, not a raw host
 * handle, so a pseudo-handle would behave differently between the VM and
 * a native build -- see docs/stdlib.md's <dlfcn.h> entry. */
#define RTLD_LAZY   __CCCC_RTLD_LAZY__
#define RTLD_NOW    __CCCC_RTLD_NOW__
#define RTLD_LOCAL  __CCCC_RTLD_LOCAL__
#define RTLD_GLOBAL __CCCC_RTLD_GLOBAL__
#ifdef __CCCC_RTLD_NOLOAD__
#define RTLD_NOLOAD __CCCC_RTLD_NOLOAD__
#endif
#ifdef __CCCC_RTLD_NODELETE__
#define RTLD_NODELETE __CCCC_RTLD_NODELETE__
#endif
#ifdef __CCCC_RTLD_FIRST__
#define RTLD_FIRST __CCCC_RTLD_FIRST__
#endif
#ifdef __CCCC_RTLD_DEEPBIND__
#define RTLD_DEEPBIND __CCCC_RTLD_DEEPBIND__
#endif
#ifdef __CCCC_RTLD_BINDING_MASK__
#define RTLD_BINDING_MASK __CCCC_RTLD_BINDING_MASK__
#endif

extern void *dlopen(const char *path, int mode);
extern void *dlsym(void *handle, const char *symbol);
extern int dlclose(void *handle);
extern char *dlerror(void);

#endif /* __DLFCN_H */
