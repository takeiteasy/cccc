// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// What T(...), member defaults and @ctor refuse.
#include <cccc/constructors.h>
#include <cccc/testing.h>
#pragma cccc suite begin "constructors_errors"

typedef struct Vec2 {
    int x, y;
} Vec2;
typedef struct {
    Vec2 from, to;
} Line;
typedef struct {
    char  text[4];
    float list[2];
} Named;
typedef union {
    int   i;
    float f;
    struct {
        int p, q;
    };
} Number;
typedef struct Hidden Hidden;
typedef int           Word;
typedef struct {
    int a;
} Made;
@ctor Made make(int a);

[[cccc::test(error = "no value for member 'y'")]]
void missing_member(void) {
    Vec2 v = Vec2(1);
}

[[cccc::test(error = "more arguments than members")]]
void too_many(void) {
    Vec2 v = Vec2(1, 2, 3);
}

[[cccc::test(error = "no member named 'z'")]]
void unknown_key(void) {
    Vec2 v = Vec2(.z = 1);
}

[[cccc::test(error = "member 'x' already has a value")]]
void key_after_position(void) {
    Vec2 v = Vec2(1, .x = 2);
}

[[cccc::test(error = "member 'y' already has a value")]]
void key_twice(void) {
    Vec2 v = Vec2(.y = 1, .y = 2);
}

[[cccc::test(error = "positional argument after a keyed argument")]]
void position_after_key(void) {
    Vec2 v = Vec2(.x = 1, 2);
}

[[cccc::test(error = "incompatible types when initializing type 'struct Vec2' using type 'int'")]]
void no_brace_elision(void) {
    Line l = Line(0, 0, 1, 1);
}

[[cccc::test(error = "array member 'text' needs a braced list or a string literal")]]
void array_from_pointer(void) {
    char *s = "a";
    Named n = Named(s, {1});
}

[[cccc::test(error = "array member 'list' needs a braced list")]]
void array_from_value(void) {
    Named n = Named("a", 1);
}

[[cccc::test(error = "no value for member 'i'")]]
void union_empty(void) {
    Number n = Number();
}

[[cccc::test(error = "'i' and 'f' are members of one union, which takes one value")]]
void union_two_values(void) {
    Number n = Number(.i = 1, .f = 2);
}

[[cccc::test(error = "more arguments than members")]]
void union_two_by_position(void) {
    Number n = Number(1, 2);
}

[[cccc::test(error = "no value for member 'q'")]]
void union_part_of_alternative(void) {
    Number n = Number(.p = 1);
}

[[cccc::test(error = "'f' is a member of a union that already has a value")]]
void union_alternative_and_member(void) {
    Number n = Number(.p = 1, .f = 2);
}

[[cccc::test(error = "'Hidden' is an incomplete type")]]
void incomplete(void) {
    Hidden *h = &Hidden(1);
}

[[cccc::test(error = "'Word(...)' needs a struct or union type")]]
void not_a_struct(void) {
    int w = Word(3);
}

[[cccc::test(error = "invalid initializer")]]
void static_needs_constant(void) {
    int n = 1;
    static Vec2 v = Vec2(n, 1);
}

[[cccc::test(error = "a member takes one default")]]
void two_defaults(void) {
    struct { int a @default(1) = 2; } s;
}

[[cccc::test(error = "an attribute goes before the default value")]]
void attribute_after_default(void) {
    struct { int a = 2 @default(1); } s;
}

[[cccc::test(error = "@default needs a value")]]
void empty_default(void) {
    struct { int a @default(); } s;
}

[[cccc::test(error = "expected an expression")]]
void missing_default(void) {
    struct { int a = ; } s;
}

[[cccc::test(error = "a member without a name takes no default")]]
void default_on_padding(void) {
    struct { int a, : 3 = 1; } s;
}

[[cccc::test(error = "a flexible array member takes no default")]]
void default_on_flexible(void) {
    struct { int a, b[] = {1}; } s;
}

[[cccc::test(error = "a default cannot name another member")]]
void default_names_member(void) {
    typedef struct { int w, area = w * 2; } S;
    S s = S(1);
}

[[cccc::test(error = "a default cannot name another member")]]
void default_names_outer_member(void) {
    typedef struct { int w; struct { int area = w * 2; }; } S;
    S s = S(1);
}

[[cccc::test(error = "undefined variable 'n'")]]
void default_names_local(void) {
    int n = 1;
    typedef struct { int a = n; } S;
    S s = S();
}

[[cccc::test(error = "two members of a union have a default")]]
void union_two_defaults(void) {
    typedef union { int a = 1; int b = 2; } S;
    S s = S();
}

[[cccc::test(error = "no argument for parameter 'a'")]]
void own_constructor_misses_argument(void) {
    Made m = Made();
}

[[cccc::test(error = "no parameter named 'b'")]]
void constructor_unknown_key(void) {
    Made m = Made(.b = 1);
}

#pragma cccc suite end
