/* glob.h - pathname pattern matching; calls reach host libc */

#ifndef __GLOB_H
#define __GLOB_H

#ifdef _WIN32
#error "<glob.h> needs a POSIX host"
#endif

#include "stddef.h"

#pragma cccc link("c")

#ifdef __CCCC_GLOB_APPEND__
#define GLOB_APPEND (__CCCC_GLOB_APPEND__)
#endif
#ifdef __CCCC_GLOB_DOOFFS__
#define GLOB_DOOFFS (__CCCC_GLOB_DOOFFS__)
#endif
#ifdef __CCCC_GLOB_ERR__
#define GLOB_ERR (__CCCC_GLOB_ERR__)
#endif
#ifdef __CCCC_GLOB_MARK__
#define GLOB_MARK (__CCCC_GLOB_MARK__)
#endif
#ifdef __CCCC_GLOB_NOCHECK__
#define GLOB_NOCHECK (__CCCC_GLOB_NOCHECK__)
#endif
#ifdef __CCCC_GLOB_NOSORT__
#define GLOB_NOSORT (__CCCC_GLOB_NOSORT__)
#endif
#ifdef __CCCC_GLOB_NOESCAPE__
#define GLOB_NOESCAPE (__CCCC_GLOB_NOESCAPE__)
#endif
#ifdef __CCCC_GLOB_NOSPACE__
#define GLOB_NOSPACE (__CCCC_GLOB_NOSPACE__)
#endif
#ifdef __CCCC_GLOB_ABORTED__
#define GLOB_ABORTED (__CCCC_GLOB_ABORTED__)
#endif
#ifdef __CCCC_GLOB_NOMATCH__
#define GLOB_NOMATCH (__CCCC_GLOB_NOMATCH__)
#endif

#ifdef __APPLE__
typedef struct {
    size_t gl_pathc;
    int    gl_matchc;
    size_t gl_offs;
    int    gl_flags;
    char **gl_pathv;
    int  (*gl_errfunc)(const char *, int);
    void  *gl_closedir;
    void  *gl_readdir;
    void  *gl_opendir;
    void  *gl_lstat;
    void  *gl_stat;
} glob_t;
#else
typedef struct {
    size_t gl_pathc;
    char **gl_pathv;
    size_t gl_offs;
    int    gl_flags;
    void  *gl_closedir;
    void  *gl_readdir;
    void  *gl_opendir;
    void  *gl_lstat;
    void  *gl_stat;
} glob_t;
#endif

extern int  glob(const char *pattern, int flags,
                 int (*errfunc)(const char *, int), glob_t *pglob);
extern void globfree(glob_t *pglob);

#endif /* __GLOB_H */
