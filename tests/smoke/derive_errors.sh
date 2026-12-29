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
refuses "@equals: 'a' is _Atomic; mark it @skip(\"equals\")" \
    '@equals struct F { _Atomic int a; };'
refuses "@equals: 'a' is _Atomic" \
    '@equals struct F { int *_Atomic a @owned(n); int n; };'
refuses "@dump: 'a' is a vector; mark it @skip(\"dump\")" \
    'typedef float v4 __attribute__((vector_size(16))); @dump struct F { v4 a; };'
refuses "@hash: 'b' is an array without a length" \
    '@hash struct F { int a; int b[]; };'
refuses "@equals: 'in.u' is a union; mark it @skip(\"equals\")" \
    '@equals struct F { struct { union { int a; float b; } u; } in; };'
refuses "'F' has an anonymous union; mark its members @skip(\"equals\")" \
    '@equals struct F { union { int a @skip("equals"); float b; }; };'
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
refuses "@skip is for members" '@skip struct F { int a; };'
refuses "@skip takes \"equals\", \"dump\"" '@equals struct F { int a @skip("equal"); };'
refuses "@skip takes \"equals\", \"dump\"" 'struct F { int a @skip("dump", 1); };'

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
    '@compare struct F { int a @skip("equals") @compare_desc; };'
refuses "@compare_order needs an integer constant" \
    'int x; @compare struct F { int a @compare_order(x); };'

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
refuses "'a' is @free_with(fclose), and nothing says how to copy it; mark it @skip(\"clone\")" \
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
refuses "@clone: 'a' points to void, so its size is not known; mark it @skip(\"clone\")" \
    '@lifecycle struct F { void *a @owned; };'
refuses "@destroy: 'a' points to a function" \
    '@destroy struct F { void (*@owned a)(void); };'
refuses "@destroy: 'a' is _Atomic" '@destroy struct F { int *_Atomic a @owned; };'
refuses "@clone: 'b' is an array without a length, which is not copied; mark it @skip(\"clone\")" \
    '@lifecycle struct F { int a; int b[]; };'
refuses "'a' leads to a 'O', which ends in an array without a length" \
    'struct O { int n; int v[]; }; @lifecycle struct F { struct O *a @owned; };'
refuses "@clone: 'n' is @skip(\"clone\"), but 'a' needs it as its length" \
    '@lifecycle struct F { int *a @owned(n); int n @skip("clone"); };'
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

headers='#include <cccc/derive/lifecycle.h>'
refuses "@destroy needs #include <stdlib.h>" '@destroy struct F { char *a @owned; };'
refuses "@clone needs #include <stdlib.h>" '@clone struct F { char *a @owned; };'

headers='#include <cccc/derive/validate.h>
#include <cccc/methods.h>'
refuses "'a' takes one @range(min, max)" 'struct F { int a @range(1); };'
refuses "'a' takes one @range(min, max)" \
    'struct F { int a @range(0, 1) @range(0, 2); };'
refuses "'a': @range needs two constants" 'struct F { int n; int a @range(1, n); };'
refuses "'a': @range needs two constants" \
    'struct F { int n; float a @range(1, n); };'
refuses "'a' is a whole number, so its @range takes whole numbers" \
    'struct F { int a @range(0, 1.5); };'
refuses "'a': the @range ends before it starts" 'struct F { int a @range(5, 1); };'
refuses "'a': the @range ends before it starts" \
    'struct F { double a @range(1.5, 0); };'
for member in 'unsigned char a @range(0, 256)' 'signed char a @range(-129, 5)' \
    'unsigned a @range(-1, 5)' 'int a : 4 @range(-3, 8)' \
    'long long a @range(0, 18446744073709551615ull)'; do
    refuses "'a' cannot hold this end of its @range" "struct F { $member; };"
done
refuses "'a': an end of @range takes 64 bits at most" \
    'struct F { __int128 a @range(-5, 18446744073709551615ull); };'
for member in 'bool a' '_Atomic int a' 'struct { int x; } a' 'void *a'; do
    refuses "'a': @range is for numbers and enums" \
        "struct F { $member @range(0, 1); };"
done
refuses "'a': @range is not for text" 'struct F { char a[4] @range(0, 1); };'
refuses "@range is for members" 'int f(int a @range(0, 1));'
refuses "'a' has a @range but nothing says that what it points to" \
    '@validate struct F { int *a @range(0, 1); };'
ranged='typedef struct { int x @range(0, 1); } I;'
for member in 'const int a @range(0, 1)' 'const I a' 'const I *a @content'; do
    refuses "@clamp: 'a' is const; mark it @skip(\"validate\")" \
        "$ranged @clamp struct F { $member; };"
done
refuses "@validate: 'F' has an anonymous union" \
    '@validate struct F { union { int a @range(0, 1); float b; }; };'
refuses "@validate needs a struct" '@validate union F { int a @range(0, 1); };'
refuses "whose own 'validate' (ok) has to return a const char *" \
    'typedef struct { int v; } I; @method(validate) bool ok(const I *i);
     @validate struct F { I a; };'

headers='#include <cccc/derive/accessors.h>'
refuses "@accessors needs a struct or a union" '@accessors enum E { A };'
refuses "'F' has a member 'get_x' already; mark 'x' @skip(\"accessors\")" \
    '@getters struct F { int x, get_x; };'
refuses "'a' is freed, which needs #include <stdlib.h>" \
    '@setters struct F { char *a @owned; };'
refuses "'n' is the length of 'a' and another array; mark one of them" \
    '@setters struct F { int n; int *a @content(n); int *b @content(n); };'
refuses "@accessors: 'a' is a vector; mark it @skip(\"accessors\")" \
    'typedef float v4 __attribute__((vector_size(16))); @accessors struct F { v4 a; };'
headers='#include <cccc/derive/accessors.h>
#include <stdlib.h>'
refuses "'a' is a FILE *, which 'free' does not close; mark it @free_with(fclose)" \
    '@setters struct F { FILE *a @owned; };'
for member in 'const int x' 'int n @skip("accessors"); int *y @content(x); int x' \
    'union { char *x @owned; int y; }' 'struct { char *s @owned; } x' \
    'char *@owned x[2]'; do
    refuses "no such member 'set_x'" \
        "@accessors typedef struct { $member; } F; void f(F *a) { a->set_x(0); }"
done

headers='#include <cccc/derive/flags.h>'
refuses "@bitflags needs an enum with a name" '@bitflags enum { A = 1 };'
refuses "@bitflags needs an enum with a name" '@bitflags struct F { int a; };'
refuses "@bitflags: 'A' is negative" '@bitflags enum E { A = -1 };'
refuses "@bitflags: 'B' has the bit 0x2, which no constant stands for alone" \
    '@bitflags enum E { A = 1, B = 6 };'
