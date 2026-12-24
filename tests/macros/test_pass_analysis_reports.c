// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: error: 'one' is reported
// CCCC_EXPECT_STDERR: note: written at .*test_pass_analysis_reports\.c:22:
// CCCC_EXPECT_STDERR: error: 'two' is reported
// CCCC_EXPECT_STDERR: 2 errors generated
// CCCC_REJECT_STDERR: a function pass ran

#include <cccc/reflection.h>

[[cccc::comptime]] void report(Obj *fn) {
    MacroNoteAt(BlockAt(FnBody(fn), 0), "written");
    MacroReportAt(FnBody(fn), "'%s' is reported", ObjName(fn));
}
[[cccc::comptime]] Node *later(Obj *fn) { MacroErrorAt(0, "a function pass ran"); }
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(later));
    RegisterPass(PASS_ANALYSIS, __cccc_reflect(report));
}
install();

int one(void) {
    return 1;
}
int two(void) { return 2; }
