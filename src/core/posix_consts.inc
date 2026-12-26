// Host POSIX constants injected as __CCCC_<NAME>__ by init_posix_macros
// (preprocess.c). One P(NAME) per constant, guarded so a name the host lacks
// is left undefined.
// fcntl
#ifdef O_RDONLY
P(O_RDONLY)
#endif
#ifdef O_WRONLY
P(O_WRONLY)
#endif
#ifdef O_RDWR
P(O_RDWR)
#endif
#ifdef O_ACCMODE
P(O_ACCMODE)
#endif
#ifdef O_CREAT
P(O_CREAT)
#endif
#ifdef O_EXCL
P(O_EXCL)
#endif
#ifdef O_NOCTTY
P(O_NOCTTY)
#endif
#ifdef O_TRUNC
P(O_TRUNC)
#endif
#ifdef O_APPEND
P(O_APPEND)
#endif
#ifdef O_NONBLOCK
P(O_NONBLOCK)
#endif
#ifdef O_SYNC
P(O_SYNC)
#endif
#ifdef O_DSYNC
P(O_DSYNC)
#endif
#ifdef O_RSYNC
P(O_RSYNC)
#endif
#ifdef O_CLOEXEC
P(O_CLOEXEC)
#endif
#ifdef O_DIRECTORY
P(O_DIRECTORY)
#endif
#ifdef O_NOFOLLOW
P(O_NOFOLLOW)
#endif
#ifdef F_DUPFD
P(F_DUPFD)
#endif
#ifdef F_DUPFD_CLOEXEC
P(F_DUPFD_CLOEXEC)
#endif
#ifdef F_GETFD
P(F_GETFD)
#endif
#ifdef F_SETFD
P(F_SETFD)
#endif
#ifdef F_GETFL
P(F_GETFL)
#endif
#ifdef F_SETFL
P(F_SETFL)
#endif
#ifdef F_GETLK
P(F_GETLK)
#endif
#ifdef F_SETLK
P(F_SETLK)
#endif
#ifdef F_SETLKW
P(F_SETLKW)
#endif
#ifdef F_RDLCK
P(F_RDLCK)
#endif
#ifdef F_WRLCK
P(F_WRLCK)
#endif
#ifdef F_UNLCK
P(F_UNLCK)
#endif
#ifdef FD_CLOEXEC
P(FD_CLOEXEC)
#endif
#ifdef AT_FDCWD
P(AT_FDCWD)
#endif
#ifdef AT_SYMLINK_NOFOLLOW
P(AT_SYMLINK_NOFOLLOW)
#endif
#ifdef AT_REMOVEDIR
P(AT_REMOVEDIR)
#endif
#ifdef AT_EACCESS
P(AT_EACCESS)
#endif
// stat
#ifdef S_IFMT
P(S_IFMT)
#endif
#ifdef S_IFSOCK
P(S_IFSOCK)
#endif
#ifdef S_IFLNK
P(S_IFLNK)
#endif
#ifdef S_IFREG
P(S_IFREG)
#endif
#ifdef S_IFBLK
P(S_IFBLK)
#endif
#ifdef S_IFDIR
P(S_IFDIR)
#endif
#ifdef S_IFCHR
P(S_IFCHR)
#endif
#ifdef S_IFIFO
P(S_IFIFO)
#endif
#ifdef S_ISUID
P(S_ISUID)
#endif
#ifdef S_ISGID
P(S_ISGID)
#endif
#ifdef S_ISVTX
P(S_ISVTX)
#endif
#ifdef S_IRWXU
P(S_IRWXU)
#endif
#ifdef S_IRUSR
P(S_IRUSR)
#endif
#ifdef S_IWUSR
P(S_IWUSR)
#endif
#ifdef S_IXUSR
P(S_IXUSR)
#endif
#ifdef S_IRWXG
P(S_IRWXG)
#endif
#ifdef S_IRGRP
P(S_IRGRP)
#endif
#ifdef S_IWGRP
P(S_IWGRP)
#endif
#ifdef S_IXGRP
P(S_IXGRP)
#endif
#ifdef S_IRWXO
P(S_IRWXO)
#endif
#ifdef S_IROTH
P(S_IROTH)
#endif
#ifdef S_IWOTH
P(S_IWOTH)
#endif
#ifdef S_IXOTH
P(S_IXOTH)
#endif
// unistd
#ifdef R_OK
P(R_OK)
#endif
#ifdef W_OK
P(W_OK)
#endif
#ifdef X_OK
P(X_OK)
#endif
#ifdef F_OK
P(F_OK)
#endif
#ifdef STDIN_FILENO
P(STDIN_FILENO)
#endif
#ifdef STDOUT_FILENO
P(STDOUT_FILENO)
#endif
#ifdef STDERR_FILENO
P(STDERR_FILENO)
#endif
#ifdef _SC_ARG_MAX
P(_SC_ARG_MAX)
#endif
#ifdef _SC_CHILD_MAX
P(_SC_CHILD_MAX)
#endif
#ifdef _SC_CLK_TCK
P(_SC_CLK_TCK)
#endif
#ifdef _SC_NGROUPS_MAX
P(_SC_NGROUPS_MAX)
#endif
#ifdef _SC_OPEN_MAX
P(_SC_OPEN_MAX)
#endif
#ifdef _SC_PAGESIZE
P(_SC_PAGESIZE)
#endif
#ifdef _SC_PAGE_SIZE
P(_SC_PAGE_SIZE)
#endif
#ifdef _SC_NPROCESSORS_CONF
P(_SC_NPROCESSORS_CONF)
#endif
#ifdef _SC_NPROCESSORS_ONLN
P(_SC_NPROCESSORS_ONLN)
#endif
#ifdef _PC_LINK_MAX
P(_PC_LINK_MAX)
#endif
#ifdef _PC_NAME_MAX
P(_PC_NAME_MAX)
#endif
#ifdef _PC_PATH_MAX
P(_PC_PATH_MAX)
#endif
#ifdef _PC_PIPE_BUF
P(_PC_PIPE_BUF)
#endif
// wait
#ifdef WNOHANG
P(WNOHANG)
#endif
#ifdef WUNTRACED
P(WUNTRACED)
#endif
// time
#ifdef CLOCK_REALTIME
P(CLOCK_REALTIME)
#endif
#ifdef CLOCK_MONOTONIC
P(CLOCK_MONOTONIC)
#endif
#ifdef CLOCK_PROCESS_CPUTIME_ID
P(CLOCK_PROCESS_CPUTIME_ID)
#endif
#ifdef CLOCK_THREAD_CPUTIME_ID
P(CLOCK_THREAD_CPUTIME_ID)
#endif
// dirent
#ifdef DT_UNKNOWN
P(DT_UNKNOWN)
#endif
#ifdef DT_FIFO
P(DT_FIFO)
#endif
#ifdef DT_CHR
P(DT_CHR)
#endif
#ifdef DT_DIR
P(DT_DIR)
#endif
#ifdef DT_BLK
P(DT_BLK)
#endif
#ifdef DT_REG
P(DT_REG)
#endif
#ifdef DT_LNK
P(DT_LNK)
#endif
#ifdef DT_SOCK
P(DT_SOCK)
#endif
#ifdef DT_WHT
P(DT_WHT)
#endif
// spawn
#ifdef POSIX_SPAWN_RESETIDS
P(POSIX_SPAWN_RESETIDS)
#endif
#ifdef POSIX_SPAWN_SETPGROUP
P(POSIX_SPAWN_SETPGROUP)
#endif
#ifdef POSIX_SPAWN_SETSIGDEF
P(POSIX_SPAWN_SETSIGDEF)
#endif
#ifdef POSIX_SPAWN_SETSIGMASK
P(POSIX_SPAWN_SETSIGMASK)
#endif
#ifdef POSIX_SPAWN_SETSCHEDPARAM
P(POSIX_SPAWN_SETSCHEDPARAM)
#endif
#ifdef POSIX_SPAWN_SETSCHEDULER
P(POSIX_SPAWN_SETSCHEDULER)
#endif
#ifdef POSIX_SPAWN_SETEXEC
P(POSIX_SPAWN_SETEXEC)
#endif
#ifdef POSIX_SPAWN_START_SUSPENDED
P(POSIX_SPAWN_START_SUSPENDED)
#endif
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
P(POSIX_SPAWN_CLOEXEC_DEFAULT)
#endif
// limits
#ifdef PATH_MAX
P(PATH_MAX)
#endif
#ifdef NAME_MAX
P(NAME_MAX)
#endif
#ifdef PIPE_BUF
P(PIPE_BUF)
#endif
// errno
#ifdef E2BIG
P(E2BIG)
#endif
#ifdef EACCES
P(EACCES)
#endif
#ifdef EADDRINUSE
P(EADDRINUSE)
#endif
#ifdef EADDRNOTAVAIL
P(EADDRNOTAVAIL)
#endif
#ifdef EAFNOSUPPORT
P(EAFNOSUPPORT)
#endif
#ifdef EAGAIN
P(EAGAIN)
#endif
#ifdef EALREADY
P(EALREADY)
#endif
#ifdef EBADF
P(EBADF)
#endif
#ifdef EBADMSG
P(EBADMSG)
#endif
#ifdef EBUSY
P(EBUSY)
#endif
#ifdef ECANCELED
P(ECANCELED)
#endif
#ifdef ECHILD
P(ECHILD)
#endif
#ifdef ECONNABORTED
P(ECONNABORTED)
#endif
#ifdef ECONNREFUSED
P(ECONNREFUSED)
#endif
#ifdef ECONNRESET
P(ECONNRESET)
#endif
#ifdef EDEADLK
P(EDEADLK)
#endif
#ifdef EDESTADDRREQ
P(EDESTADDRREQ)
#endif
#ifdef EDQUOT
P(EDQUOT)
#endif
#ifdef EEXIST
P(EEXIST)
#endif
#ifdef EFAULT
P(EFAULT)
#endif
#ifdef EFBIG
P(EFBIG)
#endif
#ifdef EHOSTUNREACH
P(EHOSTUNREACH)
#endif
#ifdef EIDRM
P(EIDRM)
#endif
#ifdef EINPROGRESS
P(EINPROGRESS)
#endif
#ifdef EINTR
P(EINTR)
#endif
#ifdef EINVAL
P(EINVAL)
#endif
#ifdef EIO
P(EIO)
#endif
#ifdef EISCONN
P(EISCONN)
#endif
#ifdef EISDIR
P(EISDIR)
#endif
#ifdef ELOOP
P(ELOOP)
#endif
#ifdef EMFILE
P(EMFILE)
#endif
#ifdef EMLINK
P(EMLINK)
#endif
#ifdef EMSGSIZE
P(EMSGSIZE)
#endif
#ifdef EMULTIHOP
P(EMULTIHOP)
#endif
#ifdef ENAMETOOLONG
P(ENAMETOOLONG)
#endif
#ifdef ENETDOWN
P(ENETDOWN)
#endif
#ifdef ENETRESET
P(ENETRESET)
#endif
#ifdef ENETUNREACH
P(ENETUNREACH)
#endif
#ifdef ENFILE
P(ENFILE)
#endif
#ifdef ENOBUFS
P(ENOBUFS)
#endif
#ifdef ENODATA
P(ENODATA)
#endif
#ifdef ENODEV
P(ENODEV)
#endif
#ifdef ENOENT
P(ENOENT)
#endif
#ifdef ENOEXEC
P(ENOEXEC)
#endif
#ifdef ENOLCK
P(ENOLCK)
#endif
#ifdef ENOLINK
P(ENOLINK)
#endif
#ifdef ENOMEM
P(ENOMEM)
#endif
#ifdef ENOMSG
P(ENOMSG)
#endif
#ifdef ENOPROTOOPT
P(ENOPROTOOPT)
#endif
#ifdef ENOSPC
P(ENOSPC)
#endif
#ifdef ENOSR
P(ENOSR)
#endif
#ifdef ENOSTR
P(ENOSTR)
#endif
#ifdef ENOSYS
P(ENOSYS)
#endif
#ifdef ENOTCONN
P(ENOTCONN)
#endif
#ifdef ENOTDIR
P(ENOTDIR)
#endif
#ifdef ENOTEMPTY
P(ENOTEMPTY)
#endif
#ifdef ENOTRECOVERABLE
P(ENOTRECOVERABLE)
#endif
#ifdef ENOTSOCK
P(ENOTSOCK)
#endif
#ifdef ENOTSUP
P(ENOTSUP)
#endif
#ifdef ENOTTY
P(ENOTTY)
#endif
#ifdef ENXIO
P(ENXIO)
#endif
#ifdef EOPNOTSUPP
P(EOPNOTSUPP)
#endif
#ifdef EOVERFLOW
P(EOVERFLOW)
#endif
#ifdef EOWNERDEAD
P(EOWNERDEAD)
#endif
#ifdef EPERM
P(EPERM)
#endif
#ifdef EPIPE
P(EPIPE)
#endif
#ifdef EPROTO
P(EPROTO)
#endif
#ifdef EPROTONOSUPPORT
P(EPROTONOSUPPORT)
#endif
#ifdef EPROTOTYPE
P(EPROTOTYPE)
#endif
#ifdef EROFS
P(EROFS)
#endif
#ifdef ESPIPE
P(ESPIPE)
#endif
#ifdef ESRCH
P(ESRCH)
#endif
#ifdef ESTALE
P(ESTALE)
#endif
#ifdef ETIME
P(ETIME)
#endif
#ifdef ETIMEDOUT
P(ETIMEDOUT)
#endif
#ifdef ETXTBSY
P(ETXTBSY)
#endif
#ifdef EWOULDBLOCK
P(EWOULDBLOCK)
#endif
#ifdef EXDEV
P(EXDEV)
#endif
// ftw
#ifdef FTW_F
P(FTW_F)
#endif
#ifdef FTW_D
P(FTW_D)
#endif
#ifdef FTW_DNR
P(FTW_DNR)
#endif
#ifdef FTW_DP
P(FTW_DP)
#endif
#ifdef FTW_NS
P(FTW_NS)
#endif
#ifdef FTW_SL
P(FTW_SL)
#endif
#ifdef FTW_SLN
P(FTW_SLN)
#endif
#ifdef FTW_PHYS
P(FTW_PHYS)
#endif
#ifdef FTW_MOUNT
P(FTW_MOUNT)
#endif
#ifdef FTW_DEPTH
P(FTW_DEPTH)
#endif
#ifdef FTW_CHDIR
P(FTW_CHDIR)
#endif
// glob
#ifdef GLOB_APPEND
P(GLOB_APPEND)
#endif
#ifdef GLOB_DOOFFS
P(GLOB_DOOFFS)
#endif
#ifdef GLOB_ERR
P(GLOB_ERR)
#endif
#ifdef GLOB_MARK
P(GLOB_MARK)
#endif
#ifdef GLOB_NOCHECK
P(GLOB_NOCHECK)
#endif
#ifdef GLOB_NOSORT
P(GLOB_NOSORT)
#endif
#ifdef GLOB_NOESCAPE
P(GLOB_NOESCAPE)
#endif
#ifdef GLOB_NOSPACE
P(GLOB_NOSPACE)
#endif
#ifdef GLOB_ABORTED
P(GLOB_ABORTED)
#endif
#ifdef GLOB_NOMATCH
P(GLOB_NOMATCH)
#endif
// pthread and sched. glibc has some of these as enumerators, not macros.
P(PTHREAD_CREATE_JOINABLE)
P(PTHREAD_CANCEL_ENABLE)
P(PTHREAD_CANCEL_DISABLE)
P(PTHREAD_CANCEL_DEFERRED)
P(PTHREAD_CANCEL_ASYNCHRONOUS)
P(PTHREAD_CREATE_DETACHED)
P(PTHREAD_INHERIT_SCHED)
P(PTHREAD_EXPLICIT_SCHED)
P(PTHREAD_SCOPE_SYSTEM)
P(PTHREAD_SCOPE_PROCESS)
P(PTHREAD_PROCESS_SHARED)
P(PTHREAD_PROCESS_PRIVATE)
P(PTHREAD_PRIO_NONE)
P(PTHREAD_PRIO_INHERIT)
P(PTHREAD_PRIO_PROTECT)
P(PTHREAD_MUTEX_NORMAL)
P(PTHREAD_MUTEX_ERRORCHECK)
P(PTHREAD_MUTEX_RECURSIVE)
P(PTHREAD_MUTEX_DEFAULT)
P(SCHED_OTHER)
P(SCHED_FIFO)
P(SCHED_RR)
#ifdef PTHREAD_BARRIER_SERIAL_THREAD
P(PTHREAD_BARRIER_SERIAL_THREAD)
#endif
#ifdef PTHREAD_KEYS_MAX
P(PTHREAD_KEYS_MAX)
#endif
#ifdef PTHREAD_DESTRUCTOR_ITERATIONS
P(PTHREAD_DESTRUCTOR_ITERATIONS)
#endif
#ifdef PTHREAD_STACK_MIN
P(PTHREAD_STACK_MIN)
#endif
#ifdef _PTHREAD_MUTEX_SIG_init
P(_PTHREAD_MUTEX_SIG_init)
#endif
#ifdef _PTHREAD_ERRORCHECK_MUTEX_SIG_init
P(_PTHREAD_ERRORCHECK_MUTEX_SIG_init)
#endif
#ifdef _PTHREAD_RECURSIVE_MUTEX_SIG_init
P(_PTHREAD_RECURSIVE_MUTEX_SIG_init)
#endif
#ifdef _PTHREAD_COND_SIG_init
P(_PTHREAD_COND_SIG_init)
#endif
#ifdef _PTHREAD_RWLOCK_SIG_init
P(_PTHREAD_RWLOCK_SIG_init)
#endif
#ifdef _PTHREAD_ONCE_SIG_init
P(_PTHREAD_ONCE_SIG_init)
#endif
// end
