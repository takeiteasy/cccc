# <cccc/borrow.h>: each `// want:` comment is an error its line must give, and
# no other line may give one. Correct code is in tests/suites/test_suite_borrow.c.
. "$(dirname "$0")/lib.sh"

cat > head.h <<'EOF'
#include <cccc/borrow.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct node { struct node *next; char *name; char *mine @owned; };
extern char *shared;
void  keep(char *p);
void  take(char *p @owned);
char *@owned make_name(void);
char *@owned @nullable find_name(void);
void  fill(char *@owned *out);
int   fetch(char *@owned *out);
EOF

# check NAME [option...]: compiles NAME.c and compares the errors.
check() {
    name=$1
    shift
    awk '{ line = $0
           while ((at = index(line, "// want: ")) > 0) {
               line = substr(line, at + 9)
               end = index(line, " // want: ")
               print NR ": " (end ? substr(line, 1, end - 1) : line)
               if (!end) break
           } }' "$name.c" | sort > want
    "$CCCC" --max-errors=200 "$@" --emit=lowered -o out.c "$name.c" \
        2> err || :
    awk -v file="$name.c:" '
        index($0, file) == 1 { split(substr($0, length(file) + 1), n, ":")
                               line = n[1] }
        /\^ (error|warning): / { sub(/.*\^ (error|warning): /, "")
                                 sub(/ \[-W[a-z-]*\]$/, "")
                                 print line ": " $0 }' err |
        sort > got
    diff want got > diff || {
        cat diff err >&2
        fail "borrow reports: $name $*"
    }
    [ -s want ] || fail "$name wants nothing"
}

cat > plain.c <<'EOF'
#include "head.h"
int after_free(int c) {
    int *p = malloc(4);
    if (!p)
        return 1;
    free(p);
    if (c > 5)
        return *p; // want: 'p' is used after it was freed
    return 0;
}
void twice(char *p) {
    free(p);
    free(p); // want: 'p' is freed twice
}
void twice_by_copy(char *p) {
    char *q = p;
    free(p);
    free(q); // want: 'q' is freed twice
}
void twice_unless_null(int c) {
    char *p = NULL;
    if (c)
        p = malloc(8);
    free(p);
    free(p); // want: 'p' is freed twice
}
void two_owners(struct node *n) {
    char *p = make_name();
    take(p);
    n->mine = p; // want: 'p' is used after it was handed on
}
int by_offset(void) {
    char *p = malloc(8);
    if (!p)
        return 1;
    char *q = p + 3;
    free(p);
    return *q; // want: 'q' is used after it was freed
}
int early_return(int c) {
    char *p = malloc(8);
    if (!p)
        return 1;
    if (c)
        return 2; // want: 'p' is not freed before this return
    free(p);
    return 0;
}
void scope_end(void) {
    {
        char *p = malloc(8); // want: 'p' is not freed before its scope ends
    }
}
void loop_body(int n) {
    while (n--) {
        char *p = strdup("x"); // want: 'p' is not freed before its scope ends
        puts(p);
    }
}
void break_out(int n) {
    for (int i = 0; i < n; i++) {
        char *p = strdup("x"); // want: 'p' is not freed before its scope ends
        if (i > 3)
            break;
        free(p);
    }
}
void set_again(void) {
    char *p = malloc(8);
    p = malloc(9); // want: 'p' is set again before what it points to is freed
    free(p);
}
void not_kept(void) {
    strdup("x"); // want: what this call returns is never freed
    puts(strcat(strdup("x"), "y")); // want: what this call returns is never freed
}
int missed_label(int c) {
    char *a = malloc(1), *b = malloc(2);
    if (!a || !b)
        goto out;
    if (c)
        goto out;
    free(b);
out:
    free(a);
    return 0;
}
int unset(void) {
    int *p;
    return *p; // want: 'p' is used before it is set
}
int null_branch(int *p) {
    if (!p)
        return *p; // want: 'p' is null here
    return 0;
}
int null_and(struct node *n) {
    return n == NULL && n->next; // want: 'n' is null here
}
int in_switch(int c) {
    char *p = strdup("x");
    if (!p)
        return 0;
    switch (c) {
        case 1:
            free(p);
            return p[0]; // want: 'p' is used after it was freed
        case 2:
            return 2; // want: 'p' is not freed before this return
        default:
            free(p);
    }
    return 0;
}
int moved(void) {
    char *p = malloc(8);
    if (!p)
        return 1;
    char *q = realloc(p, 16);
    if (q) {
        int c = p[0]; // want: 'p' is used after it was freed
        free(q);
        return c;
    }
    return 2; // want: 'p' is not freed before this return
}
int member(struct node *n) {
    free(n->name);
    return n->name[0]; // want: 'n->name' is used after it was freed
}
int whole(struct node *n) {
    free(n);
    return n->name[0]; // want: 'n' is used after it was freed
}
int global(void) {
    free(shared);
    return shared[0]; // want: 'shared' is used after it was freed
}
char *stale_result(char *p) {
    free(p);
    return p; // want: 'p' is used after it was freed
}
void closed(void) {
    FILE *f = fopen("x", "r");
    if (!f)
        return;
    fclose(f);
    fputs("x", f); // want: 'f' is used after it was freed
}
int handed(void) {
    char *p = make_name();
    take(p);
    return p[0]; // want: 'p' is used after it was handed on
}
void parameter(char *p @owned, int c) {
    if (c)
        return; // want: 'p' is not freed before this return
    free(p);
}
void out_parameter(void) {
    char *p; // want: nothing
    fill(&p); // want: 'p' is not freed before its scope ends
}
void local_owner(char *p) {
    char *mine @owned = p; // want: 'p' is not freed before its scope ends
}
int incremented(void) {
    char *p = malloc(8);
    if (!p)
        return 1;
    p[0]++;
    p += 1;
    return 3; // want: 'p' is not freed before this return
}
int statement_expression(void) {
    char *p = ({ char *q = malloc(8); q; });
    return 1; // want: 'p' is not freed before this return
}
int conditional(int c) {
    char *p = c ? malloc(1) : malloc(2);
    free(p);
    return *p; // want: 'p' is used after it was freed
}
@unsafe void still_certain_is_quiet_here(void) {
    char *p = malloc(8);
}
void certain_in_unsafe(char *p) {
    @unsafe {
        free(p);
        free(p); // want: 'p' is freed twice
    }
}
void compound(char *p) {
    free(p);
    p[2] += 1; // want: 'p' is used after it was freed
}
EOF
sed -i.bak 's| // want: nothing$||' plain.c
check plain
check plain --plugin-opt=borrow=warn
check plain -include cccc/checked.h

