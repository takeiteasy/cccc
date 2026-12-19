# The comptime headers resolve from the binary alone, and a source file's
# macros stay out of them.
. "$(dirname "$0")/lib.sh"

mkdir bin
cp "$CCCC" bin/cccc
cat >t.c <<'EOS'
#define __builtin_ast_int_literal broken
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *five(void) { return MakeIntLiteral(5); }
int main(void) { return five() + 37; }
EOS
expect_exit 42 ./bin/cccc run t.c

cat >part.c <<'EOS'
#pragma cccc comptime include <cccc/comptime/tokens.h>
#pragma cccc comptime include <cccc/comptime/ast.h>
[[cccc::comptime]]
Node *five(void) { return MakeIntLiteral(5); }
int main(void) { return five() + 37; }
EOS
expect_exit 42 ./bin/cccc run part.c
