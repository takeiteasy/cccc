// CCCC_FLAGS: -DFROM_CLI=1
#include <limits.h>
// The host compiler evaluates the conditionals of an emit block.
#pragma cccc emit begin
#ifdef _WIN32
#include <windows.h>
#elif defined(FROM_CLI)
#define answer 7
#ifndef NOWHERE
#include <float.h>
#endif
#else
#error the guard was not evaluated
#endif
#ifdef NOWHERE
#include <limits.h>
#endif
#pragma cccc emit end

int answer = 42;

int main(void) {
    return INT_MAX > 0 ? answer : 1;
}
