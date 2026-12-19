// CCCC_FLAGS: -Wattributes
// CCCC_EXPECT_STDERR: symbol attribute ignored on a typedef
// CCCC_EXPECT_STDERR: 'visibility' ignored on a type
// CCCC_EXPECT_STDERR: symbol attribute ignored on a member
// CCCC_EXPECT_STDERR: symbol attribute ignored on a pointer
typedef int W __attribute__((weak));

struct __attribute__((visibility("hidden"))) V {
    int a __attribute__((used));
} v;

int *__attribute__((used)) p;
int *const __attribute__((used)) q = 0;

int main(void) {
    return 42;
}
