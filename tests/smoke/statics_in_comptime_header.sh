# Two files that include a header only cccc reads each get their own copy of its
# static functions and variables in one native build.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)
cat >v.h <<'EOF2'
#pragma once
[[cccc::comptime]] int unused(void) { return 1; }
static int calls = 1, none;
static inline int next(void) { return none + calls++; }
EOF2
printf '#include "v.h"\nint other(void);\nint main(void) { next(); next(); return next() == 3 && other() == 1 ? 42 : 1; }\n' >a.c
printf '#include "v.h"\nint other(void) { return next(); }\n' >b.c

expect_exit 42 "$CCCC" run a.c b.c
expect_exit 0 env CCCC_NATIVE_CC="$CC" "$CCCC" a.c b.c -o app
expect_exit 42 ./app
