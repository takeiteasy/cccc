/* unistd.h - POSIX process, file and system calls; they reach host libc */

#ifndef __UNISTD_H
#define __UNISTD_H

#ifdef _WIN32
#error "<unistd.h> needs a POSIX host"
#endif

#include "stddef.h"
#include "sys/types.h"

#pragma cccc link("c")

#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

#ifdef __CCCC_STDIN_FILENO__
#define STDIN_FILENO __CCCC_STDIN_FILENO__
#endif
#ifdef __CCCC_STDOUT_FILENO__
#define STDOUT_FILENO __CCCC_STDOUT_FILENO__
#endif
#ifdef __CCCC_STDERR_FILENO__
#define STDERR_FILENO __CCCC_STDERR_FILENO__
#endif
#ifdef __CCCC_F_OK__
#define F_OK __CCCC_F_OK__
#endif
#ifdef __CCCC_X_OK__
#define X_OK __CCCC_X_OK__
#endif
#ifdef __CCCC_W_OK__
#define W_OK __CCCC_W_OK__
#endif
#ifdef __CCCC_R_OK__
#define R_OK __CCCC_R_OK__
#endif

#ifdef __CCCC__SC_ARG_MAX__
#define _SC_ARG_MAX __CCCC__SC_ARG_MAX__
#endif
#ifdef __CCCC__SC_CHILD_MAX__
#define _SC_CHILD_MAX __CCCC__SC_CHILD_MAX__
#endif
#ifdef __CCCC__SC_CLK_TCK__
#define _SC_CLK_TCK __CCCC__SC_CLK_TCK__
#endif
#ifdef __CCCC__SC_NGROUPS_MAX__
#define _SC_NGROUPS_MAX __CCCC__SC_NGROUPS_MAX__
#endif
#ifdef __CCCC__SC_OPEN_MAX__
#define _SC_OPEN_MAX __CCCC__SC_OPEN_MAX__
#endif
#ifdef __CCCC__SC_PAGESIZE__
#define _SC_PAGESIZE __CCCC__SC_PAGESIZE__
#endif
#ifdef __CCCC__SC_PAGE_SIZE__
#define _SC_PAGE_SIZE __CCCC__SC_PAGE_SIZE__
#endif
#ifdef __CCCC__SC_NPROCESSORS_CONF__
#define _SC_NPROCESSORS_CONF __CCCC__SC_NPROCESSORS_CONF__
#endif
#ifdef __CCCC__SC_NPROCESSORS_ONLN__
#define _SC_NPROCESSORS_ONLN __CCCC__SC_NPROCESSORS_ONLN__
#endif

#ifdef __CCCC__PC_LINK_MAX__
#define _PC_LINK_MAX __CCCC__PC_LINK_MAX__
#endif
#ifdef __CCCC__PC_NAME_MAX__
#define _PC_NAME_MAX __CCCC__PC_NAME_MAX__
#endif
#ifdef __CCCC__PC_PATH_MAX__
#define _PC_PATH_MAX __CCCC__PC_PATH_MAX__
#endif
#ifdef __CCCC__PC_PIPE_BUF__
#define _PC_PIPE_BUF __CCCC__PC_PIPE_BUF__
#endif

extern ssize_t read(int fd, void *buf, size_t count);
extern ssize_t write(int fd, const void *buf, size_t count);
extern ssize_t pread(int fd, void *buf, size_t count, off_t offset);
extern ssize_t pwrite(int fd, const void *buf, size_t count, off_t offset);
extern int     close(int fd);
extern off_t   lseek(int fd, off_t offset, int whence);
extern int     dup(int fd);
extern int     dup2(int oldfd, int newfd);
extern int     pipe(int fd[2]);
extern int     fsync(int fd);
extern int     ftruncate(int fd, off_t length);
extern int     truncate(const char *path, off_t length);
extern int     isatty(int fd);

extern int   access(const char *path, int amode);
extern int   unlink(const char *path);
extern int   rmdir(const char *path);
extern int   chdir(const char *path);
extern int   fchdir(int fd);
extern char *getcwd(char *buf, size_t size);
extern int   link(const char *path1, const char *path2);
extern int   symlink(const char *target, const char *linkpath);
extern ssize_t readlink(const char *path, char *buf, size_t bufsize);
extern int   chown(const char *path, uid_t owner, gid_t group);
extern int   fchown(int fd, uid_t owner, gid_t group);

extern pid_t getpid(void);
extern pid_t getppid(void);
extern pid_t getpgrp(void);
extern pid_t setsid(void);
extern int   setpgid(pid_t pid, pid_t pgid);
extern uid_t getuid(void);
extern uid_t geteuid(void);
extern gid_t getgid(void);
extern gid_t getegid(void);

extern unsigned int sleep(unsigned int seconds);
extern int          usleep(useconds_t useconds);
extern unsigned int alarm(unsigned int seconds);
extern int          pause(void);
extern void         _exit(int status) __attribute__((noreturn));

extern int execv(const char *path, char *const argv[]);
extern int execve(const char *path, char *const argv[], char *const envp[]);
extern int execvp(const char *file, char *const argv[]);
extern int execl(const char *path, const char *arg, ...);
extern int execlp(const char *file, const char *arg, ...);

extern long sysconf(int name);
extern long pathconf(const char *path, int name);
extern long fpathconf(int fd, int name);
extern int  gethostname(char *name, size_t namelen);

#ifdef __linux__
extern int fdatasync(int fd);
#endif

#endif /* __UNISTD_H */
