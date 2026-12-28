# Each allocation of a generated clone fails in turn: what it had copied is
# freed, and the target is left alone.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)

cat >count.c <<'EOF2'
#include <stdlib.h>
long live, budget = -1;
void *count_calloc(size_t n, size_t size) {
    if (!budget)
        return 0;
    if (budget > 0)
        budget--;
    live++;
    return calloc(n, size);
}
void count_free(void *p) {
    if (p)
        live--;
    free(p);
}
EOF2
cat >clone.c <<'EOF2'
#include <cccc/derive.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern long live, budget;

typedef struct Leaf Leaf;

@lifecycle
@equals
typedef struct Tree {
    char         *name @owned;
    int           n, k;
    char *@owned *tags @owned(n);
    struct Tree  *next @owned;
    struct Tree  *kid @owned;
    struct Tree  *more @owned(k);
    Leaf         *leaf @owned;
    struct {
        char *text @owned;
    } in[2];
} Tree;

@lifecycle
@equals
struct Leaf {
    char *text @owned;
    Tree *up @owned;
};

char *text(const char *s) { return strcpy(calloc(strlen(s) + 1, 1), s); }

void fill(Tree *t, int depth) {
    memset(t, 0, sizeof *t);
    t->name       = text("name");
    t->n          = 2;
    t->tags       = calloc(2, sizeof(char *));
    t->tags[1]    = text("tag");
    t->in[1].text = text("in");
    if (!depth)
        return;
    fill(t->next = calloc(1, sizeof *t), depth - 1);
    fill(t->kid = calloc(1, sizeof *t), depth - 1);
    t->k    = 2;
    t->more = calloc(2, sizeof *t);
    fill(&t->more[0], depth - 1);
    fill(&t->more[1], depth - 1);
    t->leaf       = calloc(1, sizeof *t->leaf);
    t->leaf->text = text("leaf");
    fill(t->leaf->up = calloc(1, sizeof *t), depth - 1);
}

int main(void) {
    Tree a, b, before;
    fill(&a, 2);
    long all = live, tries = 0;
    for (;; tries++) {
        memset(&b, 0x5a, sizeof b);
        memcpy(&before, &b, sizeof b);
        budget     = tries;
        int failed = a.clone(&b);
        budget     = -1;
        if (!failed)
            break;
        if (live != all || memcmp(&b, &before, sizeof b)) {
            printf("failure %ld: %ld left\n", tries, live - all);
            return 1;
        }
    }
    if (tries != all || live != 2 * all || !(a == b))
        return 2;
    b.destroy();
    a.destroy();
    return live ? 3 : 42;
}
EOF2
expect_exit 0 "$CCCC" --emit=expanded clone.c
mv out.txt expanded.c
expect_exit 0 "$CC" -w -Dcalloc=count_calloc -Dfree=count_free -c expanded.c -o clone.o
expect_exit 0 "$CC" clone.o count.c -o clone
expect_exit 42 ./clone
