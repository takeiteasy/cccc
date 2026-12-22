// CCCC_FLAGS: --testing
// Consolidated suite: initializers: designated, compound literals, compound
// assign Source tests: test_compound_assign_comprehensive,
// test_compound_literals, test_designated_array_simple, test_designated_nested,
// test_designated_struct_simple, test_designated_summary,
// test_indexed_store_call_index, test_init

// [from test_compound_assign_comprehensive]
// Comprehensive test for compound assignment operators
// Tests: Edge cases, arrays, pointers, struct members, globals, and complex
// expressions Returns: 42

#include <cccc/testing.h>
int global = 100;

struct tc_compound_assign_comprehensive_Point {
    int x;
    int y;
};

// [from]
// A designated initializer targeting a field of an *anonymous union*
// member (reached via a top-level designator, both in a compound literal
// and a plain brace initializer, and at both local and global scope) used
// to segfault the parser -- struct_designator() only special-cased
// anonymous *struct* members, so an anonymous union member fell through
// to a NULL `mem->name` deref. Anonymous struct members and named union
// members were unaffected; this suite covers all four shapes plus the
// still-working control cases so a regression in either is caught.
struct tc_anon_union_desig_S {
    union {
        int   i;
        float f;
    };
    int tag;
};

struct tc_anon_union_desig_Named {
    union {
        int   i;
        float f;
    } v;
    int tag;
};

struct tc_anon_union_desig_AnonStruct {
    struct {
        int i;
    };
    int tag;
};

union tc_anon_union_desig_NestedUnion {
    union {
        int   i;
        float f;
    };
    long l;
};

// Global compound-literal-shaped initializer, exercises write_gvar_data's
// TY_UNION arm rather than create_lvar_init's.
struct tc_anon_union_desig_S tc_anon_union_desig_global = {.i = 7, .tag = 1};

// [from, found while investigating]
// A *top-level* union object with more than one comma-separated designator
// in its own brace initializer -- `union U u = {.i = 1, .i = 2};` -- used
// to be a hard parse error ("expected '}'"): union_initializer()'s
// designator branch parsed exactly one `.field = value` and then demanded
// the closing brace, even though this is valid C (later designators
// override earlier ones; gcc/clang both accept it) and the equivalent
// shape already worked when the union was reached through a struct member
// instead of being the initializer's own top-level target.
union tc_union_multi_desig_U {
    int   i;
    float f;
    long  l;
};

// Global union with multiple designators, exercises write_gvar_data's
// TY_UNION arm (the local/lvar-init path is covered inline below).
union tc_union_multi_desig_U tc_union_multi_desig_global = {.i = 1, .l = 99};

struct tc_union_multi_desig_Wrap {
    union tc_union_multi_desig_U u;
    int                          tag;
};

// [from test_compound_literals]
// Test compound literals in CCCC
// Expected return: 42

// [from test_designated_array_simple]
/*
 * Simple test for array designated initializers: { [index] = value }
 * This tests if the parser recognizes the [index] = value syntax.
 */

// [from test_designated_nested]
/*
 * Test nested designated initializers
 */

struct tc_designated_nested_Point {
    int x;
    int y;
};

struct tc_designated_nested_Rect {
    struct tc_designated_nested_Point top_left;
    struct tc_designated_nested_Point bottom_right;
};

// [from test_designated_struct_simple]
/*
 * Simple test for struct designated initializers: { .member = value }
 * This tests if the parser recognizes the .member = value syntax.
 */

struct tc_designated_struct_simple_Point {
    int x;
    int y;
};

struct tc_designated_struct_simple_Rect {
    int width;
    int height;
    int depth;
};

// [from test_designated_summary]
/*
 * Test summary for designated initializers support in CCCC
 *
 * FULLY WORKING:
 * - Array designated initializers: [index] = value
 * - Multiple array designators: [0] = 1, [2] = 3, [4] = 5
 * - Struct designated initializers: .member = value
 * - Out-of-order struct designators: .y = 30, .x = 40
 * - Single nested designator: .top_left.x = 10
 * - Multiple nested designators: .tl.x = 10, .tl.y = 20  ✅ FIXED!
 */

struct tc_designated_summary_Point {
    int x;
    int y;
};

struct tc_designated_summary_Rect {
    struct tc_designated_summary_Point tl;
    struct tc_designated_summary_Point br;
};

// [from test_indexed_store_call_index]
// Regression: indexed loads/stores at -O2+ go through the fused
// LDR_INDEX/STR_INDEX opcodes. Two distinct codegen bugs lived here:
//
//   1. An *unsigned* post-increment index `buf[n++]` lowers to
//      `(unsigned)((n += 1) - 1)`, which evaluates to `1 + 0xFFFFFFFF ==
//      0x100000000` in a 64-bit register. match_indexed_addr strips the
//      widening cast that would have truncated it, so without an explicit
//      re-truncation the index carried a stray bit-32 and addressed ~4 GiB out
//      of bounds -> SIGSEGV.
//
//   2. When the index expression contains a call, the fused opcode held a base
//      address in a caller-saved temp across the call, which clobbered it.
//
// All paths must agree with the unfused -O0/-O1 result.

static unsigned ucount(void) {
    return 3;
}

#pragma cccc suite begin "init"

// test_compound_assign_comprehensive
[[cccc::test(return = 42)]]
int test_compound_assign_comprehensive(void) {
    // Test 1: Compound assignment with arrays
    int arr[5];
    arr[0]  = 10;
    arr[0] += 32; // arr[0] = 42
    if (arr[0] != 42)
        return 1;

    // Test 2: Compound assignment with array indexing via variable
    int idx   = 1;
    arr[idx]  = 20;
    arr[idx] *= 2; // arr[1] = 40
    arr[idx] += 2; // arr[1] = 42
    if (arr[idx] != 42)
        return 2;

    // Test 3: Compound assignment with pointer dereference
    int  val  = 30;
    int *ptr  = &val;
    *ptr     += 12; // *ptr = 42
    if (val != 42)
        return 3;
    if (*ptr != 42)
        return 4;

    // Test 4: Compound assignment with struct members
    struct tc_compound_assign_comprehensive_Point p;
    p.x  = 40;
    p.x += 2; // p.x = 42
    if (p.x != 42)
        return 5;

    // Test 5: Compound assignment with global variable
    global -= 58; // global = 100 - 58 = 42
    if (global != 42)
        return 6;

    // Test 6: Compound assignment in loop
    int sum = 0;
    int i;
    for (i = 0; i < 10; i = i + 1) {
        sum += i; // sum = 0+1+2+3+4+5+6+7+8+9 = 45
    }
    if (sum != 45)
        return 7;

    // Test 7: Multiple compound assignments in expression
    int a  = 10;
    int b  = 20;
    a     += 5; // a = 15
    b     += 7; // b = 27
    if (a + b != 42)
        return 8;

    // Test 8: Compound assignment with complex right-hand side
    int x  = 10;
    int y  = 5;
    int z  = 3;
    x     += y * z + 7; // x = 10 + (5*3 + 7) = 10 + 22 = 32
    if (x != 32)
        return 9;

    // Test 9: All bitwise compound assignments
    int bits  = 0;
    bits     |= 2;  // bits = 2
    bits     |= 8;  // bits = 10
    bits     |= 32; // bits = 42
    if (bits != 42)
        return 10;

    // Test 10: Shift operators with variables
    int shift       = 21;
    int shift_amt   = 1;
    shift         <<= shift_amt; // shift = 42
    if (shift != 42)
        return 11;

    // Test 11: Modulo with compound assignment
    int mod  = 242;
    mod     %= 200; // mod = 42
    if (mod != 42)
        return 12;

    // Test 12: Division with compound assignment
    int div  = 126;
    div     /= 3; // div = 42
    if (div != 42)
        return 13;

    // Test 13: Nested struct member compound assignment
    struct tc_compound_assign_comprehensive_Point points[2];
    points[0].x  = 20;
    points[0].y  = 22;
    points[0].x += points[0].y; // points[0].x = 42
    if (points[0].x != 42)
        return 14;

    // Test 14: Compound assignment as condition
    int cond = 41;
    if ((cond += 1) != 42)
        return 15;

    // Test 15: XOR compound assignment
    int xor_val  = 60; // 0b111100
    xor_val     ^= 22; // 0b111100 ^ 0b010110 = 0b101010 = 42
    if (xor_val != 42)
        return 16;

    // Test 16: Chain multiple operations
    int chain  = 5;
    chain     += 5;  // 10
    chain     *= 2;  // 20
    chain     += 10; // 30
    chain     += 12; // 42
    if (chain != 42)
        return 17;

    // Test 17: Compound assignment with subtraction (instead of negative)
    int neg  = 50;
    neg     -= 8; // neg = 42
    if (neg != 42)
        return 18;

    // Test 18: Right shift with compound assignment
    int rshift   = 168;
    rshift     >>= 2; // 168 >> 2 = 42
    if (rshift != 42)
        return 19;

    // All tests passed!
    return 42;
}

