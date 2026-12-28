# An emit block in a header reaches the VM, a native build and lowered output
# exactly once.
. "$(dirname "$0")/lib.sh"

gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16) &&
    hosts="$(real_cc) $gcc" || hosts=$(real_cc)
main='int main(void) { return helper(41); }'
block='#pragma cccc emit begin
int helper(int a) { return a + 1; }
#pragma cccc emit end'

# check NAME: NAME/m.c holds the includes; main is added for each form.
check() {
    (
        cd "$1" || exit 1
        { cat m.c; echo "$main"; } >full.c
        expect_exit 42 "$CCCC" run full.c
        [ "$2" = vm_and_lowered ] || {
            expect_exit 0 "$CCCC" full.c -o native
            expect_exit 42 ./native
        }
        expect_exit 0 "$CCCC" --emit=lowered -o lowered.c full.c
        echo "$main" >>lowered.c
        for cc in $hosts; do
            expect_exit 0 "$cc" -w lowered.c -o lowered
            expect_exit 42 ./lowered
        done
    ) || exit 1
}
mkdir plain guarded own_type std nested nested_marked main_guard main_elif \
    main_block twice

echo "$block" >plain/part.h
echo '#include "part.h"' >plain/m.c
check plain

printf '#ifdef __CCCC__\n%s\n#endif\n' "$block" >guarded/part.h
echo '#include "part.h"' >guarded/m.c
check guarded vm_and_lowered

cat >own_type/part.h <<'EOF'
#pragma once
typedef struct P { int x; } P;
#ifdef __CCCC__
#pragma cccc emit begin
int helper(int a) { P p = {a}; return p.x + 1; }
#pragma cccc emit end
#endif
EOF
echo '#include "part.h"' >own_type/m.c
check own_type vm_and_lowered

cat >std/part.h <<'EOF'
#include <stdlib.h>
#pragma cccc emit begin
#include <string.h>
static int helper(int a) { return abs(a) + 1; }
#pragma cccc emit end
EOF
echo '#include "part.h"' >std/m.c
check std

echo "$block" >nested/in.h
echo '#include "in.h"' >nested/part.h
echo '#include "part.h"' >nested/m.c
check nested

echo "$block" >nested_marked/in.h
cat >nested_marked/part.h <<'EOF'
#pragma once
#include <cccc/ownership.h>
#include "in.h"
typedef struct P { int *x @owned; } P;
EOF
echo '#include "part.h"' >nested_marked/m.c
check nested_marked

echo "$block" >main_guard/part.h
printf '#ifdef __CCCC__\n#define USE 1\n#endif\n#if USE\n#include "part.h"\n#endif\n' >main_guard/m.c
check main_guard

echo "$block" >main_elif/part.h
printf '#if 0\n#elif defined(__CCCC__)\n#include "part.h"\n#endif\n' >main_elif/m.c
check main_elif

printf '#ifndef __CCCC__\n#error host\n#else\n%s\n#endif\n' "$block" >main_block/m.c
check main_block

{ echo '#pragma once'; echo "$block"; } >twice/part.h
printf '#ifdef __CCCC__\n#include "part.h"\n#endif\n#include "part.h"\n' >twice/m.c
check twice

echo "$main" >prelude.c
expect_exit 0 "$CCCC" --prelude plain/part.h --emit=lowered -o lowered.c prelude.c
echo "$main" >>lowered.c
expect_exit 0 "$(real_cc)" -w lowered.c -o lowered
expect_exit 42 ./lowered
