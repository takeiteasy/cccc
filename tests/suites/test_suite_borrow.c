// Correct code that <cccc/borrow.h> must accept, in plain and @borrowed code.
// What it reports is in tests/smoke/borrow_reports.sh.
#include <cccc/borrow.h>
#include <cccc/testing.h>
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct node {
    struct node *next;
    char        *name;
};

static struct node *kept;
static char        *text;

static char *@owned copy(const char *s @noescape) {
    return strdup(s);
}
static void take(char *p @owned) {
    free(p);
}
static int make(char *@owned *out, int fail) {
    if (fail)
        return -1;
    *out = copy("made");
    return 0;
}

// ---- Plain code ------------------------------------------------------------

static int cleanup_label(int n) {
    int   rc = -1;
    char *a = NULL, *b = NULL;
    a = malloc(n);
    if (!a)
        goto out;
    b = strdup("x");
    if (!b)
        goto out;
    a[0] = 41;
    rc   = a[0] + (b[0] == 'x');
out:
    free(a);
    free(b);
    return rc;
}
[[cccc::test(return = 42)]]
int test_cleanup_label(void) {
    return cleanup_label(4);
}

static int late_flag(int n) {
    int   err = 0;
    char *p   = malloc(n);
    if (!p)
        err = 1;
    if (err)
        return 1;
    p[0] = 42;
    n    = p[0];
    free(p);
    return n;
}
static int flag_value(int n) {
    char *p  = malloc(n);
    bool  ok = p != NULL;
    if (!ok)
        return 1;
    free(p);
    return 42;
}
[[cccc::test(return = 42)]]
int test_null_test_kept_in_a_flag(void) {
    return late_flag(4) == 42 ? flag_value(4) : 0;
}

static struct node *push(struct node *list, const char *name) {
    struct node *n = malloc(sizeof *n);
    if (!n)
        abort();
    n->name = strdup(name);
    n->next = list;
    return n;
}
static void drop(struct node *list) {
    while (list) {
        struct node *next = list->next;
        free(list->name);
        free(list);
        list = next;
    }
}
static void drop_reversed(struct node *list) {
    for (struct node *prev = NULL; list; list = list->next) {
        free(prev);
        free(list->name);
        prev = list;
        if (!list->next) {
            free(prev);
            break;
        }
    }
}
[[cccc::test]]
void test_list(void) {
    kept = push(push(NULL, "a"), "b");
    AssertEq(kept->next->name[0], 'a');
    drop(kept);
    kept = NULL;
    drop_reversed(push(push(NULL, "a"), "b"));
}

static char *grow(int n) {
    size_t cap = 1, len = 0;
    char  *p = malloc(cap);
    if (!p)
        return NULL;
    while (n--) {
        if (len + 1 >= cap) {
            char *q = realloc(p, cap *= 2);
            if (!q) {
                free(p);
                return NULL;
            }
            p = q;
        }
        p[len++] = 'x';
    }
    p[len] = 0;
    return p;
}
[[cccc::test]]
void test_growing_buffer(void) {
    char *p = grow(20);
    AssertEq(strlen(p), 20);
    free(p);
    p = NULL;
    free(p);
}

static int free_when_set(int c) {
    char *p = NULL;
    if (c)
        p = malloc(3);
    if (p)
        free(p);
    return 42;
}
static int free_one_of(int c) {
    char *p = c ? malloc(1) : malloc(2);
    free(p);
    p = strdup("*");
    int r = *p;
    free(p);
    return r;
}
static int each_case(int c) {
    char *p = strdup("x");
    switch (c) {
        case 0:
            free(p);
            return 1;
        case 1:
        case 2:
            free(p);
            p = strdup("y");
            break;
        default:
            break;
    }
    int r = p[0];
    free(p);
    return r;
}
[[cccc::test]]
void test_branches(void) {
    AssertEq(free_when_set(0) + free_when_set(1), 84);
    AssertEq(free_one_of(1), 42);
    AssertEq(each_case(0) + each_case(1) + each_case(7), 1 + 'y' + 'x');
}

static void free_it(char **p) {
    free(*p);
}
static int cleaned(int c) {
    [[gnu::cleanup(free_it)]] char *p = strdup("x");
    if (c)
        return p[0];
    return 0;
}
static int stops(int c) {
    char *p = strdup("*");
    if (c)
        exit(3);
    c = p[0];
    free(p);
    return c;
}
[[cccc::test]]
void test_cleanup_and_noreturn(void) {
    AssertEq(cleaned(1), 'x');
    AssertEq(stops(0), 42);
}

static void kept_by_callee(char *p) {
    text = p;
}
[[cccc::test]]
void test_handed_to_code_that_does_not_say(void) {
    char *p = strdup("kept");
    kept_by_callee(p);
    p = strdup("held");
    struct node n = {.name = p};
    AssertEq(text[0] + n.name[0], 'k' + 'h');
    free(n.name);
    free(text);
    text = strdup("again");
    AssertEq(text[0], 'a');
    free(text);
}

[[cccc::test]]
void test_address_taken(void) {
    char *p = strdup("x"), **q = &p;
    free(p);
    *q = strdup("y");
    AssertEq(p[0], 'y');
    free(p);
}

static int two_places(struct node *a, struct node *b) {
    free(a->name);
    b->name = strdup("*");
    int r   = a->name[0];
    free(a->name);
    return r;
}
[[cccc::test]]
void test_the_same_member_twice(void) {
    struct node n = {.name = strdup("x")};
    AssertEq(two_places(&n, &n), 42);
}

[[cccc::test]]
void test_results_that_are_arguments(void) {
    char *p = strcpy(malloc(8), "abc");
    char *b = strchr(p, 'b');
    AssertEq(b ? *b : 0, 'b');
    free(p);
    uintptr_t bits = (uintptr_t)strdup("n");
    free((void *)bits);
}

[[cccc::test]]
void test_expressions(void) {
    char *p = ({
        char *q = malloc(4);
        q[0]    = 1;
        q;
    });
    p[0] += 2;
    p[0]++;
    char *end = p;
    end++;
    AssertEq(end - p, 1);
    AssertEq(p && p[0] == 4 ? 1 : 0, 1);
    free(p);
    int i = 0;
    do {
        char *s = strdup("x");
        if (!s)
            continue;
        i += s[0] == 'x';
        free(s);
    } while (i < 3);
}

static jmp_buf again;
[[cccc::test]]
void test_setjmp_is_left_alone(void) {
    char *volatile p = strdup("x");
    if (!setjmp(again))
        longjmp(again, 1);
    free(p);
}

[[cccc::test]]
void test_captured_by_a_block(void) {
    char *p      = strdup("*");
    int (^b)(void) = ^{
        return (int)p[0];
    };
    AssertEq(b(), 42);
    free(p);
}

