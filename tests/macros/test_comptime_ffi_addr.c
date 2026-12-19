// comptime code may take the address of an FFI-registered host libc
// function and call it through the pointer. The comptime patcher binds an
// unresolved function-address reference to the FFI dispatch token -- the same
// fallback the runtime patcher (src/core/codegen_func.c) already has. The
// declaration must reach the comptime pass; an explicit prototype in the
// primary file suffices (so does [[cccc::comptime]] / @shared header routing).

#pragma cccc comptime include <cccc/reflection.h>
unsigned long strlen(const char *s);

[[cccc::comptime]]
void gen(void) {
    unsigned long (*p)(const char *) = strlen;
    Obj *fn = MakeFunction("f", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral((int)p("comptime!") + 33)));
}
gen();

int main(void) {
    return f(); // strlen("comptime!") == 9; 9 + 33 == 42
}
