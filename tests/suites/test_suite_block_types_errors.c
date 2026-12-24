// CCCC_NATIVE_SKIP: negative tests
#include <cccc/testing.h>

int  twice(int i) { return 2 * i; }
void take(long (^b)(int)) {}

@test(error = "redefinition of parameter 'x'") int same_name(void) {
    (void)^(int x, int x) {};
    return 0;
}

@test(error = "expected a parameter") int stray_comma(void) {
    (void)^(int x, ) {};
    return 0;
}

@test(error = "incompatible block types") int return_type(void) {
    long (^b)(int) = ^(int i) { return i; };
    return 0;
}

@test(error = "incompatible block types") int parameter_type(void) {
    int (^b)(char *) = ^(int *p) { return 0; };
    return 0;
}

@test(error = "incompatible block types") int parameter_count(void) {
    int (^b)(int);
    b = ^(int i, int j) { return 0; };
    return 0;
}

@test(error = "incompatible block types") int argument(void) {
    take(^(int i) { return i; });
    return 0;
}

@test(error = "incompatible block types") int to_object_pointer(void) {
    int *p = ^{ return 1; };
    return 0;
}

@test(error = "incompatible block types") int from_function(void) {
    int (^b)(int) = twice;
    return 0;
}

@test(error = "incompatible integer to pointer") int from_integer(void) {
    int (^b)(int) = 5;
    return 0;
}

@test(error = "incompatible pointer to integer") int to_integer(void) {
    int i = ^{ return 1; };
    return i;
}
