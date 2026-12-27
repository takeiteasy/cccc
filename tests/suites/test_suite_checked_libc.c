// CCCC_FLAGS: --testing
// Suite: calls to libc functions are checked against the size they are given,
// with no annotation in the program, and allocator results have a known size.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#define TRAPS [[cccc::test(exit_code = 255)]]

// A redeclaration's bounds replace the built-in ones.
void *memset_explicit(void * @array @byte_count(n * 2) s, int c, size_t n);

struct vec {
    char *data @array @count(len);
    int   len;
};

struct named {
    char name[4];
    char rest[12];
};

struct tail {
    int  n;
    char data[];
};

static void sink(char *p @array @count(n), int n) {
    (void)p;
    (void)n;
}

static volatile size_t eight = 8, nine = 9, four = 4, five = 5;

// ---- Raw memory ------------------------------------------------------------

[[cccc::test]]
void test_mem(void) {
    char a[8], b[16] = {0};
    memcpy(a, b, eight);
    memmove(b, a, eight);
    memset(a, 1, eight);
    (memcpy)(a, b, eight);
    __builtin_memcpy(a, b, eight);
    __builtin_memset(a, 0, eight);
    memcpy(b, a, eight);
}

TRAPS void test_memcpy_destination(void) {
    char a[8], b[16] = {0};
    memcpy(a, b, nine);
}

TRAPS void test_memcpy_source(void) {
    char a[16], b[8] = {0};
    memcpy(a, b, nine);
}

TRAPS void test_memmove(void) {
    char a[8] = {0}, b[32];
    memmove(b, a, nine);
}

TRAPS void test_memset(void) {
    char a[8];
    memset(a, 0, nine);
}

TRAPS void test_builtin_memcpy(void) {
    char a[8], b[16] = {0};
    __builtin_memcpy(a, b, nine);
}

TRAPS void test_builtin_memset(void) {
    char a[8];
    __builtin_memset(a, 0, nine);
}

[[cccc::test]]
void test_wmem(void) {
    wchar_t a[4], b[8] = {0};
    wmemcpy(a, b, four);
    wmemmove(a, b, four);
    wmemset(a, 0, four);
}

TRAPS void test_wmemcpy(void) {
    wchar_t a[4], b[8] = {0};
    wmemcpy(a, b, five);
}

TRAPS void test_wmemmove(void) {
    wchar_t a[8], b[4] = {0};
    wmemmove(a, b, five);
}

TRAPS void test_wmemset(void) {
    wchar_t a[4];
    wmemset(a, 0, five);
}

[[cccc::test]]
void test_streams(void) {
    char  a[8];
    FILE *f = tmpfile();
    AssertEq(fwrite("abcdefg", 1, eight, f), 8);
    rewind(f);
    AssertEq(fread(a, 2, four, f), 4);
    rewind(f);
    AssertEq(fgets(a, (int)eight, f) != NULL, 1);
    fclose(f);
}

TRAPS void test_fread(void) {
    char a[8];
    fread(a, 2, five, tmpfile());
}

TRAPS void test_fwrite(void) {
    char a[8] = {0};
    fwrite(a, 2, five, tmpfile());
}

TRAPS void test_fread_size_overflow(void) {
    char            a[8];
    volatile size_t huge = (size_t)-1 / 2;
    fread(a, huge, four, tmpfile());
}

[[cccc::test]]
void test_descriptors(void) {
    char a[8];
    int  fds[2];
    AssertEq(pipe(fds), 0);
    AssertEq(write(fds[1], "abcdefg", eight), 8);
    AssertEq(read(fds[0], a, eight), 8);
    FILE *f = tmpfile();
    AssertEq(pwrite(fileno(f), a, eight, 0), 8);
    AssertEq(pread(fileno(f), a, eight, 0), 8);
    fclose(f);
    close(fds[0]);
    close(fds[1]);
}

TRAPS void test_read(void) {
    char a[8];
    read(0, a, nine);
}

