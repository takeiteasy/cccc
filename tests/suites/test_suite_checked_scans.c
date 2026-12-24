// CCCC_FLAGS: --testing
// Suite: how far an unbounded string was read is remembered, until something
// may have shortened it.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define TRAPS [[cccc::test(exit_code = 255)]]

struct text {
    char       *s @ntarray;
    char       *t @ntarray;
    struct text *next;
};

static char       *g @ntarray;
static struct text m, table[2];
static char        b[16];
static int         seen;

static void fill(void) { strcpy(b, "abcdefgh"); }
static int  cut(int c) { b[2] = 0; return c; }
static int  cut_first(char *s, int c) { s[2] = 0; return c; }
static int  same(int c) { return c; }
static void point(struct text *p) { p->s = b; }

// ---- Shortened behind a local, a global, a member and `p->s` ---------------

// Each reads b[6], runs `act`, then reads b[5].
#define EACH(name, act)                                                        \
    TRAPS void test_##name##_local(void) {                                     \
        char *s @ntarray = b;                                                  \
        fill();                                                                \
        seen = s[6];                                                           \
        act;                                                                   \
        seen = s[5];                                                           \
    }                                                                          \
    EACH_SHARED(name, act)
#define EACH_SHARED(name, act)                                                 \
    TRAPS void test_##name##_global(void) {                                    \
        fill();                                                                \
        g    = b;                                                              \
        seen = g[6];                                                           \
        act;                                                                   \
        seen = g[5];                                                           \
    }                                                                          \
    TRAPS void test_##name##_member(void) {                                    \
        fill();                                                                \
        m.s  = b;                                                              \
        seen = m.s[6];                                                         \
        act;                                                                   \
        seen = m.s[5];                                                         \
    }                                                                          \
    TRAPS void test_##name##_arrow(void) {                                     \
        struct text *p @single = &m;                                           \
        fill();                                                                \
        point(p);                                                              \
        seen = p->s[6];                                                        \
        act;                                                                   \
        seen = p->s[5];                                                        \
    }

struct block { char c[16]; };
struct bits { unsigned low : 16, mid : 8, high : 8; };

static char *alias = b;
static char *checked_alias @ntarray = b;
static volatile char *watched = b;

EACH(array_store, b[2] = 0)
EACH(pointer_store, alias[2] = 0)
EACH(checked_store, checked_alias[2] = 0)
EACH(volatile_store, watched[2] = 0)
EACH(bit_field_store, ((struct bits *)b)->mid = 0)
EACH(update, while (b[2]) b[2]--)
EACH(chained_store, alias[1] = b[2] = 0)
EACH(struct_store, *(struct block *)b = (struct block){"ab"})
EACH(memset, memset(b + 2, 0, 3))
EACH(memset_over_start, memset(b, 0, sizeof b))
EACH(strcpy, strcpy(alias, "ab"))
EACH(snprintf, snprintf(b, sizeof b, "%d", 12))
EACH(sprintf, sprintf(b, "%d", 12))
EACH(memcpy_builtin, __builtin_memcpy(b, "ab", 3))
EACH(strtok, (strtok(b, "c"), strtok(0, "e")))
EACH(atomic_store, __atomic_store_n(&b[2], 0, __ATOMIC_SEQ_CST))
EACH(value_reads_again, b[2] = same(b[1]) - b[1])
EACH_SHARED(own_call, cut(0))

TRAPS void test_call_after_its_arguments(void) {
    fill();
    g    = b;
    seen = cut(g[6]);
    seen = g[5];
}

TRAPS void test_passed_after_its_arguments(void) {
    char *s @ntarray = b;
    fill();
    seen = cut_first(s, s[6]);
    seen = s[5];
}

TRAPS void test_call_through_a_pointer(void) {
    int (*call)(int) = cut;
    fill();
    g    = b;
    seen = call(g[6]);
    seen = g[5];
}

TRAPS void test_in_a_loop(void) {
    fill();
    g = b;
    for (int i = 0; i < 6; i++) {
        seen = g[i];
        if (i == 4)
            b[2] = 0;
    }
}

TRAPS void test_reused_block(void) {
    char *old = malloc(8);
    strcpy(old, "abcdef");
    m.s  = old;
    seen = m.s[5];
    for (int i = 0; i < 64; i++) { // until the block comes round again
        free(old);
        char *new = malloc(8);
        strcpy(new, "ab");
        old = new;
        m.s = new;
        seen = m.s[4];
    }
}

TRAPS void test_spelled_otherwise(void) {
    struct text *p @single = &m, *q = &m;
    char         small[4]  = "ab";
    fill();
    p->s = b;
    seen = p->s[6];
    q->s = small;
    seen = p->s[3];
}

TRAPS void test_inside_an_initializer(void) {
    fill();
    g         = b;
    seen      = g[5];
    char x[4] = {({ b[2] = 0; 1; }), 2};
    seen      = g[4] + x[0];
}

TRAPS void test_passed_to_scanf(void) {
    char *s @ntarray = b;
    fill();
    seen = s[6];
    sscanf("ab", "%7s", s);
    seen = s[5];
}

TRAPS void test_overflow_result(void) {
    char *s @ntarray = b;
    fill();
    seen = s[6];
    __builtin_sub_overflow(b[2], b[2], &b[2]);
    seen = s[5];
}

