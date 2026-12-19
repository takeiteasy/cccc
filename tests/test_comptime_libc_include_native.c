// A comptime builder (the Memcpy()/Strlen()/Strcmp() macros used directly
// here) can resolve a call to memcpy/strlen/strcmp/etc through reflection.h's
// own internal `#include <string.h>`, parsed by compile_macro_program() for any
// comptime program. The Obj's token names CCCC's bundled string.h, never a
// captured user #include, so -c=native would print a bare, undeclared call.
// register_synth_libc_call() records {Obj, header} the moment a call resolves
// to one of the five known names; serialize_synth_libc_includes() emits
// `#include <string.h>` once, only if an emitted function calls a registered
// Obj.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void generate_stdlib_wrappers_1050(void) {
    Obj *cpy = MakeFunction("wrap_memcpy_1050", MakePointer(GetType("void")));
    FnAddParam(cpy, "dst", MakePointer(GetType("void")));
    FnAddParam(cpy, "src", MakePointer(GetType("void")));
    FnAddParam(cpy, "n", GetType("long"));
    WithFn(cpy) {
        FnSetBody(cpy, MakeReturn(Memcpy(MakeParamRef(cpy, "dst"),
                                         MakeParamRef(cpy, "src"),
                                         MakeParamRef(cpy, "n"))));
    }

    Obj *len = MakeFunction("wrap_strlen_1050", GetType("long"));
    FnAddParam(len, "s", MakePointer(GetType("char")));
    WithFn(len) {
        FnSetBody(len, MakeReturn(Strlen(MakeParamRef(len, "s"))));
    }

    Obj *cmp = MakeFunction("wrap_strcmp_1050", GetType("int"));
    FnAddParam(cmp, "a", MakePointer(GetType("char")));
    FnAddParam(cmp, "b", MakePointer(GetType("char")));
    WithFn(cmp) {
        FnSetBody(cmp, MakeReturn(Strcmp(MakeParamRef(cmp, "a"),
                                         MakeParamRef(cmp, "b"))));
    }
}

generate_stdlib_wrappers_1050();

int main(void) {
    char src[6] = "hello";
    char dst[6] = {0};

    wrap_memcpy_1050(dst, src, 6);
    if (wrap_strcmp_1050(dst, "hello") != 0)
        return 1;
    if ((int)wrap_strlen_1050(dst) != 5)
        return 2;

    return 42;
}
