# Structs cross the FFI by value, as arguments and returns, both through -l
# externs and through dlsym pointers. Shapes the boundary cannot describe are
# rejected.
. "$(dirname "$0")/lib.sh"

cc=$(real_cc)
case $(uname -s) in
    Darwin) ext=dylib ;;
    *) ext=so ;;
esac

cat >shapes.h <<'C'
struct Pair { int x, y; };
struct Pad { char c; short s; int i; };
struct Big { long a, b, c; };
struct Hfa { double d; float f; };
struct Inner { short v[3]; };
struct Nest { struct Inner in[2]; const char *name; };
C

cat >lib.c <<'C'
#include "shapes.h"
int pair_sum(struct Pair p) { return p.x + p.y; }
struct Pair pair_make(int x, int y) { struct Pair p = {x, y}; return p; }
int pad_sum(struct Pad p) { return p.c + p.s + p.i; }
struct Pad pad_make(void) { struct Pad p = {1, 2, 3}; return p; }
long big_sum(struct Big b) { return b.a + b.b + b.c; }
struct Big big_make(long v) { struct Big b = {v, v + 1, v + 2}; return b; }
double hfa_sum(struct Hfa h) { return h.d + h.f; }
struct Hfa hfa_make(void) { struct Hfa h = {40.5, 1.5f}; return h; }
int nest_sum(struct Nest n) {
    int t = n.name[0];
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 3; j++)
            t += n.in[i].v[j];
    return t;
}
struct Nest nest_make(const char *name) {
    struct Nest n = {{{{1, 2, 3}}, {{4, 5, 6}}}, name};
    return n;
}
void pair_clobber(struct Big b) { b.a = b.b = b.c = 0; }
long mixed(int a, int b, int c, int d, int e, int f, int g, int h,
           struct Pair p, double x, struct Hfa y, struct Big z) {
    return a + b + c + d + e + f + g + h + p.x + p.y + (long)x +
           (long)(y.d + y.f) + z.a + z.b + z.c;
}
C
"$cc" -shared -fPIC -o libshapes."$ext" lib.c || fail "cannot build the test library"

# Each call, with `F(name)` naming it as an extern or a dlsym'd pointer.
cat >body.h <<'C'
    if (F(pair_sum)((struct Pair){20, 22}) != 42) return 1;
    struct Pair p = F(pair_make)(40, 2);
    if (p.x != 40 || p.y != 2) return 2;
    if (F(pair_sum)(F(pair_make)(1, 2)) != 3) return 3;
    if (F(pad_sum)((struct Pad){10, 20, 30}) != 60) return 4;
    struct Pad pd = F(pad_make)();
    if (pd.c != 1 || pd.s != 2 || pd.i != 3) return 5;
    if (F(big_sum)((struct Big){10, 14, 18}) != 42) return 6;
    struct Big b = F(big_make)(13);
    if (b.a != 13 || b.b != 14 || b.c != 15) return 7;
    if (F(hfa_sum)((struct Hfa){40.5, 1.5f}) != 42) return 8;
    struct Hfa h = F(hfa_make)();
    if (h.d != 40.5 || h.f != 1.5f) return 9;
    struct Nest n = F(nest_make)("a");
    if (F(nest_sum)(n) != 'a' + 21) return 10;
    F(pair_clobber)(b);
    if (b.a != 13) return 11;
    if (F(mixed)(1, 2, 3, 4, 5, 6, 7, 8, p, 3.0, h, b) != 36 + 42 + 3 + 42 + 42)
        return 12;
    return 42;
C

{
    echo '#include "shapes.h"'
    cat <<'C'
int pair_sum(struct Pair);
struct Pair pair_make(int, int);
int pad_sum(struct Pad);
struct Pad pad_make(void);
long big_sum(struct Big);
struct Big big_make(long);
double hfa_sum(struct Hfa);
struct Hfa hfa_make(void);
int nest_sum(struct Nest);
struct Nest nest_make(const char *);
void pair_clobber(struct Big);
long mixed(int, int, int, int, int, int, int, int, struct Pair, double,
           struct Hfa, struct Big);
#define F(name) name
int main(void) {
#include "body.h"
}
C
} >externs.c
expect_exit 42 "$CCCC" --run -L . -l shapes externs.c
expect_exit 0 "$CCCC" -c=native -L . -l shapes -o nativeprog externs.c
LD_LIBRARY_PATH=. DYLD_LIBRARY_PATH=. ./nativeprog
[ $? -eq 42 ] || fail "native reference run did not exit 42"

