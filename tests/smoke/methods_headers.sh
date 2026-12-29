# A header with functions in a struct body, included by two files: in the VM, in
# one native build and as separate objects. v.h includes <cccc/methods.h>; w.h
# relies on its includer.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)
cat >w.h <<'EOF2'
#ifndef W_H
#define W_H
typedef struct Early { int q; } Early;
enum Kind { FIVE = 5 };
typedef int num;
#define TWICE(x) ((x) * 2)
extern int global;
static inline int add_five(int a) { return a + FIVE; }
typedef struct V {
    int x;
    int count(V *v) {
        static int n;
        return ++n;
    }
    inline int twice(V *v) { return v->x * 2; }
    int elsewhere(const V *v);
    static V make(int x) { return (V){x}; }
} V;
#endif
EOF2
{ echo '#include <cccc/methods.h>'; cat w.h; } >v.h
for h in v w; do
    printf '#pragma once\ntypedef struct Before { int p; } Before;\n#include "%s.h"\ntypedef struct After { V v; } After;\n' $h >outer_$h.h
done
cat >body_a.c <<'EOF2'
int other(V *v);
int V_elsewhere(const V *v) { return v->x; }
int global = 1;
int main(void) {
    // Types from before and after the struct with functions, and around it.
    Early e = {1}; Before b = {1}; After a = {{2}}; num n = TWICE(2); enum Kind k = FIVE;
    if (e.q + b.p + a.v.twice() + n + k + add_five(global) != 21)
        return 2;
    V v = V.make(10);
    // The two files share one V_count, and so one `n`.
    if (v.count() != 1 || other(&v) != 2 || v.count() != 3)
        return 1;
    return v.twice() + v.elsewhere() + 12;
}
EOF2
echo 'int other(V *v) { return v->twice() == 20 ? v->count() : -1; }' >body_b.c
for f in a b; do
    { echo '#include "outer_v.h"'; cat body_$f.c; } >v_$f.c
    { echo '#include <cccc/methods.h>'; echo '#include "outer_w.h"'; cat body_$f.c; } >w_$f.c
done

for h in v w; do
    expect_exit 42 "$CCCC" run ${h}_a.c ${h}_b.c
    expect_exit 0 env CCCC_NATIVE_CC="$CC" "$CCCC" ${h}_a.c ${h}_b.c -o app
    expect_exit 42 ./app
    expect_exit 0 env CCCC_NATIVE_CC="$CC" "$CCCC" -c ${h}_a.c
    expect_exit 0 env CCCC_NATIVE_CC="$CC" "$CCCC" -c ${h}_b.c
    expect_exit 0 "$CC" ${h}_a.o ${h}_b.o -o app
    expect_exit 42 ./app
done

printf 'typedef struct V { int x; int g(V *v) { return v->x; } } V;\nint main(void) { V v = {42}; return v.g(); }\n' >plugin.c
expect_exit 42 "$CCCC" run --plugin=methods plugin.c

# A method that is only declared is an ordinary missing function.
sed '/V_elsewhere/d' v_a.c >missing.c
"$CCCC" missing.c v_b.c -o app >/dev/null 2>&1 && fail "a missing method linked"

# File-scope errors point at the struct.
cat >owner.c <<'EOF2'
#include <cccc/methods.h>
typedef struct A { int x; } A;
struct B {
    int f(A *a) { return 1; }
};
int main(void) { return 0; }
EOF2
"$CCCC" run owner.c >out 2>&1 && fail "a method of another struct was accepted"
grep -q "owner.c:4:.*f(A" out || fail "wrong place: $(cat out)"
grep -q "method 'f' must take the struct or union" out || fail "$(cat out)"

cat >twice.c <<'EOF2'
#include <cccc/methods.h>
typedef struct A { int x; } A;
@method(f) int a(A *v) { return 1; }
@static_method(A, f) int b(void) { return 1; }
int main(void) { return 0; }
EOF2
"$CCCC" run twice.c >out 2>&1 && fail "one name for two methods was accepted"
grep -q "method 'f' is already defined for this type" out || fail "$(cat out)"
grep -q "'a' is defined at twice.c:3" out || fail "no note: $(cat out)"

printf 'struct A { int x; int f(struct A *a) { return 1; } };\n' >plain.c
"$CCCC" run plain.c >out 2>&1 && fail "accepted without the header"
grep -q "field 'f' declared as a function" out || fail "$(cat out)"

# In a session, a method entered again replaces the old one.
printf '%s\n' '#include <cccc/methods.h>' \
    'typedef struct P { int x; static P mk(int x) { return (P){x}; } } P;' \
    '@method int get(P *p) { return p->x; }' 'P.mk(3).get()' \
    '@method int get(P *p) { return p->x * 5; }' 'P.mk(3).get()' |
    "$CCCC" repl >out 2>&1
[ "$(grep -c '(int) 3$' out)" = 1 ] && grep -q '(int) 15$' out || fail "$(cat out)"

# Errors in handler definitions.
refuse() { # refuse TEXT CODE
    printf '#include <cccc/reflection.h>\n%s\nint main(void) { return 0; }\n' "$2" >bad.c
    "$CCCC" run bad.c >out 2>&1 && fail "accepted: $2"
    grep -qF "$1" out || fail "expected '$1': $(cat out)"
}
refuse "tokens needs an attribute(...)" '[[cccc::comptime(tokens)]] void f(AttrTarget *t) {}'
refuse "takes no other option" '[[cccc::comptime(struct_functions, tokens)]] TokenSeq *f(Type *a, Token *b, TokenSeq *c) { return 0; }'
refuse "functions in a struct already have a handler, 'f'" '[[cccc::comptime(struct_functions)]] TokenSeq *f(Type *a, Token *b, TokenSeq *c) { return 0; }
[[cccc::comptime(struct_functions)]] TokenSeq *g(Type *a, Token *b, TokenSeq *c) { return 0; }'
refuse "must be declared 'TokenSeq *f(Type *, Token *, TokenSeq *)'" '[[cccc::comptime(struct_functions)]] TokenSeq *f(Type *a) { return 0; }
struct S { int x; int g(struct S *s); };'
refuse "conflicts with an earlier declaration of 'g'" '[[cccc::comptime(attribute("w"), tokens)]] void w(AttrTarget *t) {}
extern int *g @w(a b); int *g @w(a c);'

# A mark on a method in a shared header runs once in each file.
cat >mark.h <<'EOF2'
#pragma once
#include <cccc/methods.h>
#include <cccc/reflection.h>
@comptime(attribute("make")) void make(AttrTarget *target) {
    Obj *fn = MakeFunction("made", GetType("int"));
    AddAttribute(fn, "gnu::weak");
    PublishNode(fn);
    WithFn(fn) { FnSetBody(fn, Quote("return 21;")); }
}
typedef struct M { int a; @make int get(M *self) { return self->a; } } M;
EOF2
printf '#include "mark.h"\nint other(void);\nint main(void) { return made() + other(); }\n' >mark_a.c
printf '#include "mark.h"\nint other(void) { M m = {0}; return made() + m.get(); }\n' >mark_b.c
expect_exit 42 "$CCCC" run mark_a.c mark_b.c
expect_exit 0 env CCCC_NATIVE_CC="$CC" "$CCCC" mark_a.c mark_b.c -o marks
expect_exit 42 ./marks
