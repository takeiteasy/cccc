// Expected return: 42
// <signal.h> defines the six signals C requires, plus SIGTRAP for the
// debugger, and none of the POSIX ones.
#include <signal.h>

#if defined(SIGUSR1) || defined(SIGKILL) || defined(SIGHUP) || defined(SIGBUS)
#error "<signal.h> defines a POSIX signal"
#endif

int main(void) {
    int sigs[] = {SIGABRT, SIGFPE, SIGILL, SIGINT, SIGSEGV, SIGTERM, SIGTRAP};
    int n = sizeof(sigs) / sizeof(sigs[0]);

    for (int i = 0; i < n; i++) {
        if (sigs[i] <= 0 || sigs[i] >= 32)
            return 1;
        for (int j = i + 1; j < n; j++)
            if (sigs[i] == sigs[j])
                return 2;
    }
    return 42;
}
