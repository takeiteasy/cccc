// <errno.h> defines the codes C requires and the POSIX ones, each distinct and
// positive. The values are the host's.
#include <errno.h>

int main(void) {
    int codes[] = {EDOM,   EILSEQ, ERANGE, EPERM,  ENOENT, EINTR,
                   EIO,    EBADF,  ENOMEM, EACCES, EEXIST, EINVAL,
                   EPIPE,  EAGAIN, ENOSPC, EBUSY,  ETIMEDOUT};
    int n       = sizeof codes / sizeof codes[0];
    for (int i = 0; i < n; i++) {
        if (codes[i] <= 0)
            return 1;
        for (int j = i + 1; j < n; j++)
            if (codes[i] == codes[j])
                return 2;
    }
    errno = ERANGE;
    if (errno != ERANGE)
        return 3;
    errno = 0;
    return 42;
}
