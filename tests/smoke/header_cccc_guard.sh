# Code a header puts inside `#ifdef __CCCC__` reaches a native build, although
# the host compiler would not see it there.
. "$(dirname "$0")/lib.sh"

gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16) &&
    hosts="$(real_cc) $gcc" || hosts=$(real_cc)
printf '#include "part.h"\nint main(void) { return helper(41); }\n' >main.c

# check NAME [OPTION]: part.h is on stdin.
check() {
    mkdir "$1" && cat >"$1/part.h" && cp main.c "$1" && cd "$1" || exit 1
    shift
    [ ! -f ../in.h ] || cp ../in.h .
    expect_exit 42 "$CCCC" run "$@" main.c
    for cc in $hosts; do
        expect_exit 0 env CCCC_NATIVE_CC="$cc" "$CCCC" "$@" main.c -o native
        expect_exit 42 ./native
    done
    cd ..
}

check function <<'EOF'
#ifdef __CCCC__
int helper(int a) { return a + 1; }
#endif
EOF

check other_version <<'EOF'
#ifndef __CCCC__
int helper(int a) { return a - 100; }
#else
#pragma cccc emit begin
int helper(int a) { return a + 1; }
#pragma cccc emit end
#endif
EOF

check macro <<'EOF'
#if defined(__CCCC__)
#define ADD 1
#else
#define ADD 100
#endif
static inline int helper(int a) { return a + ADD; }
EOF

check derived_macro <<'EOF'
#ifdef __CCCC__
#define HAS_ADD 1
#endif
#ifdef HAS_ADD
static inline int helper(int a) { return a + 1; }
#else
static inline int helper(int a) { return a; }
#endif
EOF

check with_types <<'EOF'
#ifndef PART_H
#define PART_H
#include <stdio.h>
#if 0
#elif defined(__CCCC__)
struct S { int x; };
#else
struct S { char pad[64]; int x; };
#endif
extern FILE *log_file;
static inline int helper(int a) {
    struct S s = {a};
    return s.x + (sizeof(struct S) == sizeof(int));
}
#endif
EOF

echo 'static int helper(int a) { return a + 1; }' >in.h
check include <<'EOF'
#pragma once
#ifdef __CCCC__
#include "in.h"
#endif
EOF

# A macro that the input itself defines there is printed, so the header that
# reads it is still replayed.
cat >lib.h <<'EOF'
#pragma once
int helper(int a);
#ifdef LIB_IMPLEMENTATION
int helper(int a) { return a + 1; }
#endif
EOF
cat >lib.c <<'EOF'
#ifdef __CCCC__
#define LIB_IMPLEMENTATION
#endif
#include "lib.h"
int main(void) { return helper(41); }
EOF
expect_exit 0 "$CCCC" lib.c -o lib
expect_exit 42 ./lib
expect_exit 0 "$CCCC" --emit=expanded -o expanded.c lib.c
grep -q '#include "lib.h"' expanded.c || fail "lib.h is not replayed"
