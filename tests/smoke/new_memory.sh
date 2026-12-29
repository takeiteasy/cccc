# `new` with no memory: NULL, and the value is not computed. Headers that use
# the operators, or have names called `new` and `delete`, build natively.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)

cat >count.c <<'EOF2'
#include <stdlib.h>
long live, budget = -1;
void *count_malloc(size_t n) {
    if (!budget)
        return 0;
    if (budget > 0)
        budget--;
    live++;
    return malloc(n);
}
void count_free(void *p) {
    if (p)
        live--;
    free(p);
}
EOF2
cat >names.h <<'EOF2'
struct swap { int new, delete; };
static inline int swapped(struct swap *old, int new, int delete) {
    return old->new = new, old->delete = delete, old->new - old->delete;
}
EOF2
cat >new.c <<'EOF2'
#include "names.h"
#include <cccc/new.h>

extern long live, budget;

typedef struct Item Item;
struct Item {
    int   n;
    Item *next = NULL;
    void destroy(Item *self) { delete self->next; }
};

int made;
Item make(Item *next) { made++; return Item(1, next); }

int main(void) {
    struct swap s;
    if (swapped(&s, 5, 3) != 2)
        return 1;
    for (int i = 0; i < 4; i++) {
        budget = i;
        made   = 0;
        // The outer memory comes first, then the value with the inner `new`.
        Item *item = new make(new make(new make(NULL)));
        if (!item != (i == 0) || made != (i < 3 ? i : 3) || live != made)
            return 10 + i;
        delete item;
        if (live)
            return 20 + i;
    }
    return 42;
}
EOF2
expect_exit 0 "$CCCC" --emit=expanded new.c
mv out.txt expanded.c
expect_exit 0 "$CC" -w -I. -Dmalloc=count_malloc -Dfree=count_free -c expanded.c \
    -o new.o
expect_exit 0 "$CC" new.o count.c -o memory
expect_exit 42 ./memory

# Each header has one use, which has to keep it from the host compiler.
use() {
    echo "$1" >use.h
    cat >use.c <<'EOF2'
#include <cccc/new.h>
typedef struct { int x; } V;
@operator("twice", prefix)
static int twice_int(int n) { return n * 2; }
#include "use.h"
int main(void) { return 42; }
EOF2
    expect_exit 0 "$CCCC" use.c -o use
    expect_exit 42 ./use
}
use 'static inline V *copy(V *v) { return new *v; }'
use 'static inline void drop(V *p, int k) { if (k) k = 0; else delete p; }'
use 'static inline int two(int x) { return twice x; }'

# The names at file scope, with the header in every file.
cat >globals.c <<'EOF2'
#include "names.h"
#include <stddef.h>
static struct swap g = {.new = 1, .delete = 2};
_Static_assert(offsetof(struct swap, new) == 0);
int a[sizeof(((struct swap *)0)->new)];
int main(void) { return g.new + g.delete + sizeof a / sizeof *a + 35; }
EOF2
cat >constants.c <<'EOF2'
enum { new = 40, delete = 2 };
int a[new];
int main(void) { return new + delete; }
EOF2
for f in globals constants; do
    expect_exit 42 "$CCCC" run --plugin=new $f.c
    expect_exit 0 "$CCCC" --plugin=new $f.c -o $f
    expect_exit 42 ./$f
done
