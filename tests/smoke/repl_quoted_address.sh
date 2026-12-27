# In a session, a local whose address only comptime code takes keeps its frame.
. "$(dirname "$0")/lib.sh"

"$CCCC" repl >out.txt 2>&1 <<'EOF2'
#include <cccc/reflection.h>
typedef struct V { int x, y; } V;
int sum(V *v) { int pad[8] = {1, 2, 3, 4, 5, 6, 7, 8}; return v->x + v->y + pad[0] - 1; }
[[cccc::comptime]] Node *addr(Node *v) { return Quote("&$1", v); }
int f(void) { V v = {40, 2}; V *p = addr(v); return sum(p); }
f()
EOF2
grep -q '(int) 42$' out.txt || fail "$(cat out.txt)"
