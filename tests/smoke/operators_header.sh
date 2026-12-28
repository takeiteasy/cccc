# <cccc/operators.h> in two input files, from the copy inside the binary, and
# through preprocessed output.
. "$(dirname "$0")/lib.sh"

cat >one.c <<'EOF2'
#include <cccc/operators.h>
#include <cccc/reflection.h>
struct A { int x, y; };
int other(void);
@comptime Node *size_a(void) {
    return MakeIntLiteral(TypeSize(^^A) + 1);
}
int main(void) { return size_a() * 4 + (7 <=> 5) + other() == 43 ? 42 : 1; }
EOF2
cat >two.c <<'EOF2'
#include <cccc/operators.h>
#include <cccc/reflection.h>
struct B { char c[4]; };
@comptime Node *size_b(void) {
    return MakeIntLiteral(TypeSize(^^B) + 1);
}
int other(void) { return size_b() + (9 <=> 3); }
EOF2

CC=$(real_cc)
expect_exit 42 "$CCCC" run one.c two.c
expect_exit 0 env CCCC_NATIVE_CC="$CC" "$CCCC" one.c two.c -o app
expect_exit 42 ./app

cat >plain.c <<'EOF2'
#include <cccc/operators.h>
int main(void) { int a = 5, b = 4; return (a <=> b) == 1 ? 42 : 1; }
EOF2
"$CCCC" --emit=preprocessed plain.c >again.c
expect_exit 42 "$CCCC" run --plugin=operators again.c
