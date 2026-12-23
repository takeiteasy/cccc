# Every way of declaring a checked array is checked: each program here has to
# trap, or be refused, in the VM and natively.
. "$(dirname "$0")/lib.sh"

HEAD='#include <cccc/checked.h>
#include <string.h>
#include <stdlib.h>
static int at(int i) { volatile int v = i; return v; }'

program() {
    printf '%s\n%s\nint main(void) { %s return 42; }\n' "$HEAD" "$2" "$3" >"$1.c"
}

# trap NAME DECLARATIONS BODY
trap_() {
    program "$1" "$2" "$3"
    expect_exit 255 "$CCCC" run "$1.c"
    grep -qi 'checked' err.txt || { cat err.txt >&2; fail "$1: no report"; }
}

# ok NAME DECLARATIONS BODY
ok() {
    program "$1" "$2" "$3"
    expect_exit 42 "$CCCC" run "$1.c"
}

# refuse NAME PATTERN DECLARATIONS BODY
refuse() {
    program "$1" "$3" "$4"
    expect_exit 1 "$CCCC" run "$1.c"
    grep -q "$2" err.txt || { cat err.txt >&2; fail "$1: no '$2'"; }
}

# Each spelling, as a local, global, static, member and parameter.
for spelling in _Checked @array; do
    case $spelling in
        _Checked) decl='int a _Checked[3]' ;;
        @array) decl='int a[3] @array' ;;
    esac
    n=${spelling#[_@]}
    trap_ "local_$n" '' "$decl = {0}; a[at(3)] = 1;"
    trap_ "read_$n" '' "$decl = {0}; return a[at(-1)];"
    trap_ "constant_$n" '' "$decl = {0}; a[3] = 1;"
    trap_ "global_$n" "$decl;" 'a[at(3)] = 1;'
    trap_ "static_$n" '' "static $decl; a[at(3)] = 1;"
    trap_ "member_$n" "struct S { $decl; int after; };" \
        'struct S s = {0}; s.a[at(3)] = 1;'
    trap_ "through_$n" "struct S { $decl; int after; };" \
        'struct S s = {0}, *p = &s; p->a[at(3)] = 1;'
    trap_ "parameter_$n" "void f($decl) { a[at(3)] = 1; }" \
        'int b[8] = {0}; f(b);'
    trap_ "decay_$n" '' "$decl = {0}; int *p = a; p[at(3)] = 1;"
    trap_ "passed_$n" 'void f(int *p @array @count(4)) { p[0] = 1; }' \
        "$decl = {0}; f(a);"
done

trap_ typedef 'typedef int T[3] @array;' 'T a = {0}; a[at(3)] = 1;'
trap_ typedef_checked 'typedef int T _Checked[3];' 'T a = {0}; a[at(3)] = 1;'
trap_ typedef_global 'typedef int T[3] @array; T a;' 'a[at(3)] = 1;'
trap_ typedef_member 'typedef int T[3] @array; struct S { T a; int b; };' \
    'struct S s = {0}; s.a[at(3)] = 1;'
trap_ typedef_parameter 'typedef int T[3] @array; void f(T a) { a[at(3)] = 1; }' \
    'int b[8] = {0}; f(b);'
trap_ specifier '' '@array int a[3] = {0}; a[at(3)] = 1;'
trap_ specifier_global '@array int a[3];' 'a[at(3)] = 1;'
trap_ inferred '' 'int a[] @array = {1, 2, 3}; a[at(3)] = 1;'
trap_ inferred_global 'int a[] @array = {1, 2, 3};' 'a[at(3)] = 1;'
trap_ inferred_checked '' 'char a _Checked[] = "ab"; a[at(3)] = 1;'
trap_ redeclared 'extern int a[3] @array; int a[3];' 'a[at(3)] = 1;'
trap_ redeclared_late 'int a[3]; extern int a[3] @array;' 'a[at(3)] = 1;'
trap_ definition_first \
    'void f(int a[3] @array); void f(int *a) { a[at(3)] = 1; }' \
    'int b[8] = {0}; f(b);'
trap_ parameter_named 'void f(int n, int a[n] @array) { a[at(n)] = 1; }' \
    'int b[8] = {0}; f(3, b);'
trap_ parameter_count 'void f(int a[] @array @count(3)) { a[at(3)] = 1; }' \
    'int b[8] = {0}; f(b);'
trap_ argument_short 'void f(int a[4] @array) { a[0] = 1; }' \
    'int b[3] @array = {0}; f(b);'
trap_ argument_plain 'void f(int a[4] @array) { a[0] = 1; }' \
    'int b[3] = {0}; f(b);'

# Rows.
M='int m[2][4] @array = {0};'
trap_ row_outer '' "$M m[at(2)][0] = 1;"
trap_ row_inner '' "$M m[0][at(4)] = 1;"
trap_ row_constant '' "$M m[2][0] = 1;"
trap_ row_constant_inner '' "$M m[0][4] = 1;"
trap_ row_pointer '' "$M int *r = m[1]; r[at(4)] = 1;"
trap_ row_of_outer '' "$M int *r = m[at(2)]; r[0] = 1;"
trap_ row_passed 'void f(int *p @array @count(5)) { p[0] = 1; }' "$M f(m[0]);"
trap_ three '' 'int c[2][2][2] @array = {0}; c[0][at(2)][0] = 1;'
trap_ three_outer '' 'int c[2][2][2] @array = {0}; c[at(2)][0][0] = 1;'
trap_ row_parameter 'void f(int a[2][4] @array) { a[at(2)][0] = 1; }' \
    'int b[4][4] = {0}; f(b);'
trap_ row_typedef 'typedef int R[4] @array;' 'R m[2] = {0}; m[0][at(4)] = 1;'
trap_ row_member 'struct S { int m[2][4] @array; int after; };' \
    'struct S s = {0}; s.m[at(2)][0] = 1;'
ok row_end '' "$M int *end = m[2]; int *other = &m[2][0]; (void)end; (void)other;"
ok row_effects '' "$M int i = 0; m[i++][1] = 3; if (i != 1 || m[0][1] != 3) return 1;"
ok row_memset '' "$M memset(m[0], 0, sizeof m); memset(m, 0, sizeof m);"

# Variable length.
trap_ vla '' 'int n = at(3); int a _Checked[n]; n = 9; a[at(3)] = 1;'
trap_ vla_decay '' 'int n = at(3); int a _Checked[n]; int *p = a; p[at(3)] = 1;'
trap_ vla_row '' 'int n = at(3); int a[2][n] @array; a[1][at(3)] = 1;'
trap_ vla_rows '' 'int n = at(2); int a[n][3] @array; a[at(2)][0] = 1;'
trap_ vla_parameter 'void f(int n, int a[n] @array) { a[at(3)] = 1; }' \
    'int b[8] = {0}; f(3, b);'

# Variable-length rows: a parameter's, then a local's.
rows() { # DECLARATION BODY
    trap_ "$1" "static void f(int n, $2) { $3 }" 'int m[2][8] = {0}; f(at(8), m);'
}
rows vla_param_over 'int m[2][n] @array' 'm[0][at(8)] = 1;'
rows vla_count_over 'int (* @array @count(2) r)[n]' 'r[0][at(8)] = 1;'
rows vla_count_rows 'int (* @array @count(2) r)[n]' 'r[at(2)][0] = 1;'
rows vla_count_grown 'int (* @array @count(2) r)[n]' 'n = 100; r[0][at(8)] = 1;'
rows vla_single_over 'int (* @single p)[n]' '(*p)[at(8)] = 1;'
rows vla_bounds_over 'int (* @array @bounds(r, r + 3 - 1) r)[n]' 'r[at(2)][0] = 1;'
rows vla_bounds_grown 'int (* @array @bounds(r, r + 2) r)[n]' 'n = 100; r[at(2)][0] = 1;'
rows vla_plain_over 'int m[2][n] @array' 'int (*r)[n] = m; r[1][at(8)] = 1;'
rows vla_step_over 'int (* @array @count(2) r)[n]' 'r++; (*r)[at(8)] = 1;'
rows vla_block_over 'int (* @array @count(2) r)[n]' \
    'void (^b)(void) = ^{ r[0][at(8)] = 1; }; b();'
rows vla_row_passed 'int (* @array @count(2) r)[n]' \
    'memset(r[1], 0, at(n + 1) * sizeof(int));'
trap_ vla_local_over '' 'int n = at(8); int m[2][n] @array; n = 100; m[1][at(8)] = 1;'
trap_ vla_local_bounds '' \
    'int n = at(8); int m[3][n]; int (* @array @bounds(r, r + 2) r)[n] = m; r[at(2)][0] = 1;'
ok vla_local_bounds_in '' \
    'int n = at(8); int m[2][n]; int (* @array @bounds(r, r + 2) r)[n] = m; r[at(1)][7] = 1;'
C='static void f(int n, int (* @array @count(2) r)[n]) {}'
trap_ vla_nt_over 'static void f(int n, char s[2][n] @ntarray) { s[1][at(n - 1)] = 120; }' \
    'char m[2][8] = {0}; f(at(8), m);'
trap_ vla_nt_local '' 'int n = at(8); char s[2][n] @ntarray; s[1][at(n - 1)] = 120;'
ok vla_nt_in '' 'int n = at(8); char s[2][n] @ntarray; s[1][at(n - 2)] = 120;'
trap_ vla_star_redeclared \
    'static void f(int n, int (* @array @count(2) r)[*]);
static void f(int n, int (*r)[n]) { r[0][at(n)] = 1; }' \
    'int m[2][8]; f(at(8), m);'
trap_ vla_called_length \
    'static int len(void) { return 8; }
static void f(int (* @array @count(2) r)[len()]) { r[at(2)][0] = 1; }' \
    'int m[4][8]; f(m);'
trap_ vla_caller_long "$C" \
    'int m[2][8]; int (* @array @count(2) p)[8] = m; f(at(9), p);'
trap_ vla_caller_few "$C" \
    'int m[2][8]; int (* @array @count(1) p)[8] = m; f(at(8), p);'
ok vla_caller_in "$C" 'int m[2][8]; int (* @array @count(2) p)[8] = m; f(at(8), p);'
B='static void f(int n, int (* @array @bounds(r, r + 2) r)[n]) { r[1][n - 1] = 1; }'
trap_ vla_caller_bounds "$B" \
    'int m[2][8]; int (* @array @count(2) p)[8] = m; f(at(9), p);'
ok vla_caller_flat "$B" \
    'int m[16] = {0}; int * @array @count(16) p = m; f(at(8), (void *)p);'
refuse vla_nt_rows 'must be scalars' \
    'void f(int n, char (* @ntarray @count(2) r)[n]) {}' ''
ok vla_typedef_rows '' \
    'int n = at(8); typedef int R[n]; int m[2][8]; R * @array @count(2) r = m; r[1][7] = 1;'
trap_ vla_typedef_over '' \
    'int n = at(8); typedef int R[n]; int m[2][8]; R * @array @count(2) r = m; r[0][at(8)] = 1;'

# A plain variable-length array has the size its declaration ran with.
S='static void sink(int *p @array @count(k), int k) { p[k - 1] = 1; }'
trap_ plain_vla_passed "$S" 'int n = at(2); int b[n]; sink(b, 8);'
trap_ plain_vla_grown "$S" 'int n = at(2); int b[n]; n = 8; sink(b, 8);'
trap_ plain_vla_address "$S" 'int n = at(2); int b[n]; sink((int *)&b, 3);'
trap_ plain_vla_stored '' 'int n = at(2); int b[n]; int *p @array @count(3) = b;'
trap_ plain_vla_copied "$S" 'int n = at(2); int b[n]; int *q = b; sink(q, 3);'
trap_ plain_vla_block "$S" 'int n = at(2); int b[n]; void (^f)(void) = ^{ sink(b, 3); }; f();'
trap_ plain_vla_memset '' 'int n = at(8); int b[n]; memset(b, 0, at(99));'
trap_ plain_vla_string '' 'int n = at(4); char s[n]; strcpy(s, "abcdef");'
trap_ plain_vla_row "$S" 'int n = at(8); int m[2][n]; sink(m[1], 9);'
trap_ plain_vla_rows '' 'int n = at(8); int m[2][n]; memset(m, 0, at(65));'
trap_ plain_vla_element 'struct S { char s[4]; };' \
    'int n = at(4); struct S a[n]; strcpy(a[2].s, "abcdef");'
ok plain_vla_in "$S" 'int n = at(8); int b[n]; sink(b, 8); memset(b, 0, sizeof b);
    int m[2][n]; sink(m[1], 8); memset(m[0], 0, sizeof m); memset(m, 0, sizeof m);'
ok plain_vla_variadic '#include <stdio.h>' \
    'int n = at(8); char d[n], s[n]; strcpy(s, "abc"); snprintf(d, n, "%s", s);
     if (d[2] != 99) return 1;'
ok plain_vla_initialized '' \
    'int n = at(8); int m[2][n];
     int (* @array @count(2) const r)[n] = m; r[1][7] = 1;
     int (* @array @count(2) a)[n] = m, (* @array @count(2) b)[n] = a;
     int t = 0;
     for (int (* @array @count(2) p)[n] = m; t < 1; t++) t += p[1][7] - 1;
     void in(void) { b[1][7] += 1; }
     in();
     if (b[1][7] != 2) return 1;'
ok plain_vla_loop "$S" \
    'for (int n = 1; n < 9; n++) { int b[n]; sink(b, n); memset(b, 0, sizeof b); }'
ok plain_vla_unchecked '' \
    'int n = at(2); int b[n]; int *q = b; b[at(1)] = 1; q[at(1)] = 1;'

# Terminators.
trap_ nt_write '' 'char s _Nt_checked[3] = "ab"; s[at(2)] = 1;'
trap_ nt_past '' 'char s[3] @ntarray = "ab"; return s[at(3)];'
trap_ nt_constant '' 'char s[3] @ntarray = "ab"; s[2] = 1;'
trap_ nt_row '' 'char s _Nt_checked[2][3] = {"ab", "cd"}; s[at(1)][2] = 1;'
trap_ nt_row_outer '' 'char s _Nt_checked[2][3] = {0}; s[at(2)][0] = 1;'
trap_ nt_row_typedef 'typedef char Str _Nt_checked[3];' \
    'Str s _Checked[2] = {0}; s[1][at(2)] = 1;'
trap_ nt_member 'struct S { char s[3] @ntarray; char after; };' \
    'struct S v = {0}; v.s[at(2)] = 1;'
trap_ nt_memset '' 'char s[3] @ntarray = "ab"; memset(s, 1, sizeof s);'
trap_ nt_memset_long '' 'char s[3] @ntarray = "ab"; memset(s, 0, 4);'
trap_ nt_memcpy '' 'char s[3] @ntarray = "ab"; memcpy(s, "abc", 3);'
trap_ nt_parameter 'void f(char s[3] @ntarray) { s[at(2)] = 1; }' 'char b[8] = {0}; f(b);'
ok nt_read '' 'char s _Nt_checked[3] = "ab"; if (s[at(2)]) return 1; s[2] = 0;'
ok nt_zero '' 'char s[8] @ntarray = "ab"; memset(s, 0, sizeof s);'
ok nt_list '' 'char s _Nt_checked[3] = {1, 2}; if (s[1] != 2) return 1;'

# Pointers held in an array.
P='int x; int two[2];'
trap_ element_index '' "$P int * @single p _Checked[2] = {&x, &x}; *p[at(2)] = 1;"
refuse element_arithmetic 'on a .*single.. pointer' '' \
    "$P int * @single p _Checked[2] = {&x, &x}; p[0][at(1)] = 1;"
trap_ element_count '' \
    "$P int * @array @count(2) p[2] @array = {two, two}; p[1][at(2)] = 1;"
trap_ element_store '' \
    "$P int * @array @count(3) p[2] @array = {0}; p[at(0)] = two;"
trap_ element_member 'struct S { int * @array @count(n) d[2] @array; int n; };' \
    'int two[2]; struct S s = {{two, two}, 2}; s.d[1][at(2)] = 1;'
trap_ element_static 'int two[2]; int * @array @count(2) p[2] @array = {two, two};' \
    'p[at(0)][at(2)] = 1;'

# Flexible array members.
F='struct F { int n; int d _Checked[] [[cccc::count(n)]]; };
struct F *make(int n) { struct F *f = calloc(1, sizeof *f + 8 * sizeof(int)); f->n = n; return f; }'
trap_ flexible "$F" 'struct F *f = make(3); f->d[at(3)] = 1;'
trap_ flexible_decay "$F" 'struct F *f = make(3); int *p = f->d; p[at(3)] = 1;'
ok flexible_inside "$F" 'struct F *f = make(3); f->d[at(2)] = 1;'

refuse single_array 'needs a pointer' '' 'int a[3] @single;'
refuse array_count 'bounded by its length' '' 'int a[3] @array @count(2);'
refuse row_count 'bounded by its length' '' 'int (*r)[4] @array @count(2) = 0;'
refuse row_count_member 'bounded by its length' \
    'struct S { int (*m)[4] @array @count(2); };' ''
refuse row_count_param 'bounded by its length' \
    'void f(int (*p)[4] @array @count(2));' ''
refuse literal "'array' is not valid here" '' 'int *p = (int _Checked[2]){1, 2};'
refuse size_of "'ntarray' is not valid here" '' 'return sizeof(char[2] @ntarray);'
refuse flexible_bare 'needs bounds' 'struct F { int n; int d _Checked[]; };' ''
refuse nt_empty 'room for its terminator' '' 'char s _Nt_checked[0];'
refuse nt_struct 'must be scalars' 'struct S { int a; };' 'struct S s _Nt_checked[2];'
refuse fill_string 'fills the terminator' '' 'char s _Nt_checked[3] = "abc";'
refuse fill_list 'fills the terminator' '' 'int s[2] @ntarray = {1, 2};'
refuse fill_row 'fills the terminator' '' 'char s _Nt_checked[2][3] = {"ab", "cde"};'
refuse fill_global 'fills the terminator' 'char s _Nt_checked[3] = "abc";' ''
refuse fill_static 'fills the terminator' '' 'static char s _Nt_checked[3] = "abc";'
refuse fill_member 'fills the terminator' \
    'struct S { char s[3] @ntarray; }; struct S g = {"abc"};' ''
refuse effects 'side effects' 'void f(int n, int a[n++] @array);' ''

# Through a pointer to arrays. Each trap has a twin that must run.
R="$M int (*r)[4] = m;"
trap_ to_row '' "$R r[0][at(4)] = 1;"
ok to_row_in '' "$R r[1][at(3)] = 1;"
trap_ to_row_passed 'void f(int *p @array @count(8)) {}' "$R f(r[0]);"
ok to_row_passed_in 'void f(int *p @array @count(4)) {}' "$R f(r[0]); f(r[1]);"
trap_ to_row_star '' "$R int *q = *r; q[at(4)] = 1;"
trap_ to_row_zeroed '' "$R memset(r[0], 0, sizeof m + 1);"
ok to_row_zeroed_in '' "$R memset(r[0], 0, sizeof m);"
trap_ to_whole '' 'int a[3] @array = {0}; int *q = (int *)&a; q[at(3)] = 1;'
trap_ to_member 'struct S { int a[3] @array; int k; };' \
    'struct S s = {0}; int (*p)[3] = &s.a; (*p)[at(3)] = 1;'
ok to_member_in 'struct S { int a[3] @array; int k; };' \
    'struct S s = {0}; int (*p)[3] = &s.a; (*p)[at(2)] = 1;'
trap_ to_whole_nt '' 'char s[8] @ntarray = {0}; char (*p)[8] = &s; (*p)[at(7)] = 120;'
ok to_whole_nt_zeroed '' 'char s[8] @ntarray = {0}; memset(&s, 0, sizeof s);'
ok to_whole_nt_passed 'void f(char (* @single p)[8]) { (*p)[0] = 1; }' \
    'char s[8] @ntarray = {0}; f(&s);'
trap_ to_whole_nt_copied '' \
    'char b[8] = {1}; char s[8] @ntarray = {0}; memcpy(&s, b, 8);'
ok to_nt_rows_replaced '' 'char s[2][8] @ntarray = {0}; char t[2][8] = {0};
    char (*r)[8] = s; r = t; r[0][at(7)] = 1;'
ok to_plain_replaced '' "$R int x[2][4] = {0}; r = x; r[0][at(6)] = 1;"
trap_ to_vla_row '' 'int n = at(4); int v[2][n] @array; int (*r)[n] = v; r[0][at(4)] = 1;'
T='int c[2][3][4] @array = {0}; int (*r)[3][4] = c;'
trap_ to_middle '' "$T r[0][at(3)][0] = 1;"
trap_ to_middle_copied '' "$T int (*q)[4] = r[0]; q[at(3)][0] = 1;"
ok to_three_in '' "$T r[at(1)][at(2)][at(3)] = 1; int (*q)[4] = r[1]; q[2][3] = 1;"
trap_ to_reshaped '' 'int a[8] @array = {0}; int (*r)[4] = (int (*)[4])a; r[0][at(4)] = 1;'
trap_ to_reshaped_wide '' \
    'int a[8] @array = {0}; int (*r)[16] = (int (*)[16])a; r[0][at(10)] = 1;'
D="$M int (* @array @count(2) r)[4] = m;"
trap_ rows_declared '' "$D r[0][at(4)] = 1;"
trap_ rows_declared_outer '' "$D r[at(2)][0] = 1;"
ok rows_declared_in '' "$D r[at(1)][at(3)] = 1;"
trap_ rows_bytes '' "$M int (* @array @byte_count(20) r)[4] = m; r[1][at(3)] = 1;"
trap_ rows_parameter 'void f(int (* @array @count(2) r)[4]) { r[0][at(4)] = 1; }' \
    'int x[2][4] = {0}; f(x);'
trap_ rows_single '' \
    'int a[3] @array = {0}; int (* @single p)[3] = &a; (*p)[at(3)] = 1;'
trap_ rows_nt_parameter \
    'void f(char s[2][8] @ntarray) { char (*r)[8] = s; r[0][at(7)] = 120; }' \
    'char s[2][8] @ntarray = {0}; f(s);'

trap_ to_nt_row_copied '' \
    'char s[2][8] @ntarray = {0}; char (*r)[8] = s; char *q = r[0]; q[at(7)] = 120;'
ok to_nt_row_copied_zero '' 'char s[2][8] @ntarray = {0}; char (*r)[8] = s;
    char *q = r[0]; q[at(7)] = 0; q[at(6)] = 120;'
trap_ to_nt_row_memcpy '' \
    'char s[2][4] @ntarray = {0}; char (*r)[4] = s; memcpy(r[0], "abcdefg", 8);'
ok to_nt_row_cleared '' \
    'char s[2][4] @ntarray = {0}; char (*r)[4] = s; memset(r[0], 0, sizeof s);'

trap_ local_struct_member 'static int two[2];' \
    'struct { int *d @array @count(n); int n; } v = {two, 2}; v.d[at(2)] = 1;'

trap_ rows_null '' 'int (* @single p)[3] = 0; (*p)[at(1)] = 1;'
trap_ rows_null_counted '' 'int (* @array @count(2) p)[3] = 0; p[0][at(1)] = 1;'
B='int x[2][4] = {0}; int (*lo)[4] = x, (*hi)[4] = x + 2;
    int (* @array @bounds(hi, lo) r)[4] = x;'
trap_ rows_reversed '' "$B r[0][at(0)] = 1;"
trap_ rows_reversed_copy '' "$B int *q = r[0]; q[at(0)] = 1;"
trap_ to_replaced_raw '' \
    "int x[2][4] = {0}; $R r = x; memset(r[0], 0, sizeof x + at(4));"
trap_ rows_nt_spelled_copy '' 'char s[2][8] @ntarray = {0};
    char (* @array @count(2) r) _Nt_checked[8] = s;
    char (*q)[8] = r; q[0][at(7)] = 120;'

OVER='int x[2][4] = {0}; int (* @array @count(2) r)[4] = x;'
SINK='static void g(int *p) { (void)p; }'
trap_ row_past_far "$SINK" "$OVER g(r[at(5)]);"
trap_ row_past_elem '' "$OVER r[at(2)][0] = 1;"
N='static int k = 5; static int next(void) { return k++; }'
for use in 'int *q = r[next()];' 'int *q; q = r[next()];' \
    'int *q = at(1) ? r[next()] : 0;'; do
    trap_ "row_far_used" "$N" "$OVER $use"
done
trap_ row_far_nested "$SINK" \
    'int x[2][3][4] = {0}; int (* @array @count(2) r)[3][4] = x; g(r[at(5)][0]);'
trap_ vla_rows_past \
    'static void f(int n, int (* @array @count(2) r)[n]) { r[at(2)][0] = 1; }' \
    'int x[2][4] = {0}; f(at(4), x);'
cat >once.c <<'END'
#include <cccc/checked.h>
static int k;
static int next(void) { return k++; }
static int got(int *p) { return p[0]; }
static void vla(int n, int m[2][n] @array, int (* @array @count(2) r)[n],
                int (* @single p)[n]) {
    m[0][5] = 1;
    r[0][6] = 2;
    (*p)[7] = 3;
}
int main(void) {
    int m[3][4] @array = {0};
    int c[3][3][4] @array = {0};
    int (*r)[4] = m;
    r[next()][next()] = 7;
    if (k != 2 || m[0][1] != 7)
        return 1;
    int (*t)[3][4] = c;
    k = 0;
    t[next()][next()][next()] = 8;
    if (k != 3 || c[0][1][2] != 8)
        return 2;
    int *q = *r++;
    if (q[1] != 7 || r != m + 1)
        return 3;
    k = 0;
    r = m;
    if (got(r[next()]) != 0 || k != 1)
        return 4;
    r[next() - 1][next() - 1] += 7;
    if (k != 3 || m[0][1] != 14)
        return 5;
    int x[2][8] = {0};
    vla(8, x, x, x);
    return x[0][5] + x[0][6] + x[0][7] == 6 ? 42 : 6;
}
END
expect_exit 42 "$CCCC" run once.c
expect_exit 0 "$CCCC" once.c -o once
expect_exit 42 ./once

for name in plain_vla_in plain_vla_loop; do
    expect_exit 0 "$CCCC" "$name.c" -o "$name.out"
    expect_exit 42 "./$name.out"
done
for name in plain_vla_passed plain_vla_memset plain_vla_row vla_param_over vla_count_rows vla_bounds_grown vla_caller_long; do
    expect_exit 0 "$CCCC" "$name.c" -o "$name.out"
    expect_exit 255 "./$name.out"
done
for name in vla_caller_in vla_caller_flat vla_typedef_rows vla_local_bounds_in \
    plain_vla_variadic plain_vla_initialized; do
    expect_exit 0 "$CCCC" "$name.c" -o "$name.out"
    expect_exit 42 "./$name.out"
done
for name in to_row to_whole_nt to_reshaped_wide rows_bytes to_vla_row; do
    expect_exit 0 "$CCCC" "$name.c" -o "$name.out"
    expect_exit 255 "./$name.out"
done
for name in to_row_in to_row_zeroed_in to_whole_nt_passed to_three_in rows_declared_in; do
    expect_exit 0 "$CCCC" "$name.c" -o "$name.out"
    expect_exit 42 "./$name.out"
done

# Each in-range twin reads back what it wrote, in the VM and natively.
# both NAME DECLARATIONS BODY
both() {
    ok "$1" "$2" "$3"
    expect_exit 0 "$CCCC" "$1.c" -o "$1.out"
    expect_exit 42 "./$1.out"
}

both in_local '' 'int a _Checked[3] = {0}; a[at(2)] = 5; if (a[at(2)] != 5 || a[1]) return 1;'
both in_rows '' "$M m[at(1)][at(3)] = 5; if (m[at(1)][at(3)] != 5 || m[1][2]) return 1;"
both in_three '' 'int c[2][2][2] @array = {0}; c[at(1)][at(1)][at(1)] = 5;
    if (c[at(1)][at(1)][at(1)] != 5 || c[1][1][0]) return 1;'
both in_vla_rows '' 'int n = at(2); int a[n][3] @array; a[at(1)][at(2)] = 5; if (a[1][2] != 5) return 1;'
both in_row_member 'struct S { int m[2][4] @array; int after; }; struct S g; int calls;
struct S *get(void) { calls++; return &g; }' \
    'get()->m[at(1)][at(2)] = 5; if (calls != 1 || g.m[1][2] != 5) return 1;'
both in_row_parameter 'void f(int a[2][4] @array) { a[at(1)][at(3)] = 5; }' \
    'int b[2][4] = {0}; f(b); if (b[1][3] != 5) return 1;'
both in_nt_parameter 'void f(char s _Nt_checked[2][3]) { s[at(1)][0] = 120; }' \
    'char b[2][3] = {0}; f(b); if (b[1][0] != 120) return 1;'
both in_parameter 'void f(int n, int a[n] @array) { a[at(2)] = 5; }' \
    'int b[3] = {0}; f(3, b); if (b[2] != 5) return 1;'
both in_element 'int two[2];' \
    'int * @array @count(2) p[2] @array = {two, two}; p[at(1)][at(1)] = 5; if (two[1] != 5) return 1;'
both in_element_store '' 'int two[2]; int * @array @count(2) p[2] @array = {0};
    p[at(1)] = two; p[at(1)][at(1)] = 5; if (two[1] != 5) return 1;'
both in_element_counts 'struct S { int * @array @count(n) d[2] @array; int n; };' \
    'int two[2]; int eight[8]; struct S s = {{eight, eight}, 8};
     s.d[0] = two; s.d[1] = two; s.n = 2; s.d[at(1)][at(1)] = 5; if (two[1] != 5) return 1;'
both in_flexible "$F" 'struct F *f = make(3); f->d[at(2)] = 5; if (f->d[2] != 5) return 1;'
both in_row_typedef 'typedef int R[4] @array;' \
    'R m[2] @array = {0}; R *p = m; p[at(1)][at(3)] = 5; if (m[1][3] != 5) return 1;'
both in_row_pointer '' "$M int (*r)[4] = m; r[at(1)][at(3)] = 5; if (m[1][3] != 5) return 1;"

E='extern int e[] @array; static int get(int i) { return e[i]; } int e[4];'
trap_ extern_later "$E" 'return get(at(4));'
both in_extern_later "$E" 'if (get(at(3))) return 1;'
trap_ plain_of_checked '' 'int two[2]; int * @array @count(2) p[2] = {two, two}; p[0][at(2)] = 1;'
trap_ plain_of_checked_store '' 'int two[2]; int * @array @count(3) p[2]; p[at(0)] = two;'
trap_ typedef_row_pointer 'typedef int R[4] @array;' \
    'R m[2] @array = {0}; R *p = m; p[at(2)][0] = 1;'
trap_ row_pointer_whole '' "$M int (*r)[4] = m; r[0][at(8)] = 1;"
trap_ nt_member_memcpy 'struct S { char s[4] @ntarray; int x; };' \
    'struct S v = {0}; memcpy(v.s, "abcd", 4);'
N='struct V { char s[4] @ntarray; int x; };'
both nt_row_zero '' 'char s[2][8] @ntarray = {0}; memset(s[0], 0, sizeof s);'
both nt_row_read '' 'char s[2][8] @ntarray = {0}, d[16]; memcpy(d, s[0], sizeof s); if (d[at(15)]) return 1;'
both nt_member_read "$N" 'struct V v = {0}, w; memcpy(&w, v.s, sizeof v); if (w.x) return 1;'
trap_ nt_row_memcpy '' 'char s[2][4] @ntarray = {0}; memcpy(s[0], "abcdefg", 8);'
trap_ element_member_array 'struct T { int a[3] @array; };' \
    'struct T s[2] @array = {0}; s[at(2)].a[at(0)] = 1;'
trap_ element_member_plain 'struct T { int a[3]; };' \
    'struct T s[2] @array = {0}; s[at(2)].a[at(0)] = 1;'
trap_ nt_parameter_outer 'void f(char s _Nt_checked[2][3]) { s[at(2)][0] = 0; }' \
    'char b[4][3] = {0}; f(b);'
trap_ nt_parameter_inner 'void f(char s _Nt_checked[2][3]) { s[at(1)][at(2)] = 120; }' \
    'char b[4][3] = {0}; f(b);'
refuse fill_local_member 'fills the terminator' 'struct S { char s[3] @ntarray; };' \
    'struct S v = {"abc"};'
source='#include <cccc/checked.h>
int main(void) { char l _Nt_checked[3] = "abc"; return 42; }'
printf '%s\n' "$source" >off.c
expect_exit 42 "$CCCC" run --plugin-opt=checked=off off.c

# Natively as in the VM.
for name in local_Checked row_outer nt_row element_store flexible; do
    expect_exit 0 "$CCCC" "$name.c" -o "$name.out"
    expect_exit 255 "./$name.out"
done
