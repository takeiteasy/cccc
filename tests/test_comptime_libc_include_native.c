// A comptime builder (the Memcpy()/Strlen()/Strcmp() macros used directly
// here) can resolve a call to memcpy/strlen/strcmp/etc through reflection.h's
// own internal `#include <string.h>`, parsed by compile_macro_program() for any
// comptime program. The Obj's token names CCCC's bundled string.h, never a
// captured user #include, so -c=native would print a bare, undeclared call.
// register_synth_libc_call() records {Obj, header} the moment a call resolves
// to one of the five known names; serialize_synth_libc_includes() emits
// `#include <string.h>` once, only if an emitted function calls a registered
// Obj.

[[cccc::comptime]]
void generate_stdlib_wrappers_1050(void) {
    Obj *cpy = MakeFunction("wrap_memcpy_1050", MakePointer(GetType("void")));
    FunctionAddParam(cpy, "dst", MakePointer(GetType("void")));
    FunctionAddParam(cpy, "src", MakePointer(GetType("void")));
    FunctionAddParam(cpy, "n", GetType("long"));
    WithFn(cpy) {
        FunctionSetBody(cpy, MakeReturn(Memcpy(MakeParamRef(cpy, "dst"),
                                               MakeParamRef(cpy, "src"),
                                               MakeParamRef(cpy, "n"))));
    }

    Obj *len = MakeFunction("wrap_strlen_1050", GetType("long"));
    FunctionAddParam(len, "s", MakePointer(GetType("char")));
    WithFn(len) {
        FunctionSetBody(len, MakeReturn(Strlen(MakeParamRef(len, "s"))));
    }

    Obj *cmp = MakeFunction("wrap_strcmp_1050", GetType("int"));
    FunctionAddParam(cmp, "a", MakePointer(GetType("char")));
    FunctionAddParam(cmp, "b", MakePointer(GetType("char")));
    WithFn(cmp) {
        FunctionSetBody(cmp, MakeReturn(Strcmp(MakeParamRef(cmp, "a"),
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
