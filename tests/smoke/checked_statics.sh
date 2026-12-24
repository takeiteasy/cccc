# Checked pointers refuse a constant initializer of static storage whose bounds
# overrun what it points at; and PASS_VARIABLE, which finds them.
. "$(dirname "$0")/lib.sh"

# refuse NAME PATTERN SOURCE
refuse() {
    printf '#include <cccc/checked.h>\n%s\nint main(void) { return 42; }\n' "$3" >"$1.c"
    expect_exit 1 "$CCCC" run "$1.c"
    grep -q "$2" err.txt || { cat err.txt >&2; fail "$1: no '$2'"; }
}

TWO='int two[2];'
refuse file_scope "'p': .*bytes 0 to 32 of two, which has 8" \
    "$TWO int *p @array @count(8) = two;"
refuse static_local "'initializer': " \
    "$TWO void f(void) { static int *p @array @count(8) = two; }"
refuse thread_local "'p': " "$TWO _Thread_local int *p @array @count(8) = two;"
refuse member "'g.d': " \
    "struct S { int *d @array @count(n); int n; }; $TWO struct S g = {two, 8};"
refuse table "'g\[\].d': " \
    "struct S { int *d @array @count(n); int n; }; $TWO struct S g[2] = {{two, 2}, {two, 8}};"
refuse anonymous_member "'g.d': .*bytes 0 to 32" \
    "struct S { int n; struct { int *d @array @count(n); }; }; $TWO struct S g = {8, {two}};"
refuse named_inner "undefined variable 'n'" \
    "struct S { struct { int *d @array @count(n); } in; int n; };"
refuse tagged_inner "undefined variable 'n'" \
    "struct S { struct T { int *d @array @count(n); }; int n; };"
refuse blocks "'p': .*bytes 0 to 32 of one, which has 8" \
    "typedef int (^blk)(void); blk one; blk *p @array @count(4) = &one;"
refuse typedef_elements "'q\[\]': " \
    "typedef int *P @array @count(3); $TWO P q[2] = {two, two};"
refuse member_expression "bytes 0 to 16" \
    "struct S { int *d @array @count(n * 2); int n; }; $TWO struct S g = {two, 2};"
refuse compound_literal "of an unnamed object, which has 8" \
    "struct S { int *d @array @count(n); int n; }; struct S *g = &(struct S){(int[]){1, 2}, 8};"
refuse huge_count "200 elements" \
    "struct S { int *d @array @count(n); unsigned char n; }; $TWO struct S g = {two, 200};"
refuse byte_count "9 bytes of two" "$TWO void *p @array @byte_count(9) = two;"
refuse negative "not a valid range" "$TWO int *p @array @count(-1) = two;"
refuse constexpr_count "bytes 0 to 32" \
    "$TWO constexpr int k = 8; int *p @array @count(k) = two;"
refuse offset "bytes 4 to 12" "$TWO int *p @array @count(2) = &two[1];"
refuse before "bytes -4 to 0" "$TWO int *p @array @count(1) = two - 1;"
refuse single "of c, which has 1" "char c; int *p @single = (int *)&c;"
refuse ntarray_string "bytes 0 to 4" 'char *s @ntarray @count(3) = "ab";'
refuse ntarray_empty "bytes 8 to 12" "$TWO int *p @ntarray @count(0) = two + 2;"
refuse whole_variable "bytes 0 to 36 of m" \
    "int m[2][4]; int *p @array @count(9) = m[0];"
refuse bounds "bytes 0 to 36" "$TWO int *p @array @bounds(two, two + 9) = two;"
refuse bounds_self "bytes 0 to 12" "$TWO int *p @array @bounds(p, p + 3) = two;"
refuse bounds_members "'g.d': " \
    "struct S { int *d @array @bounds(d, e); int *e; }; $TWO struct S g = {two, two + 3};"
refuse bounds_member_length "bytes 0 to 32" \
    "struct S { int *d @array @bounds(d, d + n); int n; }; $TWO struct S g = {two, 8};"
refuse bounds_member_array "bytes 8 to 28 of s" \
    "struct S { int *p @array @bounds(a, a + 5); int a[4]; }; struct S s = {s.a};"
refuse bounds_row "bytes 16 to 36" \
    "int m[2][4]; int *p @array @bounds(m[1], m[1] + 5) = m[1];"
