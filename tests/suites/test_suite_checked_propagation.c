// CCCC_FLAGS: --testing
// Suite: a plain local takes the range of the checked pointer assigned to it,
// and is checked according to the last assignment that ran.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <stdint.h>

static int  g[4] = {1, 2, 3, 4};
static int *gp @array @count(2) = g;

struct node {
    struct node *next @array @count(links);
    int          links;
    int          value;
};

struct buf {
    int *data @array @count(len);
    int  len;
};

struct pair {
    int x, y;
};

int * @array @count(2) two(int *p) { return p; }

static int calls;
static int *counted(int *p) {
    calls++;
    return p;
}

// ---- Within the range ------------------------------------------------------

[[cccc::test]]
void test_copies_in_bounds(void) {
    int *q = gp;
    int *r = q + 1;
    int *s;
    s = r;
    AssertEq(q[0] + q[1] + r[0] + s[0], 7);
    int *t = two(g);
    AssertEq(t[1], 2);
    struct buf b = {g, 3};
    int       *d = b.data;
    AssertEq(d[2], 3);
    int *u = &gp[1];
    AssertEq(u[0], 2);
}

[[cccc::test]]
void test_moving_pointers(void) {
    int *p @array @count(4) = g;
    int *q   = p;
    int  sum = 0;
    for (int i = 0; i < 4; i++)
        sum += *q++;
    q -= 4;
    AssertEq(sum + q[3], 14);
    int *r = q++;
    AssertEq(r[0] + q[0], 3);
    int *x, *y;
    x = y = q;
    AssertEq(x[0] + y[0], 4);
    AssertEq(*(x = q + 1), 3);
}

// The right side reads through the local being assigned.
[[cccc::test]]
void test_walking_a_list(void) {
    struct node c = {0, 0, 3};
    struct node b = {&c, 1, 2};
    struct node a = {&b, 1, 1};
    struct node *first @array @count(1) = &a;
    int          sum = 0;
    for (struct node *n = first; n; n = n->links ? n->next : 0)
        sum += n->value;
    AssertEq(sum, 6);
}

[[cccc::test]]
void test_evaluates_once(void) {
    int *p @array @count(2) = g;
    int *q = p;
    calls  = 0;
    q      = counted(p);
    AssertEq(calls, 1);
    AssertEq(q[3], 4); // not from a checked pointer, so not checked
}

[[cccc::test]]
void test_latest_store_decides(void) {
    int *q = gp;
    q      = g;
    AssertEq(q[3], 4);
    for (int i = 0; i < 2; i++) {
        q = i ? g : gp;
        AssertEq(q[1], 2); // a conditional is not followed
    }
}

[[cccc::test]]
void test_string_walk(void) {
    char  text[4] = "abc";
    char *s @ntarray @count(3) = text;
    char *q = s;
    int   n = 0;
    while (*q) {
        q++;
        n++;
    }
    AssertEq(n, 3);
    q    = s;
    q[3] = 0;
    q[2] += 1;
    AssertEq(q[2], 'd');
}

[[cccc::test]]
void test_struct_through_ntarray(void) {
    int32_t  raw[3] = {0, 0, 0};
    int32_t *s @ntarray @count(2) = raw;
    struct pair *as = (struct pair *)s;
    as[0]           = (struct pair){5, 6};
    AssertEq(raw[0] + raw[1], 11);
}

// An @ntarray without bounds is followed as it walks, so a copy of it is not.
[[cccc::test]]
void test_unbounded_string_walk(void) {
    char  text[4] = "abc";
    char *s @ntarray = text;
    int   n = 0;
    for (char *q = s; *q; q++)
        n++;
    AssertEq(n, 3);
}

static char read_empty(char *s @ntarray @count(n), int n) {
    char *q = s;
    return q[0];
}

[[cccc::test]]
void test_empty_string(void) {
    char text[1] = "";
    AssertEq(read_empty(text, 0), 0);
}

