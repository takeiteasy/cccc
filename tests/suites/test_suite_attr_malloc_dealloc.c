// CCCC_FLAGS: --testing
// Suite: __attribute__((malloc(fn))) and malloc(fn, pos) compile and run.

#include <cccc/testing.h>
#include <stdio.h>
#include <stdlib.h>

static void release(void *p) {
    free(p);
}
static void release_second(int tag, void *p) {
    (void)tag;
    free(p);
}

__attribute__((malloc(release))) static int *one_arg(void) {
    return malloc(sizeof(int));
}
[[gnu::malloc(release_second, 2)]]
static int *two_args(void) {
    return malloc(sizeof(int));
}
static int *several(void)
    __attribute__((malloc, __malloc__(release, 1), malloc(free, 1)));
static int *several(void) {
    return malloc(sizeof(int));
}
extern FILE *open_log(const char *) __attribute__((malloc(fclose, 1)));
extern void *raw(size_t) __attribute__((malloc(__builtin_free, 1)));
// Declared here and defined nowhere.
void        elsewhere(void *);
extern void *from_elsewhere(int) __attribute__((malloc(elsewhere, 1)));

// Named only by the attribute.
static void unused_release(void *p) {
    free(p);
}
__attribute__((malloc(unused_release, 1))) static int *zeroed(void) {
    return calloc(1, sizeof(int));
}

[[cccc::test(return = 42)]]
int test_calls(void) {
    int *a = one_arg(), *b = two_args(), *c = several(), *d = zeroed();
    *a = 20;
    *b = 12;
    *c = 10;
    int r = *a + *b + *c + *d;
    release(a);
    release_second(0, b);
    free(c);
    free(d);
    return r;
}