// test_compound_literals
[[cccc::test(return = 42)]]
int test_compound_literals(void) {
    // Test 1: Scalar compound literal
    int x = (int){42};
    if (x != 42)
        return 1;

    // Test 2: Scalar compound literal in expression
    int y = (int){30} + (int){12};
    if (y != 42)
        return 2;

    // Test 3: Multiple scalar compound literals
    int a = (int){10};
    int b = (int){20};
    int c = (int){12};
    if (a + b + c != 42)
        return 3;

    // Test 4: Compound literal assigned multiple times
    int val1 = (int){100};
    val1     = (int){42};
    if (val1 != 42)
        return 4;

    return 42; // Success
}

// test_designated_array_simple
[[cccc::test(return = 42)]]
int test_designated_array_simple(void) {
    // Test 1: Single designated initializer
    int arr1[5] = {[2] = 42};

    if (arr1[0] != 0)
        return 1; // Should be zero-initialized
    if (arr1[1] != 0)
        return 2; // Should be zero-initialized
    if (arr1[2] != 42)
        return 3; // Our designated value
    if (arr1[3] != 0)
        return 4; // Should be zero-initialized
    if (arr1[4] != 0)
        return 5; // Should be zero-initialized

    // Test 2: Multiple designated initializers
    int arr2[6] = {[0] = 10, [2] = 20, [5] = 30};

    if (arr2[0] != 10)
        return 6;
    if (arr2[1] != 0)
        return 7;
    if (arr2[2] != 20)
        return 8;
    if (arr2[3] != 0)
        return 9;
    if (arr2[4] != 0)
        return 10;
    if (arr2[5] != 30)
        return 11;

    // Test 3: Designated initializer at the end
    int arr3[3] = {[2] = 99};

    if (arr3[2] != 99)
        return 12;

    // Test 4: Designated initializer at the beginning
    int arr4[4] = {[0] = 7, [3] = 8};

    if (arr4[0] != 7)
        return 13;
    if (arr4[3] != 8)
        return 14;

    // Test 5: Use in expression
    int arr5[3] = {[1] = 15, [2] = 27};
    int sum     = arr5[1] + arr5[2]; // 15 + 27 = 42

    if (sum != 42)
        return 15;

    return 42;
}

// test_designated_nested
[[cccc::test(return = 42)]]
int test_designated_nested(void) {
    // Test 1: Try the syntax that failed: .top_left.x = value
    struct tc_designated_nested_Rect r1 = {.top_left.x = 10};

    if (r1.top_left.x != 10)
        return 1;

    return 42;
}

// test_designated_struct_simple
[[cccc::test(return = 42)]]
int test_designated_struct_simple(void) {
    // Test 1: Basic struct designated initializer
    struct tc_designated_struct_simple_Point p1 = {.x = 10, .y = 20};

    if (p1.x != 10)
        return 1;
    if (p1.y != 20)
        return 2;

    // Test 2: Out-of-order designated initializers
    struct tc_designated_struct_simple_Point p2 = {.y = 30, .x = 40};

    if (p2.x != 40)
        return 3;
    if (p2.y != 30)
        return 4;

    // Test 3: Partial designated initialization (rest should be zero)
    struct tc_designated_struct_simple_Rect r1 = {.width = 100};

    if (r1.width != 100)
        return 5;
    if (r1.height != 0)
        return 6; // Should be zero-initialized
    if (r1.depth != 0)
        return 7; // Should be zero-initialized

    // Test 4: Only last field
    struct tc_designated_struct_simple_Rect r2 = {.depth = 50};

    if (r2.width != 0)
        return 8; // Should be zero-initialized
    if (r2.height != 0)
        return 9; // Should be zero-initialized
    if (r2.depth != 50)
        return 10;

    // Test 5: Mix of designated fields
    struct tc_designated_struct_simple_Rect r3 = {.height = 25, .depth = 75};

    if (r3.width != 0)
        return 11;
    if (r3.height != 25)
        return 12;
    if (r3.depth != 75)
        return 13;

    // Test 6: Use in expression
    struct tc_designated_struct_simple_Point p3  = {.x = 15, .y = 27};
    int                                      sum = p3.x + p3.y; // 15 + 27 = 42

    if (sum != 42)
        return 14;

    return 42;
}

// test_designated_summary
[[cccc::test(return = 42)]]
int test_designated_summary(void) {
    int result = 0;

    // ✅ Array designated initializers work
    int arr1[5]  = {[2] = 10, [4] = 20};
    result      += arr1[2]; // 10
    result      += arr1[4]; // 20, total: 30

    // ✅ Struct designated initializers work
    struct tc_designated_summary_Point p1  = {.x = 5, .y = 7};
    result                                += p1.x + p1.y; // 12, total: 42

    // ✅ Out-of-order works
    struct tc_designated_summary_Point p2 = {.y = 100, .x = 0};
    if (p2.x == 0 && p2.y == 100) {
        result += 10; // total: 52
    }

    // ✅ Single nested designator works
    struct tc_designated_summary_Rect r1  = {.tl.x = 90};
    result                               += r1.tl.x; // total: 142

    // ✅ Multiple nested designators NOW WORK!
    struct tc_designated_summary_Rect r2 = {
        .tl.x = 10, .tl.y = 20, .br.x = 30, .br.y = 40};
    if (r2.tl.x == 10 && r2.tl.y == 20 && r2.br.x == 30 && r2.br.y == 40) {
        result += 8; // total: 150
    }

    if (result != 150)
        return 1; // Assert result == 150
    return 42;
}

// test_indexed_store_call_index
[[cccc::test(return = 42)]]
int test_indexed_store_call_index(void) {
    char buf[64];
    for (int i = 0; i < 64; i++)
        buf[i] = 0;

    // (1) unsigned post-increment index (fused store)
    unsigned n = 0;
    for (int c = 'A'; c <= 'E'; c++)
        buf[n++] = (char)c;
    if (n != 5)
        return 1;
    if (buf[0] != 'A' || buf[1] != 'B' || buf[2] != 'C' || buf[3] != 'D' ||
        buf[4] != 'E')
        return 2;

    // unsigned post-increment index (fused load)
    unsigned r   = 0;
    int      acc = 0;
    while (r < 5)
        acc += buf[r++];
    if (acc != 'A' + 'B' + 'C' + 'D' + 'E')
        return 3;

    // (2) index expression containing a call
    buf[ucount()] = 'Z';
    if (buf[3] != 'Z')
        return 4;

    return 42;
}

// test_init
[[cccc::test(return = 42)]]
int test_init(void) {
    int a;
    a = 10;
    if (a != 10)
        return 1; // Assert a == 10
    return 42;
}

// test_anon_union_designator_960
[[cccc::test(return = 42)]]
int test_anon_union_designator_960(void) {
    // exact repro: compound literal, designator on an
    // anonymous union field.
    struct tc_anon_union_desig_S r =
        (struct tc_anon_union_desig_S){.i = 7, .tag = 1};
    if (r.i != 7 || r.tag != 1)
        return 1;

    // Same shape as a plain brace initializer (no compound literal) --
    // reaches the identical struct_designator() parser path.
    struct tc_anon_union_desig_S r2 = {.i = 7, .tag = 1};
    if (r2.i != 7 || r2.tag != 1)
        return 2;

    // Designator order reversed: exercises the struct_initializer2(...,
    // mem->next) continuation after the anonymous member.
    struct tc_anon_union_desig_S r3 = {.tag = 1, .i = 7};
    if (r3.i != 7 || r3.tag != 1)
        return 3;

    // Global with the same initializer shape (write_gvar_data path).
    if (tc_anon_union_desig_global.i != 7 ||
        tc_anon_union_desig_global.tag != 1)
        return 4;

    // Control: named union member with a nested designator still works.
    struct tc_anon_union_desig_Named n = {.v = {.i = 7}, .tag = 1};
    if (n.v.i != 7 || n.tag != 1)
        return 5;

    // Control: anonymous struct member (the case that already worked)
    // still works after the fix.
    struct tc_anon_union_desig_AnonStruct a = {.i = 7, .tag = 1};
    if (a.i != 7 || a.tag != 1)
        return 6;

    // Anonymous union nested directly inside a union: exercises
    // union_initializer()'s own struct_designator() call.
    union tc_anon_union_desig_NestedUnion u = {.i = 9};
    if (u.i != 9)
        return 7;

    return 42;
}

