// CCCC_FLAGS: -Wall
// CCCC_REJECT_STDERR: :(6|7): .*
// CCCC_EXPECT_STDERR: discards 'const'
// The literals of a conditional are arrays of plain char.
static void note(char *text) { (void)text; }
static void both(int c) { note(c ? "kept" : "bad"); }
static void nested(int c) { note(c ? "a" : (c > 1 ? "b" : 0)); }
static void really_const(int c, const char *k) { note(c ? k : "b"); }

int main(int argc, char **argv) {
    (void)argv;
    both(argc);
    nested(argc);
    really_const(argc, "k");
    return _Generic(argc ? "a" : "b", char *: 42, default: 1);
}
