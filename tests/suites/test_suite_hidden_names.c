// CCCC_FLAGS: --testing
// Names that C scopes keep apart and the flattened native output must too.
#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <stdarg.h>

#pragma cccc suite begin "hidden_names"

typedef struct { int x[2]; } Row;
int  level = 40;
Row  rows[2] = {{{1, 2}}, {{3, 4}}};
int  size  = 3;
long wide  = 7;
int  twice(int n) { return n * 2; }

static int global_and_param(int level) {
    int sum = level;
    {
        extern int level;
        level++;
        sum += level;
        level--;
    }
    return sum;
}

static int function_and_param(int twice) {
    int n = twice;
    {
        extern int twice(int);
        return twice(n) + n;
    }
}

static int both_hidden(int level) {
    int sum = level;
    {
        int level = 100;
        sum += level;
        { extern int level; sum += level; }
    }
    return sum;
}

static int old_style(level, wide) char level; float wide; {
    int sum = level + (int)wide;
    { extern int level; extern long wide; sum += level + (int)wide; }
    return sum;
}

static int variadic(int size, va_list level) {
    va_list copy;
    va_copy(copy, level);
    int sum = 0;
    while (size--)
        sum += va_arg(copy, int);
    va_end(copy);
    { extern int level, size; return sum + level + size; }
}
static int call_variadic(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int r = variadic(n, ap);
    va_end(ap);
    return r;
}

static int bound(int size, int v[][size]) {
    int stride = sizeof v[0] / sizeof(int);
    { extern int size; return stride * 10 + size + v[1][0]; }
}

typedef struct { _Alignas(32) int n; } Aligned;
static int aligned(Aligned level) {
    int low = (unsigned long)&level % 32 + level.n;
    { extern int level; return low + level; }
}

static int typedef_and_param(int Row) { return rows[Row].x[1]; }

static int in_block(int level) {
    int (^b)(void) = ^{ int own = level; { extern int level; return own + level; } };
    int nested(void) { int own = level; { extern int level; return own * level; } }
    { extern int level; return b() + nested() + level; }
}

[[cccc::test]]
void test_param_hides_global(void) {
    int grid[2][5] = {{0}, {1}};
    AssertEq(global_and_param(2), 43);
    AssertEq(function_and_param(5), 15);
    AssertEq(both_hidden(1), 141);
    AssertEq(old_style(1, 2.0), 50);
    AssertEq(call_variadic(2, 10, 20), 73);
    AssertEq(bound(5, grid), 54);
    AssertEq(aligned((Aligned){1}), 41);
    AssertEq(typedef_and_param(1), 4);
    AssertEq(in_block(2), 42 + 80 + 40);
}

// A generated function whose body declares its parameters' names again.
@comptime void make(const char *name, const char *body) {
    Obj *fn = MakeFunction(name, GetType("int"));
    FnAddParam(fn, "x", GetType("int"));
    FnAddParam(fn, "level", GetType("int"));
    PublishNode(fn);
    WithFn(fn) {
        FnSetBody(fn, Quote(body, MakeParamRef(fn, "x"),
                            MakeParamRef(fn, "level")));
    }
}
make("local_names",
     "{ int x = 2; { int level = 3; return $1 * x + $2 * level; } }");
make("static_names",
     "{ static int x = 2; extern int level; return $1 * x + $2 + level; }");
make("nested_names",
     "{ int x = 1; int add(int level) { return level + x; } return add($1) * $2; }");

make("param_in_nested",
     "{ int add(int a) { return a + $1; } return add($2) + add(1); }");
make("param_in_block",
     "{ int (^b)(int) = ^int(int a) { return ^int{ return a + $1; }(); }; return b($2); }");

[[cccc::test]]
void test_generated_function(void) {
    AssertEq(local_names(5, 7), 31);
    AssertEq(static_names(5, 7), 57);
    AssertEq(nested_names(5, 7), 42);
    AssertEq(param_in_nested(5, 7), 18);
    AssertEq(param_in_block(5, 7), 12);
}

@comptime Node *add_forty(Node *v) {
    return Quote("({ int k = 40; int add(int a) { return a + k; } add($1); })", v);
}
@comptime Node *deep(Node *v) {
    return Quote("({ int k = 1; int outer(int a) { int inner(int b) { return b + k + a; } return inner(a * 10); } outer($1); })", v);
}

static int by_level(int level) { return add_forty(level) + add_forty(1); }

[[cccc::test]]
void test_quoted_nested_function(void) {
    int k = 2;
    AssertEq(add_forty(k), 42);
    AssertEq(add_forty(add_forty(k)), 82);
    AssertEq(deep(3), 34);
    AssertEq(by_level(2), 83);
    AssertEq(^int{ return add_forty(5); }(), 45);
}

#pragma cccc suite end
