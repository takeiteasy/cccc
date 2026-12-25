// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative tests are VM-only
#include <cccc/testing.h>

struct CtPair { int a, b; } ct_pair;
union CtWord { int i; char c[4]; } ct_word;
int ct_vec __attribute__((vector_size(16)));
struct CtPair ct_make(void) { return ct_pair; }

#pragma cccc suite begin "condition type errors"

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void if_struct(void) { if (ct_pair) {} }

[[cccc::test(error = "expected a scalar, not a value of type 'union CtWord'")]]
void if_union(void) { if (ct_word) {} }

[[cccc::test(error = "expected a scalar, not a value of type '__vector(4) int'")]]
void if_vector(void) { if (ct_vec) {} }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void if_call(void) { if (ct_make()) {} }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void while_struct(void) { while (ct_pair) {} }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void do_struct(void) { do {} while (ct_pair); }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void for_struct(void) { for (; ct_pair;) {} }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void not_struct(void) { (void)!ct_pair; }

[[cccc::test(error = "expected a scalar, not a value of type '__vector(4) int'")]]
void not_vector(void) { (void)!ct_vec; }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void not_unevaluated(void) { (void)sizeof(!ct_pair); }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void and_left(void) { (void)(ct_pair && 1); }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void and_right(void) { (void)(1 && ct_pair); }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void or_left(void) { (void)(ct_pair || 1); }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void or_right(void) { (void)(0 || ct_pair); }

[[cccc::test(error = "expected a scalar, not a value of type '__vector(4) int'")]]
void and_vector(void) { (void)(ct_vec && 1); }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void and_after_float16(void) { _Float16 half = 1; (void)(half && ct_pair); }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void conditional_struct(void) { (void)(ct_pair ? 1 : 2); }

[[cccc::test(error = "expected a scalar, not a value of type '__vector(4) int'")]]
void conditional_vector(void) { (void)(ct_vec ? ct_vec : ct_vec); }

[[cccc::test(error = "expected a scalar, not a value of type 'struct CtPair'")]]
void conditional_no_middle(void) { (void)(ct_pair ?: 2); }

[[cccc::test(error = "switch needs an integer, not a value of type 'struct CtPair'")]]
void switch_struct(void) { switch (ct_pair) {} }

[[cccc::test(error = "switch needs an integer, not a value of type '__vector(4) int'")]]
void switch_vector(void) { switch (ct_vec) {} }

[[cccc::test(error = "switch needs an integer, not a value of type 'double'")]]
void switch_double(void) { switch (1.5) {} }

[[cccc::test(error = "switch needs an integer, not a value of type 'int*'")]]
void switch_pointer(void) { int *p = 0; switch (p) {} }

[[cccc::test(error = "switch needs an integer, not a value of type '_Float16'")]]
void switch_float16(void) { _Float16 half = 1; switch (half) {} }

#pragma cccc suite end
