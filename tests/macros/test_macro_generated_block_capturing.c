// VM-side control for a block literal that *captures* a
// generated-function local, inside a macro-generated function body built
// without WithFn(fn). fixed the VM crash for this shape (the
// capturing variant of own non-capturing repro,
// test_macro_generated_block_noncapturing.c); this file exists purely so
// -c=generated fix below has a VM-side sibling proving 42 on this exact
// program before the -c=generated assertion runs the same source.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("use_block", GetType("int"));
    FnSetBody(
        fn,
        Quote("{ int n = 42; int (^b)(void) = ^{ return n; }; return b(); }"));
    PublishNode(fn);
}
gen();

int use_block(void);

int main(void) {
    return use_block();
}
