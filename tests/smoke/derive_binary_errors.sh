# What @serialize, @deserialize and the helpers refuse, and the helpers in two files.
. "$(dirname "$0")/lib.sh"

headers='#include <cccc/derive.h>
#include <cccc/constructors.h>
#include <cccc/methods.h>'
refuses() {
    printf '%s\n#include <stdio.h>\n%s\nint main(void) { return 42; }\n' "$headers" "$2" >refused.c
    expect_exit 1 "$CCCC" run refused.c
    grep -qF -- "$1" err.txt || fail "expected '$1' for: $2
$(cat err.txt)"
}

refuses "@serialize needs a struct" '@binary enum E { A };'
refuses "@deserialize needs a struct" '@deserialize int x;'
refuses "@serialize: 'p' is a pointer without @owned or @content; mark it @skip(\"serialize\")" \
    '@binary struct F { int *p; };'
refuses "@deserialize: 'a[]' is a pointer without" '@deserialize struct F { int *a[2]; };'
refuses "@deserialize: 's' is @content, and nothing would free what is read; make it @owned" \
    '@binary struct F { char *s @content; };'
refuses "@deserialize: 'a[]' is @content" '@deserialize struct F { char *@content a[2]; };'
refuses "@deserialize: 's' is @free_with, and is read with malloc" \
    '@binary @destroy struct F { char *s @owned @free_with(free); };'
refuses "@serialize: 'f' is an open file" \
    '@binary @destroy struct F { FILE *f @owned @free_with(fclose); };'
refuses "@serialize: 'p' points to void" '@binary struct F { void *p @owned; };'
refuses "@serialize: 'd' is a long double, which differs between platforms" \
    '@binary struct F { long double d; };'
refuses "@serialize: 'z' is a long double" '@binary struct F { long double _Complex z; };'
refuses "@serialize: 'u' is a union" '@binary struct F { union { int a; } u; };'
refuses "@serialize: 'F' has an anonymous union" '@binary struct F { union { int a; }; };'
refuses "@serialize: 'a' is _Atomic" '@binary struct F { _Atomic int a; };'
refuses "@serialize: 'v' is an array without a length" '@binary struct F { int n, v[]; };'
refuses "@serialize: 'b' is a block" '@binary struct F { int (^b)(void); };'
refuses "@serialize: 'v' is a vector" \
    'typedef int V __attribute__((vector_size(16))); @binary struct F { V v; };'
refuses "@deserialize: 'a' is a const bit-field" '@binary struct F { const int a : 3; };'
refuses "'a' has elements with nothing to store, so their number cannot be checked" \
    'struct E { int x @skip; }; @binary @destroy struct F { int n; struct E *a @owned(n); };'
refuses "'n' is the length of both 'a' and 'b'; mark one of them @skip(\"serialize\")" \
    '@binary @destroy struct F { int n, *a @owned(n), *b @owned(n); };'
refuses "'a' is an array of 'W', which has to be defined before" \
    'struct W; @binary struct F { int n; struct W *a @owned(n); };'
refuses "'W' contains itself through a pointer; mark it @serialize too" \
    'struct W { struct W *next @owned; }; @binary struct F { struct W w; };'
refuses "undefined function: F_destroy" \
    '@binary struct F { char *a @owned; }; void f(struct F *x) { F_deserialize("", 0, x); }'

own='typedef struct { int v; } I;'
write='@method(serialize) size_t i_write(const I *i, void *b, size_t n);'
read='@static_method(I, deserialize) long i_read(const void *b, size_t n, I *i);'
refuses "@deserialize: 'a' is a 'I', which has its own 'serialize' but no 'deserialize' to match it" \
    "$own $write @binary struct F { I a; };"
refuses "@serialize: 'a' is a 'I', which has its own 'deserialize' but no 'serialize' to match it" \
    "$own $read @binary struct F { I a; };"
refuses "whose own 'serialize' has to be size_t i_write(const I *, void *, size_t)" \
    "$own @method(serialize) size_t i_write(const I *i, char *b, size_t n); $read @binary struct F { I a; };"
refuses "whose own 'deserialize' has to be long i_read(const void *, size_t, I *)" \
    "$own $write @static_method(I, deserialize) long i_read(const void *b, I *i, size_t n); @binary struct F { I a; };"

