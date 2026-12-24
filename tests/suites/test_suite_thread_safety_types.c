// CCCC_FLAGS: --testing -fthread-safety
// CCCC_NATIVE_SKIP: -fthread-safety is VM-only
// Races on floating-point, aggregate and library-call accesses.
#include <cccc/testing.h>
#include <complex.h>
#include <stdatomic.h>
#include <string.h>
#include <threads.h>

#define QUIET(name)  [[cccc::test(return = 42, reject_stderr = "DETECTED")]] int name(void)
#define RACES(name)  [[cccc::test(return = 42, expect_stderr = "DATA RACE DETECTED")]] int name(void)
#define MIXES(name)  [[cccc::test(return = 42, expect_stderr = "MIXED ATOMIC/NON-ATOMIC")]] int name(void)

static _Atomic int step; // only used relaxed: takes turns, orders nothing

// Runs `fn` in a thread, then `mine` here while that thread is unjoined.
static int beside(thrd_start_t fn, thrd_start_t mine) {
    thrd_t t;
    step = 0;
    Assert(thrd_create(&t, fn, NULL) == thrd_success);
    while (!atomic_load_explicit(&step, memory_order_relaxed))
        thrd_yield();
    mine(NULL);
    thrd_join(t, NULL);
    return 42;
}
static int after(thrd_start_t fn, thrd_start_t mine) {
    thrd_t t;
    Assert(thrd_create(&t, fn, NULL) == thrd_success);
    thrd_join(t, NULL);
    mine(NULL);
    return 42;
}

#define DOES(name, ...)                                                        \
    static int name(void *arg) {                                               \
        (void)arg;                                                             \
        __VA_ARGS__;                                                           \
        atomic_store_explicit(&step, 1, memory_order_relaxed);                 \
        return 0;                                                              \
    }

// ---- floating point ----

static double            d, ds[8];
static float             f, fs[8];
static long double       ld;
static _Float16          h;
static double _Complex   z;
static volatile int      three = 3;

DOES(write_d, d = 1.5)
DOES(read_d, Assert(d < 2))
DOES(write_f, f = 1.5f)
DOES(read_f, Assert(f < 2))
DOES(write_ds, ds[three] = 1.5)
DOES(read_ds, Assert(ds[three] < 2))
DOES(write_ds_next, ds[three + 1] = 1.5)
DOES(write_fs, fs[three] = 1.5f)
DOES(read_fs, Assert(fs[three] < 2))
DOES(write_fs_next, fs[three + 1] = 1.5f)
DOES(write_ld, ld = 1.5L)
DOES(write_h, h = 1.5f16)
DOES(write_z, z = 1.5)

RACES(double_writes) { return beside(write_d, write_d); }
RACES(double_write_then_read) { return beside(write_d, read_d); }
RACES(double_read_then_write) { return beside(read_d, write_d); }
QUIET(double_reads) { return beside(read_d, read_d); }
QUIET(double_after_join) { return after(write_d, write_d); }
RACES(float_writes) { return beside(write_f, write_f); }
RACES(float_write_then_read) { return beside(write_f, read_f); }
QUIET(float_after_join) { return after(write_f, read_f); }
RACES(double_elements) { return beside(write_ds, read_ds); }
QUIET(neighbouring_doubles) { return beside(write_ds, write_ds_next); }
RACES(float_elements) { return beside(write_fs, read_fs); }
QUIET(neighbouring_floats) { return beside(write_fs, write_fs_next); }
RACES(long_doubles) { return beside(write_ld, write_ld); }
RACES(half_floats) { return beside(write_h, write_h); }
RACES(complex_numbers) { return beside(write_z, write_z); }

// A local shared through a pointer, which the owner uses by name.
static double *shared_local;
static float  *shared_float;
DOES(write_shared, *shared_local = 1.5)
DOES(write_shared_float, *shared_float = 1.5f)
static int own_local(thrd_start_t fn) {
    double x = 0;
    float  y = 0;
    thrd_t t;
    shared_local = &x;
    shared_float = &y;
    step         = 0;
    thrd_create(&t, fn, NULL);
    while (!atomic_load_explicit(&step, memory_order_relaxed))
        thrd_yield();
    x = 2;
    y = 2;
    thrd_join(t, NULL);
    return 40 + (int)x;
}
RACES(local_double) { return own_local(write_shared); }
RACES(local_float) { return own_local(write_shared_float); }

// ---- aggregates ----

struct S {
    int a[8];
};
static struct S s1, s2, s3;
static __int128 wide;
typedef float   v4 __attribute__((vector_size(16)));
static v4       v;

