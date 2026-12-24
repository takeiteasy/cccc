#include <cccc/testing.h>

// A block literal takes its parameters as a function does.

@test(return = 42) int unnamed_before_named(void) {
    int (^b)(int, int) = ^(int, int x) {
      return x;
    };
    return b(7, 42);
}

@test(return = 42) int void_list(void) {
    int (^b)(void) = ^(void) {
      return 42;
    };
    return b();
}

@test(return = 42) int empty_list(void) {
    int (^b)(void) = ^() {
      return 42;
    };
    return b();
}

@test(return = 42) int variable_rows(void) {
    int a[2][2]                  = {{1, 2}, {3, 42}};
    int (^b)(int, int (*)[2]) = ^(int n, int p[][n]) {
      return p[1][1];
    };
    return b(2, a);
}

@test(return = 42) int length_names_parameter(void) {
    int a[2]                = {1, 2}, x = 40;
    int (^b)(int, int *) = ^(int n, int p[n]) {
      return p[n - 1] + x;
    };
    return b(2, a);
}

@test(return = 42) int function_parameter(void) {
    int (^b)(int (*)(void)) = ^(int f(void)) {
      return f();
    };
    return b(void_list);
}

@test(return = 42) int block_parameter(void) {
    int (^b)(int (^)(int)) = ^(int (^f)(int)) {
      return f(41);
    };
    return b(^(int i) {
      return i + 1;
    });
}

@test(return = 42) int returned_array(void) {
    static int a[2] = {40, 2};
    int *(^b)(void) = ^{
      return a;
    };
    return b()[0] + b()[1];
}

// Conversions.

enum colour { RED, BLUE };

@test(return = 42) int allowed(void) {
    int (^b)(int)         = ^(int i) { return i; };
    void *v               = b;
    int (^same)(const int) = v;
    long (^other)(int)    = (long (^)(int))b;
    int (^number)(void)   = ^{ return RED; };
    enum colour (^e)(void) = ^{ return BLUE; };
    b                     = 0;
    b                     = nullptr;
    return other && !b && !number() && e() == BLUE ? same(42) : 1;
}
