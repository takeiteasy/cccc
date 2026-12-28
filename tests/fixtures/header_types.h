typedef struct {
    int a, b;
} Pair;
typedef Pair PairAgain;
typedef enum { FIRST = 3, SECOND } Order;
typedef union {
    int  i;
    char c;
} Either;
typedef struct {
    int quot, rem;
} LooksLikeDiv;

static inline int pair_sum(Pair p) {
    return p.a + p.b;
}
#ifdef __CCCC__
typedef struct {
    int g;
} Guarded;
#endif
