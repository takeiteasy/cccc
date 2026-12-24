// CCCC_FLAGS: --testing
// Suite: the bounds a declaration claims are checked against the range of the
// pointer moved into it, at calls, returns and stores, and by the bounds casts.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define TRAPS [[cccc::test(exit_code = 255)]]

static int g[4]    = {1, 2, 3, 4};
static int two[2]  = {5, 6};
static int *s2 @array @count(2) = two;

struct vec {
    int *data @array @count(len);
    int  flags;
    int  len;
};

struct span {
    char *at @array @bounds(at, end);
    char *end;
};

struct tail {
    int n;
    int data[];
};

struct holder {
    int len;
    int data[2];
};

static void sink(int *p @array @count(n), int n) {
    (void)p;
    (void)n;
}

static void sink_bytes(void *p @array @byte_count(n), int n) {
    (void)p;
    (void)n;
}

static void sink_bounds(int *p @array @bounds(p, end), int *end) {
    (void)p;
    (void)end;
}

static void one(int *p @single) { (void)p; }

static void text(char *s @ntarray @count(n), int n) {
    (void)s;
    (void)n;
}

static int *opaque(int *p) { return p; }

int * @array @count(n) window(int *base @array @count(4), int n) {
    return base;
}

int * @array @count(n) drain(int *src @array @count(2), int n) {
    int last = n;
    while (n--)
        ;
    (void)last;
    return src;
}

int * @array @count(2) head(void) { return two; }

static struct holder make_holder(void) {
    struct holder h = {0, {0, 0}};
    return h;
}

static int extern_int;

union pick {
    int small[2];
    int big[4];
};

// ---- Calls ------------------------------------------------------------------

[[cccc::test]]
void test_calls_that_fit(void) {
    int  local[4] = {0};
    int  x        = 0;
    int *p @array @count(4) = g;
    sink(p, 4);
    sink(p + 1, 3);
    sink(local, 4);
    sink(&local[2], 2);
    sink(&x, 1);
    sink(s2, 2);
    sink(head(), 2);
    sink(p, 0);
    sink(0, 8);
    sink_bytes(local, 16);
    sink_bounds(p, p + 4);
    one(p);
    one(0);
    text("abc", 3);
    sink(opaque(local), 100); // an unknown source is trusted
    int *heap = malloc(sizeof(int));
    sink(heap, 1); // an allocation has its own size
    free(heap);
}

TRAPS void test_call_checked_pointer(void) { sink(s2, 8); }
TRAPS void test_call_offset(void) {
    int *p @array @count(4) = g;
    sink(p + 2, 3);
}
TRAPS void test_call_array(void) {
    int local[2] = {0};
    sink(local, 8);
}
TRAPS void test_call_object(void) {
    int x = 0;
    sink(&x, 2);
}
TRAPS void test_call_bytes(void) {
    int local[2] = {0};
    sink_bytes(local, 9);
}
TRAPS void test_call_bounds(void) {
    int local[2] = {0};
    sink_bounds(local, local + 3);
}
TRAPS void test_call_single_past_end(void) { one(s2 + 2); }
TRAPS void test_call_from_return(void) { sink(head(), 3); }
TRAPS void test_call_negative(void) { sink(s2, -1); }
TRAPS void test_call_terminator_fits(void) {
    char t[3] = "ab";
    text(t, 3); // the terminator needs a fourth
}
TRAPS void test_call_ntarray_into_array(void) {
    char t[4]           = "abc";
    char *s @ntarray @count(3) = t;
    sink_bytes(s, 4);
}
TRAPS void test_call_string(void) { text("ab", 3); }

static int calls;
static int next_count(void) { return ++calls; }
static void pair_of(int *p @array @count(a), int a, int b) {
    (void)p;
    AssertEq(a, 1);
    AssertEq(b, 2);
}
static void narrow(int *p @array @count(n), unsigned char n, ...) { (void)p; }
struct two {
    int a, b;
};
static int sum_two(int *p @single, struct two t) { return *p + t.a + t.b; }

[[cccc::test]]
void test_arguments_are_evaluated_once(void) {
    int i = 0;
    sink(g, i++);
    AssertEq(i, 1);
    calls = 0;
    pair_of(g, next_count(), next_count());
    AssertEq(calls, 2);
    narrow(s2, 258, 1, 2); // the parameter gets 2
    AssertEq(sum_two(g, (struct two){2, 3}), 6);
    int *p = g;
    int *q @array @count(4) = g;
    p                       = q;
    sink(p++, 4);
    AssertEq(*p, 2);
}

