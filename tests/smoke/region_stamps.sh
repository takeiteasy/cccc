# Named regions: a toy library marks source with pragmas, attributes and token
# marks, and its handler reports each declaration inside.
. "$(dirname "$0")/lib.sh"

cat >toy.h <<'C'
#pragma once
#include <cccc/reflection.h>
#pragma cccc comptime include <stdio.h>
[[cccc::comptime(region("toy", "safe", "unsafe"))]] void toy_decl(AttrTarget *t) {
    printf("%d:%s ", (int)AttrTargetKind(t),
           AttrTargetName(t) ? AttrTargetName(t) : "-");
}
[[cccc::comptime(region("other", "other_on"))]] void other_decl(AttrTarget *t) {
    printf("other:%s ", AttrTargetName(t));
}
[[cccc::comptime(pragma("toy", "on"))]] Token *toy_on(TokCursor *a) {
    RegionSet("toy", 1);
    return TokRest(a);
}
[[cccc::comptime(pragma("toy", "off"))]] Token *toy_off(TokCursor *a) {
    RegionSet("toy", 0);
    return TokRest(a);
}
[[cccc::comptime(pragma("toy", "push"))]] Token *toy_push(TokCursor *a) {
    RegionPush("toy");
    return TokRest(a);
}
[[cccc::comptime(pragma("toy", "pop"))]] Token *toy_pop(TokCursor *a) {
    RegionPop("toy");
    return TokRest(a);
}
[[cccc::comptime(pragma("toy", "block"))]] Token *toy_block(TokCursor *a,
                                                           Token *body) {
    return TokMarkRegion(body, "toy", 1);
}
C

# run FILES...: compile and run, the handlers' report in out.txt.
run() {
    "$CCCC" run "$@" >out.txt 2>err.txt
    got=$?
    [ "$got" -eq 42 ] || {
        cat out.txt err.txt >&2
        fail "run $* exited $got"
    }
}
# reports WANT WHY: the whole report.
reports() {
    printf '%s' "$1" | tr '\n' ' ' >want.txt
    printf ' ' >>want.txt
    [ "$(cat want.txt)" = "$(cat out.txt)" ] || {
        printf 'want: %s\ngot:  %s\n' "$(cat want.txt)" "$(cat out.txt)" >&2
        fail "$2"
    }
}

cat >attrs.c <<'C'
#include "toy.h"
int before;
@safe int g;
@safe int f(int a, char b) {
    int l1;
    struct s { int m; } v;
    @unsafe {
        int u1;
        @safe { int s1; }
        int u2;
    }
    int l2;
    return 42;
}
@safe void proto(int pa, int);
void sfx(int sp) @safe { int in_sfx; }
void plain(void) {
    int p1;
    @safe { int p2; }
    int p3;
}
@other_on @safe int both;
int main(void) { return 42; }
C
run attrs.c
reports '4:g 7:l1 5:m 7:v 7:s1 7:l2 3:f 8:f 6:a 6:b
3:proto 8:proto 6:pa 6:-
7:in_sfx 3:sfx 8:sfx 6:sp
7:p2
other:both 4:both' "attributes mark declarations and blocks, the inner one winning"

echo 'int from_header;' >inc.h
echo '#define DECLARE(n) int n' >macro.h
cat >pragmas.c <<'C'
#include "toy.h"
#include "macro.h"
#pragma toy block begin
int blk;
void in_block(void) {
    @unsafe { int no; }
    int yes;
}
#pragma toy block end
int after_block;
#pragma toy on
int on1;
DECLARE(on2);
#include "inc.h"
int on3;
#pragma toy push
#pragma toy off
int off1;
#pragma toy pop
int on4;
void fn_on(void) {
    int in_on;
    @unsafe { int not_on; }
}
#pragma toy off
int off2;
int main(void) { return 42; }
C
run pragmas.c
reports '4:blk 7:yes 3:in_block 8:in_block
4:on1 4:on2 4:on3 4:on4 7:in_on 3:fn_on 8:fn_on' \
    "pragmas mark their own file, macro uses included and headers not"

cat >syntax.c <<'C'
#include "toy.h"
[[cccc::comptime(syntax("declare $n:ident ;"))]] Token *declare(Token *n) {
    return `int ${n};`;
}
[[cccc::comptime(syntax("unsafely { $b... }"))]] Token *unsafely(Token *b) {
    Token *block = `{ ${b} }`;
    return TokMarkRegion(block, "toy", 0);
}
@safe void f(void) {
    declare generated;
    unsafely { int hidden; }
}
declare outside;
int main(void) { return 42; }
C
run syntax.c
reports '7:generated 3:f 8:f' \
    "syntax output belongs to the region it is used in unless marked otherwise"

printf '#include "toy.h"\n#pragma toy on\nint first;\n' >one.c
printf 'int second;\n#include "toy.h"\n@safe int marked;\nint main(void) { return 42; }\n' >two.c
run one.c two.c
reports '4:first 4:marked' "a pragma does not reach another input"

# Comptime code asks a node or object, and what it generates is in no region.
cat >query.c <<'C'
#include "toy.h"
@safe struct marked { int x; } s;
[[cccc::comptime]] Node *query(Obj *fn) {
    if (strcmp(ObjName(fn), "in") && strcmp(ObjName(fn), "out"))
        return NULL;
    Node *block = FnBody(fn);
    printf("%s:%d,%d ", ObjName(fn), ObjRegion(fn, "toy"),
           NodeRegion(BlockAt(block, 0), "toy"));
    ReplaceNode(BlockAt(block, 0),
                Quote("{ struct marked quoted = { 1 }; (void)quoted; }"));
    return NULL;
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(query));
}
install();
@safe void in(void) { s.x++; }
void out(void) { s.x++; }
int main(void) { return 42; }
C
sed -i.bak 's/#include "toy.h"/#include "toy.h"\n#pragma cccc comptime include <string.h>/' query.c
run query.c
reports '5:x 4:s 3:in 8:in out:0,0 in:1,1' "queries and generated code"

