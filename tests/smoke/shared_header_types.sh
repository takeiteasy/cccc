# A type without a tag, from a header that two files include, is one type.
. "$(dirname "$0")/lib.sh"

cat >types.h <<'EOF'
#include <cccc/reflection.h>
typedef struct { int v; } S;
typedef union { int v; char c; } U;
typedef struct { struct { int v; } in; S *next; } N;
typedef enum { E0, E1, E2 } E;
enum Tagged { T0, T1, T2 };
[[gnu::weak]] int weak_s(S *s) { return s->v; }
static inline int static_s(S *s) { return s->v; }
int get_s(S *s);
int get_u(U *u);
int get_n(N *n);
int get_e(E *e);
int get_t(enum Tagged *t);
S  *same_s(S *s);
int other(void);
#pragma cccc comptime begin
@comptime Node *SUM(Node *s, Node *u, Node *n, Node *e, Node *t) {
    return Quote("weak_s(&$1) + static_s(&$1) + get_s(same_s(&$1)) + get_u(&$2) +"
                 " get_n(&$3) + get_e(&$4) + get_t(&$5)", s, u, n, e, t);
}
#pragma cccc comptime end
#define CHECK()                                                                \
    ({                                                                         \
        S s = {1}; U u = {2}; N n = {{3}, &s}; E e = E2; enum Tagged t = T1;   \
        SUM(s, u, n, e, t) == 11;                                              \
    })
EOF
cat >defs.c <<'EOF'
#include "types.h"
int get_s(S *s) { return s->v; }
int get_u(U *u) { return u->v; }
int get_n(N *n) { return n->in.v; }
int get_e(E *e) { return *e; }
int get_t(enum Tagged *t) { return *t; }
S  *same_s(S *s) { return s; }
int other(void) { return CHECK(); }
EOF
cat >main.c <<'EOF'
#include "types.h"
int main(void) { return CHECK() && other() ? 42 : 1; }
EOF
expect_exit 42 "$CCCC" run main.c defs.c
expect_exit 42 "$CCCC" run defs.c main.c
expect_exit 0 "$CCCC" main.c defs.c -o joint
expect_exit 42 ./joint
expect_exit 0 "$CCCC" -c main.c -o main.o
expect_exit 0 "$CCCC" -c defs.c -o defs.o
expect_exit 0 "${CCCC_NATIVE_CC:-cc}" main.o defs.o -o apart
expect_exit 42 ./apart

# refuses MEMBERS: the second file gives the type other members.
refuses() {
    cat >one.c <<'EOF'
typedef struct { char c; int v; } T;
typedef struct { T *t; } Box;
int get(T *t) { return t->v; }
int unbox(Box *b) { return b->t->v; }
EOF
    printf '%s\nint get(T *t);\nint main(void) { T t = {0}; return get(&t); }\n' "$1" >two.c
    cat >both.c <<EOF
#include <cccc/reflection.h>
$1
int get(T *t);
#pragma cccc comptime begin
@comptime Node *GET(Node *v) { return Quote("get(&\$1)", v); }
#pragma cccc comptime end
int main(void) { T t = {0}; return GET(t); }
EOF
    if "$CCCC" run one.c both.c >out.txt 2>err.txt; then
        fail "accepted: $1"
    fi
    grep -qE 'conflicting types|incompatible pointer' err.txt || fail "no error for: $1
$(cat err.txt)"
}
refuses 'typedef struct { char c; long v; } T;'
refuses 'typedef struct { char c; int v; } __attribute__((packed)) T;'
refuses 'typedef struct { char c; int w; } T;'

# One file still has one definition for a name.
printf 'typedef struct { int v; } T;\ntypedef struct { int v; } T;\nint main(void) { return 42; }\n' >twice.c
expect_exit 1 "$CCCC" run twice.c
grep -qF "typedef redefinition with different types: 'T'" err.txt || fail "$(cat err.txt)"
