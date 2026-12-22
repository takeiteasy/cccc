// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --plugin=checked
// CCCC_EXPECT_STDERR: CHECKED BOUNDS VIOLATION
// The plugin includes the header, so the file does not.

static int past_end(int *p @array @count(3)) {
    return p[3];
}

int main(void) {
    int v[4] = {0};
    return past_end(v);
}
