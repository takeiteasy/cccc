// An argument passed by address may live in the caller's frame, so a returned
// call that has one is not a tail call.
struct big { long a[6]; };
union either { long a[3]; double d; };

static struct big   make(long n) { return (struct big){{n, n, n, n, n, n}}; }
static union either make_union(long n) { return (union either){.a = {n, n, n}}; }

static int wide(__int128 v) { long pad[4] = {1, 2, 3, 4}; return v == pad[3] + 38; }
static int second(int k, unsigned __int128 v) { long pad[4] = {k}; return v == 42 && pad[0] == 1; }
static int bits(_BitInt(100) v) { long pad[4] = {9, 9}; return v == -5 && pad[1] == 9; }
static int structs(struct big b) { long pad[8] = {7}; return b.a[0] + b.a[5] == 84 && pad[0] == 7; }
static int unions(union either u) { long pad[8] = {7}; return u.a[2] == 42 && pad[0] == 7; }
static int cplx(_Complex double z) { long pad[8] = {7}; return z == 42 && pad[0] == 7; }

static int call_wide(void) { return wide(42); }
static int call_local(void) { long a = 1; __int128 v = 42; long b = 2; return wide(v) + a + b - 3; }
static int call_local_tail(void) { __int128 v = 42; return wide(v); }
static int call_sum(int n) { return wide((__int128)n + 1); }
static int call_second(void) { return second(1, 42); }
static int call_bits(void) { return bits(-5); }
static int call_structs(void) { return structs(make(42)); }
static int call_cond(int c) { return structs(c ? make(42) : make(1)); }
static int call_unions(void) { return unions(make_union(42)); }
static int call_cplx(int n) { return cplx(n); }

int main(void) {
    if (!call_wide() || !call_local() || !call_local_tail() || !call_sum(41) || !call_second())
        return 1;
    if (!call_bits())
        return 2;
    if (!call_structs() || !call_cond(1) || !call_unions())
        return 3;
    if (!call_cplx(42))
        return 4;
    return 42;
}
