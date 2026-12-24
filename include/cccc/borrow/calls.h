/*
 CCCC: Comprehensiev C Compensation Compiler

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

// What a call does with the pointers it is given. Part of <cccc/borrow.h>.

#ifndef __CCCC_BORROW_CALLS_H
#define __CCCC_BORROW_CALLS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// What the libc functions that take or make pointers do with them.
//
// `result`: 'o' an owner or null, 'r' the first argument moved, 'a' the first
// argument, '-' none of these.
// `args`, one letter each: 'f' frees it, 'k' keeps it, 'o' makes the pointer it
// leads to an owner, 'g' may do so with the one there, '-' only uses it, as
// every argument past the last letter.
struct CbLibc {
    const char *name;
    char        result;
    const char *args;
};

#define CB_LIBC_ROWS 238

[[cccc::comptime]] const struct CbLibc *cb_libc(Obj *fn) {
    static const struct CbLibc rows[CB_LIBC_ROWS] = {
        {"access", '-', ""},
        {"aligned_alloc", 'o', "--"},
        {"asprintf", '-', "o-"},
        {"atexit", '-', "k"},
        {"atof", '-', ""},
        {"atoi", '-', ""},
        {"atol", '-', ""},
        {"atoll", '-', ""},
        {"bsearch", '-', ""},
        {"calloc", 'o', "--"},
        {"chdir", '-', ""},
        {"chmod", '-', ""},
        {"chown", '-', ""},
        {"clearerr", '-', ""},
        {"clock_gettime", '-', ""},
        {"closedir", '-', "f"},
        {"creat", '-', ""},
        {"ctime", '-', ""},
        {"execl", '-', ""},
        {"execle", '-', ""},
        {"execlp", '-', ""},
        {"execv", '-', ""},
        {"execve", '-', ""},
        {"execvp", '-', ""},
        {"fclose", '-', "f"},
        {"fdopen", 'o', "--"},
        {"fdopendir", '-', ""},
        {"feof", '-', ""},
        {"ferror", '-', ""},
        {"fflush", '-', ""},
        {"fgetc", '-', ""},
        {"fgetpos", '-', ""},
        {"fgets", '-', ""},
        {"fgetwc", '-', ""},
        {"fgetws", '-', ""},
        {"fileno", '-', ""},
        {"flockfile", '-', ""},
        {"fmemopen", 'o', "k--"},
        {"fopen", 'o', "--"},
        {"fopencookie", 'o', "k--"},
        {"fprintf", '-', ""},
        {"fputc", '-', ""},
        {"fputs", '-', ""},
        {"fputwc", '-', ""},
        {"fputws", '-', ""},
        {"fread", '-', ""},
        {"free", '-', "f"},
        {"free_aligned_sized", '-', "f--"},
        {"free_sized", '-', "f-"},
        {"freopen", '-', "--k"},
        {"frexp", '-', ""},
        {"fscanf", '-', ""},
        {"fseek", '-', ""},
        {"fseeko", '-', ""},
        {"fsetpos", '-', ""},
        {"fstat", '-', ""},
        {"ftell", '-', ""},
        {"ftello", '-', ""},
        {"funlockfile", '-', ""},
        {"fwide", '-', ""},
        {"fwprintf", '-', ""},
        {"fwrite", '-', ""},
        {"fwscanf", '-', ""},
        {"getc", '-', ""},
        {"getcwd", '-', ""},
        {"getdelim", '-', "g---"},
        {"getenv", '-', ""},
        {"getline", '-', "g--"},
        {"gets", '-', ""},
        {"gettimeofday", '-', ""},
        {"getwc", '-', ""},
        {"gmtime", '-', ""},
        {"gmtime_r", '-', ""},
        {"hcreate", '-', "k"},
        {"hsearch", '-', "kk"},
        {"inet_ntop", '-', ""},
        {"inet_pton", '-', ""},
        {"insque", '-', "kk"},
        {"isatty", '-', ""},
        {"link", '-', ""},
        {"localeconv", '-', ""},
        {"localtime", '-', ""},
        {"localtime_r", '-', ""},
        {"lstat", '-', ""},
        {"malloc", 'o', "-"},
        {"mblen", '-', ""},
        {"mbrlen", '-', ""},
        {"mbrtowc", '-', ""},
        {"mbsrtowcs", '-', ""},
        {"mbstowcs", '-', ""},
        {"mbtowc", '-', ""},
        {"memccpy", '-', ""},
        {"memchr", '-', ""},
        {"memcmp", '-', ""},
        {"memcpy", 'a', "---"},
        {"memmem", '-', ""},
        {"memmove", 'a', "---"},
        {"memset", 'a', "---"},
        {"mkdir", '-', ""},
        {"mkdtemp", '-', ""},
        {"mkstemp", '-', ""},
        {"mktime", '-', ""},
        {"modf", '-', ""},
        {"nanosleep", '-', ""},
        {"open", '-', ""},
        {"open_memstream", 'o', "k-"},
        {"opendir", 'o', "-"},
        {"pclose", '-', "f"},
        {"perror", '-', ""},
        {"pipe", '-', ""},
        {"poll", '-', ""},
        {"popen", 'o', "--"},
        {"posix_memalign", '-', "o--"},
        {"pread", '-', ""},
        {"printf", '-', ""},
        {"pthread_create", '-', "---k"},
        {"pthread_setspecific", '-', "-k"},
        {"putc", '-', ""},
        {"putenv", '-', "k"},
        {"puts", '-', ""},
        {"pwrite", '-', ""},
        {"qsort", '-', ""},
        {"read", '-', ""},
        {"readdir", '-', ""},
        {"readlink", '-', ""},
        {"realloc", 'r', "f-"},
        {"reallocarray", 'r', "f--"},
        {"realpath", '-', ""},
        {"recv", '-', ""},
        {"remove", '-', ""},
        {"rename", '-', ""},
        {"rewind", '-', ""},
        {"rewinddir", '-', ""},
        {"rmdir", '-', ""},
        {"scanf", '-', ""},
        {"select", '-', ""},
        {"send", '-', ""},
        {"setbuf", '-', "-k"},
        {"setenv", '-', ""},
        {"setlocale", '-', ""},
        {"setvbuf", '-', "-k--"},
        {"snprintf", '-', ""},
        {"sprintf", '-', ""},
        {"sscanf", '-', ""},
        {"stat", '-', ""},
        {"stpcpy", '-', ""},
        {"stpncpy", '-', ""},
        {"strcasecmp", '-', ""},
        {"strcat", 'a', "--"},
        {"strchr", '-', ""},
        {"strcmp", '-', ""},
        {"strcoll", '-', ""},
        {"strcpy", 'a', "--"},
        {"strcspn", '-', ""},
        {"strdup", 'o', "-"},
        {"strerror_r", '-', ""},
        {"strftime", '-', ""},
        {"strlcat", '-', ""},
        {"strlcpy", '-', ""},
        {"strlen", '-', ""},
        {"strncasecmp", '-', ""},
        {"strncat", 'a', "---"},
        {"strncmp", '-', ""},
        {"strncpy", 'a', "---"},
        {"strndup", 'o', "--"},
        {"strnlen", '-', ""},
        {"strpbrk", '-', ""},
        {"strrchr", '-', ""},
        {"strsep", '-', ""},
        {"strspn", '-', ""},
        {"strstr", '-', ""},
        {"strtod", '-', ""},
        {"strtof", '-', ""},
        {"strtok", '-', ""},
        {"strtok_r", '-', ""},
        {"strtol", '-', ""},
        {"strtold", '-', ""},
        {"strtoll", '-', ""},
        {"strtoul", '-', ""},
        {"strtoull", '-', ""},
        {"strxfrm", '-', ""},
        {"swprintf", '-', ""},
        {"swscanf", '-', ""},
        {"symlink", '-', ""},
        {"system", '-', ""},
        {"thrd_create", '-', "--k"},
        {"time", '-', ""},
        {"timespec_get", '-', ""},
        {"tmpfile", 'o', ""},
        {"truncate", '-', ""},
        {"tsearch", '-', "kk-"},
        {"tss_set", '-', "-k"},
        {"ungetc", '-', ""},
        {"ungetwc", '-', ""},
        {"unlink", '-', ""},
        {"unsetenv", '-', ""},
        {"vasprintf", '-', "o--"},
        {"vfprintf", '-', ""},
        {"vprintf", '-', ""},
        {"vscanf", '-', ""},
        {"vsnprintf", '-', ""},
        {"vsprintf", '-', ""},
        {"vsscanf", '-', ""},
        {"wcrtomb", '-', ""},
        {"wcscat", 'a', "--"},
        {"wcschr", '-', ""},
        {"wcscmp", '-', ""},
        {"wcscoll", '-', ""},
        {"wcscpy", 'a', "--"},
        {"wcscspn", '-', ""},
        {"wcsdup", 'o', "-"},
        {"wcsftime", '-', ""},
        {"wcslen", '-', ""},
        {"wcsncat", 'a', "---"},
        {"wcsncmp", '-', ""},
        {"wcsncpy", 'a', "---"},
        {"wcsnlen", '-', ""},
        {"wcspbrk", '-', ""},
        {"wcsrchr", '-', ""},
        {"wcsrtombs", '-', ""},
        {"wcsspn", '-', ""},
        {"wcsstr", '-', ""},
        {"wcstod", '-', ""},
        {"wcstof", '-', ""},
        {"wcstok", '-', ""},
        {"wcstol", '-', ""},
        {"wcstold", '-', ""},
        {"wcstoll", '-', ""},
        {"wcstombs", '-', ""},
        {"wcstoul", '-', ""},
        {"wcstoull", '-', ""},
        {"wctomb", '-', ""},
        {"wmemchr", '-', ""},
        {"wmemcmp", '-', ""},
        {"wmemcpy", 'a', "---"},
        {"wmemmove", 'a', "---"},
        {"wmemset", 'a', "---"},
        {"write", '-', ""},
    };
    if (!fn || ObjIsStatic(fn) || ObjIsDefinition(fn))
        return 0;
    const char *name = ObjName(fn);
    int         low = 0, high = CB_LIBC_ROWS - 1;
    while (low <= high) {
        int middle = (low + high) / 2;
        int order  = strcmp(name, rows[middle].name);
        if (!order)
            return &rows[middle];
        if (order < 0)
            high = middle - 1;
        else
            low = middle + 1;
    }
    return 0;
}

// The function a call names, or NULL for a call through a pointer.
[[cccc::comptime]] Obj *cb_callee(Node *call) {
    Node *callee = CallCallee(call);
    while (NodeKind(callee) == NK_CAST || NodeKind(callee) == NK_ADDR ||
           NodeKind(callee) == NK_DEREF)
        callee = NodeLhs(callee);
    Obj *fn = NodeKind(callee) == NK_VAR ? NodeVarObj(callee) : 0;
    return fn && ObjIsFunction(fn) ? fn : 0;
}

[[cccc::comptime]] Type *cb_function_type(Node *call) {
    Type *type = NodeType(CallCallee(call));
    while (type && TypeKind(type) == TK_PTR)
        type = TypeBase(type);
    return type && (TypeKind(type) == TK_FUNC || TypeKind(type) == TK_BLOCK)
               ? type
               : 0;
}

// Leaves out what a jump buffer's second return would need.
[[cccc::comptime]] bool cb_returns_twice(Obj *fn) {
    if (!fn)
        return false;
    const char *name = ObjName(fn);
    while (*name == '_')
        name++;
    return !strcmp(name, "setjmp") || !strcmp(name, "sigsetjmp") ||
           !strcmp(name, "builtin_setjmp") || !strcmp(name, "vfork");
}

#endif // __CCCC_BORROW_CALLS_H
