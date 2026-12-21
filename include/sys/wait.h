/* sys/wait.h - child process status; calls reach host libc */

#ifndef __SYS_WAIT_H
#define __SYS_WAIT_H

#ifdef _WIN32
#error "<sys/wait.h> needs a POSIX host"
#endif

#include "sys/types.h"

#pragma cccc link("c")

#ifdef __CCCC_WNOHANG__
#define WNOHANG __CCCC_WNOHANG__
#endif
#ifdef __CCCC_WUNTRACED__
#define WUNTRACED __CCCC_WUNTRACED__
#endif

#define WIFEXITED(status)   (((status) & 0x7f) == 0)
#define WEXITSTATUS(status) (((status) >> 8) & 0xff)
#define WIFSIGNALED(status)                                                    \
    ((((status) & 0x7f) > 0) && (((status) & 0x7f) < 0x7f))
#define WTERMSIG(status)    ((status) & 0x7f)
#define WIFSTOPPED(status)  (((status) & 0xff) == 0x7f)
#define WSTOPSIG(status)    WEXITSTATUS(status)
#define WCOREDUMP(status)   ((status) & 0x80)

extern pid_t wait(int *status);
extern pid_t waitpid(pid_t pid, int *status, int options);

#endif /* __SYS_WAIT_H */
