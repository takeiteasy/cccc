/* sys/stat.h - file status; calls reach host libc */

#ifndef __SYS_STAT_H
#define __SYS_STAT_H

#ifdef _WIN32
#error "<sys/stat.h> needs a POSIX host"
#endif

#include "sys/types.h"
#include "time.h"

#pragma cccc link("c")

#ifdef __APPLE__
struct stat {
    dev_t           st_dev;
    mode_t          st_mode;
    nlink_t         st_nlink;
    ino_t           st_ino;
    uid_t           st_uid;
    gid_t           st_gid;
    dev_t           st_rdev;
    struct timespec st_atimespec;
    struct timespec st_mtimespec;
    struct timespec st_ctimespec;
    struct timespec st_birthtimespec;
    off_t           st_size;
    blkcnt_t        st_blocks;
    blksize_t       st_blksize;
    unsigned int    st_flags;
    unsigned int    st_gen;
    int             st_lspare;
    long long       st_qspare[2];
};
#define st_atime st_atimespec.tv_sec
#define st_mtime st_mtimespec.tv_sec
#define st_ctime st_ctimespec.tv_sec
#elif defined(__x86_64__)
struct stat {
    dev_t           st_dev;
    ino_t           st_ino;
    nlink_t         st_nlink;
    mode_t          st_mode;
    uid_t           st_uid;
    gid_t           st_gid;
    int             __pad0;
    dev_t           st_rdev;
    off_t           st_size;
    blksize_t       st_blksize;
    blkcnt_t        st_blocks;
    struct timespec st_atim;
    struct timespec st_mtim;
    struct timespec st_ctim;
    long            __glibc_reserved[3];
};
#define st_atime st_atim.tv_sec
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec
#else
struct stat {
    dev_t           st_dev;
    ino_t           st_ino;
    mode_t          st_mode;
    nlink_t         st_nlink;
    uid_t           st_uid;
    gid_t           st_gid;
    dev_t           st_rdev;
    dev_t           __pad1;
    off_t           st_size;
    blksize_t       st_blksize;
    int             __pad2;
    blkcnt_t        st_blocks;
    struct timespec st_atim;
    struct timespec st_mtim;
    struct timespec st_ctim;
    int             __glibc_reserved[2];
};
#define st_atime st_atim.tv_sec
#define st_mtime st_mtim.tv_sec
#define st_ctime st_ctim.tv_sec
#endif

#ifdef __CCCC_S_IFMT__
#define S_IFMT __CCCC_S_IFMT__
#endif
#ifdef __CCCC_S_IFSOCK__
#define S_IFSOCK __CCCC_S_IFSOCK__
#endif
#ifdef __CCCC_S_IFLNK__
#define S_IFLNK __CCCC_S_IFLNK__
#endif
#ifdef __CCCC_S_IFREG__
#define S_IFREG __CCCC_S_IFREG__
#endif
#ifdef __CCCC_S_IFBLK__
#define S_IFBLK __CCCC_S_IFBLK__
#endif
#ifdef __CCCC_S_IFDIR__
#define S_IFDIR __CCCC_S_IFDIR__
#endif
#ifdef __CCCC_S_IFCHR__
#define S_IFCHR __CCCC_S_IFCHR__
#endif
#ifdef __CCCC_S_IFIFO__
#define S_IFIFO __CCCC_S_IFIFO__
#endif
#ifdef __CCCC_S_ISUID__
#define S_ISUID __CCCC_S_ISUID__
#endif
#ifdef __CCCC_S_ISGID__
#define S_ISGID __CCCC_S_ISGID__
#endif
#ifdef __CCCC_S_ISVTX__
#define S_ISVTX __CCCC_S_ISVTX__
#endif
#ifdef __CCCC_S_IRWXU__
#define S_IRWXU __CCCC_S_IRWXU__
#endif
#ifdef __CCCC_S_IRUSR__
#define S_IRUSR __CCCC_S_IRUSR__
#endif
#ifdef __CCCC_S_IWUSR__
#define S_IWUSR __CCCC_S_IWUSR__
#endif
#ifdef __CCCC_S_IXUSR__
#define S_IXUSR __CCCC_S_IXUSR__
#endif
#ifdef __CCCC_S_IRWXG__
#define S_IRWXG __CCCC_S_IRWXG__
#endif
#ifdef __CCCC_S_IRGRP__
#define S_IRGRP __CCCC_S_IRGRP__
#endif
#ifdef __CCCC_S_IWGRP__
#define S_IWGRP __CCCC_S_IWGRP__
#endif
#ifdef __CCCC_S_IXGRP__
#define S_IXGRP __CCCC_S_IXGRP__
#endif
#ifdef __CCCC_S_IRWXO__
#define S_IRWXO __CCCC_S_IRWXO__
#endif
#ifdef __CCCC_S_IROTH__
#define S_IROTH __CCCC_S_IROTH__
#endif
#ifdef __CCCC_S_IWOTH__
#define S_IWOTH __CCCC_S_IWOTH__
#endif
#ifdef __CCCC_S_IXOTH__
#define S_IXOTH __CCCC_S_IXOTH__
#endif

#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)
#define S_ISCHR(m)  (((m) & S_IFMT) == S_IFCHR)
#define S_ISDIR(m)  (((m) & S_IFMT) == S_IFDIR)
#define S_ISBLK(m)  (((m) & S_IFMT) == S_IFBLK)
#define S_ISREG(m)  (((m) & S_IFMT) == S_IFREG)
#define S_ISLNK(m)  (((m) & S_IFMT) == S_IFLNK)
#define S_ISSOCK(m) (((m) & S_IFMT) == S_IFSOCK)

extern int    stat(const char *path, struct stat *buf);
extern int    fstat(int fd, struct stat *buf);
extern int    lstat(const char *path, struct stat *buf);
extern int    fstatat(int fd, const char *path, struct stat *buf, int flag);
extern int    chmod(const char *path, mode_t mode);
extern int    fchmod(int fd, mode_t mode);
extern int    mkdir(const char *path, mode_t mode);
extern int    mkfifo(const char *path, mode_t mode);
extern mode_t umask(mode_t cmask);

#endif /* __SYS_STAT_H */
