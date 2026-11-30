// CCCC_EXPECT_STDERR: unknown attribute '(cccc::)?no_such_handler' ignored \[-Wunknown-attributes\]
// CCCC_REJECT_STDERR: -Wattributes
// An unknown [[cccc::name]] with no handler is dropped with a default warning;
// the
// __attribute__ spelling is only reported under -Wattributes.
struct P {
    int x [[cccc::no_such_handler]];
    int y [[cccc::no_such_handler]];
};

int main(void) {
    struct P p = {40, 2};
    return p.x + p.y;
}
