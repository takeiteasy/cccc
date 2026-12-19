// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_builtin_error_at_comptime_line\.c:15:
// CCCC_EXPECT_STDERR: error: MakeFuncCall: argument 2 is NULL
// CCCC_EXPECT_STDERR: in expansion of macro 'probe' at .*test_builtin_error_at_comptime_line\.c:19
// A builtin's error points at the comptime line that called it, and the note
// names the call that started the comptime run.
#pragma cccc comptime include <cccc/reflection.h>
int callee(int, int);

[[cccc::comptime]]
Node *probe(void) {
    Node *args[2] = {MakeIntLiteral(1), NULL};
    int   unrelated = 0;
    (void)unrelated;
    return MakeFuncCall(MakeVarRef("callee"), args, 2);
}

int main(void) {
    return probe();
}
