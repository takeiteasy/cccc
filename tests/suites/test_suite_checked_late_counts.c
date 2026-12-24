// CCCC_FLAGS: --testing
// Suite: a count raised after its pointer was stored, where other code can
// change the pointer too.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRAPS [[cccc::test(exit_code = 255)]]

struct vec {
    int *data @array @count(len);
    int  cap, len;
};
struct wrap {
    struct {
        int *data @array @count(len);
    };
    int         len;
    struct vec  inner;
    struct vec *link;
};

static int        two[2]  = {1, 2};
static int        many[8] = {1, 2, 3, 4, 5, 6, 7, 8};
static struct vec g;
static struct vec table[3];
static int        gn;
static int *gp @array @count(gn);

static int  sink(int *p @array @count(n), int n) { return n ? p[0] : 0; }
static void touch(struct vec *v) {}
static void own_call(void) {}

// Keeps the two writes apart without calling anything.
#define APART for (int apart = 0; apart < 1; apart++)

// ---- Held to the range -----------------------------------------------------

TRAPS void test_global_member(void) {
    g.data = two;
    APART;
    g.len = 8;
    printf("%d\n", g.data[2]);
}
TRAPS void test_global_pointer(void) {
    gp = two;
    APART;
    gn    = 8;
    gp[2] = 0;
}
TRAPS void test_global_in_a_macro_of_bounds(void) {
    g.data = many + 4;
    APART;
    g.len = 6;
    printf("%d\n", g.data[4]);
}
static int through(struct vec *v) {
    v->data = two;
    APART;
    v->len = 8;
    return v->data[2];
}
TRAPS void test_through_a_pointer(void) {
    struct vec v = {0};
    through(&v);
}
static int through_checked(struct vec *v @single) {
    v->data = two;
    APART;
    v->len = 8;
    return v->data[2];
}
TRAPS void test_through_a_checked_pointer(void) {
    struct vec v = {0};
    through_checked(&v);
}
TRAPS void test_address_taken_local(void) {
    struct vec v = {0};
    touch(&v);
    v.data = two;
    APART;
    v.len     = 8;
    v.data[2] = 0;
}
TRAPS void test_static_local(void) {
    static struct vec v;
    v.data = two;
    APART;
    v.len     = 8;
    v.data[2] = 0;
}
TRAPS void test_element(void) {
    int i         = 1;
    table[i].data = two;
    APART;
    table[i].len = 8;
    printf("%d\n", table[i].data[2]);
}
TRAPS void test_nested_and_anonymous(void) {
    struct wrap  w = {0};
    struct wrap *p = &w;
    p->data        = two;
    APART;
    p->len = 8;
    printf("%d\n", p->data[2]);
}
TRAPS void test_two_levels(void) {
    struct wrap  w = {.link = &g};
    struct wrap *p = &w;
    p->link->data  = two;
    APART;
    p->link->len = 8;
    printf("%d\n", p->link->data[2]);
}
TRAPS void test_passed_on(void) {
    g.data = two;
    APART;
    g.len = 8;
    sink(g.data, g.len);
}
TRAPS void test_copied_to_a_local(void) {
    g.data = two;
    APART;
    g.len  = 8;
    int *q = g.data;
    printf("%d\n", q[2]);
}
TRAPS void test_libc_calls_between(void) {
    g.data = two;
    printf("%zu\n", strlen("abc"));
    free(malloc(4));
    g.len = 8;
    printf("%d\n", g.data[2]);
}
TRAPS void test_updated_count(void) {
    g.len  = 2;
    g.data = two;
    APART;
    g.len += 6;
    printf("%d\n", g.data[2]);
}
TRAPS void test_stepped_count(void) {
    g.len  = 2;
    g.data = two;
    for (int i = 0; i < 6; i++)
        g.len++;
    printf("%d\n", g.data[7]);
}
TRAPS void test_store_in_a_condition(void) {
    if (!(g.data = malloc(2 * sizeof(int))))
        return;
    g.len = 8;
    printf("%d\n", g.data[2]);
}
TRAPS void test_allocation_under_an_older_count(void) {
    g.len  = 8;
    g.data = malloc(2 * sizeof(int));
    printf("%d\n", g.data[2]);
}
TRAPS void test_other_struct_keeps_its_range(void) {
    struct vec *a = &table[0], *b = &table[1];
    a->data = two;
    b->data = many;
    APART;
    a->len = 8;
    b->len = 8;
    printf("%d\n", b->data[7]);
    printf("%d\n", a->data[2]);
}

