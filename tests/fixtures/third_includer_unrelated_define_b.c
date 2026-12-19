// TU B for tests/test_serialize_third_includer_unrelated_define.c
//. Plain second includer of plain_config_third_includer.h, no defines of
// its own -- present so the header is shared by more than one TU at all
// (mirrors own TU B).
#include "plain_config_third_includer.h"

int cfg_1307_helper(int x) {
    return x;
}

int third_includer_1307_call_a(void);

int main(void) {
    return third_includer_1307_call_a() + 34;
}
