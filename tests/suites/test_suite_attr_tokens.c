// CCCC_FLAGS: --testing
// Attribute handlers that read their arguments as tokens, before the body, and
// a handler of its own for functions in struct bodies.

#include <cccc/reflection.h>
#include <cccc/testing.h>

typedef struct Pair {
    int a, b;
} Pair;

[[cccc::comptime]] int seen_size, seen_words, ran_before;

[[cccc::comptime(attribute("shape"), tokens, before_body)]] void
shape(AttrTarget *t) {
    TokCursor *c = TokOpen(AttrTargetTokens(t));
    if (TokAtEnd(c))
        return;
    seen_size = TypeSize(TokExpectType(c));
    while (!TokAtEnd(c)) {
        TokNext(c);
        seen_words++;
    }
    ran_before = 1;
}
[[cccc::comptime]] Node *before(void) { return MakeIntLiteral(ran_before); }
[[cccc::comptime]] Node *size(void) { return MakeIntLiteral(seen_size); }
[[cccc::comptime]] Node *words(void) { return MakeIntLiteral(seen_words); }

@shape(Pair, no_such_name + "text") int marked(void);
@shape(Pair,no_such_name+"text") int marked(void) { return before(); }
@shape int without(void) { return 1; }

[[cccc::test(return = 42)]] int test_tokens_and_before_body(void) {
    return marked() == 1 && without() == 1 && size() == sizeof(Pair) &&
                   words() == 8
               ? 42
               : 1;
}

// clang-format off
[[cccc::comptime(struct_functions)]] TokenSeq *
prefixed(Type *owner, Token *type, TokenSeq *functions) {
    Token *decls = 0, *bodies = 0;
    for (int i = 0; i < TokSeqLen(functions); i++) {
        TokenSeq *f = TokSeqSeqAt(functions, i);
        Token *name = TokRename(TokSeqAt(f, 1), "renamed");
        Token *head = `${TokSeqAt(f, 0)} ${name} ${TokSeqAt(f, 2)}`;
        decls = `${decls} ${head};`;
        bodies = `${bodies} ${head} ${TokSeqAt(f, 3)}`;
    }
    TokenSeq *out = TokSeqNew();
    TokSeqAdd(out, decls);
    TokSeqAdd(out, bodies);
    return out;
}
// clang-format on

@comptime int own_marks;

@comptime(attribute("own_mark")) void own_mark(AttrTarget *target) {
    own_marks++;
}

@comptime Node *own_mark_runs(void) {
    return MakeIntLiteral(own_marks);
}

struct Own {
    int x;
    @own_mark static int f(struct Own *o) { return o->x + (int)sizeof(struct Own); }
};

[[cccc::test(return = 42)]] int test_own_struct_functions(void) {
    struct Own o = {42 - (int)sizeof(struct Own)};
    return own_mark_runs() == 1 ? renamed(&o) : 1;
}
