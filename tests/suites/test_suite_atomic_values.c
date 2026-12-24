// CCCC_FLAGS: --testing
#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <stdatomic.h>
#include <threads.h>

struct Pair { int a, b; };
struct Three { char c[3]; };
struct Big { int a[10]; };
union Num { int i; float f; };

static _Atomic struct Pair g_pair;

#pragma cccc suite begin "atomic values"

[[cccc::test(return = 42)]]
int store_converts_to_floating(void) {
    _Atomic double d;
    _Atomic float f;
    _Atomic long double l;
    atomic_store(&d, 7);
    atomic_store(&f, 7);
    atomic_store(&l, 7);
    return atomic_load(&d) == 7.0 && atomic_load(&f) == 7.0f && atomic_load(&l) == 7.0L ? 42 : 1;
}

[[cccc::test(return = 42)]]
int store_converts_from_floating(void) {
    atomic_int i;
    atomic_long l;
    atomic_uchar c;
    atomic_store(&i, 7.9);
    atomic_store(&l, -7.9f);
    atomic_store(&c, 300);
    return atomic_load(&i) == 7 && atomic_load(&l) == -7 && atomic_load(&c) == 44 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int store_converts_to_bool(void) {
    atomic_bool b;
    atomic_store(&b, 256);
    if (atomic_load(&b) != 1)
        return 1;
    atomic_store(&b, 0.5);
    return atomic_load(&b) == 1 ? 42 : 2;
}

[[cccc::test(return = 42)]]
int exchange_converts(void) {
    atomic_int i = 1;
    if (atomic_exchange(&i, 7.9) != 1 || atomic_load(&i) != 7)
        return 1;
    int seen = 7;
    if (!atomic_compare_exchange_strong(&i, &seen, 9.9))
        return 2;
    return atomic_load(&i) == 9 ? 42 : 3;
}

[[cccc::test(return = 42)]]
int float16_values(void) {
    _Atomic _Float16 h;
    atomic_store(&h, 4.5);
    if (atomic_load(&h) != 4.5f)
        return 1;
    h = 2.5f16;
    return atomic_load(&h) == 2.5f ? 42 : 2;
}

[[cccc::test(return = 42)]]
int struct_store_copies(void) {
    _Atomic struct Pair p;
    struct Pair v = {1, 2};
    atomic_store(&p, v);
    v.a = 9;
    struct Pair r = atomic_load(&p);
    return r.a == 1 && r.b == 2 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int struct_load_is_a_copy(void) {
    struct Pair v = {1, 2};
    atomic_store(&g_pair, v);
    int before = atomic_load(&g_pair).b;
    v.b = 8;
    int sum = ({ struct Pair old = atomic_load(&g_pair); atomic_store(&g_pair, v); old.b; });
    return before == 2 && sum == 2 && atomic_load(&g_pair).b == 8 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int other_struct_sizes(void) {
    _Atomic struct Three t;
    _Atomic struct Big b;
    _Atomic union Num n;
    atomic_store(&t, ((struct Three){{1, 2, 3}}));
    atomic_store(&b, ((struct Big){{[0] = 4, [9] = 5}}));
    atomic_store_explicit(&n, (union Num){.f = 1.5f}, memory_order_release);
    return atomic_load(&t).c[2] == 3 && atomic_load(&b).a[9] == 5 &&
                   atomic_load_explicit(&n, memory_order_acquire).f == 1.5f
               ? 42
               : 1;
}

[[cccc::test(return = 42)]]
int plain_objects(void) {
    struct Pair p = {0}, v = {3, 4};
    double d = 0;
    __atomic_store_n(&p, v, __ATOMIC_SEQ_CST);
    __atomic_store_n(&d, 3, __ATOMIC_SEQ_CST);
    return p.b == 4 && __atomic_load_n(&d, __ATOMIC_SEQ_CST) == 3.0 ? 42 : 1;
}

static int join3(int x, int y, int z) {
    return x * 100 + y * 10 + z;
}

[[cccc::test(return = 42)]]
int operations_inside_call_arguments(void) {
    atomic_int x = 5;
    int e = 6;
    if (join3(3, 4, atomic_exchange(&x, 6)) != 345)
        return 1;
    if (join3(3, 4, atomic_compare_exchange_strong(&x, &e, 7)) != 341)
        return 2;
    struct Pair s, t = {1, 2};
    if (join3(3, 4, (s = t).b) != 342 || join3((s = t).a, 4, (s = t, s.b)) != 142)
        return 3;
    atomic_store(&g_pair, t);
    return join3(3, 4, atomic_load(&g_pair).b) == 342 ? 42 : 4;
}

[[cccc::comptime]] Node *seven(void) { return Quote("7"); }

[[cccc::test(return = 42)]]
int comptime_call_operand(void) {
    atomic_int x = 5;
    int e = 5;
    atomic_compare_exchange_strong(&x, &e, seven());
    if (atomic_load(&x) != 7)
        return 1;
    atomic_exchange(&x, seven() + 1);
    return atomic_load(&x) == 8 ? 42 : 2;
}

[[cccc::test(return = 42)]]
int compare_exchange_in_a_block(void) {
    atomic_int x = 5;
    atomic_int *px = &x;
    int want = 6;
    void (^swap)(void) = ^{
        int e = 5;
        atomic_compare_exchange_strong(px, &e, want);
    };
    swap();
    return atomic_load(&x) == 6 ? 42 : 1;
}

static int shared_data;
static _Atomic double shared_flag;

static int publish(void *arg) {
    (void)arg;
    shared_data = 42;
    atomic_store_explicit(&shared_flag, 1, memory_order_release);
    return 0;
}

[[cccc::test(return = 42)]]
int double_flag_publishes_data(void) {
    thrd_t t;
    if (thrd_create(&t, publish, nullptr) != thrd_success)
        return 1;
    while (atomic_load_explicit(&shared_flag, memory_order_acquire) != 1.0)
        thrd_yield();
    int got = shared_data;
    thrd_join(t, nullptr);
    return got;
}

#pragma cccc suite end
