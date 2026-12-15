// CCCC_FLAGS: --build --build-dry-run --build-target=gen_target
// CCCC_EXPECT_STDOUT: gen_marked
// MarkAsBuild registers a programmatically generated function as a @build
// factory.

BuildTarget *__builtin_build_executable(Builder *ctx, const char *name);

[[cccc::comptime]]
void gen_build_fn(void) {
    Obj *fn = MakeFunction("gen_target", MakePointer(GetType("BuildTarget")));
    FnAddParam(fn, "ctx", MakePointer(GetType("Builder")));
    WithFn(fn) {
        Node *call = Quote("__builtin_build_executable($1, \"gen_marked\")",
                           MakeParamRef(fn, "ctx"));
        FnSetBody(fn, MakeReturn(call));
    }
    PublishNode(fn);
    MarkAsBuild(fn);
}
gen_build_fn();