macros='#pragma cccc comptime begin
@comptime Node *PUT(Node *t, Node *v) { return Serialize(GetType(StringLiteralValue(t)), v, MakeIntLiteral(0), MakeIntLiteral(0)); }
@comptime Node *GET(Node *t, Node *v) { return Deserialize(GetType(StringLiteralValue(t)), MakeIntLiteral(0), MakeIntLiteral(0), v); }
#pragma cccc comptime end
struct B { int b : 3; }; int g(void);'
for value in 1 'x + 1' '-x' 'g()' 'b->b' '(int)x' '(x, x)' 'x = 2'; do
    refuses "Serialize needs a value with an address, such as a variable" \
        "$macros size_t f(int x, struct B *b) { return PUT(\"int\", ($value)); }"
done
refuses "Serialize: the type is not complete" \
    "$macros typedef struct W W; size_t f(W *w) { return PUT(\"W\", *w); }"
refuses "Deserialize: the type is not complete" \
    "$macros long f(void *p) { return GET(\"void\", p); }"
refuses "@serialize: 'value' is a pointer without @owned or @content" \
    "$macros typedef int *P; size_t f(P p) { return PUT(\"P\", p); }"
refuses "@serialize: 'p' is a pointer without @owned or @content" \
    "$macros typedef struct { int *p; } P; size_t f(P p) { return PUT(\"P\", p); }"
refuses "@serialize: 'value' is a union" \
    "$macros typedef union { int p; } P; size_t f(P p) { return PUT(\"P\", p); }"
refuses "@deserialize: 'value' is a 'P', which has its own 'serialize' but no 'deserialize'" \
    "$macros @serialize typedef struct { int p; } P; long f(P *p) { return GET(\"P\", p); }"

# Files whose types share a name, or a hash, keep their own functions.
cat >common.h <<'EOF'
#include <cccc/derive.h>
#pragma cccc comptime begin
@comptime Node *PUT(Node *t, Node *v, Node *b, Node *n) {
    return Serialize(GetType(StringLiteralValue(t)), v, b, n);
}
@comptime Node *GET(Node *t, Node *b, Node *n, Node *v) {
    return Deserialize(GetType(StringLiteralValue(t)), b, n, v);
}
#pragma cccc comptime end
EOF
cat >one.c <<'EOF'
#include "common.h"
typedef struct { int a; } Same;
typedef struct __attribute__((packed)) { char c; int v; } Shape;
struct __attribute__((packed)) Tag { char c; int v; };
int two(unsigned char *b, size_t n);
int tag(unsigned char *b, size_t n);
int main(void) {
    unsigned char b[64];
    Same s = {1}, t = {0};
    Shape p = {2, 3};
    int i = 7, j = 0;
    if (PUT("int", i, b, 64) != 12 || GET("int", b, 12, &j) || j != 7)
        return 4;
    struct Tag g = {4, 5};
    if (tag(b, PUT("struct Tag", g, b, 64)))
        return 5;
    if (PUT("Same", s, b, sizeof b) != 12 || GET("Same", b, 12, &t) || t.a != 1)
        return 1;
    return two(b, PUT("Shape", p, b, sizeof b));
}
EOF
cat >two.c <<'EOF'
#include "common.h"
typedef struct { double x, y; } Same;
typedef struct { char c; int v; } Shape;
int two(unsigned char *b, size_t n) {
    Shape p = {0};
    if (n != 13 || GET("Shape", b, n, &p) || p.c != 2 || p.v != 3)
        return 2;
    Same s = {1, 2}, t = {0};
    if (PUT("Same", s, b, 64) != 24 || GET("Same", b, 24, &t) || t.y != 2)
        return 3;
    return 42;
}
struct Tag { char c; int v; };
int tag(unsigned char *b, size_t n) {
    struct Tag g = {0};
    int i = 8, j = 0;
    if (GET("struct Tag", b, n, &g) || g.c != 4 || g.v != 5)
        return 1;
    return PUT("int", i, b, 64) != 12 || GET("int", b, 12, &j) || j != 8;
}
EOF
expect_exit 42 "$CCCC" run one.c two.c
expect_exit 0 "$CCCC" one.c two.c -o both
expect_exit 42 ./both
expect_exit 0 "$CCCC" -c one.c -o one.o
expect_exit 0 "$CCCC" -c two.c -o two.o
expect_exit 0 "${CC:-cc}" one.o two.o -o objects
expect_exit 42 ./objects
