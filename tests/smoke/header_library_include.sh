# A header that includes a cccc library, whether or not it uses it, works for
# the host compiler. One that hides the include from it is still replayed.
include=$(cd "$(dirname "$0")/../../include" && pwd)
. "$(dirname "$0")/lib.sh"

gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16) &&
    hosts="$(real_cc) $gcc" || hosts=$(real_cc)
cat >main.c <<'EOF'
#include "part.h"
int main(void) {
    V v = {42};
    return v.x;
}
EOF
body='typedef struct V { int x; } V;'

for lib in ownership checked borrow methods arguments constructors operators reflection; do
    printf '#pragma once\n#include <cccc/%s.h>\n%s\n' $lib "$body" >part.h
    for path in "" "-I$include"; do
        expect_exit 42 "$CCCC" run ${path:+"$path"} main.c
        for cc in $hosts; do
            expect_exit 0 env CCCC_NATIVE_CC="$cc" "$CCCC" ${path:+"$path"} main.c -o native
            expect_exit 42 ./native
        done
    done
done

replayed() {
    for path in "" "-I$include"; do
        expect_exit 0 "$CCCC" ${path:+"$path"} main.c -o native
        expect_exit 42 ./native
        expect_exit 0 "$CCCC" ${path:+"$path"} --emit=expanded -o expanded.c main.c
        grep -q '#include "part.h"' expanded.c || fail "part.h is not replayed: $path"
    done
}
printf '#pragma once\n#ifdef __CCCC__\n#include <cccc/ownership.h>\n#endif\n%s\n' "$body" >part.h
replayed
printf '#pragma once\n#if __has_include(<cccc/ownership.h>)\n#include <cccc/ownership.h>\n#endif\n%s\n' "$body" >part.h
replayed
