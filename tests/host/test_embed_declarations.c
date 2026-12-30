// Reading a program's declarations through the public header.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cccc.h"

static int             failures;
static VirtualMachine *vm;

#define CHECK(c)                                                 \
    do {                                                         \
        if (!(c)) {                                              \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
            failures++;                                          \
        }                                                        \
    } while (0)

static CcDeclaration found;

static bool find(CcDeclarationKind kind, const char *name) {
    int n = cc_declaration_count(vm), hits = 0;
    for (int i = 0; i < n; i++) {
        CcDeclaration d;
        if (!cc_get_declaration(vm, i, &d))
            return false;
        if (d.kind == kind && !strcmp(d.name, name)) {
            found = d;
            hits++;
        }
    }
    return hits == 1;
}

static CcTypeInfo info(const CcType *type) {
    CcTypeInfo i = {0};
    cc_get_type(vm, type, &i);
    return i;
}

static CcMember member(const CcType *type, int index) {
    CcMember m = {0};
    CHECK(cc_get_member(vm, type, index, &m));
    return m;
}

static const char *source =
    "#include <stdint.h>\n"
    "typedef struct Node Node;\n"
    "struct Node { int x; unsigned a : 3, b : 5; struct { float f; };\n"
    "    char name[8]; Node *next; };\n"
    "union U { int i; double d; };\n"
    "typedef struct { short s; } Untagged;\n"
    "struct Opaque;\n"
    "typedef int (*Compare)(const void *, const void *);\n"
    "enum Color { RED, GREEN = 5 };\n"
    "enum : uint8_t { SMALL = 200 };\n"
    "extern int counter;\n"
    "int plain(Node *n, const char *s, char *t, uint8_t u, Compare c);\n"
    "int variadic(const char *f, ...);\n"
    "Node by_value(Untagged u);\n"
    "enum Color color(struct Opaque *o);\n"
    "int renamed(void) __asm__(\"other_name\");\n"
    "static inline int body(void) { return 1; }\n"
    "#define NUMBER 42\n"
    "#define NEGATIVE (-1)\n"
    "#define FLAGS (1u << 31 | NUMBER)\n"
    "#define WIDE 0xFFFFFFFFFFFFFFFFull\n"
    "#define RATIO 1.1f\n"
    "#define TEXT \"one\" \" two\"\n"
    "#define CAST ((uint8_t)300)\n"
    "#define SIZE sizeof(int)\n"
    "#define COLOR GREEN\n"
    "#define EMPTY\n"
    "#define CALL plain(0, 0, 0, 0, 0)\n"
    "#define VALUE counter\n"
    "#define UNKNOWN not_declared\n"
    "#define BROKEN 1 +\n"
    "#define DIVIDE (1 / 0)\n"
    "#define FUNCTION(x) (x)\n"
    "#define KEYWORD extern\n"
    "#define PACKED _Pragma(\"pack(push, 1)\") 1\n"
    "#define COUNT (INNER + 1)\n"
    "#define INNER PASS(__COUNTER__)\n"
    "#define PASS(x) x\n"
    "#define UNCLOSED PASS(1\n"
    "#define ITSELF ITSELF\n"
    "typedef struct Later Later;\n"
    "struct Later { Node first; };\n";

static void declarations(void) {
    CHECK(find(CC_DECLARATION_FUNCTION, "plain"));
    CHECK(!strcmp(found.file, "unit.h") && found.line == 12);
    CHECK(!found.has_body && !found.is_static);
    CcTypeInfo f = info(found.type);
    CHECK(f.kind == CC_TYPE_FUNCTION && f.count == 5 && !f.is_variadic);
    CHECK(info(f.base).kind == CC_TYPE_INTEGER && info(f.base).size == 4);
    CHECK(!strcmp(member(found.type, 0).name, "n"));
    CcTypeInfo node = info(member(found.type, 0).type);
    CHECK(node.kind == CC_TYPE_POINTER);
    CHECK(!strcmp(info(node.base).name, "Node"));
    CcTypeInfo s = info(info(member(found.type, 1).type).base);
    CHECK(s.is_char && s.is_const);
    CcTypeInfo t = info(info(member(found.type, 2).type).base);
    CHECK(t.is_char && !t.is_const);
    CcTypeInfo u = info(member(found.type, 3).type);
    CHECK(!u.is_char && u.is_unsigned && u.size == 1);
    CHECK(info(info(member(found.type, 4).type).base).kind == CC_TYPE_FUNCTION);
    CHECK(!cc_get_member(vm, found.type, 5, &(CcMember){0}));

    CHECK(find(CC_DECLARATION_FUNCTION, "variadic"));
    CHECK(info(found.type).is_variadic && info(found.type).count == 1);
    CHECK(find(CC_DECLARATION_FUNCTION, "by_value"));
    CHECK(info(info(found.type).base).kind == CC_TYPE_STRUCT);
    CHECK(info(member(found.type, 0).type).kind == CC_TYPE_STRUCT);
    CHECK(find(CC_DECLARATION_FUNCTION, "color"));
    CHECK(info(info(found.type).base).kind == CC_TYPE_INTEGER);
    CcTypeInfo opaque = info(info(member(found.type, 0).type).base);
    CHECK(opaque.kind == CC_TYPE_STRUCT && !opaque.is_complete);
    CHECK(find(CC_DECLARATION_FUNCTION, "renamed"));
    CHECK(!strcmp(found.symbol, "other_name"));
    CHECK(find(CC_DECLARATION_FUNCTION, "body"));
    CHECK(found.has_body && found.is_static);
    CHECK(find(CC_DECLARATION_VARIABLE, "counter"));

    CHECK(find(CC_DECLARATION_TYPEDEF, "Untagged"));
    CHECK(info(found.type).kind == CC_TYPE_STRUCT && info(found.type).size == 2);
    CHECK(!strcmp(found.file, "unit.h") && found.line == 6);
    CHECK(find(CC_DECLARATION_TYPEDEF, "Later"));
    CHECK(info(found.type).is_complete && info(found.type).size == 32);
    CHECK(find(CC_DECLARATION_TYPEDEF, "Node") && info(found.type).size == 32);
    CHECK(find(CC_DECLARATION_TAG, "U"));
    CHECK(info(found.type).kind == CC_TYPE_UNION && info(found.type).size == 8);
    CHECK(find(CC_DECLARATION_TAG, "Node"));
    CcTypeInfo n = info(found.type);
    CHECK(n.is_complete && n.count == 6 && n.size == 32 && n.align == 8);
    CcMember b = member(found.type, 2);
    CHECK(!strcmp(b.name, "b") && b.bit_offset == 3 && b.bit_width == 5);
    CcMember anonymous = member(found.type, 3);
    CHECK(!anonymous.name && anonymous.offset == 8 && !anonymous.bit_width);
    CcTypeInfo name = info(member(found.type, 4).type);
    CHECK(name.kind == CC_TYPE_ARRAY && name.count == 8);
    CHECK(info(name.base).is_char);
    CHECK(!strcmp(info(info(member(found.type, 5).type).base).name, "Node"));

    CHECK(find(CC_DECLARATION_ENUMERATOR, "GREEN"));
    CHECK(found.integer == 5 && found.line == 9);
    CHECK(find(CC_DECLARATION_ENUMERATOR, "SMALL") && found.integer == 200);
    CHECK(find(CC_DECLARATION_TYPEDEF, "uint8_t"));
    CHECK(strcmp(found.file, "unit.h"));
}

