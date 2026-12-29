# What @text, @json and the marks of enums refuse.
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

refuses "@from_string needs a struct" '@from_string int x;'
refuses "@to_string needs a struct" '@text int x;'
refuses "@to_string needs an enum with a name" '@to_string enum { A } x;'
refuses "@to_string needs an enum with a name" '@to_string enum { A };'
refuses "only supported on file-scope declarations" \
    'void f(void) { @to_string enum E { A }; }'
refuses "existing definition 'E_to_string'" '@to_string @to_string enum E { A };'
refuses "EnumToString: the type is not an enum" \
    '@comptime void f(void) { EnumToString(GetType("int"), MakeIntLiteral(1)); } f();'

refuses "@to_json needs a struct" '@json enum E { A };'
refuses "@from_json: 's' is @content, and nothing would free what is read; make it @owned" \
    '@json struct F { char *s @content; };'
refuses "@from_string: 'a[]' is @content" '@text struct F { char *@content a[2]; };'
refuses "@to_json: 'p' is a pointer without @owned or @content; mark it @json_skip" \
    '@json struct F { int *p; };'
refuses "@from_string: 'p' is a pointer without @owned; mark it @dump_skip" \
    '@text struct F { int *p; };'
refuses "@from_json: 'f' is @free_with, and is read with malloc" \
    '@from_json @destroy struct F { FILE *f @owned @free_with(fclose); };'
refuses "@from_json: 'p' points to void" '@from_json struct F { void *p @owned; };'
refuses "@from_json: 'f' is an open file" '@from_json struct F { FILE *f @owned; };'
refuses "'s' is @owned, so its default can only be NULL" \
    '@json @destroy struct F { char *s @owned = "x"; };'
refuses "'i' owns something, so its default cannot be used" \
    '@json @destroy struct I { char *s @owned; };
     @json @destroy struct F { struct I i @default({0}); };'
refuses "@from_json: 'u' is a union" '@from_json struct F { union { int a; } u; };'
refuses "@to_json: 'z' is _Complex" '@json struct F { double _Complex z; };'
refuses "@from_json: 'z' is _Complex" '@from_json struct F { double _Complex z; };'
refuses "@to_json: 'z' is an integer of more than 64 bits" \
    '@json struct F { __int128 z; };'
refuses "@from_json: 'z' is an integer of more than 64 bits" \
    '@from_json struct F { __int128 z; };'
refuses "@from_json: 'a' is a const bit-field" \
    '@from_json struct F { const int a : 3; };'
refuses "@to_json: 'a' and 'b' have the same key, \"b\"" \
    '@json struct F { int a @json_name("b"); int b; };'
refuses "@json_name needs a string that is not empty" \
    '@json struct F { int a @json_name(""); };'
refuses "@json_name needs a string that is not empty" \
    '@json struct F { int a @json_name(1); };'
refuses "'a' is @json_skip, so @json_name has no effect" \
    '@json struct F { int a @json_name("x") @json_skip; };'
refuses "@json_skip is for members" '@json_skip struct F { int a; };'
refuses "'n' is the length of both 'a' and 'b'; mark one of them @json_skip" \
    '@json @destroy struct F { int n, *a @owned(n), *b @owned(n); };'
refuses "'a' is an array of 'W', which has to be defined before" \
    'struct W; @from_json struct F { int n; struct W *a @owned(n); };'
refuses "undefined function: F_destroy" \
    '@from_json struct F { char *a @owned; }; void f(struct F *x) { F_from_json("", x); }'
refuses "undefined variable 'later'" \
    '@json struct F { int a = later; }; int later;'
own='typedef struct { int v; } I;'
write='@method(to_json) size_t i_write(const I *i, char *b, size_t n);'
refuses "@from_json: 'a' is a 'I', which has its own 'to_json' but no 'from_json' to match it" \
    "$own $write @json struct F { I a; };"
refuses "whose own 'from_json' has to be long i_read(const char *, I *)" \
    "$own $write @static_method(I, from_json) long i_read(I *i, const char *s);
     @json struct F { I a; };"
refuses "whose own 'to_json' has to be size_t i_write(const I *, char *, size_t)" \
    "$own @method(to_json) int i_write(const I *i, FILE *f); @to_json struct F { I a; };"
refuses "@to_string: 'a' is a 'I', which has its own 'dump' but no 'to_string' to match it" \
    "$own @method(dump) void i_dump(const I *i, FILE *f); @to_string struct F { I a; };"
refuses "@dump: 'a' is a 'I', which has its own 'to_string' but no 'dump' to match it" \
    "$own @method(to_string) size_t i_write(const I *i, char *b, size_t n);
     @dump struct F { I a; };"
refuses "'from_json' for 'struct I' has to be declared before" \
    "$own @from_json struct F { I a; }; @static_method(I, from_json) long r(const char *s, I *i);"
