// CCCC_FLAGS: --testing
// Consolidated suite: one declaration naming both functions and objects.

#pragma cccc suite begin "mixed_declarators"

static int seven(void) {
    return 7;
}

int mixed_target(void);
int mixed_before(void), mixed_global_a = 1;
int mixed_global_b = 2, mixed_after(void);

typedef int Nullary(void);
Nullary mixed_typedef_fn, *mixed_typedef_ptr = mixed_typedef_fn;

int mixed_target(void) {
    return 3;
}
int mixed_before(void) {
    return 4;
}
int mixed_after(void) {
    return 5;
}
int mixed_typedef_fn(void) {
    return 6;
}

[[cccc::test]]
void test_file_scope_lists(void) {
    AssertEq(mixed_before() + mixed_global_a, 5);
    AssertEq(mixed_after() + mixed_global_b, 7);
    AssertEq(mixed_typedef_ptr(), 6);
}

[[cccc::test]]
void test_block_function_first(void) {
    int mixed_target(void), v = 10, w = mixed_target();
    AssertEq(v + w, 13);
}

[[cccc::test]]
void test_block_object_first(void) {
    int v = 10, mixed_target(void), w = mixed_target();
    AssertEq(v + w, 13);
}

[[cccc::test]]
void test_block_extern_list(void) {
    extern int mixed_global_a, mixed_target(void);
    extern int mixed_before(void), mixed_global_b;
    AssertEq(mixed_global_a + mixed_target(), 4);
    AssertEq(mixed_before() + mixed_global_b, 6);
}

[[cccc::test]]
void test_after_label(void) {
    int total = 0;
here:
    int v = 1, mixed_target(void);
    total += v + mixed_target();
    AssertEq(total, 4);
}

[[cccc::test]]
void test_for_init(void) {
    int total = 0;
    for (int mixed_target(void);;) {
        total += mixed_target();
        break;
    }
    for (int v = 1, mixed_target(void);;) {
        total += v + mixed_target();
        break;
    }
    for (extern int mixed_before(void), mixed_global_a;;) {
        total += mixed_before() + mixed_global_a;
        break;
    }
    AssertEq(total, 12);
}

[[cccc::test]]
void test_function_pointers_stay_objects(void) {
    int (*first)(void) = seven, second(void), (*third)(void) = seven;
    AssertEq(first() + third(), 14);
}

int second(void) {
    return 0;
}

// Nested parentheses parse in linear time.
int ((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((deep_var)))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))) = 5;
int (((*deep_fp)))(int);
int deep_inc(int v) {
    return v + 1;
}

[[cccc::test]]
void test_deeply_parenthesised_declarator(void) {
    AssertEq(deep_var, 5);
    deep_fp = deep_inc;
    AssertEq(deep_fp(1), 2);
    int (((*local_fp)))(int) = deep_inc;
    AssertEq(local_fp(2), 3);
    AssertEq(sizeof(int ((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((*))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))))), sizeof(int *));
}

#pragma cccc suite end
