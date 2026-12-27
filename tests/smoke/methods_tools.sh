# Methods with the other libraries and tools: bounds and borrow checks reach a
# method call and a body in a struct, the debugger stops in one, and a reload
# replaces them.
. "$(dirname "$0")/lib.sh"

# expect TEXT WHAT: out holds TEXT.
expect() { grep -qF "$1" out || fail "$2: $(cat out)"; }

cat >bounds.c <<'EOF2'
#include <cccc/checked.h>
#include <cccc/methods.h>
typedef struct S {
    int n;
    int sum(S *s, int *p @array @count(n), int n) {
        int t = 0;
        for (int i = 0; i < n; i++)
            t += p[i];
        return t;
    }
} S;
int main(int argc, char **argv) {
    S   s;
    int a[3] = {10, 11, 21};
    return s.sum(a, argc + 2);
}
EOF2
expect_exit 42 "$CCCC" run bounds.c
"$CCCC" run bounds.c -- more >out 2>&1
expect "CHECKED BOUNDS VIOLATION" "a method's argument is not checked"

borrow() { # borrow BODY MAIN
    cat >borrow.c <<EOF2
#include <cccc/borrow.h>
#include <cccc/methods.h>
#include <stdlib.h>
#pragma cccc borrowed begin
typedef struct Vec {
    int *data @owned;
    void push(Vec *v, int x);
    int *@from(v) at(Vec *v, int i) { $1 return v->data + i; }
} Vec;
int f(Vec *v) { int *p = v->at(0); $2 return p[0]; }
#pragma cccc borrowed end
int main(void) { return 42; }
EOF2
}
borrow "" ""
expect_exit 42 "$CCCC" run borrow.c
borrow "free(v->data);" ""
"$CCCC" run borrow.c >out 2>&1 && fail "a use after free in a method was accepted"
expect "'v->data' is used after it was freed" "wrong error"
borrow "" "v->push(1);"
"$CCCC" run borrow.c >out 2>&1 && fail "a pointer outlived v->push()"
expect "borrow.c:10" "wrong place"

cat >debug.c <<'EOF2'
#include <cccc/methods.h>
typedef struct V {
    int x;
    int g(V *v) {
        int k = v->x + 1;
        return k;
    }
} V;
int main(void) {
    V v = {41};
    return v.g();
}
EOF2
printf '%s\n' 'break V_g' continue next 'print v->x * 1000' 'print k * 1000' continue |
    "$CCCC" debug debug.c >out 2>&1
expect "debug.c:5" "no stop in the method"
expect "41000" "the receiver is not visible"
expect "42000" "a local is not visible"

unit() {
    cat <<EOF2
#include <cccc/methods.h>
typedef struct V {
    int x;
    int g(V *v) { return v->x + $1; }
} V;
@method(h) int vh(V *v) { return v->x * $2; }
int value(void) { V v = {1}; return v.g() + v.h(); }
EOF2
}
unit 1 1 >unit.c
unit 9 32 >unit.new
cat >main.c <<'EOF2'
#include <stdlib.h>
int value(void);
static void stop(void) {}
int main(void) {
    int before = value();
    system("cp unit.new unit.c");
    stop();
    return before == 3 ? value() : 1;
}
EOF2
printf '%s\n' 'break stop' continue 'reload unit.c' continue quit |
    "$CCCC" debug unit.c main.c >out 2>&1
[ $? = 42 ] || fail "reload kept the old methods: $(cat out)"
