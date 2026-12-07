# float, _Float16, long double, _Complex and __int128 values cross the FFI as
# the host ABI expects, through -l externs and through dlsym pointers. Shapes
# the boundary cannot describe are rejected.
. "$(dirname "$0")/lib.sh"

cc=$(real_cc)
case $(uname -s) in
    Darwin) ext=dylib ;;
    *) ext=so ;;
esac

cat >decls.h <<'C'
typedef struct { int a, b, c; } S12;
typedef struct { long long a, b, c; } S24;
typedef struct { double a, b; } HFA;
#define V (((__int128)0x1111 << 64) | 0x2222)
C

cat >lib.c <<'C'
#include "decls.h"
#include <complex.h>
float half(float x) { return x / 2; }
_Float16 half16(int x) { return (_Float16)(x / 2); }
int arg16(_Float16 x) { return (int)x; }
long double ldhalf(long double x) { return x / 2; }
int ldint(int a, long double x) { return a + (int)x; }
double dsum(float _Complex z, double _Complex w) {
    return crealf(z) + cimagf(z) + creal(w) + cimag(w);
}
double dre(int a, double _Complex z) { return a + creal(z) + cimag(z); }
double _Complex cmake(double a, double b) { return a + b * I; }
float _Complex cmakef(float a, float b) { return a + b * I; }
__int128 wide(int hi, int lo) { return ((__int128)hi << 64) | (unsigned)lo; }
unsigned __int128 uwide(int v) { return (unsigned __int128)v << 100; }
_BitInt(100) bit100(int v) { return (_BitInt(100))v << 70; }
#define OK(c) ((c) ? 42 : 1)
int w0(__int128 v) { return OK(v == V); }
int w1(int a, __int128 v) { return OK(a == 1 && v == V); }
int w2(double a, __int128 v) { return OK(a == 1.5 && v == V); }
int w3(S12 s, __int128 v) { return OK(s.a == 1 && s.b == 2 && s.c == 3 && v == V); }
int w4(int a, S12 s, __int128 v) { return OK(a == 9 && s.c == 3 && v == V); }
int w5(S24 s, __int128 v) { return OK(s.a == 1 && s.c == 3 && v == V); }
int w6(HFA h, int a, __int128 v) { return OK(h.b == 2 && a == 5 && v == V); }
int w7(int a, int b, int c, int d, int e, __int128 v) { return OK(e == 5 && v == V); }
int w8(int a, int b, int c, int d, int e, int f, __int128 v) { return OK(f == 6 && v == V); }
int w9(int a, int b, int c, int d, int e, int f, int g, __int128 v) { return OK(g == 7 && v == V); }
int w10(int a, int b, int c, int d, int e, int f, int g, int h, int i, __int128 v) { return OK(i == 9 && v == V); }
int w11(__int128 a, __int128 b) { return OK(a == V && b == V + 1); }
int w12(int a, __int128 v, int b) { return OK(a == 1 && v == V && b == 2); }
int w13(unsigned __int128 v) { return OK(v == ((unsigned __int128)0xF000 << 64 | 7)); }
int w14(int a, _BitInt(100) v) { return OK(a == 3 && v == (_BitInt(100))V); }
int w15(int a, __int128 v, ...) { return OK(a == 1 && v == V); }
int vlow(int n, ...) { return n; }
long double _Complex lcmake(void) { return 1; }
int lcarg(long double _Complex z) { return (int)creall(z); }
C
"$cc" -shared -fPIC -o libscalars."$ext" lib.c || fail "cannot build the test library"

cat >body.h <<'C'
    if (F(half)(84.0f) != 42.0f) return 1;
    if ((int)F(half16)(84) != 42) return 2;
    if (F(arg16)((_Float16)42) != 42) return 3;
    if (F(ldhalf)(84.0L) != 42.0L) return 4;
    if (F(ldint)(2, 40.0L) != 42) return 5;
    if (F(dsum)(CMPLXF(10.0f, 20.0f), CMPLX(8.0, 4.0)) != 42.0) return 6;
    if (F(dre)(2, CMPLX(30.0, 10.0)) != 42.0) return 7;
    double _Complex z = F(cmake)(40.0, 2.0);
    if (creal(z) != 40.0 || cimag(z) != 2.0) return 8;
    float _Complex zf = F(cmakef)(40.0f, 2.0f);
    if (crealf(zf) != 40.0f || cimagf(zf) != 2.0f) return 9;
    __int128 w = F(wide)(7, 5);
    if ((int)(w >> 64) != 7 || (int)w != 5) return 10;
    unsigned __int128 u = F(uwide)(3);
    if ((int)(u >> 100) != 3 || (unsigned long long)u != 0) return 11;
    _BitInt(100) b = F(bit100)(9);
    if ((int)(b >> 70) != 9) return 12;
    if (F(w0)(V) != 42) return 13;
    if (F(w1)(1, V) != 42) return 14;
    if (F(w2)(1.5, V) != 42) return 15;
    if (F(w3)((S12){1, 2, 3}, V) != 42) return 16;
    if (F(w4)(9, (S12){1, 2, 3}, V) != 42) return 17;
    if (F(w5)((S24){1, 2, 3}, V) != 42) return 18;
    if (F(w6)((HFA){1, 2}, 5, V) != 42) return 19;
    if (F(w7)(1, 2, 3, 4, 5, V) != 42) return 21;
    if (F(w8)(1, 2, 3, 4, 5, 6, V) != 42) return 22;
    if (F(w9)(1, 2, 3, 4, 5, 6, 7, V) != 42) return 23;
    if (F(w10)(1, 2, 3, 4, 5, 6, 7, 8, 9, V) != 42) return 24;
    if (F(w11)(V, V + 1) != 42) return 25;
    if (F(w12)(1, V, 2) != 42) return 26;
    if (F(w13)(((unsigned __int128)0xF000 << 64) | 7) != 42) return 27;
    if (F(w14)(3, (_BitInt(100))V) != 42) return 28;
    if (F(w15)(1, V, 5, 6.5) != 42) return 29;
    return 42;