"$CCCC" repl >out.txt 2>&1 <<'C'
#include "toy.h"
@safe int r;
@safe int f(void) { int q = 42; return q; }
int g(void) { @safe { int q2 = 1; return q2; } }
C
for want in '4:r' '7:q ' '3:f' '7:q2'; do
    grep -q "$want" out.txt || {
        cat out.txt >&2
        fail "the REPL misses $want"
    }
done

# Attribute arguments are not read as attribute names, and a declaration ends
# at its own end.
cat >edges.c <<'C'
#include "toy.h"
[[cccc::comptime(attribute("keep"))]] void keep(AttrTarget *t, ...) {}
int unsafe = 1, n[1] = {1};
@safe int a[2] @keep(unsafe, n[0]);
@safe void f(void) {
    int x @keep(n[0]) = 1;
    { @unsafe { int hidden; } }
    int y;
}
@safe int *p = (int[2]){0}, *q;
@safe struct __attribute__((packed)) { int m; } s;
void g(void) {
    int w @safe;
    static @safe int v;
label:
    @safe { int after_label; }
}
int main(void) { return 42; }
C
run edges.c
reports '4:a 7:x 7:y 3:f 8:f 4:p 4:q 5:m 4:s 7:w 7:v 7:after_label' \
    "arguments, compound literals, struct bodies and block declarators"

# A handler sees a variable's type as its initializer completed it.
cat >len.c <<'C'
#include "toy.h"
[[cccc::comptime]] void unused(void) {}
[[cccc::comptime(region("len", "sized"))]] void sized_decl(AttrTarget *t) {
    printf("len:%d ", TypeArrayLen(AttrTargetType(t)));
}
@sized int g[] = {1, 2, 3};
void f(void) { @sized int l[] = {1, 2}; }
int main(void) { return 42; }
C
run len.c
reports 'len:3 len:2' "arrays sized by their initializers"

# A block pragma marks what its file writes, not the headers included in it.
printf '#pragma once\nint in_header;\n' >inside.h
cat >block.c <<'C'
#include "toy.h"
#pragma toy block begin
#include "inside.h"
int in_block;
#pragma toy block end
int main(void) { return 42; }
C
run block.c
reports '4:in_block' "a header included inside a block"

# Where a typedef is written, and compound literals.
cat >origin.c <<'C'
#include <cccc/reflection.h>
#pragma cccc comptime include <stdio.h>
#include <setjmp.h>
[[cccc::comptime(region("from", "traced"))]] void from_decl(AttrTarget *t) {
    printf("%s:%d%d ", AttrTargetName(t), TokFromSystemMacro(AttrTargetToken(t)),
           TypeInSystemHeader(AttrTargetType(t)));
}
[[cccc::comptime]] int literals(Node *n) {
    int found = NodeKind(n) == NK_VAR && ObjIsCompoundLiteral(NodeVarObj(n));
    for (int i = 0; i < NodeChildCount(n) && !found; i++)
        found = literals(NodeChildAt(n, i));
    return found;
}
typedef int Row[3];
@traced jmp_buf env;
@traced Row row;
int lit(void) { return *(int[1]){42}; }
int var(void) { int x = 42; return x; }
[[cccc::comptime]] Node *found(void) {
    return MakeIntLiteral(literals(FnBody(FindGlobal("lit"))) * 10 +
                          literals(FnBody(FindGlobal("var"))));
}
int main(void) { return found() == 10 ? 42 : 1; }
C
run origin.c
reports 'env:01 row:00' "system typedefs and compound literals"

# A pragma whose handlers only another input has is refused, in either order.
printf '#include "toy.h"\nint main(void) { return 42; }\n' >has.c
printf '#pragma toy on\nint other;\n' >lacks.c
for pair in 'has.c lacks.c' 'lacks.c has.c'; do
    expect_fail "$CCCC" run $pair
    grep -q "handlers, but not in this file" err.txt ||
        fail "$pair ignores the pragma"
done

for bad in 'struct S { int m @safe; };' 'void f(int p @safe) {}'; do
    printf '#include "toy.h"\n%s\nint main(void) { return 42; }\n' "$bad" >bad.c
    expect_fail "$CCCC" run bad.c
    grep -q "applies to a declaration or a block" err.txt ||
        fail "not refused: $bad"
done

printf '@safe int from_plugin;\nint main(void) { return 42; }\n' >plug.c
run --plugin=toy.h plug.c
reports '4:from_plugin' "a plugin's region attribute"

printf '#include "toy.h"\n#pragma toy pop\nint main(void) { return 42; }\n' >pop.c
expect_fail "$CCCC" run pop.c
grep -q "nothing to pop" err.txt || fail "an unmatched pop is reported"

# Region attributes are not part of the lowered output.
"$CCCC" --emit=lowered attrs.c -o lowered.c >/dev/null 2>&1 || fail "lowering failed"
grep -E 'cccc::(un)?safe|@(un)?safe' lowered.c && fail "region attributes in lowered C"
"$CCCC" attrs.c -o native.out >/dev/null 2>err.txt || fail "native build failed"
expect_exit 42 ./native.out
exit 0
