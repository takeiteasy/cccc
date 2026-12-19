// opaque-handle typedefs (`typedef struct Foo Foo;`) in a
// @shared header must not collide with cccc's internally synthesized
// opaque tags (e.g. reflection.h's AttrTarget) once a [[cccc::comptime]]
// function is present in the same file. This exercises the VM path end to
// end; the serializer defect itself (-m/-c=native output emitting the
// wrong struct tag) is covered by
// tests/test_serialize_opaque_handles_shared_m.c, since the serializer never
// runs for a plain VM-executed program like this one.

#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include "comptime_opaque_typedef.h"
#pragma cccc shared end

[[cccc::comptime]]
Node *check_892(void) {
    return MakeIntLiteral(0);
}

int main(void) {
    Widget *w = make_widget();
    Gadget *g = make_gadget();
    return widget_tag(w) + gadget_tag(g) + check_892() + 39;
}
