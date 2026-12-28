// Every attribute cccc knows, as `@name` and `[[cccc::name]]`.
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <cccc/testing.h>
#include <cccc/reflection.h>

@packed struct Before { char c; int i; };
struct @packed After { char c; int i; };
struct Brace { char c; int i; } @packed;
[[cccc::packed]] struct Before2 { char c; int i; };
struct [[cccc::packed]] After2 { char c; int i; };
struct Brace2 { char c; int i; } [[cccc::packed]];
typedef @packed struct { char c; int i; } Middle;
@packed typedef struct { char c; int i; } First;
typedef struct { char c; int i; } @packed Last;

@packed union UBefore { char c; int i; };
union @packed UAfter { char c; int i; };
union UBrace { char c; int i; } @packed;

@packed enum EBefore { E1 };
enum @packed EAfter { E2 };
enum EBrace { E3 } @packed;

@test void packed_positions() {
    AssertEq(sizeof(struct Before), 5);
    AssertEq(sizeof(struct After), 5);
    AssertEq(sizeof(struct Brace), 5);
    AssertEq(sizeof(struct Before2), 5);
    AssertEq(sizeof(struct After2), 5);
    AssertEq(sizeof(struct Brace2), 5);
    AssertEq(sizeof(Middle), 5);
    AssertEq(sizeof(First), 5);
    AssertEq(sizeof(Last), 5);
    AssertEq(_Alignof(union UBefore), 1);
    AssertEq(_Alignof(union UAfter), 1);
    AssertEq(_Alignof(union UBrace), 1);
    AssertEq(sizeof(enum EBefore), 1);
    AssertEq(sizeof(enum EAfter), 1);
    AssertEq(sizeof(enum EBrace), 1);
}

@aligned(16) struct ABefore { char c; } a, *pa;
struct @aligned(16) AAfter { char c; };
struct ABrace { char c; } @aligned(16);
@aligned(32) struct ABefore variable;
@aligned(4) @packed struct Two { char c; long l; };

@test void aligned_positions() {
    AssertEq(_Alignof(struct ABefore), 16);
    AssertEq(_Alignof(struct AAfter), 16);
    AssertEq(_Alignof(struct ABrace), 16);
    AssertEq(_Alignof(a), 16);
    AssertEq(_Alignof(pa), _Alignof(void *));
    AssertEq(_Alignof(variable), 32);
    AssertEq(sizeof(struct Two), 12);
    AssertEq(offsetof(struct Two, l), 1);
}

struct Members {
    char c;
    int  suffix @packed;
    @packed int prefix;
    @packed struct { char d; int i; } nested;
};

@test void members() {
    AssertEq(offsetof(struct Members, suffix), 1);
    AssertEq(offsetof(struct Members, prefix), 5);
    AssertEq(offsetof(struct Members, nested), 9);
    AssertEq(sizeof(struct Members), 14);
}

@noinline int sum(int n, ...) @sentinel;
int sum(int n, ...) {
    int     s = n;
    va_list ap;
    va_start(ap, n);
    for (int *p; (p = va_arg(ap, int *));)
        s += *p;
    va_end(ap);
    return s;
}

@always_inline static inline int hinted(int x) { return x; }
@hot @flatten static int hot(int x) { return hinted(x); }
@cold @used static int cold(int x) { return x; }
@pure static int pure(int x) { return x; }
@const static int constant(int x) { return x; }
@weak int weak(void) { return 3; }
@nonnull static int deref(int *p) { return *p; }
@returns_nonnull static int *same(int *p) { return p; }
@malloc @alloc_size(1) @warn_unused_result static void *get(size_t n) {
    return malloc(n);
}
@format(printf, 1, 2) static int formatted(const char *f, ...) { return f[0]; }
[[cccc::nodiscard]] static int kept(void) { return 4; }
[[cccc::maybe_unused]] static int spare;

typedef int  Four @vector_size(16);
typedef int  Byte @mode(QI);
typedef long Alias @may_alias;
typedef union @transparent_union { int *i; float *f; } Either;
struct @designated_init Named { int a; };

static int either(Either e) { return *e.i; }

static int ran;
static void on_exit_scope(int *p) { ran += *p; }

@test void every_name() {
    int one = 1, two = 2;
    AssertEq(sum(1, &one, &two, NULL), 4);
    AssertEq(hot(1) + cold(2) + pure(3) + constant(4), 10);
    AssertEq(weak() + deref(&one) + *same(&two) + kept(), 10);
    AssertEq(formatted("a%d", 1), 'a');
    int *p @unused = get(sizeof *p);
    free(p);
    AssertEq(sizeof(Four), 16);
    AssertEq(sizeof(Byte), 1);
    AssertEq(sizeof(Alias), sizeof(long));
    AssertEq(either(&two), 2);
    AssertEq((struct Named){.a = 6}.a, 6);
    {
        int amount @cleanup(on_exit_scope) = 2;
    }
    AssertEq(ran, 2);
    @assume(one == 1);
    switch (one) {
        case 1:
            two++;
            @fallthrough;
        default:
            two++;
    }
    AssertEq(two, 4);
}

// A handler takes a name another compiler owns.
@comptime(attribute("section")) void section(AttrTarget *t, Node *name) {
    Obj *fn = MakeFunction("section_handled", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeIntLiteral(3)));
    }
    PublishNode(fn);
}

@section("abc") int placed;

@test void handler_wins() {
    AssertEq(section_handled(), 3);
}