[[cccc::test]]
void test_annotated(void) {
    char *p;
    if (make(&p, 1))
        p = copy("mine");
    AssertEq(p[0], 'm');
    take(p);
    if (!make(&p, 0))
        take(p);
}

[[cccc::test]]
void test_files(void) {
    FILE *f = tmpfile();
    if (!f)
        return;
    fputs("x", f);
    fflush(f);
    fclose(f);
}

extern int   posix_memalign(void **out, size_t align, size_t size);
extern FILE *open_memstream(char **out, size_t *size);
extern int   putenv(char *entry);

static int aligned(void) {
    void *p;
    if (posix_memalign(&p, 16, 32))
        return 0;
    free(p);
    return 1;
}
static int stream(void) {
    char  *b;
    size_t n;
    FILE  *f = open_memstream(&b, &n);
    if (!f)
        return 0;
    fputs("x", f);
    fclose(f);
    int c = b[0];
    free(b);
    return c;
}
static int lines(FILE *f) {
    char  *line = NULL;
    size_t cap  = 0;
    int    n    = 0;
    while (getline(&line, &cap, f) > 0)
        n += line[0] - '0';
    free(line);
    return n;
}
static int reopened(void) {
    FILE *f = fopen("/dev/null", "r");
    if (!f)
        return 0;
    f = freopen("/dev/null", "w", f);
    if (!f)
        return 0;
    fclose(f);
    return 1;
}
[[cccc::test]]
void test_libc_out_parameters(void) {
    AssertEq(aligned(), 1);
    AssertEq(stream(), 'x');
    AssertEq(reopened(), 1);
    FILE *f = tmpfile();
    if (!f)
        return;
    fputs("3\n4\n", f);
    rewind(f);
    AssertEq(lines(f), 7);
    fclose(f);
}

static int kept_entry(void) {
    char *entry = strdup("CCCC_BORROW=1");
    return putenv(entry);
}
static int kept_buffer(FILE *f) {
    char *b = malloc(64);
    if (!b)
        return 1;
    return setvbuf(f, b, _IOFBF, 64);
}
[[cccc::test]]
void test_libc_that_keeps_a_pointer(void) {
    AssertEq(kept_entry(), 0);
    char *value = getenv("CCCC_BORROW");
    unsetenv("CCCC_BORROW");
    free(value - strlen("CCCC_BORROW="));
    FILE *f = tmpfile();
    if (!f)
        return;
    AssertEq(kept_buffer(f), 0);
    fclose(f);
}

// ---- @borrowed code --------------------------------------------------------

struct person {
    char *name @owned;
    int  *ages @owned("count");
    int   count;
};

#pragma cccc borrowed begin
static int first(const char *s) {
    return s[0];
}
static int nullable(const char *s @nullable) {
    return s ? s[0] : 0;
}
static int strict_use(void) {
    char *p = copy("*");
    int   r = first(p) + nullable(NULL);
    take(p);
    return r;
}
static bool person_init(struct person *who, const char *name, int count) {
    who->name = copy(name);
    who->ages = calloc(count, sizeof *who->ages);
    if (!who->ages) {
        free(who->name);
        return false;
    }
    who->count = count;
    return true;
}
static void person_drop(struct person *who) {
    free(who->name);
    free(who->ages);
}
static char *@owned @nullable strict_grow(char *p @owned, int n) {
    while (n--) {
        char *q = realloc(p, 64 + n);
        if (!q) {
            free(p);
            return NULL;
        }
        p = q;
    }
    return p;
}
static int strict_cleanup(int c) {
    int   rc = -1;
    char *a = NULL, *b = NULL;
    a = malloc(4);
    if (!a)
        goto out;
    if (c)
        goto out;
    b = copy("x");
    rc = b[0];
out:
    free(a);
    free(b);
    return rc;
}
static void strict_unsafe(void) {
    char *p = copy("x");
    @unsafe {
        kept_by_callee(p);
    }
}
#pragma cccc borrowed end

[[cccc::test]]
void test_borrowed_code(void) {
    AssertEq(strict_use(), 42);
    struct person who;
    AssertTrue(person_init(&who, "ann", 3));
    AssertEq(who.name[0] + who.ages[2], 'a');
    person_drop(&who);
    char *p = strict_grow(copy("*"), 3);
    AssertEq(p[0], 42);
    free(p);
    AssertEq(strict_cleanup(0), 'x');
    AssertEq(strict_cleanup(1), -1);
    strict_unsafe();
    AssertEq(text[0], 'x');
    free(text);
}

// ---- What a struct owns ----------------------------------------------------

struct vec {
    int *data @owned;
    int  n;
};
struct pair {
    struct vec a, b;
};
struct link {
    struct link *next @owned;
    char        *text @owned @nullable;
    char        *label;
    int          n;
};
struct point {
    int x, y;
};

static struct vec shelf;

#pragma cccc borrowed begin
static bool vec_push(struct vec *v, int x) {
    int *bigger = realloc(v->data, (v->n + 1) * sizeof *bigger);
    if (!bigger)
        return false;
    v->data         = bigger;
    v->data[v->n++] = x;
    return true;
}
static int vec_sum(const struct vec *v) {
    int sum = 0;
    for (int i = 0; i < v->n; i++)
        sum += v->data[i];
    return sum;
}
static bool vec_equal(const struct vec *a, const struct vec *b) {
    return vec_sum(a) == vec_sum(b);
}
static void vec_append(struct vec *a, const struct vec *b) {
    for (int i = 0; i < b->n; i++)
        vec_push(a, b->data[i]);
}
static void vec_drop(struct vec *v) {
    free(v->data);
    v->data = NULL;
    v->n    = 0;
}
static void swap(struct point *a, struct point *b) {
    struct point t = *a;
    *a             = *b;
    *b             = t;
}
static void set_label(struct link *l, char *label) {
    @unsafe {
        l->label = label;
    }
    l->n++;
}