// test_union_multi_designator_962
[[cccc::test(return = 42)]]
int test_union_multi_designator_962(void) {
    // Same member re-designated at top level: last designator wins.
    union tc_union_multi_desig_U a = {.i = 1, .i = 42};
    if (a.i != 42)
        return 1;

    // Different members: last designator's member is the one that's
    // "live" -- reading through it must see exactly what it was set to.
    union tc_union_multi_desig_U b = {.i = 1, .l = 42};
    if (b.l != 42)
        return 2;

    // Three designators, mixed same/different members.
    union tc_union_multi_desig_U c = {.i = 1, .f = 2.0f, .i = 42};
    if (c.i != 42)
        return 3;

    // Trailing comma after the last designator.
    union tc_union_multi_desig_U d = {
        .i = 1,
        .l = 42,
    };
    if (d.l != 42)
        return 4;

    // A union reached through a named struct member, multiple designators
    // -- the shape that already worked before (targeting the union
    // is a nested designation() recursion, not union_initializer()'s own
    // top-level parse), kept here as a control.
    struct tc_union_multi_desig_Wrap w = {.u = {.i = 1, .l = 42}, .tag = 7};
    if (w.u.l != 42 || w.tag != 7)
        return 5;

    // Global with multiple designators (write_gvar_data's TY_UNION arm).
    if (tc_union_multi_desig_global.l != 99)
        return 6;

    return 42;
}

struct tc_literal_store_Bits {
    int      a : 3;
    unsigned b : 5;
    int      c;
};

// A compound literal is an lvalue: storing through it and through its
// members is valid (and must also survive the native backend).
[[cccc::test(return = 42)]]
int test_compound_literal_is_assignable(void) {
    int r                                                    = 0;
    (int){3}                                                 = 4;
    r                                                       += ((int){3} += 1);
    r                                                       += ++(int){3};
    (struct tc_literal_store_Bits){0}.c                      = 5;
    (struct tc_literal_store_Bits){0}.a                      = 1;
    (struct tc_compound_assign_comprehensive_Point){1, 2}.x  = 5;
    if (r != 8)
        return 1;
    return 42;
}

// A bit-field left out of a static initializer must not drop the members
// after it (values or address relocations).
struct tc_gvar_bitfield_Bits {
    int b : 3;
    int x;
};

struct tc_gvar_bitfield_Node {
    int                           k;
    _Bool                         flag : 1;
    struct tc_gvar_bitfield_Node *base;
};

static struct tc_gvar_bitfield_Bits tc_gvar_bitfield_skipped = {.x = 5};
static struct tc_gvar_bitfield_Bits tc_gvar_bitfield_set     = {.b = 2, .x = 7};
static struct tc_gvar_bitfield_Node tc_gvar_bitfield_target;
static struct tc_gvar_bitfield_Node tc_gvar_bitfield_ref = {
    .k = 1, .base = &tc_gvar_bitfield_target};
static struct tc_gvar_bitfield_Node *tc_gvar_bitfield_lit =
    &(struct tc_gvar_bitfield_Node){
        .k = 1, .base = &(struct tc_gvar_bitfield_Node){.k = 2}};

[[cccc::test(return = 42)]]
int test_gvar_init_after_unset_bitfield(void) {
    if (tc_gvar_bitfield_skipped.x != 5)
        return 1;
    if (tc_gvar_bitfield_set.b != 2 || tc_gvar_bitfield_set.x != 7)
        return 2;
    if (tc_gvar_bitfield_ref.k != 1 ||
        tc_gvar_bitfield_ref.base != &tc_gvar_bitfield_target)
        return 3;
    if (!tc_gvar_bitfield_lit->base || tc_gvar_bitfield_lit->base->k != 2)
        return 4;
    return 42;
}

// An array of unknown size takes its length from its initializer.
struct tc_unsized_fam {
    int n;
    int a[];
};

static int tc_unsized_g[]              = {[5] = 1, [2] = 3, 4};
static struct tc_unsized_fam tc_fam_a  = {1, 2, 3};
static struct tc_unsized_fam tc_fam_d  = {.n = 1, .a[2] = 5};
static struct tc_unsized_fam tc_fam_b  = {.a = {1, 2}};

[[cccc::test(return = 42)]]
int test_unsized_array_length(void) {
    int a[]       = {1, 2, 3};
    int range[]   = {[1 ... 3] = 1};
    int rows[][2] = {1, 2, 3};
    int empty[]   = {};
    struct {
        int x, y;
    } pairs[] = {[2] = {1, 7}, {8}};
    int *lit  = (int[]){1, 2, 3, 4, 5, 6, 7, 8, 9};
    int  n    = 3;
    int  vla[n] = {1, 2};
    static int grown[] = {[40] = 1, [3] = 2};

    if (sizeof a != 3 * sizeof(int) || a[2] != 3)
        return 1;
    if (sizeof range != 4 * sizeof(int) || range[0] || range[3] != 1)
        return 2;
    if (sizeof rows != 4 * sizeof(int) || rows[1][0] != 3 || rows[1][1])
        return 3;
    if (sizeof empty != 0)
        return 4;
    if (sizeof pairs != 4 * sizeof pairs[0] || pairs[2].y != 7 ||
        pairs[3].x != 8)
        return 5;
    if (lit[8] != 9 || vla[1] != 2)
        return 6;
    if (sizeof tc_unsized_g != 6 * sizeof(int) || tc_unsized_g[3] != 4)
        return 7;
    if (sizeof grown != 41 * sizeof(int) || grown[40] != 1 || grown[3] != 2)
        return 8;
    if (tc_fam_a.a[1] != 3 || tc_fam_d.a[2] != 5 || tc_fam_b.a[1] != 2)
        return 9;
    return 42;
}

// A positional value after a designator chain goes to the next member.
struct tc_chain_p {
    int x, y;
};
struct tc_chain_w {
    struct tc_chain_p p[2];
    int               z;
};
struct tc_chain_deep {
    struct {
        struct {
            int c, d;
        } b;
        int e;
    } a;
};

static struct tc_chain_p    tc_chain_g_q[4] = {[2].x = 1, 7, 8};
static struct tc_chain_w    tc_chain_g_w    = {.p[0].x = 1, 2, 3};
static struct tc_chain_p    tc_chain_g_r[3] = {[2].x = 1, [0].y = 3};
static struct tc_chain_deep tc_chain_g_d    = {.a.b.c = 1, 2, 3};

[[cccc::test(return = 42)]]
int test_positional_after_designator_chain(void) {
    struct tc_chain_p    q[4] = {[2].x = 1, 7, 8};
    struct tc_chain_w    w    = {.p[0].x = 1, 2, 3};
    struct tc_chain_p    r[3] = {[2].x = 1, [0].y = 3};
    struct tc_chain_deep d    = {.a.b.c = 1, 2, 3};

    if (q[2].y != 7 || q[3].x != 8)
        return 1;
    if (w.p[0].y != 2 || w.p[1].x != 3 || w.z)
        return 2;
    if (r[2].x != 1 || r[0].y != 3)
        return 3;
    if (d.a.b.d != 2 || d.a.e != 3)
        return 4;
    if (tc_chain_g_q[2].y != 7 || tc_chain_g_q[3].x != 8)
        return 5;
    if (tc_chain_g_w.p[0].y != 2 || tc_chain_g_w.p[1].x != 3 ||
        tc_chain_g_w.z)
        return 6;
    if (tc_chain_g_r[2].x != 1 || tc_chain_g_r[0].y != 3)
        return 7;
    if (tc_chain_g_d.a.b.d != 2 || tc_chain_g_d.a.e != 3)
        return 8;
    return 42;
}

// Only the last index of a range takes the values that follow.
struct tc_range_s {
    int p[4];
};

static struct tc_chain_p tc_range_g_q[3]    = {[0 ... 1].x = 1, 7};
static int               tc_range_g_a[3][2] = {[0 ... 1][0] = 1, 2};
static struct tc_range_s tc_range_g_s       = {.p[0 ... 1] = 5, 9};

[[cccc::test(return = 42)]]
int test_range_designator_continuation(void) {
    struct tc_chain_p q[3]    = {[0 ... 1].x = 1, 7};
    int               a[3][2] = {[0 ... 1][0] = 1, 2};
    struct tc_range_s s       = {.p[0 ... 1] = 5, 9};

    if (q[0].x != 1 || q[0].y || q[1].x != 1 || q[1].y != 7)
        return 1;
    if (a[0][0] != 1 || a[0][1] || a[1][0] != 1 || a[1][1] != 2)
        return 2;
    if (s.p[0] != 5 || s.p[1] != 5 || s.p[2] != 9 || s.p[3])
        return 3;
    if (tc_range_g_q[0].y || tc_range_g_q[1].y != 7)
        return 4;
    if (tc_range_g_a[0][1] || tc_range_g_a[1][1] != 2)
        return 5;
    if (tc_range_g_s.p[1] != 5 || tc_range_g_s.p[2] != 9)
        return 6;
    return 42;
}

// A string literal in braces initializes the whole character array.
struct tc_bstr_s {
    char m[4];
    int  z;
};

static char             tc_bstr_g_s[]     = {"abc"};
static char             tc_bstr_g_t[4]    = {"abc"};
static __WCHAR_TYPE__   tc_bstr_g_w[]     = {L"ab"};
static char             tc_bstr_g_a[2][4] = {{"ab"}, {"cd"}};
static struct tc_bstr_s tc_bstr_g_v       = {{"xy"}, 5};

