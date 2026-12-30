// CCCC_FLAGS: --testing
// -c=native/-m const-folds sizeof/_Alignof/member offsets at parse time,
// then emits the aggregate definition alongside those folded literals --
// correct only if the host compiler independently arrives at the same
// layout CCCC did. Where it doesn't, the emitted C compiled clean, ran, and
// wrote out of bounds, with no diagnostic on either side -- and the
// native round-trip corpus couldn't see it: every affected test passed
// while doing exactly this.
//
// This is the systematic detector asked for: every emitted aggregate
// definition (struct/union/enum) now gets a `_Static_assert` guard next to
// it (sizeof, _Alignof, and __builtin_offsetof for each named non-bitfield
// member), converting any disagreement -- including ones nobody has found
// yet -- into a host compile error naming the type, instead of a silent
// out-of-bounds write.
//
// Deliberately its own file, same reason as test_suite_attributes_layout_
// 1129.c and test_suite_pragma_pack.c: needs to round-trip cleanly
// through the `test_native` pass, and every struct below is actually
// INSTANTIATED (a global variable) so the guard genuinely gets emitted --
// see serialize_layout_guards()'s own doc comment for why an unreferenced
// type gets no guard at all (and why test_suite_structs.c's own tc_bf1176_*
// structs, referenced only inside a compile-time-only _Static_assert, never
// trip one).
//
// Unnamed bit-field layout, where gcc on macOS differs, is in
// tests/test_layout_guard_zero_width.c.

#include <cccc/testing.h>
#include <setjmp.h>
#include <time.h>
#include <complex.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <uchar.h>
#include <wchar.h>

// An ordinary struct: every field of the guard (sizeof, _Alignof, and one
// __builtin_offsetof per member) is exercised here, cross-checked against
// both gcc-16 and clang while writing this test.
struct tc_layoutguard_plain {
    int  a;
    char b;
    long c;
}; // sizeof 16, _Alignof 8, offsetof(a)=0 offsetof(b)=4 offsetof(c)=8

struct tc_layoutguard_plain g_layoutguard_plain;

// jmp_buf (include/setjmp.h: `typedef long long jmp_buf[40];`) is
// deliberately widened to a safe upper bound covering every supported host
// -- CCCC's own folded size is intentionally NOT the real
// host's, so a guard on a struct containing one would fire on every host,
// gcc and clang alike. Excluded (type_contains_compiler_owned_layout()).
struct tc_layoutguard_with_jmp {
    int     x;
    jmp_buf env;
};

struct tc_layoutguard_with_jmp g_layoutguard_with_jmp;

// struct timespec is from_include and defers to the host's own real layout
// (type_layout_is_host_owned()) -- also excluded.
struct tc_layoutguard_with_ts {
    int             x;
    struct timespec t;
};

struct tc_layoutguard_with_ts g_layoutguard_with_ts;

[[cccc::test(return = 42)]]
int test_layout_guards_plain_struct(void) {
    _Static_assert(sizeof(struct tc_layoutguard_plain) == 16, "cccc");
    _Static_assert(_Alignof(struct tc_layoutguard_plain) == 8, "cccc");

    g_layoutguard_plain.a = 1;
    g_layoutguard_plain.b = 2;
    g_layoutguard_plain.c = 3;
    if (g_layoutguard_plain.a != 1 || g_layoutguard_plain.b != 2 ||
        g_layoutguard_plain.c != 3)
        return 1;

    return 42;
}

[[cccc::test(return = 42)]]
int test_layout_guards_excluded_members(void) {
    // Both structs above must still compile and behave normally under
    // -c=native even though neither gets a layout guard.
    g_layoutguard_with_jmp.x = 7;
    g_layoutguard_with_ts.x  = 9;
    if (g_layoutguard_with_jmp.x != 7 || g_layoutguard_with_ts.x != 9)
        return 1;

    return 42;
}

// A header's number type keeps the guards, so the host has to agree with cccc
// about the size of every one.
#define HOLDS(type)                                                            \
    static struct Holds_##type { char before; type value; char after; }        \
        holds_##type;
HOLDS(int8_t) HOLDS(int16_t) HOLDS(int32_t) HOLDS(int64_t) HOLDS(uint8_t)
HOLDS(uint16_t) HOLDS(uint32_t) HOLDS(uint64_t) HOLDS(int_least8_t)
HOLDS(int_least16_t) HOLDS(int_least32_t) HOLDS(int_least64_t)
HOLDS(uint_least8_t) HOLDS(uint_least16_t) HOLDS(uint_least32_t)
HOLDS(uint_least64_t) HOLDS(int_fast8_t) HOLDS(int_fast16_t)
HOLDS(int_fast32_t) HOLDS(int_fast64_t) HOLDS(uint_fast8_t)
HOLDS(uint_fast16_t) HOLDS(uint_fast32_t) HOLDS(uint_fast64_t) HOLDS(intptr_t)
HOLDS(uintptr_t) HOLDS(intmax_t) HOLDS(uintmax_t) HOLDS(size_t)
HOLDS(ptrdiff_t) HOLDS(wchar_t) HOLDS(max_align_t) HOLDS(nullptr_t)
HOLDS(wint_t) HOLDS(mbstate_t) HOLDS(char16_t) HOLDS(char32_t) HOLDS(jmp_buf)
HOLDS(va_list) HOLDS(bool) HOLDS(memory_order) HOLDS(atomic_flag)
HOLDS(atomic_bool) HOLDS(atomic_char) HOLDS(atomic_schar) HOLDS(atomic_uchar)
HOLDS(atomic_short) HOLDS(atomic_ushort) HOLDS(atomic_int) HOLDS(atomic_uint)
HOLDS(atomic_long) HOLDS(atomic_ulong) HOLDS(atomic_llong)
HOLDS(atomic_ullong) HOLDS(atomic_char16_t) HOLDS(atomic_char32_t)
HOLDS(atomic_wchar_t) HOLDS(atomic_int_least8_t) HOLDS(atomic_uint_least8_t)
HOLDS(atomic_int_least16_t) HOLDS(atomic_uint_least16_t)
HOLDS(atomic_int_least32_t) HOLDS(atomic_uint_least32_t)
HOLDS(atomic_int_least64_t) HOLDS(atomic_uint_least64_t)
HOLDS(atomic_int_fast8_t) HOLDS(atomic_uint_fast8_t)
HOLDS(atomic_int_fast16_t) HOLDS(atomic_uint_fast16_t)
HOLDS(atomic_int_fast32_t) HOLDS(atomic_uint_fast32_t)
HOLDS(atomic_int_fast64_t) HOLDS(atomic_uint_fast64_t) HOLDS(atomic_intptr_t)
HOLDS(atomic_uintptr_t) HOLDS(atomic_size_t) HOLDS(atomic_ptrdiff_t)
HOLDS(atomic_intmax_t) HOLDS(atomic_uintmax_t)

[[cccc::test(return = 42)]]
int test_layout_guards_header_types(void) {
    holds_uint8_t.after  = 40;
    holds_va_list.before = 2;
    return holds_uint8_t.after + holds_va_list.before + holds_jmp_buf.after;
}
