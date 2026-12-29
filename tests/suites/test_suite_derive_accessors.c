// @getters, @setters and @accessors.
#include <cccc/derive.h>
#include <cccc/methods.h>
#include <cccc/testing.h>

typedef enum { LOW = 1, MID, HIGH } Level;
typedef struct {
    int x @range(0, 9), y;
} Point;
typedef struct {
    int   id;
    char *text @owned;
} Tag;

static int closed;
static void close_it(int *p) {
    closed += *p;
}

@accessors
@validate
@destroy
typedef struct Node {
    int           id;
    const int     fixed;
    int           port @range(1, 100);
    int           bits : 4 @range(-3, 3);
    unsigned      wide : 5;
    double        gain @range(0, 1.5);
    Level         lvl;
    _Atomic int   busy;
    const char   *label;
    int         (*call)(int);
    short         grid[2][3];
    int           small[3] @range(0, 5);
    Point         at, path[2];
    struct {
        int inner;
        union {
            int   i;
            float f;
        };
    };
    char         *name @owned;
    int           n @range(0, 3);
    int          *list @owned(n) @range(-1, 9);
    long          tags_n;
    Tag          *tags @owned(tags_n);
    Tag           tag;
    int           m;
    const int    *seen @content(m);
    int          *handle @owned @free_with(close_it);
    struct Node  *next @owned;
    int           hidden @skip("accessors");
    int           gone @skip;
    int           tail[];
} Node;

static int twice(int x) {
    return 2 * x;
}

@test void plain_members(void) {
    Node a = {.fixed = 7, .tail = {}};
    a.set_id(4);
    a.set_wide(31);
    a.set_lvl(HIGH);
    a.set_busy(3);
    a.set_label("ann");
    a.set_call(twice);
    a.set_inner(5);
    a.set_f(1.5f);
    AssertTrue(a.get_id() == 4 && a.get_fixed() == 7 && a.get_wide() == 31);
    AssertTrue(a.get_lvl() == HIGH && a.get_busy() == 3 && a.get_inner() == 5);
    AssertTrue(a.get_f() == 1.5f && a.get_call()(4) == 8);
    AssertStrEq(a.get_label(), "ann");
    AssertTrue(Node_get_id(&a) == 4);
    _Static_assert(_Generic(Node_get_busy, int (*)(const Node *): 1));
    _Static_assert(_Generic(Node_set_id, void (*)(Node *, int): 1));
    _Static_assert(_Generic(Node_set_port, bool (*)(Node *, int): 1));
    _Static_assert(_Generic(Node_get_name, const char *(*)(const Node *): 1));
    _Static_assert(_Generic(Node_get_label, const char *(*)(const Node *): 1));
    _Static_assert(_Generic(Node_get_handle, int *(*)(const Node *): 1));
    _Static_assert(_Generic(Node_get_tag, const Tag *(*)(const Node *): 1));
}

@test void arrays_and_structs(void) {
    Node  a           = {0};
    short grid[2][3]  = {{1, 2, 3}, {4, 5, 6}};
    a.set_grid(grid);
    AssertTrue(a.grid[1][2] == 6 && a.get_grid()[1][0] == 4);
    a.set_grid(a.get_grid());
    AssertEq(a.get_grid()[0][1], 2);
    _Static_assert(
        _Generic(Node_get_grid, const short (*(*)(const Node *))[3]: 1));
    AssertTrue(a.set_at((Point){9, 100}) && a.get_at().y == 100);
    AssertTrue(a.set_path((Point[]){{1, 2}, {3, 4}}) && a.get_path()[1].x == 3);
    AssertTrue(!a.set_path((Point[]){{1, 2}, {10, 4}}) && a.path[1].x == 3);
    a.tag.id = 6;
    AssertTrue(a.get_tag()->id == 6 && a.get_tag() == &a.tag);
}

@test void a_value_out_of_range_is_refused(void) {
    Node a = {.port = 5};
    AssertTrue(a.set_port(1) && a.set_port(100) && a.port == 100);
    AssertTrue(!a.set_port(0) && !a.set_port(101) && a.get_port() == 100);
    AssertTrue(a.set_bits(-3) && !a.set_bits(4) && !a.set_bits(13));
    AssertEq(a.get_bits(), -3);
    AssertTrue(a.set_gain(1.5) && !a.set_gain(1.6) &&
               !a.set_gain(__builtin_nan("")));
    AssertTrue(a.set_small((int[]){1, 5, 0}));
    AssertTrue(!a.set_small((int[]){1, 5, 6}) && a.small[2] == 0);
    AssertTrue(!a.set_at((Point){10, 0}) && !a.at.x);
}

