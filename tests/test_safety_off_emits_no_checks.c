// CCCC_NATIVE_SKIP: -c=native rejects VM bytecode options (-d)
// CCCC_FLAGS: -d
// CCCC_EXPECT_STDOUT: : ENT3
// CCCC_REJECT_STDOUT: : (CHK[A-Z0-9]+|MARK[A-Z]|ADDC|SUBC|MULC|DIVC|FRMENT|FRMEXIT|LEA3R|STKTAG|SCOPEIN|SCOPEOUT) 
// At level 0 no check opcode is emitted: the bytecode is the unchecked one.
#include <stdlib.h>

int main(void) {
    int *p = malloc(16);
    int a[4];
    int *q = a;
    p[1] = q[2] = 3;
    free(p);
    return 42;
}