TRAPS void test_write(void) {
    char a[8] = {0};
    write(1, a, nine);
}

TRAPS void test_pread(void) {
    char a[8];
    pread(0, a, nine, 0);
}

TRAPS void test_pwrite(void) {
    char a[8] = {0};
    pwrite(1, a, nine, 0);
}

static int by_value(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

[[cccc::test]]
void test_qsort(void) {
    int v[4] = {3, 1, 4, 2};
    qsort(v, four, sizeof *v, by_value);
    AssertEq(v[0], 1);
}

TRAPS void test_qsort_count(void) {
    int v[4] = {0};
    qsort(v, five, sizeof *v, by_value);
}

// ---- Strings, as long as the length given -----------------------------------

[[cccc::test]]
void test_sized_strings(void) {
    char    a[8], b[16] = "abc";
    wchar_t w[4];
    strncpy(a, b, eight);
    strxfrm(a, b, eight);
    AssertEq(snprintf(a, eight, "%d", 12345), 5);
    AssertEq(snprintf(NULL, 0, "%d", 12345), 5);
    wcsncpy(w, L"ab", four);
    swprintf(w, four, L"%d", 12);
    struct tm when = {0};
    strftime(a, eight, "%H", &when);
    mbstowcs(w, b, four);
    wcstombs(a, w, eight);
    char *dir = getcwd(NULL, 0);
    AssertEq(dir != NULL, 1);
    free(dir);
    gethostname(b, sizeof b);
    readlink("/nowhere", a, eight);
}

TRAPS void test_strncpy(void) {
    char a[8];
    strncpy(a, "abc", nine);
}

TRAPS void test_strxfrm(void) {
    char a[8];
    strxfrm(a, "abc", nine);
}

TRAPS void test_snprintf(void) {
    char a[8];
    snprintf(a, nine, "x");
}

static void format(size_t n, const char *fmt, ...) {
    char    a[8];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a, n, fmt, ap);
    va_end(ap);
}

static void widen(size_t n, const wchar_t *fmt, ...) {
    wchar_t w[4];
    va_list ap;
    va_start(ap, fmt);
    vswprintf(w, n, fmt, ap);
    va_end(ap);
}

[[cccc::test]]
void test_va_formats(void) {
    format(eight, "%d", 1);
    widen(four, L"%d", 1);
}

TRAPS void test_vsnprintf(void) { format(nine, "%d", 1); }

TRAPS void test_vswprintf(void) { widen(five, L"%d", 1); }

TRAPS void test_swprintf(void) {
    wchar_t w[4];
    swprintf(w, five, L"x");
}

TRAPS void test_wcsncpy(void) {
    wchar_t w[4];
    wcsncpy(w, L"ab", five);
}

TRAPS void test_fgets(void) {
    char a[8];
    fgets(a, (int)nine, stdin);
}

TRAPS void test_fgetws(void) {
    wchar_t w[4];
    fgetws(w, (int)five, stdin);
}

TRAPS void test_strftime(void) {
    char      a[8];
    struct tm when = {0};
    strftime(a, nine, "%H", &when);
}

TRAPS void test_mbstowcs(void) {
    wchar_t w[4];
    mbstowcs(w, "ab", five);
}

TRAPS void test_wcstombs(void) {
    char a[8];
    wcstombs(a, L"ab", nine);
}

TRAPS void test_getcwd(void) {
    char a[8];
    getcwd(a, nine);
}

TRAPS void test_readlink(void) {
    char a[8];
    readlink("/nowhere", a, nine);
}

TRAPS void test_gethostname(void) {
    char a[8];
    gethostname(a, nine);
}

// ---- Strings, with the length worked out ------------------------------------

[[cccc::test]]
void test_copies(void) {
    char    a[8];
    wchar_t w[4];
    strcpy(a, "1234567");
    strcpy(a, "123");
    strcat(a, "4567");
    strcpy(a, "123");
    strncat(a, "456789", four);
    wcscpy(w, L"123");
    wcscpy(w, L"1");
    wcscat(w, L"23");
    AssertEq(strcmp(a, "1234567"), 0);
}

