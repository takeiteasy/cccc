/* ccccl_form.h — S-expression reader.
 *
 * Three form kinds: ATOM (a symbol, upper-cased), PAIR (a cons cell) and INT
 * (an optional leading `-` and digits).
 */
#ifndef CCCCL_FORM_H
#define CCCCL_FORM_H

#ifdef __cplusplus
extern "C" {
#endif

#define CL_READ_MAX_FORMS 4096
#define CL_READ_MAX_LEN   64

typedef enum CccclFormKind {
    CL_FORM_ATOM,
    CL_FORM_PAIR,
    CL_FORM_INT
} CccclFormKind;

typedef struct CccclForm CccclForm;
struct CccclForm {
    CccclFormKind kind;
    char          atom[CL_READ_MAX_LEN]; /* ATOM only, upper-cased */
    long long     ival;                  /* INT only */
    CccclForm    *car, *cdr; /* PAIR only; NULL cdr means the list end */
    long          pos;       /* byte offset where the form starts */
};

typedef struct {
    CccclForm  forms[CL_READ_MAX_FORMS];
    int        form_count;

    CccclForm *nil; /* the interned empty-list/NIL form */

    char       error[256];
    int        has_error;
    long       error_pos;
} CccclReader;

void ccccl_reader_init(CccclReader *r);

/* Reads every top-level form in `text` into `out[]` (capacity `cap`),
 * returning the count, or -1 with r->error and r->error_pos set. */
int ccccl_read_text(CccclReader *r, const char *text, CccclForm **out, int cap);

#ifdef __cplusplus
}
#endif

#endif /* CCCCL_FORM_H */
