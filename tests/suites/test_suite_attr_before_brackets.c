// CCCC_FLAGS: --testing
// Suite: attributes between a declarator's name and its `[` or `(`, and between
// two array dimensions.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>

[[cccc::comptime(attribute("tag"))]]
void tag_attr(AttrTarget *target, Node *n) {
    if (AttrTargetKind(target) != ATTR_TARGET_PARAM &&
        TypeKind(AttrTargetType(target)) != TK_ARRAY)
        MacroErrorAt(0, "the target should be the array");
}

static int global_array [[maybe_unused]] [2] = {40, 2};
typedef char aligned_text [[gnu::aligned(16)]] [4];

struct WithArray {
    char c;
    int  m [[gnu::aligned(16)]] [2];
};

int answer [[nodiscard]] (int x) {
    return x;
}

static int first(int p [[maybe_unused]] [2]) {
    return p[0];
}

static int cleaned;
static void clean(int (*p)[1]) {
    cleaned = (*p)[0];
}

// The argument names a later parameter.
static int second(int p @tag(n) [], int n) {
    return p[n - 1];
}

[[cccc::test(return = 42)]]
int test_declarations(void) {
    int a [[maybe_unused]] [3] = {1, 2, 3};
    int m [[maybe_unused]] [2][2] = {{4}, {5}};
    int n = 3;
    int v [[maybe_unused]] [n];
    v[2] = 6;
    if (a[2] != 3 || m[1][0] != 5 || v[2] != 6)
        return 1;
    return first(global_array) + global_array[1] - answer(0);
}

[[cccc::test(return = 42)]]
int test_alignment(void) {
    char a [[gnu::aligned(64)]] [3], b[3];
    if ((unsigned long)&a % 64 || _Alignof(a) != 64 || _Alignof(b) == 64)
        return 1;
    if (__builtin_offsetof(struct WithArray, m) != 16)
        return 2;
    return _Alignof(aligned_text) == 16 ? 42 : 3;
}

[[cccc::test(return = 42)]]
int test_cleanup(void) {
    {
        int a [[gnu::cleanup(clean)]] [1] = {42};
    }
    return cleaned;
}

[[cccc::test(return = 42)]]
int test_custom_attribute(void) {
    int a @tag(1) [2] = {40, 2};
    int b[2] @tag(2) [3] = {{1}};
    return a[0] + second(a, 2) + b[0][0] - 1;
}

[[cccc::test(return = 42)]]
int test_between_dimensions(void) {
    int a[2] [[gnu::unused]] [3] = {{1}, {42}};
    return sizeof a == 6 * sizeof(int) ? a[1][0] : 1;
}
