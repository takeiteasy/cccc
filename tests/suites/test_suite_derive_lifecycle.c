// @clone and @destroy of <cccc/derive.h>.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cccc/derive.h>
#include <cccc/methods.h>
#include <cccc/testing.h>

typedef struct Leaf Leaf;

@lifecycle
@equals
typedef struct Branch {
    char                *name @owned;
    int                  n;
    char *@owned        *tags @owned(n);
    const int           *codes @owned(n);
    const char          *view @content;
    char                *cursor;
    const char *@owned   rows[2][2];
    struct Branch *const next @owned;
    struct Branch       *child @owned;
    Leaf                *leaf @owned;
    struct {
        double *v @owned(count);
        long    count;
    } in[2];
    struct {
        char *hidden @owned;
        union {
            int   a @skip("equals");
            float b @skip("equals");
        };
    };
    int bits : 3;
} Branch;

// The marks in the other order, on a struct that is only declared above.
@clone
@destroy
@equals
struct Leaf {
    char   *text @owned;
    Branch *up @owned;
};

static void set(const void *member, void *value) {
    memcpy((void *)member, &value, sizeof value);
}

static void fill(Branch *b, int depth) {
    memset((void *)b, 0, sizeof *b);
    b->name    = strdup("branch");
    b->n       = 2;
    b->tags    = calloc(2, sizeof *b->tags);
    b->tags[0] = strdup("one");
    b->codes   = calloc(2, sizeof(int));
    ((int *)b->codes)[1] = depth;
    b->view    = "shared";
    b->cursor  = b->name + 2;
    b->rows[0][1]  = strdup("cell");
    b->in[1].count = 3;
    b->in[1].v     = calloc(3, sizeof(double));
    b->in[1].v[2]  = 1.5;
    b->hidden      = strdup("hidden");
    b->a           = 5;
    b->bits        = -2;
    if (!depth)
        return;
    Branch *next = malloc(sizeof *next);
    fill(next, depth - 1);
    set(&b->next, next);
    b->child = malloc(sizeof *b->child);
    fill(b->child, depth - 1);
    b->leaf       = calloc(1, sizeof *b->leaf);
    b->leaf->text = strdup("leaf");
    b->leaf->up   = malloc(sizeof *b->leaf->up);
    fill(b->leaf->up, depth - 1);
}

@test void copies_everything(void) {
    Branch a, b;
    fill(&a, 3);
    AssertEq(a.clone(&b), 0);
    AssertTrue(b.name != a.name && b.tags != a.tags && b.codes != a.codes);
    AssertTrue(b.tags[0] != a.tags[0] && b.rows[0][1] != a.rows[0][1]);
    AssertTrue(b.next != a.next && b.next->next != a.next->next);
    AssertTrue(b.child != a.child && b.leaf != a.leaf);
    AssertTrue(b.in[1].v != a.in[1].v && b.hidden != a.hidden);
    AssertTrue(b.view == a.view && b.cursor == a.cursor);
    AssertEq(b.a, 5);
    AssertEq(b.bits, -2);
    AssertStrEq(b.next->child->leaf->up->tags[0], "one");
    b.cursor = 0;
    a.cursor = 0;
    a.destroy();
    fill(&a, 3);
    a.cursor = 0;
    for (Branch *x = a.next, *y = b.next; x; x = x->next, y = y->next)
        AssertStrEq(x->name, y->name);
    b.destroy();
    a.destroy();
}

@test void destroy_twice(void) {
    Branch a;
    fill(&a, 1);
    a.destroy();
    AssertTrue(!a.name && !a.tags && !a.codes && !a.rows[0][1] && !a.next);
    AssertTrue(!a.child && !a.leaf && !a.in[1].v && !a.hidden);
    AssertEq(a.n, 2);
    AssertStrEq(a.view, "shared");
    a.destroy();
}

@lifecycle
@equals
typedef struct {
    int   n;
    int  *v @owned(n);
    char *bytes @owned(n);
    void *any @owned @skip("clone", "equals");
} Sized;

@test void null_empty_and_negative(void) {
    Sized a = {0}, b;
    AssertEq(a.clone(&b), 0);
    AssertTrue(!b.v && !b.bytes && a == b);
    a.v = malloc(sizeof(int));
    AssertEq(a.clone(&b), 0);
    AssertTrue(b.v && b.v != a.v && a == b);
    b.destroy();
    a.n = -1;
    AssertEq(a.clone(&b), 0);
    AssertTrue(b.v && b.n == -1);
    b.destroy();
    a.n     = 3;
    a.bytes = malloc(3);
    memcpy(a.bytes, "a\0b", 3);
    free(a.v);
    a.v   = 0;
    a.any = malloc(1);
    AssertEq(a.clone(&b), 0);
    AssertTrue(!memcmp(b.bytes, "a\0b", 3) && !b.any);
    b.destroy();
    a.destroy();
    AssertTrue(!a.any);
}

