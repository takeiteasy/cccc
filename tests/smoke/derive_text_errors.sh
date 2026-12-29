# What @text and the marks of enums refuse.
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

refuses "@from_string: 'a[]' is @content" '@text struct F { char *@content a[2]; };'
refuses "@from_string: 'p' is a pointer without @owned; mark it @dump_skip" \
    '@text struct F { int *p; };'
own='typedef struct { int v; } I;'
refuses "@to_string: 'a' is a 'I', which has its own 'dump' but no 'to_string' to match it" \
    "$own @method(dump) void i_dump(const I *i, FILE *f); @to_string struct F { I a; };"
refuses "@dump: 'a' is a 'I', which has its own 'to_string' but no 'dump' to match it" \
    "$own @method(to_string) size_t i_write(const I *i, char *b, size_t n);
     @dump struct F { I a; };"