[[cccc::test(return = 42)]]
int test_braced_string_init(void) {
    char             s[]     = {"abc"};
    char             c[]     = {"abc",};
    char             t[4]    = {"abc"};
    __WCHAR_TYPE__   w[]     = {L"ab"};
    char             a[2][4] = {{"ab"}, {"cd"}};
    struct tc_bstr_s v       = {{"xy"}, 5};
    char             e[2]    = {"ab"[1], 0};
    char            *p[]     = {"q"};
    char            *pp[][1] = {"ab"};

    if (sizeof s != 4 || s[2] != 'c' || sizeof c != 4)
        return 1;
    if (t[0] != 'a' || t[3])
        return 2;
    if (sizeof w != 3 * sizeof w[0] || w[1] != L'b')
        return 3;
    if (a[0][0] != 'a' || a[1][0] != 'c')
        return 4;
    if (v.m[1] != 'y' || v.z != 5)
        return 5;
    if (e[0] != 'b' || e[1])
        return 6;
    if (p[0][0] != 'q' || pp[0][0][1] != 'b')
        return 7;
    if (sizeof tc_bstr_g_s != 4 || tc_bstr_g_t[0] != 'a')
        return 8;
    if (sizeof tc_bstr_g_w != 3 * sizeof w[0] || tc_bstr_g_w[1] != L'b')
        return 9;
    if (tc_bstr_g_a[1][0] != 'c' || tc_bstr_g_v.m[0] != 'x' ||
        tc_bstr_g_v.z != 5)
        return 10;
    return 42;
}

// A flexible array member takes designators in more than one list.
struct tc_fam_s {
    int n;
    int a[];
};

static struct tc_fam_s tc_fam_two    = {.a[1] = 1, .a[3] = 2};
static struct tc_fam_s tc_fam_braced = {.a = {1, 2}, .a[3] = 5};
static struct tc_fam_s tc_fam_range  = {.a[0 ... 2] = 1, .a[5] = 2};
static struct tc_fam_s tc_fam_after  = {.a[2] = 7, .n = 3, 8};

[[cccc::test(return = 42)]]
int test_flexible_member_designator_lists(void) {
    static struct tc_fam_s two = {.a[3] = 2, .a[1] = 1};

    if (tc_fam_two.a[0] || tc_fam_two.a[1] != 1 || tc_fam_two.a[2] ||
        tc_fam_two.a[3] != 2)
        return 1;
    if (tc_fam_braced.a[1] != 2 || tc_fam_braced.a[2] ||
        tc_fam_braced.a[3] != 5)
        return 2;
    if (tc_fam_range.a[2] != 1 || tc_fam_range.a[3] || tc_fam_range.a[5] != 2)
        return 3;
    if (tc_fam_after.n != 3 || tc_fam_after.a[0] != 8 || tc_fam_after.a[2] != 7)
        return 4;
    if (two.a[1] != 1 || two.a[3] != 2)
        return 5;
    return 42;
}

// The value under a range designator is evaluated once.
static int tc_once_calls;

static int tc_once_next(void) {
    return ++tc_once_calls;
}

static int         tc_once_g[4]  = {[0 ... 2] = 9};
static const char *tc_once_gs[3] = {[0 ... 2] = "ab"};
static int        *tc_once_gc[2] = {[0 ... 1] = &(int){4}};

[[cccc::test(return = 42)]]
int test_range_designator_evaluates_once(void) {
    tc_once_calls = 0;
    int a[4] = {[0 ... 2] = tc_once_next()};
    if (tc_once_calls != 1 || a[0] != 1 || a[2] != 1 || a[3])
        return 1;

    tc_once_calls = 0;
    int b[3][2] = {[0 ... 2] = {tc_once_next(), tc_once_next()}};
    if (tc_once_calls != 2 || b[0][0] != 1 || b[2][0] != 1 || b[2][1] != 2)
        return 2;

    tc_once_calls = 0;
    int c[2][2] = {[0 ... 1][0 ... 1] = tc_once_next()};
    int d[2][2] = {[0 ... 1] = {[0 ... 1] = tc_once_next()}};
    if (tc_once_calls != 2 || c[0][0] != 1 || c[1][1] != 1 || d[0][0] != 2 ||
        d[1][1] != 2)
        return 3;

    tc_once_calls = 0;
    int e[3] = {[0 ... 2] = tc_once_next(), [0] = 5};
    if (tc_once_calls != 1 || e[0] != 5 || e[1] != 1 || e[2] != 1)
        return 4;

    int rounds = 0;
    int s[3]   = {[0 ... 2] = ({
                    int k = 0;
                again:
                    if (++k < 3)
                        goto again;
                    rounds++;
                    k;
                })};
    if (rounds != 1 || s[0] != 3 || s[2] != 3)
        return 5;

    tc_once_calls  = 0;
    const int k[3] = {[0 ... 2] = tc_once_next()};
    double    f[3] = {[0 ... 2] = tc_once_next()};
    if (tc_once_calls != 2 || k[0] != 1 || k[2] != 1 || f[2] != 2.0)
        return 6;

    tc_once_calls = 0;
    int *p        = (int[3]){[0 ... 2] = tc_once_next()};
    if (tc_once_calls != 1 || p[2] != 1)
        return 7;

    struct tc_chain_p m    = {4, 3};
    struct tc_chain_p q[3] = {[0 ... 2] = m};
    const char       *n[3] = {[0 ... 2] = "ab"};
    if (q[2].x != 4 || q[0].y != 3 || n[0] != n[2])
        return 8;

    if (tc_once_g[2] != 9 || tc_once_g[3] || tc_once_gs[2][1] != 'b' ||
        tc_once_gc[0] != tc_once_gc[1] || *tc_once_gc[1] != 4)
        return 9;
    return 42;
}

// With its braces elided, the value under a range fills every element. gcc
// fills only the last: {1,0} {1,0} {1,2}.
static int               tc_elide_g_a[4][2] = {[0 ... 2] = 1, 2};
static struct tc_chain_p tc_elide_g_p[4]    = {[0 ... 2] = 1, 2};

[[cccc::test(return = 42)]]
int test_range_designator_elided_braces(void) {
    int               a[4][2] = {[0 ... 2] = 1, 2};
    struct tc_chain_p p[4]    = {[0 ... 2] = 1, 2};

    for (int i = 0; i < 3; i++) {
        if (a[i][0] != 1 || a[i][1] != 2 || tc_elide_g_a[i][0] != 1 ||
            tc_elide_g_a[i][1] != 2)
            return 1;
        if (p[i].x != 1 || p[i].y != 2 || tc_elide_g_p[i].x != 1 ||
            tc_elide_g_p[i].y != 2)
            return 2;
    }
    if (a[3][0] || a[3][1] || tc_elide_g_a[3][1] || p[3].y ||
        tc_elide_g_p[3].y)
        return 3;
    return 42;
}

// A later initializer replaces the subobject; a designator into it, a whole
// struct or union value included, or an elided value keeps what it does not
// name.
struct tc_ovr_p {
    int x, y;
};
union tc_ovr_u {
    struct tc_ovr_p p, q;
};
struct tc_ovr_f {
    int n;
    int a[];
};

static struct tc_ovr_p  tc_ovr_braced[1] = {[0] = {7, 8}, [0] = {1}};
static struct tc_ovr_p  tc_ovr_field[1]  = {[0] = {7, 8}, [0] = {.y = 1}};
static struct tc_ovr_p  tc_ovr_chain[1]  = {[0].y = 1, [0] = {2}};
static struct tc_ovr_p  tc_ovr_into[1]   = {[0] = {7, 8}, [0].x = 1};
static struct tc_ovr_p  tc_ovr_elided[2] = {[0] = {7, 8}, [0] = 1, 2};
static char             tc_ovr_str[1][4] = {[0] = "abc", [0] = "d"};
static int              tc_ovr_rows[1][3] = {[0] = {1, 2, 3}, [0] = {4}};
static union tc_ovr_u   tc_ovr_union = {.p.x = 1, .q.y = 2, .p.y = 3};
static struct tc_ovr_f  tc_ovr_flex  = {.a = {1, 2, 3}, .a = {4}};
static struct {
    int  n;
    char a[];
} tc_ovr_flex_str = {.a = "a", .a = "defg"};

static int tc_ovr_calls;
static int tc_ovr_value(void) {
    tc_ovr_calls++;
    return 6;
}

