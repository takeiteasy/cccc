// What C gives for integer operations, with signed overflow wrapping. The
// harnesses compare the compiler's constant folding with it.
#pragma once
// A slow proof runs in SHARDS parts, each with the cases SHARD picks.
#ifndef SHARDS
#define SHARDS 1
#define SHARD  0
#endif
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

long long nondet_ll(void);
int       nondet_int(void);
bool      nondet_bool(void);

// `v` converted to an integer type of 1 to 64 bits.
static long long ref_convert(int bits, bool is_unsigned, long long v) {
    if (bits == 64)
        return v;
    uint64_t range = 1ULL << bits, low = (uint64_t)v & (range - 1);
    return (long long)(!is_unsigned && low >= range / 2 ? low - range : low);
}

typedef enum {
    REF_ADD,
    REF_SUB,
    REF_AND,
    REF_OR,
    REF_XOR,
    REF_SHL,
    REF_SHR,
    REF_EQ,
    REF_NE,
    REF_LT,
    REF_LE,
    REF_MUL,
    REF_DIV,
    REF_MOD,
} RefOp;

// `a op b` in the type of the operands, which hold values of it. A shift count
// is below the width and a divisor is not 0.
static long long ref_binary(RefOp op, int bits, bool is_unsigned, long long a,
                            long long b) {
    uint64_t  ua = (uint64_t)a, ub = (uint64_t)b;
    bool      below = is_unsigned ? ua < ub : a < b;
    long long r;
    switch (op) {
        case REF_ADD:
            r = (long long)(ua + ub);
            break;
        case REF_SUB:
            r = (long long)(ua - ub);
            break;
        case REF_AND:
            r = (long long)(ua & ub);
            break;
        case REF_OR:
            r = (long long)(ua | ub);
            break;
        case REF_XOR:
            r = (long long)(ua ^ ub);
            break;
        case REF_SHL:
            r = (long long)(ua << b);
            break;
        case REF_SHR:
            r = (long long)(ua >> b);
            if (!is_unsigned && a < 0 && b > 0)
                r = (long long)((uint64_t)r | ~(~0ULL >> b));
            break;
        case REF_EQ:
            return a == b;
        case REF_NE:
            return a != b;
        case REF_LT:
            return below;
        case REF_LE:
            return below || a == b;
        case REF_MUL:
            r = (long long)(ua * ub);
            break;
        case REF_DIV:
            r = is_unsigned ? (long long)(ua / ub)
                : b == -1   ? (long long)(0 - ua)
                            : a / b;
            break;
        case REF_MOD:
            r = is_unsigned ? (long long)(ua % ub) : b == -1 ? 0 : a % b;
            break;
    }
    return ref_convert(bits, is_unsigned, r);
}
