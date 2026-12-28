// CCCC_VM_SKIP: _BitInt wider than 128 bits runs only natively
// A bit-field much narrower than its _BitInt type makes a union smaller than
// the type; stores stay inside it.
union Narrow {
    _BitInt(200) f : 9;
    char c;
};

struct {
    union Narrow u;
    unsigned char guard;
} g = {{.f = -3}, 0x5a};

int main(void) {
    if (sizeof(union Narrow) >= sizeof(_BitInt(200)))
        return 1;
    g.u.f *= 4;
    g.u.f++;
    return (int)g.u.f == -11 && g.guard == 0x5a ? 42 : 2;
}