@test void too_large(void) {
    struct {
        Sized before, copy, after;
    } s;
    int one = 1;
    memset(&s, 0x5a, sizeof s);
    Sized a = {.n = 1, .v = &one};
    AssertEq(a.clone(&s.copy), 0);
    AssertEq(s.after.n, 0x5a5a5a5a);
    AssertEq(s.before.n, 0x5a5a5a5a);
    s.copy.destroy();
}

typedef struct {
    int id;
} Handle;

static int open_handles;

@method(destroy) void handle_close(Handle *h) {
    if (h->id)
        open_handles--;
    h->id = 0;
}

@method(clone) int handle_copy(const Handle *h, Handle *out) {
    if (h->id == 99)
        return 1;
    out->id = h->id;
    open_handles++;
    return 0;
}

@lifecycle
typedef struct {
    char        *first @owned;
    const Handle one;
    Handle       two[2];
    int          n;
    Handle      *many @owned(n);
    Handle      *last @owned;
} Pool;

@test void members_with_their_own(void) {
    open_handles = 6;
    Pool a = {strdup("p"), {1}, {{2}, {3}}, 2, calloc(2, sizeof(Handle)),
              calloc(1, sizeof(Handle))};
    a.many[0].id = 4;
    a.many[1].id = 5;
    a.last->id   = 6;
    Pool b;
    AssertEq(a.clone(&b), 0);
    AssertEq(open_handles, 12);
    AssertEq(b.one.id + b.two[1].id + b.many[1].id + b.last->id, 15);
    b.destroy();
    AssertEq(open_handles, 6);

    // A copy that fails closes what it had copied, and nothing of the original.
    memset((void *)&b, 0x5a, sizeof b);
    int *ids[] = {(int *)&a.one.id, &a.two[1].id, &a.many[1].id, &a.last->id};
    for (int i = 0; i < 4; i++) {
        int was = *ids[i];
        *ids[i] = 99;
        AssertEq(a.clone(&b), 1);
        AssertEq(open_handles, 6);
        AssertEq(b.n, 0x5a5a5a5a);
        *ids[i] = was;
    }
    a.destroy();
    AssertEq(open_handles, 0);
}

static int closed;

static int close_log(FILE *f) {
    closed++;
    return fclose(f);
}

@lifecycle
typedef struct {
    FILE       *log @owned @free_with(close_log) @skip("clone");
    const char *name @free_with(free) @owned @skip("clone");
    int         runs @skip("clone");
    int         small : 4 @skip("clone");
    int         id;
    int         rest[] @skip("clone");
} Job;

@test void other_ways_to_free(void) {
    Job a = {tmpfile(), strdup("job"), 3, 2, 4}, b;
    AssertEq(a.clone(&b), 0);
    AssertTrue(!b.log && !b.name && !b.runs && !b.small);
    AssertEq(b.id, 4);
    b.destroy();
    AssertEq(closed, 0);
    a.destroy();
    a.destroy();
    AssertEq(closed, 1);
}

@lifecycle
typedef struct Node {
    int          v;
    char        *label @owned;
    struct {
        struct Node *next @owned;
    } links;
} Node;

@test void long_list(void) {
    Node head = {0};
    for (int i = 0; i < 300000; i++) {
        Node *n         = calloc(1, sizeof *n);
        n->v            = i;
        n->links.next   = head.links.next;
        head.links.next = n;
    }
    head.links.next->label = strdup("top");
    Node copy;
    AssertEq(head.clone(&copy), 0);
    int count = 0, same = 1;
    for (Node *x = head.links.next, *y = copy.links.next; x && y;
         x = x->links.next, y = y->links.next, count++)
        same &= x != y && x->v == y->v;
    AssertEq(count, 300000);
    AssertTrue(same);
    AssertStrEq(copy.links.next->label, "top");
    head.destroy();
    copy.destroy();
}

@lifecycle
struct Plain {
    int x;
};

@test void nothing_owned(void) {
    struct Plain a = {4}, b;
    AssertEq(Plain_clone(&a, &b), 0);
    AssertEq(b.x, 4);
    Plain_destroy(&b);
}

static int cleaned;

@destroy
typedef struct {
    int *p @owned;
} Scoped;

static void scope(void) {
    __attribute__((cleanup(Scoped_destroy))) Scoped s = {malloc(sizeof(int))};
    cleaned = s.p != 0;
}

@test void at_the_end_of_a_scope(void) {
    scope();
    AssertTrue(cleaned);
}

// @clone alone, with a destroy of another C name.
typedef struct Owner Owner;
@method(destroy) void close_owner(Owner *owner);

@clone
struct Owner {
    char *name @owned;
};

static int closed;

void close_owner(Owner *owner) {
    closed++;
    free(owner->name);
    owner->name = 0;
}

@test void own_destroy_of_the_struct(void) {
    Owner a = {strdup("ann")}, b;
    AssertEq(a.clone(&b), 0);
    AssertStrEq(b.name, "ann");
    AssertTrue(a.name != b.name);
    a.destroy();
    b.destroy();
    AssertEq(closed, 2);
}