TRAPS void test_passed_to_a_block(void) {
    char *s @ntarray      = b;
    void (^end)(char *) = ^(char *p) { p[2] = 0; };
    fill();
    seen = s[6];
    end(s);
    seen = s[5];
}

TRAPS void test_reused_storage(void) {
    for (int i = 0; i < 2; i++) {
        char text[5] = {'a', i ? 0 : 'b', 'c', 'd'};
        m.s          = text;
        seen         = m.s[i ? 2 : 3];
    }
}

TRAPS void test_plain_local(void) {
    char *s @ntarray = b;
    char *q          = s;
    fill();
    seen = q[6];
    b[2] = 0;
    seen = q[5];
}

TRAPS void test_wide(void) {
    static wchar_t w[8];
    static wchar_t *s @ntarray = w;
    wcscpy(w, L"abcdef");
    seen = s[5];
    w[2] = 0;
    seen = s[4];
}

TRAPS void test_pointers(void) {
    static char *words[4] = {"a", "b", "c", 0};
    char       **s @ntarray = words;
    AssertEq(s[2][0], 'c');
    words[1] = 0;
    seen     = s[2] != 0;
}

TRAPS void test_many_strings(void) {
    char *a @ntarray = b, *c @ntarray = b, *d @ntarray = b, *e @ntarray = b,
         *h @ntarray = b, *i @ntarray = b, *j @ntarray = b, *k @ntarray = b,
         *l @ntarray = b, *n @ntarray = b;
    fill();
    seen = a[6] + c[6] + d[6] + e[6] + h[6] + i[6] + j[6] + k[6] + l[6] + n[6];
    b[2] = 0;
    seen = n[5];
}

// ---- Still allowed ---------------------------------------------------------

[[cccc::test(return = 42)]]
int test_grows(void) {
    fill();
    g = m.s = b;
    b[2]    = 0;
    AssertEq(g[2] + m.s[2], 0);
    b[2] = 'c';
    strcat(b, "ij");
    AssertEq(g[9], 'j');
    AssertEq(m.s[9], 'j');
    return 42;
}

[[cccc::test(return = 42)]]
int test_moves_both_ways(void) {
    fill();
    g = b + 4;
    AssertEq(g[3], 'h');
    g -= 4;
    AssertEq(g[0], 'a');
    g += 7;
    AssertEq(*g, 'h');
    g++;
    AssertEq(*g, 0);
    return 42;
}

[[cccc::test(return = 42)]]
int test_shortened_then_read_within(void) {
    fill();
    g    = b;
    seen = g[6];
    b[4] = 0;
    AssertEq(g[3], 'd');
    AssertEq(g[4], 0);
    memset(b + 2, 0, 2);
    AssertEq(g[1], 'b');
    AssertEq(g[2], 0);
    return 42;
}

[[cccc::test(return = 42)]]
int test_two_members(void) {
    char other[8] = "xy";
    fill();
    struct text *p @single = &table[1];
    p->s = b;
    p->t = other;
    p->next = &table[0];
    p->next->s = other;
    AssertEq(p->s[7] + p->t[1] + p->next->s[1], 'h' + 'y' + 'y');
    p->t[1] = 0;
    AssertEq(p->s[7], 'h');
    AssertEq(p->t[1], 0);
    return 42;
}

static int length(struct text *p @single, int depth) {
    int n = 0;
    while (p->s[n])
        n++;
    return depth ? length(p, depth - 1) : n;
}

[[cccc::test(return = 42)]]
int test_printed_beside_it(void) {
    char *s @ntarray = b, hex[17];
    int   n          = 0;
    fill();
    for (int i = 0; s[i]; i++)
        n += sprintf(hex + 2 * i, "%02x", s[i]);
    AssertEq(n, 16);
    AssertEq(strcmp(hex, "6162636465666768"), 0);
    return 42;
}

[[cccc::test(return = 42)]]
int test_recursion(void) {
    fill();
    m.s = b;
    AssertEq(length(&m, 5), 8);
    return 42;
}

[[cccc::test(return = 42)]]
int test_values_kept(void) {
    char *s @ntarray = b;
    fill();
    seen  = s[6];
    int v = (b[3] = 'x');
    AssertEq(v, 'x');
    int i   = 1;
    b[i++]  = 'y';
    AssertEq(i, 2);
    AssertEq(b[1], 'y');
    AssertEq(b[2]++, 'c');
    AssertEq(b[2], 'd');
    s[4] = 0;
    AssertEq(s[4], 0);
    AssertEq(same(s[1]), 'y');
    return 42;
}

struct vec {
    int *data @array @count(len);
    int  len;
};
static struct vec v;

// A string beside it does not change what a late count is held to.
TRAPS void test_late_count_across_malloc(void) {
    fill();
    g      = b;
    v.data = malloc(2 * sizeof(int));
    for (int i = 0; i < 1; i++)
        seen = g[i];
    free(malloc(4));
    v.len     = 100;
    v.data[2] = 1;
}

TRAPS void test_allocation_still_sized(void) {
    fill();
    g = b;
    int n = 8;
    int *p @array @count(n) = malloc(same(g[0]) - 'a' + 4);
    seen = g[0] + p[1];
}
