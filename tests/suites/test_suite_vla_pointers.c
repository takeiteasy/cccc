// CCCC_FLAGS: --testing

// Suite: pointers to arrays with runtime sizes, and such arrays in blocks.

#include <cccc/testing.h>
#pragma cccc suite begin "vla_pointers"

static int assigned_later(int n, int m) {
    int v[n][m];
    int (*p)[n][m];
    p = &v;
    n = 99;
    (*p)[1][2] = 42;
    return v[1][2];
}
[[cccc::test]] void test_assigned_later(void) {
    AssertEq(assigned_later(3, 4), 42);
}

static int array_of_pointers(int n, int m) {
    int v[n][m];
    int (*p[2])[n][m];
    p[1] = &v;
    m = 99;
    (*p[1])[1][2] = 42;
    return v[1][2];
}
[[cccc::test]] void test_array_of_pointers(void) {
    AssertEq(array_of_pointers(3, 4), 42);
}

static int step_to_next(int n, int m) {
    int v[2][n][m];
    int (*p)[n][m];
    p = v;
    p++;
    (*p)[1][2] = 42;
    return v[1][1][2];
}
[[cccc::test]] void test_step_to_next(void) {
    AssertEq(step_to_next(3, 4), 42);
}

static int auto_type(int n, int m) {
    int v[n][m];
    __auto_type p = &v;
    (*p)[1][2] = 42;
    return v[1][2];
}
[[cccc::test]] void test_auto_type(void) {
    AssertEq(auto_type(3, 4), 42);
}

static int in_a_loop(int n, int m) {
    int v[n][m];
    int r = 0;
    for (int i = 0; i < 2; i++) {
        int (*p)[n][m];
        p = &v;
        (*p)[i][2] = 21;
        r += v[i][2];
    }
    return r;
}
[[cccc::test]] void test_in_a_loop(void) {
    AssertEq(in_a_loop(3, 4), 42);
}

static int declared_again_by_goto(int n, int m) {
    int v[n][m];
    int r = 0;
    again:;
    int (*p)[n][m];
    p = &v;
    (*p)[1][2] = 21;
    r += v[1][2];
    if (r < 42)
        goto again;
    return r;
}
[[cccc::test]] void test_declared_again_by_goto(void) {
    AssertEq(declared_again_by_goto(3, 4), 42);
}

static int three_sizes(int n, int m, int k) {
    int v[n][m][k];
    int (*p)[m][k];
    p = v;
    p[1][2][3] = 42;
    return v[1][2][3];
}
[[cccc::test]] void test_three_sizes(void) {
    AssertEq(three_sizes(3, 4, 5), 42);
}

static int constant_size_between(int n, int m) {
    int v[n][5][m];
    int (*p)[n][5][m];
    p = &v;
    int (*q)[5][m];
    q = v;
    (*p)[1][2][3] = 40;
    q[1][2][3] += 2;
    return ^{ return (*p)[1][2][3]; }();
}
[[cccc::test]] void test_constant_size_between(void) {
    AssertEq(constant_size_between(3, 4), 42);
}

static int compare_and_select(int n, int m) {
    int v[2][n][m];
    int (*p)[n][m], (*q)[n][m];
    p = v;
    q = p+1;
    int (*c)[n][m];
    c = (q>p)?q:p;
    (*c)[0][0] = 40;
    return v[1][0][0]+(int)(q-p)+(c==q);
}
[[cccc::test]] void test_compare_and_select(void) {
    AssertEq(compare_and_select(3, 4), 42);
}

struct pair_member { int a; int b; };
static int struct_elements(int n, int m) {
    struct pair_member v[n][m];
    struct pair_member (*p)[n][m];
    p = &v;
    (*p)[1][2] = (struct pair_member){1, 42};
    struct pair_member (*q)[m];
    q = *p;
    return ^{ return q[1][2].b; }();
}
[[cccc::test]] void test_struct_elements(void) {
    AssertEq(struct_elements(3, 4), 42);
}

static int typedef_two_sizes(int n, int m) {
    typedef int Grid[n][m];
    n = 1;
    Grid v;
    v[1][2] = 42;
    Grid *p = &v;
    return (*p)[1][2]+(int)sizeof(Grid)-48;
}
[[cccc::test]] void test_typedef_two_sizes(void) {
    AssertEq(typedef_two_sizes(3, 4), 42);
}

static int typedef_in_nested_function(int n, int m) {
    typedef int Grid[n][m];
    Grid v;
    void *q = &v;
    (*(Grid*)q)[1][2] = 42;
    int g(void){ Grid *p = q; return (*p)[1][2]; }
    return g();
}
[[cccc::test]] void test_typedef_in_nested_function(void) {
    AssertEq(typedef_in_nested_function(3, 4), 42);
}

static int one_size(int n) {
    int v[n][4];
    int (*p)[n][4];
    p = &v;
    (*p)[1][2] = 42;
    int (*q)[n];
    int w[n];
    q = &w;
    (*q)[1] = 0;
    return ^{ return v[1][2]+(*q)[1]; }();
}
[[cccc::test]] void test_one_size(void) {
    AssertEq(one_size(3), 42);
}

