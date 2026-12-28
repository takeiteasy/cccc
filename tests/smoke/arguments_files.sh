# <cccc/arguments.h> across files: one include or --plugin covers a command, and
# objects compiled apart link.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)

cat >f.h <<'EOF2'
#include <cccc/arguments.h>
int f(int a, int b @default(a * 2));
EOF2
printf '#include "f.h"\nint g(void);\nint main(void) { return f(8) + g(); }\n' >main.c
printf '#include "f.h"\nint f(int a, int b) { return a + b; }\n' >f.c
printf '#include "f.h"\nint g(void) { return f(.b = 8, .a = 10); }\n' >g.c
printf 'int f(int a, int b);\nint g(void) { return f(.b = 8, .a = 10); }\n' >plain.c

expect_exit 42 "$CCCC" run main.c f.c g.c
expect_exit 42 "$CCCC" run main.c f.c plain.c
expect_exit 42 "$CCCC" run --plugin=arguments plain.c main.c f.c

"$CCCC" main.c f.c plain.c -o one || fail "native build"
expect_exit 42 ./one
for f in main f g; do
    "$CCCC" -c $f.c -o $f.o || fail "-c $f.c"
done
"$CC" main.o f.o g.o -o apart || fail "link"
expect_exit 42 ./apart
"$CCCC" -c plain.c -o plain.o >out 2>&1 && fail "a key without the header"
grep -q 'need #include <cccc/arguments.h>' out || fail "no hint"

# A header with a key that leaves the library to the file including it.
printf 'static inline int k(int a, int b) { return a - b; }\n' >k.h
printf 'static inline int use(void) { return k(.b = 1, .a = 43); }\n' >>k.h
printf '#include <cccc/arguments.h>\n#include "k.h"\nint main(void) { return use(); }\n' >k.c
"$CCCC" k.c -o k || fail "a key in a header"
expect_exit 42 ./k

# A default that failed once is parsed afresh at the next prompt.
printf '%s\n' '#include "f.h"' 'int h(int a, int b @default(late)) { return a + b; }' 'h(1)' \
    'int late = 41;' 'h(1)' | "$CCCC" repl >out 2>&1
grep -q '(int) 42' out || fail "a default after an error"
exit 0
