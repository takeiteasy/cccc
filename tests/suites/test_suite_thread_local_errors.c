// CCCC_FLAGS: --testing
// CCCC_NATIVE_SKIP: negative (error=) tests
// Suite: a thread-local's address is not a constant, and every declaration of
// a thread-local says so.

#include <cccc/testing.h>
#pragma cccc suite begin "thread_local_errors"

_Thread_local int tls_int = 4;
_Thread_local int tls_arr[2];
_Thread_local struct {
    int a, b;
} tls_pair;
int plain_int;

[[cccc::test(error = "not a compile-time constant (address of thread-local)")]]
void test_static_address_of_thread_local(void) {
    static int *p = &tls_int;
}

[[cccc::test(error = "not a compile-time constant (address of thread-local)")]]
void test_static_thread_local_array_decay(void) {
    static int *p = tls_arr;
}

[[cccc::test(error = "not a compile-time constant (address of thread-local)")]]
void test_static_thread_local_element(void) {
    static int *p = &tls_arr[1];
}

[[cccc::test(error = "not a compile-time constant (address of thread-local)")]]
void test_static_thread_local_member(void) {
    static int *p = &tls_pair.b;
}

[[cccc::test(error = "non-thread-local declaration of 'tls_int' follows thread-local declaration")]]
void test_plain_redeclaration_of_thread_local(void) {
    extern int tls_int;
}

[[cccc::test(error = "thread-local declaration of 'plain_int' follows non-thread-local declaration")]]
void test_thread_local_redeclaration_of_plain(void) {
    extern _Thread_local int plain_int;
}

#pragma cccc suite end