// ---- Returns ----------------------------------------------------------------

[[cccc::test]]
void test_returns_that_fit(void) {
    AssertEq(window(g, 4)[3], 4);
    AssertEq(drain(s2, 2)[1], 6);
}

TRAPS void test_return_too_small(void) { window(g, 8); }
TRAPS void test_return_entry_value(void) { drain(s2, 3); }

// ---- Variables --------------------------------------------------------------

[[cccc::test]]
void test_variables_that_fit(void) {
    int *a @array @count(2) = s2;
    int *b @array @count(4) = g;
    int *c @array @count(3);
    c = b + 1;
    a = 0;
    static int *kept @array @count(2);
    kept = g;
    AssertEq(c[0] + kept[0], 3);
    int  n = 2;
    int *d @array @count(n) = g;
    d                       = g;
    n                       = 4;
    AssertEq(d[3], 4);
}

TRAPS void test_variable_init(void) { int *t @array @count(8) = s2; (void)t; }
TRAPS void test_variable_assign(void) {
    int *t @array @count(3);
    t = two;
}
TRAPS void test_variable_in_expression(void) {
    int *t @array @count(3);
    (t = s2)[0] += 0;
}
TRAPS void test_parameter_assign_inner(void) { sink(g, 0); drain(g, 9); }

static void refill(int *p @array @count(4), int *q @array @count(2)) {
    p = q;
}
TRAPS void test_parameter_assign(void) { refill(g, two); }

[[cccc::test]]
void test_null_claims_nothing(void) {
    int *none @array @count(4) = 0;
    int *count = 0;
    sink(none, -1);
    sink(0, -1);
    int *p @array @count(*count) = 0;
    (void)p;
    (void)none;
}

// ---- Members ----------------------------------------------------------------

[[cccc::test]]
void test_members_that_fit(void) {
    struct vec v = {g, 0, 4};
    AssertEq(v.data[3], 4);
    v.data = two; // the count follows
    v.len  = 2;
    AssertEq(v.data[1], 6);
    struct vec *h = &v;
    h->data       = g;
    h->len += 2;
    AssertEq(h->data[3], 4);
    h->data = two;
    h->len -= 2;
    AssertEq(h->len, 2);
    h->data = g;
    h->len++;
    h->len++;
    AssertEq(h->len, 4);
    v.data = two, v.len = next_count() * 0 + 2;
    AssertEq(v.len, 2);
    struct vec w = {.len = 4, .data = g};
    AssertEq(w.data[3], 4);
    w = (struct vec){two, 1, 2};
    AssertEq(w.data[1], 6);
    struct vec x = {0, 0, 0};
    x.data       = malloc(sizeof(int) * 8);
    x.len        = 8;
    x.data       = realloc(x.data, sizeof(int) * 16);
    x.len        = 16;
    free(x.data);
    x.data = 0;
    x.len  = 0;
    int  n = 4;
    int *p @array @count(n) = g;
    p                       = two;
    n                       = 2;
    AssertEq(p[1], 6);
    char        buf[4] = "abc";
    struct span s      = {buf, buf + 4};
    AssertEq(s.at[3], 0);
}

// The pointer and its count are still together here.
static int regroup(struct vec *h) {
    if (h->len > 0)
        h->data = two, h->len = 2;
    switch (h->len) {
    case 2:
        h->data = g;
        h->len  = 4;
        break;
    }
    goto here;
here:
    h->data = two;
    h->len  = 2;
    ({
        h->data = g;
        h->len  = 4;
    });
    for (h->data = two, h->len = 2; h->len > 2;)
        ;
    return h->len;
}

[[cccc::test]]
void test_members_outside_a_block(void) {
    struct vec v = {g, 0, 4};
    AssertEq(regroup(&v), 2);
}

