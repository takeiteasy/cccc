// CCCC_FLAGS: --testing

// Comptime code has its own thread-locals: they start from their initializers,
// keep their values between comptime calls and never touch the program's copy.
// TODO(#229): a comptime thread's own copy is untested until comptime threads
// can return.

_Thread_local int tl_n = 40;
_Thread_local int tl_bumps;

[[cccc::comptime]]
Node *tl_read(void) {
    return MakeIntLiteral(tl_n + 2);
}

[[cccc::comptime]]
Node *tl_bump(void) {
    tl_bumps++;
    return MakeIntLiteral(tl_bumps);
}

[[cccc::test]]
void test_comptime_reads_thread_local(void) {
    AssertEq(tl_read(), 42);
}

[[cccc::test]]
void test_comptime_thread_local_keeps_its_value(void) {
    int first  = tl_bump();
    int second = tl_bump();
    AssertEq(first, 1);
    AssertEq(second, 2);
    AssertEq(tl_bumps, 0);
    AssertEq(tl_n, 40);
}
