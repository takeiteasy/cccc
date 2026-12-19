// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --comptime-allow=exec
// CCCC_EXPECT_STDERR: --comptime-allow: unknown class 'exec' \(valid: fs, process, dlopen, thread, all\)
int main(void) {
    return 42;
}