TRAPS void test_strcpy(void) {
    char a[8];
    strcpy(a, "12345678");
}

TRAPS void test_strcat(void) {
    char a[8] = "1234";
    strcat(a, "5678");
}

TRAPS void test_strncat(void) {
    char a[8] = "1234";
    strncat(a, "56789", four);
}

TRAPS void test_wcscpy(void) {
    wchar_t w[4];
    wcscpy(w, L"1234");
}

TRAPS void test_wcscat(void) {
    wchar_t w[4] = L"12";
    wcscat(w, L"34");
}

// ---- Rows and members ------------------------------------------------------

[[cccc::test]]
void test_raw_memory_takes_the_whole_object(void) {
    int          m[2][4];
    struct named s, list[2];
    int          second = 1;
    memset(m[0], 0, sizeof m);
    memset(&m[0][0], 0, sizeof m);
    memset(m[second], 0, sizeof m[0]);
    memset(s.name, 0, sizeof s);
    memset(list[0].name, 0, sizeof list);
    int *row = m[0];
    memset(row, 0, sizeof m);
    memset(second ? m[0] : m[1], 0, sizeof m);
    char *at = second ? s.name : NULL;
    memset(at, 0, sizeof s);
}

TRAPS void test_past_the_whole_object(void) {
    struct named s;
    memset(s.name, 0, sizeof s + 1);
}

TRAPS void test_past_the_whole_object_through_a_local(void) {
    int  m[2][4];
    int *row = m[0];
    memset(row, 0, sizeof m + 1);
}

TRAPS void test_a_string_stays_in_its_member(void) {
    struct named s;
    snprintf(s.name, sizeof s, "x");
}

TRAPS void test_a_string_stays_in_its_row(void) {
    char m[2][4];
    strcpy(m[0], "12345");
}

TRAPS void test_a_string_through_a_local_stays_in_its_member(void) {
    struct named s;
    char        *at = s.name;
    strcpy(at, "12345");
}

static void clear_name(struct named *h @single, size_t n) {
    memset(h->name, 0, n);
}

static void clear_plain(struct named *h, size_t n) { memset(h->name, 0, n); }

[[cccc::test]]
void test_member_through_a_pointer(void) {
    struct named s[2];
    clear_name(s, sizeof *s);
    clear_plain(s, sizeof s); // nothing known about h
}

TRAPS void test_member_past_what_the_pointer_has(void) {
    struct named s[2];
    clear_name(s, sizeof *s + 1);
}

[[cccc::test]]
void test_flexible_member(void) {
    struct tail *t = malloc(sizeof *t + 8);
    memset(t->data, 0, eight);
    free(t);
}

TRAPS void test_past_a_flexible_member(void) {
    struct tail *t = malloc(sizeof *t + 8);
    memset(t->data, 0, 8 + nine);
}

// ---- Terminators ------------------------------------------------------------

static void terminators(char *s @ntarray @count(n), int n, const char *from) {
    char copy[8];
    memcpy(copy, s, n + 1);
    snprintf(s, n + 1, "%s", from);
    strcpy(s, from);
}

[[cccc::test]]
void test_reads_and_strings_reach_a_terminator(void) {
    char t[8] = "1234567";
    terminators(t, 7, "abcdefg");
    AssertEq(strcmp(t, "abcdefg"), 0);
}

static void fill(char *s @ntarray @count(n), int n, size_t len) {
    memset(s, 'x', len);
}

TRAPS void test_raw_writes_stop_before_a_terminator(void) {
    char t[9] = "";
    fill(t, 7, eight);
}

// ---- Allocators ------------------------------------------------------------

[[cccc::test]]
void test_allocator_sizes(void) {
    sink(malloc(8), 8);
    sink(__builtin_malloc(8), 8);
    sink(calloc(2, 4), 8);
    sink(realloc(NULL, 8), 8);
    sink(aligned_alloc(8, 8), 8);
    char *p = malloc(4);
    p       = realloc(p, 8);
    sink(p, 8);
    memset(p, 0, eight);
    free(p);
    sink(malloc(0), 0);
    sink(NULL, 8);
    sink(calloc((size_t)-1, 4), 8); // NULL
}

