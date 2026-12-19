// A cleanup variable declared directly after a label, `case` or `default` runs
// its handler when the enclosing block is left.

static int log_;
static void rec(int *p) {
    log_ = log_ * 10 + *p;
}

static int goto_label(void) {
    log_ = 0;
    {
    l:
        int x __attribute__((cleanup(rec))) = 1;
        if (log_ != 0)
            return 0;
    }
    return log_ == 1;
}

static int chained_labels(void) {
    log_ = 0;
    {
    a:
    b:
        int x __attribute__((cleanup(rec))) = 2;
        int y __attribute__((cleanup(rec))) = 3;
    }
    return log_ == 32;
}

static int backward_goto(void) {
    log_  = 0;
    int i = 0;
    {
    l:
        int x __attribute__((cleanup(rec))) = i + 1;
        if (++i < 3)
            goto l;
    }
    return log_ == 123;
}

static int case_label(int v) {
    log_ = 0;
    switch (v) {
        case 0:
            int x __attribute__((cleanup(rec))) = 4;
            if (log_ != 0)
                return 0;
            break;
    }
    return log_ == 4;
}

static int default_label(void) {
    log_ = 0;
    switch (1) {
        default:
            int x __attribute__((cleanup(rec))) = 5;
            break;
    }
    return log_ == 5;
}

int main(void) {
    if (!goto_label())
        return 1;
    if (!chained_labels())
        return 2;
    if (!backward_goto())
        return 3;
    if (!case_label(0))
        return 4;
    if (!default_label())
        return 5;
    return 42;
}
