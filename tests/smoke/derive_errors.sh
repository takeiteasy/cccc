# What the marks of <cccc/derive.h> refuse, and that the message is at the struct.
. "$(dirname "$0")/lib.sh"

# refuses MESSAGE SOURCE
headers='#include <cccc/checked.h>
#include <cccc/derive.h>'
refuses() {
    printf '%s\n#include <stdio.h>\n%s\nint main(void) { return 42; }\n' "$headers" "$2" >refused.c
    expect_exit 1 "$CCCC" run refused.c
    grep -qF -- "$1" err.txt || fail "expected '$1' for: $2
$(cat err.txt)"
}

refuses "@equals needs a struct" '@equals union U { int a; };'
refuses "@equals needs a struct" '@equals enum E { A };'
refuses "@hash needs a struct" '@hash int x;'
refuses "'F' has no members here" '@equals struct F;'
refuses "only supported on file-scope declarations" \
    'void f(void) { @equals struct F { int a; }; }'
refuses "called with 2 arguments" '@equals("app") struct F { int a; };'
refuses "existing definition 'F_equals'" '@equals @equals struct F { int a; };'
refuses "refused.c:4: " '@equals struct F { _Atomic int a; };'
refuses "@equals: 'a' is _Atomic; mark it @equals_skip" \
    '@equals struct F { _Atomic int a; };'
refuses "@equals: 'a' is _Atomic" \
    '@equals struct F { int *_Atomic a @owned(n); int n; };'
refuses "@dump: 'a' is a vector; mark it @dump_skip" \
    'typedef float v4 __attribute__((vector_size(16))); @dump struct F { v4 a; };'
refuses "@hash: 'b' is an array without a length" \
    '@hash struct F { int a; int b[]; };'
refuses "@equals: 'in.u' is a union; mark it @equals_skip" \
    '@equals struct F { struct { union { int a; float b; } u; } in; };'
refuses "'F' has an anonymous union; mark its members @equals_skip" \
    '@equals struct F { union { int a @equals_skip; float b; }; };'
refuses "'a' points to void" '@equals struct F { void *a @owned; };'
refuses "'N' contains itself through a pointer; mark it @equals too" \
    'struct N { struct N *n @owned; }; @equals struct F { struct N *a @owned; };'
refuses "'a' is an array of 'W', which has to be defined before" \
    'struct W; @equals struct F { struct W *a @owned(n); int n; };'
refuses "'a' has two lengths, @owned(n) and @count(m)" \
    '@equals struct F { int *a @owned(n) @array @count(m); int n, m; };'
refuses "the @count of 'a' has to be the name of a member" \
    '@equals struct F { int *a @owned @array @count(n + 1); int n; };'
refuses "'a' is an array and needs a length, @content(n)" \
    '@equals struct F { int *a @content @ntarray; };'
refuses "@equals_skip is for members" '@equals_skip struct F { int a; };'

own='typedef struct { int v; } I; @operator("==") bool same(I a, I b);'
refuses "@hash: 'a' is a 'I', which has its own '==' (same) but no method 'hash'" \
    "$own @hash struct F { I a; };"
refuses "@compare: 'a' is a 'I', which has its own '==' (same) but no '<=>'" \
    "$own @compare struct F { I a; };"
headers='#include <cccc/derive.h>'
refuses "'==' for 'struct I' has to be declared before line 3" \
    'typedef struct { int v; } I; @equals struct F { I a; }; @operator("==") bool same(I a, I b);'

refuses "@compare: 'a' is a pointer, and addresses have no useful order" \
    '@compare struct F { char *a; };'
refuses "@compare: 'a' is _Complex, which has no order" \
    '@compare struct F { double _Complex a; };'
refuses "@compare_desc has no effect" \
    '@compare struct F { int a @equals_skip @compare_desc; };'
refuses "@compare_order needs an integer constant" \
    'int x; @compare struct F { int a @compare_order(x); };'

printf '#include <cccc/derive.h>\n@dump struct F { int a; };\nint main(void) { return 42; }\n' >refused.c
expect_exit 1 "$CCCC" run refused.c
grep -qF "@dump needs #include <stdio.h>" err.txt || fail "@dump without <stdio.h>"

headers='#include <cccc/derive.h>
#include <stdlib.h>
#include <dirent.h>
#include <cccc/methods.h>'
refuses "@clone needs a struct" '@clone union U { int a; };'
refuses "@destroy needs a struct" '@destroy enum E { A };'
refuses "undefined function: F_destroy" \
    '@clone struct F { char *a @owned; }; void f(struct F *x) { F_clone(x, x); }'
