# A header with derived structs is included by several files, compiled together
# or apart, and the generated code compiles without a warning.
. "$(dirname "$0")/lib.sh"

CC=$(real_cc)

cat >task.h <<'EOF2'
#pragma once
#include <cccc/derive.h>
#include <stdio.h>
#include <stdlib.h>

@hashable
@compare
@dump
@lifecycle
typedef struct Task {
    int             id;
    double          weight;
    const char     *name @content;
    long            left;
    char *@owned   *tags @owned(left);
    struct Task    *next @owned @equals_skip @dump_skip;
} Task;

int same(const Task *a, const Task *b);
EOF2
cat >main.c <<'EOF2'
#include "task.h"
int main(void) {
    char name[] = "a";
    Task a = {1, 0.5, "a", 2}, b = {1, 0.5, name, 2};
    a.dump(stdout);
    Task c;
    if (a.clone(&c) || !(a == c))
        return 2;
    c.destroy();
    return same(&a, &b) && a == b && !(a < b) ? 42 : 1;
}
EOF2
cat >same.c <<'EOF2'
#include "task.h"
int same(const Task *a, const Task *b) {
    Task c;
    if (a->clone(&c))
        return 0;
    Task_destroy(&c);
    return *a == *b && a->hash() == b->hash() && (*a <=> *b) == 0;
}
EOF2
expect_exit 42 "$CCCC" run -Wall main.c same.c
grep -q 'Task { id = 1, weight = 0.5, name = "a", left = 2, tags = NULL }' out.txt || fail "dump"
grep -q 'warning' err.txt && fail "a warning in generated code: $(cat err.txt)"
expect_exit 0 "$CCCC" main.c same.c -o together
expect_exit 42 ./together
expect_exit 0 "$CCCC" -c main.c -o main.o
expect_exit 0 "$CCCC" -c same.c -o same.o
expect_exit 0 "$CC" main.o same.o -o apart
expect_exit 42 ./apart

printf '@equals struct Q { int a; };\nint main(void) { struct Q q = {1}; return q == q ? 42 : 1; }\n' >plugin.c
expect_exit 42 "$CCCC" run --plugin=derive plugin.c
