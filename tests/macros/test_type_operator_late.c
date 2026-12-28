// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: '==' for 'struct Late' has to be declared before line 12 of .*test_type_operator_late.c
// A generator already did without an operator that comes later.
#include <cccc/operators.h>
#include <cccc/reflection.h>
@comptime(attribute("ask")) void ask(AttrTarget *t) {
    TypeOperator(AttrTargetType(t), "==");
    TypeMethod(AttrTargetType(t), "hash");
}
#include <cccc/methods.h>

@ask
typedef struct { int v; } Late;
@operator("==")
bool late(Late a, Late b) { return a.v == b.v; }
int main(void) { return 42; }
