// CCCC_FLAGS: --testing
// Addresses of functions the VM lowers to opcodes: signal, raise, longjmp, dl*.
// <stdio.h> links libc, which must not give these names host functions.

#include <cccc/testing.h>
#pragma cccc suite begin "intrinsic_addr"
#include <dlfcn.h>
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>

typedef void (*handler_t)(int);
typedef handler_t (*signal_fn)(int, handler_t);

static volatile int hit;
static void on_signal(int s) {
    hit = s;
}

static signal_fn g_signal                     = signal;
static int (*g_raise)(int)                    = raise;
static void (*g_longjmp)(jmp_buf, int)        = longjmp;
static void *(*g_dlopen)(const char *, int)   = dlopen;
static void *(*g_dlsym)(void *, const char *) = dlsym;
static int (*g_dlclose)(void *)               = dlclose;
static char *(*g_dlerror)(void)               = dlerror;

[[cccc::test(return = 42)]]
int test_signal_raise_through_pointers(void) {
    hit = 0;
    g_signal(SIGTERM, on_signal);
    if (g_raise(SIGTERM) != 0 || hit != SIGTERM)
        return 1;
    return 42;
}

[[cccc::test(return = 42)]]
int test_signal_pointer_spelled_out(void) {
    void (*(*s)(int, void (*)(int)))(int) = signal;
    hit                                   = 0;
    s(SIGTERM, on_signal);
    if (!s || raise(SIGTERM) != 0 || hit != SIGTERM)
        return 1;
    return 42;
}

[[cccc::test(return = 42)]]
int test_local_raise_pointer(void) {
    int (*lr)(int) = raise;
    hit            = 0;
    signal(SIGINT, on_signal);
    if (!lr || lr(SIGINT) != 0 || hit != SIGINT)
        return 1;
    return 42;
}

[[cccc::test(return = 42)]]
int test_longjmp_through_pointer(void) {
    jmp_buf jb;
    int     v = setjmp(jb);
    if (v == 0)
        g_longjmp(jb, 7);
    return v == 7 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int test_dl_through_pointers(void) {
    void *lib = g_dlopen(NULL, RTLD_NOW);
    if (!lib)
        return 1;
    if (!g_dlsym(lib, "strlen"))
        return 2;
    g_dlerror();
    void *again = g_dlopen(NULL, RTLD_NOW);
    if (!again || g_dlclose(again) != 0)
        return 3;
    return 42;
}
static void throw_with(void (*f)(jmp_buf, int), jmp_buf jb) {
    f(jb, 7);
}

[[cccc::test(return = 42)]]
int test_longjmp_pointer_typed_by_jmp_buf(void) {
    jmp_buf jb;
    void (*local)(jmp_buf, int) = longjmp;
    static void (*kept)(jmp_buf, int) = longjmp;
    static struct {
        void (*f)(jmp_buf, int);
    } table = {longjmp};
    volatile int step = 0;
    int          v    = setjmp(jb);
    if (v && v != 7)
        return 1;
    switch (step++) {
        case 0:
            local(jb, 7);
            return 2;
        case 1:
            kept(jb, 7);
            return 3;
        case 2:
            table.f(jb, 7);
            return 4;
        case 3:
            throw_with(longjmp, jb);
            return 5;
    }
    return 42;
}

[[cccc::test(return = 42)]]
int test_install_by_pointer_raise_directly(void) {
    static signal_fn s = signal;
    hit                = 0;
    s(SIGTERM, on_signal);
    if (raise(SIGTERM) != 0 || hit != SIGTERM)
        return 1;
    return 42;
}

[[cccc::test(return = 42)]]
int test_install_directly_raise_by_pointer(void) {
    static struct {
        int (*r)(int);
    } table = {raise};
    hit     = 0;
    signal(SIGINT, on_signal);
    if (table.r(SIGINT) != 0 || hit != SIGINT)
        return 1;
    return 42;
}
#pragma cccc suite end
