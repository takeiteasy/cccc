// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: delete needs the definition of 'Hidden'

#include <cccc/new.h>

typedef struct Hidden Hidden;
int main(void) { Hidden *p = 0; delete p; return 42; }
