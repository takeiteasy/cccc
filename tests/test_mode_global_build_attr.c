// CCCC_FLAGS: build
// [[cccc::build]] on a global variable is attribute-stripped: the global is
// compiled and accessible in build mode.

#include <cccc/building.h>
[[cccc::build]]
int build_counter = 10;

int main(void) {
    build_counter += 32;
    return build_counter == 42 ? 42 : 1;
}