static bool integer(const char *name, long long value, bool is_unsigned) {
    return find(CC_DECLARATION_MACRO, name) && !found.is_function_like &&
           found.type && info(found.type).kind == CC_TYPE_INTEGER &&
           found.integer == value &&
           info(found.type).is_unsigned == is_unsigned;
}

static bool no_value(const char *name) {
    return find(CC_DECLARATION_MACRO, name) && !found.type;
}

static void macros(void) {
    CHECK(integer("NUMBER", 42, false));
    CHECK(!strcmp(found.file, "unit.h") && found.line == 18);
    CHECK(integer("NEGATIVE", -1, false));
    CHECK(integer("FLAGS", 0x8000002All, true));
    CHECK(integer("WIDE", -1, true));
    CHECK(integer("CAST", 44, true));
    CHECK(integer("SIZE", 4, true));
    CHECK(integer("COLOR", 5, false));
    CHECK(find(CC_DECLARATION_MACRO, "RATIO"));
    CHECK(info(found.type).kind == CC_TYPE_FLOAT && found.real == 1.1f);
    CHECK(find(CC_DECLARATION_MACRO, "TEXT"));
    CHECK(info(found.type).kind == CC_TYPE_ARRAY);
    CHECK(found.string && !strcmp(found.string, "one two"));
    CHECK(no_value("EMPTY"));
    CHECK(no_value("CALL"));
    CHECK(no_value("VALUE"));
    CHECK(no_value("UNKNOWN"));
    CHECK(no_value("BROKEN"));
    CHECK(no_value("DIVIDE"));
    CHECK(no_value("KEYWORD"));
    CHECK(no_value("PACKED"));
    CHECK(no_value("COUNT"));
    CHECK(no_value("UNCLOSED"));
    CHECK(no_value("ITSELF"));
    CHECK(find(CC_DECLARATION_MACRO, "FUNCTION") && found.is_function_like);
    CHECK(!find(CC_DECLARATION_MACRO, "__LINE__"));
}

int main(void) {
    vm = cc_new(0);
    CHECK(cc_declaration_count(vm) == 0);
    CHECK(cc_compile_string(vm, "unit.h", source) == 0);
    declarations();
    macros();
    // Looking leaves no errors, and the program goes on.
    CHECK(cc_diagnostic_count(vm) == 0);
    CHECK(cc_compile_string(vm, "more.c",
                            "int plus(void) { return NUMBER + body(); }\n"
                            "struct S { char c; int i; };\n"
                            "int size(void) { return sizeof(struct S); }\n"
                            "int count(void) { return __COUNTER__; }\n"
                            "#undef NEGATIVE\n#define NUMBER2 43\n") == 0);
    // Reading the macros has not run what they hold.
    long long ret = 0;
    CHECK(cc_call(vm, "size", NULL, &ret, NULL) == 0 && ret == 8);
    CHECK(cc_call(vm, "count", NULL, &ret, NULL) == 0 && ret == 0);
    CHECK(cc_call(vm, "plus", NULL, &ret, NULL) == 0 && ret == 43);
    CHECK(integer("NUMBER2", 43, false));
    CHECK(!find(CC_DECLARATION_MACRO, "NEGATIVE"));
    CHECK(find(CC_DECLARATION_FUNCTION, "plus") && !strcmp(found.file, "more.c"));
    declarations();
    CHECK(!cc_get_declaration(vm, -1, &found));
    CHECK(!cc_get_declaration(vm, cc_declaration_count(vm), &found));
    CHECK(cc_compile_string(vm, "bad.c", "int broken(") == -1);
    CHECK(!find(CC_DECLARATION_FUNCTION, "broken"));
    CHECK(find(CC_DECLARATION_FUNCTION, "plus"));
    cc_free(vm);
    if (!failures)
        puts("PASS: reading declarations");
    return failures != 0;
}
