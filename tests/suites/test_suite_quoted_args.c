// Suite: `$1` in quoted code acts as the argument written in its place.
#include <cccc/testing.h>
#include <cccc/reflection.h>

typedef struct { int a, b, c, d, e; } Big;

#pragma cccc comptime begin

@comptime Node *PLUS(Node *v) { return Quote("($1 + 0)", v); }
@comptime Node *SHIFT(Node *v) { return Quote("($1 << 13)", v); }
@comptime Node *SIZE(Node *v) { return Quote("(int)sizeof($1 + 0)", v); }
@comptime Node *GENERIC(Node *v) {
    return Quote("_Generic($1, int: $1, long: $1 + 1, default: $1 + 2)", v);
}
@comptime Node *IS_NULL(Node *v) { return Quote("is_null($1)", v); }
@comptime Node *POINTER(Node *v) { return Quote("({ int *p = $1; p == 0; })", v); }
@comptime Node *LENGTH(Node *v) {
    return Quote("({ static int a[$1]; (int)(sizeof a / sizeof *a); })", v);
}
@comptime Node *CASE(Node *x, Node *v) {
    return Quote("({ int r = 0; switch ($1) { case $2: r = 1; break; default: r = 2; } r; })", x, v);
}
@comptime Node *INITIAL(Node *v) { return Quote("({ static int s = $1 * 2; s; })", v); }
@comptime Node *ADD_TO(Node *v) { return Quote("($1 += 2)", v); }

@comptime Node *BLOCK(Node *v) { return Quote("(^{ return $1; })()", v); }
@comptime Node *BLOCK_TWICE(Node *v) {
    return Quote("((^{ int m = $1; return m + $1; })() * 100 + $1)", v);
}

@comptime Node *TWICE(Node *v) { return Quote("($1 + $1 * 100)", v); }
@comptime Node *NESTED(Node *v) { return Quote("TWICE(PLUS($1))", v); }
@comptime Node *TWO_QUOTES(Node *v) {
    Node *a = Quote("$1", v);
    Node *b = Quote("$1 * 100", v);
    return Quote("($1 + $2)", a, b);
}
@comptime Node *BY_VALUE(Node *v) { return Quote("combine($1, $1)", v); }
@comptime Node *OWN_LABEL(Node *v) {
    return Quote("({ int k = 0; done: k++; if (k < 3) goto done; k * 1000 + $1 + $1; })", v);
}
@comptime Node *ONCE(Node *v) {
    return Quote("({ typeof($1) t = $1; t; })", v);
}
@comptime Node *READ_Q(void) { return Quote("q"); }
@comptime Node *CHAIN(Node *v) {
    Node *sum = v;
    for (int i = 0; i < 200; i++)
        sum = Quote("$1 + $2", sum, v);
    return sum;
}

#pragma cccc comptime end

static int is_null(int *p) { return p == 0; }
static int combine(Big a, Big b) { return a.e * 100 + b.e; }

static int count;
static int next(void) { return ++count; }
static Big make(void) { count++; return (Big){.e = count}; }

struct Bits {
    unsigned  a : 3;
    long long b : 20;
};

#pragma cccc suite begin "quoted_args"

[[cccc::test]]
void test_bitfields_promote(void) {
    struct Bits s = {5, -9};
    AssertEq(PLUS(s.b), -9);
    AssertEq(SIZE(s.b), 4);
    AssertEq(SHIFT(s.b), s.b << 13);
    AssertEq(TWICE(s.a), 505);
    AssertEq((int)ADD_TO(s.a), 7);
}

[[cccc::test]]
void test_null_pointer_constants(void) {
    AssertEq(IS_NULL(0), 1);
    AssertEq(IS_NULL(0L), 1);
    AssertEq(IS_NULL(1 - 1), 1);
    AssertEq(IS_NULL(nullptr), 1);
    AssertEq(POINTER(0), 1);
}

[[cccc::test]]
void test_constants(void) {
    int x = 3;
    AssertEq(LENGTH(3), 3);
    AssertEq(LENGTH(2 * 4), 8);
    AssertEq(CASE(x, 3), 1);
    AssertEq(CASE(x, 1 + 1), 2);
    AssertEq(INITIAL(21), 42);
}

[[cccc::test]]
void test_generic_selection(void) {
    AssertEq(GENERIC(1), 1);
    AssertEq(GENERIC(1L), 2);
    AssertEq(GENERIC(1u), 3);
}

