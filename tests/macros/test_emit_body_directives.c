#pragma cccc comptime include <cccc/reflection.h>
// Directives inside the braces of an emit block's declarations.
#pragma cccc emit begin
int in_function(void) {
#define UNUSED_HERE 1
#pragma GCC diagnostic push
    return 40;
}
struct in_struct {
#ifdef NOT_DEFINED
#endif
    int a;
};
#pragma cccc emit end

#pragma cccc comptime begin
#pragma cccc emit begin
enum in_enum {
#undef UNUSED_HERE
    TWO = 2
};
#pragma cccc emit end
#pragma cccc comptime end

int main(void) {
    struct in_struct s = {TWO};
    return in_function() + s.a;
}