[[cccc::test(return = 42)]]
int test_override_replaces_subobject(void) {
    struct tc_ovr_p braced[1] = {[0] = {7, 8}, [0] = {1}};
    struct tc_ovr_p field[1]  = {[0] = {7, 8}, [0] = {.y = 1}};
    struct tc_ovr_p chain[1]  = {[0].y = 1, [0] = {2}};
    struct tc_ovr_p into[1]   = {[0] = {7, 8}, [0].x = 1};
    struct tc_ovr_p elided[2] = {[0] = {7, 8}, [0] = 1, 2};
    char            str[1][4] = {[0] = "abc", [0] = "d"};
    int             rows[1][3] = {[0] = {1, 2, 3}, [0] = {4}};
    union tc_ovr_u  u          = {.p.x = 1, .q.y = 2, .p.y = 3};

    if (braced[0].x != 1 || braced[0].y || tc_ovr_braced[0].x != 1 ||
        tc_ovr_braced[0].y)
        return 1;
    if (field[0].x || field[0].y != 1 || tc_ovr_field[0].x ||
        tc_ovr_field[0].y != 1)
        return 2;
    if (chain[0].x != 2 || chain[0].y || tc_ovr_chain[0].x != 2 ||
        tc_ovr_chain[0].y)
        return 3;
    if (into[0].x != 1 || into[0].y != 8 || tc_ovr_into[0].x != 1 ||
        tc_ovr_into[0].y != 8)
        return 4;
    if (elided[0].x != 1 || elided[0].y != 2 || tc_ovr_elided[0].x != 1 ||
        tc_ovr_elided[0].y != 2)
        return 5;
    if (str[0][0] != 'd' || str[0][2] || tc_ovr_str[0][0] != 'd' ||
        tc_ovr_str[0][2])
        return 6;
    if (rows[0][0] != 4 || rows[0][1] || rows[0][2] || tc_ovr_rows[0][1] ||
        tc_ovr_rows[0][2])
        return 7;
    if (u.p.x || u.p.y != 3 || tc_ovr_union.p.x || tc_ovr_union.p.y != 3)
        return 8;
    if (tc_ovr_flex.a[0] != 4)
        return 9;
    if (tc_ovr_flex_str.a[0] != 'd' || tc_ovr_flex_str.a[3] != 'g' ||
        tc_ovr_flex_str.a[4])
        return 10;
    return 42;
}

[[cccc::test(return = 42)]]
int test_override_of_whole_value(void) {
    struct tc_ovr_p sp = {5, 6};
    union tc_ovr_u  su = {.p = {5, 6}};

    struct tc_ovr_p braced[1] = {[0] = sp, [0] = {1}};
    struct tc_ovr_p elided[2] = {[0] = sp, [0] = 1, 2};
    struct tc_ovr_p into[1]   = {[0] = sp, [0].x = 1};
    struct tc_ovr_p whole[1]  = {[0].y = 9, [0] = sp};
    struct {
        union tc_ovr_u u;
    } member = {.u = su, .u.p.y = 9};

    if (braced[0].x != 1 || braced[0].y)
        return 1;
    if (elided[0].x != 1 || elided[0].y != 2)
        return 2;
    if (into[0].x != 1 || into[0].y != 6)
        return 3;
    if (whole[0].x != 5 || whole[0].y != 6)
        return 4;
    if (member.u.p.x != 5 || member.u.p.y != 9)
        return 5;

    int range[3] = {[0 ... 2] = tc_ovr_value(), [0] = {5}};
    if (tc_ovr_calls != 1 || range[0] != 5 || range[1] != 6 || range[2] != 6)
        return 6;
    return 42;
}

struct tc_ovr_s {
    int             n;
    struct tc_ovr_p in;
    int             arr[3];
    char            str[4];
    unsigned        f : 3, g : 3;
    int            *p, *q;
};

static int tc_ovr_x, tc_ovr_y, tc_ovr_z;
#define TC_OVR_V                                                               \
    (struct tc_ovr_s) {                                                        \
        1, {2, 3}, {4, 5, 6}, "abc", 5, 6, &tc_ovr_x, &tc_ovr_y                \
    }

static struct tc_ovr_s tc_ovr_s_braced[1]  = {[0] = TC_OVR_V, [0].in = {7}};
static struct tc_ovr_s tc_ovr_s_leaf[1]    = {
    [0] = TC_OVR_V, [0].arr[1] = 9, [0].p = &tc_ovr_z, [0].f = 1};
static struct tc_ovr_s tc_ovr_s_cleared[1] = {
    [0] = TC_OVR_V, [0].str = "z", [0].q = 0, [0].g = 0, [0].arr = {7}};

static int tc_ovr_braced_member(struct tc_ovr_s *s) {
    return s->n == 1 && s->in.x == 7 && !s->in.y && s->arr[2] == 6 &&
           s->f == 5 && s->g == 6 && s->p == &tc_ovr_x && s->q == &tc_ovr_y;
}

static int tc_ovr_leaves(struct tc_ovr_s *s) {
    return s->in.x == 2 && s->arr[0] == 4 && s->arr[1] == 9 &&
           s->arr[2] == 6 && s->p == &tc_ovr_z && s->q == &tc_ovr_y &&
           s->f == 1 && s->g == 6 && s->str[2] == 'c';
}

static int tc_ovr_cleared(struct tc_ovr_s *s) {
    return s->str[0] == 'z' && !s->str[2] && !s->q && !s->g && s->f == 5 &&
           s->arr[0] == 7 && !s->arr[1] && !s->arr[2] && s->in.y == 3 &&
           s->p == &tc_ovr_x;
}

static union tc_ovr_u tc_ovr_s_union[1] = {
    [0] = (union tc_ovr_u){.p = {5, 6}}, [0].q.y = 9};

[[cccc::test(return = 42)]]
int test_designator_into_whole_value(void) {
    struct tc_ovr_s v          = TC_OVR_V;
    struct tc_ovr_s braced[1]  = {[0] = v, [0].in = {7}};
    struct tc_ovr_s leaf[1]    = {
        [0] = v, [0].arr[1] = 9, [0].p = &tc_ovr_z, [0].f = 1};
    struct tc_ovr_s cleared[1] = {
        [0] = v, [0].str = "z", [0].q = 0, [0].g = 0, [0].arr = {7}};
    struct tc_ovr_s range[2]   = {[0 ... 1] = v, [1].n = 9};
    union tc_ovr_u  su         = {.p = {5, 6}};
    union tc_ovr_u  other[1]   = {[0] = su, [0].q.y = 9};
    union tc_ovr_u  back[1]    = {[0] = su, [0].q.y = 9, [0].p.x = 1};

    if (!tc_ovr_braced_member(&braced[0]) ||
        !tc_ovr_braced_member(&tc_ovr_s_braced[0]))
        return 1;
    if (!tc_ovr_leaves(&leaf[0]) || !tc_ovr_leaves(&tc_ovr_s_leaf[0]))
        return 2;
    if (!tc_ovr_cleared(&cleared[0]) || !tc_ovr_cleared(&tc_ovr_s_cleared[0]))
        return 3;
    if (range[0].n != 1 || range[1].n != 9 || range[1].g != 6)
        return 4;
    if (other[0].q.x != 5 || other[0].q.y != 9 || tc_ovr_s_union[0].q.x != 5 ||
        tc_ovr_s_union[0].q.y != 9)
        return 5;
    if (back[0].p.x != 1 || back[0].p.y)
        return 6;
    return 42;
}

// Unnamed bit-fields take no initializer; empty braces zero any object.
struct tc_unnamed_bf {
    int : 3;
    int x;
    int : 5;
    int y;
};
struct tc_unnamed_bf_z {
    int a;
    int : 0;
    int b;
};
union tc_unnamed_bf_u {
    int : 3;
    int x;
};
struct tc_unnamed_bf_anon {
    int : 3;
    union {
        int p;
        int q;
    };
};
union tc_empty_u {
    int  a;
    char buf[64];
};
static struct tc_unnamed_bf tc_unnamed_bf_g = {1, 2};
static union tc_empty_u     tc_empty_u_g    = {};

[[cccc::test(return = 42)]]
int test_init_unnamed_bitfield_and_empty_braces(void) {
    struct tc_unnamed_bf      s    = {1, 2};
    struct tc_unnamed_bf      d    = {.x = 1, 2};
    struct tc_unnamed_bf     *p    = &(struct tc_unnamed_bf){3, 4};
    struct tc_unnamed_bf_z    z    = {1, 2};
    union tc_unnamed_bf_u     u    = {5};
    struct tc_unnamed_bf_anon anon = {7};
    union tc_empty_u          e    = {};
    union tc_empty_u          f    = {.buf = {1}};
    int                       i    = {};
    double                    dbl  = {};
    int                      *ptr  = {};
    int                      *arr[2] = {[1] = {}};

    if (tc_unnamed_bf_g.x != 1 || tc_unnamed_bf_g.y != 2)
        return 1;
    if (s.x != 1 || s.y != 2 || d.x != 1 || d.y != 2)
        return 2;
    if (p->x != 3 || p->y != 4 || z.b != 2 || u.x != 5 || anon.p != 7)
        return 3;
    if (e.a != 0 || e.buf[63] != 0 || tc_empty_u_g.buf[63] != 0)
        return 4;
    if (f.buf[0] != 1)
        return 5;
    if (i != 0 || dbl != 0 || ptr || arr[0] || arr[1])
        return 6;
    return 42;
}

