# Headers that define or use an operator, in builds the host compiler reads.
. "$(dirname "$0")/lib.sh"

cat >def.h <<'EOF3'
#pragma once
#include <cccc/operators.h>
[[cccc::operator("**.", infix, above("*"))]]
static inline int times(int a, int b) { return a * b; }
EOF3
cat >use.h <<'EOF3'
#pragma once
static inline int twice(int a) { return a **. 2; }
EOF3
printf '#include "def.h"\n#include "use.h"\nint two(void);\n' >both.h
printf '#include "both.h"\nint main(void) { return twice(20) + two(); }\n' >main.c
printf '#include "both.h"\nint two(void) { return 1 **. 2; }\n' >two.c

CC=$(real_cc)
expect_exit 42 "$CCCC" run main.c two.c
"$CCCC" main.c two.c -o app || fail "native build"
expect_exit 42 ./app
for f in main two; do
    "$CCCC" -c $f.c -o $f.o || fail "-c $f.c"
done
"$CC" main.o two.o -o apart || fail "link"
expect_exit 42 ./apart
exit 0
