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

static int first_of(int *p @array @count(3)) {
    return p[0];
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

// ---- Chosen pointers and parameters -----------------------------------------

static int small[2] = {1, 2}, large[4] = {3, 4, 5, 6};
static int *two_p @array @count(2) = small;
static int *four_p @array @count(4) = large;

static int reassigned(int *q, int w, int at) {
    if (w)
        q = two_p;
    return q[at];
}

static int prototyped(int *q @array @count(4), int w);
static int prototyped(int *q, int w) {
    if (w)
        q = two_p;
    return q[3];
}

static int chosen(int c, int at) {
    int *q = c ? two_p : four_p;
    return q[at];
}

[[cccc::test]]
void test_chosen_pointers(void) {
    int c = 1;
    AssertEq(chosen(0, 3) + chosen(1, 1), 8);
    AssertEq((c ? four_p : two_p)[3], 6);
    int *n = !c ? two_p : 0;
    AssertEq(n == 0, 1);
    int *m = !c ? two_p : !c ? two_p : four_p;
    AssertEq(m[3], 6);
    int *e = two_p ?: four_p;
    AssertEq(e[1], 2);
    int *t = ({
        int k = 1;
        four_p + k;
    });
    AssertEq(t[2], 6);
    // An unknown value chosen is not checked.
    int *u = c ? large : two_p;
    AssertEq(u[3], 6);
    int picks  = 0;
    int *once  = picks++ ? two_p : four_p;
    AssertEq(once[3] + picks, 7);
}

[[cccc::test]]
void test_plain_parameters(void) {
    AssertEq(reassigned(large, 0, 3), 6);
    AssertEq(reassigned(large, 1, 1), 2);
}

[[cccc::test(exit_code = 255)]]
void test_chosen_local(void) {
    (void)chosen(1, 3);
}

[[cccc::test(exit_code = 255)]]
void test_chosen_access(void) {
    int c = 1;
    (void)(c ? two_p : four_p)[3];
}

[[cccc::test(exit_code = 255)]]
void test_chosen_nested(void) {
    int  c = 1;
    int *q = !c ? four_p : c ? two_p : four_p;
    (void)q[3];
}

[[cccc::test(exit_code = 255)]]
void test_chosen_or_else(void) {
    int *q = two_p ?: four_p;
    (void)q[3];
}

[[cccc::test(exit_code = 255)]]
void test_chosen_statement(void) {
    int *q = ({
        int k = 1;
        two_p + k;
    });
    (void)q[1];
}

[[cccc::test(exit_code = 255)]]
void test_chosen_argument(void) {
    int c = 1;
    (void)first_of(c ? two_p : four_p);
}

[[cccc::test(exit_code = 255)]]
void test_reassigned_parameter(void) {
    (void)reassigned(large, 1, 3);
}

// The prototype's bounds make the parameter a checked one.
[[cccc::test(exit_code = 255)]]
void test_prototyped_parameter(void) {
    (void)prototyped(large, 1);
}

static int bumps;
static int bump(void) {
    bumps++;
    return 1;
}

struct vec {
    int *data @array @count(len);
    int  len;
};

[[cccc::test]]
void test_writes_through_a_choice(void) {
    int a[4] = {1, 2, 3, 4}, b[4] = {5, 6, 7, 8};
    int *x @array @count(4) = a;
    int *y @array @count(4) = b;
    (bump() ? x : y)[1] += 10;
    (bump() ? x : y)[2]++;
    ++(!bump() ? x : y)[3];
    AssertEq(a[1] + a[2] + b[3], 12 + 4 + 9);
    AssertEq(bumps, 3);
    struct pair ps[2] = {{1, 2}, {3, 4}};
    struct pair *f @array @count(1) = ps;
    struct pair *s @array @count(1) = ps + 1;
    (bump() ? f : s)->y += 5;
    AssertEq(ps[0].y, 7);
    AssertEq(bumps, 4);
}

[[cccc::test]]
void test_choice_into_members(void) {
    int        c = 1;
    struct vec s = {0, 0};
    s.data       = c ? four_p : two_p;
    s.len        = 4;
    AssertEq(s.data[3], 6);
    struct vec v = {c ? four_p : two_p, 4};
    AssertEq(v.data[3], 6);
    int *other = 0;
    s.data     = two_p;
    other      = c ? four_p : two_p;
    s.len      = 2;
    AssertEq(other[3] + s.data[1], 8);
    AssertEq(first_of(c ? four_p : large), 3);
}

[[cccc::test]]
void test_terminated_choice(void) {
    char t[4] = "abc", u[4] = "xyz";
    char *p @ntarray @count(3) = t;
    char *q @ntarray @count(3) = u;
    int c = 1;
    (c ? p : q)[3] = 0;
    AssertEq((c ? p : q)[3], 0);
    char *r = c ? p : q;
    r[3]    = 0;
    AssertEq(r[3], 0);
}

[[cccc::test(exit_code = 255)]]
void test_compound_through_choice(void) {
    int c = 1;
    (c ? two_p : four_p)[2] += 1;
}

[[cccc::test(exit_code = 255)]]
void test_increment_through_choice(void) {
    int c = 0;
    (c ? four_p : two_p)[2]++;
}

[[cccc::test(exit_code = 255)]]
void test_member_through_choice(void) {
    struct pair ps[2] = {{1, 2}, {3, 4}};
    struct pair *f @array @count(1) = ps;
    struct pair *s @array @count(1) = ps + 1;
    int c = 1;
    (c ? f : s)[1].y = 0;
}

[[cccc::test(exit_code = 255)]]
void test_terminator_through_choice(void) {
    char t[4] = "abc";
    char *p @ntarray @count(3) = t;
    int c = 1;
    (c ? p : p)[3] = 'x';
}

[[cccc::test(exit_code = 255)]]
void test_choice_member_store(void) {
    int        c = 1;
    struct vec s = {0, 0};
    s.data       = c ? two_p : four_p;
    s.len        = 3;
}

[[cccc::test(exit_code = 255)]]
void test_choice_member_init(void) {
    int        c = 1;
    struct vec v = {c ? two_p : four_p, 3};
    (void)v;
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
