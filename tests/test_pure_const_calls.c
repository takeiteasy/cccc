// CCCC_NATIVE_SKIP: whether an unused call is dropped is the host's choice
// CCCC_REJECT_STDOUT: x
// In the VM an unused call to a pure or const function is dropped, whether it
// is direct, through a pointer or into the host, and its arguments still run.
extern int putchar(int c) __attribute__((const));

static int calls, evaluated;

__attribute__((pure)) int pure_fn(int a) {
    calls++;
    return a;
}
[[gnu::const]] int const_fn(int a) {
    calls++;
    return a;
}
__attribute__((pure)) void no_result(void) {
    calls++;
}
int arg(void) {
    evaluated++;
    return 1;
}

int main(void) {
    int (*fp)(int) __attribute__((const)) = const_fn;
    pure_fn(arg());
    const_fn(arg());
    fp(arg());
    putchar('x');
    if (calls != 0 || evaluated != 3)
        return 1;

    no_result();
    return calls == 1 && pure_fn(1) == 1 && calls == 2 ? 42 : 2;
}
