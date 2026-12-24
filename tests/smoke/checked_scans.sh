# With checked pointers, a loop over a long unbounded string takes time in
# proportion to its length, wherever the pointer to it is.
. "$(dirname "$0")/lib.sh"

# walks NAME SOURCE: SOURCE's `length` counts a 32,000-character string. Looking
# for the null from the start each time takes minutes.
walks() {
    cat >"$1.c" <<EOF
#include <cccc/checked.h>
#include <stdlib.h>
#include <string.h>
#define N 32000
struct text { char *s @ntarray; struct text *next @single; };
$2
int main(void) {
    char *b = malloc(N + 1);
    memset(b, 'a', N);
    b[N] = 0;
    return length(b) == N ? 42 : 1;
}
EOF
    expect_exit 42 perl -e 'alarm 20; exec @ARGV' "$CCCC" run "$1.c"
}

COUNT='int i = 0; while'
walks global "static char *g @ntarray;
    int length(char *b) { g = b; $COUNT (g[i]) i++; return i; }"
walks member "static struct text m;
    int length(char *b) { m.s = b; $COUNT (m.s[i]) i++; return i; }"
walks checked_base "static struct text m;
    int walk(struct text *p @single) { $COUNT (p->next->s[i]) i++; return i; }
    int length(char *b) { m.s = b; m.next = &m; return walk(&m); }"
walks other_writes "static char *g @ntarray;
    int length(char *b) { char o[8]; g = b; $COUNT (g[i]) { memset(o, 0, 8); o[1] = 0; i++; } return i; }"
# What does not touch a local's string leaves its scan alone.
walks local_calls "#include <stdio.h>
    int length(char *b) {
        char *s @ntarray = b, o[8];
        int i = 0, n = 0;
        static int k;
        while (s[i]) {
            sprintf(o, \"%02x\", s[i]);
            free(malloc(4));
            __builtin_add_overflow(n, 1, &n);
            __atomic_fetch_add(&k, 1, __ATOMIC_SEQ_CST);
            i++;
        }
        return i;
    }"
walks local_block "int length(char *b) {
        char *s @ntarray = b;
        int (^one)(int) = ^(int c) { return 1; };
        int i = 0;
        while (s[i]) i += one(3);
        return i;
    }"