// Both ranges come from what was stored, not from counts written afterwards.
[[cccc::test]]
void test_chained_stores(void) {
    struct vec a = {0, 0, 0}, b = {0, 0, 0};
    a.data = b.data = two;
    a.len = b.len = 2;
    AssertEq(a.data[1] + b.data[1], 12);
    struct vec s = {0, 0, 0};
    int       *q = s.data = malloc(sizeof(int) * 4);
    s.len        = 4;
    q[1]         = 1;
    free(s.data);
    int *x, *y;
    x = y = s2;
    AssertEq(x[1], 6);
}

TRAPS void test_chained_count_too_big(void) {
    struct vec a = {0, 0, 0}, b = {0, 0, 0};
    a.data = b.data = two;
    a.len = b.len = 3;
}
TRAPS void test_chained_local(void) {
    int *x @array @count(2), *y @array @count(2);
    x = y = two;
    int *t @array @count(3);
    t = x = y;
}

// Writes that the bounds do not read leave a pointer waiting for its count.
[[cccc::test]]
void test_other_writes_between(void) {
    struct vec *h = malloc(sizeof *h);
    h->data       = two;
    h->flags      = 0;
    h->len        = 2;
    AssertEq(h->data[1], 6);
    struct vec s = {0, 0, 0};
    s.data       = two;
    int n        = 2;
    s.len        = n;
    AssertEq(s.data[1], 6);
    free(h);
}

TRAPS void test_count_after_other_writes(void) {
    struct vec s = {0, 0, 0};
    s.data       = two;
    int n        = 3;
    s.len        = n;
}
// Replacing the object the pointer was stored in ends the wait.
TRAPS void test_object_replaced(void) {
    struct vec a = {0, 0, 4}, b = {0, 0, 0}, *h = &a;
    h->data = two;
    h       = &b;
    h->len  = 2;
}

TRAPS void test_member_store(void) {
    struct vec v = {g, 0, 4};
    v.data       = two;
}
TRAPS void test_member_count_after(void) {
    struct vec v = {0, 0, 0};
    v.data       = two;
    v.len        = 8;
}
TRAPS void test_member_increment_after(void) {
    struct vec v = {two, 0, 2}, *h = &v;
    h->data = two;
    h->len++;
}
TRAPS void test_member_call_in_count(void) {
    struct vec v = {0, 0, 0};
    v.data       = two;
    v.len        = next_count() * 0 + 8;
}
TRAPS void test_member_init(void) {
    struct vec v = {two, 0, 8};
    (void)v;
}
TRAPS void test_member_designated(void) {
    struct vec v = {.len = 8, .data = two};
    (void)v;
}
TRAPS void test_member_compound_literal(void) {
    struct vec v;
    v = (struct vec){two, 0, 8};
}
TRAPS void test_member_array_of_structs(void) {
    struct vec v[2] = {{g, 0, 4}, {two, 0, 3}};
    (void)v;
}
TRAPS void test_local_count_after(void) {
    int  n = 2;
    int *p @array @count(n) = two;
    p                       = two;
    n                       = 3;
}

// ---- Objects of known size --------------------------------------------------

[[cccc::test]]
void test_objects_that_fit(void) {
    int           m[3][4] = {{0}};
    struct holder h       = {0}, hs[2] = {{0}};
    struct tail  *t       = malloc(sizeof *t + sizeof(int) * 8);
    struct holder *hp     = &h;
    int            k      = 1;
    sink(m[2], 4);
    sink(&m[1][1], 3);
    sink(h.data, 2);
    sink(hs[k].data, 2);
    sink(hp->data, 100); // the last member through a pointer
    sink(t->data, 8);
    one(&h.len);
    free(t);
}

[[cccc::test]]
void test_objects_with_effects(void) {
    int           m[3][4] = {{0}};
    struct holder hs[3]   = {{0}};
    int           i       = 0;
    sink(m[i++], 4);
    sink(hs[i++].data, 2);
    AssertEq(i, 2);
    int *q = m[i++];
    sink(q, 4);
    AssertEq(i, 3);
    sink(make_holder().data, 2);
}

TRAPS void test_object_row_with_effects(void) {
    int m[3][4] = {{0}};
    int i       = 0;
    sink(m[i++], 5);
}
TRAPS void test_object_temporary(void) { sink(make_holder().data, 3); }

// Objects whose size is not what is declared are trusted.
[[cccc::test]]
void test_objects_of_unknown_size(void) {
    union pick   u  = {{0}};
    union pick  *up = &u;
    struct tail *t  = malloc(sizeof *t + sizeof(int) * 8);
    sink(up->small, 100);
    one(&t->n);
    sink((int *)&*(struct tail *)opaque((int *)t), 100);
    free(t);
}

