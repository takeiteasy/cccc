// CCCC_FLAGS: build --dry-run --target=gen_target
// CCCC_EXPECT_STDOUT: gen_app
// AddAttribute registers a programmatically generated function as a
// @build factory, selectable via --target.

#include <cccc/building.h>
#pragma cccc comptime include <cccc/reflection.h>
BuildTarget *__builtin_build_executable(Builder *ctx, const char *name);

[[cccc::comptime]]
void gen_bt_fn(void) {
    Type *bt_ty      = GetType("BuildTarget");
    Type *builder_ty = GetType("Builder");
    Obj  *fn         = MakeFunction("gen_target", MakePointer(bt_ty));
    FnAddParam(fn, "ctx", MakePointer(builder_ty));
    WithFn(fn) {
        Node *ctx_ref = MakeParamRef(fn, "ctx");
        Node *call =
            Quote("__builtin_build_executable($1, \"gen_app\")", ctx_ref);
        FnSetBody(fn, MakeReturn(call));
    }
    PublishNode(fn);
    AddAttribute(fn, "cccc::build");
}
gen_bt_fn();