static int tc_range_big_g[3][2000] = {[0 ... 2] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81,82,83,84,85,86,87,88,89,90,91,92,93,94,95,96,97,98,99,100,101,102,103,104,105,106,107,108,109,110,111,112,113,114,115,116,117,118,119,120,121,122,123,124,125,126,127,128,129,130,131,132,133,134,135,136,137,138,139,140,141,142,143,144,145,146,147,148,149,150,151,152,153,154,155,156,157,158,159,160,161,162,163,164,165,166,167,168,169,170,171,172,173,174,175,176,177,178,179,180,181,182,183,184,185,186,187,188,189,190,191,192,193,194,195,196,197,198,199,200,201,202,203,204,205,206,207,208,209,210,211,212,213,214,215,216,217,218,219,220,221,222,223,224,225,226,227,228,229,230,231,232,233,234,235,236,237,238,239,240,241,242,243,244,245,246,247,248,249,250,251,252,253,254,255,256,257,258,259,260,261,262,263,264,265,266,267,268,269,270,271,272,273,274,275,276,277,278,279,280,281,282,283,284,285,286,287,288,289,290,291,292,293,294,295,296,297,298,299,300,301,302,303,304,305,306,307,308,309,310,311,312,313,314,315,316,317,318,319,320,321,322,323,324,325,326,327,328,329,330,331,332,333,334,335,336,337,338,339,340,341,342,343,344,345,346,347,348,349,350,351,352,353,354,355,356,357,358,359,360,361,362,363,364,365,366,367,368,369,370,371,372,373,374,375,376,377,378,379,380,381,382,383,384,385,386,387,388,389,390,391,392,393,394,395,396,397,398,399,400,401,402,403,404,405,406,407,408,409,410,411,412,413,414,415,416,417,418,419,420,421,422,423,424,425,426,427,428,429,430,431,432,433,434,435,436,437,438,439,440,441,442,443,444,445,446,447,448,449,450,451,452,453,454,455,456,457,458,459,460,461,462,463,464,465,466,467,468,469,470,471,472,473,474,475,476,477,478,479,480,481,482,483,484,485,486,487,488,489,490,491,492,493,494,495,496,497,498,499,500,501,502,503,504,505,506,507,508,509,510,511,512,513,514,515,516,517,518,519,520,521,522,523,524,525,526,527,528,529,530,531,532,533,534,535,536,537,538,539,540,541,542,543,544,545,546,547,548,549,550,551,552,553,554,555,556,557,558,559,560,561,562,563,564,565,566,567,568,569,570,571,572,573,574,575,576,577,578,579,580,581,582,583,584,585,586,587,588,589,590,591,592,593,594,595,596,597,598,599,600,601,602,603,604,605,606,607,608,609,610,611,612,613,614,615,616,617,618,619,620,621,622,623,624,625,626,627,628,629,630,631,632,633,634,635,636,637,638,639,640,641,642,643,644,645,646,647,648,649,650,651,652,653,654,655,656,657,658,659,660,661,662,663,664,665,666,667,668,669,670,671,672,673,674,675,676,677,678,679,680,681,682,683,684,685,686,687,688,689,690,691,692,693,694,695,696,697,698,699,700,701,702,703,704,705,706,707,708,709,710,711,712,713,714,715,716,717,718,719,720,721,722,723,724,725,726,727,728,729,730,731,732,733,734,735,736,737,738,739,740,741,742,743,744,745,746,747,748,749,750,751,752,753,754,755,756,757,758,759,760,761,762,763,764,765,766,767,768,769,770,771,772,773,774,775,776,777,778,779,780,781,782,783,784,785,786,787,788,789,790,791,792,793,794,795,796,797,798,799,800,801,802,803,804,805,806,807,808,809,810,811,812,813,814,815,816,817,818,819,820,821,822,823,824,825,826,827,828,829,830,831,832,833,834,835,836,837,838,839,840,841,842,843,844,845,846,847,848,849,850,851,852,853,854,855,856,857,858,859,860,861,862,863,864,865,866,867,868,869,870,871,872,873,874,875,876,877,878,879,880,881,882,883,884,885,886,887,888,889,890,891,892,893,894,895,896,897,898,899,900,901,902,903,904,905,906,907,908,909,910,911,912,913,914,915,916,917,918,919,920,921,922,923,924,925,926,927,928,929,930,931,932,933,934,935,936,937,938,939,940,941,942,943,944,945,946,947,948,949,950,951,952,953,954,955,956,957,958,959,960,961,962,963,964,965,966,967,968,969,970,971,972,973,974,975,976,977,978,979,980,981,982,983,984,985,986,987,988,989,990,991,992,993,994,995,996,997,998,999,1000,1001,1002,1003,1004,1005,1006,1007,1008,1009,1010,1011,1012,1013,1014,1015,1016,1017,1018,1019,1020,1021,1022,1023,1024,1025,1026,1027,1028,1029,1030,1031,1032,1033,1034,1035,1036,1037,1038,1039,1040,1041,1042,1043,1044,1045,1046,1047,1048,1049,1050,1051,1052,1053,1054,1055,1056,1057,1058,1059,1060,1061,1062,1063,1064,1065,1066,1067,1068,1069,1070,1071,1072,1073,1074,1075,1076,1077,1078,1079,1080,1081,1082,1083,1084,1085,1086,1087,1088,1089,1090,1091,1092,1093,1094,1095,1096,1097,1098,1099,1100,1101,1102,1103,1104,1105,1106,1107,1108,1109,1110,1111,1112,1113,1114,1115,1116,1117,1118,1119,1120,1121,1122,1123,1124,1125,1126,1127,1128,1129,1130,1131,1132,1133,1134,1135,1136,1137,1138,1139,1140,1141,1142,1143,1144,1145,1146,1147,1148,1149,1150,1151,1152,1153,1154,1155,1156,1157,1158,1159,1160,1161,1162,1163,1164,1165,1166,1167,1168,1169,1170,1171,1172,1173,1174,1175,1176,1177,1178,1179,1180,1181,1182,1183,1184,1185,1186,1187,1188,1189,1190,1191,1192,1193,1194,1195,1196,1197,1198,1199,1200,1201,1202,1203,1204,1205,1206,1207,1208,1209,1210,1211,1212,1213,1214,1215,1216,1217,1218,1219,1220,1221,1222,1223,1224,1225,1226,1227,1228,1229,1230,1231,1232,1233,1234,1235,1236,1237,1238,1239,1240,1241,1242,1243,1244,1245,1246,1247,1248,1249,1250,1251,1252,1253,1254,1255,1256,1257,1258,1259,1260,1261,1262,1263,1264,1265,1266,1267,1268,1269,1270,1271,1272,1273,1274,1275,1276,1277,1278,1279,1280,1281,1282,1283,1284,1285,1286,1287,1288,1289,1290,1291,1292,1293,1294,1295,1296,1297,1298,1299,1300,1301,1302,1303,1304,1305,1306,1307,1308,1309,1310,1311,1312,1313,1314,1315,1316,1317,1318,1319,1320,1321,1322,1323,1324,1325,1326,1327,1328,1329,1330,1331,1332,1333,1334,1335,1336,1337,1338,1339,1340,1341,1342,1343,1344,1345,1346,1347,1348,1349,1350,1351,1352,1353,1354,1355,1356,1357,1358,1359,1360,1361,1362,1363,1364,1365,1366,1367,1368,1369,1370,1371,1372,1373,1374,1375,1376,1377,1378,1379,1380,1381,1382,1383,1384,1385,1386,1387,1388,1389,1390,1391,1392,1393,1394,1395,1396,1397,1398,1399,1400,1401,1402,1403,1404,1405,1406,1407,1408,1409,1410,1411,1412,1413,1414,1415,1416,1417,1418,1419,1420,1421,1422,1423,1424,1425,1426,1427,1428,1429,1430,1431,1432,1433,1434,1435,1436,1437,1438,1439,1440,1441,1442,1443,1444,1445,1446,1447,1448,1449,1450,1451,1452,1453,1454,1455,1456,1457,1458,1459,1460,1461,1462,1463,1464,1465,1466,1467,1468,1469,1470,1471,1472,1473,1474,1475,1476,1477,1478,1479,1480,1481,1482,1483,1484,1485,1486,1487,1488,1489,1490,1491,1492,1493,1494,1495,1496,1497,1498,1499,1500,1501,1502,1503,1504,1505,1506,1507,1508,1509,1510,1511,1512,1513,1514,1515,1516,1517,1518,1519,1520,1521,1522,1523,1524,1525,1526,1527,1528,1529,1530,1531,1532,1533,1534,1535,1536,1537,1538,1539,1540,1541,1542,1543,1544,1545,1546,1547,1548,1549,1550,1551,1552,1553,1554,1555,1556,1557,1558,1559,1560,1561,1562,1563,1564,1565,1566,1567,1568,1569,1570,1571,1572,1573,1574,1575,1576,1577,1578,1579,1580,1581,1582,1583,1584,1585,1586,1587,1588,1589,1590,1591,1592,1593,1594,1595,1596,1597,1598,1599,1600,1601,1602,1603,1604,1605,1606,1607,1608,1609,1610,1611,1612,1613,1614,1615,1616,1617,1618,1619,1620,1621,1622,1623,1624,1625,1626,1627,1628,1629,1630,1631,1632,1633,1634,1635,1636,1637,1638,1639,1640,1641,1642,1643,1644,1645,1646,1647,1648,1649,1650,1651,1652,1653,1654,1655,1656,1657,1658,1659,1660,1661,1662,1663,1664,1665,1666,1667,1668,1669,1670,1671,1672,1673,1674,1675,1676,1677,1678,1679,1680,1681,1682,1683,1684,1685,1686,1687,1688,1689,1690,1691,1692,1693,1694,1695,1696,1697,1698,1699,1700,1701,1702,1703,1704,1705,1706,1707,1708,1709,1710,1711,1712,1713,1714,1715,1716,1717,1718,1719,1720,1721,1722,1723,1724,1725,1726,1727,1728,1729,1730,1731,1732,1733,1734,1735,1736,1737,1738,1739,1740,1741,1742,1743,1744,1745,1746,1747,1748,1749,1750,1751,1752,1753,1754,1755,1756,1757,1758,1759,1760,1761,1762,1763,1764,1765,1766,1767,1768,1769,1770,1771,1772,1773,1774,1775,1776,1777,1778,1779,1780,1781,1782,1783,1784,1785,1786,1787,1788,1789,1790,1791,1792,1793,1794,1795,1796,1797,1798,1799,1800,1801,1802,1803,1804,1805,1806,1807,1808,1809,1810,1811,1812,1813,1814,1815,1816,1817,1818,1819,1820,1821,1822,1823,1824,1825,1826,1827,1828,1829,1830,1831,1832,1833,1834,1835,1836,1837,1838,1839,1840,1841,1842,1843,1844,1845,1846,1847,1848,1849,1850,1851,1852,1853,1854,1855,1856,1857,1858,1859,1860,1861,1862,1863,1864,1865,1866,1867,1868,1869,1870,1871,1872,1873,1874,1875,1876,1877,1878,1879,1880,1881,1882,1883,1884,1885,1886,1887,1888,1889,1890,1891,1892,1893,1894,1895,1896,1897,1898,1899,1900,1901,1902,1903,1904,1905,1906,1907,1908,1909,1910,1911,1912,1913,1914,1915,1916,1917,1918,1919,1920,1921,1922,1923,1924,1925,1926,1927,1928,1929,1930,1931,1932,1933,1934,1935,1936,1937,1938,1939,1940,1941,1942,1943,1944,1945,1946,1947,1948,1949,1950,1951,1952,1953,1954,1955,1956,1957,1958,1959,1960,1961,1962,1963,1964,1965,1966,1967,1968,1969,1970,1971,1972,1973,1974,1975,1976,1977,1978,1979,1980,1981,1982,1983,1984,1985,1986,1987,1988,1989,1990,1991,1992,1993,1994,1995,1996,1997,1998,1999}};

