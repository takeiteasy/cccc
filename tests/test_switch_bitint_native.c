// CCCC_VM_SKIP: _BitInt over 128 bits is native only
// A switch on a _BitInt wider than 128 bits.
static int pick(_BitInt(200) v) {
    switch (v) {
        case 3: return 1;
        case -8 ... -5: return 2;
        case 0xFFFFFFFFFFFFFFFFull: return 3;
        default: return 4;
    }
}

static int ranges(_BitInt(200) v) {
    switch (v) {
        case 5 ... (__int128)1 << 100: return 1;
        case (__int128)-1 << 90 ... 0: return 2;
        default: return 3;
    }
}

static int pick_unsigned(unsigned _BitInt(200) v) {
    switch (v) {
        case 0: return 1;
        case (__int128)1 << 100: return 2;
        case -1: return 3;
        case (unsigned __int128)-1: return 4;
        default: return 5;
    }
}

int main(void) {
    _BitInt(200) big = (_BitInt(200))1 << 150;
    if (pick(3) != 1 || pick(-5) != 2 || pick(-8) != 2 || pick(-9) != 4)
        return 1;
    if (pick(0xFFFFFFFFFFFFFFFFull) != 3 || pick(big + 3) != 4)
        return 2;
    _BitInt(200) high = (_BitInt(200))1 << 100;
    if (ranges(5) != 1 || ranges(high) != 1 || ranges(high + 1) != 3 ||
        ranges(4) != 3 || ranges(-(high >> 10)) != 2 || ranges(-high) != 3)
        return 3;
    if (pick_unsigned(0) != 1 || pick_unsigned(high) != 2 || pick_unsigned(-1) != 3 ||
        pick_unsigned((unsigned __int128)-1) != 4 || pick_unsigned(7) != 5)
        return 4;
    return 42;
}