TRAPS void test_malloc_too_small(void) { sink(malloc(8), 9); }
TRAPS void test_calloc_too_small(void) { sink(calloc(2, 4), 9); }
TRAPS void test_realloc_too_small(void) { sink(realloc(NULL, 8), 9); }
TRAPS void test_aligned_alloc_too_small(void) {
    sink(aligned_alloc(8, 8), 9);
}

TRAPS void test_memcpy_past_an_allocation(void) {
    char *p = malloc(8), b[16] = {0};
    memcpy(p, b, nine);
}

TRAPS void test_strcpy_without_room_for_the_terminator(void) {
    const char *s = "abc";
    char       *p = malloc(strlen(s));
    strcpy(p, s);
}

static char *fresh(void) { return malloc(8); }

static char * @array @count(9) claim(void) { return malloc(8); }

TRAPS void test_allocation_returned(void) { claim(); }

[[cccc::test]]
void test_accesses_stay_unchecked(void) {
    int *p = malloc(4 * sizeof *p);
    int  i = 5;
    free(p);
    p = malloc(8 * sizeof *p);
    p[i] = 1;
    AssertEq(p[i], 1);
    free(p);
    free(fresh());
}

// The local holds a checked pointer's range before the allocator's.
static int shrink_through_a_local(struct vec *v, int n) {
    char *data = v->data;
    data       = realloc(data, n);
    v->data    = data;
    if (!data)
        return 0;
    v->len = n;
    return 1;
}

#define NOTHING

static int after_an_empty_statement(struct vec *v) {
    v->len = 100;
    NOTHING;
    v->data = malloc(4);
    if (!v->data)
        return 0;
    v->len = 4;
    return 1;
}

static void keep(char *p @array @count(n), int n) {}

static void relay(struct vec *v) {
    char *data = v->data;
    if (!data)
        data = malloc(16);
    keep(data, v->len);
}

static int grow(struct vec *v, int n) {
    v->data = malloc(n);
    if (!v->data)
        return 0;
    v->len = n;
    return 1;
}

static int shrink(struct vec *v, int n) {
    char *data = realloc(v->data, n);
    v->data    = data;
    if (!data)
        return 0;
    v->len = n;
    return 1;
}

[[cccc::test]]
void test_count_written_after_a_test(void) {
    struct vec a = {0}, b = {0};
    AssertEq(grow(&a, 8), 1);
    AssertEq(shrink(&a, 4), 1);
    AssertEq(shrink_through_a_local(&a, 2), 1);
    AssertEq(after_an_empty_statement(&b), 1);
    relay(&b);
    a.len  = 100;
    a.data = b.data = malloc(4);
    if (a.data)
        a.len = 4;
    free(a.data);
}

TRAPS void test_a_checked_range_in_a_local_is_still_compared(void) {
    struct vec v    = {malloc(4), 4};
    char      *data = v.data;
    if (!data)
        data = malloc(4);
    v.data = data;
    if (v.data)
        v.len = 4;
    char other[2];
    char *q @array @count(2) = other;
    data                     = q;
    v.len                    = 4;
    v.data                   = data;
}

// One side of a call declared by the program, the other built in.
void *memmove(void * @array @byte_count(n * 2) d, const void *s, size_t n);

TRAPS void test_redeclared_side_wins(void) {
    char a[8], b[8] = {0};
    memmove(a, b, five);
}

TRAPS void test_the_other_side_stays_built_in(void) {
    char a[16], b[4] = {0};
    memmove(a, b, five);
}

TRAPS void test_count_written_with_the_store(void) {
    struct vec v = {0};
    v.data       = malloc(4);
    v.len        = 8;
}

TRAPS void test_allocation_in_an_initializer(void) {
    struct vec v = {malloc(4), 8};
    (void)v;
}

