// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: --safety is VM-only

// Suite: --safety=types and pointers to the members of one union.

#include <cccc/testing.h>
#include <stdlib.h>
#include <string.h>
#pragma cccc suite begin "type_check_unions"

union number {
    short s;
    int   i;
    float f;
    int   words[2];
    struct {
        long  before;
        short part;
    } inner;
};
struct holder {
    int          tag;
    union number n[2];
};

static union number  global;
static struct holder held;
static int          *held_int   = &held.n[1].i;
static float        *held_float = &held.n[1].f;

[[cccc::test(flags = "--safety=types")]]
void test_global(void) {
    int         *i = &global.i;
    const short *s = &global.s;
    *i             = 5;
    AssertEq(*s, 5);
}
[[cccc::test(flags = "--safety=types")]]
void test_heap(void) {
    union number *p = malloc(sizeof *p);
    int          *i = &p->i;
    float        *f = &p->f;
    *i              = 0;
    AssertTrue(*f == 0);
    free(p);
}
[[cccc::test(flags = "--safety=types")]]
void test_after_memset_and_copy(void) {
    union number *p = malloc(sizeof *p), from = {.i = 0};
    int          *i = &p->i;
    float        *f = &p->f;
    memset(p, 0, sizeof *p);
    *i = 0;
    AssertTrue(*f == 0);
    *p = from;
    *f = 0;
    AssertEq(*i, 0);
    free(p);
}
[[cccc::test(flags = "--safety=types")]]
void test_after_realloc(void) {
    union number *p = malloc(sizeof *p);
    int          *i = &p->i;
    *i              = 0;
    p               = realloc(p, 4096);
    float *f        = &p[0].f;
    AssertTrue(*f == 0);
    free(p);
}
[[cccc::test(flags = "--safety=types")]]
void test_array_and_nested_members(void) {
    union number *p  = malloc(sizeof *p);
    p->words[1]      = 0;
    p->words[0]      = 0;
    short *part      = &p->inner.part;
    long  *before    = &p->inner.before;
    *before          = 0;
    AssertTrue(*(float *)&p->words[1] == 0);
    *part = 1;
    AssertEq(*part, 1);
    free(p);
}
[[cccc::test(flags = "--safety=types")]]
void test_only_array_members(void) {
    union number *p = calloc(1, sizeof *p);
    p->words[1]     = 0;
    AssertTrue(*(float *)&p->words[1] == 0);
    free(p);
}
[[cccc::test(flags = "--safety=types")]]
void test_static_initializer(void) {
    *held_int = 0;
    AssertTrue(*held_float == 0);
}
[[cccc::test(flags = "--safety=types", exit_code = 255)]]
void test_plain_cast_is_reported(void) {
    int *p = malloc(sizeof *p);
    *p     = 1;
    AssertTrue(*(float *)p != 0);
}
[[cccc::test(flags = "--safety=types", exit_code = 255)]]
void test_next_to_a_union(void) {
    held.n[0].i = 0;
    int *tag    = &held.tag;
    *tag        = 1;
    AssertTrue(*(float *)tag != 0);
}
[[cccc::test(flags = "--safety=types", exit_code = 255)]]
void test_freed_block_forgets(void) {
    union number *p = malloc(sizeof *p);
    int          *i = &p->i;
    *i              = 1;
    free(p);
    int *q = malloc(sizeof *p);
    *q     = 1;
    AssertTrue(*(float *)q != 0);
}

#pragma cccc suite end
