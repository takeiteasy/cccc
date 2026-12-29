# What @serialize and @deserialize refuse.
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