static int block_uses_pointer(int n, int m) {
    int v[n][m];
    int (*p)[n][m] = &v;
    int(^b)(void) = ^{ (*p)[1][2] = 42; return (*p)[1][2]; };
    n = 1;
    return b();
}
[[cccc::test]] void test_block_uses_pointer(void) {
    AssertEq(block_uses_pointer(3, 4), 42);
}

static int block_in_block(int n, int m) {
    int v[n][m];
    int (*p)[n][m] = &v;
    return ^{ return ^{ (*p)[1][2] = 42; return (*p)[1][2]; }(); }();
}
[[cccc::test]] void test_block_in_block(void) {
    AssertEq(block_in_block(3, 4), 42);
}

static int block_reads_three_sizes(int n, int m, int k) {
    int v[n][m][k];
    v[1][2][3] = 42;
    int(^b)(void) = ^{ return v[1][2][3]; };
    return b();
}
[[cccc::test]] void test_block_reads_three_sizes(void) {
    AssertEq(block_reads_three_sizes(3, 4, 5), 42);
}

static int block_sets_pointer(int n, int m) {
    int v[n][m];
    __block int (*p)[n][m] = 0;
    ^{ p = &v; (*p)[1][2] = 42; }();
    return (*p)[1][2];
}
[[cccc::test]] void test_block_sets_pointer(void) {
    AssertEq(block_sets_pointer(3, 4), 42);
}

static int block_sets_pointer_one_size(int n) {
    int v[n];
    __block int (*p)[n] = 0;
    ^{ p = &v; (*p)[1] = 42; }();
    return (*p)[1];
}
[[cccc::test]] void test_block_sets_pointer_one_size(void) {
    AssertEq(block_sets_pointer_one_size(3), 42);
}

static int param_callee(int n, int m, int (*a)[n][m]) {
    int (*b)[n][m];
    b = a;
    return ^{ return (*b)[1][2]+(*a)[1][2]; }();
}
[[cccc::test]] void test_block_uses_parameter(void) {
    int n = 3, m = 4;
    int v[n][m];
    v[1][2] = 21;
    AssertEq(param_callee(n, m, &v), 42);
}

static int address_in_block_one_size(int n) {
    int v[n];
    v[1] = 0;
    ^{ int (*p)[n] = &v; (*p)[1] = 42; }();
    return v[1];
}
[[cccc::test]] void test_address_in_block_one_size(void) {
    AssertEq(address_in_block_one_size(3), 42);
}

static int address_in_block(int n, int m) {
    int v[n][m];
    ^{ int (*p)[n][m] = &v; (*p)[1][2] = 42; }();
    return v[1][2];
}
[[cccc::test]] void test_address_in_block(void) {
    AssertEq(address_in_block(3, 4), 42);
}

static int address_of_row_in_block(int n, int m) {
    int v[n][m];
    ^{ int (*p)[m] = &v[1]; (*p)[2] = 42; int *q = v[0]; q[0] = 0; }();
    return v[1][2];
}
[[cccc::test]] void test_address_of_row_in_block(void) {
    AssertEq(address_of_row_in_block(3, 4), 42);
}

static int blkblk_callee(int n, int (*a)[n]) {
    return (*a)[1];
}
static int address_as_argument(int n) {
    int v[n];
    v[1] = 42;
    return ^{ return ^{ return blkblk_callee(n, &v); }(); }();
}
[[cccc::test]] void test_address_as_argument(void) {
    AssertEq(address_as_argument(3), 42);
}

static int address_in_nested_function(int n, int m) {
    int v[n][m];
    ^{
        void g(void) {
            int (*p)[n][m] = &v;
            (*p)[1][2] = 40;
            v[0][1] = 2;
        }
        g();
    }();
    return v[1][2]+v[0][1];
}
[[cccc::test]] void test_address_in_nested_function(void) {
    AssertEq(address_in_nested_function(3, 4), 42);
}

static int sizes_in_block(int n, int m) {
    int v[n][m];
    return ^{ return (int)(sizeof v+sizeof v[0]+sizeof(*&v)); }();
}
[[cccc::test]] void test_sizes_in_block(void) {
    AssertEq(sizes_in_block(2, 2)+2, 42);
}

static int nested_uses_pointer(int n, int m) {
    int v[n][m];
    int (*p)[n][m];
    p = &v;
    void g(void) { (*p)[1][2] = 42; }
    g();
    return v[1][2];
}
[[cccc::test]] void test_nested_uses_pointer(void) {
    AssertEq(nested_uses_pointer(3, 4), 42);
}

static int nested_sets_pointer(int n, int m) {
    int v[n][m];
    int (*p)[n][m];
    void g(void) { p = &v; }
    g();
    (*p)[1][2] = 42;
    return v[1][2];
}
[[cccc::test]] void test_nested_sets_pointer(void) {
    AssertEq(nested_sets_pointer(3, 4), 42);
}

static int nested_uses_boxed(int n) {
    int v[n];
    __block int (*p)[n] = &v;
    void g(void) { (*p)[1] = 42; }
    g();
    return v[1];
}
[[cccc::test]] void test_nested_uses_boxed(void) {
    AssertEq(nested_uses_boxed(3), 42);
}

#pragma cccc suite end
