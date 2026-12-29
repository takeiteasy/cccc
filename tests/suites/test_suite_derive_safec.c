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

@lifecycle
@equals
typedef struct Owned {
    int   n;
    int  *v @owned @array @count(n);
    char *raw @owned(n) @array @count(n);
    char *text @owned @ntarray;
    char *@owned *names @owned(n);
    struct Owned *next @owned;
} Owned;

// Copying and freeing, with every pointer followed by the borrow checker.
@borrowed int copy_and_free(const Owned *a) {
    Owned b;
    if (a->clone(&b))
        return 1;
    int n = b.n;
    b.destroy();
    return n;
}

@test void lifecycle_of_checked_pointers(void) {
    Owned a = {.n = 2, .v = calloc(2, sizeof(int)), .raw = calloc(2, 1),
               .names = calloc(2, sizeof(char *))};
    Owned b;
    AssertEq(copy_and_free(&a), 2);
    AssertEq(a.clone(&b), 0);
    AssertTrue(a == b && b.v != a.v);
    b.v[1] = 3;
    AssertTrue(a != b);
    b.destroy();
    a.destroy();
}

@json
@text
@destroy
@equals
typedef struct {
    int   n;
    int  *v @owned @array @count(n);
    char *s @owned;
} Stored;

@borrowed int stored_total(const char *json) {
    Stored x, y;
    char   text[64];
    if (Stored.from_json(json, &x))
        return -1;
    x.to_string(text, sizeof text);
    if (Stored.from_string(text, &y)) {
        x.destroy();
        return -2;
    }
    int total = x == y ? x.v[0] + x.v[1] : -3;
    x.destroy();
    y.destroy();
    return total;
}

@test void read_and_written(void) {
    AssertEq(stored_total("{\"n\":2,\"v\":[40,2],\"s\":\"a\"}"), 42);
}
