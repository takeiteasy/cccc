// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: delete would leak 'name': give 'Person' a 'destroy' method

#include <cccc/new.h>
#include <cccc/ownership.h>

typedef struct { char *name @owned; } Person;
int main(void) { Person *p = 0; delete p; return 42; }
