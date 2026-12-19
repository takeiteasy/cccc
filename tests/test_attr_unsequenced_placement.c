// CCCC_FLAGS: -Wall
// CCCC_NATIVE_SKIP: compile diagnostics only
// CCCC_EXPECT_STDERR: 'unsequenced' attribute ignored: write it after
// CCCC_EXPECT_STDERR: 'reproducible' attribute ignored: write it after
// CCCC_EXPECT_STDERR: test_attr_unsequenced_placement.c:18:
// CCCC_REJECT_STDERR: test_attr_unsequenced_placement.c:1[2-6]:
[[unsequenced]] int       prefixed(int);
int [[reproducible]]      on_type(int);

typedef int fn_type(int);

int                  good(int) [[unsequenced]];
int (*good_ptr)(int) [[reproducible]];
int                  gnu_ns(int) [[gnu::unsequenced]];
int                  gnu_attr(int) __attribute__((reproducible));
__attribute__((unsequenced)) int gnu_leading(int);

int variable [[unsequenced]];

int main(void) {
    return 42;
}
