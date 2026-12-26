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
// argument, 's' the same but nothing is written, 'i' a pointer inside the first
// argument's memory, 'j' inside the second's, '-' none of these.
// `args`, one letter each: 'f' frees it, 'k' keeps it, 'o' makes the pointer it
// leads to an owner, 'g' may do so with the one there, '-' only uses it, as
// every argument past the last letter.
struct CbLibc {
    const char *name;
    char        result;
    const char *args;
};

#define CB_LIBC_ROWS 338

[[cccc::comptime]] const struct CbLibc *cb_libc(Obj *fn) {
    static const struct CbLibc rows[CB_LIBC_ROWS] = {
        // The bounds casts of <cccc/checked.h>, which have a body.
        {"__cccc_assume_bytes", 's', "-"},
        {"__cccc_assume_range", 's', "-"},
        {"__cccc_cleanup_push", '-', ""},
        {"__cccc_dyn_bytes", 's', "-"},
        {"__cccc_dyn_range", 's', "-"},
        {"access", '-', ""},
        {"aligned_alloc", 'o', "--"},
        {"asprintf", '-', "o-"},
        {"atexit", '-', "k"},
        {"atof", '-', ""},
        {"atoi", '-', ""},
        {"atol", '-', ""},
        {"atoll", '-', ""},
        {"bsearch", 'j', ""},
        {"calloc", 'o', "--"},
        {"chdir", '-', ""},
        {"chmod", '-', ""},
        {"chown", '-', ""},
        {"clearerr", '-', ""},
        {"clock_gettime", '-', ""},
        {"closedir", '-', "f"},
        {"cnd_broadcast", '-', ""},
        {"cnd_destroy", '-', ""},
        {"cnd_init", '-', ""},
        {"cnd_signal", '-', ""},
        {"cnd_timedwait", '-', ""},
        {"cnd_wait", '-', ""},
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
        {"fgets", 'i', ""},
        {"fgetwc", '-', ""},
        {"fgetws", 'i', ""},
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
        {"getcwd", 'i', ""},
        {"getdelim", '-', "g---"},
        {"getenv", '-', ""},
        {"getline", '-', "g--"},
        {"gets", 'i', ""},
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
        {"memchr", 'i', ""},
        {"memcmp", '-', ""},
        {"memcpy", 'a', "---"},
        {"memmem", 'i', ""},
        {"memmove", 'a', "---"},
        {"memset", 'a', "---"},
        {"mkdir", '-', ""},
        {"mkdtemp", '-', ""},
        {"mkstemp", '-', ""},
        {"mktime", '-', ""},
        {"modf", '-', ""},
        {"mtx_destroy", '-', ""},
        {"mtx_init", '-', ""},
        {"mtx_lock", '-', ""},
        {"mtx_timedlock", '-', ""},
        {"mtx_trylock", '-', ""},
        {"mtx_unlock", '-', ""},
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
        {"pthread_attr_destroy", '-', ""},
        {"pthread_attr_getdetachstate", '-', ""},
        {"pthread_attr_getguardsize", '-', ""},
        {"pthread_attr_getinheritsched", '-', ""},
        {"pthread_attr_getschedparam", '-', ""},
        {"pthread_attr_getschedpolicy", '-', ""},
        {"pthread_attr_getscope", '-', ""},
        {"pthread_attr_getstack", '-', ""},
        {"pthread_attr_getstacksize", '-', ""},
        {"pthread_attr_init", '-', ""},
        {"pthread_attr_setdetachstate", '-', ""},
        {"pthread_attr_setguardsize", '-', ""},
        {"pthread_attr_setinheritsched", '-', ""},
        {"pthread_attr_setschedparam", '-', ""},
        {"pthread_attr_setschedpolicy", '-', ""},
        {"pthread_attr_setscope", '-', ""},
        {"pthread_attr_setstack", '-', ""},
        {"pthread_attr_setstacksize", '-', ""},
        {"pthread_barrier_destroy", '-', ""},
        {"pthread_barrier_init", '-', ""},
        {"pthread_barrier_wait", '-', ""},
        {"pthread_barrierattr_destroy", '-', ""},
        {"pthread_barrierattr_getpshared", '-', ""},
        {"pthread_barrierattr_init", '-', ""},
        {"pthread_barrierattr_setpshared", '-', ""},
        {"pthread_cond_broadcast", '-', ""},
        {"pthread_cond_destroy", '-', ""},
        {"pthread_cond_init", '-', ""},
        {"pthread_cond_signal", '-', ""},
        {"pthread_cond_timedwait", '-', ""},
        {"pthread_cond_timedwait_relative_np", '-', ""},
        {"pthread_cond_wait", '-', ""},
        {"pthread_condattr_destroy", '-', ""},
        {"pthread_condattr_getclock", '-', ""},
        {"pthread_condattr_getpshared", '-', ""},
        {"pthread_condattr_init", '-', ""},
        {"pthread_condattr_setclock", '-', ""},
        {"pthread_condattr_setpshared", '-', ""},
        {"pthread_create", '-', "---k"},
        {"pthread_exit", '-', "k"},
        {"pthread_getname_np", '-', ""},
        {"pthread_getschedparam", '-', ""},
        {"pthread_join", '-', ""},
        {"pthread_key_create", '-', ""},
        {"pthread_mutex_destroy", '-', ""},
        {"pthread_mutex_init", '-', ""},
        {"pthread_mutex_lock", '-', ""},
        {"pthread_mutex_timedlock", '-', ""},
        {"pthread_mutex_trylock", '-', ""},
        {"pthread_mutex_unlock", '-', ""},
        {"pthread_mutexattr_destroy", '-', ""},
        {"pthread_mutexattr_getprotocol", '-', ""},
        {"pthread_mutexattr_getpshared", '-', ""},
        {"pthread_mutexattr_gettype", '-', ""},
        {"pthread_mutexattr_init", '-', ""},
        {"pthread_mutexattr_setprotocol", '-', ""},
        {"pthread_mutexattr_setpshared", '-', ""},
        {"pthread_mutexattr_settype", '-', ""},
        {"pthread_once", '-', ""},
        {"pthread_rwlock_destroy", '-', ""},
        {"pthread_rwlock_init", '-', ""},
        {"pthread_rwlock_rdlock", '-', ""},
        {"pthread_rwlock_timedrdlock", '-', ""},
        {"pthread_rwlock_timedwrlock", '-', ""},
        {"pthread_rwlock_tryrdlock", '-', ""},
        {"pthread_rwlock_trywrlock", '-', ""},
        {"pthread_rwlock_unlock", '-', ""},
        {"pthread_rwlock_wrlock", '-', ""},
        {"pthread_rwlockattr_destroy", '-', ""},
        {"pthread_rwlockattr_getpshared", '-', ""},
        {"pthread_rwlockattr_init", '-', ""},
        {"pthread_rwlockattr_setpshared", '-', ""},
        {"pthread_setcancelstate", '-', ""},
        {"pthread_setcanceltype", '-', ""},
        {"pthread_setname_np", '-', ""},
        {"pthread_setschedparam", '-', ""},
        {"pthread_setspecific", '-', "-k"},
        {"pthread_spin_destroy", '-', ""},
        {"pthread_spin_init", '-', ""},
        {"pthread_spin_lock", '-', ""},
        {"pthread_spin_trylock", '-', ""},
        {"pthread_spin_unlock", '-', ""},
        {"putc", '-', ""},
        {"putenv", '-', "k"},
        {"puts", '-', ""},
        {"pwrite", '-', ""},
        {"qsort", '-', ""},
        {"read", '-', ""},
        {"readdir", 'i', ""},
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
        {"stpcpy", 'i', ""},
        {"stpncpy", 'i', ""},
        {"strcasecmp", '-', ""},
        {"strcat", 'a', "--"},
        {"strchr", 'i', ""},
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
        {"strpbrk", 'i', ""},
        {"strrchr", 'i', ""},
        {"strsep", '-', ""},
        {"strspn", '-', ""},
        {"strstr", 'i', ""},
        {"strtod", '-', ""},
        {"strtof", '-', ""},
        {"strtok", 'i', ""},
        {"strtok_r", 'i', ""},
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
        {"thrd_join", '-', ""},
        {"thrd_sleep", '-', ""},
        {"time", '-', ""},
        {"timespec_get", '-', ""},
        {"tmpfile", 'o', ""},
        {"truncate", '-', ""},
        {"tsearch", '-', "kk-"},
        {"tss_create", '-', ""},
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
        {"wcschr", 'i', ""},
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
        {"wcspbrk", 'i', ""},
        {"wcsrchr", 'i', ""},
        {"wcsrtombs", '-', ""},
        {"wcsspn", '-', ""},
        {"wcsstr", 'i', ""},
        {"wcstod", '-', ""},
        {"wcstof", '-', ""},
        {"wcstok", 'i', ""},
        {"wcstol", '-', ""},
        {"wcstold", '-', ""},
        {"wcstoll", '-', ""},
        {"wcstombs", '-', ""},
        {"wcstoul", '-', ""},
        {"wcstoull", '-', ""},
        {"wctomb", '-', ""},
        {"wmemchr", 'i', ""},
        {"wmemcmp", '-', ""},
        {"wmemcpy", 'a', "---"},
        {"wmemmove", 'a', "---"},
        {"wmemset", 'a', "---"},
        {"write", '-', ""},
    };
    if (!fn || ObjIsStatic(fn))
        return 0;
    const char *name = ObjName(fn);
    if (ObjIsDefinition(fn) && strncmp(name, "__cccc_", 7))
        return 0;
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

struct CbTypes {
    struct CbMap owns; // what cb_type_owns has answered: 1 no, 2 yes
    struct CbMap open; // the structs that had no members then
};

[[cccc::comptime]] struct CbTypes *cb_types(void) {
    static struct CbTypes types;
    return &types;
}

// Forgets the answers if a REPL entry has since completed a struct.
[[cccc::comptime]] void cb_types_begin(void) {
    struct CbTypes *t     = cb_types();
    bool            stale = false;
    for (int i = 0; !stale && t->open.key && i <= t->open.mask; i++)
        stale = t->open.key[i] &&
                StructMemberCount((Type *)t->open.key[i]) > 0;
    if (!stale)
        return;
    free(t->owns.key);
    free(t->owns.value);
    free(t->open.key);
    free(t->open.value);
    memset(t, 0, sizeof *t);
}

// Whether an object of this type owns something, itself or through what it
// points to. `const` holds for all that is reached through it. `seen` has the
// structs already looked at, by their first member.
[[cccc::comptime]] bool cb_owns(Type *type, struct CbMap *seen) {
    while (type && (TypeKind(type) == TK_ARRAY || TypeKind(type) == TK_VLA))
        type = TypeBase(type);
    if (!type || (TypeKind(type) != TK_STRUCT && TypeKind(type) != TK_UNION))
        return false;
    int count = StructMemberCount(type);
    if (count <= 0) {
        if (!cb_map_get(&cb_types()->open, type))
            cb_map_add(&cb_types()->open, type, 1);
        return false;
    }
    if (cb_map_get(seen, StructMemberAt(type, 0)))
        return false;
    cb_map_add(seen, StructMemberAt(type, 0), 1);
    for (int i = 0; i < count; i++) {
        Member *m     = StructMemberAt(type, i);
        Type   *inner = MemberType(m);
        if (MemberHasAttr(m, "owned"))
            return true;
        while (inner && TypeKind(inner) == TK_PTR) {
            inner = TypeBase(inner);
            if (TypeIsConst(inner))
                inner = 0;
        }
        if (cb_owns(inner, seen))
            return true;
    }
    return false;
}

[[cccc::comptime]] bool cb_type_owns(Type *type) {
    while (type && (TypeKind(type) == TK_ARRAY || TypeKind(type) == TK_VLA))
        type = TypeBase(type);
    if (!type || (TypeKind(type) != TK_STRUCT && TypeKind(type) != TK_UNION) ||
        StructMemberCount(type) <= 0)
        return false;
    const void *key    = StructMemberAt(type, 0);
    int         answer = cb_map_get(&cb_types()->owns, key);
    if (answer)
        return answer == 2;
    struct CbMap seen = {0};
    bool         owns = cb_owns(type, &seen);
    if (owns)
        cb_map_add(&cb_types()->owns, key, 2);
    // What a struct that owns nothing leads to owns nothing either.
    for (int i = 0; !owns && i <= seen.mask; i++)
        if (seen.key[i] && !cb_map_get(&cb_types()->owns, seen.key[i]))
            cb_map_add(&cb_types()->owns, seen.key[i], 1);
    free(seen.key);
    free(seen.value);
    return owns;
}

// Whether a pointer to `to` may point into memory declared as `type`.
[[cccc::comptime]] bool cb_type_has(Type *type, Type *to) {
    bool array = false;
    for (; TypeKind(type) == TK_ARRAY || TypeKind(type) == TK_VLA;
         type = TypeBase(type))
        array = true;
    while (TypeKind(to) == TK_ARRAY || TypeKind(to) == TK_VLA)
        to = TypeBase(to);
    int kind = TypeKind(type), want = TypeKind(to);
    // Bytes may hold any object, and any object may be read as bytes.
    if (want == TK_VOID || want == TK_CHAR || (array && kind == TK_CHAR))
        return true;
    if (kind != TK_STRUCT && kind != TK_UNION)
        return kind == want &&
               (kind != TK_PTR || cb_type_has(TypeBase(type), TypeBase(to)));
    int count = StructMemberCount(type);
    if (kind == want && count > 0 && StructMemberCount(to) > 0 &&
        StructMemberAt(type, 0) == StructMemberAt(to, 0))
        return true;
    for (int i = 0; i < count; i++)
        if (cb_type_has(MemberType(StructMemberAt(type, i)), to))
            return true;
    return false;
}

// Whether a call may free what an argument owns: `param` is its parameter's
// type, or NULL when nothing declares one.
[[cccc::comptime]] bool cb_may_change(Type *param, Node *arg) {
    while (NodeKind(arg) == NK_CAST)
        arg = NodeLhs(arg);
    Type *type = param ? param : NodeType(arg);
    if (type && TypeKind(type) == TK_PTR &&
        TypeKind(TypeBase(type)) == TK_VOID && !TypeIsConst(TypeBase(type)))
        type = NodeType(arg);
    while (type && TypeKind(type) == TK_PTR) {
        type = TypeBase(type);
        if (TypeIsConst(type))
            return false;
    }
    return cb_type_owns(type);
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
