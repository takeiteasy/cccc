// <errno.h> defines the three codes C requires and none of the POSIX ones. The
// values are the host's.
#include <errno.h>

#if defined(EPERM) || defined(ENOMEM) || defined(EINVAL) || defined(ENOENT)
#error "<errno.h> defines a POSIX error code"
#endif

int main(void) {
    int codes[] = {EDOM, EILSEQ, ERANGE};
    for (int i = 0; i < 3; i++) {
        if (codes[i] <= 0)
            return 1;
        for (int j = i + 1; j < 3; j++)
            if (codes[i] == codes[j])
                return 2;
    }
    errno = ERANGE;
    if (errno != ERANGE)
        return 3;
    errno = 0;
    return 42;
}