TRAPS void test_object_variable_length(void) {
    int n = 2;
    int vla[n];
    sink(vla, 3);
}
TRAPS void test_object_static(void) { sink(&extern_int, 2); }
TRAPS void test_object_union(void) {
    union pick u = {{0}};
    sink(u.small, 3);
}

TRAPS void test_object_row(void) {
    int m[3][4] = {{0}};
    sink(m[0], 5);
}
TRAPS void test_object_member(void) {
    struct holder h = {0};
    sink(h.data, 3);
}
TRAPS void test_object_element_member(void) {
    struct holder hs[2] = {{0}};
    sink(hs[1].data, 3);
}

// A plain local carries the object it points into, for what it moves on to.
[[cccc::test]]
void test_local_extent(void) {
    int  local[4] = {1, 2, 3, 4};
    int *q        = local + 1;
    int *r        = q + 1;
    sink(r, 2);
    AssertEq(q[2], 4);
    q = opaque(g);
    sink(q, 100);
}

TRAPS void test_local_extent_call(void) {
    int  local[4] = {0};
    int *q        = local + 1;
    int *r        = q + 1;
    sink(r, 3);
}
TRAPS void test_local_extent_store(void) {
    int  local[2] = {0};
    int *q        = local;
    int *t @array @count(3) = q;
    (void)t;
}

static int length;
TRAPS void test_local_both_sources(void) {
    int  local[2] = {0};
    int *q        = s2;
    if (!length)
        q = local;
    sink(q, 3);
}

// ---- Bounds casts -----------------------------------------------------------

[[cccc::test]]
void test_casts_that_hold(void) {
    int *raw = opaque(g);
    int *a   = assume_count(raw, 4);
    AssertEq(a[3], 4);
    AssertEq(assume_byte_count(raw, 8)[1], 2);
    AssertEq(assume_bounds(raw, raw, raw + 3)[2], 3);
    char *bytes = assume_byte_count((char *)raw, 16);
    AssertEq(bytes[0], 1);
    void *v = raw;
    AssertNotNull(assume_byte_count(v, 16));
    AssertEq(dynamic_count(a, 2)[1], 2);
    AssertEq(dynamic_byte_count(g, 16)[3], 4);
    AssertEq(dynamic_bounds(a, a + 1, a + 4)[2], 3);
    int *none @array @count(4) = 0;
    AssertNull(dynamic_count(none, 4));
    int  n = 0;
    int *once = dynamic_count(s2, (n++, 0) + 2);
    AssertEq(once[1] + n, 7);
    int *t @array @count(4) = assume_count(raw, 4);
    AssertEq(t[3], 4);
    dynamic_check(n == 1);
}

[[cccc::test]]
void test_nested_casts(void) {
    int *raw = opaque(g);
    AssertEq(dynamic_count(assume_count(raw, 4), 2)[1], 2);
}

TRAPS void test_nested_cast_too_big(void) {
    (void)dynamic_count(assume_count(opaque(g), 2), 4);
}

[[cccc::test]]
void test_return_arguments_once(void) {
    int i = 2;
    AssertEq(window(g, i++)[1], 2);
    AssertEq(i, 3);
}

TRAPS void test_assume_access(void) {
    int *a = assume_count(opaque(g), 2);
    a[2]   = 0;
}
TRAPS void test_assume_too_small_for_target(void) {
    sink(assume_count(opaque(g), 2), 3);
}
TRAPS void test_dynamic_too_big(void) { (void)dynamic_count(s2, 3); }
TRAPS void test_dynamic_no_bounds_now(void) {
    int *q = s2;
    q      = opaque(g);
    (void)dynamic_count(q, 1);
}
TRAPS void test_dynamic_check(void) { dynamic_check(length == 1); }

typedef int * @array @count(2) two_ints;
typedef int * @single one_int;

[[cccc::test]]
void test_typedef_cast(void) {
    AssertEq(((two_ints)opaque(g))[1], 2);
    AssertEq(*(one_int)opaque(g), 1);
    AssertEq(((typeof(two_ints))opaque(g))[0], 1);
    two_ints none = (two_ints)0;
    AssertEq(none == 0, 1);
}

