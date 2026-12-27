// A switch on more than 64 bits compares the whole value with each label.
typedef __int128 i128;
typedef unsigned __int128 u128;
#define BIT70 ((i128)1 << 70)

static int calls;
static i128 once(i128 v) { calls++; return v; }

static int pick(i128 v) {
    int seen = 0;
    switch (once(v)) {
        case BIT70: seen += 1; // falls through
        case 0: seen += 2; break;
        case -1: return 100;
        case 5 ... 9:
        case 12: seen += 20; break;
        case -BIT70 - 4 ... -BIT70: return 200;
        case 0xFFFFFFFFFFFFFFFFull: return 300;
        default: seen = 7;
    }
    return seen;
}

static int pick_unsigned(u128 v) {
    switch (v) {
        case -1: return 1;
        case 0xFFFFFFFFFFFFFFFFull: return 2;
        default: return 3;
    }
}

static int pick_bitint(_BitInt(100) v) {
    switch (v) {
        case (_BitInt(100))1 << 70: return 1;
        case -3: return 2;
    }
    return 3;
}

static int nested(i128 v, i128 w) {
    int n = 0;
    for (int i = 0; i < 3; i++) {
        switch (v) {
            case 1:
                switch (w) {
                    case 1: n += 10; continue;
                    case BIT70: goto out;
                }
                n += 1;
                break;
            default: n += 100;
        }
    }
out:
    return n;
}

int main(void) {
    if (pick(BIT70) != 3 || pick(0) != 2 || pick(-1) != 100 || pick(5) != 20 ||
        pick(9) != 20 || pick(12) != 20 || pick(10) != 7)
        return 1;
    if (pick(-BIT70) != 200 || pick(-BIT70 - 4) != 200 || pick(-BIT70 + 1) != 7 ||
        pick(0xFFFFFFFFFFFFFFFFull) != 300 || pick(BIT70 + 5) != 7 || calls != 12)
        return 2;
    if (pick_unsigned(-1) != 1 || pick_unsigned(0xFFFFFFFFFFFFFFFFull) != 2 ||
        pick_unsigned(1) != 3)
        return 3;
    if (pick_bitint((_BitInt(100))1 << 70) != 1 || pick_bitint(-3) != 2 || pick_bitint(0) != 3)
        return 4;
    if (nested(1, 1) != 30 || nested(1, 2) != 3 || nested(2, 1) != 300 ||
        nested(1, BIT70) != 0)
        return 5;
    return 42;
}