DOES(copy_into_s1, s1 = s2)
DOES(copy_from_s1, s3 = s1)
DOES(copy_from_s2, s3 = s2)
DOES(clear_s1, s1 = (struct S){0})
DOES(write_member, s1.a[5] = 1)
DOES(write_wide, wide = 1)
DOES(read_wide, Assert(wide < 2))
DOES(write_v, v = (v4){1, 2, 3, 4})
static int sum_of(struct S s) { return s.a[0] + s.a[7]; }
DOES(pass_s1, sum_of(s1))

RACES(struct_copies) { return beside(copy_into_s1, copy_into_s1); }
RACES(struct_read_and_write) { return beside(copy_from_s1, copy_into_s1); }
QUIET(struct_reads) { return beside(copy_into_s1, copy_from_s2); }
RACES(struct_and_member) { return beside(copy_into_s1, write_member); }
RACES(struct_cleared) { return beside(copy_from_s1, clear_s1); }
RACES(struct_passed) { return beside(write_member, pass_s1); }
QUIET(struct_after_join) { return after(copy_into_s1, copy_from_s1); }
RACES(int128s) { return beside(write_wide, write_wide); }
RACES(int128_read) { return beside(write_wide, read_wide); }
RACES(vectors) { return beside(write_v, write_v); }

// Returned structs go through buffers every thread shares.
static struct S make(int n) { return (struct S){{n}}; }
static int      make_many(void *arg) {
    (void)arg;
    int sum = 0;
    for (int i = 0; i < 40; i++)
        sum += make(1).a[0];
    atomic_store_explicit(&step, 1, memory_order_relaxed);
    return sum;
}
QUIET(returned_structs) { return beside(make_many, make_many); }

// ---- _Atomic objects with no atomic instruction in the VM ----

static _Atomic double          ad;
static _Atomic float           af;
static _Atomic _Float16        ah;
static _Atomic struct S        as, bs, cs;
static _Atomic double _Complex az;
static _Atomic __int128        aw;

DOES(store_ad, ad = 1.5)
DOES(store_ad_macro, atomic_store(&ad, 1.5))
DOES(load_ad, Assert(ad < 2))
DOES(load_ad_macro, Assert(atomic_load(&ad) < 2))
DOES(store_af, af = 1.5f)
DOES(load_af_macro, Assert(atomic_load(&af) < 2))
DOES(store_ah, ah = 1.5f16)
DOES(store_as, as = s2)
DOES(load_as, s3 = as)
DOES(load_as_only, struct S s = as; (void)s)
DOES(pass_as, sum_of(as))
static int sum_all(struct S a, struct S b, struct S c) {
    return a.a[0] + b.a[0] + c.a[0];
}
DOES(store_as_all, as = bs = cs = s2)
DOES(pass_as_all, sum_all(as, bs, cs))
DOES(store_az, az = 1.5)
DOES(load_az, double _Complex c = az; (void)c)
DOES(store_aw, aw = 1)
DOES(load_aw, __int128 w = aw; (void)w)
DOES(plain_ad, *(double *)&ad = 1)
DOES(plain_aw, *(__int128 *)&aw = 1)
DOES(plain_as, ((struct S *)&as)->a[5] = 1)

QUIET(atomic_double) {
    beside(store_ad, store_ad);
    beside(store_ad, load_ad);
    beside(store_ad_macro, load_ad_macro);
    return beside(store_ad, load_ad_macro);
}
QUIET(atomic_float) { return beside(store_af, load_af_macro); }
QUIET(atomic_half) { return beside(store_ah, store_ah); }
QUIET(atomic_struct) {
    beside(store_as, store_as);
    beside(store_as, pass_as);
    beside(store_as_all, pass_as_all);
    return beside(store_as, load_as_only);
}
QUIET(atomic_complex) {
    beside(store_az, store_az);
    return beside(store_az, load_az);
}
QUIET(atomic_int128) {
    beside(store_aw, store_aw);
    return beside(store_aw, load_aw);
}
MIXES(atomic_double_and_plain) { return beside(store_ad, plain_ad); }
MIXES(atomic_int128_and_plain) { return beside(plain_aw, load_aw); }
MIXES(atomic_struct_and_member) { return beside(store_as, plain_as); }

static int publish_double(void *arg) {
    (void)arg;
    d = 1.5;
    atomic_store_explicit(&ad, 7.0, memory_order_release);
    return 0;
}
static int publish_double_relaxed(void *arg) {
    (void)arg;
    d = 1.5;
    atomic_store_explicit(&ad, 7.0, memory_order_relaxed);
    return 0;
}
static int read_published(thrd_start_t fn) {
    thrd_t t;
    ad = 0;
    thrd_create(&t, fn, NULL);
    while (atomic_load_explicit(&ad, memory_order_acquire) != 7)
        thrd_yield();
    Assert(d == 1.5);
    thrd_join(t, NULL);
    return 42;
}
QUIET(atomic_double_orders) { return read_published(publish_double); }
// Through the builtin, which keeps the pointer's _Atomic.
static int publish_double_builtin(void *arg) {
    (void)arg;
    d = 1.5;
    __atomic_store_n(&ad, 7.0, __ATOMIC_RELAXED);
    return 0;
}
RACES(relaxed_builtin_double) { return read_published(publish_double_builtin); }
RACES(relaxed_double_does_not) { return read_published(publish_double_relaxed); }

