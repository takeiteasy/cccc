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

# An overloaded C operator, in a header of its own and in one that only uses it.
cat >vec.h <<'EOF3'
#pragma once
#include <cccc/operators.h>
typedef struct { int x; } Vec;
@operator("+")
static inline Vec vec_add(Vec a, Vec b) { return (Vec){a.x + b.x}; }
EOF3
cat >sum.h <<'EOF3'
#pragma once
static inline Vec twice(Vec a) { Vec r = a; r += a; return r; }
EOF3
printf '#include "vec.h"\n#include "sum.h"\nint two(void);\nint main(void) { return twice((Vec){20}).x + two(); }\n' >main.c
printf '#include "vec.h"\n#include "sum.h"\nint two(void) { return ((Vec){1} + (Vec){1}).x; }\n' >two.c
expect_exit 42 "$CCCC" run main.c two.c
"$CCCC" main.c two.c -o app || fail "native build with an overload"
expect_exit 42 ./app
# Another file's overloads are not visible.
printf 'typedef struct { int x; } Vec;\nint main(void) { return ((Vec){1} + (Vec){1}).x; }\n' >other.c
"$CCCC" run two.c other.c 2>err && fail "overload seen in another file"
grep -q 'invalid operands to +' err || fail "message: $(cat err)"

# Operators in a struct's body, in a header two files share.
cat >num.h <<'EOF3'
#pragma once
#include <cccc/methods.h>
#include <cccc/operators.h>
typedef struct Num {
    int n;
    Num operator+(Num a, Num b) { return (Num){a.n + b.n}; }
    inline Num operator*(Num a, int k) { return (Num){a.n * k}; }
} Num;
EOF3
cat >add.h <<'EOF3'
#pragma once
static inline Num add_one(Num a) { return a + (Num){1}; }
EOF3
printf '#include "num.h"\n#include "add.h"\nNum two(void);\nint main(void) { return (add_one((Num){19}) * 2 + two()).n; }\n' >main.c
printf '#include "num.h"\nNum two(void) { return (Num){1} + (Num){1}; }\n' >two.c
expect_exit 42 "$CCCC" run main.c two.c
"$CCCC" main.c two.c -o app || fail "native build with operators in a struct"
expect_exit 42 ./app
exit 0
