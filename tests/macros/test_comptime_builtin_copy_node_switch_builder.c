// A switch built with MakeSwitch copies with its cases and default. Cases
// are laid out in order and do not break, so case 2 is last.
#pragma cccc comptime include <cccc/reflection.h>
int g;

[[cccc::comptime]]
Node *probe(void) {
    Node *sw = MakeSwitch(MakeIntLiteral(2));
    SwitchSetDefault(sw, Quote("g += 100;"));
    SwitchAddCase(sw, MakeIntLiteral(1), Quote("g += 100;"));
    SwitchAddCase(sw, MakeIntLiteral(2), Quote("g += 21;"));
    Node *x[2] = {sw, CopyNode(sw)};
    return __builtin_ast_block(x, 2);
}

int main(void) {
    probe();
    return g == 42 ? 42 : 1;
}
