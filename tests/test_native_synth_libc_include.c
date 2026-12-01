// A comptime builder (the Memcpy()/Strcmp() macros here) can resolve a call to
// memcpy/strlen/strcmp/etc through reflection.h's own internal #include
// <string.h>, never a captured user #include, so auto-capture has nothing to
// replay and the host compiler sees a call to an undeclared library function.
// register_synth_libc_call() (reflection.c) records {Obj, header} into
// vm->compiler.synth_libc_decls; serialize_synth_libc_includes() emits the
// real header for whichever entries the emitted functions call. Asserts VM
// 42 -> native 42
[[cccc::comptime]]
void generate_wrappers_1050(void) {
    Obj *cpy = MakeFunction("wrap_memcpy_1050", MakePointer(GetType("void")));
    FunctionAddParam(cpy, "dst", MakePointer(GetType("void")));
    FunctionAddParam(cpy, "src", MakePointer(GetType("void")));
    FunctionAddParam(cpy, "n", GetType("long"));
    WithFn(cpy) {
        FunctionSetBody(cpy, MakeReturn(Memcpy(MakeParamRef(cpy, "dst"),
                                               MakeParamRef(cpy, "src"),
                                               MakeParamRef(cpy, "n"))));
    }

    Obj *cmp = MakeFunction("wrap_strcmp_1050", GetType("int"));
    FunctionAddParam(cmp, "a", MakePointer(GetType("char")));
    FunctionAddParam(cmp, "b", MakePointer(GetType("char")));
    WithFn(cmp) {
        FunctionSetBody(cmp, MakeReturn(Strcmp(MakeParamRef(cmp, "a"),
                                               MakeParamRef(cmp, "b"))));
    }
}

generate_wrappers_1050();

int main(void) {
    char src[6] = "hello";
    char dst[6] = {0};
    wrap_memcpy_1050(dst, src, 6);
    if (wrap_strcmp_1050(dst, "hello") != 0)
        return 1;
    return 42;
}
