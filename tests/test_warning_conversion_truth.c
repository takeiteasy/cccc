// CCCC_FLAGS: -Wconversion
// CCCC_REJECT_STDERR: warning:
// A comparison is 0 or 1, and both arms of these conditionals fit.

#define MIN(a, b) ((a) < (b) ? (a) : (b))

bool less(int x, int y) { return x < y; }
char both(int x, int y) { return x && !y; }

int main(int argc, char **argv) {
    (void)argv;
    short         s = argc == 1;
    unsigned char u = argc > 1 ? 200 : 3;
    char          c = (s = 1, argc != 1);
    char          m = MIN(3, 1000);
    return less(1, 2) && both(1, 0) && s == 1 && u == 3 && c == 0 && m == 3 ? 42 : 1;
}
