// CCCC_FLAGS: --comptime-allow=process
// The process class admits getenv, which the safe set does not.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdlib.h>
#pragma cccc comptime end

[[cccc::comptime]] Node *answer(void) {
    return MakeIntLiteral(getenv("CCCC_NO_SUCH_VARIABLE") == NULL ? 42 : 7);
}

int main(void) {
    return answer();
}