// ---- library calls ----

static char             text[64], other[64];
static volatile size_t  eight = 8;
[[cccc::test_setup]] void reset(void) {
    memset(text, 0, sizeof text);
    memset(other, 0, sizeof other);
    memcpy(text, "hello", 5);
    memcpy(other, "hello", 5);
}

DOES(poke_0, text[0] = 'h')
DOES(poke_2, text[2] = 'l')
DOES(poke_5, text[5] = 0)
DOES(poke_7, text[7] = 0)
DOES(poke_8, text[8] = 0)
DOES(poke_20, text[20] = 0)
DOES(peek_2, Assert(text[2]))
DOES(peek_7, Assert(!text[7]))

DOES(memcpy_to, memcpy(text, other, eight))
DOES(memcpy_from, memcpy(other, text, eight))
DOES(memmove_to, memmove(text, other, eight))
DOES(memset_it, memset(text, 'l', eight))
DOES(memcmp_it, (void)memcmp(other, text, eight))
DOES(strlen_it, (void)strlen(text))
DOES(strcpy_to, strcpy(text, other))
DOES(strcpy_from, strcpy(other, text))
DOES(strncpy_to, strncpy(text, other, eight))
DOES(strncpy_from, strncpy(other, text, 3))
DOES(strcat_to, strcat(text, other))
DOES(strcat_from, strcat(other, text))
DOES(strncat_to, strncat(text, other, 2))
DOES(strncat_from, strncat(other, text, 3))
DOES(strcmp_it, (void)strcmp(other, text))
DOES(strncmp_it, (void)strncmp(other, text, 3))
DOES(strchr_it, (void)strchr(text, 'e'))
DOES(strrchr_it, (void)strrchr(text, 'e'))
DOES(memcpy_pointer, void *(*volatile copy)(void *, const void *, size_t) = memcpy;
     copy(text, other, eight))

RACES(memcpy_writes) { return beside(poke_7, memcpy_to); }
RACES(memcpy_reads) { return beside(poke_7, memcpy_from); }
QUIET(memcpy_stops) { return beside(poke_8, memcpy_to); }
QUIET(memcpy_only_reads_its_source) { return beside(peek_7, memcpy_from); }
RACES(memcpy_through_a_pointer) { return beside(poke_7, memcpy_pointer); }
RACES(memmove_writes) { return beside(peek_7, memmove_to); }
RACES(memset_writes) { return beside(peek_2, memset_it); }
QUIET(memset_stops) { return beside(poke_8, memset_it); }
RACES(memcmp_reads) { return beside(poke_7, memcmp_it); }
RACES(strlen_reads_the_terminator) { return beside(poke_5, strlen_it); }
QUIET(strlen_stops) { return beside(poke_7, strlen_it); }
RACES(strcpy_writes) { return beside(poke_5, strcpy_to); }
RACES(strcpy_reads) { return beside(poke_5, strcpy_from); }
QUIET(strcpy_stops) { return beside(poke_7, strcpy_to); }
RACES(strncpy_pads) { return beside(peek_7, strncpy_to); }
QUIET(strncpy_reads_no_further) { return beside(poke_5, strncpy_from); }
RACES(strcat_appends) { return beside(peek_7, strcat_to); }
RACES(strcat_reads_what_is_there) { return beside(poke_0, strcat_to); }
RACES(strcat_reads_its_source) { return beside(poke_5, strcat_from); }
QUIET(strcat_stops) { return beside(poke_20, strcat_to); }
RACES(strncat_terminates) { return beside(peek_7, strncat_to); }
QUIET(strncat_stops) { return beside(poke_8, strncat_to); }
QUIET(strncat_reads_no_further) { return beside(poke_5, strncat_from); }
RACES(strcmp_reads) { return beside(poke_5, strcmp_it); }
RACES(strncmp_reads) { return beside(poke_2, strncmp_it); }
QUIET(strncmp_stops) { return beside(poke_5, strncmp_it); }
RACES(strchr_reads) { return beside(poke_0, strchr_it); }
QUIET(strchr_stops_at_a_match) { return beside(poke_2, strchr_it); }
RACES(strrchr_reads_it_all) { return beside(poke_5, strrchr_it); }
