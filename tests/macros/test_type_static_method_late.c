// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'read' for 'struct Late' has to be declared before line 11 of .*test_type_static_method_late.c
// A generator already did without a static method that comes later.
#include <cccc/reflection.h>
@comptime(attribute("ask")) void ask(AttrTarget *t) {
    TypeStaticMethod(AttrTargetType(t), "read");
    TypeStaticMethod(AttrTargetType(t), "other");
}
#include <cccc/methods.h>

@ask
typedef struct { int v; } Late;
@method(other)
int other(Late *a) { return a->v; }
@static_method(Late, read)
int late(int a) { return a; }
int main(void) { return 42; }
