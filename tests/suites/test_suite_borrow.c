// Correct code that <cccc/borrow.h> must accept, in plain and @borrowed code.
// What it reports is in tests/smoke/borrow_reports.sh.
#include <cccc/borrow.h>
#include <cccc/testing.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct node {
    struct node *next;
    char        *name;
};

static struct node *kept;
static char        *text;

static char *@owned copy(const char *s) {
    return strdup(s);
}
static void take(char *p @owned) {
    free(p);
}
static int make(char *@owned *out, int fail) {
    if (fail)
        return -1;
    *out = copy("made");
    return 0;
}

// ---- Plain code ------------------------------------------------------------

static int cleanup_label(int n) {
    int   rc = -1;
    char *a = NULL, *b = NULL;
    a = malloc(n);
    if (!a)
        goto out;
    b = strdup("x");
    if (!b)
        goto out;
    a[0] = 41;
    rc   = a[0] + (b[0] == 'x');
out:
    free(a);
    free(b);
    return rc;
}
[[cccc::test(return = 42)]]
int test_cleanup_label(void) {
    return cleanup_label(4);
}

static int late_flag(int n) {
    int   err = 0;
    char *p   = malloc(n);
    if (!p)
        err = 1;
    if (err)
        return 1;
    p[0] = 42;
    n    = p[0];
    free(p);
    return n;
}
static int flag_value(int n) {
    char *p  = malloc(n);
    bool  ok = p != NULL;
    if (!ok)
        return 1;
    free(p);
    return 42;
}
[[cccc::test(return = 42)]]
int test_null_test_kept_in_a_flag(void) {
    return late_flag(4) == 42 ? flag_value(4) : 0;
}

static struct node *push(struct node *list, const char *name) {
    struct node *n = malloc(sizeof *n);
    if (!n)
        abort();
    n->name = strdup(name);
    n->next = list;
    return n;
}
static void drop(struct node *list) {
    while (list) {
        struct node *next = list->next;
        free(list->name);
        free(list);
        list = next;
    }
}
static void drop_reversed(struct node *list) {
    for (struct node *prev = NULL; list; list = list->next) {
        free(prev);
        free(list->name);
        prev = list;
        if (!list->next) {
            free(prev);
            break;
        }
    }
}
[[cccc::test]]
void test_list(void) {
    kept = push(push(NULL, "a"), "b");
    AssertEq(kept->next->name[0], 'a');
    drop(kept);
    kept = NULL;
    drop_reversed(push(push(NULL, "a"), "b"));
}

static char *grow(int n) {
    size_t cap = 1, len = 0;
    char  *p = malloc(cap);
    if (!p)
        return NULL;
    while (n--) {
        if (len + 1 >= cap) {
            char *q = realloc(p, cap *= 2);
            if (!q) {
                free(p);
                return NULL;
            }
            p = q;
        }
        p[len++] = 'x';
    }
    p[len] = 0;
    return p;
}
[[cccc::test]]
void test_growing_buffer(void) {
    char *p = grow(20);
    AssertEq(strlen(p), 20);
    free(p);
    p = NULL;
    free(p);
}

static int free_when_set(int c) {
    char *p = NULL;
    if (c)
        p = malloc(3);
    if (p)
        free(p);
    return 42;
}
static int free_one_of(int c) {
    char *p = c ? malloc(1) : malloc(2);
    free(p);
    p = strdup("*");
    int r = *p;
    free(p);
    return r;
}
static int each_case(int c) {
    char *p = strdup("x");
    switch (c) {
        case 0:
            free(p);
            return 1;
        case 1:
        case 2:
            free(p);
            p = strdup("y");
            break;
        default:
            break;
    }
    int r = p[0];
    free(p);
    return r;
}
[[cccc::test]]
void test_branches(void) {
    AssertEq(free_when_set(0) + free_when_set(1), 84);
    AssertEq(free_one_of(1), 42);
    AssertEq(each_case(0) + each_case(1) + each_case(7), 1 + 'y' + 'x');
}

static void free_it(char **p) {
    free(*p);
}
static int cleaned(int c) {
    [[gnu::cleanup(free_it)]] char *p = strdup("x");
    if (c)
        return p[0];
    return 0;
}
static int stops(int c) {
    char *p = strdup("*");
    if (c)
        exit(3);
    c = p[0];
    free(p);
    return c;
}
[[cccc::test]]
void test_cleanup_and_noreturn(void) {
    AssertEq(cleaned(1), 'x');
    AssertEq(stops(0), 42);
}

static void kept_by_callee(char *p) {
    text = p;
}
[[cccc::test]]
void test_handed_to_code_that_does_not_say(void) {
    char *p = strdup("kept");
    kept_by_callee(p);
    p = strdup("held");
    struct node n = {.name = p};
    AssertEq(text[0] + n.name[0], 'k' + 'h');
    free(n.name);
    free(text);
    text = strdup("again");
    AssertEq(text[0], 'a');
    free(text);
}

[[cccc::test]]
void test_address_taken(void) {
    char *p = strdup("x"), **q = &p;
    free(p);
    *q = strdup("y");
    AssertEq(p[0], 'y');
    free(p);
}

static int two_places(struct node *a, struct node *b) {
    free(a->name);
    b->name = strdup("*");
    int r   = a->name[0];
    free(a->name);
    return r;
}
[[cccc::test]]
void test_the_same_member_twice(void) {
    struct node n = {.name = strdup("x")};
    AssertEq(two_places(&n, &n), 42);
}