// ---- Compared at return ----------------------------------------------------

static int init(struct vec *v) {
    if (!(v->data = malloc(2 * sizeof(int))))
        return 1;
    v->len = 8;
    return 0;
}
TRAPS void test_return_of_a_value(void) {
    struct vec v = {0};
    init(&v);
}
static void init_void(struct vec *v, int early) {
    v->data = two;
    APART;
    v->len = 8;
    if (early)
        return;
    early = 0;
}
TRAPS void test_return_of_nothing(void) {
    struct vec v = {0};
    init_void(&v, 1);
}
TRAPS void test_end_of_the_body(void) {
    struct vec v = {0};
    init_void(&v, 0);
}
static struct vec *init_moved(struct vec *v) {
    v->data = two;
    APART;
    v->len = 8;
    v      = 0;
    return v;
}
TRAPS void test_return_with_the_struct_moved(void) {
    struct vec v = {0};
    init_moved(&v);
}
static struct vec init_struct(void) {
    g.data = two;
    APART;
    g.len = 8;
    return g;
}
TRAPS void test_return_of_a_struct(void) { init_struct(); }
static int init_scoped(void) {
    {
        struct vec *in = &table[2];
        in->data       = two;
        APART;
        in->len = 8;
    }
    return 0;
}
TRAPS void test_return_out_of_scope(void) { init_scoped(); }
static void init_global(void) {
    gp = two;
    APART;
    gn = 8;
}
TRAPS void test_return_of_a_global_pointer(void) { init_global(); }
static void init_after_free(void) {
    int *old = malloc(4);
    g.data   = two;
    free(old);
    g.len = 8;
}
TRAPS void test_return_after_a_free(void) { init_after_free(); }

// ---- Left alone ------------------------------------------------------------

static void reserve(struct vec *v, int n) {
    v->data = realloc(v->data, n * sizeof(int));
    v->cap  = n;
}

[[cccc::test]]
void test_grown_in_place_by_a_call(void) {
    // 20 to 28 bytes, which keeps its address on macOS.
    static struct vec v;
    v.data = malloc(5 * sizeof(int));
    v.len  = 5;
    reserve(&v, 7);
    v.len     = 7;
    v.data[6] = 6;
    AssertEq(v.data[6], 6);
    void (*indirect)(struct vec *, int) = reserve;
    v.data = realloc(v.data, 5 * sizeof(int));
    v.len  = 5;
    indirect(&v, 7);
    v.len     = 7;
    v.data[6] = 6;
    AssertEq(v.data[6], 6);
    free(v.data);
}

static int push(struct vec *v, int x) {
    if (v->len == v->cap) {
        int  cap = v->cap ? v->cap * 2 : 2;
        int *tmp = realloc(v->data, cap * sizeof(int));
        if (!tmp)
            return 0;
        v->data = tmp;
        v->cap  = cap;
    }
    v->len++;
    v->data[v->len - 1] = x;
    return 1;
}
struct by_cap {
    int *data @array @count(cap);
    int  cap, len;
};
static void push_cap_first(struct by_cap *v, int x) {
    if (v->len == v->cap) {
        v->cap  = v->cap ? v->cap * 2 : 2;
        v->data = realloc(v->data, v->cap * sizeof(int));
    }
    v->data[v->len++] = x;
}

[[cccc::test]]
void test_growing_through_a_pointer(void) {
    struct vec    v = {0};
    struct by_cap c = {0};
    for (int i = 0; i < 40; i++) {
        AssertEq(push(&v, i), 1);
        push_cap_first(&c, i);
    }
    AssertEq(v.data[39] + c.data[39], 78);
    free(v.data);
    free(c.data);
}

