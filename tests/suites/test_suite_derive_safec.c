// <cccc/derive.h> on checked and owned pointers.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cccc/derive.h>
#include <cccc/safec.h>
#include <cccc/testing.h>

@hashable
@compare
@dump
typedef struct {
    int   n;
    int  *v @owned @array @count(n);
    char *raw @owned(n) @array @count(n);
    char *name @content @ntarray;
    int  *shared @content;
} Checked;

@test void count_gives_the_length(void) {
    Checked a = {0}, b = {0};
    AssertTrue(a == b);
    int   same = 7, other = 7;
    char  name[] @ntarray = "ann";
    a.shared = &same;
    b.shared = &other;
    AssertTrue(a == b);
    AssertTrue(a.hash() == b.hash());
    AssertEq(a <=> b, 0);
    other = 8;
    AssertTrue(a < b);
    a.name = name;
    AssertTrue(a != b && a > b);
}

@test void arrays_by_content(void) {
    Checked a = {.n = 2, .v = calloc(2, sizeof(int)), .raw = calloc(2, 1)};
    Checked b = {.n = 2, .v = calloc(2, sizeof(int)), .raw = calloc(2, 1)};
    AssertTrue(a == b);
    AssertTrue(a.hash() == b.hash());
    b.v[1] = 1;
    AssertTrue(a < b);
    char  text[128] = {0};
    FILE *f         = tmpfile();
    b.dump(f);
    rewind(f);
    fread(text, 1, sizeof text - 1, f);
    fclose(f);
    AssertStrEq(text, "Checked { n = 2, v = { 0, 1 }, raw = \"\\000\\000\", "
                      "name = NULL, shared = NULL }");
    free(a.v);
    free(a.raw);
    free(b.v);
    free(b.raw);
}

@equals
@hash
@compare
@dump
typedef struct {
    int   id;
    char *name @owned;
} Named;

// Generated functions keep none of their arguments.
@borrowed int uses_each(const Named *a, const Named *b, FILE *f) {
    Named_dump(a, f);
    return Named_equals(a, b) && *a == *b && Named_hash(a) == Named_hash(b) &&
           !Named_compare(a, b);
}

@test void in_borrowed_code(void) {
    char  x[] = "ann", y[] = "ann";
    Named a = {1, x}, b = {1, y};
    FILE *f = tmpfile();
    AssertTrue(uses_each(&a, &b, f));
    fclose(f);
    int (*order)(const Named *, const Named *) = Named_compare;
    AssertEq(order(&a, &b), 0);
}
