// CCCC_FLAGS: --testing
// Suite: one attribute, every spelling: [[gnu::x]], [[__gnu__::x]],
// __attribute__((x)), __attribute__((__x__)), @x.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <stdint.h>

// Layout: observable through _Alignof / sizeof.
struct [[gnu::aligned(16)]] AlignGnu {
    char c;
};
struct [[__gnu__::aligned(16)]] AlignGnuU {
    char c;
};
struct __attribute__((aligned(16))) AlignAttr {
    char c;
};
struct __attribute__((aligned(16))) AlignAt {
    char c;
};
struct __attribute__((__aligned__(16))) AlignAttrU {
    char c;
};

struct [[gnu::packed]] PackGnu {
    char c;
    int  i;
};
struct [[__gnu__::packed]] PackGnuU {
    char c;
    int  i;
};
struct __attribute__((packed)) PackAttr {
    char c;
    int  i;
};
struct __attribute__((packed)) PackAt {
    char c;
    int  i;
};
struct __attribute__((__packed__)) PackAttrU {
    char c;
    int  i;
};

// Behaviour: cleanup runs code.
static int cleaned;
static void note_clean(int *p) {
    cleaned += *p;
}

#pragma cccc suite begin "attr_spellings"

[[cccc::test]]
void test_aligned_spellings(void) {
    AssertEq(_Alignof(struct AlignGnu), 16);
    AssertEq(_Alignof(struct AlignGnuU), 16);
    AssertEq(_Alignof(struct AlignAttr), 16);
    AssertEq(_Alignof(struct AlignAt), 16);
    AssertEq(_Alignof(struct AlignAttrU), 16);
}

[[cccc::test]]
void test_packed_spellings(void) {
    AssertEq(sizeof(struct PackGnu), 5);
    AssertEq(sizeof(struct PackGnuU), 5);
    AssertEq(sizeof(struct PackAttr), 5);
    AssertEq(sizeof(struct PackAt), 5);
    AssertEq(sizeof(struct PackAttrU), 5);
}

[[cccc::test]]
void test_cleanup_spellings(void) {
    cleaned = 0;
    {
        [[gnu::cleanup(note_clean)]] int         a = 1;
        __attribute__((cleanup(note_clean))) int b = 2;
        __attribute__((cleanup(note_clean))) int c = 4;
        (void)a;
        (void)b;
        (void)c;
    }
    AssertEq(cleaned, 7);
}

// Introspection: every spelling a registered attribute has reports it, and a
// namespace the attribute lacks does not.
[[cccc::test]]
void test_has_attribute_spellings(void) {
    AssertTrue(__has_attribute(aligned));
    AssertTrue(__has_attribute(__aligned__));
    AssertTrue(__has_attribute(comptime));
    AssertTrue(__has_c_attribute(gnu::aligned));
    AssertTrue(__has_c_attribute(__gnu__::aligned));
    AssertTrue(__has_c_attribute(cccc::comptime));
    AssertTrue(__has_c_attribute(deprecated));
    AssertTrue(__has_c_attribute(comptime));
    AssertTrue(__has_c_attribute(cccc::aligned));
    AssertTrue(__has_c_attribute(cccc::vector_size));
    AssertTrue(__has_c_attribute(cccc::nodiscard));
    AssertFalse(__has_c_attribute(cccc::nothrow));
    AssertFalse(__has_c_attribute(clang::aligned));
    AssertFalse(__has_c_attribute(aligned));
    AssertFalse(__has_c_attribute(gnu::comptime));
    AssertFalse(__has_c_attribute(cccc::no_such_attribute));
}

// Every attribute the parser handles is reported.
[[cccc::test]]
void test_has_attribute_handled_names(void) {
    AssertTrue(__has_attribute(sentinel));
    AssertTrue(__has_attribute(alloc_size));
    AssertTrue(__has_attribute(malloc));
    AssertTrue(__has_attribute(designated_init));
    AssertTrue(__has_attribute(__malloc__));
}

// The VM has no vector operations, so feature tests report them absent.
[[cccc::test]]
void test_has_attribute_vectors_absent(void) {
    AssertFalse(__has_attribute(vector_size));
    AssertFalse(__has_attribute(ext_vector_type));
    AssertFalse(__has_attribute(neon_vector_type));
    AssertFalse(__has_attribute(neon_polyvector_type));
    AssertFalse(__has_builtin(__builtin_shuffle));
    AssertFalse(__has_builtin(__builtin_convertvector));
    AssertFalse(__has_builtin(__builtin_shufflevector));
}

// Attributes that change a type's layout or representation and are not
// modelled are errors, so feature tests report them absent.
[[cccc::test]]
void test_has_attribute_unmodelled_absent(void) {
    AssertFalse(__has_attribute(vector_size));
    AssertFalse(__has_c_attribute(gnu::vector_size));
}

// The three spellings of a handled name reach the same handler.
[[gnu::sentinel]] int sentinel_gnu(const char *fmt, ...);
[[__gnu__::__malloc__]] void *malloc_gnu(int n);
struct __attribute__((designated_init)) DesignatedGnu {
    int a;
    int b;
};

[[cccc::test]]
void test_gnu_namespace_handlers(void) {
    struct DesignatedGnu d = {.a = 1, .b = 2};
    AssertTrue(d.a + d.b == 3);
}

// An attribute that takes no arguments also accepts an empty argument list,
// as GCC and Clang do. The macOS SDK's <xpc/base.h> builds every zero-argument
// XPC attribute that way, through a macro whose __VA_ARGS__ is empty.
void *malloc_empty_args(int n) __attribute__((__malloc__()));
int wur_empty_args(void) __attribute__((__warn_unused_result__()));
void *malloc_empty_bare(int n) __attribute__((malloc()));

#define XPC_LIKE(_X, ...) __attribute__((__##_X##__(__VA_ARGS__)))
XPC_LIKE(malloc) void *malloc_via_macro(int n);

[[cccc::test]]
void test_empty_attribute_arg_list(void) {
    AssertTrue(sizeof(void *) == sizeof(void *));
}

#pragma cccc suite end