C

{
    cat <<'C'
#include "decls.h"
#include <complex.h>
float half(float);
_Float16 half16(int);
int arg16(_Float16);
long double ldhalf(long double);
int ldint(int, long double);
double dsum(float _Complex, double _Complex);
double dre(int, double _Complex);
double _Complex cmake(double, double);
float _Complex cmakef(float, float);
__int128 wide(int, int);
unsigned __int128 uwide(int);
_BitInt(100) bit100(int);
int w0(__int128);
int w1(int, __int128);
int w2(double, __int128);
int w3(S12, __int128);
int w4(int, S12, __int128);
int w5(S24, __int128);
int w6(HFA, int, __int128);
int w7(int, int, int, int, int, __int128);
int w8(int, int, int, int, int, int, __int128);
int w9(int, int, int, int, int, int, int, __int128);
int w10(int, int, int, int, int, int, int, int, int, __int128);
int w11(__int128, __int128);
int w12(int, __int128, int);
int w13(unsigned __int128);
int w14(int, _BitInt(100));
int w15(int, __int128, ...);
#define F(name) name
int main(void) {
#include "body.h"
}
C
} >externs.c
expect_exit 42 "$CCCC" --run -L . -l scalars externs.c
expect_exit 0 "$CCCC" -c=native -L . -l scalars -o nativeprog externs.c
LD_LIBRARY_PATH=. DYLD_LIBRARY_PATH=. ./nativeprog
[ $? -eq 42 ] || fail "native reference run did not exit 42"

{
    cat <<'C'
#include "decls.h"
#include <complex.h>
#include <dlfcn.h>
static void *lib;
static void *sym(const char *name) { return dlsym(lib, name); }
#define F(name) ((typeof(name##_type) *)sym(#name))
typedef float half_type(float);
typedef _Float16 half16_type(int);
typedef int arg16_type(_Float16);
typedef long double ldhalf_type(long double);
typedef int ldint_type(int, long double);
typedef double dsum_type(float _Complex, double _Complex);
typedef double dre_type(int, double _Complex);
typedef double _Complex cmake_type(double, double);
typedef float _Complex cmakef_type(float, float);
typedef __int128 wide_type(int, int);
typedef unsigned __int128 uwide_type(int);
typedef _BitInt(100) bit100_type(int);
typedef int w0_type(__int128);
typedef int w1_type(int, __int128);
typedef int w2_type(double, __int128);
typedef int w3_type(S12, __int128);
typedef int w4_type(int, S12, __int128);
typedef int w5_type(S24, __int128);
typedef int w6_type(HFA, int, __int128);
typedef int w7_type(int, int, int, int, int, __int128);
typedef int w8_type(int, int, int, int, int, int, __int128);
typedef int w9_type(int, int, int, int, int, int, int, __int128);
typedef int w10_type(int, int, int, int, int, int, int, int, int, __int128);
typedef int w11_type(__int128, __int128);
typedef int w12_type(int, __int128, int);
typedef int w13_type(unsigned __int128);
typedef int w14_type(int, _BitInt(100));
typedef int w15_type(int, __int128, ...);
int main(int argc, char **argv) {
    lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) return 20;
#include "body.h"
}
C
} >pointers.c
expect_exit 42 "$CCCC" --run pointers.c -- "./libscalars.$ext"

# A host value type is only converted for host code; a registered libc
# function taken as a pointer keeps its own convention.
cat >libc_ptr.c <<'C'
#include <complex.h>
int main(void) {
    double _Complex (*f)(double _Complex) = cexp;
    double _Complex z = f(CMPLX(0.0, 0.0));
    return creal(z) == 1.0 && cimag(z) == 0.0 ? 42 : 1;
}
C
expect_exit 42 "$CCCC" --run libc_ptr.c

reject_static() {
    cat >reject.c
    expect_fail "$CCCC" --run -L . -l scalars reject.c
    grep -q "$1" err.txt || fail "expected: $1"
}

reject_static "an __int128 through '...' cannot be passed" <<'C'
int vlow(int, ...);
int main(void) { return vlow(1, (__int128)1); }
C
reject_static "a long double _Complex cannot be returned" <<'C'
#include <complex.h>
long double _Complex lcmake(void);
int main(void) { return (int)creall(lcmake()); }
C
reject_static "a long double _Complex cannot be passed" <<'C'
int lcarg(long double _Complex);
int main(void) { return lcarg(1); }
C
