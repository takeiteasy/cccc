// EXPECT_COMPILE_ERROR
// Generated functions must not clobber existing definitions.

#pragma cccc comptime include <cccc/reflection.h>
int existing_function(void) {
    return 1;
}

[[cccc::comptime]]
Node *clobber_existing(void) {
    Type *int_ty = GetType("int");
    Obj  *fn     = MakeFunction("existing_function", int_ty);
    FnSetBody(fn, MakeReturn(MakeIntLiteral(42)));
    return MakeIntLiteral(0);
}

int main(void) {
    return clobber_existing();
}
