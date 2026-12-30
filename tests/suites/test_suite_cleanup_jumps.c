// Suite: jumps run the cleanups of exactly the variables they leave behind.
#include <cccc/testing.h>
#include <cccc/reflection.h>
#include <string.h>

typedef struct { int a, b; } Pair;

static char trace[64];
static int  used;

static void note(int *p) { trace[used++] = (char)('0' + *p); }
static void note_row(void *p) { note(p); }
#define CLEAN __attribute__((cleanup(note)))
// Quoted code does not expand macros.
#define GUARDED "__attribute__((cleanup(note)))"
#define EXPECT_TRACE(call, want)                                               \
    do {                                                                       \
        memset(trace, 0, sizeof trace);                                        \
        used = 0;                                                              \
        call;                                                                  \
        AssertStrEq(trace, want);                                              \
    } while (0)

#pragma cccc comptime begin

@comptime Node *GUARD(Node *v) { return Quote("({ int t " GUARDED " = 5; $1; })", v); }
@comptime Node *GUARD_LATE(Node *v) {
    return Quote("({ int t " GUARDED " = 5; int r = $1; int u " GUARDED " = 6; r; })", v);
}
@comptime Node *GUARD_LOOP(Node *v) {
    return Quote("({ for (int i = 0; i < 9; i++) { int t " GUARDED " = i;"
                 " if (i == 0) continue; if (i == 1) break; $1; } 0; })", v);
}
@comptime Node *OWN_SWITCH(Node *v) {
    return Quote("({ int r = 0; switch ($1) { case 1: r = 7; break; } r; })", v);
}
@comptime Node *OWN_LABEL(Node *v) {
    return Quote("({ int k = 0; more: if (k++ < $1) goto more; k; })", v);
}
@comptime Node *LEAVE(Node *v) {
    return Quote("({ int t " GUARDED " = 5; if ($1) goto out; 0; })", v);
}
@comptime Node *TWICE(Node *v) { return Quote("($1 + $1)", v); }
@comptime Node *COPIED(Node *v) {
    return Quote("({ $1; $2; })", v, CopyNode(v));
}

@comptime Node *SAME(Node *v) { return v; }
@comptime Node *TWO_GUARDS(Node *v) { return Quote("GUARD(GUARD($1))", v); }

#pragma cccc comptime end

#pragma cccc suite begin "cleanup_jumps"

static int out_return(int c) { return GUARD(({ if (c) return 1; 2; })); }
static void out_break(void) {
    int a CLEAN = 1;
    for (;;) { int b CLEAN = 2; GUARD(({ if (a) break; 1; })); }
}
static void out_continue(void) {
    int a CLEAN = 1;
    for (int i = 0; i < 2; i++) { int b CLEAN = 2; GUARD(({ if (a) continue; 1; })); }
}
static void out_goto(void) {
    int a CLEAN = 1;
    { int b CLEAN = 2; GUARD(({ if (a) goto out; 1; })); }
    out:;
}
static int own_vars(int c) {
    int a CLEAN = 1;
    return GUARD(({ int z CLEAN = 7; if (c) return 3; z; }));
}
static int not_yet(int c) { return GUARD_LATE(({ if (c) return 3; 4; })); }

[[cccc::test]]
void test_jump_out_of_argument(void) {
    EXPECT_TRACE(AssertEq(out_return(1), 1), "5");
    EXPECT_TRACE(AssertEq(out_return(0), 2), "5");
    EXPECT_TRACE(out_break(), "521");
    EXPECT_TRACE(out_continue(), "52521");
    EXPECT_TRACE(out_goto(), "521");
    EXPECT_TRACE(AssertEq(own_vars(1), 3), "751");
    EXPECT_TRACE(AssertEq(own_vars(0), 7), "751");
    EXPECT_TRACE(AssertEq(not_yet(1), 3), "5");
    EXPECT_TRACE(AssertEq(not_yet(0), 4), "65");
}

static void template_loop(void) { int a CLEAN = 8; GUARD_LOOP(used += 0); }
static int template_switch(int x) { int a CLEAN = 8; return OWN_SWITCH(x); }
static int template_label(void) { int a CLEAN = 8; return OWN_LABEL(2); }
static void template_goto(int c) {
    int a CLEAN = 1;
    { int b CLEAN = 2; LEAVE(c); b = 3; }
    a = 4;
    out:;
}

[[cccc::test]]
void test_jump_inside_template(void) {
    EXPECT_TRACE(template_loop(), "018");
    EXPECT_TRACE(AssertEq(template_switch(1), 7), "8");
    EXPECT_TRACE(AssertEq(template_switch(2), 0), "8");
    EXPECT_TRACE(AssertEq(template_label(), 3), "8");
    EXPECT_TRACE(template_goto(1), "521");
    EXPECT_TRACE(template_goto(0), "534");
}

static int twice(int c) {
    int a CLEAN = 1;
    return TWICE(({ int b CLEAN = 2 + used; if (used > c) return 9; 3; }));
}
static int copied(int c) {
    int a CLEAN = 1;
    COPIED(({ int b CLEAN = 2 + used; if (used > c) return 9; 3; }));
    return 0;
}

