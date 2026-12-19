// Test that generated functions may still promote existing declarations.

#pragma cccc comptime include <cccc/reflection.h>
int generated_answer(void);

[[cccc::comptime]]
Node *generate_answer(void) {
    Type *int_ty = GetType("int");
    Obj  *fn     = MakeFunction("generated_answer", int_ty);
    FnSetBody(fn, MakeReturn(MakeIntLiteral(42)));
    return MakeIntLiteral(0);
}

int main(void) {
    generate_answer();
    return generated_answer();
}