cat > strict.c <<'EOF'
#include "head.h"
#pragma cccc borrowed begin
int look(const char *p);
void untold(void) {
    char *p = make_name();
    keep(p); // want: nothing says whether this call keeps 'p'; declare it in @borrowed code, or the parameter @noescape or @owned
}
void plain_member(struct node *n) {
    n->name = make_name(); // want: this value is owned, but is stored where nothing is declared @owned
}
char *plain_result(void) {
    return make_name(); // want: this value is owned, but the result of this function is not declared @owned
}
void not_owned(char *p) {
    free(p); // want: 'p' is not owned here
}
int untested(void) {
    char *p = malloc(8);
    p[0] = 1; // want: 'p' may be null here
    free(p);
    return 0;
}
int nullable(void) {
    char *p = find_name();
    int   c = look(p) + p[0]; // want: 'p' may be null here
    free(p);
    return c;
}
void nullable_parameter(int *p @nullable) {
    *p = 1; // want: 'p' may be null here
}
void one_way(int c) {
    char *p = make_name(); // want: 'p' may not be freed before its scope ends
    if (c)
        free(p);
}
int maybe_freed(int c) {
    char *p = make_name();
    if (c)
        free(p);
    int r = p[0]; // want: 'p' may be used after it was freed
    return r;     // want: 'p' may not be freed before this return
}
void tested_leak(void) {
    char *p = strdup("x"); // want: 'p' may not be freed before its scope ends
    if (p)
        puts(p);
}
void maybe_twice(int c) {
    char *p = make_name();
    if (c)
        free(p);
    free(p); // want: 'p' may already be freed
}
void lost_block(void) {
    char *p = malloc(8);
    p = realloc(p, 16); // want: 'p' is lost if this realloc fails
    free(p);
}
void address(void) {
    char  *p = make_name(); // want: 'p' cannot be followed, since its address is taken
    char **q = &p;
    free(*q); // want: '*q' is not owned here
}
long as_integer(void) {
    char *p = make_name();
    return (long)p; // want: 'p' cannot be followed from here
}
int maybe_unset(int c) {
    int *p, x = 1;
    if (c)
        p = &x;
    return *p; // want: 'p' may be used before it is set
}
#pragma cccc borrowed end
@borrowed int assembly(void) {
    __asm__(""); // want: assembly cannot be checked because of this
    return 0;
}
void block(void) {
    char *a = make_name();
    keep(a);
    @borrowed {
        char *b = make_name();
        keep(b); // want: nothing says whether this call keeps 'b'; declare it in @borrowed code, or the parameter @noescape or @owned
    }
}
EOF
check strict

cat > owner.h <<'EOF'
#include "head.h"
struct vec { int *data @owned; int n; };
struct pair { struct vec a, b; };
struct ctx {
    struct vec *v;
    char *name @owned, *plain;
    char *opt @owned @nullable;
};
struct link { struct link *next @owned; char *text @owned; int n; };
void vec_push(struct vec *v @noescape, int x);
void vec_drop(struct vec *v @owned);
void vec_eat(struct vec v);
void append(struct vec *a @noescape, struct vec *b @noescape);
void append_from(struct vec *a @noescape, const struct vec *b @noescape);
void grow(struct vec *v @noescape, int *from @noescape);
void ctx_reset(struct ctx *c @noescape);
void visit(struct link *l @noescape);
void log_line(const char *s @noescape);
struct app { char *name @owned; } app;
char *title @owned;
EOF

cat > members.c <<'EOF'
#include "owner.h"
int freed_member(struct vec *v) {
    int *p = v->data;
    free(v->data);
    return p[0]; // want: 'p' is used after it was freed
}
int handed_owner(struct vec *v @owned) {
    int *p = v->data;
    vec_drop(v);
    return p[0]; // want: 'p' is used after it was handed on
}
int local_struct(void) {
    struct vec s = {0};
    vec_push(&s, 1);
    int *p = s.data;
    free(s.data);
    return p[0]; // want: 'p' is used after it was freed
}
int global_owner(void) {
    char *p = title;
    free(title);
    title = 0;
    return p[0]; // want: 'p' is used after it was freed
}
int copied_result(void) {
    char *p = shared, *q = p;
    free(q);
    return p[0]; // want: 'p' is used after it was freed
}
int taken_out(struct vec *v) {
    int *mine @owned = v->data;
    v->data = 0;
    return mine[0]; // want: 'mine' is not freed before this return
}
int only_maybe(struct vec *v) {
    int *p = v->data;
    vec_push(v, 1);
    append(v, v);
    return p[0];
}
EOF
check members