[[cccc::test]]
void test_range_large_braced_value(void) {
    int a[3][2000] = {[0 ... 2] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81,82,83,84,85,86,87,88,89,90,91,92,93,94,95,96,97,98,99,100,101,102,103,104,105,106,107,108,109,110,111,112,113,114,115,116,117,118,119,120,121,122,123,124,125,126,127,128,129,130,131,132,133,134,135,136,137,138,139,140,141,142,143,144,145,146,147,148,149,150,151,152,153,154,155,156,157,158,159,160,161,162,163,164,165,166,167,168,169,170,171,172,173,174,175,176,177,178,179,180,181,182,183,184,185,186,187,188,189,190,191,192,193,194,195,196,197,198,199,200,201,202,203,204,205,206,207,208,209,210,211,212,213,214,215,216,217,218,219,220,221,222,223,224,225,226,227,228,229,230,231,232,233,234,235,236,237,238,239,240,241,242,243,244,245,246,247,248,249,250,251,252,253,254,255,256,257,258,259,260,261,262,263,264,265,266,267,268,269,270,271,272,273,274,275,276,277,278,279,280,281,282,283,284,285,286,287,288,289,290,291,292,293,294,295,296,297,298,299,300,301,302,303,304,305,306,307,308,309,310,311,312,313,314,315,316,317,318,319,320,321,322,323,324,325,326,327,328,329,330,331,332,333,334,335,336,337,338,339,340,341,342,343,344,345,346,347,348,349,350,351,352,353,354,355,356,357,358,359,360,361,362,363,364,365,366,367,368,369,370,371,372,373,374,375,376,377,378,379,380,381,382,383,384,385,386,387,388,389,390,391,392,393,394,395,396,397,398,399,400,401,402,403,404,405,406,407,408,409,410,411,412,413,414,415,416,417,418,419,420,421,422,423,424,425,426,427,428,429,430,431,432,433,434,435,436,437,438,439,440,441,442,443,444,445,446,447,448,449,450,451,452,453,454,455,456,457,458,459,460,461,462,463,464,465,466,467,468,469,470,471,472,473,474,475,476,477,478,479,480,481,482,483,484,485,486,487,488,489,490,491,492,493,494,495,496,497,498,499,500,501,502,503,504,505,506,507,508,509,510,511,512,513,514,515,516,517,518,519,520,521,522,523,524,525,526,527,528,529,530,531,532,533,534,535,536,537,538,539,540,541,542,543,544,545,546,547,548,549,550,551,552,553,554,555,556,557,558,559,560,561,562,563,564,565,566,567,568,569,570,571,572,573,574,575,576,577,578,579,580,581,582,583,584,585,586,587,588,589,590,591,592,593,594,595,596,597,598,599,600,601,602,603,604,605,606,607,608,609,610,611,612,613,614,615,616,617,618,619,620,621,622,623,624,625,626,627,628,629,630,631,632,633,634,635,636,637,638,639,640,641,642,643,644,645,646,647,648,649,650,651,652,653,654,655,656,657,658,659,660,661,662,663,664,665,666,667,668,669,670,671,672,673,674,675,676,677,678,679,680,681,682,683,684,685,686,687,688,689,690,691,692,693,694,695,696,697,698,699,700,701,702,703,704,705,706,707,708,709,710,711,712,713,714,715,716,717,718,719,720,721,722,723,724,725,726,727,728,729,730,731,732,733,734,735,736,737,738,739,740,741,742,743,744,745,746,747,748,749,750,751,752,753,754,755,756,757,758,759,760,761,762,763,764,765,766,767,768,769,770,771,772,773,774,775,776,777,778,779,780,781,782,783,784,785,786,787,788,789,790,791,792,793,794,795,796,797,798,799,800,801,802,803,804,805,806,807,808,809,810,811,812,813,814,815,816,817,818,819,820,821,822,823,824,825,826,827,828,829,830,831,832,833,834,835,836,837,838,839,840,841,842,843,844,845,846,847,848,849,850,851,852,853,854,855,856,857,858,859,860,861,862,863,864,865,866,867,868,869,870,871,872,873,874,875,876,877,878,879,880,881,882,883,884,885,886,887,888,889,890,891,892,893,894,895,896,897,898,899,900,901,902,903,904,905,906,907,908,909,910,911,912,913,914,915,916,917,918,919,920,921,922,923,924,925,926,927,928,929,930,931,932,933,934,935,936,937,938,939,940,941,942,943,944,945,946,947,948,949,950,951,952,953,954,955,956,957,958,959,960,961,962,963,964,965,966,967,968,969,970,971,972,973,974,975,976,977,978,979,980,981,982,983,984,985,986,987,988,989,990,991,992,993,994,995,996,997,998,999,1000,1001,1002,1003,1004,1005,1006,1007,1008,1009,1010,1011,1012,1013,1014,1015,1016,1017,1018,1019,1020,1021,1022,1023,1024,1025,1026,1027,1028,1029,1030,1031,1032,1033,1034,1035,1036,1037,1038,1039,1040,1041,1042,1043,1044,1045,1046,1047,1048,1049,1050,1051,1052,1053,1054,1055,1056,1057,1058,1059,1060,1061,1062,1063,1064,1065,1066,1067,1068,1069,1070,1071,1072,1073,1074,1075,1076,1077,1078,1079,1080,1081,1082,1083,1084,1085,1086,1087,1088,1089,1090,1091,1092,1093,1094,1095,1096,1097,1098,1099,1100,1101,1102,1103,1104,1105,1106,1107,1108,1109,1110,1111,1112,1113,1114,1115,1116,1117,1118,1119,1120,1121,1122,1123,1124,1125,1126,1127,1128,1129,1130,1131,1132,1133,1134,1135,1136,1137,1138,1139,1140,1141,1142,1143,1144,1145,1146,1147,1148,1149,1150,1151,1152,1153,1154,1155,1156,1157,1158,1159,1160,1161,1162,1163,1164,1165,1166,1167,1168,1169,1170,1171,1172,1173,1174,1175,1176,1177,1178,1179,1180,1181,1182,1183,1184,1185,1186,1187,1188,1189,1190,1191,1192,1193,1194,1195,1196,1197,1198,1199,1200,1201,1202,1203,1204,1205,1206,1207,1208,1209,1210,1211,1212,1213,1214,1215,1216,1217,1218,1219,1220,1221,1222,1223,1224,1225,1226,1227,1228,1229,1230,1231,1232,1233,1234,1235,1236,1237,1238,1239,1240,1241,1242,1243,1244,1245,1246,1247,1248,1249,1250,1251,1252,1253,1254,1255,1256,1257,1258,1259,1260,1261,1262,1263,1264,1265,1266,1267,1268,1269,1270,1271,1272,1273,1274,1275,1276,1277,1278,1279,1280,1281,1282,1283,1284,1285,1286,1287,1288,1289,1290,1291,1292,1293,1294,1295,1296,1297,1298,1299,1300,1301,1302,1303,1304,1305,1306,1307,1308,1309,1310,1311,1312,1313,1314,1315,1316,1317,1318,1319,1320,1321,1322,1323,1324,1325,1326,1327,1328,1329,1330,1331,1332,1333,1334,1335,1336,1337,1338,1339,1340,1341,1342,1343,1344,1345,1346,1347,1348,1349,1350,1351,1352,1353,1354,1355,1356,1357,1358,1359,1360,1361,1362,1363,1364,1365,1366,1367,1368,1369,1370,1371,1372,1373,1374,1375,1376,1377,1378,1379,1380,1381,1382,1383,1384,1385,1386,1387,1388,1389,1390,1391,1392,1393,1394,1395,1396,1397,1398,1399,1400,1401,1402,1403,1404,1405,1406,1407,1408,1409,1410,1411,1412,1413,1414,1415,1416,1417,1418,1419,1420,1421,1422,1423,1424,1425,1426,1427,1428,1429,1430,1431,1432,1433,1434,1435,1436,1437,1438,1439,1440,1441,1442,1443,1444,1445,1446,1447,1448,1449,1450,1451,1452,1453,1454,1455,1456,1457,1458,1459,1460,1461,1462,1463,1464,1465,1466,1467,1468,1469,1470,1471,1472,1473,1474,1475,1476,1477,1478,1479,1480,1481,1482,1483,1484,1485,1486,1487,1488,1489,1490,1491,1492,1493,1494,1495,1496,1497,1498,1499,1500,1501,1502,1503,1504,1505,1506,1507,1508,1509,1510,1511,1512,1513,1514,1515,1516,1517,1518,1519,1520,1521,1522,1523,1524,1525,1526,1527,1528,1529,1530,1531,1532,1533,1534,1535,1536,1537,1538,1539,1540,1541,1542,1543,1544,1545,1546,1547,1548,1549,1550,1551,1552,1553,1554,1555,1556,1557,1558,1559,1560,1561,1562,1563,1564,1565,1566,1567,1568,1569,1570,1571,1572,1573,1574,1575,1576,1577,1578,1579,1580,1581,1582,1583,1584,1585,1586,1587,1588,1589,1590,1591,1592,1593,1594,1595,1596,1597,1598,1599,1600,1601,1602,1603,1604,1605,1606,1607,1608,1609,1610,1611,1612,1613,1614,1615,1616,1617,1618,1619,1620,1621,1622,1623,1624,1625,1626,1627,1628,1629,1630,1631,1632,1633,1634,1635,1636,1637,1638,1639,1640,1641,1642,1643,1644,1645,1646,1647,1648,1649,1650,1651,1652,1653,1654,1655,1656,1657,1658,1659,1660,1661,1662,1663,1664,1665,1666,1667,1668,1669,1670,1671,1672,1673,1674,1675,1676,1677,1678,1679,1680,1681,1682,1683,1684,1685,1686,1687,1688,1689,1690,1691,1692,1693,1694,1695,1696,1697,1698,1699,1700,1701,1702,1703,1704,1705,1706,1707,1708,1709,1710,1711,1712,1713,1714,1715,1716,1717,1718,1719,1720,1721,1722,1723,1724,1725,1726,1727,1728,1729,1730,1731,1732,1733,1734,1735,1736,1737,1738,1739,1740,1741,1742,1743,1744,1745,1746,1747,1748,1749,1750,1751,1752,1753,1754,1755,1756,1757,1758,1759,1760,1761,1762,1763,1764,1765,1766,1767,1768,1769,1770,1771,1772,1773,1774,1775,1776,1777,1778,1779,1780,1781,1782,1783,1784,1785,1786,1787,1788,1789,1790,1791,1792,1793,1794,1795,1796,1797,1798,1799,1800,1801,1802,1803,1804,1805,1806,1807,1808,1809,1810,1811,1812,1813,1814,1815,1816,1817,1818,1819,1820,1821,1822,1823,1824,1825,1826,1827,1828,1829,1830,1831,1832,1833,1834,1835,1836,1837,1838,1839,1840,1841,1842,1843,1844,1845,1846,1847,1848,1849,1850,1851,1852,1853,1854,1855,1856,1857,1858,1859,1860,1861,1862,1863,1864,1865,1866,1867,1868,1869,1870,1871,1872,1873,1874,1875,1876,1877,1878,1879,1880,1881,1882,1883,1884,1885,1886,1887,1888,1889,1890,1891,1892,1893,1894,1895,1896,1897,1898,1899,1900,1901,1902,1903,1904,1905,1906,1907,1908,1909,1910,1911,1912,1913,1914,1915,1916,1917,1918,1919,1920,1921,1922,1923,1924,1925,1926,1927,1928,1929,1930,1931,1932,1933,1934,1935,1936,1937,1938,1939,1940,1941,1942,1943,1944,1945,1946,1947,1948,1949,1950,1951,1952,1953,1954,1955,1956,1957,1958,1959,1960,1961,1962,1963,1964,1965,1966,1967,1968,1969,1970,1971,1972,1973,1974,1975,1976,1977,1978,1979,1980,1981,1982,1983,1984,1985,1986,1987,1988,1989,1990,1991,1992,1993,1994,1995,1996,1997,1998,1999}};
    for (int r = 0; r < 3; r++) {
        AssertEq(a[r][0], 0);
        AssertEq(a[r][1999], 1999);
        AssertEq(tc_range_big_g[r][1999], 1999);
    }
}


