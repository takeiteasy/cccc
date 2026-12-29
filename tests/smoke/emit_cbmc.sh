# --emit=cbmc: `#line` markers, checkable operators and `__CPROVER_` functions;
# with cbmc installed, each mistake is reported at its own line.
. "$(dirname "$0")/lib.sh"

cat >m.c <<'EOS'
#include <cccc/reflection.h>
#include <assert.h>
#define DIV(a, b) ((a) / (b))
@comptime Node *twice(Node *e) { return Quote("($1 + $1)", e); }
extern int nondet_int(void);
struct B { int len; int data[4]; };
int at(struct B *b, int i) {
    return b->data[i];
}
int main(void) {
    int n = nondet_int();
    __CPROVER_assume(n >= 0 && n <= 4);
    struct B b = {0, {1, 2, 3, 4}};
    int q = DIV(8, n);
    int s = 1 << (n + 28);
    assert(twice(n) != 6);
    return q + s + at(&b, n);
}
EOS
expect_exit 0 "$CCCC" --emit=cbmc m.c
mv out.txt m.cbmc.c
grep -q '^#line 14 "m.c"$' m.cbmc.c || fail "no #line for a statement"
grep -q '8 / n' m.cbmc.c || fail "the division is hidden from the checker"
grep -q '(\*b).data\[' m.cbmc.c || fail "the index is hidden from the checker"
grep -q '__CPROVER_assert(0, "twice(n) != 6")' m.cbmc.c || fail "assert is not checked"
grep -q 'long double __CPROVER\|int __CPROVER' m.cbmc.c && fail "a prototype for CBMC's own function"

expect_exit 0 "$CCCC" --emit=expanded -DNDEBUG -D'__CPROVER_assume(e)=' m.c
grep -q '^#line' out.txt && fail "--emit=expanded prints #line"
expect_fail "$CCCC" --emit=expanded m.c
grep -q "undeclared function '__CPROVER_assume'" err.txt || fail "__CPROVER_assume is known in other modes"

command -v cbmc >/dev/null || exit 0
cbmc m.cbmc.c --unwind 6 --bounds-check --pointer-check --div-by-zero-check \
    --signed-overflow-check --undefined-shift-check >cbmc.txt 2>&1
for want in 'at.array_bounds.* line 8 ' 'main.division-by-zero.* line 14 ' \
            'main.undefined-shift.* line 15 ' 'main.assertion.* line 16 '; do
    grep -q "$want.*FAILURE" cbmc.txt || { cat cbmc.txt; fail "not reported: $want"; }
done
