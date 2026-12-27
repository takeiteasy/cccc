// CCCC_VM_SKIP: vectors are passed by value only in a native build
// Vectors as parameters, results, block captures and `...` arguments.
#include <stdarg.h>

typedef int    i4 __attribute__((vector_size(16)));
typedef float  f4 __attribute__((vector_size(16)));
typedef double d2 __attribute__((vector_size(16)));
typedef char   c8 __attribute__((vector_size(8)));
typedef long   l4 __attribute__((vector_size(32)));

struct pair {
    i4  v;
    int n;
};

static f4 mul(f4 a, f4 b) { return a * b; }
static i4 mixed(int n, i4 a, double d, c8 c, struct pair p) {
    return a * n + (int)d + c[0] + p.v;
}
static l4   wide(l4 a) { return a + 1; }
static i4   mask(d2 a, d2 b) { return (i4)(a < b); }
static i4   smaller(f4 a, f4 b) { return a < b; }
static i4   apply(i4 (*f)(i4, i4), i4 a) { return f(a, a); }
static i4   add(i4 a, i4 b) { return a + b; }
static i4   sub(i4 a, i4 b) { return a - b; }
static i4   changed(i4 a) { a[0] = 9; return a; }
static int  sum(const i4 a) { return a[0] + a[1] + a[2] + a[3]; }
static i4   whole(struct pair p) { return p.v; }
i4          declared(i4, f4);
i4          declared(i4 a, f4 b) { return a + (i4)b; }

static i4 no_result(void) {}

static i4 total(int n, ...) {
    va_list ap;
    va_start(ap, n);
    i4 r = {0};
    while (n--)
        r += va_arg(ap, i4);
    va_end(ap);
    return r;
}

static i4 second_minus_first(int n, ...) {
    va_list ap;
    va_start(ap, n);
    i4 a = va_arg(ap, i4), b = va_arg(ap, i4);
    va_end(ap);
    return b - a;
}

static int cleaned;
static void done(int *p) { cleaned += *p; }
static void wipe(i4 *p) { (*p)[0] = 0; }
static i4   sum_with_cleanup(i4 a, i4 b) {
    int k __attribute__((cleanup(done))) = 1;
    return a + b;
}
static i4 result_before_cleanup(void) {
    i4 v __attribute__((cleanup(wipe))) = {7};
    return v;
}

static int calls;
static i4  next(void) { return (i4){++calls}; }

#define CHECK(ok)                                                             \
    do {                                                                      \
        if (!(ok))                                                            \
            return __LINE__ % 251;                                             \
    } while (0)

int main(void) {
    f4 f = {1, 2, 3, 4};
    i4 i = {1, 2, 3, 4};
    CHECK(mul(f, f)[3] == 16);
    CHECK(mixed(2, i, 3.5, (c8){7}, (struct pair){i, 1})[1] == 16);
    CHECK(wide((l4){1, 2, 3, 4})[3] == 5);
    CHECK(mask((d2){1, 2}, (d2){2, 1})[0] == -1);
    CHECK(smaller(f, f + 1)[2] == -1);
    CHECK(apply(add, i)[1] == 4);
    CHECK(changed(i)[0] == 9 && i[0] == 1);
    CHECK(sum(i + i) == 20);
    CHECK(whole((struct pair){i, 1})[2] == 3);
    CHECK(declared(i, (f4){0})[0] == 1);
    CHECK(total(3, i, i + 1, next())[0] == 4);

    CHECK(no_result()[2] == 0);
    calls = 0;
    CHECK((next() - next())[0] == -1);
    CHECK((add(next(), next()) * next())[0] == 35);
    i4 (*fp)(i4, i4) = sub;
    i4 (^diff)(i4, i4) = ^(i4 a, i4 b) { return a - b; };
    CHECK(sub(next(), next())[0] == -1);
    CHECK(fp(next(), next())[0] == -1);
    CHECK(diff(next(), next())[0] == -1);
    CHECK(second_minus_first(2, next(), next())[0] == 1);

    CHECK(sum_with_cleanup(i, i)[3] == 8 && cleaned == 1);
    CHECK(result_before_cleanup()[0] == 7);

    i4 (^scale)(i4) = ^(i4 a) { return a * i; };
    CHECK(scale(i)[3] == 16);
    i4 copied = i;
    i4 (^outer)(void) = ^{
        i4 (^inner)(void) = ^{ return copied + 1; };
        return inner();
    };
    copied[0] = 9;
    CHECK(outer()[0] == 2);
    __block i4 state = i;
    ^{ state += 1; }();
    CHECK(state[0] == 2);
    __auto_type inferred = ^(i4 a) { return a + 1; };
    CHECK(inferred(i)[1] == 3);
    i4 nested(i4 a) { return a + i; }
    CHECK(nested(i)[2] == 6);
    return 42;
}
