// Host-side test for backtick text: the unescaped body, the reader name and the
// merging of adjacent pieces, none of which `-E` shows.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"

#include <stdio.h>
#include <string.h>

static int failed = 0;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL (%s:%d): %s\n", __FILE__, __LINE__, #cond);  \
            failed = 1;                                                        \
        }                                                                      \
    } while (0)

static VirtualMachine vm;

static Token *lex(const char *source) {
    return preprocess(&vm, tokenize_string(&vm, "<backtick>", source));
}

static bool has_text(Token *t, const char *text) {
    return t->kind == TK_RAW && !strcmp(tok_lit(t)->str, text);
}

int main(void) {
    cc_init(&vm, 0);

    Token *t = lex("`a\\`b`\n");
    CHECK(has_text(t, "a`b"));
    CHECK(tok_lit(t)->name_len == 0 && !tok_lit(t)->pieces);
    CHECK(t->next->kind == TK_EOF);

    CHECK(has_text(lex("`c\\\\`\n"), "c\\\\"));
    CHECK(has_text(lex("```\nx```\n"), "x"));
    CHECK(has_text(lex("``\n"), ""));

    t = lex("fmt`a`\n`b` fmt`c`\n");
    CHECK(has_text(t, "a\nb"));
    CHECK(tok_lit(t)->name_len == 3);
    Token *piece = tok_lit(t)->pieces;
    CHECK(piece && !piece->next && piece->line_no == 2);
    CHECK(has_text(t->next, "c") && !tok_lit(t->next)->pieces);
    CHECK(t->next->next->kind == TK_EOF);

    cc_destroy(&vm);
    if (!failed)
        puts("PASS: backtick text");
    return failed;
}
