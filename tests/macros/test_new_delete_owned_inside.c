// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: delete would leak 'pair'

#include <cccc/new.h>
#include <cccc/ownership.h>

typedef struct { char *name @owned; } Person;
typedef struct { int n; Person pair[2]; } Couple;
int main(void) { Couple *p = 0; delete p; return 42; }
