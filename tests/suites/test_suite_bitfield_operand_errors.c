// CCCC_NATIVE_SKIP: negative tests are VM-only
#include <cccc/testing.h>

struct Bits {
    int       a : 3;
    long long b : 20;
    int       w;
};

#pragma cccc suite begin "bitfield_operand_errors"

[[cccc::test(error = "cannot apply 'sizeof' to a bitfield")]]
unsigned long size(void) { struct Bits s = {0}; return sizeof s.b; }

[[cccc::test(error = "cannot apply 'sizeof' to a bitfield")]]
unsigned long size_parenthesized(void) { struct Bits s = {0}; return sizeof((s.a)); }

[[cccc::test(error = "cannot apply 'sizeof' to a bitfield")]]
unsigned long size_through_pointer(void) { struct Bits *p = 0; return sizeof p->b; }

[[cccc::test(error = "cannot apply '_Alignof' to a bitfield")]]
unsigned long alignment(void) { struct Bits s = {0}; return _Alignof(s.a); }

[[cccc::test(error = "cannot apply '_Alignof' to a bitfield")]]
unsigned long gnu_alignment(void) { struct Bits s = {0}; return __alignof__(s.a); }

[[cccc::test(error = "cannot apply 'typeof' to a bitfield")]]
void type(void) { struct Bits s = {0}; typeof(s.a) x = 1; (void)x; (void)s; }

[[cccc::test(error = "cannot apply 'typeof' to a bitfield")]]
void unqualified_type(void) { struct Bits s = {0}; typeof_unqual(s.a) x = 1; (void)x; (void)s; }

#pragma cccc suite end
