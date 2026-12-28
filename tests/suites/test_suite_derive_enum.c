// @to_string and @from_string of <cccc/derive/enum.h>, and their helpers.
#include <stdio.h>
#include <string.h>

#include <cccc/derive.h>
#include <cccc/testing.h>

@to_string
@from_string
typedef enum { RED, GREEN = 5, LIME = 5, BLUE = -3 } Color;

@to_string
@from_string
enum Low : long long {
    LOWEST = -9223372036854775807LL - 1,
    ZERO   = 0,
    TOP    = 9223372036854775807LL
};

@to_string
@from_string
typedef enum : unsigned long long {
    ONE     = 1,
    HIGHEST = 18446744073709551615ULL
} High;

@to_string
@from_string
typedef enum : unsigned char { SMALL = 255 } Byte;

@test void names(void) {
    AssertStrEq(Color_to_string(RED), "RED");
    AssertStrEq(Color_to_string(BLUE), "BLUE");
    AssertStrEq(Color_to_string(LIME), "GREEN");
    AssertTrue(!Color_to_string((Color)77));
    AssertStrEq(Low_to_string(LOWEST), "LOWEST");
    AssertStrEq(Low_to_string(TOP), "TOP");
    AssertStrEq(High_to_string(HIGHEST), "HIGHEST");
    AssertTrue(!High_to_string((High)2));
    AssertStrEq(Byte_to_string(SMALL), "SMALL");
}

@test void values(void) {
    Color c = RED;
    AssertEq(Color_from_string("LIME", &c), 0);
    AssertEq(c, LIME);
    AssertEq(Color_from_string("BLUE", &c), 0);
    AssertEq(c, BLUE);
    AssertEq(Color_from_string("blue", &c), 1);
    AssertEq(Color_from_string("", &c), 1);
    AssertEq(c, BLUE);
    enum Low low;
    AssertTrue(!Low_from_string("LOWEST", &low) && low == LOWEST);
    AssertTrue(!Low_from_string("TOP", &low) && low == TOP);
    High high;
    AssertTrue(!High_from_string("HIGHEST", &high) && high == HIGHEST);
    Byte byte;
    AssertTrue(!Byte_from_string("SMALL", &byte) && byte == SMALL);
}

// The helpers in a function of one's own.
@comptime void make_lookup(void) {
    Type *type = GetType("Color"), *string = MakePointer(MakeConst(GetType("char")));
    Obj  *name = MakeFunction("name_of", string);
    FnAddParam(name, "value", type);
    PublishNode(name);
    WithFn(name) { FnSetBody(name, EnumToString(type, MakeParamRef(name, "value"))); }
    Obj *find = MakeFunction("find", GetType("int"));
    FnAddParam(find, "text", string);
    FnAddParam(find, "out", MakePointer(GetType("int")));
    PublishNode(find);
    WithFn(find) {
        FnSetBody(find, EnumFromString(type, MakeParamRef(find, "text"),
                                       MakeParamRef(find, "out")));
    }
}
make_lookup();

@test void helpers(void) {
    int value = 0;
    AssertStrEq(name_of(GREEN), "GREEN");
    AssertEq(find("BLUE", &value), 0);
    AssertEq(value, -3);
    AssertEq(find("PINK", &value), 1);
}

@dump
typedef struct {
    enum Low low;
    High     high, other;
    Color    color;
} All;

@test void dumped(void) {
    All   a         = {LOWEST, HIGHEST, (High)18446744073709551614ULL, (Color)-9};
    char  text[128] = {0};
    FILE *f         = tmpfile();
    a.dump(f);
    rewind(f);
    fread(text, 1, sizeof text - 1, f);
    fclose(f);
    AssertStrEq(text, "All { low = LOWEST, high = HIGHEST, "
                      "other = 18446744073709551614, color = -9 }");
}
