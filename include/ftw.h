/* ftw.h - file tree walk; calls reach host libc */

#ifndef __FTW_H
#define __FTW_H

#ifdef _WIN32
#error "<ftw.h> needs a POSIX host"
#endif

#include "sys/stat.h"

#pragma cccc link("c")

/* A native build replays <ftw.h>; glibc declares nftw only with XSI features. */
#define __CCCC_NEEDS_XSI 1

#ifdef __CCCC_FTW_F__
#define FTW_F (__CCCC_FTW_F__)
#endif
#ifdef __CCCC_FTW_D__
#define FTW_D (__CCCC_FTW_D__)
#endif
#ifdef __CCCC_FTW_DNR__
#define FTW_DNR (__CCCC_FTW_DNR__)
#endif
#ifdef __CCCC_FTW_DP__
#define FTW_DP (__CCCC_FTW_DP__)
#endif
#ifdef __CCCC_FTW_NS__
#define FTW_NS (__CCCC_FTW_NS__)
#endif
#ifdef __CCCC_FTW_SL__
#define FTW_SL (__CCCC_FTW_SL__)
#endif
#ifdef __CCCC_FTW_SLN__
#define FTW_SLN (__CCCC_FTW_SLN__)
#endif
#ifdef __CCCC_FTW_PHYS__
#define FTW_PHYS (__CCCC_FTW_PHYS__)
#endif
#ifdef __CCCC_FTW_MOUNT__
#define FTW_MOUNT (__CCCC_FTW_MOUNT__)
#endif
#ifdef __CCCC_FTW_DEPTH__
#define FTW_DEPTH (__CCCC_FTW_DEPTH__)
#endif
#ifdef __CCCC_FTW_CHDIR__
#define FTW_CHDIR (__CCCC_FTW_CHDIR__)
#endif

struct FTW {
    int base;
    int level;
};

extern int ftw(const char *path,
               int (*fn)(const char *, const struct stat *, int), int ndirs);
extern int nftw(const char *path,
                int (*fn)(const char *, const struct stat *, int, struct FTW *),
                int ndirs, int flags);

#endif /* __FTW_H */