refuse bounds_subscript "bytes 0 to 20" \
    "int m[4]; int *p @array @bounds(&m[0], &m[5]) = m;"
refuse bounds_elsewhere "not in what it points at" \
    "int a[4], b[4]; int *p @array @bounds(a, a + 4) = b;"

# A native build refuses them as a run does.
expect_fail "$CCCC" file_scope.c -o app
expect_exit 42 "$CCCC" run --plugin-opt=checked=off file_scope.c

# The target and the pointer can be in different inputs.
printf '#include <cccc/checked.h>\nextern int a[];\nint *p @array @count(8) = a;\nint main(void) { return 42; }\n' >use.c
echo 'int a[2];' >def.c
expect_exit 1 "$CCCC" run use.c def.c
echo 'int a[8];' >def.c
expect_exit 42 "$CCCC" run use.c def.c

# Statics named alike keep their own sizes.
printf '#include <cccc/checked.h>\nstatic int t[8];\nstatic int *p @array @count(8) = t;\nint other(void);\nint main(void) { return other() + p[7]; }\n' >a.c
printf '#include <cccc/checked.h>\nstatic int t[2];\nstatic int *q @array @count(2) = t;\nint other(void) { return 42 + q[1]; }\n' >b.c
expect_exit 42 "$CCCC" run a.c b.c
expect_exit 42 "$CCCC" run b.c a.c

# A user's own variable pass sees every initialized static object once, and no
# string literal.
cat >see.c <<'EOF2'
#include <cccc/reflection.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <stdio.h>
[[cccc::comptime]] void see(Obj *var) {
    const char *name   = ObjName(var);
    Obj        *target = VarInitTarget(var, 0);
    long        value  = 0;
    printf("see %s", name[0] == '.' ? "-" : name);
    if (target)
        printf(" -> %s+%d", ObjName(target)[0] == '.' ? "-" : ObjName(target),
               (int)VarInitAddend(var, 0));
    else if (VarInitInt(var, 0, 4, &value))
        printf(" = %d", (int)value);
    printf("\n");
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_VARIABLE, __cccc_reflect(see));
}
install();
EOF2
cat >vars.c <<'EOF2'
int  two[2] = {-5, 2};
int *second = &two[1];
char *text = "ab";
extern int later[];
int  f(void) { static int calls = 7; return calls; }
int *literal = &(int){3};
int main(void) { return 42; }
int later[1];
EOF2
expect_exit 42 "$CCCC" run --plugin=./see.c vars.c
for want in 'two = -5' 'second -> two+4' 'text -> -+0' '- = 7' '- = 3' \
    'literal -> -+0'; do
    [ "$(grep -cFx -- "see $want" out.txt)" -eq 1 ] || {
        cat out.txt >&2
        fail "the variable pass: 'see $want'"
    }
done

# At the REPL, a refused line leaves nothing behind.
repl() {
    "$CCCC" repl "$@" >out.txt 2>&1 || { cat out.txt >&2; fail "repl exited $?"; }
}
says() {
    grep -q "$1" out.txt || { cat out.txt >&2; fail "repl: no '$1'"; }
}

repl <<'C'
#include <cccc/checked.h>
int two[2] = {20, 22};
int *p @array @count(8) = two;
p
int *q @array @count(2) = two;
q[0] + q[1]
extern int *later @array @count(3);
int *later = two;
int n = 9;
99
C
says "'p': checked-pointer bounds exceed"
says "undefined variable 'p'"
says '^(int) 42$'
says "'later': checked-pointer bounds exceed"
says '^(int) 99$'

# A line that fails takes back the variable pass it registered.
repl <<'C'
#include <cccc/reflection.h>
[[cccc::comptime]] void see(Obj *var) { MacroErrorAt(0, "seen"); }
[[cccc::comptime]] void install(void) { RegisterPass(PASS_VARIABLE, __cccc_reflect(see)); }
install(); int broken = nowhere;
int fine = 1;
fine + 98
C
says '^(int) 99$'

# A reload that would bring in an overrun is refused.
printf '#include <cccc/checked.h>\nint two[2];\nint one(void) { return 1; }\n' >live.c
{
    echo ':load live.c'
    sleep 1
    echo 'int *p @array @count(8) = two;' >>live.c
    echo ':reload live.c'
    echo 'one() + 98'
} | repl
says "'p': checked-pointer bounds exceed"
says '^(int) 99$'
