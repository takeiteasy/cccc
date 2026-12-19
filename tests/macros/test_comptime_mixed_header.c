// One #include delivers a runtime function and a comptime one.
#pragma cccc comptime include <cccc/reflection.h>
#include "comptime_mixed_header.h"
#include <cccc/reflection.h>

[[cccc::comptime]] Node *two(void) { return mixed_two(); }

#ifdef MIXED_CT
#error MIXED_CT leaked out of the header's comptime block
#endif

int main(void) { return mixed_runtime() + two(); }
