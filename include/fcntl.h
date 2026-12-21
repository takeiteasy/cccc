/* fcntl.h - POSIX file control; calls reach host libc */

#ifndef __FCNTL_H
#define __FCNTL_H

#ifdef _WIN32
#error "<fcntl.h> needs a POSIX host"
#endif

#include "sys/types.h"
#include "sys/stat.h"

#pragma cccc link("c")

#ifdef __CCCC_O_RDONLY__
#define O_RDONLY __CCCC_O_RDONLY__
#endif
#ifdef __CCCC_O_WRONLY__
#define O_WRONLY __CCCC_O_WRONLY__
#endif
#ifdef __CCCC_O_RDWR__
#define O_RDWR __CCCC_O_RDWR__
#endif
#ifdef __CCCC_O_ACCMODE__
#define O_ACCMODE __CCCC_O_ACCMODE__
#endif
#ifdef __CCCC_O_CREAT__
#define O_CREAT __CCCC_O_CREAT__
#endif
#ifdef __CCCC_O_EXCL__
#define O_EXCL __CCCC_O_EXCL__
#endif
#ifdef __CCCC_O_NOCTTY__
#define O_NOCTTY __CCCC_O_NOCTTY__
#endif
#ifdef __CCCC_O_TRUNC__
#define O_TRUNC __CCCC_O_TRUNC__
#endif
#ifdef __CCCC_O_APPEND__
#define O_APPEND __CCCC_O_APPEND__
#endif
#ifdef __CCCC_O_NONBLOCK__
#define O_NONBLOCK __CCCC_O_NONBLOCK__
#endif
#ifdef __CCCC_O_SYNC__
#define O_SYNC __CCCC_O_SYNC__
#endif
#ifdef __CCCC_O_DSYNC__
#define O_DSYNC __CCCC_O_DSYNC__
#endif
#ifdef __CCCC_O_RSYNC__
#define O_RSYNC __CCCC_O_RSYNC__
#endif
#ifdef __CCCC_O_CLOEXEC__
#define O_CLOEXEC __CCCC_O_CLOEXEC__
#endif
#ifdef __CCCC_O_DIRECTORY__
#define O_DIRECTORY __CCCC_O_DIRECTORY__
#endif
#ifdef __CCCC_O_NOFOLLOW__
#define O_NOFOLLOW __CCCC_O_NOFOLLOW__
#endif

#ifdef __CCCC_F_DUPFD__
#define F_DUPFD __CCCC_F_DUPFD__
#endif
#ifdef __CCCC_F_DUPFD_CLOEXEC__
#define F_DUPFD_CLOEXEC __CCCC_F_DUPFD_CLOEXEC__
#endif
#ifdef __CCCC_F_GETFD__
#define F_GETFD __CCCC_F_GETFD__
#endif
#ifdef __CCCC_F_SETFD__
#define F_SETFD __CCCC_F_SETFD__
#endif
#ifdef __CCCC_F_GETFL__
#define F_GETFL __CCCC_F_GETFL__
#endif
#ifdef __CCCC_F_SETFL__
#define F_SETFL __CCCC_F_SETFL__
#endif
#ifdef __CCCC_F_GETLK__
#define F_GETLK __CCCC_F_GETLK__
#endif
#ifdef __CCCC_F_SETLK__
#define F_SETLK __CCCC_F_SETLK__
#endif
#ifdef __CCCC_F_SETLKW__
#define F_SETLKW __CCCC_F_SETLKW__
#endif
#ifdef __CCCC_F_RDLCK__
#define F_RDLCK __CCCC_F_RDLCK__
#endif
#ifdef __CCCC_F_WRLCK__
#define F_WRLCK __CCCC_F_WRLCK__
#endif
#ifdef __CCCC_F_UNLCK__
#define F_UNLCK __CCCC_F_UNLCK__
#endif
#ifdef __CCCC_FD_CLOEXEC__
#define FD_CLOEXEC __CCCC_FD_CLOEXEC__
#endif

#ifdef __CCCC_AT_FDCWD__
#define AT_FDCWD __CCCC_AT_FDCWD__
#endif
#ifdef __CCCC_AT_SYMLINK_NOFOLLOW__
#define AT_SYMLINK_NOFOLLOW __CCCC_AT_SYMLINK_NOFOLLOW__
#endif
#ifdef __CCCC_AT_REMOVEDIR__
#define AT_REMOVEDIR __CCCC_AT_REMOVEDIR__
#endif
#ifdef __CCCC_AT_EACCESS__
#define AT_EACCESS __CCCC_AT_EACCESS__
#endif

#ifdef __APPLE__
struct flock {
    off_t l_start;
    off_t l_len;
    pid_t l_pid;
    short l_type;
    short l_whence;
};
#else
struct flock {
    short l_type;
    short l_whence;
    off_t l_start;
    off_t l_len;
    pid_t l_pid;
};
#endif

extern int open(const char *path, int oflag, ...);
extern int openat(int fd, const char *path, int oflag, ...);
extern int creat(const char *path, mode_t mode);
extern int fcntl(int fd, int cmd, ...);

#endif /* __FCNTL_H */