[[cccc::test]]
void test_copies_of_an_argument(void) {
    EXPECT_TRACE(AssertEq(twice(5), 6), "231");
    EXPECT_TRACE(AssertEq(twice(0), 9), "231");
    EXPECT_TRACE(AssertEq(copied(5), 0), "231");
    EXPECT_TRACE(AssertEq(copied(0), 9), "231");
}

static void back_between(void) {
    int n = 0, a CLEAN = 1;
    again:;
    int b CLEAN = 2;
    if (n++ < 2) goto again;
}
static void back_and_forth(void) {
    int n = 0, a CLEAN = 1;
    again: { int w CLEAN = 9; }
    int b CLEAN = 6;
    { int c CLEAN = 7; if (n++ < 2) goto again; }
    int d CLEAN = 8;
}
static void siblings(void) {
    { int a CLEAN = 1; goto other; }
    { int b; other: b = 2; int c CLEAN = 3; }
}
static void for_variable(void) {
    for (int i CLEAN = 0; i < 4; i++) {
        int k CLEAN = 5 + i;
        if (i == 1) continue;
        if (i == 2) break;
    }
}
static void vla_again(int n) {
    again:;
    int v[n] __attribute__((cleanup(note_row)));
    v[0] = n;
    if (--n) goto again;
}

[[cccc::test]]
void test_plain_jumps(void) {
    EXPECT_TRACE(back_between(), "2221");
    EXPECT_TRACE(back_and_forth(), "9769769" "7861");
    EXPECT_TRACE(siblings(), "13");
    EXPECT_TRACE(for_variable(), "5672");
    EXPECT_TRACE(vla_again(3), "321");
}

typedef struct { int a, b, c; double d; } Big;
static Big  big(int a) { return (Big){a, 2, 3, 4.5}; }
static void nothing(void) {}

[[cccc::test]]
void test_macro_call_as_the_value(void) {
    Big    b;
    double d;
    int    k, list[3] = {1, 2, 3};
    const char *s;
    EXPECT_TRACE(k = GUARD(GUARD(7)), "55");
    AssertEq(k, 7);
    EXPECT_TRACE(k = TWO_GUARDS(k), "55");
    AssertEq(k, 7);
    EXPECT_TRACE(b = GUARD(GUARD(big(7))), "55");
    AssertEq(b.a, 7);
    AssertTrue(b.d == 4.5);
    EXPECT_TRACE(d = GUARD(GUARD(1.5)) + 1, "55");
    AssertTrue(d == 2.5);
    EXPECT_TRACE(s = GUARD(GUARD("abc")), "55");
    AssertStrEq(s, "abc");
    EXPECT_TRACE(GUARD(GUARD(nothing())), "55");
    EXPECT_TRACE(k = ({ int t CLEAN = 6; SAME(k) + SAME(2); }), "6");
    AssertEq(k, 9);
    EXPECT_TRACE(k = ({ int t CLEAN = 6; SAME(list); })[2], "6");
    AssertEq(k, 3);
    EXPECT_TRACE(({ int t CLEAN = 6; SAME(nothing()); }), "6");
}

static int init_return(int c) {
    int a CLEAN = 1, t CLEAN = ({ if (c) return 9; 5; });
    return t;
}
static void init_loop(int c) {
    for (int i = 0; i < 2; i++) {
        const int t CLEAN = ({ if (c == 1) break; if (c == 2) continue; i; });
        int u CLEAN = 9;
    }
}
static void init_goto(int c) {
    { Pair p __attribute__((cleanup(note_row))) = {({ if (c) goto out; 5; }), 4}; }
    out:;
}
static void init_for(int c) {
    for (int i CLEAN = ({ if (c) return; 0; }), n = 2; i < n; i++) { int k CLEAN = 7; }
}
static void init_for_several(int c) {
    for (int i CLEAN = 7, j CLEAN = ({ if (c) return; 9; }), k CLEAN = 3; i < 8; i++) {}
}
static void init_vla(int n, int c) {
    int v[n] __attribute__((cleanup(note_row)));
    v[0] = 4;
    int w[n] __attribute__((cleanup(note_row))) = {};
    w[0] = ({ if (c) return; 2; });
}
static int init_nested(int c) {
    int t CLEAN = ({ int z CLEAN = 2; if (c) return 9; z + 1; });
    int u CLEAN = ({ int s = 0; for (;;) if (s++ > 3) break; s; });
    return u;
}

[[cccc::test]]
void test_jump_out_of_initializer(void) {
    EXPECT_TRACE(AssertEq(init_return(1), 9), "1");
    EXPECT_TRACE(AssertEq(init_return(0), 5), "51");
    EXPECT_TRACE(init_loop(0), "9091");
    EXPECT_TRACE(init_loop(1), "");
    EXPECT_TRACE(init_loop(2), "");
    EXPECT_TRACE(init_goto(1), "");
    EXPECT_TRACE(init_goto(0), "5");
    EXPECT_TRACE(init_for(1), "");
    EXPECT_TRACE(init_for(0), "772");
    EXPECT_TRACE(init_for_several(1), "7");
    EXPECT_TRACE(init_for_several(0), "398");
    EXPECT_TRACE(init_vla(3, 0), "24");
    EXPECT_TRACE(init_vla(3, 1), "04");
    EXPECT_TRACE(AssertEq(init_nested(1), 9), "2");
    EXPECT_TRACE(AssertEq(init_nested(0), 5), "253");
}

#pragma cccc suite end