{
    cat <<'C'
#include <dlfcn.h>
#include "shapes.h"
static void *lib;
static void *sym(const char *name) { return dlsym(lib, name); }
#define F(name) ((typeof(name##_type) *)sym(#name))
typedef int pair_sum_type(struct Pair);
typedef struct Pair pair_make_type(int, int);
typedef int pad_sum_type(struct Pad);
typedef struct Pad pad_make_type(void);
typedef long big_sum_type(struct Big);
typedef struct Big big_make_type(long);
typedef double hfa_sum_type(struct Hfa);
typedef struct Hfa hfa_make_type(void);
typedef int nest_sum_type(struct Nest);
typedef struct Nest nest_make_type(const char *);
typedef void pair_clobber_type(struct Big);
typedef long mixed_type(int, int, int, int, int, int, int, int, struct Pair,
                        double, struct Hfa, struct Big);
int main(int argc, char **argv) {
    lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) return 20;
#include "body.h"
}
C
} >pointers.c
expect_exit 42 "$CCCC" --run pointers.c -- "./libshapes.$ext"

# A -l extern taken as a pointer goes through the same path.
cat >taken.c <<'C'
#include "shapes.h"
struct Pair pair_make(int, int);
int main(void) {
    struct Pair (*make)(int, int) = pair_make;
    return make(40, 2).x + 2;
}
C
expect_exit 42 "$CCCC" --run -L . -l shapes taken.c

# A guest function pointer is unaffected by the host's limits.
cat >guest.c <<'C'
union U { int i; };
static int get(union U u) { return u.i; }
int main(void) {
    int (*f)(union U) = get;
    return f((union U){42});
}
C
expect_exit 42 "$CCCC" --run guest.c

reject_static() {
    cat >reject.c
    expect_fail "$CCCC" --run -L . -l shapes reject.c
    grep -q "$1" err.txt || fail "expected: $1"
}

reject_static "a union cannot be passed to a host function by value" <<'C'
union U { int i; };
int pair_sum(union U);
int main(void) { return pair_sum((union U){1}); }
C
reject_static "a union cannot be returned from a host function by value" <<'C'
union U { int i; };
union U pair_make(int, int);
int main(void) { return pair_make(1, 2).i; }
C
reject_static "long double.*cannot be passed" <<'C'
struct L { long double d; };
int pair_sum(struct L);
int main(void) { return pair_sum((struct L){1}); }
C
reject_static "a packed or over-aligned struct cannot be passed" <<'C'
struct [[gnu::packed]] P { char c; int i; };
int pair_sum(struct P);
int main(void) { return pair_sum((struct P){1, 2}); }
C
reject_static "a struct with a bit-field cannot be passed" <<'C'
struct P { int x : 3; };
int pair_sum(struct P);
int main(void) { return pair_sum((struct P){1}); }
C
reject_static "a struct through '...' cannot be passed" <<'C'
struct P { int x; };
int pair_sum(int, ...);
int main(void) { return pair_sum(1, (struct P){1}); }
C

# Through a pointer the target is known only at run time.
cat >dyn_union.c <<'C'
#include <dlfcn.h>
union U { int i; };
int main(int argc, char **argv) {
    void *lib = dlopen(argv[1], RTLD_NOW);
    int (*f)(union U) = (int (*)(union U))dlsym(lib, "pair_sum");
    return f((union U){1});
}
C
expect_fail "$CCCC" --run dyn_union.c -- "./libshapes.$ext"
grep -q "a union cannot be passed to a host function by value" out.txt err.txt ||
    fail "dlsym union not reported"
