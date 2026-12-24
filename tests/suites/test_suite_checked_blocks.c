// CCCC_FLAGS: --testing
// Suite: bounds on the parameters and results of nested functions and blocks.

#include <cccc/checked.h>
#include <cccc/testing.h>
#include <string.h>

#define TRAPS [[cccc::test(exit_code = 255)]]
#define PASSES [[cccc::test(return = 42)]]

typedef int (^sum_block)(int * @array @count(n) p, int n);
typedef int * @array @count(2) two_ints;

struct ops {
    int (^sum)(int * @array @count(n) p, int n);
};

// ---- Nested functions

PASSES int nested_valid(void) {
    int sum(int * @array @count(n) p, int n) {
        int s = 0;
        for (int i = 0; i < n; i++)
            s += p[i];
        return s;
    }
    int a[3] = {20, 20, 2};
    return sum(a, 3);
}

TRAPS int nested_access(void) {
    int past(int * @array @count(n) p, int n) {
        return p[n];
    }
    int a[4] = {0};
    return past(a, 2);
}

TRAPS int nested_call(void) {
    int first(int * @array @count(4) p) {
        return p[0];
    }
    int a[2] = {0};
    return first(a);
}

TRAPS int nested_return(void) {
    static int a[2];
    int * @array @count(n) get(int n) {
        return a;
    }
    return get(3)[0];
}

TRAPS int nested_twice(void) {
    int outer(int * @array @count(n) p, int n) {
        int inner(int i) {
            return p[i];
        }
        return inner(n);
    }
    int a[4] = {0};
    return outer(a, 3);
}

// ---- The block's own parameters

PASSES int literal_valid(void) {
    int a[3] = {20, 20, 2};
    return ^(int * @array @count(n) p, int n) {
      return p[0] + p[1] + p[n - 1];
    }(a, 3);
}

TRAPS int literal_access(void) {
    int (^b)(int *, int) = ^(int * @array @count(n) p, int n) {
      return p[n];
    };
    int a[4] = {0};
    return b(a, 2);
}

TRAPS int literal_called(void) {
    int a[2] = {0};
    return ^(int * @array @count(3) p) {
      return p[0];
    }(a);
}

PASSES int captured_valid(void) {
    int a[2] = {40, 2};
    int * @array @count(2) p = a;
    return ^{
      return p[0] + p[1];
    }();
}

TRAPS int captured_access(void) {
    int a[4] = {0};
    int * @array @count(2) p = a;
    int (^b)(int) = ^(int i) {
      return p[i];
    };
    return b(2);
}

TRAPS int literal_in_nested(void) {
    int f(int * @array @count(n) p, int n) {
        return ^(int i) {
          return p[i];
        }(n);
    }
    int a[4] = {0};
    return f(a, 2);
}

TRAPS int nested_in_literal(void) {
    int a[4] = {0};
    return ^(int * @array @count(n) p, int n) {
      int at(int i) {
          return p[i];
      }
      return at(n);
    }(a, 2);
}

TRAPS int string_access(void) {
    return ^(const char * @ntarray s) {
      return s[4];
    }("abc");
}

// ---- Calls

static int add(int *p, int n) {
    int s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}

PASSES int call_valid(void) {
    sum_block b = ^(int *p, int n) {
      return add(p, n);
    };
    int a[2] = {40, 2};
    return b(a, 2);
}

TRAPS int call_variable(void) {
    int (^b)(int * @array @count(n) p, int n) = ^(int *p, int n) {
      return 0;
    };
    int a[2] = {0};
    return b(a, 3);
}

TRAPS int call_typedef(void) {
    sum_block b = ^(int *p, int n) {
      return 0;
    };
    int a[2] = {0};
    return b(a, 3);
}

TRAPS int call_member(void) {
    struct ops o = {^(int *p, int n) {
      return 0;
    }};
    int a[2]     = {0};
    return o.sum(a, 3);
}

static int apply(int (^b)(int * @array @count(4) p)) {
    int a[2] = {0};
    return b(a);
}

TRAPS int call_parameter(void) {
    return apply(^(int *p) {
      return 0;
    });
}

TRAPS int call_bytes(void) {
    void (^b)(void * @array @byte_count(n) p, int n) = ^(void *p, int n) {};
    int a[2] = {0};
    b(a, 9);
    return 0;
}

PASSES int call_string_valid(void) {
    int (^b)(const char * @ntarray s) = ^(const char *s) {
      return (int)strlen(s) + 39;
    };
    return b("abc");
}

TRAPS int call_string_count(void) {
    int (^b)(const char * @array @count(n) s, int n) = ^(const char *s, int n) {
      return 0;
    };
    const char * @ntarray s = "abc";
    return b(s, 9);
}

PASSES int call_target_once(void) {
    sum_block t[2] = {^(int *p, int n) { return 1; }, ^(int *p, int n) {
      return p[0] + n;
    }};
    int i    = 0;
    int a[2] = {39, 0};
    int r    = t[++i](a, 2);
    return r + i;
}

PASSES int call_arguments_once(void) {
    sum_block b = ^(int *p, int n) {
      return p[0] + n;
    };
    int a[4] = {0, 40, 0, 0}, i = 0;
    int * @array @count(4) p = a;
    int r = b(p + ++i, 2);
    return i == 1 ? r : 1;
}

PASSES int call_unnamed(void) {
    int (^b)(int, int *) = ^(int, int * @array @count(1) p) {
      return p[0];
    };
    return b(0, &(int){42});
}

PASSES int call_plain(void) {
    int (^b)(int *) = ^(int *p) {
      return p[0];
    };
    int a[1]               = {42};
    int * @array @count(1) p = a;
    return b(p);
}

// ---- Results

PASSES int result_valid(void) {
    static int a[2]                   = {40, 2};
    int * @array @count(2) (^b)(void) = ^{
      return (int *)a;
    };
    return b()[0] + b()[1];
}

TRAPS int result_access(void) {
    static int a[4];
    int * @array @count(2) (^b)(void) = ^{
      return (int *)a;
    };
    return b()[2];
}

TRAPS int result_count(void) {
    static int a[8];
    int * @array @count(n) (^b)(int n) = ^(int n) {
      return (int *)a;
    };
    int k = 3;
    return b(k++)[3];
}

TRAPS int result_checked(void) {
    static int a[1];
    return ^two_ints(void) {
      return a;
    }()[0];
}

PASSES int result_inferred(void) {
    return *^{
      static int a[2] = {42, 0};
      int        n    = 2;
      int * @array @count(n) p = a;
      return p;
    }();
}

PASSES int result_named_with_unnamed(void) {
    static int a[2] = {42, 0};
    return ^two_ints(int, int k) {
      return a;
    }(0, 1)[0];
}

// ---- What a block call may have changed

struct vec {
    int * @array @count(n) d;
    int n;
};

PASSES int late_count_after_call(void) {
    int           two[2] = {0}, eight[8] = {[5] = 42};
    struct vec    v = {0};
    struct vec   *s = &v;
    s->d            = two;
    int *big        = eight;
    void (^grow)(void) = ^{
      s->d = big;
    };
    grow();
    s->n = 8;
    return s->d[5];
}

char * @ntarray word;

TRAPS int shortened_by_call(void) {
    static char text[8] = "abcdef";
    word                = text;
    if (word[5] != 'f')
        return 1;
    char *t         = text;
    void (^cut)(void) = ^{
      t[2] = 0;
    };
    cut();
    return word[5];
}
