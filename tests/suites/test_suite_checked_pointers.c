// CCCC_FLAGS: --testing
// Suite: <cccc/checked.h> accesses that stay within their bounds. The checks
// must not change what the program computes or how often it evaluates.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <string.h>

struct pair {
    int x, y;
};

static int sum_count(int *p @array @count(n), int n) {
    int total = 0;
    for (int i = 0; i < n; i++)
        total += p[i];
    return total;
}

static int sum_bytes(int *p @array @byte_count(bytes), int bytes) {
    return p[0] + p[bytes / (int)sizeof(int) - 1];
}

static int sum_range(int *p @array @bounds(p, end), int *end) {
    int total = 0;
    while (p < end)
        total += *p++;
    return total;
}

static int reversed(int n, int * @array @count(n) p) {
    return p[n - 1] - p[0];
}

[[cccc::test]]
void test_parameters(void) {
    int v[4] = {1, 2, 3, 4};
    AssertEq(sum_count(v, 4), 10);
    AssertEq(sum_bytes(v, sizeof v), 5);
    AssertEq(sum_range(v, v + 4), 10);
    AssertEq(reversed(4, v), 3);
}

// The bounds are written on the prototype only.
static int from_prototype(int *p @array @count(n), int n);
static int from_prototype(int *q, int m) {
    return q[m - 1];
}

[[cccc::test]]
void test_prototype_bounds(void) {
    int v[2] = {1, 2};
    AssertEq(from_prototype(v, 2), 2);
}

static int global_buf[3] = {5, 6, 7};
int       *global_ptr @array @count(3) = global_buf;

[[cccc::test]]
void test_variables(void) {
    int v[3] = {1, 2, 3};
    int                        n       = 3;
    int *p @array @count(n)            = v;
    int *q @array @bounds(q, q + 3)    = v;
    static int *s @array @count(3);
    s = v;
    AssertEq(p[2] + q[2] + s[2] + global_ptr[2], 16);
}

struct buffer {
    int *data @array @count(len);
    char *name @ntarray @count(name_len);
    int len, name_len;
};

static int           g_calls;
static struct buffer g_buffer;

static struct buffer *the_buffer(void) {
    g_calls++;
    return &g_buffer;
}

[[cccc::test]]
void test_members(void) {
    int  v[3]    = {1, 2, 3};
    char text[4] = "abc";
    struct buffer b = {v, text, 3, 3};
    AssertEq(b.data[2], 3);
    AssertEq(b.name[3], 0);

    g_buffer = b;
    g_calls  = 0;
    AssertEq(the_buffer()->data[1], 2);
    AssertEq(g_calls, 1);

    struct buffer *many = &b;
    int            i    = 0;
    AssertEq((many + i++)->data[0], 1);
    AssertEq(i, 1);
}

static int g_args;

static int * @array @count(n) window(int *base, int n) {
    g_calls++;
    return base;
}

static int counted(int n) {
    g_args++;
    return n;
}

[[cccc::test]]
void test_return_bounds(void) {
    int v[3] = {1, 2, 3};
    g_calls = g_args = 0;
    AssertEq(window(v, counted(3))[2], 3);
    AssertEq(g_calls, 1);
    AssertEq(g_args, 1);
}

[[cccc::test]]
void test_updates(void) {
    int                   v[3] = {1, 2, 3};
    int *p @array @count(3) = v;
    int                   i    = 0;
    p[i++] += 10;
    AssertEq(i, 1);
    AssertEq(v[0], 11);
    p[1]++;
    --p[2];
    AssertEq(v[1] + v[2], 5);
    *p = 7;
    AssertEq(*p, 7);

    struct pair              pr     = {1, 2};
    struct pair *s @single = &pr;
    s->x += 4;
    s->y++;
    AssertEq(s->x * 10 + s->y, 53);
}

[[cccc::test]]
void test_stepping(void) {
    int                   v[3] = {1, 2, 3};
    int *p @array @bounds(v, v + 3) = v;
    AssertEq(*p++, 1);
    AssertEq(*p, 2);
    AssertEq(*++p, 3);

    // With a count, `*p++` is measured from the `p` it started with.
    int *q @array @count(1) = v;
    AssertEq(*q++, 1);

    struct buffer b = {v, 0, 3, 0};
    AssertEq(*b.data++, 1);
    AssertEq(b.data - v, 1);
}

[[cccc::test]]
void test_assignment_as_the_pointer(void) {
    int a[2] = {1, 2}, b[2] = {3, 4};
    int *p @array @count(2) = a;
    AssertEq(*(p = b), 3);
    AssertEq((p = a)[1], 2);
    AssertEq(*(p += 1), 2);
}