[[cccc::test]]
void test_cast_repeating_bounds(void) {
    two_ints p = g;
    p          = (typeof(p))(p + 1);
    AssertEq(p[0], 2);
    AssertEq(assume_count(p, 3)[2], 4);
}

TRAPS void test_cast_access(void) { ((two_ints)opaque(g))[2] = 0; }
TRAPS void test_cast_access_in_a_choice(void) {
    int *raw = opaque(g);
    int *q   = g[0] ? (two_ints)raw : raw;
    q[2]     = 0;
}
TRAPS void test_cast_source_too_small(void) {
    static int one[1];
    ((two_ints)one)[0] = 0;
}
TRAPS void test_cast_allocation_too_small(void) {
    int *q = (two_ints)malloc(sizeof(int));
    (void)q;
}
TRAPS void test_cast_narrows(void) {
    int *a @array @count(4) = g;
    int *q                  = (two_ints)a;
    q[2]                    = 0;
}

// Bounds on function types.
typedef void sink_fn(int * @array @count(n) p, int n);
typedef void (*sink_ptr)(int * @array @count(n) p, int n);

static void quiet(int *p, int n) {
    (void)p;
    (void)n;
}
static void takes_four(int * @array @count(4) p, int n) {
    (void)p;
    (void)n;
}

struct sinks {
    void (*f)(int * @array @count(n) p, int n);
};

static void (*global_sink)(int * @array @count(n) p, int n) = quiet;

extern void (*later_sink)(int * @array @count(n) p, int n);
void (*later_sink)(int *, int) = quiet;

static void through_param(void (*f)(int * @array @count(n) p, int n));
static void through_param(void (*f)(int *, int)) { f(two, 3); }

[[cccc::test]]
void test_function_type_calls_within_bounds(void) {
    sink_fn *f = quiet;
    sink_ptr g = sink;
    f(two, 2);
    g(two, 2);
    global_sink(two, 2);
    ((sink_fn *)takes_four)(two, 2);
    void (*unbounded)(int *, int) = takes_four;
    (void)unbounded;
}

TRAPS void test_pointer_local(void) {
    void (*f)(int *p @array @count(n), int n) = quiet;
    f(two, 3);
}
TRAPS void test_pointer_typedef(void) {
    sink_fn *f = quiet;
    f(two, 3);
}
TRAPS void test_pointer_member(void) {
    struct sinks s = {quiet};
    s.f(two, 3);
}
TRAPS void test_pointer_global(void) { global_sink(two, 3); }
TRAPS void test_pointer_redeclared(void) { later_sink(two, 3); }
TRAPS void test_pointer_parameter(void) { through_param(quiet); }
TRAPS void test_pointer_cast(void) {
    void *v = (void *)quiet;
    ((sink_fn *)v)(two, 3);
}
TRAPS void test_block_scope_prototype(void) {
    void sink(int * @array @count(n) p, int n);
    sink(two, 3);
}

// A count raised after its pointer was stored, and rows outside their array.
static void later(void) {}
static int many[200];

TRAPS void test_late_count_passed(void) {
    struct vec v = {0};
    v.data       = two;
    later();
    v.len = 100;
    sink(v.data, v.len);
}
TRAPS void test_late_count_accessed(void) {
    struct vec v = {two, 0, 2};
    later();
    v.len      = 100;
    v.data[50] = 0;
}
TRAPS void test_late_count_of_a_local(void) {
    int  n = 0;
    int *p @array @count(n) = two;
    later();
    n = 100;
    p++;
    p[1] = 0;
}
TRAPS void test_late_count_of_an_allocation(void) {
    int  n = 0;
    int *p @array @count(n) = malloc(2 * sizeof(int));
    later();
    n    = 100;
    p[2] = 0;
}
TRAPS void test_count_after_a_null_test(void) {
    struct vec v = {0};
    v.data       = malloc(2 * sizeof(int));
    if (!v.data)
        return;
    v.len = 100;
}

[[cccc::test]]
void test_growing_the_count_first(void) {
    struct vec v = {0};
    int        n = 0;
    for (int i = 0; i < 20; i++) {
        if (n == v.len) {
            v.len    = v.len ? v.len * 2 : 2;
            int *tmp = realloc(v.data, v.len * sizeof(int));
            AssertEq(tmp != 0, 1);
            v.data = tmp;
        }
        v.data[n++] = i;
    }
    AssertEq(v.data[19], 19);
    free(v.data);
}

