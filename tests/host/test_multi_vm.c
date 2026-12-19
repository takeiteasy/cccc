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

// Host-side regression test: links directly against the compiler
// sources, like src/cccc/fuzzing.c does, instead of going through the guest
// .c/exit-code-42 protocol used by the other tests.
//
// file_no / embedded_file_no used to be
// function-local statics in tokenize.c, so they outlived any single
// VirtualMachine and kept indexing into the *next* VM's freshly-zeroed
// vm->compiler.input_files array -- leaving the low indices as
// uninitialized heap garbage. This constructs two VirtualMachine
// instances sequentially in one process and asserts the second VM's
// state is well-formed and independent of the first.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"
#include "comptime_policy.h"

#include <stdio.h>
#include <string.h>

static int failed = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL (%s:%d): ", __FILE__, __LINE__);             \
            fprintf(stderr, __VA_ARGS__);                                      \
            fprintf(stderr, "\n");                                             \
            failed = 1;                                                        \
        }                                                                      \
    } while (0)

static void write_file(const char *path, const char *contents) {
    FILE *f = fopen(path, "w");
    fputs(contents, f);
    fclose(f);
}

int main(void) {
    const char *file_a = "/tmp/cccc_host_test_multi_vm_a.c";
    const char *file_b = "/tmp/cccc_host_test_multi_vm_b.c";
    const char *file_c = "/tmp/cccc_host_test_multi_vm_c.c";
    write_file(file_a, "int a;\n");
    write_file(file_b, "int b;\n");
    write_file(file_c, "int c;\n");

    // The VMs are static so main's frame stays under -Wframe-larger-than.
    static VirtualMachine vm1, vm2, vm3, vm4, vm5, vm6;

    // First VM: tokenize three files, advancing file_no to 3.
    cc_init(&vm1, 0);
    tokenize_file(&vm1, (char *)file_a, true);
    tokenize_file(&vm1, (char *)file_b, true);
    tokenize_file(&vm1, (char *)file_c, true);
    CHECK(vm1.compiler.file_no == 3, "vm1.compiler.file_no = %d, expected 3",
          vm1.compiler.file_no);
    cc_destroy(&vm1);

    // Second, independent VM in the same process: file_no and input_files
    // must start fresh, not continue from vm1's counters.
    cc_init(&vm2, 0);
    tokenize_file(&vm2, (char *)file_a, true);

    CHECK(vm2.compiler.file_no == 1,
          "vm2.compiler.file_no = %d, expected 1 (counter leaked across VMs)",
          vm2.compiler.file_no);
    CHECK(vm2.compiler.input_files != NULL &&
              vm2.compiler.input_files[0] != NULL,
          "vm2.compiler.input_files[0] missing");
    if (vm2.compiler.input_files && vm2.compiler.input_files[0]) {
        CHECK(strcmp(vm2.compiler.input_files[0]->name, file_a) == 0,
              "vm2.compiler.input_files[0]->name = %s, expected %s",
              vm2.compiler.input_files[0]->name, file_a);
    }
    CHECK(vm2.compiler.input_files != NULL &&
              vm2.compiler.input_files[1] == NULL,
          "vm2.compiler.input_files[1] should be the NULL sentinel");
    cc_destroy(&vm2);

    // Third VM: embedded_file_no must also start fresh.
    cc_init(&vm3, 0);
    tokenize_string(&vm3, "<embed1>", "int x;\n");
    CHECK(vm3.compiler.embedded_file_no == 1,
          "vm3.compiler.embedded_file_no = %d, expected 1",
          vm3.compiler.embedded_file_no);
    cc_destroy(&vm3);

    // The comptime handle and host-pointer registries belong to one VM; only
    // the addresses of `handle` and `host` are used as keys.
    int handle = 0, host = 0;
    cc_init(&vm4, 0);
    cc_init(&vm5, 0);
    cccc_comptime_handle_add(&vm4, &handle, CC_H_NODE);
    cccc_comptime_host_ptr_add(&vm4, &host);
    CHECK(cccc_comptime_handle_ok(&vm4, &handle, CC_H_NODE),
          "vm4 does not know its own handle");
    CHECK(!cccc_comptime_handle_ok(&vm4, &handle, CC_H_TYPE),
          "a handle matched the wrong kind");
    CHECK(!cccc_comptime_handle_ok(&vm5, &handle, CC_H_NODE),
          "vm5 accepted a handle only vm4 handed out");
    CHECK(!cccc_comptime_host_ptr_take(&vm5, &host),
          "vm5 took a host pointer only vm4 registered");
    CHECK(cccc_comptime_host_ptr_take(&vm4, &host),
          "vm4 lost its host pointer");
    CHECK(!cccc_comptime_host_ptr_take(&vm4, &host),
          "a taken host pointer was taken twice");
    cc_destroy(&vm4);
    cc_destroy(&vm5);

    cc_init(&vm6, 0);
    CHECK(!cccc_comptime_handle_ok(&vm6, &handle, CC_H_NODE),
          "a new VM inherited a destroyed VM's handle");
    cc_destroy(&vm6);

    if (!failed)
        printf("PASS: file_no/embedded_file_no reset per-VM; input_files "
               "well-formed across instances; comptime registries per-VM\n");

    return failed;
}