[[cccc::test(exit_code = 255)]]
void test_negative_count_ntarray(void) {
    char text[4] = "abc";
    read_empty(text, -1);
}

[[cccc::test(exit_code = 255)]]
void test_reversed_bounds_ntarray(void) {
    char  text[4] = "abc";
    char *s @ntarray @bounds(text + 2, text) = text;
    char *q = s;
    (void)q[0];
}

[[cccc::test(exit_code = 255)]]
void test_single_source(void) {
    int *one @single = g;
    int *q = one;
    (void)q[1];
}

[[cccc::test(exit_code = 255)]]
void test_byte_count_source(void) {
    int *p @array @byte_count(8) = g;
    int *q = p;
    (void)q[2];
}

// Values the pass cannot follow stay unchecked.
[[cccc::test]]
void test_not_followed(void) {
    int *taken = gp, **alias = &taken;
    AssertEq(taken[3] + (*alias)[2], 7);
    static int *kept;
    kept = gp;
    AssertEq(kept[3], 4);
    int *volatile v = gp;
    AssertEq(v[3], 4);
    int *seen       = gp;
    void (^move)(void) = ^{ (void)seen; };
    move();
    AssertEq(seen[3], 4);
}

// ---- Outside the range -----------------------------------------------------

[[cccc::test(exit_code = 255)]]
void test_copy_oob(void) {
    int *q = gp;
    (void)q[2];
}

[[cccc::test(exit_code = 255)]]
void test_chain_oob(void) {
    int *q = gp + 1;
    int *r = q;
    (void)r[1];
}

[[cccc::test(exit_code = 255)]]
void test_before_the_start(void) {
    int *q = gp + 1;
    (void)q[-2];
}

[[cccc::test(exit_code = 255)]]
void test_self_step_keeps_range(void) {
    int *q = gp;
    q      = 1 + q;
    q += 1;
    (void)*q;
}

[[cccc::test(exit_code = 255)]]
void test_range_is_taken_at_the_copy(void) {
    struct buf b = {g, 2};
    int       *d = b.data;
    b.len        = 4;
    (void)d[2];
}

[[cccc::test(exit_code = 255)]]
void test_return_bounds(void) {
    int *q = two(g);
    (void)q[2];
}

[[cccc::test(exit_code = 255)]]
void test_stored_on_one_path(void) {
    int *q = g;
    for (int i = 0; i < 3; i++) {
        if (i == 1)
            q = gp;
        (void)q[2];
    }
}

// A count that is no range traps at the access, not at the copy. `counted`
// gives a pointer of unknown range, so the call itself is not checked.
static int reads_after_copy(int *p @array @count(n), int n, int read) {
    int *q = p;
    return read ? q[0] : 7;
}

[[cccc::test]]
void test_copy_does_not_trap(void) {
    AssertEq(reads_after_copy(counted(g), -1, 0), 7);
}

[[cccc::test(exit_code = 255)]]
void test_negative_count_access(void) {
    reads_after_copy(counted(g), -1, 1);
}

[[cccc::test(exit_code = 255)]]
void test_reversed_bounds(void) {
    int *p @array @bounds(g + 2, g) = g;
    int *q = p;
    (void)q[0];
}

[[cccc::test(exit_code = 255)]]
void test_terminator_store(void) {
    char  text[4] = "abc";
    char *s @ntarray @count(3) = text;
    char *q = s;
    q[3]    = 'x';
}

[[cccc::test(exit_code = 255)]]
void test_terminator_update(void) {
    char  text[4] = "abc";
    char *s @ntarray @count(3) = text;
    char *q = s;
    q[3] += 1;
}

[[cccc::test(exit_code = 255)]]
void test_past_the_terminator(void) {
    char  text[4] = "abc";
    char *s @ntarray @count(3) = text;
    char *q = s;
    (void)q[4];
}
