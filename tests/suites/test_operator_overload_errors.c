// CCCC_NATIVE_SKIP: negative tests only
#include <cccc/operators.h>
#include <cccc/testing.h>

typedef struct {
    int n;
} Num;
typedef struct {
    float f;
} Other;

@operator("*")
Num mul_int(Num a, int k);
@operator("+")
Num add(Num a, Num b);
@operator("-")
Num sub_int(Num a, int k);
@operator("-")
Num sub_float(Num a, float k);
@operator("/")
int half(Num a, int k);

static Num   a;
static Other other;
static char *text;

[[cccc::test(error = "invalid operands to *: 'struct Num' and 'char*'; there is mul_int(struct Num, int)")]]
void no_fit(void) { a * text; }

[[cccc::test(error = "there is mul_int(struct Num, int)")]]
void reversed(void) { 2 * a; }

[[cccc::test(error = "invalid operands to +: 'struct Num' and 'struct Other'")]]
void other_struct(void) { a + other; }

[[cccc::test(error = "it could call sub_int(struct Num, int), sub_float(struct Num, float)")]]
void ambiguous(void) { a - 2L; }

[[cccc::test(error = "invalid operands to %")]]
void undefined(void) { a % a; }

[[cccc::test(error = "invalid operands to !=")]]
void no_not_equal(void) { a != a; }

[[cccc::test(error = "invalid operands to <=>")]]
void no_threeway(void) { a <=> a; }

[[cccc::test(error = "expected a scalar")]]
void condition(void) { if (a) return; }

[[cccc::test(error = "returns a different type than the left operand")]]
void update_type(void) { a /= 2; }

Num give(void);

[[cccc::test(error = "expression is not assignable")]]
void update_rvalue(void) { give() *= 2; }

[[cccc::test(error = "cannot update an _Atomic struct")]]
void update_atomic(void) { _Atomic Num b = {1}; b *= 2; }

static int zero;

[[cccc::test(error = "expression is not assignable")]] void assign_to_comma(void) {
    (zero, a) += a;
}