@test void an_owned_member_is_replaced(void) {
    Node a = {0};
    a.set_name(strdup("one"));
    a.set_name(strdup("two"));
    AssertStrEq(a.get_name(), "two");
    a.set_name(a.name);
    AssertStrEq(a.get_name(), "two");
    a.set_name(NULL);
    AssertTrue(!a.name);
    a.set_name(strdup("three"));

    int five = 5, six = 6;
    closed   = 0;
    a.set_handle(&five);
    a.set_handle(&five);
    AssertEq(closed, 0);
    a.set_handle(&six);
    AssertEq(closed, 5);
    a.destroy();
    AssertEq(closed, 11);
}

static int *ints(int n, int last) {
    int *p = calloc(4, sizeof *p);
    if (n)
        p[n - 1] = last;
    return p;
}

static Tag *tags(int n) {
    Tag *p = calloc((size_t)n, sizeof *p);
    for (int i = 0; i < n; i++)
        p[i] = (Tag){i, strdup("tag")};
    return p;
}

@test void a_pointer_and_its_length(void) {
    Node a = {0};
    AssertTrue(a.set_list(ints(3, 9), 3));
    AssertTrue(a.get_n() == 3 && a.get_list()[2] == 9);
    // Refused, and freed.
    AssertTrue(!a.set_list(ints(4, 0), 4));
    AssertTrue(!a.set_list(ints(2, 10), 2));
    AssertTrue(!a.set_list(NULL, -1));
    AssertTrue(a.n == 3 && a.list[2] == 9);
    // The same array is not freed.
    AssertTrue(!a.set_list(a.list, 4) && a.set_list(a.list, 1) && a.n == 1);
    AssertTrue(a.set_list(NULL, 0));

    a.set_tags(tags(3), 3);
    a.set_tags(tags(4), 4);
    a.set_tags(a.tags, 2); // the last two are freed
    AssertTrue(a.tags_n == 2 && a.get_tags()[1].id == 1);

    int seen[2] = {1, 2};
    a.set_seen(seen, 2);
    AssertTrue(a.m == 2 && a.get_seen()[1] == 2);
    a.destroy();
}

@test void a_list(void) {
    Node a = {0};
    for (int i = 0; i < 3; i++) {
        Node *node = calloc(1, sizeof *node);
        node->set_name(strdup("node"));
        node->set_next(a.next);
        a.next = NULL;
        a.set_next(node);
    }
    AssertTrue(a.get_next()->next->next && !a.next->next->next->next);
    a.set_next(NULL);
    AssertTrue(!a.next);
}

@accessors
@destroy
typedef struct {
    struct {
        int   n @range(0, 2);
        Tag  *tags @owned(n);
    };
    int           k;
    char *@owned *names @owned(k);
} Inner;

static char **names(int n) {
    char **p = calloc((size_t)n, sizeof *p);
    for (int i = 0; i < n; i++)
        p[i] = strdup("name");
    return p;
}

@test void elements_that_own_something(void) {
    Inner a = {0};
    AssertTrue(a.set_tags(tags(2), 2) && !a.set_tags(tags(3), 3) && a.n == 2);
    AssertTrue(a.set_tags(a.tags, 0) && a.set_tags(tags(1), 1));
    AssertStrEq(a.get_tags()->text, "tag");
    a.set_names(names(3), 3);
    a.set_names(a.names, 1);
    a.set_names(names(2), 2);
    AssertStrEq(a.get_names()[1], "name");
    a.destroy();
}

@getters
typedef union {
    int   i;
    char *s @owned;
} Either;

@setters
typedef union {
    int   i @range(0, 1);
    char *s @owned;
} Set;

@method(get_other) int of_your_own(const Set *s) {
    return s->i + 1;
}

@test void unions(void) {
    Either e = {.i = 3};
    AssertEq(e.get_i(), 3);
    Set s;
    AssertTrue(s.set_i(1) && !s.set_i(2) && s.get_other() == 2);
}