static int members(void) {
    struct pair t = {0};
    vec_push(&t.a, 40);
    vec_push(&t.b, 1);
    int *p = t.a.data; // t.b owns something else
    vec_push(&t.b, 1);
    vec_append(&t.a, &t.b);
    int sum = vec_sum(&t.a) * vec_equal(&t.a, &t.a);
    p       = t.a.data; // read again after the call
    sum += p[0] - 40;
    vec_drop(&t.a);
    vec_drop(&t.b);
    return sum;
}
static int moved_out(struct vec *v) {
    int *mine @owned = v->data;
    v->data          = NULL;
    v->n             = 0;
    vec_push(v, 1);
    int first = mine[0];
    free(mine);
    return first;
}
static int walk(struct link *list) {
    int sum = 0;
    for (struct link *l = list; l; l = l->next) {
        set_label(l, l->label);
        sum += l->n;
        if (l->text)
            sum += l->text[0];
    }
    return sum;
}
static void drop_links(struct link *l @owned) {
    while (l) {
        struct link *next = l->next;
        free(l->text);
        free(l);
        l = next;
    }
}
static struct link *@owned @nullable new_link(struct link *next @owned) {
    struct link *l = calloc(1, sizeof *l);
    if (!l) {
        drop_links(next);
        return NULL;
    }
    l->next = next;
    return l;
}
static int by_pointer(struct vec *v, int (*f)(const struct vec * @noescape),
                      int (^g)(const struct vec * @noescape)) {
    int *p = v->data;
    return f(v) + g(v) + p[0];
}
static int globals(void) {
    vec_push(&shelf, 42);
    int *p = shelf.data;
    printf("%s", ""); // libc leaves it alone
    int first = p[0];
    vec_drop(&shelf);
    return first;
}
static int same_point(void) {
    struct point p = {42, 0};
    swap(&p, &p);
    return p.x;
}
#pragma cccc borrowed end

static int read_over(FILE *f) {
    struct vec v = {0}, empty = {0};
    vec_push(&v, 1);
    fwrite(&empty, sizeof empty, 1, f);
    rewind(f);
    free(v.data);
    if (fread(&v, sizeof v, 1, f) != 1) // replaces v.data
        return 1;
    free(v.data);
    return v.n;
}

// Only @borrowed code goes by what a call might free.
static int reserved(struct vec *v) {
    int *p = v->data;
    vec_push(v, 0);
    v->n--;
    return p == v->data || v->data[0] == 42;
}

[[cccc::test]]
void test_owned_members(void) {
    AssertEq(members(), 42);
    AssertEq(globals(), 42);
    AssertEq(same_point(), 42);
    struct vec v = {0};
    AssertTrue(vec_push(&v, 42));
    AssertTrue(reserved(&v));
    AssertEq(by_pointer(&v, vec_sum, ^(const struct vec *w) { return w->n; }),
             85);
    AssertEq(moved_out(&v), 42);
    AssertEq(v.data[0], 1);
    vec_drop(&v);
    FILE *f = tmpfile();
    AssertTrue(f != NULL);
    AssertEq(read_over(f), 0);
    fclose(f);
    struct link *list = new_link(new_link(NULL));
    AssertEq(walk(list), 2);
    drop_links(list);
}

// ---- Elements and members --------------------------------------------------

struct entry {
    char *key @owned;
    int  n;
};
struct map {
    struct entry *slot @owned;
    int          cap;
};
struct tree {
    struct tree *lhs, *rhs;
    char        *tag @owned @nullable;
    int          kind;
};

#pragma cccc borrowed begin
static void vec_move(struct vec *to, struct vec *from) {
    for (int i = 0; i < from->n; i++)
        vec_push(to, from->data[i]);
    vec_drop(from);
}
static int apart(void) {
    struct vec v[4] = {0};
    for (int i = 0; i < 4; i++)
        vec_push(&v[i], 10 + i);
    int *p = v[0].data;
    vec_move(&v[2], &v[3]);
    vec_move(v + 2, v + 1);
    int sum = p[0] + vec_sum(&v[2]);
    for (int i = 1; i < 4; i++)
        vec_move(&v[i - 1], &v[i]);
    for (int i = 0; i < 4; i++)
        vec_drop(&v[i]);
    return sum;
}
static int members_apart(struct pair *s) {
    struct vec *a = &s->a, *b = &s->b;
    vec_push(a, 1);
    vec_push(b, 41);
    int *q = a->data;
    vec_push(&s->b, 0);
    int first = q[0];
    vec_move(a, b);
    first += a->data[1];
    vec_drop(a);
    return first;
}
static void exchange(struct vec *v, int i, int j) {
    struct vec t = v[i];
    v[i]         = v[j];
    v[j]         = t;
}
static void sort(struct vec *v, int n) {
    for (int i = 1; i < n; i++) {
        struct vec t = v[i];
        int        j = i;
        while (j > 0 && v[j - 1].n > t.n) {
            v[j] = v[j - 1];
            j--;
        }
        v[j] = t;
    }
}
static char *@owned *@owned @nullable copies(int n) {
    char *@owned *a = calloc(n, sizeof *a);
    if (!a)
        return NULL;
    for (int i = 0; i < n; i++)
        a[i] = copy("*");
    return a;
}
static bool matches(struct entry *e, const char *key) {
    e->n++;
    return !strcmp(e->key, key);
}
static struct entry *@nullable find(struct map *m, const char *key) {
    for (int i = 0; i < m->cap; i++) {
        struct entry *e = &m->slot[i];
        if (matches(e, key))
            return e;
    }
    return NULL;
}
static void rename_all(struct map *m, struct vec *seen) {
    for (int i = 0; i < m->cap; i++) {
        struct entry *e = &m->slot[i];
        if (!e->n)
            continue;
        char *key = copy("new");
        free(m->slot[i].key);
        m->slot[i].key = key;
        vec_push(seen, i);
    }
}
static bool add(struct map *m, const char *key) {
    struct entry *bigger = realloc(m->slot, (m->cap + 1) * sizeof *bigger);
    if (!bigger)
        return false;
    m->slot              = bigger;
    m->slot[m->cap].key  = copy(key);
    m->slot[m->cap++].n  = 0;
    return true;
}
static void reset(struct map *m, int i) {
    m->slot[i].n = 0;
}
static int reset_all(struct map *m) {
    int count = 0;
    for (int i = 0; i < m->cap; i++) {
        struct entry *e = &m->slot[i]; // taken again after each call
        if (!e->n)
            continue;
        count += e->n;
        reset(m, i);
    }
    return count;
}
static void map_drop(struct map *m) {
    for (int i = 0; i < m->cap; i++)
        free(m->slot[i].key);
    free(m->slot);
}
static void order(struct tree **a, struct tree **b) {
    if ((*a)->kind > (*b)->kind) {
        struct tree *t = *a;
        @unsafe {
            *a = *b;
            *b = t;
        }
    }
}
static int operands(struct tree *t) {
    order(&t->lhs, &t->rhs);
    struct tree *r = t->rhs;
    t->kind++;
    order(&t->rhs, &t->lhs);
    return r->kind;
}
#pragma cccc borrowed end

static int freed_from_the_end(char **names, int n) {
    while (n > 1)
        free(names[--n]);
    n--;
    free(names[n]);
    free(names);
    return n;
}
static void freed_by_pointer(char **names, int n) {
    for (char **p = names; n--; p++)
        free(*p);
    free(names);
}
static void freed_apart(char **names, int i, int j) {
    free(names[i]);
    free(names[j]);
    i += 2;
    free(names[i]);
    names[i] = NULL;
    free(names[i]);
    free(names);
}

