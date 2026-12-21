/* sys/types.h - POSIX system types, matching the host's widths */

#ifndef __SYS_TYPES_H
#define __SYS_TYPES_H

#ifdef _WIN32
#error "<sys/types.h> needs a POSIX host"
#endif

#include "stddef.h"

#ifdef __APPLE__
typedef int                dev_t;
typedef unsigned long long ino_t;
typedef unsigned short     mode_t;
typedef unsigned short     nlink_t;
typedef int                blksize_t;
typedef long long          blkcnt_t;
typedef long long          off_t;
#else
typedef unsigned long dev_t;
typedef unsigned long ino_t;
typedef unsigned int  mode_t;
#if defined(__aarch64__)
typedef unsigned int nlink_t;
typedef int          blksize_t;
#else
typedef unsigned long nlink_t;
typedef long          blksize_t;
#endif
typedef long blkcnt_t;
typedef long off_t;
#endif

typedef unsigned int uid_t;
typedef unsigned int gid_t;
typedef int          pid_t;
typedef unsigned int id_t;
typedef unsigned int useconds_t;
typedef long         ssize_t;

typedef int          clockid_t;

#endif /* __SYS_TYPES_H */
