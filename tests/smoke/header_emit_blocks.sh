# An emit block in a header reaches the VM, a native build and lowered output
# exactly once.
. "$(dirname "$0")/lib.sh"

gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16) &&
    hosts="$(real_cc) $gcc" || hosts=$(real_cc)
main='int main(void) { return helper(41); }'
block='#pragma cccc emit begin
int helper(int a) { return a + 1; }
#pragma cccc emit end'

# check NAME: NAME/m.c holds the includes; main is added for each form.
check() {
    (
        cd "$1" || exit 1
        { cat m.c; echo "$main"; } >full.c
        expect_exit 42 "$CCCC" run full.c
        expect_exit 0 "$CCCC" full.c -o native
        expect_exit 42 ./native
        expect_exit 0 "$CCCC" --emit=lowered -o lowered.c full.c
        echo "$main" >>lowered.c
        for cc in $hosts; do
            expect_exit 0 "$cc" -w lowered.c -o lowered
            expect_exit 42 ./lowered
        done
    ) || exit 1
}
mkdir plain guarded own_type std nested nested_marked main_guard main_elif \
    main_block twice

echo "$block" >plain/part.h
echo '#include "part.h"' >plain/m.c
check plain

printf '#ifdef __CCCC__\n%s\n#endif\n' "$block" >guarded/part.h
echo '#include "part.h"' >guarded/m.c
check guarded

cat >own_type/part.h <<'EOF'
#pragma once
typedef struct P { int x; } P;
#ifdef __CCCC__
#pragma cccc emit begin
int helper(int a) { P p = {a}; return p.x + 1; }
#pragma cccc emit end
#endif
EOF
echo '#include "part.h"' >own_type/m.c
check own_type

cat >std/part.h <<'EOF'
#include <stdlib.h>
#pragma cccc emit begin
#include <string.h>
static int helper(int a) { return abs(a) + 1; }
#pragma cccc emit end
EOF
echo '#include "part.h"' >std/m.c
check std

echo "$block" >nested/in.h
echo '#include "in.h"' >nested/part.h
echo '#include "part.h"' >nested/m.c
check nested

echo "$block" >nested_marked/in.h
cat >nested_marked/part.h <<'EOF'
#pragma once
#include <cccc/ownership.h>
#include "in.h"
typedef struct P { int *x @owned; } P;
EOF
echo '#include "part.h"' >nested_marked/m.c
check nested_marked

echo "$block" >main_guard/part.h
printf '#ifdef __CCCC__\n#define USE 1\n#endif\n#if USE\n#include "part.h"\n#endif\n' >main_guard/m.c
check main_guard

echo "$block" >main_elif/part.h
printf '#if 0\n#elif defined(__CCCC__)\n#include "part.h"\n#endif\n' >main_elif/m.c
check main_elif

printf '#ifndef __CCCC__\n#error host\n#else\n%s\n#endif\n' "$block" >main_block/m.c
check main_block

{ echo '#pragma once'; echo "$block"; } >twice/part.h
printf '#ifdef __CCCC__\n#include "part.h"\n#endif\n#include "part.h"\n' >twice/m.c
check twice

echo "$main" >prelude.c
expect_exit 0 "$CCCC" --prelude plain/part.h --emit=lowered -o lowered.c prelude.c
echo "$main" >>lowered.c
expect_exit 0 "$(real_cc)" -w lowered.c -o lowered
expect_exit 42 ./lowered

# Types a block uses but does not define are declared ahead of it.
mkdir uses header_types header_nested shared contains split own_enum host_types \
    unused self guard two_guards after_call \
    split_types enum_base enum_guard

cat >uses/m.c <<'EOF'
typedef long Num;
typedef struct In { Num n; } In;
typedef struct { In in[2]; } P;
struct Tag { struct Tag *next; int (*fn)(P *); };
enum E { E_ONE = 1 };
enum { K = 40 };
typedef enum { M_NONE, M_ONE } Mode;
#pragma cccc emit begin
static int first(P *p) { return (int)p->in[0].n; } // "Num
static int helper(int a) {
    P p = {{{(Num)a}}};
    struct Tag t = {0, first};
    enum E e = E_ONE;
    return t.fn(&p) - a + K + e + M_ONE + (sizeof(Num) != sizeof(long));
}
#pragma cccc emit end
EOF
check uses

cat >header_types/part.h <<'EOF'
#pragma once
#include <cccc/ownership.h>
typedef struct P { int x; } P;
#pragma cccc emit begin
static int helper(int a) { P p = {a}; return p.x + 1; }
#pragma cccc emit end
typedef struct Q { int *x @owned; } Q;
EOF
echo '#include "part.h"' >header_types/m.c
check header_types

cat >header_nested/in.h <<'EOF'
#pragma once
#include <cccc/ownership.h>
typedef struct { int x; } P;
typedef struct Q { int *x @owned; } Q;
EOF
cat >header_nested/part.h <<'EOF'
#pragma once
#include "in.h"
#pragma cccc emit begin
static int helper(int a) { P p = {a}; return p.x + 1; }
#pragma cccc emit end
EOF
echo '#include "part.h"' >header_nested/m.c
check header_nested