TRAPS void test_allocation_against_a_constant(void) {
    char *p @array @count(8);
    p = malloc(4);
}

[[cccc::test]]
void test_dynamic_cast_of_an_allocation(void) {
    char *p @array @count(4) = dynamic_count((char *)malloc(8), 4);
    free(p);
}

// ---- Evaluated once ---------------------------------------------------------

static int  calls;
static char room[8];
static char *next(void) {
    calls++;
    return room;
}

[[cccc::test]]
void test_arguments_are_evaluated_once(void) {
    char   a[8] = {0}, b[8] = "1234567";
    char  *p = a, *q = b;
    size_t n = 4;
    memcpy(p++, q++, n--);
    AssertEq(p - a, 1);
    AssertEq(q - b, 1);
    AssertEq(n, 3);
    calls = 0;
    strcpy(next(), "abc");
    memset(next(), 0, four);
    AssertEq(calls, 2);
    int sizes = 8;
    sink(malloc(sizes++), 8);
    AssertEq(sizes, 9);
}

[[cccc::test]]
void test_unknown_pointers_are_trusted(void) {
    static char big[32];
    char       *raw = big;
    memset(raw, 0, eight);
    strcpy(raw, "a longer string than eight");
}

[[cccc::test]]
void test_redeclared_bounds(void) {
    char a[8];
    memset_explicit(a, 0, four);
}

TRAPS void test_redeclared_bounds_win(void) {
    char a[8];
    memset_explicit(a, 0, five);
}

TRAPS void test_allocation_initializing_a_local(void) {
    int   n           = 8;
    char *p @array @count(n) = malloc(4);
}

// ---- Through a pointer -----------------------------------------------------

typedef void *copy_fn(void *, const void *, size_t);
typedef char *text_fn(char *, const char *);

static void *mine(void *d, const void *s, size_t n) {
    ((char *)d)[0] = ((const char *)s)[0];
    return d;
}
static char *count_calls(char *d, const char *s) { return d; }

static const struct ops {
    copy_fn *copy;
    ssize_t (*get)(int, void *, size_t);
    void *(*set)(void *, int, size_t);
    int (*print)(char *, size_t, const char *, ...);
} ops = {memcpy, read, memset, snprintf};

static copy_fn *copies[]    = {mine, memcpy};
static copy_fn *global_copy = memcpy;

[[cccc::test]]
void test_pointer_calls_that_fit(void) {
    char     a[8], b[16] = "0123456";
    copy_fn *copy = memcpy;
    copy(a, b, eight);
    ops.copy(a, b, eight);
    ops.set(a, 1, eight);
    AssertEq(ops.print(a, eight, "%d", 42), 2);
    copies[1](a, b, eight);
    (eight == 8 ? memcpy : memmove)(a, b, eight);
    (*memcpy)(a, b, eight);
    (&memcpy)(a, b, eight);
    AssertEq(a[6], '6');
}

// Another function of the same shape has no such bounds.
[[cccc::test]]
void test_pointer_to_another_function(void) {
    char     a[4], b[16] = "x";
    copy_fn *copy = mine;
    copy(a, b, eight);
    copies[0](a, b, eight);
    // Nor is its source measured, as `strcpy`'s would be.
    text_fn *text = count_calls;
    text(a, (const char *)1);
}

#define POINTER_TRAPS(name, call)                                              \
    TRAPS void name(void) {                                                    \
        char     a[8], b[16] = "0123456789";                                   \
        copy_fn *copy = memcpy;                                                \
        text_fn *text = strcpy;                                                \
        call;                                                                  \
    }

