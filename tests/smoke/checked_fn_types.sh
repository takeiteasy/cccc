# A function pointer cannot move into a type that declares other bounds, and
# the nested functions and blocks that compare nothing take no bounds.
. "$(dirname "$0")/lib.sh"

# refuse NAME PATTERN SOURCE [OPTION]
refuse() {
    printf '#include <cccc/checked.h>\n%s\n%s\nint main(void) { return 42; }\n' \
        "$K" "$3" >"$1.c"
    expect_exit 1 "$CCCC" run $4 "$1.c"
    grep -q "$2" err.txt || { cat err.txt >&2; fail "$1: no '$2'"; }
}

K='void two(int * @array @count(n) p, int n) {}
void four(int * @array @count(4) p, int n) {}
typedef void fn(int * @array @count(n) p, int n);'
DIFFER='declare different bounds'

refuse initializer "$DIFFER" 'void f(void) { fn *p = four; }'
refuse address "$DIFFER" 'void f(void) { fn *p = &four; }'
refuse assignment "$DIFFER" 'void f(void) { fn *p = two; p = four; }'
refuse choice "$DIFFER" 'void f(int c) { fn *p = c ? two : four; }'
refuse argument "$DIFFER" 'void go(fn *p); void f(void) { go(four); }'
refuse returned "$DIFFER" 'fn *f(void) { return four; }'
refuse pointer "$DIFFER" 'void f(void) { typeof(four) *q = four; fn *p = q; }'
refuse return_bounds "$DIFFER" 'int * @array @count(2) get(void);
void f(void) { int * @array @count(3) (*p)(void) = get; }'
refuse file_scope "'p': its function type" 'fn *p = four;'
refuse static_table "'table\[\]': " 'fn *table[2] = {two, four};'
refuse static_member "'s.f': " 'struct { fn *f; } s = {four};'
refuse unchecked "$DIFFER" 'void f(void) { fn *p = four; }' \
    --plugin-opt=checked=off
refuse redeclared "conflicts with an earlier declaration" \
    'extern fn *p; extern void (*p)(int * @array @count(2) p, int n);'
NESTED='nested function are not supported'
refuse outer_name "cannot name 'n'" \
    'void (*p)(int n, void (*g)(int *q @array @count(n), int m));'
refuse local_name "cannot name 'k'" \
    'void f(void) { int k = 2; void (*p)(int *q @array @count(k)); }'
refuse block_type "parameters of a block are not supported" \
    'void f(void) { void (^p)(int * @array @count(n) q, int n); }'
refuse nested "$NESTED" 'void f(void) { void in(int * @array p) {} }'
refuse block "parameters of a block are not supported" \
    'void f(void) { (void)^(int * @array p) {}; }'

cat >ok.c <<'EOF_C'
#include <cccc/checked.h>
void two(int * @array @count(n) p, int n) {}
void same(int * @array @count((len)) q, int len) {}
void plain(int *p, int n) {}
void four(int * @array @count(4) p, int n) {}
typedef void fn(int * @array @count(n) p, int n);
fn *table[3] = {two, same, plain};
int main(void) {
    fn *p = same;
    void (*q)(int *, int) = four;
    p = (fn *)four;
    return q && p ? 42 : 1;
}
EOF_C
expect_exit 42 "$CCCC" run ok.c

# Other libraries' handlers run on a function type's parameters.
cat >handler.c <<'EOF_C'
#include <cccc/reflection.h>
@comptime(attribute("loud")) void loud(AttrTarget *target) {
    MacroErrorAt(0, "loud on %s", AttrTargetName(target));
}
int main(void) {
    void (*f)(int p @loud);
    return 42;
}
EOF_C
expect_exit 1 "$CCCC" run handler.c
grep -q "loud on p" err.txt || fail "handler did not run"

# A native build and printed C keep the checks.
cat >native.c <<'EOF_C'
#include <cccc/checked.h>
static void two(int *p, int n) {}
int main(void) {
    static int b[2];
    void (*f)(int * @array @count(n) p, int n) = two;
    f(b, 3);
    return 42;
}
EOF_C
expect_exit 255 "$CCCC" run native.c
expect_exit 0 "$CCCC" native.c -o app
expect_exit 255 ./app
"$CCCC" --emit=expanded native.c >printed.c
${CC:-cc} -w printed.c -o printed
expect_exit 255 ./printed
