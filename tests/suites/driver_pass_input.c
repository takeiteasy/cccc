// A pass file for test_driver.c: main returns 42 whatever its body says.

#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime include <string.h>

[[cccc::comptime]] Node *answer_pass(Obj *fn) {
    if (strcmp(ObjName(fn), "main") != 0)
        return NULL;
    return Quote("{ return 42; }");
}

[[cccc::comptime]] void register_answer(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(answer_pass));
}
register_answer();
