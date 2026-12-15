// CCCC_FLAGS: --build -c
// CCCC_EXPECT_STDERR: cannot be combined
//
// --build cannot be combined with VM/output options like -c.

int main(int argc, char **argv) {
    Builder *ctx = BuildNew(argc, argv);
    return BuildAll(ctx);
}
