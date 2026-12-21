/* dirent.h - directory iteration; calls reach host libc */

#ifndef __DIRENT_H
#define __DIRENT_H

#ifdef _WIN32
#error "<dirent.h> needs a POSIX host"
#endif

#include "sys/types.h"

#pragma cccc link("c")

typedef struct __cccc_DIR DIR;

#ifdef __CCCC_DT_UNKNOWN__
#define DT_UNKNOWN __CCCC_DT_UNKNOWN__
#endif
#ifdef __CCCC_DT_FIFO__
#define DT_FIFO __CCCC_DT_FIFO__
#endif
#ifdef __CCCC_DT_CHR__
#define DT_CHR __CCCC_DT_CHR__
#endif
#ifdef __CCCC_DT_DIR__
#define DT_DIR __CCCC_DT_DIR__
#endif
#ifdef __CCCC_DT_BLK__
#define DT_BLK __CCCC_DT_BLK__
#endif
#ifdef __CCCC_DT_REG__
#define DT_REG __CCCC_DT_REG__
#endif
#ifdef __CCCC_DT_LNK__
#define DT_LNK __CCCC_DT_LNK__
#endif
#ifdef __CCCC_DT_SOCK__
#define DT_SOCK __CCCC_DT_SOCK__
#endif
#ifdef __CCCC_DT_WHT__
#define DT_WHT __CCCC_DT_WHT__
#endif

#ifdef __APPLE__
struct dirent {
    ino_t              d_ino;
    unsigned long long d_seekoff;
    unsigned short     d_reclen;
    unsigned short     d_namlen;
    unsigned char      d_type;
    char               d_name[1024];
};
#else
struct dirent {
    ino_t          d_ino;
    off_t          d_off;
    unsigned short d_reclen;
    unsigned char  d_type;
    char           d_name[256];
};
#endif

extern DIR           *opendir(const char *dirname);
extern DIR           *fdopendir(int fd);
extern struct dirent *readdir(DIR *dirp);
extern int            closedir(DIR *dirp);
extern void           rewinddir(DIR *dirp);
extern int            dirfd(DIR *dirp);
extern int            scandir(const char *dirname, struct dirent ***namelist,
                              int (*select)(const struct dirent *),
                              int (*compar)(const struct dirent **,
                                            const struct dirent **));
extern int            alphasort(const struct dirent **a,
                                const struct dirent **b);

#endif /* __DIRENT_H */
