/*
 * stdio.h - Standard I/O functions for CCCC VM
 */

#ifndef __STDIO_H
#define __STDIO_H

#include <stdarg.h>
#include "stddef.h"

/* FILE type (opaque pointer to host FILE) */
typedef void FILE;

/* Standard streams (accessed via getter functions) */
extern FILE *__cccc_stdin(void);
extern FILE *__cccc_stdout(void);
extern FILE *__cccc_stderr(void);
#define stdin  __cccc_stdin()
#define stdout __cccc_stdout()
#define stderr __cccc_stderr()

/* The host fgetpos and fsetpos read and write the whole host fpos_t. */
typedef struct {
    long long __opaque[__CCCC_SIZEOF_FPOS_T__ / 8];
} fpos_t;

/* The host's values, so a buffer sized by them holds what the host writes. */
#define BUFSIZ       __CCCC_BUFSIZ__
#define FILENAME_MAX __CCCC_FILENAME_MAX__
#define FOPEN_MAX    __CCCC_FOPEN_MAX__
#define L_tmpnam     __CCCC_L_tmpnam__
#define TMP_MAX      __CCCC_TMP_MAX__

#define EOF (-1)

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2

/* ================================================== */
/* Variadic function declarations */
/* ================================================== */
/* Supported via platform inline assembly */

/* Printf family */
extern int printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
extern int fprintf(FILE *stream, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
extern int sprintf(char *str, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
extern int snprintf(char *str, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/* Scanf family */
extern int scanf(const char *fmt, ...) __attribute__((format(scanf, 1, 2)));
extern int sscanf(const char *str, const char *fmt, ...)
    __attribute__((format(scanf, 2, 3)));
extern int fscanf(FILE *stream, const char *fmt, ...)
    __attribute__((format(scanf, 2, 3)));

/* V* variants (take va_list) - Note: va_list manipulation not fully supported
 */
/* in VM These are provided for completeness but may not work as expected */
extern int vprintf(const char *fmt, va_list ap);
extern int vsprintf(char *str, const char *fmt, va_list ap);
extern int vsnprintf(char *str, size_t size, const char *fmt, va_list ap);
extern int vfprintf(FILE *stream, const char *fmt, va_list ap);
extern int vscanf(const char *fmt, va_list ap);
extern int vsscanf(const char *str, const char *fmt, va_list ap);
extern int vfscanf(FILE *stream, const char *fmt, va_list ap);

/* ================================================== */
/* Common non-variadic stdio functions (both modes) */
/* ================================================== */

extern int remove(const char *filename);
extern int rename(const char *old, const char *new);
extern FILE *tmpfile(void);
extern char *tmpnam(char *s);
extern int fclose(FILE *stream);
extern int fflush(FILE *stream);
extern FILE *fopen(const char *filename, const char *mode);
extern FILE *freopen(const char *filename, const char *mode, FILE *stream);
extern void setbuf(FILE *stream, char *buf);
extern int setvbuf(FILE *stream, char *buf, int mode, size_t size);
extern int fgetc(FILE *stream);
extern char *fgets(char *s, int n, FILE *stream);
extern int fputc(int c, FILE *stream);
extern int fputs(const char *s, FILE *stream);
extern int getc(FILE *stream);
extern int getchar(void);
extern int putc(int c, FILE *stream);
extern int putchar(int c);
extern int puts(const char *s);
extern int ungetc(int c, FILE *stream);
extern size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream);
extern size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream);
extern int fgetpos(FILE *stream, fpos_t *pos);
extern int fseek(FILE *stream, long int offset, int whence);
extern int fsetpos(FILE *stream, const fpos_t *pos);
extern long int ftell(FILE *stream);
extern void rewind(FILE *stream);
extern void clearerr(FILE *stream);
extern int feof(FILE *stream);
extern int ferror(FILE *stream);
extern void perror(const char *s);

/* POSIX stream functions; the calls reach host libc. getline and getdelim
 * grow the buffer with the program's own allocator. */
#include "sys/types.h"
#pragma cccc link("c")
extern ssize_t getline(char **lineptr, size_t *n, FILE *stream);
extern ssize_t getdelim(char **lineptr, size_t *n, int delim, FILE *stream);
extern FILE   *popen(const char *command, const char *mode);
extern int     pclose(FILE *stream);
extern int     fileno(FILE *stream);
extern FILE   *fdopen(int fd, const char *mode);

#endif /* __STDIO_H */