[[cccc::test]]
void test_growing_in_a_loop(void) {
    static struct by_cap v;
    for (int i = 0; i < 40; i++) {
        if (v.len == v.cap) {
            v.cap = v.cap ? v.cap * 2 : 2;
            APART;
            v.data = realloc(v.data, v.cap * sizeof(int));
        }
        v.data[v.len++] = i;
    }
    AssertEq(v.data[39], 39);
    free(v.data);
}

static struct vec *count_left_to_the_caller(void) {
    struct vec *v = malloc(sizeof *v);
    memset(v, 0x7f, sizeof *v); // a count that is not set yet
    v->data = malloc(2 * sizeof(int));
    return v;
}
static void freed(struct vec *v) {
    v->data = two;
    APART;
    v->len = 8;
    free(v);
}
static void set_to_null(struct vec *v) {
    v->data = 0;
    APART;
    v->len = 8;
}
static void corrected(struct vec *v) {
    v->data = two;
    APART;
    v->len = 8;
    APART;
    v->len = 2;
}
static void replaced(struct vec *v) {
    v->data = two;
    APART;
    v->len  = 8;
    v->data = many;
}
static void replaced_elsewhere(struct vec *v) {
    struct vec *w = v;
    v->data       = two;
    APART;
    w->data = many;
    v->len  = 8;
    AssertEq(v->data[7], 8);
}
static void replaced_whole(struct vec *v) {
    v->data = two;
    APART;
    *v = (struct vec){many, 0, 8};
    AssertEq(v->data[7], 8);
}
static void replaced_by_address(struct vec *v) {
    int **slot = &v->data;
    v->data    = two;
    APART;
    *slot  = many;
    v->len = 8;
    AssertEq(v->data[7], 8);
}
static void next_struct(struct vec *v) {
    v->data = two;
    v->len  = 2;
    v++;
    v->len = 8;
    AssertEq(v->data[7], 8);
}

[[cccc::test]]
void test_return_does_not_trap(void) {
    struct vec *made = count_left_to_the_caller();
    free(made->data);
    made->len = 0;
    freed(made);
    struct vec v = {0};
    set_to_null(&v);
    v.len = 0;
    corrected(&v);
    AssertEq(v.len, 2);
    replaced(&v);
    AssertEq(v.data[7], 8);
}

[[cccc::test]]
void test_replaced_by_another_name(void) {
    struct vec v = {0};
    replaced_elsewhere(&v);
    v.len = 0;
    replaced_whole(&v);
    v.len = 0;
    replaced_by_address(&v);
    struct vec pair[2] = {{0}, {many, 0, 0}};
    next_struct(pair);
}

// The same block handed out again, for a pointer with two names.
static void reused(struct vec *v, struct vec *w) {
    v->data = malloc(20);
    v->len  = 5;
    free(v->data);
    w->data = malloc(28);
    v->len  = 7;
    v->data[6] = 1;
    AssertEq(v->data[6], 1);
}

[[cccc::test]]
void test_block_reused_under_another_name(void) {
    struct vec v = {0};
    reused(&v, &v);
    free(v.data);
}

[[cccc::test]]
void test_own_call_forgets(void) {
    g.data = many;
    g.len  = 2;
    own_call();
    g.len = 8;
    AssertEq(g.data[7], 8);
}

static int evaluated;
static int count_it(void) { return ++evaluated; }
static int value_first(struct vec *v) {
    v->data = many;
    APART;
    v->len = 8;
    return count_it() + v->data[7];
}
static int without_a_value(struct vec *v, int early) {
    for (int i = 0; i < 2; i++) {
        v->data = many;
        APART;
        v->len = 8;
        if (early)
            return early;
    }
    return 0;
}

[[cccc::test]]
void test_return_value_is_kept(void) {
    struct vec v = {0};
    AssertEq(value_first(&v), 9);
    AssertEq(evaluated, 1);
    AssertEq(without_a_value(&v, 3), 3);
    AssertEq(without_a_value(&v, 0), 0);
}

[[cccc::test]]
void test_atomics_and_updates(void) {
    static _Atomic int turns;
    g.data = many;
    g.len  = 2;
    turns++;
    __atomic_fetch_add(&turns, 1, __ATOMIC_SEQ_CST);
    for (int i = 0; i < 6; i++)
        AssertEq(g.len++, i + 2);
    AssertEq(turns + g.data[7], 10);
}

