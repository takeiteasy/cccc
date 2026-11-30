// A plain #include of a file using [[cccc::comptime]] routing builds and runs.
#include "fixtures/comptime_routed_lib.c"
int main(void) {
    return helper();
}
