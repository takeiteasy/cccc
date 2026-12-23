# NodeChildren refuses a capacity that reaches past its array's heap block.
. "$(dirname "$0")/lib.sh"

cat >over.c <<'END'
#include <cccc/reflection.h>
#pragma cccc comptime begin
[[cccc::comptime]] void look(Obj *fn) {
    Node **kid = __builtin_malloc(2 * sizeof *kid);
    NodeChildren(FnBody(fn), kid, 100000000);
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(look));
}
#pragma cccc comptime end
install();
int main(void) { return 42; }
END
expect_fail "$CCCC" run over.c
grep -q "__builtin_ast_node_children" err.txt out.txt ||
    { cat out.txt err.txt >&2; fail "not refused by name"; }
sed 's/100000000/100/' over.c >near.c
expect_fail "$CCCC" run near.c
grep -q "runs past a 16-byte heap block" err.txt out.txt ||
    { cat out.txt err.txt >&2; fail "not held to the block"; }
