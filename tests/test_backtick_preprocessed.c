// CCCC_FLAGS: --emit=preprocessed
// CCCC_EXPECT_STDOUT: single = `a b`;
// CCCC_EXPECT_STDOUT: empty = ``;
// CCCC_EXPECT_STDOUT: tick = `a\\` b`;
// CCCC_EXPECT_STDOUT: pairs = `c\\\\`;
// CCCC_EXPECT_STDOUT: pieces = `return` `x;`;
// CCCC_EXPECT_STDOUT: named = fmt`a` `b` fmt`c`;
// CCCC_EXPECT_STDOUT: word = return`x`;
// CCCC_EXPECT_STDOUT: arg = \[`a, \(b`\];
// CCCC_EXPECT_STDOUT: unexpanded = lisp`z`;
// CCCC_EXPECT_STDOUT: apart = fmt `a`;
// CCCC_EXPECT_STDOUT: fence = ```$
// CCCC_EXPECT_STDOUT: ^#define NOT_A_DIRECTIVE 1$
// CCCC_EXPECT_STDOUT: ^don't "stop` /\* here```;
#define ID(x) x
#define BOX(x) [x]
#define lisp other
single = `a b`;
empty = ``;
tick = `a\` b`;
pairs = `c\\`;
pieces = `return` `x;`;
named = fmt`a` `b` fmt`c`;
word = return`x`;
arg = BOX(`a, (b`);
unexpanded = lisp`z`;
apart = ID(fmt)`a`;
fence = ```
#define NOT_A_DIRECTIVE 1
don't "stop` /* here```;
