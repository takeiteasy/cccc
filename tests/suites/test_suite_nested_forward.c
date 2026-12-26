// CCCC_FLAGS: --testing
// Suite: `auto` declares a nested function ahead of its definition.

#include <cccc/testing.h>

static int same_name(int x) {
    return x - 1000;
}

[[cccc::test(return = 42)]]
int test_mutual_recursion(void) {
    int      yes = 42;
    auto int is_odd(int);
    int is_even(int n) {
        return n == 0 ? yes : is_odd(n - 1);
    }
    int is_odd(int n) {
        return n == 0 ? 0 : is_even(n - 1);
    }
    return is_even(10);
}

[[cccc::test(return = 42)]]
int test_hides_file_scope_function(void) {
    int inner;
    {
        auto int same_name(int);
        inner = same_name(42);
        int same_name(int x) {
            return x;
        }
    }
    return same_name(1000) == 0 ? inner : 1;
}

[[cccc::test(return = 42)]]
int test_two_declarators(void) {
    auto int first(int), second(int);
    int first(int x) {
        return second(x) + 1;
    }
    int second(int x) {
        return x * 2;
    }
    return first(20) + 1;
}

[[cccc::test(return = 42)]]
int test_called_in_a_loop(void) {
    int sum = 0;
    for (int i = 0; i < 4; i++) {
        auto int add(int);
        sum += add(i);
        int add(int x) {
            return x + i;
        }
    }
    return sum + 30;
}

[[cccc::test(return = 42)]]
int test_called_from_a_deeper_function(void) {
    int      base = 40;
    auto int last(int);
    int middle(void) {
        int inner(void) {
            return last(1);
        }
        return inner() + 1;
    }
    int last(int x) {
        return base + x;
    }
    return middle();
}

[[cccc::test(return = 42)]]
int test_definition_with_auto(void) {
    auto int get(int x) {
        return x;
    }
    return get(42);
}
