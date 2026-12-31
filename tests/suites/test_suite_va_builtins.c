// CCCC_FLAGS: --testing

// Suite: the __builtin_va_* names, which need no <stdarg.h>.

#include <cccc/testing.h>
#pragma cccc suite begin "va_builtins"

#define IS(type, value) _Generic((value), type: 1, default: 0)
struct small { float x, y; };
struct large { long a[5]; };
union either { long l; double d; };

static int sum(int n, ...) {
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    int total = 0;
    while (n--)
        total += __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return total;
}
[[cccc::test]] void test_registers_and_stack(void) {
    AssertEq(sum(0), 0);
    AssertEq(sum(1, 42), 42);
    AssertEq(sum(12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12), 78);
}

static long nine(int a, int b, int c, int d, int e, int f, int g, int h, int i,
                 ...) {
    __builtin_va_list ap;
    __builtin_va_start(ap);
    long r = __builtin_va_arg(ap, long);
    r      = r * 10 + __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return r + a + b + c + d + e + f + g + h + i;
}
[[cccc::test]] void test_more_parameters_than_registers(void) {
    AssertEq(nine(0, 0, 0, 0, 0, 0, 0, 0, 100, 3L, 4), 134);
}

static double mixed(int n, ...) {
    __builtin_va_list ap, copy;
    __builtin_va_start(ap, n);
    double       r = __builtin_va_arg(ap, double);
    struct small s = __builtin_va_arg(ap, struct small);
    __builtin_va_copy(copy, ap);
    r += s.y + __builtin_va_arg(ap, struct large).a[4];
    r += __builtin_va_arg(ap, union either).d;
    r += *__builtin_va_arg(ap, int *);
    r += __builtin_va_arg(copy, struct large).a[0];
    __builtin_va_end(copy);
    __builtin_va_end(ap);
    return r;
}
[[cccc::test]] void test_types(void) {
    int x = 1000;
    AssertTrue(mixed(0, 0.5, (struct small){1, 2}, (struct large){{7, 0, 0, 0, 9}},
                     (union either){.d = 20}, &x) == 1038.5);
}

static int calls;
static __builtin_va_list *next(__builtin_va_list *ap) {
    calls++;
    return ap;
}
static int through_pointer(int n, ...) {
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    int a = __builtin_va_arg(*next(&ap), int);
    int b = __builtin_va_arg(*next(&ap), int);
    __builtin_va_end(ap);
    return a * 10 + b;
}
[[cccc::test]] void test_list_is_evaluated_once(void) {
    AssertEq(through_pointer(2, 4, 2), 42);
    AssertEq(calls, 2);
}

static int from_parameter(__builtin_va_list ap) {
    return __builtin_va_arg(ap, int);
}
static int forward(int n, ...) {
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    int r = from_parameter(ap);
    __builtin_va_end(ap);
    return r;
}
[[cccc::test]] void test_parameter(void) { AssertEq(forward(1, 42), 42); }

[[cccc::test]] void test_has_builtin(void) {
#if !__has_builtin(__builtin_va_start) || !__has_builtin(__builtin_va_arg) ||  \
    !__has_builtin(__builtin_va_copy) || !__has_builtin(__builtin_va_end)
    AssertTrue(false);
#endif
}

#include <stdarg.h>
#include <stdio.h>
static int same_type(char *out, const char *format, ...) {
    __builtin_va_list ap;
    va_start(ap, format);
    va_list *p = &ap;
    int      n = vsprintf(out, format, *p);
    va_end(ap);
    return n;
}
[[cccc::test]] void test_header_afterwards(void) {
    char text[32];
    AssertEq(same_type(text, "%d %s", 42, "x"), 4);
    AssertTrue(text[0] == '4' && text[3] == 'x');
}

#include <cccc/reflection.h>
@comptime Node *next_int(Node *ap) {
    return Quote("__builtin_va_arg($1, int)", ap);
}
static int quoted(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int r = next_int(ap) * 10;
    r += next_int(ap);
    va_end(ap);
    return r;
}
[[cccc::test]] void test_quoted(void) { AssertEq(quoted(2, 4, 2), 42); }

#pragma cccc suite end