[[cccc::test]]
void test_elements(void) {
    AssertEq(apart(), 10 + 12 + 13 + 11);
    struct vec v[3] = {0};
    for (int i = 0; i < 3; i++)
        for (int j = i; j < 3; j++)
            vec_push(&v[i], j);
    exchange(v, 0, 1);
    AssertEq(v[1].n, 3);
    sort(v, 3);
    for (int i = 0; i < 3; i++) {
        AssertEq(v[i].n, i + 1);
        vec_drop(&v[i]);
    }
    char **names = copies(3);
    AssertEq(names[2][0], 42);
    AssertEq(freed_from_the_end(names, 3), 0);
    freed_by_pointer(copies(2), 2);
    freed_apart(copies(3), 0, 1);
}

[[cccc::test]]
void test_pointer_to_member(void) {
    struct pair s = {0};
    AssertEq(members_apart(&s), 42);
    struct map m = {0};
    AssertTrue(add(&m, "a") && add(&m, "b"));
    AssertEq(find(&m, "b") - m.slot, 1);
    struct vec seen = {0};
    rename_all(&m, &seen);
    AssertEq(seen.n, 2);
    AssertEq(m.slot[0].key[0], 'n');
    AssertEq(reset_all(&m), 2);
    vec_drop(&seen);
    map_drop(&m);
    struct tree x = {.kind = 1}, y = {.lhs = &x, .kind = 2},
                t = {.lhs = &y, .rhs = &x};
    x.lhs = &y;
    AssertEq(operands(&t), 2);
    AssertEq(t.kind, 1);
}

// ---- What calls return -----------------------------------------------------

struct step {
    struct step *next @owned;
    int          k;
};
struct arena {
    int *room @owned;
    int  used;
};

static struct step *after(struct step *n) {
    return n->next;
}
static int free_steps(struct step *n @owned) {
    int sum = 0;
    while (n) {
        struct step *next = after(n);
        sum += n->k;
        free(n);
        n = next;
    }
    return sum;
}
static int words(char *line) {
    int n = 0;
    for (char *w = strtok(line, " "); w; w = strtok(NULL, " "))
        n++;
    return n;
}
static int suffix(const char *path) {
    char *s = strdup(path);
    if (!s)
        return -1;
    char *dot = strrchr(s, '.');
    int   c   = dot ? dot[1] : 0;
    free(s);
    return c;
}

#pragma cccc borrowed begin
static int *vec_at(const struct vec *v, int i) {
    return v->data + i;
}
static const char *@from() kind(const struct vec *v) {
    return v->n ? "full" : "empty";
}
static int *@from() room(struct arena *a, int n) {
    int *p = a->room + a->used;
    a->used += n;
    @unsafe {
        return p;
    }
}
static int *@from(a) larger(int *a, const int *b) {
    return *a > *b ? a : a + 1;
}
static int through_calls(struct vec *v, struct vec *w) {
    const char *k = kind(v);
    int        *a = vec_at(v, 0), *b = larger(v->data, w->data);
    vec_push(w, 1);
    int sum = *a + *b;
    vec_push(v, 5);
    a = vec_at(v, 0);
    return sum + *a + (k[0] == 'f');
}
static int from_arena(struct arena *a) {
    int *p = room(a, 1), *q = room(a, 1);
    *p     = 20;
    *q     = 22;
    return *p + *q;
}
#pragma cccc borrowed end

[[cccc::test]]
void test_results(void) {
    struct step *n = calloc(1, sizeof *n);
    n->k           = 20;
    n->next        = calloc(1, sizeof *n);
    n->next->k     = 22;
    AssertEq(free_steps(n), 42);
    char line[] = "a bc d";
    AssertEq(words(line), 3);
    AssertEq(suffix("a.c"), 'c');
    struct vec v = {0}, w = {0};
    vec_push(&v, 3);
    vec_push(&v, 4);
    vec_push(&w, 1);
    AssertEq(through_calls(&v, &w), 3 + 3 + 3 + 1);
    vec_drop(&v);
    vec_drop(&w);
    struct arena a = {calloc(4, sizeof(int))};
    AssertEq(from_arena(&a), 42);
    free(a.room);
}

// ---- Pointers to locals ----------------------------------------------------

struct vm {
    int *jump;
};
struct view {
    const int *at;
};

static char *digit(int n) {
    static char text[2];
    text[0] = '0' + n;
    return text;
}
static const char *word(int n) {
    const char *s    = n ? "one" : "none";
    char        b[4] = "two";
    if (n == 2)
        s = b;
    return s[0] == 't' ? "copied" : "kept";
}
static int each_time(int n) {
    int sum = 0;
    for (int i = 0; i < n; i++) {
        int x = i, *p = &x;
        if (i == 3)
            continue;
        sum += *p;
    }
    return sum;
}
static int once_more(int n) {
again:;
    int x = n, *p = &x;
    if (--*p > 0) {
        n--;
        goto again;
    }
    return *p + 42;
}
static int past(int k) {
    int x = 0;
    switch (k) {
        case 1: {
            int *p = &x;
            *p     = 42;
        }
        default:
            break;
    }
    return x;
}

#pragma cccc borrowed begin
static void set(int *out) {
    *out = 21;
}
static int out_parameter(void) {
    int x, y;
    set(&x);
    set(&y);
    return x + y;
}
static int jump(struct vm *vm, int fail) {
    int here = 0, *old = vm->jump;
    vm->jump = &here;
    set(vm->jump);
    if (fail) {
        vm->jump = old;
        return -1;
    }
    vm->jump = old;
    return here;
}
static int views(void) {
    int          x = 40, y = 2;
    struct view  a = {&x}, b = {0}, *at = &b;
    struct view *made = malloc(sizeof *made);
    at->at            = &y;
    if (!made)
        return -1;
    made->at = &x;
    int sum  = *made->at + *b.at;
    free(made);
    return a.at == &x ? sum : -1;
}
#pragma cccc borrowed end

[[cccc::test]]
void test_locals(void) {
    AssertEq(digit(4)[0], '4');
    AssertStrEq(word(2), "copied");
    AssertStrEq(word(1), "kept");
    AssertEq(each_time(5), 0 + 1 + 2 + 4);
    AssertEq(once_more(3), 42);
    AssertEq(past(1), 42);
    AssertEq(out_parameter(), 42);
    struct vm vm = {0};
    AssertEq(jump(&vm, 1), -1);
    AssertEq(jump(&vm, 0), 21);
    AssertTrue(!vm.jump);
    AssertEq(views(), 42);
}

// ---- What is kept ----------------------------------------------------------

struct ring {
    struct ring *next, *prev;
    const char  *name;
};

static int size_of(const char *s @noescape) {
    return (int)strlen(s);
}
static const char *current;

