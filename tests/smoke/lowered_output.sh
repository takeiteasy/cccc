# --emit=lowered with no -o writes ./a.gen.c; -c takes no format.
. "$(dirname "$0")/lib.sh"

cat >gen.c <<'EOS'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("c_generated_answer", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(42)));
    PublishNode(fn);
}
gen();
int main(void) { return c_generated_answer(); }
EOS

rm -f a.gen.c
expect_exit 0 "$CCCC" --emit=lowered gen.c
[ -f a.gen.c ] || fail "./a.gen.c was not written"
grep -q c_generated_answer a.gen.c || fail "a.gen.c is missing the generated function"

expect_exit 0 "$CCCC" --emit=lowered -o alias.c gen.c
cmp -s alias.c a.gen.c || fail "-o changes the lowered output"

for old in -c=generated -c=native -c=object -cgen --compile=generated; do
    expect_fail "$CCCC" "$old" gen.c
done
grep -q "c takes no format" err.txt || fail "--compile=generated: no diagnostic"
expect_fail "$CCCC" --emit=lowered -c gen.c
expect_fail "$CCCC" -G gen.c

# A type of an emit block is defined once, by the block's text.
cat >block.c <<'EOS2'
#include <cccc/reflection.h>
#pragma cccc emit begin
typedef struct { int x; } In;
int read_x(In *in) { return in->x; }
#pragma cccc emit end
@comptime void gen(void) {
    Obj *fn = MakeFunction("twice", GetType("int"));
    FnAddParam(fn, "a", MakePointer(GetType("In")));
    PublishNode(fn);
    WithFn(fn) { FnSetBody(fn, Quote("return 2 * read_x($1);", MakeParamRef(fn, "a"))); }
}
gen();
int main(void) { return 42; }
EOS2
expect_exit 0 "$CCCC" --emit=lowered -o block.gen.c block.c
expect_exit 0 "$(real_cc)" -w -c -o block.o block.gen.c

# The same for the types <cccc/derive.h> brings.
cat >derived.c <<'EOS2'
#include <cccc/derive.h>
@json @text @destroy typedef struct { char *s @owned; double _Complex z @skip("json"); } T;
int main(void) { return 42; }
EOS2
expect_exit 0 "$CCCC" --emit=lowered -o derived.gen.c derived.c
expect_exit 0 "$(real_cc)" -w -c -o derived.o derived.gen.c

# Nested functions and blocks in the body of a generated one are printed too.
cat >nested.c <<'EOS2'
#include <cccc/reflection.h>
@comptime void gen(void) {
    Obj *fn = MakeFunction("outer", GetType("int"));
    FnAddParam(fn, "x", GetType("int"));
    PublishNode(fn);
    WithFn(fn) {
        FnSetBody(fn, Quote("{ int inner(int a) { return ^{ return a + $1; }(); }"
                            "  return inner(1) + ^{ int deep(void) { return 0; } return deep(); }(); }",
                            MakeParamRef(fn, "x")));
    }
}
gen();
int main(void) { return outer(41); }
EOS2
expect_exit 0 "$CCCC" --emit=lowered -o nested_gen.c nested.c
for name in inner deep __cccc_block_0 __cccc_block_1; do
    grep -q "static int $name(.*) {" nested_gen.c || fail "$name is missing"
done
