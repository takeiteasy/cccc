// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: for \(; 1LL; \)
// CCCC_EXPECT_STDOUT: if \(i == 3\)
// CCCC_EXPECT_STDOUT: break;
//
// A builder-built loop (MakeWhile, not a parser-built for/while) with a
// WithLoop/LoopSetBody body containing `break` must survive the
// -c=generated/-m serializer pass as ordinary C. This is a pure shape
// assertion (dumped source, not compiled/linked/run) -- the VM-execution
// round trip for this composition lives in
// tests/macros/test_macros_builder_loop_withloop.c.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void gen(void) {
    GlobalVar("i", GetType("int"));
    Obj *fn = MakeFunction("f", GetType("int"));
    WithFn(fn) {
        Node *loop = MakeWhile(MakeIntLiteral(1), NULL);
        WithLoop(loop) {
            LoopSetBody(loop, Quote("{ $1++; if ($2 == 3) break; }",
                                    MakeVarRef("i"), MakeVarRef("i")));
        }
        FnSetBody(fn, Quote("{ $1; return $2; }", loop, MakeVarRef("i")));
    }
}
gen();

int main(void) {
    return f() == 3 ? 42 : 1;
}
