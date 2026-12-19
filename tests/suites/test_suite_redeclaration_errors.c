// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// Consolidated suite: one name with two meanings in a scope, and storage
// classes a function cannot take.

#include <cccc/testing.h>
#pragma cccc suite begin "redeclaration_errors"

static int file_object;
static int file_function(void) {
    return file_object;
}

[[cccc::test(error = "redefinition of 'g'")]]
void test_local_twice(void) {
    int g = 1; int g = 2;
}

[[cccc::test(error = "redefinition of 'g'")]]
void test_static_then_local(void) {
    static int g; int g = 2;
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_object_then_function(void) {
    int g = 1; int g(void);
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_function_then_object(void) {
    int g(void); int g = 1;
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_function_then_static(void) {
    int g(void); static int g;
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_extern_then_function(void) {
    extern int g; int g(void);
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_listed_object_and_function(void) {
    int g = 1, g(void);
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_typedef_then_function(void) {
    typedef int g; int g(void);
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_typedef_then_object(void) {
    typedef int g; int g = 1;
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_enumerator_then_function(void) {
    enum { g }; int g(void);
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_function_then_enumerator(void) {
    int g(void); enum { g };
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_object_then_enumerator(void) {
    int g; enum { g };
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_enumerator_then_object(void) {
    enum { g }; int g;
}

[[cccc::test(error = "extern declaration of 'only_object' follows declaration with no linkage")]]
void test_local_then_extern(void) {
    int only_object = 1; extern int only_object;
}

[[cccc::test(error = "declaration of 'only_object' with no linkage follows extern declaration")]]
void test_extern_then_local(void) {
    extern int only_object; int only_object = 1;
}

[[cccc::test(error = "'file_object' redeclared as a different kind of symbol")]]
void test_function_over_file_object(void) {
    int file_object(void);
}

[[cccc::test(error = "'file_function' redeclared as a different kind of symbol")]]
void test_object_over_file_function(void) {
    extern int file_function;
}

[[cccc::test(error = "'file_object' redeclared as a different kind of symbol")]]
void test_function_over_hidden_file_object(void) {
    int file_object = 2; { extern int file_object(void); }
}

[[cccc::test(error = "'g' redeclared as a different kind of symbol")]]
void test_nested_definition_over_local(void) {
    int g = 1; int g(void) { return 0; }
}

[[cccc::test(error = "redefinition of parameter 'a'")]]
void test_duplicate_prototype_parameter(void) {
    int g(int a, int a);
}

[[cccc::test(error = "redefinition of 'a'")]]
void test_local_over_parameter(void) {
    int inner(int a) {
        int a = 1;
        return a;
    }
}

[[cccc::test(error = "'a' redeclared as a different kind of symbol")]]
void test_function_over_parameter(void) {
    int inner(int a) {
        int a(void);
        return 0;
    }
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_register_function(void) {
    register int g(void);
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_register_function_in_list(void) {
    register int v, g(void);
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_register_nested_definition(void) {
    register int g(void) { return 0; }
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_thread_local_function(void) {
    _Thread_local int g(void);
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_thread_local_function_in_list(void) {
    extern _Thread_local int v, g(void);
}

[[cccc::test(error = "invalid storage class for function 'g'")]]
void test_thread_local_nested_definition(void) {
    _Thread_local int g(void) { return 0; }
}

#pragma cccc suite end