// ---- Through several pointers ----------------------------------------------

struct node {
    int *data @array @count(len);
    int          len;
    struct node *next @single;
    struct vec  *vecs @array @count(3);
};
static struct node  last, middle = {0, 0, &last}, first = {0, 0, &middle, table};
static struct node *head @single;

static void raise_next(struct node *n @single) {
    n->next->data = two;
    APART;
    n->next->len = 8;
}
static int read_next(struct node *n @single) {
    n->next->data = two;
    APART;
    n->next->len = 8;
    return n->next->data[2];
}
TRAPS void test_two_pointers(void) { read_next(&first); }
TRAPS void test_two_pointers_at_return(void) { raise_next(&first); }
TRAPS void test_two_pointers_written(void) {
    struct node *n @single = &first;
    n->next->data = two;
    APART;
    n->next->len     = 8;
    n->next->data[2] = 1;
}
TRAPS void test_two_pointers_passed(void) {
    struct node *n @single = &first;
    n->next->data = two;
    APART;
    n->next->len = 8;
    sink(n->next->data, 8);
}
TRAPS void test_three_pointers(void) {
    struct node *n @single = &first;
    n->next->next->data = two;
    APART;
    n->next->next->len = 8;
    printf("%d\n", n->next->next->data[2]);
}
TRAPS void test_global_base(void) {
    head             = &first;
    head->next->data = two;
    APART;
    head->next->len = 8;
    printf("%d\n", head->next->data[2]);
}
TRAPS void test_element_behind_a_pointer(void) {
    struct node *n @single = &first;
    int          i         = 1;
    n->vecs[i].data = two;
    APART;
    n->vecs[i].len = 8;
    printf("%d\n", n->vecs[i].data[2]);
}

static int given_more(struct node *n @single) {
    n->next->data = two;
    n->next->len  = 2;
    APART;
    n->next->data = many;
    APART;
    n->next->len = 8;
    return n->next->data[7];
}
static int walked(struct node *n @single) {
    n->next->data = two;
    n->next->len  = 2;
    APART;
    n       = n->next;
    n->next->data = many;
    APART;
    n->next->len = 8;
    return n->next->data[7];
}
static int relinked(struct node *n @single) {
    n->next->data = two;
    n->next->len  = 2;
    APART;
    n->next      = &last;
    n->next->len = 8;
    return n->next->data[7];
}
static int called_between(struct node *n @single) {
    n->next->data = two;
    APART;
    own_call();
    n->next->data = many;
    own_call();
    n->next->len = 8;
    return n->next->data[7];
}
static int grown(struct node *n @single) {
    n->next->data = malloc(2 * sizeof(int));
    n->next->len  = 2;
    APART;
    int *more     = realloc(n->next->data, 8 * sizeof(int));
    n->next->data = more;
    n->next->len  = 8;
    n->next->data[7] = 8;
    int got = n->next->data[7];
    free(n->next->data);
    return got;
}

[[cccc::test]]
void test_several_pointers_do_not_trap(void) {
    AssertEq(given_more(&first), 8);
    AssertEq(walked(&first), 8);
    first.next = &middle;
    AssertEq(relinked(&first), 8);
    first.next = &middle;
    AssertEq(called_between(&first), 8);
    AssertEq(grown(&first), 8);
}

// The same address in another struct is that struct's own claim.
static int same_address(struct node *n @single, struct node *other @single,
                        int *few @array @count(2)) {
    n->data = few;
    APART;
    n->len = 2;
    n      = other;
    n->len = 8;
    return n->data[7];
}
static int same_address_behind(struct node *n @single,
                               struct node *other @single,
                               int *few @array @count(2)) {
    n->next->data = few;
    APART;
    n->next->len = 2;
    n->next      = other;
    n->next->len = 8;
    return n->next->data[7];
}
[[cccc::test]]
void test_same_address_in_another_struct(void) {
    struct node other = {many, 8}, one = {0}, two_deep = {0, 0, &one};
    AssertEq(same_address(&one, &other, (int *)assume_count(many, 2)), 8);
    AssertEq(same_address_behind(&two_deep, &other,
                                 (int *)assume_count(many, 2)), 8);
}