[[cccc::test]]
void test_kept_range_is_dropped(void) {
    struct vec s = {two, 0, 2}, t = {many, 0, 200};
    s = t;
    AssertEq(s.data[150], 0);
    struct vec u = {two, 0, 2};
    u.data       = opaque(many);
    u.len        = 200;
    AssertEq(u.data[150], 0);
}

static int matrix[2][4];
struct block {
    int d[4];
};
TRAPS void test_row_past_its_array(void) {
    int i = 5;
    sink(matrix[i], 4);
}
TRAPS void test_row_before_its_array(void) {
    int i = -1;
    sink(matrix[i], 4);
}
TRAPS void test_member_of_an_element_outside(void) {
    struct block blocks[2];
    int          i = 5;
    sink(blocks[i].d, 4);
}

TRAPS void test_ninth_name_joins_the_check(void) {
    int  a = 1, b = 0, c = 0, d = 0, e = 0, f = 0, g2 = 0, h = 0, i = 0;
    int *p @array @count(a + b + c + d + e + f + g2 + h + i);
    p = two;
    i = 5;
}

struct table {
    int          n;
    struct block items[];
};

[[cccc::test]]
void test_rows_past_an_array_that_may_be_longer(void) {
    struct table *t = malloc(sizeof *t + 4 * sizeof(struct block));
    sink(t->items[2].d, 4);
    free(t);
}

// ---- Unbounded strings passed on -------------------------------------------

static void chars(char *p @array @count(n), int n) {}
static void seen(const char *p @array @count(n), int n) {}
static void text_of(char *p @ntarray @count(n), int n) {}
static void cut(char *p @ntarray) { p[1] = 0; }

static char * @array @count(n) first(char *s @ntarray, int n) { return s; }

static void use(char *s @ntarray) {
    char two[2] = {1, 2}, copy[8];
    char *o @array @count(2) = two;
    char *q = s;
    chars(s, 5);
    chars(q, 5);
    q = o;
    chars(q, 2);
    chars(s + 2, 3);
    chars(s + 5, 0);
    seen(s, strlen(s) + 1);
    text_of(s, 5);
    memcpy(copy, s, strlen(s) + 1);
    memcpy(s, "HEL", 3);
    strcpy(s, "hello");
    strcat(s, "");
    AssertEq(snprintf(s, strlen(s) + 1, "hello"), 5);
    for (int i = 0; s[i]; i++)
        seen(s + i, 1);

    char *t @array @count(5) = s, *u @array @count(5);
    u = t = s;
    AssertEq(t[4] + u[4], 2 * 'o');
    const char *c @array @count(6) = s;
    AssertEq(c[5], 0);
    int   n = 2;
    char *g @array @count(n) = s;
    n = 5;
    AssertEq(g[4], 'o');
    char *d = dynamic_count(s, 5);
    AssertEq(d[4], 'o');
    AssertEq(first(s, 5)[4], 'o');
    AssertEq(*first(s++, 1), 'h');
    AssertEq(*s, 'e');
}

[[cccc::test]]
void test_unbounded_string_passed_on(void) {
    char text[16] = "hello";
    use(text);
}

#define STRING_TRAPS(name, ...)                                                \
    static void name##_on(char *s @ntarray) { __VA_ARGS__; }                   \
    TRAPS void name(void) {                                                    \
        char text[64] = "hello";                                               \
        name##_on(text);                                                       \
    }

STRING_TRAPS(test_string_past_its_null, chars(s, 6))
STRING_TRAPS(test_string_past_its_null_from_inside, chars(s + 2, 4))
STRING_TRAPS(test_string_start_past_its_null, chars(s + 6, 1))
STRING_TRAPS(test_string_const_target, seen(s, 7))
STRING_TRAPS(test_string_ntarray_target, text_of(s, 6))
STRING_TRAPS(test_string_copy_passed, char *q = s; chars(q, 6))
STRING_TRAPS(test_string_copy_assigned_in_the_call, char *q; chars(q = s, 6))
STRING_TRAPS(test_string_memset, memset(s, 0, 50))
STRING_TRAPS(test_string_memcpy_source, char d[64]; memcpy(d, s, 50))
STRING_TRAPS(test_string_strcpy, strcpy(s, "longer than hello"))
STRING_TRAPS(test_string_strcat, strcat(s, " world"))
STRING_TRAPS(test_string_snprintf, snprintf(s, 60, "x"))
STRING_TRAPS(test_string_stored, char *t @array @count(6) = s)
STRING_TRAPS(test_string_late_count, int n = 2;
             char *t @array @count(n) = s; n = 40; t[9] = 1)
