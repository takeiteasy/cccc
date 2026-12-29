# The language libraries add nothing to the machine code: the same function with
# them and in plain C compiles to the same instructions (docs/library-cost.md).
. "$(dirname "$0")/lib.sh"
command -v objdump >/dev/null 2>&1 || { echo "skip: no objdump"; exit 0; }

cat >library.c <<'EOF'
#include <cccc/arguments.h>
#include <cccc/constructors.h>
#include <cccc/methods.h>
#include <cccc/operators.h>
typedef struct {
    float x, y;
} Vec2;
@method(dot) static inline float vec2_dot(Vec2 a, Vec2 b) {
    return a.x * b.x + a.y * b.y;
}
@operator("+") static inline Vec2 vec2_add(Vec2 a, Vec2 b) {
    return (Vec2){a.x + b.x, a.y + b.y};
}
static inline float scale(float v, float by @default(2)) {
    return v * by;
}
float work(Vec2 a, Vec2 b) {
    Vec2 c = a + b;
    Vec2 d = Vec2(c.x, .y = 3);
    return scale(c.dot(d));
}
EOF
cat >library_plain.c <<'EOF'
typedef struct {
    float x, y;
} Vec2;
static inline float vec2_dot(Vec2 a, Vec2 b) {
    return a.x * b.x + a.y * b.y;
}
static inline Vec2 vec2_add(Vec2 a, Vec2 b) {
    return (Vec2){a.x + b.x, a.y + b.y};
}
static inline float scale(float v, float by) {
    return v * by;
}
float work(Vec2 a, Vec2 b) {
    Vec2 c = vec2_add(a, b);
    Vec2 d = {c.x, 3};
    return scale(vec2_dot(c, d), 2);
}
EOF
cat >borrow.c <<'EOF'
#include <cccc/borrow.h>
#include <stdlib.h>
@borrowed int work(int n, void (*use)(int *q @noescape)) {
    int *p @owned = malloc(sizeof *p);
    if (!p)
        return 0;
    *p = n;
    use(p);
    n = *p + 1;
    free(p);
    return n;
}
EOF
sed -e /borrow.h/d -e 's/@borrowed //' -e 's/ @owned//' -e 's/ @noescape//' borrow.c >borrow_plain.c

# code FILE: its instructions, without addresses.
code() {
    "$CCCC" -c "$1.c" -o "$1.o" -- -O2 || fail "$1.c does not compile"
    objdump -d --no-show-raw-insn "$1.o" | sed -n 's/^ *[0-9a-f]*:[[:space:]]*//p' \
        >"$1.txt"
    [ -s "$1.txt" ] || fail "no code in $1.o"
}
for name in library borrow; do
    code "$name"
    code "${name}_plain"
    diff "$name.txt" "${name}_plain.txt" ||
        fail "$name.c compiles to other code than ${name}_plain.c"
done
