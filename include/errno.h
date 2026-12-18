/* errno.h - error codes for CCCC C compiler */

#ifndef __ERRNO_H
#define __ERRNO_H

/* errno aliases the host's per-thread errno, so it holds the real outcome of
 * the host-backed libc calls. */
extern int *__cccc_errno_ptr(void);
#define errno (*__cccc_errno_ptr())

#define EDOM   33
#define ERANGE 34
/* The host's value: 92 on macOS, 84 on Linux. */
#define EILSEQ __CCCC_EILSEQ__

#endif /* __ERRNO_H */