POINTER_TRAPS(test_pointer_local, copy(a, b, nine))
POINTER_TRAPS(test_pointer_dereferenced, (*copy)(a, b, nine))
POINTER_TRAPS(test_pointer_global, global_copy(a, b, nine))
POINTER_TRAPS(test_pointer_in_array, copies[1](a, b, nine))
POINTER_TRAPS(test_pointer_in_table, ops.copy(a, b, nine))
POINTER_TRAPS(test_pointer_to_read, ops.get(-1, a, nine))
POINTER_TRAPS(test_pointer_to_memset, ops.set(a, 1, nine))
POINTER_TRAPS(test_pointer_to_snprintf, ops.print(a, nine, "x"))
POINTER_TRAPS(test_pointer_to_strcpy, text(a, b))
POINTER_TRAPS(test_chosen_function, (nine == 9 ? memcpy : memmove)(a, b, nine))
POINTER_TRAPS(test_dereferenced_function, (*memcpy)(a, b, nine))
POINTER_TRAPS(test_address_of_function, (&memcpy)(a, b, nine))

static void apply(copy_fn *copy, char *d @array @count(room), int room,
                  const char *s, size_t n) {
    copy(d, s, n);
}
[[cccc::test]]
void test_pointer_parameter(void) {
    char a[8], b[16] = {0};
    apply(memcpy, a, 8, b, eight);
    apply(mine, a, 8, b, nine);
}
TRAPS void test_pointer_parameter_overrun(void) {
    char a[16], b[16] = {0};
    apply(memcpy, a, 8, b, nine);
}

// memcpy may use the whole struct; strncpy, of the same shape, one member.
[[cccc::test]]
void test_pointer_whole_object(void) {
    struct named s;
    char         b[16] = {0};
    copy_fn     *copy  = memcpy;
    copy(s.name, b, sizeof s);
    AssertEq(s.rest[11], 0);
}
TRAPS void test_pointer_one_member(void) {
    struct named s;
    char *(*copy)(char *, const char *, size_t) = strncpy;
    copy(s.name, "x", sizeof s);
}

// Bounds on the pointer's own type replace the built-in ones.
[[cccc::test]]
void test_pointer_declared_bounds(void) {
    char a[4], b[4] = {0};
    void *(*set)(void *d @array @byte_count(4), int, size_t n) = memset;
    set(a, 0, four);
    ssize_t (*get)(int, void *d @array @byte_count(2), size_t) = read;
    AssertEq(get(-1, a, eight), -1);
}
TRAPS void test_pointer_declared_bounds_win(void) {
    char a[4];
    void *(*set)(void *d @array @byte_count(8), int, size_t n) = memset;
    set(a, 0, four);
}
// So do those on a redeclared function, when a pointer reaches it.
TRAPS void test_pointer_redeclared_bounds(void) {
    char a[8];
    void *(*set)(void *, int, size_t) = memset_explicit;
    set(a, 0, five);
}

static int picks;
static copy_fn *pick(void) {
    picks++;
    return memcpy;
}
[[cccc::test]]
void test_pointer_evaluated_once(void) {
    char  a[8], b[8] = "1234567";
    char *d = a;
    int   n = 0;
    pick()(d++, b, (n++, four));
    AssertEq(picks, 1);
    AssertEq(n, 1);
    AssertEq(d - a, 1);
    AssertEq(a[1], '2');
}
[[cccc::test]]
void test_pointer_null_buffer(void) {
    AssertEq(ops.print(0, 0, "%d", 42), 2);
}

struct buffer {
    char *data @array @count(len);
    int   len;
};
static struct buffer buffer_of(char *data @array @count(len), int len) {
    return (struct buffer){data, len};
}
TRAPS void test_pointer_given_a_checked_member(void) {
    char          a[16], b[16] = {0};
    struct buffer s    = buffer_of(a, 8);
    copy_fn      *copy = memcpy;
    copy(s.data, b, nine);
}

static char *@array @count(4) first_four(char *p) { return assume_count(p, 4); }
TRAPS void test_pointer_given_a_returned_range(void) {
    char  a[16], b[16] = {0};
    char *(*copy)(char *, const char *, size_t) = strncpy;
    copy(first_four(a), b, five);
}

// ---- Allocators through pointers -------------------------------------------

typedef void *alloc_fn(size_t);
typedef void *pair_fn(size_t, size_t);

