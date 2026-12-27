# What a compile-time header includes before the line that marks it as one
# reaches the host compiler.
. "$(dirname "$0")/lib.sh"

mkdir inc lib

cat >inc/plain.h <<'EOF'
static int plain(void) { return LIMIT; }
EOF
cat >inc/emit.h <<'EOF'
#ifndef EMIT_H
#define EMIT_H
#pragma cccc emit begin
[[gnu::weak]] int helper(int a) { return a + 1; }
#pragma cccc emit end
#endif
EOF
cat >inc/calls.h <<'EOF'
#define LIMIT 10
#include <setjmp.h>
#include "emit.h"
#include "plain.h"
#include <cccc/reflection.h>
[[cccc::comptime]] inline Node *thing(void) {
    return Quote("helper($1)", MakeIntLiteral(31));
}
#include "after.h"
EOF
echo 'static int after(void) { return 1; }' >inc/after.h
echo '#include "calls.h"' >inc/outer.h
cp inc/*.h lib
cat >body.c <<'EOF'
static jmp_buf env;
int main(void) {
    if (!setjmp(env))
        longjmp(env, 1);
    return thing() + plain() + after() - 1;
}
EOF
{ echo '#include "inc/calls.h"'; cat body.c; } >direct.c
{ echo '#include "inc/outer.h"'; cat body.c; } >outer.c
{ echo '#include "outer.h"'; cat body.c; } >searched.c

for name in direct outer searched; do
    expect_exit 42 "$CCCC" run -Ilib $name.c
    expect_exit 0 "$CCCC" -Ilib $name.c -o $name
    expect_exit 42 ./$name
done
cd / && "$CCCC" "$TMP/outer.c" -o "$TMP/from_root" || fail "build from /"
cd "$TMP" && expect_exit 42 ./from_root

# A guarded header changes neither the order of what was included before it nor
# which of two files of one name is meant.
cat >part.h <<'EOF'
#ifndef PART_H
#define PART_H
struct part { int v; };
#endif
EOF
echo 'static int get(struct part *p) { return p->v; }' >uses.h
cat >guarded.h <<'EOF'
#ifndef GUARDED_H
#define GUARDED_H
#include "part.h"
@comptime int marked = 1;
#endif
EOF
cat >order.c <<'EOF'
#include "part.h"
#include "uses.h"
#include "guarded.h"
int main(void) { struct part p = {42}; return get(&p); }
EOF
echo 'static int which(void) { return 1; }' >which.h
echo 'static int which(void) { return 42; }' >lib/which.h
printf '#include "which.h"\n@comptime int marked = 1;\n' >lib/names.h
printf '#include "names.h"\nint main(void) { return which(); }\n' >names.c
for name in order names; do
    expect_exit 42 "$CCCC" run -Ilib $name.c
    expect_exit 0 "$CCCC" -Ilib $name.c -o $name
    expect_exit 42 ./$name
done

# Generated C holds each definition once.
expect_exit 0 "$CCCC" --emit=lowered -Ilib direct.c -o direct.gen.c
[ "$(grep -c 'int helper' direct.gen.c)" = 1 ] || fail "helper is not there once"
if grep -q 'emit\.h"' direct.gen.c; then fail "emit.h is included too"; fi
grep -q '#include "inc/plain.h"' direct.gen.c || fail "plain.h is not included"
