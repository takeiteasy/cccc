# cccc debug: `step` and `next` move by source line, `stepi` and `nexti` by
# instruction.
. "$(dirname "$0")/lib.sh"

# trace FILE N COMMAND WANT [FIRST...]: the lines shown by N times COMMAND,
# after the FIRST commands.
trace() {
    file=$1 n=$2 cmd=$3 want=$4
    shift 4
    {
        [ $# -eq 0 ] || printf '%s\n' "$@"
        echo 'print mark'
        i=0
        while [ $i -lt "$n" ]; do
            echo "$cmd"
            i=$((i + 1))
        done
        echo quit
    } >session
    "$CCCC" debug "$file" <session >out.txt 2>&1 || true
    got=$(sed '1,/mark = /d' out.txt | sed -n "s/^At [^:]*:\([0-9]*\):.*/\1/p" |
        tr '\n' ' ')
    [ "$got" = "$want " ] || {
        cat out.txt >&2
        fail "$cmd in $file shows '$got', not '$want'"
    }
}

cat >ln.c <<'E2'
#include <signal.h>
#include <stdlib.h>
int hits, mark;
void on(int s) {
    hits++;
}
int tail(int n) {
    return n + 1;
}
int f(int n) {
    if (n == 0)
        return tail(n);
    int r = f(n - 1);
    return r + n;
}
int cmp(const void *a, const void *b) {
    return *(int *)a - *(int *)b;
}
int main(void) {
    int s = 0; s++;
    for (int i = 0; i < 2; i++)
        s += i;
    s = f(
        1) + s;
    int v[4] = {4, 2, 3, 1};
    qsort(v, 4, sizeof *v, cmp);
    signal(SIGTERM, on);
    raise(SIGTERM);
    s += hits;
    return s;
}
E2
trace ln.c 9 next '21 22 21 22 21 23 25 26 27'
trace ln.c 5 next '26 27 28 29 30' 'break 25' continue
trace ln.c 9 step '11 13 11 12 8 13 14 23 25' 'break 23' continue
# Out of a comparison to the code around qsort, and past a signal handler.
trace ln.c 6 step '17 26 27 28 29 30' 'break 26' continue
# A step onto a breakpoint stops once.
trace ln.c 2 next '27 28' 'break 26' 'break 27' continue
# `next` in a recursive function stays in its frame.
trace ln.c 3 next '13 14 23' 'break 11 if n == 1' continue
trace ln.c 3 next '12 13 14' 'break 11 if n == 0' continue
trace ln.c 3 stepi '20 20 20'
trace ln.c 3 nexti '20 20 20'

cat >lo.c <<'E2'
int mark;
int main(void) {
    int s = 0, i = 0;
    while (i < 2) {
        i++;
        if (i == 1)
            continue;
        s += i;
    }
    do {
        s++;
    } while (s < 4);
    switch (s) {
    case 4:
        s = 40;
        break;
    default:
        s = 1;
    }
    return s + 2;
}
E2
trace lo.c 15 next '4 5 6 7 4 5 6 8 4 11 12 11 12 13 15'

# Functions without source lines are passed over.
cat >checked.c <<'E2'
#include <cccc/checked.h>
int mark;
int main(void) {
    int a[2] = {40, 2};
    int *p @array @count(2) = a;
    int r = p[0];
    r += p[1];
    return r;
}
E2
trace checked.c 4 step '5 6 7 8'
expect_exit 42 "$CCCC" run checked.c

# Another thread runs the same function without stopping the step.
cat >th.c <<'E2'
#include <threads.h>
int mark;
int work(int n) {
    int s = 1;
    for (int i = 0; i < n; i++)
        s += i & 1;
    return s;
}
int run(void *p) {
    return work(300000) > 0 ? 40 : 0;
}
int main(void) {
    thrd_t t;
    int r;
    thrd_create(&t, run, 0);
    int a = work(200000) > 0;
    a += work(200000) > 0;
    thrd_join(t, &r);
    return a + r;
}
E2
trace th.c 4 next '16 17 18 19'
trace th.c 1 finish '17' 'break 17' continue step