static int   pool_calls;
static void *pool(size_t n) {
    static _Alignas(16) char block[64];
    pool_calls++;
    return block;
}

struct memory {
    alloc_fn *get;
    pair_fn  *zeroed, *aligned;
    void *(*resize)(void *, size_t);
};
static const struct memory memory = {malloc, calloc, aligned_alloc, realloc};
static alloc_fn           *global_get = malloc;

[[cccc::test]]
void test_allocator_pointer(void) {
    char *a @array @count(8) = memory.get(eight);
    char *b @array @count(8) = memory.zeroed(2, four);
    char *c @array @count(16) = memory.aligned(16, 16);
    AssertEq(b[7], 0);
    a = memory.resize(a, eight);
    sink(memory.resize(0, eight), 8);
    free(a);
    free(b);
    free(c);
}
// What another function of the shape returns has no known size.
[[cccc::test]]
void test_other_allocator_pointer(void) {
    alloc_fn *get            = pool;
    char *a @array @count(8) = get(four);
    char *q                  = get(four);
    sink(q, 8);
    AssertEq(a[7], 0);
    AssertEq(pool_calls, 2);
}
[[cccc::test]]
void test_allocator_pointer_evaluated_once(void) {
    alloc_fn *const gets[2] = {pool, malloc};
    int             i = 0, n = 7;
    char *a @array @count(8) = gets[++i](++n);
    AssertEq(i, 1);
    AssertEq(n, 8);
    free(a);
}

#define ALLOCATOR_TRAPS(name, ...)                                             \
    TRAPS void name(void) {                                                    \
        alloc_fn *get = malloc;                                                \
        __VA_ARGS__;                                                           \
    }

ALLOCATOR_TRAPS(test_allocator_pointer_stored,
                char *p @array @count(8) = get(four))
ALLOCATOR_TRAPS(test_allocator_pointer_cast,
                char *p @array @count(8) = (char *)(*get)(four))
ALLOCATOR_TRAPS(test_allocator_pointer_global,
                char *p @array @count(8) = global_get(four))
ALLOCATOR_TRAPS(test_allocator_pointer_calloc,
                char *p @array @count(9) = memory.zeroed(2, four))
ALLOCATOR_TRAPS(test_allocator_pointer_aligned,
                char *p @array @count(17) = memory.aligned(16, 16))
ALLOCATOR_TRAPS(test_allocator_pointer_realloc,
                char *p @array @count(8) = memory.resize(0, four))
ALLOCATOR_TRAPS(test_allocator_pointer_chosen,
                char *p @array @count(8) = (four ? get : pool)(four))
ALLOCATOR_TRAPS(test_allocator_pointer_argument, sink(get(four), 8))
ALLOCATOR_TRAPS(test_allocator_pointer_plain_local, char *q = get(four);
                sink(q, 8))
ALLOCATOR_TRAPS(test_allocator_pointer_memset, char *q = get(four);
                memset(q, 0, eight))
ALLOCATOR_TRAPS(test_allocator_pointer_count_after, struct vec v;
                v.data = get(four); if (!v.data) return; v.len = 8)
ALLOCATOR_TRAPS(test_allocator_pointer_late_count, static struct vec v;
                v.data = get(four); for (int i = 0; i < 1; i++);
                v.len = 8; v.data[4] = 0)

static char *@array @count(8) returned(alloc_fn *get) { return get(four); }
[[cccc::test]]
void test_allocator_pointer_returned(void) { AssertEq(returned(pool) != 0, 1); }
TRAPS void test_allocator_pointer_returned_short(void) { returned(malloc); }

// Bounds on the pointer's own type say what it returns.
[[cccc::test]]
void test_allocator_pointer_declared(void) {
    void *@array @byte_count(8) (*get)(size_t) = malloc;
    char *p @array @count(8)                   = get(four + 4);
    free(p);
}
TRAPS void test_allocator_pointer_declared_wins(void) {
    void *@array @byte_count(4) (*get)(size_t) = pool;
    char *p @array @count(8)                   = get(eight);
}
