// CCCC_FLAGS: build
// [[cccc::build]] on a struct declaration is attribute-stripped: the struct
// is compiled and accessible in build mode.

#include <cccc/building.h>
[[cccc::build]] struct BuildConfig {
    int jobs;
    int verbose;
};

int main(void) {
    struct BuildConfig cfg = {.jobs = 20, .verbose = 22};
    return cfg.jobs + cfg.verbose == 42 ? 42 : 1;
}