#pragma cccc borrowed begin
static void ring_start(struct ring *r) {
    r->next = r;
    r->prev = r;
}
static void ring_unlink(struct ring *r) {
    r->prev->next = r->next;
    r->next->prev = r->prev;
}
static void ring_add(struct ring *r, struct ring *more) {
    @unsafe {
        more->next    = r->next;
        more->prev    = r;
        r->next->prev = more;
        r->next       = more;
    }
}
static int with_current(const char *name, int (*use)(const char *s @noescape)) {
    const char *old = current;
    current         = name;
    int n           = use(current) + size_of(name);
    current         = old;
    return n;
}
static int on_stack(const char *name) {
    struct ring r = {0}, *at = &r;
    ring_start(at);
    at->name = name;
    return size_of(r.name);
}
static int not_returned(const char *name) {
    struct ring *r = calloc(1, sizeof *r);
    if (!r)
        return -1;
    r->name = name;
    int n   = size_of(r->name);
    free(r);
    return n;
}
#pragma cccc borrowed end

static int owned_still(void) {
    char *p = copy("abcd");
    int   n = p ? size_of(p) : -1;
    free(p);
    return n;
}

[[cccc::test]]
void test_kept(void) {
    struct ring a, b;
    ring_start(&a);
    ring_add(&a, &b);
    AssertTrue(a.next == &b && b.prev == &a);
    ring_unlink(&b);
    AssertTrue(a.next == &a);
    AssertEq(with_current("abc", size_of), 6);
    AssertTrue(!current);
    AssertEq(on_stack("ab"), 2);
    AssertEq(not_returned("abc"), 3);
    AssertEq(owned_still(), 4);
}

// ---- Loops -----------------------------------------------------------------

#pragma cccc borrowed begin
static const char *longer(const char *a, const char *b) {
    return strlen(a) >= strlen(b) ? a : b;
}
static int in_some_rounds(const char *s, int n) {
    int sum = 0;
    for (int i = 0; i < n; i++) {
        if (i & 1) {
            char b[8] = "abcd";
            sum += (int)strlen(i & 2 ? longer(b, b) : s);
            continue;
        }
        sum++;
    }
    return sum;
}
static int chained(int n) {
    struct ring last = {0};
    int         sum  = 0;
    for (int i = 0; i < n; i++) {
        struct ring head = {0}, *at = &head;
        for (int j = 0; j < n; j++)
            at = at->next = &last;
        sum += at == &last;
    }
    return sum;
}
static void same_object(struct ring *r) {
    struct ring *to = r->next ? r->next : r;
    to->name        = longer(r->name, "");
}
#pragma cccc borrowed end

[[cccc::test]]
void test_rounds(void) {
    AssertEq(in_some_rounds("ab", 4), 1 + 2 + 1 + 4);
    AssertEq(chained(3), 3);
    struct ring r = {0};
    r.name        = "x";
    same_object(&r);
    AssertStrEq(r.name, "x");
}

// ---- Copies of a struct ----------------------------------------------------

struct buf {
    char *p;
    int   n;
};
struct ints {
    int *data @owned;
    int  n;
};
union either {
    char *a, *b;
};

static struct buf new_buf(const char *s) {
    return (struct buf){strdup(s), (int)strlen(s)};
}
static void refill(struct buf *b) {
    b->p = strdup("new");
}
static int free_nodes(struct node *n) {
    int sum = 0;
    while (n) {
        struct node t = *n;
        free(n);
        sum += t.name[0] - '0';
        n = t.next;
    }
    return sum;
}
static int each(struct buf *v, int n) {
    struct buf t;
    int        sum = 0;
    for (int i = 0; i < n; i++) {
        t = v[i];
        sum += t.n;
        free(t.p);
    }
    return sum;
}
static int given_address(void) {
    struct buf t = {0}, *at = &t;
    refill(&t);
    int n = (int)strlen(t.p);
    free(t.p);
    *at = new_buf("ab");
    n += (int)strlen(t.p);
    free(t.p);
    char **p = &t.p;
    *p       = strdup("c");
    n += (int)strlen(t.p);
    free(t.p);
    return n;
}
static int through_libc(void) {
    struct buf t = {0};
    strtol("12x", &t.p, 10);
    int  n = t.p[0] == 'x';
    char bytes[sizeof t];
    struct buf from = {bytes, 5};
    memcpy(bytes, &from, sizeof from);
    t.p = NULL;
    memcpy(&t, bytes, sizeof t);
    return n + (t.p == bytes) + t.n;
}
static int overlapping(char *q) {
    union either u;
    u.a = malloc(3);
    free(u.a);
    u.b = q;
    return u.a[0];
}
static int grow_copy(struct buf *b) {
    struct buf t = *b;
    char      *q = realloc(t.p, 16);
    if (!q)
        return -1;
    t.p = q;
    *b  = t;
    return b->p[0];
}
static char partly(struct buf *b, int again) {
    char *q = strchr(b->p, 'a'), *was = b->p;
    if (again)
        refill(b);
    free(b->p);
    char c = again ? q[0] : 'a';
    if (again)
        free(was);
    return c;
}

#pragma cccc borrowed begin
static void push_int(struct ints *v, int x) {
    v->n += x;
}
static int total(struct ints v) {
    return v.n;
}
static void swap_ints(struct ints *a, struct ints *b) {
    struct ints t = *a;
    *a           = *b;
    *b           = t;
}
static void restore(struct ints *v) {
    struct ints saved = *v;
    push_int(v, 5);
    *v = saved;
}
static int work_on_copy(struct ints *v) {
    struct ints t = *v;
    push_int(&t, 1);
    *v = t;
    return v->data[0];
}
static int by_value(struct ints *v) {
    struct ints t = *v;
    int        n = total(t);
    return n + t.data[0];
}
static int take_out(struct ints *v) {
    struct ints old = *v;
    *v             = (struct ints){0};
    push_int(v, 1);
    int first = old.data ? old.data[0] : 0;
    free(old.data);
    return first;
}
#pragma cccc borrowed end

[[cccc::test]]
void test_copies(void) {
    struct node *a = malloc(sizeof *a), *b = malloc(sizeof *b);
    *a = (struct node){b, "1"};
    *b = (struct node){NULL, "2"};
    AssertEq(free_nodes(a), 3);
    struct buf v[2] = {new_buf("ab"), new_buf("cde")};
    AssertEq(each(v, 2), 5);
    AssertEq(given_address(), 3 + 2 + 1);
    AssertEq(through_libc(), 1 + 1 + 5);
    AssertEq(overlapping("z"), 'z');
    struct buf g = new_buf("abc");
    AssertEq(grow_copy(&g), 'a');
    AssertEq(partly(&g, 1), 'a');
    g = new_buf("abc");
    AssertEq(partly(&g, 0), 'a');
}

