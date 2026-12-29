// new and delete from <cccc/new.h>.
#include <cccc/derive.h>
#include <cccc/new.h>
#include <cccc/testing.h>
#include <string.h>

typedef struct { int x, y; } Vec2;
typedef struct { int port = 80; const int id; int flags : 3 = 2; } Settings;
typedef struct { int n, d; } Ratio;
@ctor
Ratio ratio_make(int n, int d @default(1)) { return (Ratio){n * 2, d * 2}; }
typedef union { int i; float f; } Number;
typedef struct { _Alignas(64) int a; } Wide;
typedef struct { int a; } Raised __attribute__((aligned(64)));
typedef struct Link {
    int          value;
    struct Link *next = NULL;
} Link;

@destroy
typedef struct { char *name @owned; } Person;

static int destroyed;
typedef struct Counted Counted;
struct Counted {
    int  n;
    void destroy(Counted *self) { destroyed += self->n; }
};

[[cccc::test]]
void test_constructions(void) {
    Vec2 *v = new Vec2(3, .y = 4);
    AssertEq(v->x * 10 + v->y, 34);
    delete v;
    Settings *s = new Settings(.id = 7);
    AssertEq(s->port, 80);
    AssertEq(s->id, 7);
    AssertEq(s->flags, 2);
    delete s;
    Ratio *r = new Ratio(3);
    AssertEq(r->n * 10 + r->d, 62);
    delete r;
    Number *u = new Number(.f = 1.5f);
    AssertEq(u->f, 1.5f);
    delete u;
}

static int  made;
static Vec2 make(int x) { made++; return Vec2(x, x); }

[[cccc::test]]
void test_other_values(void) {
    made = 0;
    Vec2 *a = new make(5);
    AssertEq(made, 1);
    Vec2 *b = new *a;
    b->x = 9;
    AssertEq(a->x, 5);
    const Vec2 fixed = Vec2(1, 2);
    Vec2      *c = new fixed;
    c->x = 6;
    Vec2 *d = new (Vec2){7, 8};
    AssertEq(b->x + b->y + c->x + c->y + d->x, 9 + 5 + 6 + 2 + 7);
    delete a;
    delete b;
    delete c;
    delete d;
}

[[cccc::test]]
void test_alignment(void) {
    Wide   *w[8];
    Raised *r[8];
    for (int i = 0; i < 8; i++) {
        w[i] = new Wide(i);
        r[i] = new Raised(i);
        AssertEq((int)((unsigned long)w[i] % 64), 0);
        AssertEq((int)((unsigned long)r[i] % 64), 0);
    }
    for (int i = 0; i < 8; i++) {
        AssertEq(w[i]->a + r[i]->a, 2 * i);
        delete w[i];
        delete r[i];
    }
}

[[cccc::test]]
void test_nested(void) {
    Link *list = new Link(1, new Link(2, new Link(3)));
    int    sum  = 0;
    while (list) {
        Link *next = list->next;
        sum += list->value;
        delete list;
        list = next;
    }
    AssertEq(sum, 6);
}

static Counted *next_one(Counted **at) { made++; return *at; }

[[cccc::test]]
void test_destroy(void) {
    destroyed        = 0;
    Counted       *a = new Counted(1);
    const Counted *b = new Counted(20);
    delete a;
    delete b;
    AssertEq(destroyed, 21);
    a = NULL;
    delete a;
    AssertEq(destroyed, 21);
    made = 0;
    a    = new Counted(4);
    delete next_one(&a);
    AssertEq(made, 1);
    AssertEq(destroyed, 25);
    Person *p = new Person(strdup("Ada"));
    AssertStrEq(p->name, "Ada");
    delete p;
}

// An operand with a loop or a static local is still evaluated once.
[[cccc::test]]
void test_statement_operands(void) {
    made    = 0;
    Vec2 *v = new Vec2(({ static int k; for (;;) break; ++k; }), 0);
    AssertEq(v->x, 1);
    delete ({ for (;;) if (made++ > 2) break; v; });
    AssertEq(made, 4);
}

// The names stay free for other uses.
struct new { int new, delete; };
static int renamed(int new, int delete) { return new - delete; }

[[cccc::test]]
void test_hidden_names(void) {
    struct new n = {.new = 5, .delete = 2};
    Vec2      *v = new Vec2(n.new, n.delete);
    AssertEq(renamed(v->x, v->y), 3);
    delete v;
    int new = 4;
    AssertEq(new + 1, 5);
}
