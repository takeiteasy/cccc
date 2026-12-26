# Static initializers in several files point at their own file's statics, in
# either order of the files, in the VM and in a native build.
. "$(dirname "$0")/lib.sh"

cat >shared.h <<'C'
static int counter = VALUE;
static int *const counter_at = &counter;
static int read_counter(void) { return *counter_at; }
C

# Each file is the same program text around a different VALUE.
cat >body.h <<'C'
#include "shared.h"
static int f(void) { return VALUE; }
static int (*g)(void) = f;

static int v = VALUE;
static int *p = &v;

static int late;
static int *late_at = &late;
static int late = VALUE;

static int after(void);
static struct { const char *name; int (*call)(void); } table[] = {
    {"f", f}, {"after", after}, {"counter", read_counter}};
static int after(void) { return VALUE; }

static int pair[2] = {0, VALUE};
static int *second = &pair[1];

static int check(void) {
    static int v = VALUE + 1;
    static int *inner = &v;
    if (g() != VALUE) return 1;
    if (*p != VALUE) return 2;
    if (*late_at != VALUE) return 3;
    for (int i = 0; i < 3; i++)
        if (table[i].call() != VALUE) return 4;
    if (*second != VALUE) return 5;
    if (*inner != VALUE + 1) return 6;
    return 0;
}
C
cat >main.c <<'C'
#define VALUE 10
#include "body.h"
int check_other(void);
int shared(void) { return 7; }
int data = 8;
int main(void) {
    int own = check(), other = check_other();
    return own ? own : other ? 20 + other : 42;
}
C
cat >other.c <<'C'
#define VALUE 90
#include "body.h"
int check_other(void) { return check(); }
C
# A static shares its name with an external object of another file.
cat >hidden.c <<'C'
static int shared(void) { return 70; }
static int data = 80;
static int (*const shared_at)(void) = shared;
static int *const data_at = &data;
int hidden_sum(void) { return shared_at() + *data_at; }
C
cat >external.c <<'C'
#include <stdlib.h>
int shared(void) { return 7; }
int data = 8;
int hidden_sum(void);
int user_sum(void);
int main(void) { return hidden_sum() == 150 && user_sum() == 18 ? 42 : 1; }
C
cat >user.c <<'C'
#include <stdlib.h>
extern int shared(void);
extern int data;
static int (*const shared_at)(void) = shared;
static int *const data_at = &data;
static int (*const abs_at)(int) = abs;
int user_sum(void) { return shared_at() + *data_at + abs_at(-3); }
C
cat >own_abs.c <<'C'
static int abs(int n) { return n + 100; }
static int (*const abs_at)(int) = abs;
int unused_sum(void) { return abs_at(1); }
C

both() {
    expect_exit 42 "$CCCC" run "$@"
    "$CCCC" "$@" -o program >native.txt 2>&1 ||
        { cat native.txt >&2; fail "native build of $*"; }
    ./program || [ $? -eq 42 ] || fail "native run of $*"
}
both main.c other.c
both other.c main.c
both external.c hidden.c user.c own_abs.c
both own_abs.c user.c hidden.c external.c
exit 0