cat > calls.c <<'EOF'
#include "owner.h"
#pragma cccc borrowed begin
int changed(struct vec *v) {
    int *p = v->data;
    vec_push(v, 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int through_copy(struct vec *v) {
    struct vec *w = v;
    int *p = v->data + 2;
    vec_push(w, 1);
    return *p; // want: 'p' may be used after a call that can free it
}
int freed_through_copy(struct vec *v) {
    struct vec *w = v;
    int *p = v->data;
    free(w->data);
    w->data = 0;
    return p[0]; // want: 'p' may be used after a call that can free it
}
int nested(struct ctx *c) {
    int *p = c->v->data;
    ctx_reset(c);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int member_struct(struct pair *t) {
    int *p = t->a.data;
    vec_push(&t->a, 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int local(void) {
    struct vec s = {0};
    vec_push(&s, 1);
    int *p = s.data;
    vec_push(&s, 2);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int by_value(struct vec *v) {
    int *p = v->data;
    vec_eat(*v);
    return p[0]; // want: 'p' may be used after a call that can free it
}
void in_loop(struct vec *v) {
    int *p = v->data;
    for (int i = 0; i < 3; i++) {
        p[0]++; // want: 'p' may be used after a call that can free it
        vec_push(v, i);
    }
}
int one_path(struct vec *v, int c) {
    int *p = v->data;
    if (c)
        vec_push(v, 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int by_pointer(struct vec *v, void (*f)(struct vec *p @noescape)) {
    int *p = v->data;
    f(v);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int by_block(struct vec *v, void (^f)(struct vec *p @noescape)) {
    int *p = v->data;
    f(v);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int stored(struct ctx *c) {
    char *p = make_name();
    free(c->name);
    c->name = p;
    ctx_reset(c);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int owned_node(struct link *l) {
    struct link *p = l->next;
    visit(l);
    return p->n; // want: 'p' may be used after a call that can free it
}
int from_global(void) {
    char *p = app.name;
    log_line("x");
    return p[0]; // want: 'p' may be used after a call that can free it
}
void overlap(struct vec *v, struct ctx *c) {
    append(v, v); // want: arguments 1 and 2 reach the same owner, and this call may change it
    append_from(v, v); // want: arguments 1 and 2 reach the same owner, and this call may change it
    grow(v, v->data); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void const_free(const struct vec *v) {
    free(v->data); // want: 'v' is const, so what it leads to may not be freed
}
void const_change(const struct ctx *c) {
    vec_push(c->v, 1); // want: 'c' is const, so this call may not change what it leads to
}
void cast_away(const struct vec *v) {
    vec_push((struct vec *)v, 1); // want: 'v' is const, so this call may not change what it leads to
}
void unmarked(struct ctx *c) {
    free(c->plain); // want: 'c->plain' is not owned here
}
int nullable_member(struct ctx *c) {
    return c->opt[0]; // want: 'c->opt' may be null here
}
#pragma cccc borrowed end
EOF
check calls
check calls -include cccc/checked.h

# Elements and members have an identity of their own.
cat > elements.c <<'EOF'
#include "owner.h"
struct grid { struct vec cell[3]; struct vec *rows; };
struct holder { struct pair t; };
struct entry { char *key @owned; int n; };
struct map { struct entry *slot @owned; int cap; };
int match(struct entry *e @noescape, const char *key @noescape);
void put(struct map *m @noescape, const char *key @noescape);
int number(void);

int freed(struct vec *v, int i) {
    int *p = v[i].data;
    free(v[i].data);
    return p[0]; // want: 'p' is used after it was freed
}
int read_again(struct vec *v, int i) {
    free(v[i].data);
    return v[i].data[0]; // want: 'v[i].data' is used after it was freed
}
void twice(char **names, int i) {
    free(names[i]);
    free(names[i]); // want: 'names[i]' is freed twice
}
void twice_offset(char **names, int i) {
    free(names[i + 1]);
    free(names[i + 1]); // want: 'names[i + 1]' is freed twice
}
void twice_first(char **names) {
    free(*names);
    free(names[0]); // want: '*names' is freed twice
}
void twice_nested(char *(*m)[4], int i, int j) {
    free(m[i][j]);
    free(m[i][j]); // want: 'm[i][j]' is freed twice
}
int part_of_freed(struct pair *t) {
    struct vec *a = &t->a;
    free(t);
    return a->n; // want: 'a' is used after it was freed
}
int element_of_freed(struct map *m, int i) {
    struct entry *e = &m->slot[i];
    free(m->slot);
    return e->n; // want: 'e' is used after it was freed
}
int only_maybe(struct vec *v, int i, int j) {
    int *p = v[i].data;
    vec_push(&v[i], 1);
    free(v[j].data);
    append(&v[i], &v[j]);
    return p[0];
}

#pragma cccc borrowed begin
int changed(struct vec *v, int i) {
    int *p = v[i].data;
    vec_push(&v[i], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int maybe_same(struct vec *v, int i, int j) {
    int *p = v[i].data;
    vec_push(&v[j], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int index_changed(struct vec *v, int i) {
    int *p = v[i].data;
    i++;
    vec_push(&v[i - 1], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int first_by_name(struct vec *v) {
    int *p = v->data;
    vec_push(&v[0], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int copied_base(struct vec *v, int i) {
    struct vec *w = v;
    int *p = v[i].data;
    vec_push(&w[i], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int unknown_index(struct vec *v) {
    int *p = v[number()].data;
    vec_push(&v[number()], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int captured_index(struct vec *v) {
    __block int i = 0;
    void (^step)(void) = ^{ i++; };
    int *p = v[i].data;
    step();
    vec_push(&v[i], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int member_array(struct grid *g, int i) {
    int *p = g->cell[i].data;
    vec_push(&g->cell[1], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int nested_member(struct holder *h, int i) {
    int *p = h[i].t.a.data;
    vec_push(&h[i].t.a, 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int whole_changed(struct map *m, int i) {
    struct entry *e = &m->slot[i];
    put(m, "x");
    return e->n; // want: 'e' may be used after a call that can free it
}
int through_member(struct pair *s) {
    struct vec *a = &s->a;
    int *q = s->a.data;
    vec_push(a, 1);
    return q[0]; // want: 'q' may be used after a call that can free it
}
int pointer_dropped(struct pair *s) {
    struct vec *a = &s->a;
    int *q = a->data;
    vec_push(a, 1);
    a = 0;
    return q[0]; // want: 'q' may be used after a call that can free it
}
int in_a_loop(struct vec *v, int n) {
    int *p = v[0].data;
    for (int i = 0; i < n; i++)
        vec_push(&v[i], 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
void overlap(struct vec *v, int i, int j) {
    struct vec a[2] = {0};
    append(&a[0], &a[0]); // want: arguments 1 and 2 reach the same owner, and this call may change it
    append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void const_element(const struct vec *v, int i) {
    free(v[i].data); // want: 'v' is const, so what it leads to may not be freed
}
#pragma cccc borrowed end
EOF
check elements
check elements -include cccc/checked.h

# What is known of two indexes ends when one changes, or where paths meet.
cat > indexes.c <<'EOF'
#include "owner.h"
void set(int *i @noescape);
#pragma cccc borrowed begin
void or_same(struct vec *v, int i, int j) {
    if (i <= j)
        append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void same(struct vec *v, int i, int j) {
    if (i == j)
        append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void set_again(struct vec *v, int i, int j, int k) {
    if (i != j) {
        j = k;
        append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
    }
}
void stepped(struct vec *v, int i, int j) {
    if (i != j) {
        j++;
        append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
    }
}
void one_path(struct vec *v, int i, int j, int c) {
    if (c && i == j)
        return;
    append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void address_taken(struct vec *v, int i, int j) {
    if (i != j) {
        set(&j);
        append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
    }
}
void offset(struct vec *v, int i, int j) {
    if (i != j)
        append(&v[i + 1], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void from_itself(struct vec *v, int n) {
    for (int i = 0; i < n; i++)
        for (int j = i; j < n; j++)
            append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void catches_up(struct vec *v, int n) {
    int i = 0, j = 20;
    while (n--) {
        append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
        i++;
    }
}
void found(struct vec *v, int n, int i) {
    int j = 0;
    for (; j < n; j++)
        if (j == i)
            break;
    append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void low_bits(struct vec *v, int i, int j) {
    if ((char)i == (char)j)
        append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
    if ((char)i)
        return;
    append(&v[0], &v[i]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void fraction(struct vec *v, int i) {
    if (i > 0.5)
        return;
    append(&v[0], &v[i]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void wraps(struct vec *v, unsigned i, unsigned j) {
    if (i - 1 < j)
        return;
    append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void element_moved(struct vec *v, int i, int j) {
    struct vec *a = &v[i];
    i = j + 1;
    append(a, &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void not_combined(struct vec *v, int i, int j, int k) {
    if (i < j && j < k)
        append(&v[i], &v[k]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void rows(struct vec m[3][3], int i, int j, int k) {
    append(&m[i][k], &m[j][0]); // want: arguments 1 and 2 reach the same owner, and this call may change it
    append(&m[1][i], &m[1][j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
#pragma cccc borrowed end
EOF
check indexes

# The same of two pointers to elements.
cat > pointers.c <<'EOF'
#include "owner.h"
#pragma cccc borrowed begin
void same(struct vec *v, int i, int j) {
    struct vec *a = &v[i], *b = &v[j];
    if (a == b)
        append(a, b); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void set_after(struct vec *v, int i, int j, int k) {
    struct vec *a = &v[i], *b = &v[j];
    if (a != b) {
        i = k;
        append(&v[i], b); // want: arguments 1 and 2 reach the same owner, and this call may change it
    }
}
void set_before(struct vec *v, int i, int j, int k) {
    struct vec *a = &v[i], *b = &v[j];
    i = k;
    if (a != b)
        append(&v[i], b); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
void either(struct vec *v, int i, int j, int k) {
    struct vec *a = &v[i], *b = k ? &v[j] : &v[0];
    if (a != b)
        append(&v[i], &v[j]); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
#pragma cccc borrowed end
EOF
check pointers

# A store to another element leaves the rest known, but not what may be the same
# memory by another name.
cat > beside.c <<'EOF'
#include "owner.h"
struct holder { struct vec *v; };
struct outer { struct holder *in; };
union two { char *a[2]; struct { char *x, *y; } s; };
extern char **shared_names;
void constants(struct vec *v) {
    free(v[0].data);
    v[1].data = 0;
    free(v[0].data); // want: 'v[0].data' is freed twice
}
void next(struct vec *v, int i) {
    free(v[i].data);
    v[i + 1].data = 0;
    free(v[i].data); // want: 'v[i].data' is freed twice
}
char tested(char **v, int i, int j) {
    if (i == j)
        return 0;
    free(v[i]);
    v[j] = 0;
    return v[i][0]; // want: 'v[i]' is used after it was freed
}
void looped(char **v, int n) {
    free(v[0]);
    for (int i = 1; i < n; i++)
        v[i] = 0;
    free(v[0]); // want: 'v[0]' is freed twice
}
void in_member(struct holder *h) {
    free(h->v[0].data);
    h->v[1].data = 0;
    free(h->v[0].data); // want: 'h->v[0].data' is freed twice
}
void in_rows(char *m[3][3]) {
    free(m[0][1]);
    m[1][1] = 0;
    free(m[0][1]); // want: 'm[0][1]' is freed twice
}
void maybe_same(char **v, int i, int j) {
    free(v[i]);
    v[j] = 0;
    free(v[i]);
}
void other_rows(char ***m) {
    free(m[0][0]);
    m[1][0] = 0;
    free(m[0][0]);
}
void other_holders(struct holder *h) {
    free(h[0].v[0].data);
    h[1].v[0].data = 0;
    free(h[0].v[0].data);
}
void other_names(char **v, char **w) {
    free(v[0]);
    w[1] = 0;
    free(v[0]);
}
void moved(char **v) {
    free(v[1]);
    v++;
    v[1] = 0;
    free(v[1]);
}
void in_global(void) {
    free(shared_names[0]);
    shared_names[1] = 0;
    free(shared_names[0]);
}
@borrowed void set_again(int c) {
    struct vec v[2];
    v[0].data = malloc(4);
    v[1].data = 0;
    if (c)
        free(v[0].data);
    v[0].data = malloc(4); // want: 'v[0].data' may be set again before what it points to is freed
    free(v[0].data);
}
void in_union(union two *u) {
    free(u->a[0]);
    u->a[1] = 0;
    u->s.x = 0;
    free(u->a[0]);
}
EOF
check beside

# What a call returned may point into its arguments.
cat > results.c <<'EOF'
#include "owner.h"
struct list { struct vec *all @owned; int n; };
int order(const void *a, const void *b);
int *@from(v) said(struct vec *v, int i);
int *@from(b) second(int *a, int *b);
struct link *after(struct link *n);
void vec_take(struct vec *v @owned);
int in_text(void) {
    char *s = strdup("a=b");
    if (!s)
        return 1;
    char *p = strchr(s, '=');
    free(s);
    return p ? p[1] : 0; // want: 'p' is used after it was freed
}
int in_key(void) {
    int  *all = calloc(4, sizeof *all), key = 0;
    int  *at  = bsearch(&key, all, 4, sizeof *all, order);
    free(all);
    return at[0]; // want: 'at' is used after it was freed
}
int moved_text(void) {
    char *s = strdup("a");
    if (!s)
        return 1;
    char *p = strchr(s, 'a'), *t = realloc(s, 9);
    if (!t) {
        free(s);
        return 0;
    }
    int c = p[0]; // want: 'p' is used after it was freed
    free(t);
    return c;
}
int handed(struct vec *v @owned) {
    int *p = said(v, 0);
    vec_take(v);
    return p[0]; // want: 'p' is used after it was handed on
}
int by_pointer(struct vec *v @owned, int *@from(v) (*get)(struct vec *v)) {
    int *p = get(v);
    vec_take(v);
    return p[0]; // want: 'p' is used after it was handed on
}
int silent(struct link *n @owned) {
    struct link *next = after(n);
    free(n);
    return next ? next->n : 0;
}
int *@from(n) no_pointer(int *a, int n) {
    return a + n; // want: @from takes the names of pointer parameters
}
#pragma cccc borrowed begin
int        *vec_at(struct vec *v, int i);
struct vec *list_at(const struct list *l, int i);
int        *either(int *a, int *b);
void        other(void);
int freed(struct link *n @owned) {
    struct link *next = after(n); // want: nothing says whether this call keeps 'n'; declare it in @borrowed code, or the parameter @noescape or @owned
    free(n);
    return next->n; // want: 'next' may be used after a call that can free it
}
int grown(struct vec *v) {
    int *p = vec_at(v, 0);
    vec_push(v, 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int through_two(struct vec *v, struct vec *w) {
    int *p = either(v->data, w->data);
    vec_push(w, 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int read_again(struct ctx *c) {
    int *p = c->v->data, *q = vec_at(c->v, 0);
    other();
    vec_push(c->v, 1);
    int n = p[0]; // want: 'p' may be used after a call that can free it
    return n + q[0]; // want: 'q' may be used after a call that can free it
}
int through_a_call(struct list *l) {
    int *p = list_at(l, 0)->data;
    vec_push(list_at(l, 0), 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
void two_results(struct list *l) {
    append(list_at(l, 0), list_at(l, 1)); // want: arguments 1 and 2 reach the same owner, and this call may change it
}
int *@from(a) wrong(int *a, int *b) {
    return b; // want: this may point into 'b', which @from does not name
}
const int *@from() none(struct vec *v) {
    return v->data; // want: this may point into 'v', which @from does not name
}
#pragma cccc borrowed end
EOF
check results
check results -include cccc/checked.h
printf '#include <cccc/borrow.h>\nint *@from(w) f(int *v);\n' > name.c
"$CCCC" --emit=lowered -o out.c name.c 2> err && fail "@from(w) compiled"
grep -q "undefined variable 'w'" err || { cat err >&2; fail "@from(w)"; }

# A pointer to a local ends with the local's scope.
cat > locals.c <<'EOF'
#include "owner.h"
struct vm { int *jump; };
int *shared_int;
int *returned(void) {
    int x = 1;
    return &x; // want: this returns the address of 'x', which ends here
}
int *copied(void) {
    int x = 1, *p = &x;
    return p; // want: this returns the address of 'x', which ends here
}
int *parameter(int k) {
    return &k; // want: this returns the address of 'k', which ends here
}
char *through_libc(void) {
    char b[4];
    char *p = strcpy(b, "abc");
    return strchr(p, 'b'); // want: this returns the address of 'b', which ends here
}
int *literal(void) {
    return (int[]){1, 2}; // want: this returns the address of a compound literal, which ends here
}
void *stack(void) {
    void *p = __builtin_alloca(4);
    return p; // want: this returns the address of a local, which ends here
}
int *member(void) {
    struct { int a, b; } s = {1, 2};
    return &s.b; // want: this returns the address of 's', which ends here
}
struct vec *owning(void) {
    struct vec v = {0};
    return &v; // want: this returns the address of 'v', which ends here
}
int inner(int c) {
    int *p;
    {
        int x = c;
        p = &x;
    }
    return *p; // want: 'p' points to 'x', whose scope has ended
}
int inner_array(int n) {
    int *p;
    {
        int v[n];
        v[1] = 1;
        p    = v + 1;
    }
    return p[0]; // want: 'p' points to 'v', whose scope has ended
}
int last_time(int n) {
    int *p = 0, sum = 0;
    for (int i = 0; i < n; i++) {
        if (p)
            sum += *p; // want: 'p' points to 'x', whose scope has ended
        int x = i;
        p     = &x;
    }
    return sum;
}
void silent(int c, int *q) {
    int x = 1, *p = q;
    if (c)
        p = &x;
    shared_int = p;
    log_line("");
}
#pragma cccc borrowed begin
int *id(int *p);
void stored(void) {
    int x      = 1;
    shared_int = &x; // want: this keeps the address of 'x', whose scope ends before it is set again
    log_line("");
}
int not_reset(struct vm *vm, int c) {
    int x = 1, *old = vm->jump;
    vm->jump = &x; // want: this keeps the address of 'x', whose scope ends before it is set again
    if (c)
        return 1;
    vm->jump = old;
    return 0;
}
int *maybe(int c, int *q) {
    int x = 1;
    return c ? &x : q; // want: this may return the address of 'x', which ends here
}
int *by_call(void) {
    int x = 1;
    return id(&x); // want: this may return the address of 'x', which ends here
}
int some_paths(int c) {
    int y = 1, *p = &y;
    if (c) {
        int x = 2;
        p     = &x;
    }
    return *p; // want: 'p' may point to 'x', whose scope has ended
}
#pragma cccc borrowed end
EOF
check locals
check locals -include cccc/checked.h

# What a parameter only borrows is not kept.
cat > keeps.c <<'EOF'
#include "owner.h"
struct item { char *name; struct item *next, *prev; };
struct items { struct item *head; };
char *current;
int  plain(char *p);
int  promise(char *p @noescape);
void promised(char *q @noescape) {
    current = q; // want: this keeps 'q' after the call, which only borrows it
}
void both(char *q @owned @noescape) {
    free(q); // want: a parameter is @owned or @noescape, not both
}
int still_ours(void) {
    char *p = malloc(4);
    if (!p)
        return 1;
    int r = promise(p);
    return r; // want: 'p' is not freed before this return
}
void silent(struct item *n, char *q) {
    n->name = q;
    current = q;
    plain(q);
}
#pragma cccc borrowed begin
void in_object(struct item *n, char *q) {
    n->name = q; // want: this keeps 'q' after the call, which only borrows it
}
void in_global(struct item *n) {
    current = n->name; // want: this keeps a pointer from 'n' after the call, which only borrows it
}
void pushed(struct items *l, struct item *n) {
    l->head = n; // want: this keeps 'n' after the call, which only borrows it
}
struct item *@owned made(char *q) {
    struct item *n = calloc(1, sizeof *n);
    if (!n)
        abort();
    n->name = q; // want: this keeps 'q' after the call, which only borrows it
    return n;
}
int one_path(char *q, int c) {
    char *old = current;
    current   = q; // want: this keeps 'q' after the call, which only borrows it
    if (c)
        return 1;
    current = old;
    return 0;
}
int calls(char *q, struct item *n) {
    char b[4] = "a";
    int  sum  = plain(q); // want: nothing says whether this call keeps 'q'; declare it in @borrowed code, or the parameter @noescape or @owned
    sum += plain(b); // want: nothing says whether this call keeps 'b'; declare it in @borrowed code, or the parameter @noescape or @owned
    return sum + plain(n->name); // want: nothing says whether this call keeps 'n->name'; declare it in @borrowed code, or the parameter @noescape or @owned
}
struct head { int n; };
struct buf { char *data @owned; };
struct head *parse(char *b);
struct head *@from(b) view(char *b);
char *either(char *a, char *b);
void refill(struct buf *b);
struct head *bytes(void) {
    char b[64];
    return parse(b); // want: this may return the address of 'b', which ends here
}
struct head *bytes_said(void) {
    char b[64];
    return view(b); // want: this may return the address of 'b', which ends here
}
int bytes_kept(struct buf *b) {
    struct head *h = parse(b->data);
    refill(b);
    return h->n; // want: 'h' may be used after a call that can free it
}
void second_lender(struct item *n, char *q) {
    n->name = either(n->name, q); // want: this keeps a pointer from 'q' after the call, which only borrows it
}
void first_lender(struct item *n, char *q) {
    n->name = either(q, n->name); // want: this keeps a pointer from 'q' after the call, which only borrows it
}
void either_object(struct item *a, struct item *b, int c) {
    struct item *to = c ? a : b;
    to->name        = a->name; // want: this keeps a pointer from 'a' after the call, which only borrows it
}
int by_pointer(char *q, int (*call)(char *p)) {
    return call(q); // want: nothing says whether this call keeps 'q'; declare it in @borrowed code, or the parameter @noescape or @owned
}
#pragma cccc borrowed end
EOF
check keeps
check keeps -include cccc/checked.h

cat > copies.c <<'EOF'
#include "head.h"
struct vec { int *data @owned; int n; };
struct buf { char *p; int n; };
struct deep { struct vec v; struct { char *anon; }; };
struct item { const char *name; int *at; };
extern struct item gi;
void init(struct buf *b);
void unseen(void);
void both(struct vec *v) {
    struct vec t = *v;
    free(t.data);
    free(v->data); // want: 'v->data' is freed twice
}
int original_freed(struct vec *v) {
    struct vec t = *v;
    free(v->data);
    return t.data[0]; // want: 't.data' is used after it was freed
}
void by_member(struct vec *v) {
    struct vec t;
    t.data = v->data;
    free(t.data);
    free(v->data); // want: 'v->data' is freed twice
}
void two_locals(void) {
    struct vec a;
    a.data       = malloc(8);
    struct vec b = a;
    free(a.data);
    free(b.data); // want: 'b.data' is freed twice
}
void unmarked(struct buf *b) {
    struct buf t, u;
    t = u = *b;
    free(t.p);
    free(u.p); // want: 'u.p' is freed twice
}
void nested(struct deep *d) {
    struct deep t = *d;
    struct vec  v = d->v;
    free(t.anon);
    free(d->anon); // want: 'd->anon' is freed twice
    free(t.v.data);
    free(v.data); // want: 'v.data' is freed twice
}
void element(struct buf *v, int i) {
    struct buf t = v[i];
    free(t.p);
    free(v[i].p); // want: 'v[i].p' is freed twice
}
void in_loop(struct buf *v, int n) {
    for (int i = 0; i < n; i++) {
        struct buf t = v[i];
        free(t.p);
        free(v[i].p); // want: 'v[i].p' is freed twice
    }
}
void after_loop(struct buf *b) {
    for (int i = 0; i < b->n; i++)
        b->p[i] = 0;
    struct buf t = *b;
    free(t.p);
    free(b->p); // want: 'b->p' is freed twice
}
void moved_bytes(struct buf *b) {
    struct buf t;
    memcpy(&t, b, sizeof t);
    free(t.p);
    free(b->p); // want: 'b->p' is freed twice
}
void either(struct buf *a, int c) {
    struct buf t = c ? *a : a[0];
    free(t.p);
    free(t.p); // want: 't.p' is freed twice
}
void literal(struct buf *b) {
    struct buf t = {b->p};
    free(t.p);
    free(b->p); // want: 'b->p' is freed twice
}
int across_a_call(void) {
    struct buf t;
    t.p = malloc(4);
    free(t.p);
    unseen();
    return t.p[0]; // want: 't.p' is used after it was freed
}
int zeros(void) {
    struct buf t = {0};
    unseen();
    return t.p[0]; // want: 't.p' is null here
}
void elements(struct vec *v, int i) {
    v[i] = v[i + 1];
    free(v[i].data);
    free(v[i + 1].data); // want: 'v[i + 1].data' is freed twice
}
#pragma cccc borrowed begin
void push(struct vec *v, int x);
int stale(struct vec *v) {
    struct vec t = *v;
    push(v, 1);
    return t.data[0]; // want: 't.data' may be used after a call that can free it
}
int stale_original(struct vec *v) {
    struct vec t = *v;
    push(&t, 1);
    return v->data[0]; // want: 'v->data' may be used after a call that can free it
}
int put_back(struct vec *v) {
    struct vec t = *v;
    push(v, 1);
    *v = t;
    return v->data[0]; // want: 'v->data' may be used after a call that can free it
}
void keeps(struct item *n, const char *name) {
    *n = (struct item){.name = name}; // want: this keeps 'name' after the call, which only borrows it
}
void keeps_later(struct item *n, const char *name) {
    struct item t = {0};
    t.name        = name;
    *n            = t; // want: this keeps 'name' after the call, which only borrows it
}
void keeps_local(void) {
    int x = 1;
    gi    = (struct item){.at = &x}; // want: this keeps the address of 'x', whose scope ends before it is set again
}
#pragma cccc borrowed end
EOF
check copies
cat > struct_results.c <<'EOF'
#include "head.h"
struct vec { int *data @owned; int n; };
struct view { int *p; int n; };
struct named { struct view v; const char *name; };
struct view plain_view(struct vec *v);
struct view on_stack(void) {
    int x[3] = {1};
    return (struct view){x, 3}; // want: this returns the address of 'x', which ends here
}
struct view set_later(void) {
    int         x = 1;
    struct view w;
    w.p = &x;
    w.n = 1;
    return w; // want: this returns the address of 'x', which ends here
}
int freed(struct vec *v) {
    struct view w = plain_view(v);
    free(w.p);
    return w.p[0]; // want: 'w.p' is used after it was freed
}
int searched(char *text) {
    while (*text == ' ')
        text++;
    char *at = strchr(text, '=');
    if (!at)
        return 0;
    free(text);
    return at[0]; // want: 'at' is used after it was freed
}
int chosen(char *a, char *b, int first) {
    char *text = first ? a : b, *at = strchr(text, 'x');
    a = b = NULL;
    free(text);
    return at[0]; // want: 'at' is used after it was freed
}
#pragma cccc borrowed begin
void push(struct vec *v, int x);
struct view view(struct vec *v);
@from(v) struct view of(struct vec *v, struct vec *w);
struct view after(struct vec *v, struct vec *w) @from(w);
struct named both(struct vec *v, const char *name);
int initialized(struct vec *v) {
    struct view w = view(v);
    push(v, 1);
    return w.p[0]; // want: 'w.p' may be used after a call that can free it
}
int by_member(struct vec *v) {
    int *p = view(v).p;
    push(v, 1);
    return p[0]; // want: 'p' may be used after a call that can free it
}
int nested(struct vec *v, const char *s) {
    struct named w = both(v, s);
    push(v, 1);
    return w.v.p[0]; // want: 'w.v.p' may be used after a call that can free it
}
int before_mark(struct vec *v, struct vec *w) {
    struct view a = of(v, w);
    push(w, 1);
    int n = a.p[0];
    push(v, 1);
    return n + a.p[0]; // want: 'a.p' may be used after a call that can free it
}
int after_mark(struct vec *v, struct vec *w) {
    struct view a = after(v, w);
    push(v, 1);
    int n = a.p[0];
    push(w, 1);
    return n + a.p[0]; // want: 'a.p' may be used after a call that can free it
}
@from(v) struct view undeclared(struct vec *v, struct vec *w) {
    push(v, 1);
    return (struct view){w->data, 1}; // want: this may point into 'w', which @from does not name
}
struct view of_local(void) {
    struct vec v = {0};
    return view(&v); // want: this may return the address of 'v', which ends here
}
#pragma cccc borrowed end
EOF
check struct_results
check struct_results -include cccc/checked.h
check copies -include cccc/checked.h

# A store to one member leaves the others alone.
cat > stores.c <<'EOF'
#include "head.h"
struct two { char *a; char *b; int n; };
struct outer { struct two *in; struct two part; };
void same_struct(struct two *t) {
    free(t->a);
    t->b = NULL;
    free(t->a); // want: 't->a' is freed twice
}
void other_struct(struct two *t, struct two *u) {
    free(t->a);
    u->b = NULL;
    free(t->a); // want: 't->a' is freed twice
}
void further_in(struct outer *o, char *p) {
    free(o->in->a);
    o->part.b = p;
    free(o->in->a); // want: 'o->in->a' is freed twice
}
EOF
check stores

# Handing on a struct hands on what its members own.
cat > handed.c <<'EOF'
#include "head.h"
struct vec { int *data @owned; int n; };
struct outer { struct vec in; struct vec *far @owned; };
struct link { struct link *next @owned; char *text @owned; };
void vec_drop(struct vec *v @owned);
void outer_drop(struct outer *o @owned);
void link_drop(struct link *l @owned);
void pool_put(void *p @owned);
void member(struct vec *v @owned) {
    free(v->data);
    vec_drop(v); // want: 'v->data' was freed, but is handed on with 'v'
}
void both_copies(struct vec *v @owned) {
    struct vec t = *v;
    vec_drop(&t);
    vec_drop(v); // want: 'v->data' was handed on, but is handed on again with 'v'
}
void rest_of_list(struct link *l @owned) {
    link_drop(l->next);
    link_drop(l); // want: 'l->next' was handed on, but is handed on again with 'l'
}
void further_in(struct link *l @owned) {
    free(l->next->text);
    link_drop(l); // want: 'l->next->text' was freed, but is handed on with 'l'
}
void nested(struct outer *o @owned) {
    free(o->in.data);
    outer_drop(o); // want: 'o->in.data' was freed, but is handed on with 'o'
}
void by_pointer(struct vec **v) {
    free((*v)->data);
    vec_drop(*v); // want: '(*v)->data' was freed, but is handed on with '*v'
}
void other_name(struct vec *v @owned) {
    int *p = v->data;
    free(p);
    vec_drop(v); // want: 'v->data' was freed, but is handed on with 'v'
}
void on_one_path(struct vec *v @owned, int c) {
    if (c)
        free(v->data);
    vec_drop(v);
}
void takes_bytes(struct vec *v @owned) {
    free(v->data);
    pool_put(v);
}
#pragma cccc borrowed begin
void may_be(struct vec *v @owned, int c) {
    if (c)
        free(v->data);
    vec_drop(v); // want: 'v->data' may have been freed, but is handed on with 'v'
}
#pragma cccc borrowed end
EOF
check handed

# What a struct owns is lost with it.
cat > released.c <<'EOF'
#include "head.h"
struct vec { int *data @owned; int n; };
struct two { char *a @owned; char *b @owned; };
struct outer { struct vec in; struct { char *text @owned; }; struct two *far @owned; };
struct link { struct link *next @owned; char *text @owned; };
struct vec whole;
void unseen(void);
struct two *error_path(void) {
    struct two *t = calloc(1, sizeof *t);
    if (!t)
        return NULL;
    t->a = strdup("x");
    t->b = strdup("y");
    if (!t->b) {
        free(t); // want: 't->a' is not freed before 't', which owns it
        return NULL;
    }
    return t;
}
void after_a_call(void) {
    struct two *t = malloc(sizeof *t);
    if (!t)
        return;
    t->a = strdup("x");
    unseen();
    free(t); // want: 't->a' is not freed before 't', which owns it
}
void still_in_hand(void) {
    struct two *t = malloc(sizeof *t);
    if (!t)
        return;
    char *p = strdup("x"); // want: 'p' is not freed before its scope ends
    t->a    = p;
    free(t);
}
int early_return(int c) {
    struct vec v;
    v.data = malloc(4);
    if (c)
        return 1; // want: 'v.data' is not freed before this return
    free(v.data);
    return 0;
}
void nested(void) {
    struct outer o = {0};
    o.in.data      = malloc(4); // want: 'o.in.data' is not freed before its scope ends
    o.text         = strdup("x");
    free(o.text);
}
void set_again(struct vec *v) {
    v->data = malloc(4);
    v->data = malloc(8); // want: 'v->data' is set again before what it points to is freed
}
void set_as_a_whole(void) {
    struct vec v = {malloc(4), 1};
    v            = (struct vec){malloc(8), 2}; // want: 'v.data' is set again before what it points to is freed
    free(v.data);
}
void global(void) {
    whole.data = malloc(4);
    whole.data = NULL; // want: 'whole.data' is set again before what it points to is freed
}
void not_certain(struct vec *v @owned) {
    free(v);
}
#pragma cccc borrowed begin
struct vec *@owned vec_new(void);
void vec_clear(struct vec *v);
int  vec_len(const struct vec *v);
void given(struct vec *v @owned) {
    free(v); // want: 'v->data' may not be freed before 'v', which owns it
}
void result(void) {
    struct vec *v = vec_new();
    free(v); // want: 'v->data' may not be freed before 'v', which owns it
}
void on_one_path(struct vec *v @owned, int c) {
    if (c)
        free(v->data);
    free(v); // want: 'v->data' may not be freed before 'v', which owns it
}
void one_of_two(struct two *t @owned) {
    free(t->a);
    free(t); // want: 't->b' may not be freed before 't', which owns it
}
void only_read(struct vec *v @owned) {
    unseen();
    vec_len(v);
    free(v); // want: 'v->data' may not be freed before 'v', which owns it
}
int taken_and_lost(struct vec *v @owned) {
    int *p = v->data;
    free(v);
    return p ? 1 : 0; // want: 'p' is not freed before this return
}
void other_part(struct outer *o @owned) {
    vec_clear(&o->in);
    free(o->text);
    free(o); // want: 'o->far' may not be freed before 'o', which owns it
}
void stored_on_one_path(int c) {
    struct vec v = {0};
    if (c)
        v.data = malloc(4); // want: 'v.data' may not be freed before its scope ends
}
struct two *@owned @nullable wrong_label(void) {
    struct two *t = malloc(sizeof *t);
    if (!t)
        return NULL;
    t->a = strdup("x");
    if (!t->a)
        goto out;
    t->b = strdup("y");
    if (!t->b)
        goto out;
    return t;
out:
    free(t); // want: 't->a' may not be freed before 't', which owns it
    return NULL;
}
void each_round(struct vec *v, int n) {
    while (n--)
        v->data = malloc(4); // want: 'v->data' may be set again before what it points to is freed
}
#pragma cccc borrowed end
EOF
check released
check released -include cccc/checked.h

# The option takes two values, and the checker leaves the program alone.
if "$CCCC" --plugin-opt=borrow=no --emit=lowered -o out.c plain.c \
        2> err || ! grep -q "borrow is warn or error, not 'no'" err; then
    fail "--plugin-opt=borrow=no"
fi
printf '#include <stdlib.h>\nstruct s { int *d; };\nint m(struct s *v) { int *p = v->d; free(v->d); v->d = 0; return p != 0; }\nint main(void) { int *p = malloc(4); if (!p) return 1; *p = 42; int r = *p; free(p); return r; }\n' > same.c
"$CCCC" --emit=lowered -o a.c same.c > /dev/null
"$CCCC" --plugin=borrow --emit=lowered -o b.c same.c > /dev/null
cmp a.c b.c

# A bounds cast is the pointer it is given.
cat > casts.c <<'EOF'
#include <cccc/checked.h>
#include "head.h"
struct vec { int *data @owned @array @count(n); int n; };
int after_free(int *p @array @count(4)) {
    int *q @array @count(2) = dynamic_count(p, 2);
    free(p);
    return q[0]; // want: 'q' is used after it was freed
}
int lost(int n) {
    int *p @array @count(n) = assume_count((int *)malloc(n * sizeof *p), n);
    if (!p)
        return 0;
    return p[0]; // want: 'p' is not freed before this return
}
@borrowed int replaced(struct vec *v) {
    int *q @array @count(2) = dynamic_bounds(v->data, v->data, v->data + 2);
    free(v->data);
    v->data = 0;
    v->n = 0;
    return q[0]; // want: 'q' is used after it was freed
}
@borrowed int narrowed(int n) {
    int *p @array @count(n) = malloc(n * sizeof *p);
    int *q @array @count(2) = assume_byte_count(dynamic_count(p, 2), 8);
    if (!q) {
        free(p);
        return 0;
    }
    int first = q[0] = 1;
    free(p);
    return first;
}
EOF
check casts

# Two inputs share one pass.
printf '#include <cccc/borrow.h>\n#include <stdlib.h>\nvoid f(char *p) { free(p); free(p); }\n' > one.c
printf '#include <cccc/borrow.h>\n#include <stdlib.h>\nvoid g(char *q) { free(q); free(q); }\nint main(void) { return 42; }\n' > two.c
"$CCCC" run one.c two.c 2> err && fail "two inputs compiled"
[ "$(grep -c 'is freed twice' err)" = 2 ] || { cat err >&2; fail "two inputs"; }

# A reload checks what it reads, and keeps the old code when it refuses.
printf '%s\n' '#include <cccc/borrow.h>' '#include <stdlib.h>' \
    'int use(void) { char *p = malloc(4); free(p); return 41; }' > use.c
sed 's/return 41/free(p); return 40/' use.c > bad.new
sed 's/return 41/return 42/' use.c > good.new
cat > main.c <<'EOF'
#include <stdlib.h>
int use(void);
static void stop(void) {}
int main(void) {
    system("cp $NEXT use.c");
    stop();
    return use();
}
EOF
cp use.c first.c
for next in bad.new:41 good.new:42; do
    cp first.c use.c
    printf '%s\n' "break stop" "continue" "reload use.c" "continue" "quit" |
        NEXT=${next%:*} "$CCCC" debug use.c main.c > out.txt 2>&1
    got=$?
    [ $got -eq ${next#*:} ] || {
        cat out.txt >&2
        fail "reload of ${next%:*}: exit $got"
    }
done

# A struct completed by a later entry owns what it says there.
printf '%s\n' '#include <cccc/borrow.h>' \
    'struct vec; struct ctx { struct vec *v; };' \
    'void reset(struct ctx *c @noescape) { (void)c; }' \
    '@borrowed int f(struct ctx *c) { reset(c); return 0; }' \
    'struct vec { int *data @owned; };' \
    '@borrowed int g(struct ctx *c) { int *p = c->v->data; reset(c); return p[0]; }' \
    ':quit' | "$CCCC" repl > out.txt 2>&1
grep -q "'p' may be used after a call that can free it" out.txt || {
    cat out.txt >&2
    fail "repl: completed struct"
}

# The REPL refuses the entry and goes on.
printf '%s\n' '#include <cccc/borrow.h>' '#include <stdlib.h>' \
    'void f(char *p) { free(p); free(p); }' \
    'int g(char *p) { free(p); return 41; }' 'g(malloc(2)) + 1' ':quit' |
    "$CCCC" repl > out.txt 2>&1
grep -q "'p' is freed twice" out.txt && grep -q '42' out.txt || {
    cat out.txt >&2
    fail "repl"
}