refuses "'a' is a FILE *, which 'free' does not close; mark it @free_with(fclose)" \
    '@destroy struct F { FILE *a @owned; };'
refuses "@free_with(closedir)" '@destroy struct F { DIR *a @owned; };'
refuses "'a' is @free_with(fclose), and nothing says how to copy it; mark it @clone_skip" \
    '@lifecycle struct F { FILE *a @owned @free_with(fclose); };'
refuses "'a': @free_with needs @owned" 'struct F { FILE *a @free_with(fclose); };'
refuses "@free_with is for members" 'FILE *a @free_with(fclose);'
refuses "@free_with frees all that the member leads to" \
    'struct F { int *a @owned(n) @free_with(free); int n; };'
refuses "@free_with frees all that the member leads to" \
    'struct F { char *@owned *a @owned @free_with(free); };'
refuses "@free_with needs the name of a function that takes one pointer" \
    'struct F { int *a @owned @free_with(abs); };'
refuses "@free_with needs the name of a function that takes one pointer" \
    'struct F { int *a @owned @free_with(1); };'
refuses "@clone_skip is for members" '@clone_skip struct F { int a; };'
refuses "@clone: 'a' points to void, so its size is not known; mark it @clone_skip" \
    '@lifecycle struct F { void *a @owned; };'
refuses "@destroy: 'a' points to a function" \
    '@destroy struct F { void (*@owned a)(void); };'
refuses "@destroy: 'a' is _Atomic" '@destroy struct F { int *_Atomic a @owned; };'
refuses "@clone: 'b' is an array without a length, which is not copied; mark it @clone_skip" \
    '@lifecycle struct F { int a; int b[]; };'
refuses "'a' leads to a 'O', which ends in an array without a length" \
    'struct O { int n; int v[]; }; @lifecycle struct F { struct O *a @owned; };'
refuses "@clone: 'n' is @clone_skip, but 'a' needs it as its length" \
    '@lifecycle struct F { int *a @owned(n); int n @clone_skip; };'
refuses "'u' is a union that owns something" \
    '@destroy struct F { union { int a; char *b @owned; } u; };'
refuses "'(unnamed)' is a union that owns something" \
    '@destroy struct F { union { int a; char *b @owned; }; };'
refuses "'u' is a union that owns something" \
    '@lifecycle struct F { int k; union { struct { char *b @owned; } s; int a; } u; };'
refuses "@destroy: 'N' contains itself through a pointer; mark it @destroy too" \
    'struct N { struct N *n @owned; }; @destroy struct F { struct N *a @owned; };'
refuses "'a' is an array of 'W', which has to be defined before" \
    'struct W; @destroy struct F { struct W *a @owned(n); int n; };'
refuses "existing definition 'F_destroy'" '@lifecycle @destroy struct F { int a; };'
own='typedef struct { int v; } I;'
refuses "@clone: 'a' is a 'I', which has its own method 'destroy' but no 'clone'" \
    "$own @method(destroy) void i_end(I *i); @lifecycle struct F { I a; };"
refuses "@clone: 'a' is a 'I', which has its own method 'clone' but no 'destroy'" \
    "$own @method(clone) int i_copy(const I *i, I *o); @lifecycle struct F { I a; };"
refuses "whose own 'clone' has to be int i_copy(const I *, I *)" \
    "$own @method(destroy) void i_end(I *i); @method(clone) I i_copy(const I *i);
     @lifecycle struct F { I a; };"
refuses "'destroy' for 'struct I' has to be declared before" \
    "$own @destroy struct F { I a; }; @method(destroy) void i_end(I *i);"

headers='#include <cccc/derive.h>'
refuses "@destroy needs #include <stdlib.h>" '@destroy struct F { char *a @owned; };'
refuses "@clone needs #include <stdlib.h>" '@clone struct F { char *a @owned; };'
refuses "@to_string needs an enum with a name" '@to_string struct F { int a; };'
refuses "@from_string needs an enum with a name" '@from_string int x;'
refuses "@to_string needs an enum with a name" '@to_string enum { A } x;'
refuses "@to_string needs an enum with a name" '@to_string enum { A };'
refuses "only supported on file-scope declarations" \
    'void f(void) { @to_string enum E { A }; }'
refuses "existing definition 'E_to_string'" '@to_string @to_string enum E { A };'
refuses "EnumToString: the type is not an enum" \
    '@comptime void f(void) { EnumToString(GetType("int"), MakeIntLiteral(1)); } f();'