[[cccc::test]]
void test_results_that_are_arguments(void) {
    char *p = strcpy(malloc(8), "abc");
    char *b = strchr(p, 'b');
    AssertEq(b ? *b : 0, 'b');
    free(p);
    uintptr_t bits = (uintptr_t)strdup("n");
    free((void *)bits);
}

[[cccc::test]]
void test_expressions(void) {
    char *p = ({
        char *q = malloc(4);
        q[0]    = 1;
        q;
    });
    p[0] += 2;
    p[0]++;
    char *end = p;
    end++;
    AssertEq(end - p, 1);
    AssertEq(p && p[0] == 4 ? 1 : 0, 1);
    free(p);
    int i = 0;
    do {
        char *s = strdup("x");
        if (!s)
            continue;
        i += s[0] == 'x';
        free(s);
    } while (i < 3);
}

static jmp_buf again;
[[cccc::test]]
void test_setjmp_is_left_alone(void) {
    char *volatile p = strdup("x");
    if (!setjmp(again))
        longjmp(again, 1);
    free(p);
}

[[cccc::test]]
void test_captured_by_a_block(void) {
    char *p      = strdup("*");
    int (^b)(void) = ^{
        return (int)p[0];
    };
    AssertEq(b(), 42);
    free(p);
}

[[cccc::test]]
void test_annotated(void) {
    char *p;
    if (make(&p, 1))
        p = copy("mine");
    AssertEq(p[0], 'm');
    take(p);
    if (!make(&p, 0))
        take(p);
}

[[cccc::test]]
void test_files(void) {
    FILE *f = tmpfile();
    if (!f)
        return;
    fputs("x", f);
    fflush(f);
    fclose(f);
}

extern int   posix_memalign(void **out, size_t align, size_t size);
extern FILE *open_memstream(char **out, size_t *size);
extern int   putenv(char *entry);

static int aligned(void) {
    void *p;
    if (posix_memalign(&p, 16, 32))
        return 0;
    free(p);
    return 1;
}
static int stream(void) {
    char  *b;
    size_t n;
    FILE  *f = open_memstream(&b, &n);
    if (!f)
        return 0;
    fputs("x", f);
    fclose(f);
    int c = b[0];
    free(b);
    return c;
}
static int lines(FILE *f) {
    char  *line = NULL;
    size_t cap  = 0;
    int    n    = 0;
    while (getline(&line, &cap, f) > 0)
        n += line[0] - '0';
    free(line);
    return n;
}
static int reopened(void) {
    FILE *f = fopen("/dev/null", "r");
    if (!f)
        return 0;
    f = freopen("/dev/null", "w", f);
    if (!f)
        return 0;
    fclose(f);
    return 1;
}
[[cccc::test]]
void test_libc_out_parameters(void) {
    AssertEq(aligned(), 1);
    AssertEq(stream(), 'x');
    AssertEq(reopened(), 1);
    FILE *f = tmpfile();
    if (!f)
        return;
    fputs("3\n4\n", f);
    rewind(f);
    AssertEq(lines(f), 7);
    fclose(f);
}

static int kept_entry(void) {
    char *entry = strdup("CCCC_BORROW=1");
    return putenv(entry);
}
static int kept_buffer(FILE *f) {
    char *b = malloc(64);
    if (!b)
        return 1;
    return setvbuf(f, b, _IOFBF, 64);
}
[[cccc::test]]
void test_libc_that_keeps_a_pointer(void) {
    AssertEq(kept_entry(), 0);
    FILE *f = tmpfile();
    if (!f)
        return;
    AssertEq(kept_buffer(f), 0);
    fclose(f);
}

// ---- @borrowed code --------------------------------------------------------

struct person {
    char *name @owned;
    int  *ages @owned("count");
    int   count;
};

#pragma cccc borrowed begin
static int first(const char *s) {
    return s[0];
}
static int nullable(const char *s @nullable) {
    return s ? s[0] : 0;
}
static int strict_use(void) {
    char *p = copy("*");
    int   r = first(p) + nullable(NULL);
    take(p);
    return r;
}
static bool person_init(struct person *who, const char *name, int count) {
    who->name = copy(name);
    who->ages = calloc(count, sizeof *who->ages);
    if (!who->ages) {
        free(who->name);
        return false;
    }
    who->count = count;
    return true;
}
static void person_drop(struct person *who) {
    free(who->name);
    free(who->ages);
}
static char *@owned @nullable strict_grow(char *p @owned, int n) {
    while (n--) {
        char *q = realloc(p, 64 + n);
        if (!q) {
            free(p);
            return NULL;
        }
        p = q;
    }
    return p;
}
static int strict_cleanup(int c) {
    int   rc = -1;
    char *a = NULL, *b = NULL;
    a = malloc(4);
    if (!a)
        goto out;
    if (c)
        goto out;
    b = copy("x");
    rc = b[0];
out:
    free(a);
    free(b);
    return rc;
}
static void strict_unsafe(void) {
    char *p = copy("x");
    @unsafe {
        kept_by_callee(p);
    }
}
#pragma cccc borrowed end

[[cccc::test]]
void test_borrowed_code(void) {
    AssertEq(strict_use(), 42);
    struct person who;
    AssertTrue(person_init(&who, "ann", 3));
    AssertEq(who.name[0] + who.ages[2], 'a');
    person_drop(&who);
    char *p = strict_grow(copy("*"), 3);
    AssertEq(p[0], 42);
    free(p);
    AssertEq(strict_cleanup(0), 'x');
    AssertEq(strict_cleanup(1), -1);
    strict_unsafe();
    AssertEq(text[0], 'x');
    free(text);
}