// A compound literal keeps its qualifiers
[[cccc::test(return = 42)]]
int test_compound_literal_qualified(void) {
    const int    *c = &(const int){5};
    volatile int *v = &(volatile int){6};
    static_assert(_Generic(&(const int){0}, const int *: 1, default: 0));
    static_assert(_Generic(&(volatile int){0}, volatile int *: 1, default: 0));
    static_assert(_Generic((const int){0}, int: 1, default: 0));
    return *c + *v == 11 ? 42 : 1;
}

// Rows decay to their address in a constant initializer.
static int   tc_row_m[2][4] = {{1, 2, 3, 4}, {10, 20, 30}};
static char  tc_row_names[2][8] = {"ab", "cd"};
static int   tc_row_cube[2][2][2] = {{{0}}, {{0, 7}}};
static struct { int x; int d[2][2]; } tc_row_s = {0, {{1, 2}, {5}}};

static int  *tc_row_a = tc_row_m[1];
static int  *tc_row_b = tc_row_m[1] + 1;
static int  *tc_row_c = *tc_row_m;
static int  *tc_row_d = &tc_row_m[1][1];
static int  *tc_row_e = tc_row_s.d[1];
static char *tc_row_f = tc_row_names[1];
static int  *tc_row_g = tc_row_cube[1][0];
static int (*tc_row_h)[2] = tc_row_cube[1];
static int  *tc_row_i = (tc_row_m + 1)[0];
static struct { int *r; char *n[2]; } tc_row_t = {tc_row_m[1],
                                                  {tc_row_names[0],
                                                   *tc_row_names}};

[[cccc::test]]
void test_row_addresses_in_static_initializers(void) {
    static int *local = tc_row_m[1];
    static int *inner = &tc_row_m[1][2];
    AssertEq(*tc_row_a, 10);
    AssertEq(*tc_row_b, 20);
    AssertEq(*tc_row_c, 1);
    AssertEq(*tc_row_d, 20);
    AssertEq(*tc_row_e, 5);
    AssertEq(tc_row_f[0], 'c');
    AssertEq(tc_row_g[1], 7);
    AssertEq(tc_row_h[0][1], 7);
    AssertEq(*tc_row_i, 10);
    AssertEq(*tc_row_t.r, 10);
    AssertEq(tc_row_t.n[1][1], 'b');
    AssertEq(*local, 10);
    AssertEq(*inner, 30);
}

#pragma cccc suite end
