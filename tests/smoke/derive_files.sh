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
    struct Task    *next @owned @skip("equals", "dump");
} Task;

@json
@text
@destroy
typedef struct {
    double         d;
    float          f;
    long double    l;
    unsigned char  n;
    char *@owned  *names @owned(n);
} Note;

int same(const Task *a, const Task *b);
long load(const char *json, Note *note);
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
    Note note;
    char text[64];
    if (load("{\"d\":0.1,\"f\":1,\"l\":2,\"names\":[\"x\"]}", &note))
        return 3;
    note.to_string(text, sizeof text);
    note.destroy();
    puts(text);
    return same(&a, &b) && a == b && !(a < b) ? 42 : 1;
}
EOF2
cat >same.c <<'EOF2'
#include "task.h"
long load(const char *json, Note *note) { return Note.from_json(json, note); }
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
grep -qF 'Note { d = 0.1, f = 1, l = 2, n = 1, names = { "x" } }' out.txt || fail "note"
grep -q 'warning' err.txt && fail "a warning in generated code: $(cat err.txt)"
expect_exit 0 "$CCCC" main.c same.c -o together
expect_exit 42 ./together
expect_exit 0 "$CCCC" -c main.c -o main.o
expect_exit 0 "$CCCC" -c same.c -o same.o
expect_exit 0 "$CC" main.o same.o -o apart
expect_exit 42 ./apart

printf '@equals struct Q { int a; };\nint main(void) { struct Q q = {1}; return q == q ? 42 : 1; }\n' >plugin.c
expect_exit 42 "$CCCC" run --plugin=derive plugin.c

# Numbers have a '.' in a locale with a decimal comma too.
cat >comma.c <<'EOF2'
#include <cccc/derive.h>
#include <locale.h>
@json
@text
typedef struct { double d; float f; long double l; } D;
int main(void) {
    if (!setlocale(LC_ALL, "de_DE.UTF-8"))
        return 42;
    D    d = {0.1, 1.5f, 2.25L}, e;
    char b[128];
    d.to_json(b, sizeof b);
    if (strcmp(b, "{\"d\":0.1,\"f\":1.5,\"l\":2.25}"))
        return 1;
    if (D.from_json(b, &e) || e.d != 0.1 || e.f != 1.5f || e.l != 2.25L)
        return 2;
    d.to_string(b, sizeof b);
    return D.from_string(b, &e) || e.d != 0.1 ? 3 : 42;
}
EOF2
expect_exit 42 "$CCCC" run comma.c
expect_exit 0 "$CCCC" comma.c -o comma
expect_exit 42 ./comma