STRING_TRAPS(test_string_dynamic_cast, char *t = dynamic_count(s, 6))
STRING_TRAPS(test_string_returned, first(s, 6))
STRING_TRAPS(test_string_shortened_by_callee, chars(s, 5); cut(s); chars(s, 3))

static void wides(int *p @array @count(n), int n) {}
static void bytes(void *p @array @byte_count(n), int n) {}

static void wide_on(int *s @ntarray, int count, int size) {
    wides(s, count);
    bytes(s, size);
}

[[cccc::test]]
void test_wide_string_passed_on(void) {
    int wide[9] = {1, 2, 3};
    wide_on(wide, 3, 12);
}
TRAPS void test_wide_string_past_its_null(void) {
    int wide[9] = {1, 2, 3};
    wide_on(wide, 4, 12);
}
TRAPS void test_wide_string_bytes_past_its_null(void) {
    int wide[9] = {1, 2, 3};
    wide_on(wide, 3, 13);
}

static char other[4];
static char *other_text(void) { return other; }

// A local no longer holding a string is not compared, nor are its bounds read.
static void replaced_on(char *s @ntarray) {
    char *q = s;
    q       = other_text();
    chars(q, -1);
}
[[cccc::test]]
void test_string_local_replaced(void) {
    char text[8] = "hello";
    replaced_on(text);
}

// ---- Anonymous members -----------------------------------------------------

// Not what any of the bounds below name.
static int count = 100;

// Bounds inside an anonymous member name the members around it, and the
// other way round.
struct inside {
    struct {
        int *data @array @count(count);
    };
    int count;
};
struct outside {
    int *data @array @count(count);
    struct {
        int count;
    };
};
struct siblings {
    struct {
        int *data @array @count(count);
    };
    union {
        int  count;
        char raw[4];
    };
};
struct deep {
    int count;
    struct {
        struct {
            union {
                int *data @array @count(count);
                long bits;
            };
        };
    };
};

#define ANONYMOUS(type)                                                        \
    static int type##_at(struct type *s, int i) { return s->data[i]; }         \
    [[cccc::test]]                                                             \
    void test_anonymous_##type(void) {                                         \
        int         two[2] = {20, 22};                                         \
        struct type s;                                                         \
        s.count = 9;                                                           \
        s.data  = two;                                                         \
        s.count = 2;                                                           \
        AssertEq(s.data[0] + type##_at(&s, 1), 42);                            \
        ints(s.data, 2);                                                       \
        struct type t = {.data = two, .count = 2};                             \
        AssertEq(t.data[1], 22);                                               \
        AssertEq(count, 100);                                                  \
    }                                                                          \
    TRAPS void test_anonymous_##type##_access(void) {                          \
        int         three[3] = {0};                                            \
        struct type s;                                                         \
        s.data  = three;                                                       \
        s.count = 2;                                                           \
        type##_at(&s, 2);                                                      \
    }                                                                          \
    TRAPS void test_anonymous_##type##_store(void) {                           \
        int         two[2] = {0};                                              \
        struct type s;                                                         \
        s.count = 1;                                                           \
        s.data  = two;                                                         \
        s.count = 3;                                                           \
    }                                                                          \
    TRAPS void test_anonymous_##type##_initializer(void) {                     \
        int         two[2] = {0};                                              \
        struct type s = {.data = two, .count = 3};                             \
        (void)s;                                                               \
    }                                                                          \
    TRAPS void test_anonymous_##type##_argument(void) {                        \
        int         two[2] = {0};                                              \
        struct type s = {.data = two, .count = 2};                             \
        ints(s.data, 3);                                                       \
    }

static void ints(int *p @array @count(n), int n) {}

ANONYMOUS(inside)
ANONYMOUS(outside)
ANONYMOUS(siblings)
ANONYMOUS(deep)
