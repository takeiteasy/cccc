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

int global = 100;

struct tc_compound_assign_comprehensive_Point {
    int x;
    int y;
};

// [from ticket #960]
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

// [from ticket #962, found while investigating #961]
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
// LDR_INDEX/STR_INDEX opcodes. Two distinct codegen bugs lived here (#581):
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
    // Ticket #960's exact repro: compound literal, designator on an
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
    // -- the shape that already worked before #962 (targeting the union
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

#pragma cccc suite end