[[cccc::test]]
void test_in_a_block(void) {
    int         x = 5, y = 7;
    struct Bits s = {5, -9};
    AssertEq(BLOCK(x + y), 12);
    AssertEq(BLOCK((int)s.a), 5);
    AssertEq(BLOCK_TWICE(x), 1005);
    count = 0;
    AssertEq(BLOCK(next()), 1);
}

[[cccc::test]]
void test_in_a_block_with_locals(void) {
    int x = 5;
    AssertEq(BLOCK(({ int q = x; q; })), 5);
    AssertEq(BLOCK(((int){x})), 5);
    AssertEq(BLOCK(({ int v[x]; v[4] = 4; v[4] + (int)sizeof v; })), 24);
    AssertEq(BLOCK_TWICE(({ int q = 0; for (;;) { if (q++ > 2) break; } q; })), 804);
    count = 0;
    AssertEq(BLOCK(make().e), 1);
}

[[cccc::test]]
void test_loops_used_twice(void) {
    AssertEq(TWICE(({ int q = 0; for (;;) { if (q++ > 2) break; } q; })), 404);
    AssertEq(TWICE(({ int q = 0; while (q < 5) { q++; if (q == 2) continue; } q; })), 505);
    AssertEq(TWICE(({ int q = 0; do { q += 3; } while (q < 8); q; })), 909);
    AssertEq(TWICE(({
                 int t = 0;
                 for (int i = 0; i < 4; i++)
                     for (int j = 0; j < 9; j++) {
                         if (j > i)
                             break;
                         t++;
                     }
                 t;
             })), 1010);
}

[[cccc::test]]
void test_jumps_used_twice(void) {
    int x = 5;
    AssertEq(TWICE(({ int q; switch (x) { case 5: q = 2; break; default: q = 1; } q; })), 202);
    AssertEq(TWICE(({ int k = 0; again: if (k++ < 2) goto again; k; })), 303);
}

[[cccc::test]]
void test_used_by_two_quotes(void) {
    AssertEq(TWO_QUOTES(({ int q = 0; for (;;) { if (q++ > 2) break; } q; })), 404);
    AssertEq(NESTED(({ int q = 0; for (;;) { if (q++ > 2) break; } q; })), 404);
}

[[cccc::test]]
void test_side_effects_once_per_use(void) {
    count = 0;
    AssertEq(TWICE(next()), 201);
    AssertEq(count, 2);
    count = 0;
    AssertEq(BY_VALUE(({ Big t = make(); t; })), 102);
    count = 0;
    AssertEq(BY_VALUE(((Big){.e = next()})), 102);
}

// The template has a label of the same name.
static int leaves(int limit) {
    int seen = 0;
    int r    = OWN_LABEL(({
        for (;;)
            if (++seen >= limit)
                break;
        if (seen > 3)
            goto done;
        seen;
    }));
    return r;
done:
    return -seen;
}

[[cccc::test]]
void test_jump_out_of_the_argument(void) {
    AssertEq(leaves(2), 3005);
    AssertEq(leaves(9), -9);
}

// typeof() does not use its operand, so nothing has to be copied.
[[cccc::test]]
void test_macros_in_the_argument(void) {
    count = 0;
    AssertEq(TWICE(({ int q = next(); READ_Q(); })), 201);
    count = 0;
    AssertEq(TWICE(({ int q = next(); while (q > 50) q--; { int q = 9; q++; } READ_Q(); })), 201);
    count = 0;
    AssertEq(BLOCK(({ int q = next(); (int)READ_Q(); })), 1);
    int q = 7;
    AssertEq(TWICE(READ_Q()), 707);
}

static int cleaned;
static void clean(int *v) { cleaned = cleaned * 10 + *v; }

static int leave_loop(void) {
    int r = 0;
    for (int i = 0; i < 2; i++) {
        @cleanup(clean) int before = 6;
        r = TWICE(({ @cleanup(clean) int q = next(); if (q == 2) break; q; }));
        @cleanup(clean) int after = 4;
        (void)after;
    }
    return r;
}

[[cccc::test]]
void test_jump_out_runs_cleanups_once(void) {
    count = cleaned = 0;
    AssertEq(leave_loop(), 0);
    AssertEq(cleaned, 126);
}

[[cccc::test]]
void test_typeof_is_no_use(void) {
    AssertEq(ONCE(({ static int z; for (;;) if (z++ > 2) break; z; })), 4);
}

[[cccc::test]]
void test_chain_of_quotes(void) {
    int x = 2;
    AssertEq(CHAIN(x), 402);
}

#pragma cccc suite end
