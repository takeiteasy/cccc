// A macro used in a comptime function body keeps its expansion note.
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: undefined variable 'undeclared_c'
// CCCC_EXPECT_STDERR: note: expanded from macro 'BAD' at .*test_comptime_error_macro_note\.c:6

#define BAD undeclared_c

[[cccc::comptime]] Node *f(void) {
    int x = BAD;
    return MakeIntLiteral(x);
}

int main(void) { return f(); }
