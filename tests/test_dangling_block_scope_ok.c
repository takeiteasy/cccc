// CCCC_NATIVE_SKIP: VM-only safety check
// CCCC_FLAGS: --safety=dangling
// Pointers to a block's locals are valid while the block runs: in loops with
// break and continue, in recursion, in sibling blocks that reuse a slot, in
// nested blocks, and after a jump into a block.
static int through(int *p) {
    return *p;
}

static int recurse(int n) {
    int total = 0;
    {
        int v = n;
        int *q = &v;
        if (n > 0)
            total = recurse(n - 1);
        total += *q;
    }
    return total;
}

int main(void) {
    int sum = 0;
    for (int i = 0; i < 6; i++) {
        int x = i;
        int *p = &x;
        if (i == 1)
            continue;
        if (i == 5)
            break;
        sum += through(p);
    }
    if (sum != 0 + 2 + 3 + 4)
        return 1;

    {
        int a[4] = {1, 2, 3, 4};
        int *q = &a[sum & 3];
        {
            int b = 10;
            int *r = &b;
            sum += *r + *q;
        }
        sum += *q;
    }
    {
        int c = 7;
        int *s = &c;
        sum += *s;
    }
    if (recurse(10) != 55)
        return 2;

    int *outer = &sum;
    {
        int inner = 1;
        int *t = &inner;
        *outer += *t;
    }
    int n = 0;
    goto into;
    {
        int g;
        int *gp;
    into:
        gp = &g;
        g  = 5;
        n += *gp;
    }
    if (n != 5 || *outer != sum)
        return 3;

    // A goto from depth 2 to a label at depth 1 keeps the depth-1 block's
    // locals; a backward goto re-enters a block.
    {
        int base = 4;
        int *b   = &base;
        int again = 0;
    top:
        {
            int mid = 3;
            int *m  = &mid;
            {
                int deep = 2;
                int *d   = &deep;
                if (again++ < 2)
                    goto top;
                base += *d + *m;
                goto fin;
            }
        }
    fin:
        if (*b != 9)
            return 4;
    }
    // A computed goto to a label in an enclosing block keeps that block's
    // locals while another label sits in a sibling block; a label passed by
    // falling through retires nothing.
    {
        int keep = 6;
        int *k   = &keep;
        void *to = &&back;
        {
            int gone = 1;
            int *g   = &gone;
            if (*g == 1)
                goto *to;
        }
        {
            int other = 2;
            int *o    = &other;
        sib:
            if (*o != 2)
                return 5;
        }
    back:
        if (*k != 6)
            return 6;
        goto sib2;
        {
        sib2:
            keep += 0;
        }
    }
    return 42;
}