cat >shared/m.c <<'EOF'
typedef struct { int x; } P;
#pragma cccc emit begin
static int get(P *p) { return p->x; }
#pragma cccc emit end
#pragma cccc emit begin
static int helper(int a) { P p = {a + 1}; return get(&p); }
#pragma cccc emit end
EOF
check shared

cat >contains/m.c <<'EOF'
#pragma cccc emit begin
typedef struct { int x; } In;
#pragma cccc emit end
typedef struct { In in; } Out;
#pragma cccc emit begin
static int helper(int a) { Out o = {{a + 1}}; return o.in.x; }
#pragma cccc emit end
EOF
check contains

cat >split/m.c <<'EOF'
typedef struct { int x; } P;
#pragma cccc emit begin
#ifdef NOT_DEFINED
static int unused(P *p) { return p->x; }
#pragma cccc emit end
#pragma cccc emit begin
#endif
static int helper(int a) { P p = {a + 1}; return p.x; }
#pragma cccc emit end
EOF

check split

# In a guard, a type waits for the #include or block it needs.
cat >guard/m.c <<'EOF'
#ifndef GUARD
#define GUARD
#include <stdint.h>
typedef struct { uint32_t n; } Num;
#pragma cccc emit begin
typedef struct { Num n; } In;
#pragma cccc emit end
typedef struct { In in; } Out;
#pragma cccc emit begin
static int helper(int a) { Out o = {{{(uint32_t)a + 1}}}; return (int)o.in.n.n; }
#pragma cccc emit end
#endif
EOF
check guard

cat >two_guards/m.c <<'EOF'
#ifdef NOT_DEFINED
#define X 1
#endif
#include <stdint.h>
typedef struct { uint32_t n; } Num;
#ifndef NOT_DEFINED
#pragma cccc emit begin
static int helper(int a) { Num n = {(uint32_t)a + 1}; return (int)n.n; }
#pragma cccc emit end
#endif
EOF
check two_guards

cat >after_call/m.c <<'EOF'
#include <cccc/reflection.h>
[[cccc::comptime]] void gen(void) {
    Obj *fn = MakeFunction("three", GetType("int"));
    FnSetBody(fn, Quote("return 3;"));
    PublishNode(fn);
}
gen();
#pragma cccc emit begin
typedef struct { int x; } In;
#pragma cccc emit end
typedef struct { In in; } Out;
#pragma cccc emit begin
static int helper(int a) { Out o = {{a + 1}}; return o.in.x; }
#pragma cccc emit end
EOF
check after_call

# One that needs only what is above the conditional goes above it as well.
cat >split_types/m.c <<'EOF'
#include <stdint.h>
typedef struct { uint32_t x; } P;
#pragma cccc emit begin
typedef struct { int x; } In;
#pragma cccc emit end
typedef struct { In in; } Out;
#pragma cccc emit begin
#ifdef NOT_DEFINED
#include <time.h>
#pragma cccc emit end
#pragma cccc emit begin
static int unused(P *p, Out *o) { return (int)p->x + o->in.x; }
#endif
static int helper(int a) {
    P   p = {(uint32_t)a};
    Out o = {{1}};
    return (int)p.x + o.in.x;
}
#pragma cccc emit end
EOF
check split_types

cat >enum_base/m.c <<'EOF'
typedef unsigned char Byte;
enum : Byte { ONE = 1 };
#pragma cccc emit begin
static int helper(int a) { return a + ONE; }
#pragma cccc emit end
EOF
check enum_base

cat >enum_guard/m.c <<'EOF'
#ifndef GUARD
#define GUARD
#include <stdint.h>
enum : uint8_t { ONE = 1 };
#pragma cccc emit begin
static int helper(int a) { return a + ONE; }
#pragma cccc emit end
#endif
EOF
check enum_guard

cat >own_enum/m.c <<'EOF'
#pragma cccc emit begin
enum { ONE = 1 };
typedef enum Kind { TWO = 2 } Kind;
#pragma cccc emit end
#pragma cccc emit begin
static int helper(int a) { Kind k = TWO; return a + k - ONE; }
#pragma cccc emit end
EOF
check own_enum

cat >host_types/m.c <<'EOF'
#include <stdio.h>
#include <stddef.h>
typedef struct { size_t n; FILE *f; } P;
#pragma cccc emit begin
static int helper(int a) { P p = {(size_t)a, 0}; return (int)p.n + !p.f; }
#pragma cccc emit end
EOF
check host_types

cat >self/m.c <<'EOF'
struct List;
typedef struct List List;
typedef int Visit(List *, int);
struct List { List *next; Visit *visit; };
union Any { List *list; struct { short a, b; } pair; };
#pragma cccc emit begin
static int add(List *l, int n) { return n + (l->next == 0); }
static int helper(int a) {
    List      l = {0, add};
    union Any u = {&l};
    return u.list->visit(u.list, a);
}
#pragma cccc emit end
EOF
check self

# A name in a comment or a string is not a use.
cat >unused/m.c <<'EOF'
typedef struct { int x; } P;
typedef struct { int x; } Q;
#pragma cccc emit begin
/* P
   P */
static int helper(int a) { return a + (sizeof "Q" == 2); }
#pragma cccc emit end
EOF
check unused
grep -q 'typedef struct' unused/lowered.c && { echo "FAIL: unused types were printed"; exit 1; }
exit 0
