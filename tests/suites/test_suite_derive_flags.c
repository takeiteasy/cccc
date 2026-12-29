// @bitflags, and flags in generated text and JSON.
#include <cccc/derive.h>
#include <cccc/testing.h>

@bitflags
typedef enum { NONE = 0, R = 1, W = 2, X = 4, RW = R | W, ALL = 7, READ = 1 } Perm;

@bitflags
enum Small : unsigned char { S1 = 1, S8 = 128 };

@bitflags
enum Wide : unsigned long long { LOWEST = 1, TOP = 1ull << 63, ENDS = LOWEST | TOP };

@test void functions(void) {
    Perm p = Perm_set(NONE, R);
    AssertEq(p, R);
    p = Perm_toggle(p, X);
    AssertTrue(p == (R | X) && Perm_has(p, X) && !Perm_has(p, RW));
    AssertTrue(Perm_has(p, NONE) && !Perm_has(NONE, R) && Perm_has(ALL, RW));
    p = Perm_clear(p, RW);
    AssertTrue(p == X && Perm_toggle(p, X) == NONE);
    AssertEq(Small_clear((enum Small)(S1 | S8), S1), S8);
    AssertTrue(Wide_has(ENDS, TOP) && Wide_clear(ENDS, TOP) == LOWEST);
    _Static_assert(_Generic(Perm_set, Perm (*)(Perm, Perm): 1));
}

#define FORMAT(type, value, text)                                              \
    do {                                                                       \
        char b[64];                                                            \
        AssertEq(type##_format(value, b, sizeof b), strlen(text));             \
        AssertStrEq(b, text);                                                  \
    } while (0)

@test void format(void) {
    FORMAT(Perm, NONE, "NONE");
    FORMAT(Perm, R, "R");
    FORMAT(Perm, R | X, "R|X");
    FORMAT(Perm, R | W, "RW");
    FORMAT(Perm, R | W | X, "ALL");
    FORMAT(Perm, (Perm)(R | W | 0x40), "RW|0x40");
    FORMAT(Perm, (Perm)0x40, "0x40");
    FORMAT(Small, (enum Small)0, "0");
    FORMAT(Small, (enum Small)(S8 | S1), "S1|S8");
    FORMAT(Wide, TOP, "TOP");
    FORMAT(Wide, ENDS, "ENDS");
    char b[4] = "xyz";
    AssertEq(Perm_format((Perm)(R | X), NULL, 0), 3);
    AssertEq(Perm_format((Perm)(RW | 64), b, 4), 7);
    AssertStrEq(b, "RW|");
}

@json
@text
@dump
typedef struct {
    Perm       perm;
    enum Wide  wide;
    Perm       bits : 3;
    Perm       list[2];
    const Perm fixed;
} File;

@test void every_value_survives(void) {
    for (int v = 0; v < 16; v++) {
        File f = {(Perm)v, v & 1 ? ENDS : TOP, (Perm)(v & 7), {X, (Perm)v}, W}, g;
        char b[300];
        f.to_json(b, sizeof b);
        AssertEq(File.from_json(b, &g), 0);
        AssertTrue(!memcmp(&f, &g, sizeof f));
        f.to_string(b, sizeof b);
        AssertEq(File.from_string(b, &g), 0);
        AssertTrue(!memcmp(&f, &g, sizeof f));
    }
}

@test void written_as(void) {
    File f = {(Perm)(R | X), (enum Wide)0, NONE, {RW, (Perm)65}, W};
    char b[300];
    f.to_json(b, sizeof b);
    AssertStrEq(b, "{\"perm\":\"R|X\",\"wide\":0,\"bits\":\"NONE\","
                   "\"list\":[\"RW\",65],\"fixed\":\"W\"}");
    f.to_string(b, sizeof b);
    AssertStrEq(b, "File { perm = R|X, wide = 0, bits = NONE, "
                   "list = { RW, 65 }, fixed = W }");
    f.bits = X; // the highest bit it has
    f.to_json(b, sizeof b);
    AssertNotNull(strstr(b, "\"bits\":\"X\""));
    f.bits = ALL;
    f.to_string(b, sizeof b);
    AssertNotNull(strstr(b, "bits = ALL"));
}

@json
@text
typedef struct {
    Perm p;
    Perm low : 2;
} Two;

@test void read_from(void) {
    Two t;
#define JSON(p) Two.from_json("{\"low\":0,\"p\":" p "}", &t)
    AssertTrue(!JSON("\"X|R\"") && t.p == (R | X));
    AssertTrue(!JSON("\" W | READ \"") && t.p == RW);
    AssertTrue(!JSON("\"RW|W|NONE\"") && t.p == RW);
    AssertTrue(!JSON("\"\\u0052|W\"") && t.p == RW);
    AssertTrue(!JSON("70") && t.p == (Perm)70);
    AssertTrue(!Two.from_json("{\"low\":\"W|R\",\"p\":0}", &t));
    AssertEq(t.low, RW);
    AssertEq(JSON("\"R|Q\""), 17);
    AssertEq(JSON("\"\""), 15);
    AssertEq(JSON("\"R|\""), 17);
    AssertEq(JSON("\"|R\""), 15);
    AssertEq(JSON("\"R W\""), 15);
    AssertEq(JSON("\"R"), 17);
    AssertEq(Two.from_json("{\"low\":\"W|X\",\"p\":0}", &t), 8);

#define TEXT(p) Two.from_string("{low = 0, p = " p "}", &t)
    AssertTrue(!TEXT("X | R") && t.p == (R | X));
    AssertTrue(!TEXT("RW|X ") && t.p == ALL);
    AssertEq(TEXT("R|Q"), 17);
    AssertEq(TEXT("R|"), 17);
    AssertEq(TEXT("R W"), 17);
}
