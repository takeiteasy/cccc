// Fixture for tests/test_serialize_generated_secondary.c.
//
// The PRIMARY input (input_files[0]). It carries the comptime emitter and
// one plain #include of its own; that #include MUST survive into
// -c=generated output. The test file itself is input_files[1] -- the
// non-primary input -- and its directives must NOT be replayed.
#pragma cccc comptime include <cccc/reflection.h>
#include <wctype.h>

[[cccc::comptime]] void gen_1262(void) {
    Obj *fn = MakeFunction("answer_1262", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(42)));
    PublishNode(fn);
}

gen_1262();

int answer_1262(void);

int main(void) {
    return answer_1262();
}
