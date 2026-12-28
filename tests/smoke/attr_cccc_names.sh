# `[[cccc::name]]` in a replayed header, and its host spelling in preprocessed
# output.
. "$(dirname "$0")/lib.sh"

cat >direct.h <<'EOF'
struct [[cccc::packed]] Direct { char c; int i; };
EOF
echo '#define PACKED [[cccc::packed]]' >macro.h
cat >user.h <<'EOF'
#include "macro.h"
struct PACKED User { char c; int i; };
EOF
cat >headers.c <<'EOF'
#include "direct.h"
#include "user.h"
int main(void) {
    return sizeof(struct Direct) == 5 && sizeof(struct User) == 5 ? 42 : 1;
}
EOF
expect_exit 42 "$CCCC" run headers.c
expect_exit 0 "$CCCC" headers.c -o headers
expect_exit 42 ./headers

cat >positions.c <<'EOF'
@packed struct A { char c; int i; };
struct @packed B { char c; int i; };
struct C { char c; int i; } @packed;
@aligned(16) typedef struct { char c; } D;
@aligned(4) static const @packed struct E { char c; int i; } e;
struct F { char c; @packed struct { char d; int i; } in; int x @packed; };
struct G { char c; int i; } [[gnu::packed]];
@packed enum H { H1 };
static int ran;
@constructor static void before_main(void) { ran = 1; }
static int checked(int n) {
    @assume(n > 0);
    return n;
}
int main(void) {
    return sizeof(struct A) == 5 && sizeof(struct B) == 5 &&
                   sizeof(struct C) == 5 && _Alignof(D) == 16 &&
                   sizeof(struct E) == 8 && _Alignof(struct E) == 4 &&
                   sizeof(struct F) == 10 && sizeof(struct G) == 8 &&
                   sizeof(enum H) == 1 && ran
               ? checked(42) : 1;
}
EOF
expect_exit 42 "$CCCC" run positions.c
hosts=$(real_cc)
gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16) &&
    hosts="$hosts $gcc"
for std in c11 c23; do
    expect_exit 0 "$CCCC" --emit=preprocessed -std=$std -o out.c positions.c
    # An optimizer hint clang 18 has no spelling for.
    ! grep -q 'assume' out.c || fail "-std=$std kept @assume"
    for cc in $hosts; do
        expect_exit 0 "$cc" -w -std=$std -o positions out.c
        expect_exit 42 ./positions
    done
done

# A `}` that ends no type leaves the next declaration's attribute alone.
cat >braces.c <<'EOF'
[[gnu::aligned(64)]] char first;
static int f(void) { return 1; }
[[gnu::aligned(64)]] char after_function;
struct S { char c; int i; } [[gnu::packed]];
struct T { struct { char c; int i; } [[gnu::packed]] in; } [[gnu::packed]];
int main(void) {
    if (f()) { }
    [[gnu::aligned(64)]] char after_block;
    return _Alignof(first) == 64 && _Alignof(after_function) == 64 &&
                   _Alignof(after_block) == 64 && sizeof(struct S) == 8 &&
                   sizeof(struct T) == 8
               ? 42 : 1;
}
EOF
expect_exit 42 "$CCCC" run braces.c
expect_exit 0 "$CCCC" --emit=preprocessed -o out.c braces.c
for cc in $hosts; do
    expect_exit 0 "$cc" -w -std=c23 -o braces out.c
    expect_exit 42 ./braces
done
