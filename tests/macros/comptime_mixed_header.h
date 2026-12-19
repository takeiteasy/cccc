#ifndef COMPTIME_MIXED_HEADER_H
#define COMPTIME_MIXED_HEADER_H
static int mixed_runtime(void) { return 40; }

#pragma cccc comptime begin
#include <cccc/reflection.h>
#define MIXED_CT 2
typedef int MixedCtx;
static Node *mixed_two(void) { return MakeIntLiteral(MIXED_CT); }
#pragma cccc comptime end
#endif
