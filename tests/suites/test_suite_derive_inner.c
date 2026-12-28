// <cccc/derive.h> on marks inside a member's type.
#include <stdio.h>
#include <string.h>

#include <cccc/derive.h>
#include <cccc/testing.h>

typedef struct Leaf Leaf;

@hashable
@compare
@dump
typedef struct {
    int                  n;
    char *@owned        *names @owned(n);
    const char *@content rows[2];
    char *@content       grid[2][2];
    Leaf *@owned        *kids @owned(n);
    int *@content       *one @content;
} List;

@hashable
@compare
@dump
struct Leaf {
    int id;
};

typedef struct {
    char  texts[4][2];
    Leaf  leaf[2];
    int   number;
    char *names[2];
    Leaf *kids[2];
    int  *one;
    List  list;
} Store;

static List *fill(Store *s) {
    memcpy(s->texts, (char[4][2]){"a", "b", "c", "d"}, sizeof s->texts);
    s->leaf[0]  = (Leaf){1};
    s->leaf[1]  = (Leaf){2};
    s->number   = 5;
    s->names[0] = s->texts[0];
    s->names[1] = s->texts[1];
    s->kids[0]  = &s->leaf[0];
    s->kids[1]  = &s->leaf[1];
    s->one      = &s->number;
    s->list     = (List){2, s->names, {s->texts[2], 0}, {{s->texts[3]}}, s->kids,
                         &s->one};
    return &s->list;
}

@test void separate_copies_are_equal(void) {
    Store x, y;
    List *a = fill(&x), *b = fill(&y);
    AssertTrue(*a == *b);
    AssertTrue(a->hash() == b->hash());
    AssertEq(*a <=> *b, 0);
}

@test void each_level_counts(void) {
    Store x, y;
    List *a = fill(&x), *b;
    for (int i = 0; i < 6; i++) {
        b = fill(&y);
        switch (i) {
        case 0: y.texts[1][0] = 'z'; break;
        case 1: y.texts[2][0] = 'z'; break;
        case 2: y.texts[3][0] = 'z'; break;
        case 3: y.leaf[1].id = 9; break;
        case 4: y.number = 9; break;
        case 5: b->rows[1] = y.texts[0]; break;
        }
        AssertFalse(*a == *b);
        AssertTrue(a->hash() != b->hash());
        AssertTrue(*a < *b);
    }
    b           = fill(&y);
    y.names[1]  = 0;
    AssertTrue(*b < *a && *a != *b);
}

@test void printed_in_full(void) {
    Store x;
    char  text[256] = {0};
    FILE *f         = tmpfile();
    fill(&x)->dump(f);
    rewind(f);
    fread(text, 1, sizeof text - 1, f);
    fclose(f);
    AssertStrEq(text,
                "List { n = 2, names = { \"a\", \"b\" }, rows = { \"c\", NULL }, "
                "grid = { { \"d\", NULL }, { NULL, NULL } }, "
                "kids = { Leaf { id = 1 }, Leaf { id = 2 } }, one = 5 }");
}
