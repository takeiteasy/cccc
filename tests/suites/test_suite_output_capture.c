// CCCC_FLAGS: --testing
// Consolidated suite: per-test stdout/stderr capture. A test with an
//   expect_stdout/expect_stderr pattern has its std fds redirected for the
//   span of the test; this covers the way that redirection used to deadlock
//   the runner.

#include <cccc/testing.h>
#include <stdio.h>

// More output than a pipe buffer holds. Nothing drains the capture until the
// body returns, so a pipe blocked the test in write() once it passed 64 KiB.
[[cccc::test(return = 42, expect_stdout = "overflow-tail-marker")]]
int test_capture_survives_overflow(void) {
    for (int i = 0; i < 200000; i++)
        putchar('x');
    printf("\noverflow-tail-marker\n");
    fflush(stdout);
    return 42;
}
