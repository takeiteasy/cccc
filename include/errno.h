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


/* POSIX error codes, with the host's values. */
#ifdef __CCCC_E2BIG__
#define E2BIG __CCCC_E2BIG__
#endif
#ifdef __CCCC_EACCES__
#define EACCES __CCCC_EACCES__
#endif
#ifdef __CCCC_EADDRINUSE__
#define EADDRINUSE __CCCC_EADDRINUSE__
#endif
#ifdef __CCCC_EADDRNOTAVAIL__
#define EADDRNOTAVAIL __CCCC_EADDRNOTAVAIL__
#endif
#ifdef __CCCC_EAFNOSUPPORT__
#define EAFNOSUPPORT __CCCC_EAFNOSUPPORT__
#endif
#ifdef __CCCC_EAGAIN__
#define EAGAIN __CCCC_EAGAIN__
#endif
#ifdef __CCCC_EALREADY__
#define EALREADY __CCCC_EALREADY__
#endif
#ifdef __CCCC_EBADF__
#define EBADF __CCCC_EBADF__
#endif
#ifdef __CCCC_EBADMSG__
#define EBADMSG __CCCC_EBADMSG__
#endif
#ifdef __CCCC_EBUSY__
#define EBUSY __CCCC_EBUSY__
#endif
#ifdef __CCCC_ECANCELED__
#define ECANCELED __CCCC_ECANCELED__
#endif
#ifdef __CCCC_ECHILD__
#define ECHILD __CCCC_ECHILD__
#endif
#ifdef __CCCC_ECONNABORTED__
#define ECONNABORTED __CCCC_ECONNABORTED__
#endif
#ifdef __CCCC_ECONNREFUSED__
#define ECONNREFUSED __CCCC_ECONNREFUSED__
#endif
#ifdef __CCCC_ECONNRESET__
#define ECONNRESET __CCCC_ECONNRESET__
#endif
#ifdef __CCCC_EDEADLK__
#define EDEADLK __CCCC_EDEADLK__
#endif
#ifdef __CCCC_EDESTADDRREQ__
#define EDESTADDRREQ __CCCC_EDESTADDRREQ__
#endif
#ifdef __CCCC_EDQUOT__
#define EDQUOT __CCCC_EDQUOT__
#endif
#ifdef __CCCC_EEXIST__
#define EEXIST __CCCC_EEXIST__
#endif
#ifdef __CCCC_EFAULT__
#define EFAULT __CCCC_EFAULT__
#endif
#ifdef __CCCC_EFBIG__
#define EFBIG __CCCC_EFBIG__
#endif
#ifdef __CCCC_EHOSTUNREACH__
#define EHOSTUNREACH __CCCC_EHOSTUNREACH__
#endif
#ifdef __CCCC_EIDRM__
#define EIDRM __CCCC_EIDRM__
#endif
#ifdef __CCCC_EINPROGRESS__
#define EINPROGRESS __CCCC_EINPROGRESS__
#endif
#ifdef __CCCC_EINTR__
#define EINTR __CCCC_EINTR__
#endif
#ifdef __CCCC_EINVAL__
#define EINVAL __CCCC_EINVAL__
#endif
#ifdef __CCCC_EIO__
#define EIO __CCCC_EIO__
#endif
#ifdef __CCCC_EISCONN__
#define EISCONN __CCCC_EISCONN__
#endif
#ifdef __CCCC_EISDIR__
#define EISDIR __CCCC_EISDIR__
#endif
#ifdef __CCCC_ELOOP__
#define ELOOP __CCCC_ELOOP__
#endif
#ifdef __CCCC_EMFILE__
#define EMFILE __CCCC_EMFILE__
#endif
#ifdef __CCCC_EMLINK__
#define EMLINK __CCCC_EMLINK__
#endif
#ifdef __CCCC_EMSGSIZE__
#define EMSGSIZE __CCCC_EMSGSIZE__
#endif
#ifdef __CCCC_EMULTIHOP__
#define EMULTIHOP __CCCC_EMULTIHOP__
#endif
#ifdef __CCCC_ENAMETOOLONG__
#define ENAMETOOLONG __CCCC_ENAMETOOLONG__
#endif
#ifdef __CCCC_ENETDOWN__
#define ENETDOWN __CCCC_ENETDOWN__
#endif
#ifdef __CCCC_ENETRESET__
#define ENETRESET __CCCC_ENETRESET__
#endif
#ifdef __CCCC_ENETUNREACH__
#define ENETUNREACH __CCCC_ENETUNREACH__
#endif
#ifdef __CCCC_ENFILE__
#define ENFILE __CCCC_ENFILE__
#endif
#ifdef __CCCC_ENOBUFS__
#define ENOBUFS __CCCC_ENOBUFS__
#endif
#ifdef __CCCC_ENODATA__
#define ENODATA __CCCC_ENODATA__
#endif
#ifdef __CCCC_ENODEV__
#define ENODEV __CCCC_ENODEV__
#endif
#ifdef __CCCC_ENOENT__
#define ENOENT __CCCC_ENOENT__
#endif
#ifdef __CCCC_ENOEXEC__
#define ENOEXEC __CCCC_ENOEXEC__
#endif
#ifdef __CCCC_ENOLCK__
#define ENOLCK __CCCC_ENOLCK__
#endif
#ifdef __CCCC_ENOLINK__
#define ENOLINK __CCCC_ENOLINK__
#endif
#ifdef __CCCC_ENOMEM__
#define ENOMEM __CCCC_ENOMEM__
#endif
#ifdef __CCCC_ENOMSG__
#define ENOMSG __CCCC_ENOMSG__
#endif
#ifdef __CCCC_ENOPROTOOPT__
#define ENOPROTOOPT __CCCC_ENOPROTOOPT__
#endif
#ifdef __CCCC_ENOSPC__
#define ENOSPC __CCCC_ENOSPC__
#endif
#ifdef __CCCC_ENOSR__
#define ENOSR __CCCC_ENOSR__
#endif
#ifdef __CCCC_ENOSTR__
#define ENOSTR __CCCC_ENOSTR__
#endif
#ifdef __CCCC_ENOSYS__
#define ENOSYS __CCCC_ENOSYS__
#endif
#ifdef __CCCC_ENOTCONN__
#define ENOTCONN __CCCC_ENOTCONN__
#endif
#ifdef __CCCC_ENOTDIR__
#define ENOTDIR __CCCC_ENOTDIR__
#endif
#ifdef __CCCC_ENOTEMPTY__
#define ENOTEMPTY __CCCC_ENOTEMPTY__
#endif
#ifdef __CCCC_ENOTRECOVERABLE__
#define ENOTRECOVERABLE __CCCC_ENOTRECOVERABLE__
#endif
#ifdef __CCCC_ENOTSOCK__
#define ENOTSOCK __CCCC_ENOTSOCK__
#endif
#ifdef __CCCC_ENOTSUP__
#define ENOTSUP __CCCC_ENOTSUP__
#endif
#ifdef __CCCC_ENOTTY__
#define ENOTTY __CCCC_ENOTTY__
#endif
#ifdef __CCCC_ENXIO__
#define ENXIO __CCCC_ENXIO__
#endif
#ifdef __CCCC_EOPNOTSUPP__
#define EOPNOTSUPP __CCCC_EOPNOTSUPP__
#endif
#ifdef __CCCC_EOVERFLOW__
#define EOVERFLOW __CCCC_EOVERFLOW__
#endif
#ifdef __CCCC_EOWNERDEAD__
#define EOWNERDEAD __CCCC_EOWNERDEAD__
#endif
#ifdef __CCCC_EPERM__
#define EPERM __CCCC_EPERM__
#endif
#ifdef __CCCC_EPIPE__
#define EPIPE __CCCC_EPIPE__
#endif
#ifdef __CCCC_EPROTO__
#define EPROTO __CCCC_EPROTO__
#endif
#ifdef __CCCC_EPROTONOSUPPORT__
#define EPROTONOSUPPORT __CCCC_EPROTONOSUPPORT__
#endif
#ifdef __CCCC_EPROTOTYPE__
#define EPROTOTYPE __CCCC_EPROTOTYPE__
#endif
#ifdef __CCCC_EROFS__
#define EROFS __CCCC_EROFS__
#endif
#ifdef __CCCC_ESPIPE__
#define ESPIPE __CCCC_ESPIPE__
#endif
#ifdef __CCCC_ESRCH__
#define ESRCH __CCCC_ESRCH__
#endif
#ifdef __CCCC_ESTALE__
#define ESTALE __CCCC_ESTALE__
#endif
#ifdef __CCCC_ETIME__
#define ETIME __CCCC_ETIME__
#endif
#ifdef __CCCC_ETIMEDOUT__
#define ETIMEDOUT __CCCC_ETIMEDOUT__
#endif
#ifdef __CCCC_ETXTBSY__
#define ETXTBSY __CCCC_ETXTBSY__
#endif
#ifdef __CCCC_EWOULDBLOCK__
#define EWOULDBLOCK __CCCC_EWOULDBLOCK__
#endif
#ifdef __CCCC_EXDEV__
#define EXDEV __CCCC_EXDEV__
#endif

#endif /* __ERRNO_H */
