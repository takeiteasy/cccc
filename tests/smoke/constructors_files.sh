# <cccc/constructors.h> across files: headers the host compiler cannot read, one
# include for a command, a live session, and what is refused at file scope.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)

# None of these includes the library, so only their contents say that the host
# compiler cannot read them.
cat >keys.h <<'EOF2'
static inline int add(int a, int b) { return a + b; }
static inline int keys(void) { return add(.b = 1, .a = 1); }
EOF2
echo 'typedef struct { int x, y = 2; } Defaults;' >defaults.h
cat >value.h <<'EOF2'
typedef struct { int x, y; } Value;
static inline int value(int a) { return Value(a, 2).x; }
EOF2
cat >main.c <<'EOF2'
#include <cccc/constructors.h>
#include "keys.h"
#include "defaults.h"
#include "value.h"
int other(void);
int main(void) { return keys() + Defaults(3).y + value(8) + other(); }
EOF2
printf '#include "defaults.h"\nint other(void) { return Defaults(30).x; }\n' >other.c

expect_exit 42 "$CCCC" run main.c other.c
expect_exit 42 "$CCCC" run --plugin=constructors other.c main.c
"$CCCC" main.c other.c -o one || fail "native build"
expect_exit 42 ./one
for f in main other; do
    "$CCCC" -c --plugin=constructors $f.c -o $f.o || fail "-c $f.c"
done
"$CC" main.o other.o -o apart || fail "link"
expect_exit 42 ./apart
"$CCCC" --emit=expanded main.c >expanded.c || fail "expanded"
"$CC" -std=gnu23 -c expanded.c -o expanded.o 2>/dev/null ||
    "$CC" -std=gnu2x -c expanded.c -o expanded.o || fail "expanded C"

# A header with only marks, and one constructing types of other headers.
cat >ratio.h <<'EOF2'
typedef struct { int n, d; } Ratio;
@ctor Ratio ratio_make(int n, int d @default(1));
EOF2
echo 'typedef struct { int x; int y @default(2); } Marked;' >marked.h
cat >quotient.h <<'EOF2'
static inline int quotient(void) { return div_t(7, 2).quot; }
EOF2
cat >marks.c <<'EOF2'
#include <cccc/constructors.h>
#include <stdlib.h>
#include "ratio.h"
#include "marked.h"
#include "quotient.h"
int main(void) {
    return Ratio(32).n + Ratio(1).d + Marked(0).y + quotient();
}
EOF2
printf '#include "ratio.h"\nRatio ratio_make(int n, int d) { return (Ratio){n, d}; }\n' >ratio.c
expect_exit 42 "$CCCC" run marks.c ratio.c
"$CCCC" marks.c ratio.c -o marks || fail "native build of marks"
expect_exit 42 ./marks

printf '%s\n' '#include <cccc/constructors.h>' \
    'typedef struct { int a, b = 2; } T;' 'T(40).a + T(1).b' \
    'typedef struct { int a; } M;' '@ctor M make(int a) { return (M){a * 2}; }' \
    'M(4).a' '@ctor M make(int a) { return (M){a * 3}; }' 'M(4).a' |
    "$CCCC" repl >out 2>&1
for n in 42 8 12; do
    grep -q "(int) $n\$" out || fail "repl: no $n"
done

# refuse <pattern> <code>
refuse() {
    printf '%s\n' "$2" >bad.c
    "$CCCC" run bad.c >out 2>&1 && fail "accepted: $2"
    grep -qF -- "$1" out || { cat out; fail "no '$1' for: $2"; }
}
T='typedef struct { int a; } T;'
M='int main(void) { return 42; }'
refuse "'T(...)' needs #include <cccc/constructors.h>" "$T int main(void) { T t = T(1); }"
refuse 'needs #include <cccc/constructors.h>' "typedef struct { int a = 1; } T; $M"
refuse '@default on a struct member needs #include <cccc/constructors.h>' \
    "#include <cccc/arguments.h>
typedef struct { int a @default(1); } T; $M"
bad() {
    refuse "$1" "#include <cccc/constructors.h>
$T $2 $M"
}
bad "'T(...)' calls the constructor it is written in; use '(T){...}'" \
    '@ctor T make(int a) { return T(a); }'
bad "is declared after its type was constructed without one" 'T t = T(1); @ctor T make(int a);'
bad "this type already has the constructor 'one'" '@ctor T one(int a); @ctor T two(int a);'
bad 'a constructor returns a struct or union' '@ctor T *make(int a);'
bad 'a constructor returns a struct or union' '@ctor int make(int a);'
bad 'a struct or union needs no mark' '@ctor typedef struct { int b; } U;'
bad 'a struct or union needs no mark' 'struct @ctor U { int b; };'
bad '@ctor needs a function' '@ctor int v;'
bad '@ctor takes no arguments' '@ctor(1) T make(int a);'
bad "'T(...)' does not apply in comptime code" \
    '[[cccc::comptime]] int f(void) { T t = T(1); return t.a; } int v = f();'
bad 'a construction cannot take a $@ splice' \
    '[[cccc::comptime]] Node *f(Node *a, ...) { return Quote("T($@1)", a); } int g(void) { return f(1).a; }'
exit 0
