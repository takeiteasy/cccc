# Reading a struct from JSON and from text: each allocation fails in turn, and the
# text is cut short and changed. Everything is freed, and a failure leaves the
# target alone and gives a position in the text.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)

cat >count.c <<'EOF2'
#include <stdlib.h>
long live, budget = -1;
static int spent(void) { return budget >= 0 && !budget--; }
void *count_malloc(size_t n) {
    if (spent())
        return budget = 0, NULL;
    live++;
    return malloc(n);
}
void *count_calloc(size_t n, size_t size) {
    if (spent())
        return budget = 0, NULL;
    live++;
    return calloc(n, size);
}
void *count_realloc(void *p, size_t n) {
    if (spent())
        return budget = 0, NULL;
    live += !p;
    return realloc(p, n);
}
void count_free(void *p) {
    live -= p != 0;
    free(p);
}
EOF2
cat >read.c <<'EOF2'
#include <cccc/derive.h>
#include <cccc/methods.h>

extern long live, budget;

typedef struct { int y; } Own;
@method(to_json)
@method(to_string)
size_t own_write(const Own *o, char *b, size_t n) {
    return (size_t)snprintf(b, n, "%d", o->y);
}
@static_method(Own, from_json)
@static_method(Own, from_string)
long own_read(const char *s, Own *o) {
    int y;
    if (sscanf(s, "%d", &y) != 1)
        return 1;
    o->y = y;
    return 0;
}

@json
@text
@destroy
typedef struct Tree {
    char         *name @owned;
    int           n, k;
    char *@owned *tags @owned(n);
    struct Tree  *left @owned;
    struct Tree  *kids @owned(k);
    double        d;
    Own           own;
} Tree;

const char *json =
    "{\"name\":\"x\",\"tags\":[\"1\",null,\"2\",\"3\",\"4\"],"
    "\"left\":{\"name\":\"\",\"tags\":[],\"left\":null,\"kids\":null,\"k\":0,"
    "\"d\":1,\"own\":1},\"kids\":[{\"name\":null,\"tags\":[\"q\"],"
    "\"left\":null,\"kids\":[],\"d\":0,\"own\":4}],\"d\":0.1,\"own\":3}";

long from(bool text, const char *s, Tree *t) {
    return text ? Tree.from_string(s, t) : Tree.from_json(s, t);
}

// Reads `s`, which may be wrong.
bool holds(bool text, const char *s) {
    Tree t, before;
    memset(&t, 0x5a, sizeof t);
    memcpy(&before, &t, sizeof t);
    long at = from(text, s, &t);
    if (!at)
        t.destroy();
    else if (at < 1 || at > (long)strlen(s) + 1 ||
             memcmp(&t, &before, sizeof t))
        return false;
    return !live;
}

int main(void) {
    static char text[4096], changed[4096];
    Tree        t;
    if (Tree.from_json(json, &t))
        return 1;
    t.to_string(text, sizeof text);
    t.destroy();
    for (int i = 0; i < 2; i++) {
        const char *s = i ? text : json;
        Tree        before;
        for (long k = 0;; k++) {
            memset(&t, 0x5a, sizeof t);
            memcpy(&before, &t, sizeof t);
            budget  = k;
            long at = from(i, s, &t);
            budget  = -1;
            if (!at) {
                t.destroy();
                if (live || k < 10)
                    return 2;
                break;
            }
            if (at != -1 || live || memcmp(&t, &before, sizeof t))
                return 3;
        }
        size_t length = strlen(s);
        for (size_t cut = 0; cut < length; cut++) {
            memcpy(changed, s, cut);
            changed[cut] = 0;
            if (!holds(i, changed))
                return 4;
        }
        const char odd[] = "{}[],:\"\\09-.enN= ";
        for (size_t at = 0; at < length; at++)
            for (size_t c = 0; c < sizeof odd - 1; c++) {
                strcpy(changed, s);
                changed[at] = odd[c];
                if (!holds(i, changed))
                    return 5;
            }
    }
    return 42;
}
EOF2
"$CC" -c -o count.o count.c || fail "count.c"
expect_exit 0 "$CCCC" read.c -o read -- -Dmalloc=count_malloc \
    -Dcalloc=count_calloc -Drealloc=count_realloc -Dfree=count_free count.o
expect_exit 42 ./read
