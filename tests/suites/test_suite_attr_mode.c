// CCCC_FLAGS: --testing
// Suite: __attribute__((mode(m))).

#include <cccc/testing.h>
typedef int          word_t __attribute__((__mode__(__word__)));
typedef unsigned int u8 __attribute__((mode(QI)));
typedef int __attribute__((mode(HI))) i16;
typedef int                      i32 __attribute__((mode(SI)));
typedef unsigned                 ptr_int __attribute__((mode(pointer)));
__attribute__((mode(TI))) int    wide;
typedef float                    f16 __attribute__((__mode__(__HF__)));
typedef float                    f64 __attribute__((mode(DF)));
typedef _Complex float           c64 __attribute__((mode(DC)));
// There is no complex _Float16, so only the layout is there.
typedef _Complex float cf16 __attribute__((__mode__(__HC__)));

struct Packet {
    unsigned int word __attribute__((__mode__(__DI__)));
};

[[cccc::test]] void test_integer_sizes(void) {
    AssertEq(sizeof(word_t), 8);
    AssertEq(sizeof(u8), 1);
    AssertEq(sizeof(i16), 2);
    AssertEq(sizeof(i32), 4);
    AssertEq(sizeof(ptr_int), 8);
    AssertEq(sizeof(wide), 16);
    AssertEq(sizeof(struct Packet), 8);
}

[[cccc::test]] void test_sign_is_kept(void) {
    AssertEq((u8)-1, 255);
    AssertEq((i16)65535, -1);
    AssertTrue((ptr_int)-1 > 0);
}

[[cccc::test]] void test_float_sizes(void) {
    AssertEq(sizeof(f16), 2);
    AssertEq(sizeof(f64), 8);
    AssertEq(sizeof(c64), 16);
    AssertEq(sizeof(cf16), 4);
    f64 third = 1.0 / 3;
    AssertTrue(third == 1.0 / 3);
}
