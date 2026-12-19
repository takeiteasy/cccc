// A #define in a comptime block ends with the block.
#include <cccc/reflection.h>
#pragma cccc comptime begin
#define CT_ONLY 40
#pragma cccc comptime end

#ifdef CT_ONLY
#error CT_ONLY leaked out of the block
#endif

int main(void) { return 42; }