struct open {
    int *data @array;
};

static int * @array unbounded(int *p) {
    return p;
}

[[cccc::test]]
void test_arrays_without_bounds_are_left_alone(void) {
    int a[2] = {1, 2}, b[2] = {3, 4};
    AssertEq(unbounded(a)[1], 2);
    int *p @array = a;
    AssertEq(*(p = b), 3);
    AssertTrue(p == b);
    struct open u = {a};
    AssertEq(*u.data++, 1);
    AssertTrue(u.data == a + 1);
}

struct view {
    int *data @array @count(len);
    int len;
};

struct holder {
    struct view inner;
};

static int const_view(struct view *const v @single, int i) {
    return v->data[i];
}

static int const_holder(const struct holder *h @single) {
    return h->inner.data[1];
}

static int * @array @count(n) const_window(int *p, const int n) {
    return p;
}

[[cccc::test]]
void test_const_objects(void) {
    int a[2] = {1, 2};
    struct view   v = {a, 2};
    struct holder h = {{a, 2}};
    AssertEq(const_view(&v, 1), 2);
    AssertEq(const_holder(&h), 2);
    AssertEq(const_window(a, 2)[1], 2);
    char text[4]                  = "abc";
    char *const s @ntarray @count(3) = text;
    *s                            = 'x';
    AssertEq(text[0], 'x');
}

[[cccc::test]]
void test_assignment_between_members(void) {
    int x[2] = {1, 2}, y[2] = {3, 4};
    struct view a = {x, 2}, b = {y, 2};
    AssertEq(*(a.data = b.data), 3);
}

static int next_calls;

static struct view *next_view(struct view *v) {
    next_calls++;
    return v;
}

[[cccc::test]]
void test_assignment_to_a_computed_lvalue(void) {
    int x[2] = {1, 2}, y[2] = {3, 4};
    struct view v[2] = {{x, 2}, {x, 2}};
    AssertEq(*(next_view(v)->data = y), 3);
    AssertEq(next_calls, 1);
    int i = 0;
    AssertEq(*(v[i++].data = x), 1);
    AssertEq(i, 1);
}

static struct view shared_view;

struct frozen {
    int *const data @array @count(len);
    int len;
};

static struct frozen freeze(int *p) {
    struct frozen f = {p, 2};
    return f;
}

[[cccc::test]]
void test_block_calls_and_const_members(void) {
    static int a[2] = {1, 2};
    shared_view     = (struct view){a, 2};
    struct view views[1] = {shared_view};
    int (^index)(void) = ^{ return 0; };
    struct view (^copy)(void) = ^{ return shared_view; };
    int *(^first)(void) = ^{ return &a[0]; };
    AssertEq(views[index()].data[1], 2);
    AssertEq(copy().data[1], 2);
    AssertEq(const_window(first(), 2)[1], 2);
    AssertEq(freeze(a).data[1], 2);
    int n                   = 2;
    int *p @array @count(n) = a;
    int (^outer)(void) = ^{
        int inner(void) {
            return p[1];
        }
        return inner();
    };
    AssertEq(outer(), 2);
}

static int block_calls;

static int through_block(int *p @array @count(n), int n) {
    int (^read)(int) = ^(int i) { return p[i]; };
    int (^twice)(void) = ^{
        int (^inner)(void) = ^{ return p[1]; };
        return inner();
    };
    int local(void) {
        return p[0];
    }
    return read(1) + twice() + local();
}

[[cccc::test]]
void test_blocks_and_nested_functions(void) {
    static int a[2] = {1, 2};
    static struct view v = {a, 2};
    struct view *(^get)(void) = ^{
        block_calls++;
        return &v;
    };
    AssertEq(through_block(a, 2), 5);
    AssertEq(get()->data[1], 2);
    AssertEq(block_calls, 1);
}

[[cccc::test]]
void test_addresses_are_not_accesses(void) {
    int                   v[2] = {1, 2};
    int *p @array @count(2)    = v;
    AssertEq(&p[2] - v, 2);
    AssertEq((int)sizeof p[9], (int)sizeof(int));
}

[[cccc::test]]
void test_ntarray(void) {
    char                        text[4] = "abc";
    char *s @ntarray @count(3)          = text;
    AssertEq(s[3], 0);
    s[3] = 0;
    s[0] = 'x';
    AssertEq(strcmp(text, "xbc"), 0);
    AssertEq(s[1] = 'y', 'y');

    char *t @ntarray = text + 3;
    AssertEq(*t, 0);
}
