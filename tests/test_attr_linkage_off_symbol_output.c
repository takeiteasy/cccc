// A symbol attribute on a typedef reaches no variable of that type, and typeof
// does not copy one from a declaration.
// CCCC_FLAGS: --emit=expanded
// CCCC_REJECT_STDOUT: __attribute__\(\([a-z]+\)\) (extern )?(W|T|U) 
// CCCC_REJECT_STDOUT: __attribute__\(\(weak\)\) (extern )?int copy
// CCCC_EXPECT_STDOUT: __attribute__\(\(weak\)\) int own
typedef int W __attribute__((weak));
typedef int T __attribute__((used));
typedef __attribute__((used)) int U;
W from_weak = 1;
T from_suffix;
U from_prefix;

__attribute__((weak)) int own = 1;
__typeof__(own)           copy = 2;

int main(void) {
    return from_weak + from_suffix + from_prefix + own + copy;
}