[[cccc::test]]
void test_owning_copies(void) {
    struct ints x = {malloc(4), 1}, y = {malloc(4), 2};
    AssertTrue(x.data && y.data);
    x.data[0] = 10;
    y.data[0] = 20;
    swap_ints(&x, &y);
    AssertEq(x.data[0] + x.n, 22);
    restore(&x);
    AssertEq(x.n, 2);
    AssertEq(work_on_copy(&x), 20);
    AssertEq(by_value(&x), 23);
    AssertEq(take_out(&x), 20);
    AssertEq(take_out(&y), 10);
    AssertTrue(!x.data && x.n == 1);
}

// ---- Structs that calls return ---------------------------------------------

struct span {
    int *p;
    int  n;
};
struct cell {
    int *item @owned;
    int  n;
};

static struct buf replaced(struct buf *b) {
    struct buf t = *b;
    b->p         = NULL;
    return t;
}
static char partly_searched(char *a, char *b, int use_b) {
    char *q = strchr(a, 'x'), *p = use_b ? b : a;
    a = NULL;
    free(p);
    return use_b ? q[0] : 'x';
}
static char chosen_twice(char *a, char *b, int first, int second) {
    char *q = strchr(first ? a : b, 'x'), *p = second ? a : b;
    a = b = NULL;
    free(p);
    return first != second ? q[0] : 'x';
}

#pragma cccc borrowed begin
static struct span whole(const struct ints *v) {
    return (struct span){v->data, v->n};
}
@from(v)
static struct span first_of(struct ints *v, struct ints *w) {
    w->n++;
    return whole(v);
}
static struct span fixed(void) {
    static int x[2] = {3, 4};
    return (struct span){x, 2};
}
static struct cell new_cell(int x) {
    struct cell c;
    c.item = malloc(sizeof *c.item);
    if (c.item)
        *c.item = x;
    c.n = 1;
    return c;
}
static int two_views(struct ints *v) {
    struct span a = whole(v), b = whole(v);
    return a.p[0] + b.p[0] + whole(v).n;
}
static int unrelated(struct ints *v, struct ints *w) {
    struct span a = first_of(v, w);
    push_int(w, 1);
    return a.p[0];
}
static int viewed_again(struct ints *v) {
    struct span a = whole(v);
    push_int(v, 1);
    a = whole(v);
    return a.p[0];
}
#pragma cccc borrowed end

[[cccc::test]]
void test_struct_results(void) {
    struct buf b = new_buf("abc"), t = replaced(&b);
    AssertTrue(!b.p && t.p[0] == 'a');
    free(t.p);
    t = new_buf("de");
    AssertEq(t.p[1], 'e');
    free(t.p);
    char *kept_y = strdup("y");
    AssertEq(partly_searched(strdup("x"), kept_y, 0), 'x');
    free(kept_y);
    char *kept_x = strdup("x");
    AssertEq(partly_searched(kept_x, strdup("y"), 1), 'x');
    free(kept_x);
    kept_x = strdup("x");
    AssertEq(chosen_twice(kept_x, strdup("y"), 1, 0), 'x');
    free(kept_x);
    struct cell c = new_cell(8);
    AssertEq(*c.item, 8);
    free(c.item);
    int         m[2] = {5, 6}, k[1] = {7};
    struct ints v = {m, 2}, w = {k, 1};
    AssertEq(two_views(&v), 12);
    AssertEq(unrelated(&v, &w), 5);
    AssertEq(viewed_again(&v), 5);
    AssertEq(fixed().p[1], 4);
}

// ---- Stores to members -----------------------------------------------------

struct two {
    char *a, *b;
};
struct outer {
    struct two  *in;
    union either any;
};

static int set_again(struct two *t, struct two *same) {
    free(t->a);
    same->a = strdup("b");
    int n   = t->a[0];
    free(t->a);
    return n;
}
static int through_pointer(struct two *t, char **at) {
    free(t->a);
    *at   = strdup("c");
    int n = t->a[0];
    free(t->a);
    return n;
}
static int leads_elsewhere(struct outer *o, struct two *next) {
    free(o->in->a);
    o->in = next;
    int n = o->in->a[0];
    free(o->in->a);
    return n;
}
static int in_union(struct outer *o) {
    free(o->any.a);
    o->any.b = strdup("e");
    int n    = o->any.a[0];
    free(o->any.a);
    return n;
}

[[cccc::test]]
void test_stores_to_members(void) {
    struct two t = {strdup("a")};
    AssertEq(set_again(&t, &t), 'b');
    t.a = strdup("a");
    AssertEq(through_pointer(&t, &t.a), 'c');
    struct two   next = {strdup("d")};
    struct outer o    = {&t};
    t.a = strdup("a");
    AssertEq(leads_elsewhere(&o, &next), 'd');
    o.any.a = strdup("a");
    AssertEq(in_union(&o), 'e');
}

// ---- Handing on a struct ---------------------------------------------------

struct owner {
    char *text @owned;
    union {
        char *left @owned;
        char *right @owned;
    };
};

static void owner_drop(struct owner *o @owned) {
    if (!o)
        return;
    free(o->text);
    free(o->left);
    free(o);
}
static void owners_drop(struct owner *o @owned, int n) {
    while (n--)
        free(o[n].left);
    free(o);
}
static struct owner *@owned new_owner(void) {
    struct owner *o = calloc(2, sizeof *o);
    if (!o)
        exit(1);
    o->text  = strdup("t");
    o->left  = strdup("l");
    return o;
}

#pragma cccc borrowed begin
static void hand_cleared(struct owner *o @owned) {
    free(o->text);
    o->text = NULL;
    owner_drop(o);
}
static void hand_set_again(struct owner *o @owned) {
    free(o->text);
    o->text = strdup("again");
    owner_drop(o);
}
static void hand_union(struct owner *o @owned) {
    free(o->left);
    o->right = NULL;
    owner_drop(o);
}
static void hand_elements(struct owner *o @owned) {
    for (int i = 0; i < 2; i++)
        free(o[i].text);
    owners_drop(o, 2);
}
#pragma cccc borrowed end

[[cccc::test]]
void test_handing_on_structs(void) {
    hand_cleared(new_owner());
    hand_set_again(new_owner());
    hand_union(new_owner());
    hand_elements(new_owner());
}

// ---- Freeing a struct ------------------------------------------------------

struct chain {
    struct chain *next @owned;
    char         *text @owned;
};
struct boxed {
    struct ints   in;
    struct chain *far @owned;
};

