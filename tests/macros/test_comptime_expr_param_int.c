// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: parameter 2 \('n'\) of comptime function 'K' is not 'Node \*'
// A comptime call in a case label passes its arguments as Node *.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *K(Node *a, int n) {
    return MakeIntLiteral(7);
}

int main(void) {
    switch (7) {
        case K(0, 1):
            return 42;
    }
    return 1;
}
