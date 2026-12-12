// CCCC_FLAGS: --safety=stack-canaries
// Parameters, locals, recursion, variadics and a tail call all keep working
// with a canary slot reserved at the bottom of every frame.
#include <stdarg.h>

static int sum(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int total = 0;
    for (int i = 0; i < n; i++)
        total += va_arg(ap, int);
    va_end(ap);
    return total;
}

static int fib(int n) {
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

static int tail(int n, int acc) {
    return n == 0 ? acc : tail(n - 1, acc + n);
}

struct P {
    long a, b, c;
};

static struct P mk(long x) {
    struct P p = {x, x * 2, x * 3};
    return p;
}

int main(void) {
    char buf[16] = "canary";
    struct P p   = mk(5);
    if (sum(3, 10, 20, 30) != 60 || fib(15) != 610 || tail(100, 0) != 5050 ||
        p.c != 15 || buf[0] != 'c')
        return 1;
    return 42;
}