static int  touched;
static void touch(void) {
    touched++;
}
static void clear_ints(struct ints *v @noescape) {
    free(v->data);
    v->data = NULL;
}
static int by_other_name(void) {
    struct chain *c = calloc(1, sizeof *c), *same = c;
    if (!c)
        return 0;
    c->text = strdup("n");
    int r   = c->text[0];
    free(same->text);
    free(c);
    return r;
}
static int by_address(void) {
    struct chain *c = calloc(1, sizeof *c);
    if (!c)
        return 0;
    c->text     = strdup("a");
    char **text = &c->text;
    int    r    = (*text)[0];
    free(*text);
    free(c);
    return r;
}
static struct ints made(void) {
    struct ints v = {malloc(sizeof(int)), 1};
    if (v.data)
        v.data[0] = 7;
    return v;
}
static int passed(struct ints v) {
    int r = v.data ? v.data[0] : 0;
    free(v.data);
    return r;
}
static int pass_literal(int *p) {
    return passed((struct ints){p, 1}) + passed((struct ints){calloc(1, 4), 1});
}

#pragma cccc borrowed begin
static struct chain *@owned @nullable link_up(struct chain *next @owned @nullable) {
    struct chain *c = malloc(sizeof *c);
    if (!c)
        return next;
    c->text = strdup("l");
    if (!c->text) {
        free(c);
        return next;
    }
    c->next = next;
    return c;
}
static int free_chain(struct chain *c @owned @nullable) {
    int count = 0;
    while (c) {
        struct chain *next = c->next;
        free(c->text);
        free(c);
        c = next;
        count++;
    }
    return count;
}
static int free_chain_for(struct chain *c @owned @nullable) {
    int count = 0;
    for (struct chain *next; c; c = next, count++) {
        next = c->next;
        free(c->text);
        free(c);
    }
    return count;
}
static int free_chain_deep(struct chain *c @owned @nullable) {
    if (!c)
        return 0;
    int count = free_chain_deep(c->next);
    free(c->text);
    free(c);
    return count + 1;
}
static char *@owned take_text(struct chain *c @owned) {
    char *text = c->text;
    free_chain(c->next);
    free(c);
    return text;
}
static void free_maybe(struct ints *v @owned @nullable) {
    if (v)
        free(v->data);
    touch();
    free(v);
}
static void free_cleared(struct ints *v @owned) {
    clear_ints(v);
    free(v);
}
static void free_moved(struct ints *v @owned, struct ints *to) {
    *to = *v;
    touch();
    free(v);
}
static void free_array(struct ints *v @owned, int n) {
    for (int i = 0; i < n; i++)
        free(v[i].data);
    free(v);
}
static void free_array_by_pointer(struct ints *v @owned, int n) {
    for (struct ints *at = v; n--; at++)
        free(at->data);
    free(v);
}
static void free_parts(struct boxed *b @owned) {
    clear_ints(&b->in);
    free_chain(b->far);
    free(b);
}
static int fails(int c) {
    struct ints *v = malloc(sizeof *v);
    if (!v)
        return -1;
    if (c) {
        free(v);
        return 1;
    }
    v->data = malloc(4);
    free(v->data);
    free(v);
    return 0;
}
static int cleans_up(int c) {
    int          r = -1;
    struct ints  v = {0};
    struct chain t = {0};
    v.data = malloc(4);
    if (!v.data || c)
        goto out;
    t.text = strdup("t");
    r      = 0;
out:
    free(v.data);
    free(t.text);
    return r;
}
struct text_or_number {
    int is_text;
    union {
        char *text @owned;
        int  *number @owned;
    };
};
static void free_text_or_number(struct text_or_number *e @owned) {
    if (e->is_text)
        free(e->text);
    else
        free(e->number);
    free(e);
}
struct deep {
    struct {
        struct ints in;
    } part;
};
static void free_deep(struct deep *d @owned @nullable) {
    if (d)
        free(d->part.in.data);
    free(d);
}
#pragma cccc borrowed end

// A struct whose value goes on in ways other than a plain copy.
static struct ints one_of(int c) {
    struct ints v = {calloc(1, sizeof(int)), 1}, none = {0};
    if (!c)
        free(v.data);
    return c ? v : none;
}
static int pass_one_of(int c) {
    struct ints v = {calloc(1, sizeof(int)), 1}, none = {0};
    if (!c)
        free(v.data);
    return passed(c ? v : none);
}
static struct ints from_block(void) {
    return ({
        struct ints v = {calloc(1, sizeof(int)), 1};
        v;
    });
}
static struct boxed boxed_ints(void) {
    struct ints v = {calloc(1, sizeof(int)), 1};
    return (struct boxed){.in = v};
}
// More members than are followed.
struct wide {
    char *a @owned, *b @owned, *c @owned, *d @owned, *e @owned, *f @owned;
    char *g @owned, *h @owned, *i @owned, *j @owned, *k @owned, *l @owned;
    char *m @owned, *n @owned, *o @owned, *p @owned, *q @owned, *r @owned;
};
static struct wide wide(void) {
    struct wide w = {0};
    w.a           = strdup("a");
    w.r           = strdup("r");
    return w;
}
static void drop_ints(struct ints *v) {
    touched++;
    free(v->data);
}
static void at_scope_end(void) {
    [[gnu::cleanup(drop_ints)]]
    struct ints v = {calloc(1, sizeof(int)), 1};
}

static struct ints *@owned ints_array(int n) {
    struct ints *v = calloc(n, sizeof *v);
    if (!v)
        exit(1);
    for (int i = 0; i < n; i++)
        v[i].data = calloc(1, sizeof(int));
    return v;
}

[[cccc::test]]
void test_freeing_structs(void) {
    AssertEq(free_chain(link_up(link_up(NULL))), 2);
    AssertEq(free_chain_for(link_up(link_up(NULL))), 2);
    AssertEq(free_chain_deep(link_up(link_up(NULL))), 2);
    char *text = take_text(link_up(link_up(NULL)));
    AssertEq(text[0], 'l');
    free(text);
    AssertEq(by_other_name(), 'n');
    AssertEq(by_address(), 'a');
    AssertEq(passed(made()), 7);
    AssertEq(pass_literal(NULL), 0);
    free_maybe(NULL);
    free_maybe(ints_array(1));
    free_cleared(ints_array(1));
    struct ints moved;
    free_moved(ints_array(1), &moved);
    AssertEq(moved.data[0], 0);
    clear_ints(&moved);
    free_array(ints_array(3), 3);
    free_array_by_pointer(ints_array(3), 3);
    struct boxed *b = calloc(1, sizeof *b);
    AssertNotNull(b);
    b->in.data = malloc(4);
    b->far     = link_up(NULL);
    free_parts(b);
    AssertEq(fails(0) + fails(1), 1);
    AssertEq(cleans_up(0), 0);
    AssertEq(cleans_up(1), -1);
    AssertEq(touched, 3);
    struct text_or_number *e = calloc(1, sizeof *e);
    AssertNotNull(e);
    e->number = malloc(sizeof(int));
    free_text_or_number(e);
    free_deep(NULL);
    free_deep(calloc(1, sizeof(struct deep)));
    at_scope_end();
    AssertEq(touched, 4);
}

