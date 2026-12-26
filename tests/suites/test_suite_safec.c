// CCCC_FLAGS: --testing --plugin-opt=safec=quiet
// Suite: the marks of <cccc/safec.h> are checked like the cccc marks they stand
// for, on parameters, members, locals and results.

#include <cccc/safec.h>
#include <cccc/testing.h>
#include <stdlib.h>
#include <string.h>

#define TRAPS [[cccc::test(exit_code = 255)]]

static int g[4] = {1, 2, 3, 4};

struct vec {
    int   *__counted_by(len) data;
    size_t len;
};

struct item {
    char *_Owned _Nullable name;
};

static int at(const int *__counted_by(n) p, int n, int i) {
    (void)n;
    return p[i];
}
static int at_or_null(const int *__counted_by_or_null(n) p, int n, int i) {
    (void)n;
    return p ? p[i] : 42;
}
static int byte_at(const char *__sized_by(n) p, int n, int i) {
    (void)n;
    return p[i];
}
static int until(const int *__ended_by(end) const p, const int *end, int i) {
    (void)end;
    return p[i];
}
static int letter(const char *__null_terminated s, int i) { return s[i]; }
static int letter_to(const char *__terminated_by('\0') s, int i) {
    return s[i];
}
static int only(int *__single p) { return *p; }
static int *__counted_by(2) first_two(void) { return g; }
static int call(int (^_Nullable block)(int), int n) {
    return block ? block(n) : 42;
}

@test(return = 42) int params_in_range(void) {
    char *text = "ab";
    int   sum  = at(g, 4, 3) + at_or_null(g, 4, 0) + until(g, g + 4, 1);
    return sum == 7 && byte_at(text, 2, 1) == 'b' && letter(text, 1) == 'b' &&
                   letter_to(text, 2) == 0 && only(g) == 1
               ? 42
               : 1;
}
@test(return = 42) int null_with_a_count(void) { return at_or_null(0, 3, 0); }
@test(return = 42) int null_block(void) { return call(0, 1); }

TRAPS int counted_param_traps(void) { return at(g, 2, 2); }
TRAPS int nullable_count_traps(void) { return at_or_null(g, 2, 2); }
TRAPS int sized_param_traps(void) { return byte_at("abc", 2, 2); }
TRAPS int ended_param_traps(void) { return until(g, g + 2, 2); }
TRAPS int terminated_param_traps(void) { return letter("ab", 3); }
TRAPS int terminated_by_zero_traps(void) { return letter_to("ab", 3); }

TRAPS int member_traps(void) {
    struct vec v = {.data = g, .len = 2};
    return v.data[2];
}
TRAPS int result_traps(void) { return first_two()[2]; }
TRAPS int argument_traps(void) {
    int two[2] = {1, 2};
    return at(two, 3, 0);
}
TRAPS int local_traps(void) {
    int                 n = 2;
    int *__counted_by(n) p = g;
    return p[2];
}

@test(return = 42) int set_keeps_both(void) {
    struct vec v = {.data = g, .len = 2};
    _Set(v.data, v.len, g, 4);
    return v.data[3] == 4 && v.len == 4 ? 42 : 1;
}
TRAPS int set_too_long_traps(void) {
    int        two[2] = {1, 2};
    struct vec v      = {0};
    _Set(v.data, v.len, two, 3);
    return v.data[0];
}
@test(return = 42) int slice_in_range(void) {
    _Slice(int, part, g, 1, 2);
    return part[1] == 3 && part_n == 2 ? 42 : 1;
}
TRAPS int slice_traps(void) {
    _Slice(int, part, g, 1, 2);
    return part[2];
}

@test(return = 42) int take_moves(void) {
    struct item  it   = {.name = malloc(4)};
    char *_Nullable s = _Take(it.name);
    bool         left = it.name == NULL;
    free(s);
    return left ? 42 : 1;
}
@test(return = 42) int take_operands(void) {
    int  *taken = g, *at = _Take(taken);
    int  *list[2] = {g, g + 1}, **pp = list;
    int   i       = 1;
    int  *second  = _Take(list[i]);
    int  *first   = _Take(*pp);
    struct vec v  = {.data = g, .len = 4};
    int  *data    = _Take(v.data);
    return !taken && at == g && !list[1] && second == g + 1 && !list[0] &&
                   first == g && !v.data && data[3] == 4
               ? 42
               : 1;
}
@test(return = 42) int forged(void) {
    void *raw = g;
    int  *p   = __unsafe_forge_bidi_indexable(int *, raw, sizeof g);
    const char *__null_terminated s = "ab";
    if (__null_terminated_to_indexable(s)[1] != 'b' ||
        __unsafe_null_terminated_to_indexable(s)[1] != 'b' ||
        __unsafe_null_terminated_from_indexable(s, s + 2)[1] != 'b')
        return 1;
    return p[3] == 4 && *__unsafe_forge_single(int *, raw) == 1 ? 42 : 1;
}
TRAPS int forged_traps(void) {
    void *raw = g;
    return __unsafe_forge_bidi_indexable(int *, raw, 8)[2];
}

// Accepted without a check.
static int lock;
static int guarded _Guarded_by(lock);
static int locked(void) _Requires(lock) { return guarded; }
static int plain(const int *__indexable p, int *_Nonnull q) {
    return p[0] + *q;
}
@test(return = 42) int unchecked_marks(void) {
    return locked() + plain(g, g) == 2 ? 42 : 1;
}

TRAPS int cast_traps(void) {
    int *raw = g;
    return ((int *__counted_by(4))raw)[4];
}
@test(return = 42) int marks_in_type_names(void) {
    char  s[2] = "*";
    char *p    = s;
    if (sizeof(char *_Owned) != sizeof p)
        return 1;
    return _Generic(p, char *_Nonnull: *(char *_Nullable)p, default: 2);
}
