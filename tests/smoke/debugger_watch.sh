# cccc debug: `watch` stops at every change of the watched memory, whatever
# wrote it, and names the line that did; `rwatch` and `awatch` see reads.
. "$(dirname "$0")/lib.sh"

session() {
    file=$1
    shift
    printf '%s\n' "$@" >session
    "$CCCC" debug "$file" <session >out.txt 2>&1 || true
}
has() {
    grep -qF -- "$1" out.txt || { cat out.txt >&2; fail "missing '$1'"; }
}
# hits "N N": the lines of w.c the watchpoints reported, in order.
hits() {
    got=$(sed -n 's/^Location: .*w\.c://p' out.txt | tr '\n' ' ')
    [ "$got" = "${1:+$1 }" ] || { cat out.txt >&2; fail "hits at '$got', not '$1'"; }
}
# all KIND VAR LINES: KIND on VAR set at line 22, then run to the end.
all() {
    session w.c 'break 22' continue "$1 $2" 'delete 0' \
        c c c c c c c c c c c c
    hits "$3"
}

cat >w.c <<'E2'
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { int a, b; } S;
int g;
void set(int *p) { *p = 9; }
int cmp(const void *a, const void *b) {
    return *(int *)a - *(int *)b;
}
int main(void) {
    int x = 0;
    double d = 0;
    S s = {0, 0}, s2 = {7, 8};
    char buf[16] = "";
    _Atomic int at = 0;
    int arr[40] = {0};
    int two[2] = {2, 1};
    __int128 wide = 0;
    unsigned long n = 0;
    float f = 0;
    x = 1;
    x++;
    x = 2;
    x += 2;
    set(&x);
    d = 1.5;
    s.b = 3;
    s = s2;
    buf[2] = 'z';
    memset(buf, 1, 8);
    strcpy(buf, "hey");
    snprintf(buf, sizeof buf, "%d", 42);
    n = strlen(buf);
    at = 4;
    __c11_atomic_fetch_add(&at, 1, 5);
    arr[2] = 5;
    arr[39] = 6;
    memcpy(arr + 10, two, sizeof two);
    qsort(two, 2, sizeof(int), cmp);
    wide = 1;
    f = 2;
    g = 1;
    g = 1;
    return x + (int)d + s.a + at + (int)n + (int)wide + (int)f - 39 + g * 0;
}
E2

all watch x '22 23 25 7'
all watch d '27'
all watch s '28 29'
all watch buf '30 31 32 33'
all watch at '35 36'
all watch arr '37 38 39'
all watch two '40'
all watch wide '41'
all watch f '42'
all watch g '43'

# The values, and an object larger than the ones compared each time.
session w.c 'break 22' continue 'watch x' continue continue
has 'Old value:  (int) 1'
has 'New value:  (int) 2'
session w.c 'break 38' continue 'watch arr' continue 'print arr'
has 'New value:  (int[40]) {'

# Reads, of all sizes and by library functions.
all rwatch d '45'
all rwatch s2 '29'
all rwatch buf '34'
all rwatch n '45'
all rwatch f '45'
all rwatch at '36 36 45'
all rwatch g '45'
all rwatch x '23 25 45'

# awatch also stops at a store that changes nothing.
all awatch g '43 44 45'
all awatch x '22 23 23 24 25 25 7 45'
session w.c 'break 23' continue 'awatch x' continue
has 'access watchpoint (read access)'

# One stop reports everything that happened there.
session w.c 'break 28' continue 'watch s' 'watch x' 'delete 0' 'break 29' \
    continue 'print x' continue 'print x'
hits '28 29'
[ "$(grep -c '^At \|x = (int)' out.txt)" = 6 ] || { cat out.txt >&2; fail "extra stops"; }
cat >both.c <<'E2'
int a, b;
int main(void) {
    a = 1;
    b = a;
    return b;
}
E2
session both.c 'watch a' 'break 4' continue 'print a' continue quit
has 'Watchpoint #0 hit'
has 'Breakpoint hit'
[ "$(grep -c 'a = (int) 1' out.txt)" = 1 ] || { cat out.txt >&2; fail "stopped twice"; }

# What a condition or the user changes is not the program's doing.
session w.c 'break 23' continue 'delete 0' 'watch g' 'watch x' \
    'break 24 if (g = 7) == 0' continue continue continue continue
hits '23 25 7 43'

# Deleting.
session w.c 'break 22' continue 'watch x' 'rwatch x' 'info watch' \
    'delete watch 0' 'delete watch 0' continue 'delete watch 1' continue quit
has 'Watchpoint #0 removed'
has 'Error: No watchpoint at index 0'
hits '23'

# A program that has a watchpoint may use a reused slot.
session w.c 'break 22' continue 'watch x' 'watch d' 'delete watch 0' \
    'watch s' 'info watch' continue continue quit
has 'Watchpoint #0 (write) set at'
hits '27 28'