[[cccc::test]]
void test_moving_structs_out(void) {
    clear_ints(&(struct ints){one_of(1).data});
    AssertNull(one_of(0).data);
    AssertEq(pass_one_of(0) + pass_one_of(1), 0);
    AssertEq(passed(from_block()), 0);
    AssertEq(passed(boxed_ints().in), 0);
    struct wide w = wide();
    AssertEq(w.a[0] + w.r[0], 'a' + 'r');
    free(w.a);
    free(w.r);
}

// ---- Tests between indexes --------------------------------------------------

#pragma cccc borrowed begin
static void absorb(struct vec *to @noescape, const struct vec *from @noescape) {
    vec_push(to, from->n);
}
static void tested(struct vec *v, int i, int j) {
    if (i != j)
        absorb(&v[i], &v[j]);
    if (i > j || i < j)
        absorb(&v[i], &v[j]);
    if (i + 1 < j)
        absorb(&v[i + 1], &v[j]);
    if (i == j)
        return;
    absorb(&v[i], &v[j]);
}
static void asserted(struct vec *v, int i, int j) {
    assert(i != j);
    absorb(&v[i], &v[j]);
}
static void pairs(struct vec *v, int n) {
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            absorb(&v[i], &v[j]);
    for (size_t i = 0; i < (size_t)n; i++)
        for (size_t j = i; j-- > 0;)
            absorb(&v[i], &v[j]);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            if (i == j)
                continue;
            absorb(&v[i], &v[j]);
        }
}
static void triples(struct vec *v, int n) {
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            for (int k = j + 1; k < n; k++)
                absorb(&v[i], &v[k]);
}
static void from_both_ends(struct vec *v, int n) {
    int i = 0, j = n - 1;
    while (i < j) {
        absorb(&v[i], &v[j]);
        i++;
        j--;
    }
}
static void with_first(struct vec *v, int n, int m) {
    for (int i = 1; i < n; i++) {
        absorb(&v[0], &v[i]);
        absorb(v, &v[i]);
    }
    if (m)
        absorb(&v[0], &v[m]);
    for (int i = 0; i < n; i++)
        if (i > 0)
            absorb(&v[0], &v[i]);
}
static int held_index(struct vec *v, int n, int i) {
    struct vec *a = &v[i];
    int        *p = v[i].data;
    for (int j = 0; j < n; j++)
        if (j != i)
            absorb(&v[j], a);
    return p[0];
}
static void keep_last(struct vec *v, int n, int i) {
    int last = n - 1;
    if (i < last)
        absorb(&v[i], &v[last]);
    if (i < n - 1)
        absorb(&v[i], &v[n - 1]);
}
static int compact(struct vec *v, int n) {
    int to = 0;
    for (int i = 0; i < n; i++)
        if (vec_sum(&v[i]) > 0) {
            if (to != i)
                absorb(&v[to], &v[i]);
            to++;
        }
    return to;
}
static void rows(struct vec m[2][2], int i, int j) {
    if (i != j)
        absorb(&m[i][0], &m[j][0]);
    absorb(&m[0][0], &m[1][0]);
}

static void tested_pointers(struct vec *v, int n, int i) {
    struct vec *a = &v[i];
    for (int j = 0; j < n; j++) {
        struct vec *b = &v[j];
        if (a != b)
            absorb(a, b);
        if (a == b)
            continue;
        absorb(b, a);
    }
    if (a != v)
        absorb(a, v);
}

static int filled_apart(void) {
    struct vec v[2] = {0};
    v[0].data = calloc(1, sizeof(int));
    v[1].data = calloc(1, sizeof(int));
    for (int i = 0; i < 2; i++)
        free(v[i].data);
    v[0].data = calloc(1, sizeof(int));
    v[1].data = NULL;
    int first = v[0].data[0];
    free(v[0].data);
    return first;
}
static void empty_pairs(struct vec *v, int n) {
    for (int i = 0; i + 1 < n; i += 2) {
        free(v[i].data);
        free(v[i + 1].data);
        v[i].data     = NULL;
        v[i + 1].data = NULL;
        v[i].n = v[i + 1].n = 0;
    }
}
static void swap_data(struct vec *v, int i, int j) {
    if (i == j)
        return;
    int *t    = v[i].data;
    v[i].data = v[j].data;
    v[j].data = t;
}
#pragma cccc borrowed end

static void rotate(char **last, const char *s) {
    free(last[2]);
    last[2] = last[1];
    last[1] = last[0];
    last[0] = strdup(s);
}

static void with_four(void (^use)(struct vec *v)) {
    struct vec v[4] = {0};
    for (int i = 0; i < 4; i++)
        vec_push(&v[i], i + 1);
    use(v);
    for (int i = 0; i < 4; i++)
        vec_drop(&v[i]);
}

[[cccc::test]]
void test_comparing_indexes(void) {
    with_four(^(struct vec *v) {
        tested(v, 0, 2);
        AssertEq(v[0].n, 4);
        AssertEq(v[1].n, 2);
        tested(v, 3, 3);
        AssertEq(v[3].n, 1);
        asserted(v, 3, 2);
        AssertEq(v[3].n, 2);
    });
    with_four(^(struct vec *v) {
        pairs(v, 4);
        AssertEq(v[0].n, 7);
        AssertEq(v[3].n, 7);
        triples(v, 4);
        AssertEq(v[0].n, 10);
        from_both_ends(v, 4);
        AssertEq(v[1].n, 9);
        with_first(v, 4, 2);
        AssertEq(v[0].n, 21);
    });
    with_four(^(struct vec *v) {
        AssertEq(held_index(v, 4, 1), 2);
        AssertEq(v[1].n, 1);
        keep_last(v, 4, 3);
        keep_last(v, 4, 0);
        AssertEq(v[0].n, 4);
        AssertEq(compact(v, 4), 4);
    });
    static struct vec m[2][2];
    rows(m, 0, 1);
    AssertEq(m[0][0].n, 2);
    vec_drop(&m[0][0]);
}

[[cccc::test]]
void test_comparing_elements(void) {
    with_four(^(struct vec *v) {
        tested_pointers(v, 4, 1);
        AssertEq(v[1].n, 5);
        AssertEq(v[0].n, 2);
    });
}

[[cccc::test]]
void test_stores_to_elements(void) {
    AssertEq(filled_apart(), 0);
    with_four(^(struct vec *v) {
        swap_data(v, 0, 3);
        AssertEq(v[0].data[0], 4);
        AssertEq(v[3].data[0], 1);
        empty_pairs(v, 4);
        AssertNull(v[2].data);
    });
    char *last[3] = {0};
    rotate(last, "a");
    rotate(last, "b");
    rotate(last, "c");
    rotate(last, "d");
    AssertEq(last[2][0], 'b');
    for (int i = 0; i < 3; i++)
        free(last[i]);
}
