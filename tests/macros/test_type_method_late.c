// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'hash' for 'struct Late' has to be declared before line 12 of .*test_type_method_late.c
// A generator already did without a method that comes later.
#include <cccc/operators.h>
#include <cccc/reflection.h>
@comptime(attribute("ask")) void ask(AttrTarget *t) {
    TypeOperator(AttrTargetType(t), "==");
    TypeMethod(AttrTargetType(t), "hash");
}
#include <cccc/methods.h>

@ask
typedef struct { int v; } Late;
@method(hash)
int late(Late *a) { return a->v; }
int main(void) { return 42; }
