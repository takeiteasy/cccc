# Makefile -- builds ./cccc, the one compiler binary.
#
#   make                       # produce ./cccc (one pass, no generators)
#   ./cccc build build.c       # everything else: test, clean, sanitizers,
#                              # afl, bench, profile-*, the Linux Colima
#                              # targets, ...
#   ./cccc build build.c --list
#
# Optional features are detected here:
#   libbacktrace   vendor/libbacktrace submodule (CCCC_HAS_BACKTRACE=0 opts out)
#   curl           opt-in: CCCC_HAS_CURL=1 (same variable as build.c)
# libffi and the REPL line editor are vendored, so a fresh clone with a system
# `cc` always produces a working compiler.

CC ?= cc
PKG_CONFIG ?= pkg-config

EXE :=
ifeq ($(OS),Windows_NT)
	EXE := .exe
endif
UNAME_S := $(shell uname -s)

# Every bundled header and native build shim chunk is embedded into the binary
# (src/core/std_table.c, src/core/shim_table.c), so an edit to any of them relinks.
HEADERS := $(wildcard include/*.h include/*/*.h include/*/*/*.h)
SHIMS := $(wildcard src/shims/*/*.c src/stdlib/wide_bitint/*.c src/stdlib/c23_math/*.c src/stdlib/c23_mem/*.c src/stdlib/c23_strtol/*.c src/stdlib/c23_wcstol/*.c src/stdlib/overflow/*.c)
SRC_DIRS := src src/stdlib src/core src/cccc vendor
# The core (src/core, src/stdlib) is its own archive, built without the
# src/cccc include root; the binary is the remaining sources plus that archive.
# `make lib MINIMAL=1` builds the embedding variant instead (parser and VM only):
# no serializer, safety detectors, debugger engine or libbacktrace, and the
# stubs that stand in for them. The `cccc` binary needs the full core.
MINIMAL ?= 0
CORE_SRCS := $(filter-out src/core/ops.c, $(wildcard src/core/*.c src/stdlib/*.c))
ifeq ($(MINIMAL),1)
CORE_SRCS := $(filter-out $(wildcard src/core/serialize_*.c) src/core/shim_table.c src/core/safety_heap.c src/core/safety_stack.c src/core/debug.c, $(CORE_SRCS))
else
CORE_SRCS := $(filter-out src/core/minimal_stubs.c, $(CORE_SRCS))
endif
SRCS := $(wildcard src/cccc/*.c vendor/*.c)

# MODE=release optimizes the binary itself (mirrors build.c's release target).
MODE ?= debug

# gcc 13 only knows -std=c2x.
CSTD := $(shell $(CC) -std=c23 -x c -E /dev/null >/dev/null 2>&1 && echo c23 || echo c2x)
ifeq ($(MODE),release)
CFLAGS := -Wall -Wframe-larger-than=131072 -O2 -g -DNDEBUG -std=$(CSTD) -Wno-deprecated-declarations -Wno-switch -pthread
else
CFLAGS := -Wall -Wframe-larger-than=131072 -O0 -g -std=$(CSTD) -Wno-deprecated-declarations -Wno-switch -pthread
endif
LDFLAGS := -pthread

ifeq ($(UNAME_S),Darwin)
	LDFLAGS += -framework CoreServices
else
	CFLAGS += -fgnu89-inline -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L
	LDFLAGS += -lm
endif

CFLAGS += -Isrc/core -Isrc/cccc -Ivendor

# libffi (native FFI calls): vendor/libffi plus the hand-written config in
# src/ffi/. Built into build/libffi/libffi.a.
FFI_DIR := vendor/libffi
FFI_OUT := build/libffi
FFI_ARCH := $(if $(filter x86_64 amd64,$(shell uname -m)),x86,aarch64)
FFI_SRCS := $(addprefix $(FFI_DIR)/src/,prep_cif.c types.c raw_api.c java_raw_api.c closures.c tramp.c debug.c)
ifeq ($(FFI_ARCH),x86)
FFI_SRCS += $(addprefix $(FFI_DIR)/src/x86/,ffi64.c ffiw64.c unix64.S win64.S)
else
FFI_SRCS += $(addprefix $(FFI_DIR)/src/aarch64/,ffi.c sysv.S)
endif
FFI_OBJS := $(addsuffix .o,$(basename $(patsubst $(FFI_DIR)/%,$(FFI_OUT)/%,$(FFI_SRCS))))
FFI_CFLAGS := -O2 -g -w -fPIC -Isrc/ffi -I$(FFI_DIR)/include -I$(FFI_DIR)/src/$(FFI_ARCH)
ifneq ($(UNAME_S),Darwin)
	FFI_CFLAGS += -D_GNU_SOURCE
endif
FFI_LIB := $(FFI_OUT)/libffi.a
CFLAGS += -Isrc/ffi -I$(FFI_DIR)/include -I$(FFI_DIR)/src/$(FFI_ARCH)

# Opt-in libcurl (URL includes).
ifneq ($(filter-out 0,$(CCCC_HAS_CURL)),)
	CFLAGS += -DCCCC_HAS_CURL=1 $(shell $(PKG_CONFIG) --cflags libcurl 2>/dev/null)
	LDFLAGS += $(or $(shell $(PKG_CONFIG) --libs libcurl 2>/dev/null),-lcurl)
endif

# --version stamp; absent in release tarballs (no .git).
GIT_DESC := $(shell git describe --tags --always --dirty 2>/dev/null)
ifneq ($(GIT_DESC),)
	CFLAGS += -DCCCC_GIT_DESC='"$(GIT_DESC)"'
endif

# libbacktrace (nicer crash traces): vendor/libbacktrace plus the hand-written
# config in src/backtrace/. Built into build/libbacktrace.a.
BT_DIR := vendor/libbacktrace
BT_OUT := build/libbacktrace
ifneq ($(CCCC_HAS_BACKTRACE),0)
ifneq ($(wildcard $(BT_DIR)/backtrace.c),)
BT_FMT := $(if $(filter Darwin,$(UNAME_S)),macho,elf)
BT_SRCS := $(addsuffix .c,$(addprefix $(BT_DIR)/,backtrace atomic dwarf fileline mmap mmapio posix print simple sort state $(BT_FMT)))
BT_OBJS := $(patsubst $(BT_DIR)/%.c,$(BT_OUT)/%.o,$(BT_SRCS))
BT_CFLAGS := -O2 -g -std=c11 -fPIC -Wno-unused-parameter -Wno-unused-variable \
	-Wno-missing-field-initializers -Wno-shift-count-overflow \
	-Wno-implicit-function-declaration -Wno-deprecated-declarations \
	-Isrc/backtrace -I$(BT_DIR)
ifneq ($(UNAME_S),Darwin)
	BT_CFLAGS += -D_GNU_SOURCE
endif
CFLAGS += -DCCCC_HAS_BACKTRACE=1 -Isrc/backtrace -I$(BT_DIR)
BT_LIB := $(BT_OUT)/libbacktrace.a
endif
endif

ifeq ($(MINIMAL),1)
CORE_OUT := build/core_min
CORE_LIB := build/libcccc_core_min.a
CORE_CFLAGS = $(filter-out -Isrc/cccc -DCCCC_HAS_BACKTRACE=1,$(CFLAGS)) -DCCCC_MINIMAL=1
else
CORE_OUT := build/core
CORE_LIB := build/libcccc_core.a
CORE_CFLAGS = $(filter-out -Isrc/cccc,$(CFLAGS))
endif
CORE_OBJS := $(patsubst %.c,$(CORE_OUT)/%.o,$(CORE_SRCS))
# `make comptime`: the comptime engine, for hosts that call cc_enable_comptime.
# `make shared COMPTIME=1` puts it inside the shared library.
COMPTIME ?= 0
COMPTIME_SRCS := $(addprefix src/cccc/,macros.c reflection.c syntax.c comptime_args.c comptime_policy.c comptime_unit.c std_headers.c)
COMPTIME_LIB := build/libcccc_comptime.a
COMPTIME_OBJS := $(patsubst %.c,$(CORE_OUT)_comptime/%.o,$(COMPTIME_SRCS))
COMPTIME_PIC_OBJS := $(patsubst %.c,$(CORE_OUT)_comptime_pic/%.o,$(COMPTIME_SRCS))
# `make shared`: the core with libffi and libbacktrace inside, exporting what
# cccc.h declares.
PIC_OBJS := $(patsubst %.c,$(CORE_OUT)_pic/%.o,$(CORE_SRCS))
ifeq ($(COMPTIME),1)
ifeq ($(MINIMAL),1)
$(error COMPTIME=1 needs the full core, not MINIMAL=1)
endif
PIC_OBJS := $(filter-out $(CORE_OUT)_pic/src/core/no_comptime.o,$(PIC_OBJS)) $(COMPTIME_PIC_OBJS)
endif
ifeq ($(UNAME_S),Darwin)
SHARED_LIB := $(CORE_LIB:.a=.dylib)
SHARED_LDFLAGS := -dynamiclib -install_name @rpath/$(notdir $(SHARED_LIB)) -Wl,-exported_symbol,_cc_*
else
SHARED_LIB := $(CORE_LIB:.a=.so)
SHARED_LDFLAGS := -shared -Wl,--exclude-libs,ALL
endif
ALL_HDRS := $(wildcard $(addsuffix /*.h,$(SRC_DIRS)))

.PHONY: default lib shared comptime
default: $(if $(filter 1,$(MINIMAL)),$(CORE_LIB),cccc$(EXE))
lib: $(CORE_LIB)
shared: $(SHARED_LIB)
comptime: $(COMPTIME_LIB)

$(CORE_OBJS): $(CORE_OUT)/%.o: %.c $(ALL_HDRS) src/core/ops.c src/core/posix_consts.inc
	@mkdir -p $(dir $@)
	$(CC) $(CORE_CFLAGS) -c -o $@ $<

$(filter $(CORE_OUT)_pic/%,$(PIC_OBJS)): $(CORE_OUT)_pic/%.o: %.c $(ALL_HDRS) src/core/ops.c src/core/posix_consts.inc
	@mkdir -p $(dir $@)
	$(CC) $(CORE_CFLAGS) -fPIC -fvisibility=hidden -c -o $@ $<

$(COMPTIME_OBJS): $(CORE_OUT)_comptime/%.o: %.c $(ALL_HDRS) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<

$(COMPTIME_PIC_OBJS): $(CORE_OUT)_comptime_pic/%.o: %.c $(ALL_HDRS) $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -fPIC -fvisibility=hidden -c -o $@ $<

$(COMPTIME_LIB): $(COMPTIME_OBJS)
	@rm -f $@
	$(AR) rcs $@ $^

$(CORE_OUT)/src/core/std_table.o $(CORE_OUT)_pic/src/core/std_table.o: $(HEADERS)
$(CORE_OUT)/src/core/shim_table.o $(CORE_OUT)_pic/src/core/shim_table.o: $(SHIMS)
src/cccc/std_headers.c: $(HEADERS)

$(CORE_LIB): $(CORE_OBJS)
	@rm -f $@
	$(AR) rcs $@ $^

$(SHARED_LIB): $(PIC_OBJS) $(FFI_LIB) $(if $(filter 1,$(MINIMAL)),,$(BT_LIB))
	$(CC) $(SHARED_LDFLAGS) -o $@ $^ $(LDFLAGS)

cccc$(EXE): $(SRCS) $(ALL_HDRS) $(HEADERS) $(CORE_LIB) $(FFI_LIB) $(BT_LIB)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(CORE_LIB) $(FFI_LIB) $(BT_LIB) $(LDFLAGS)

$(FFI_OUT)/%.o: $(FFI_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(FFI_CFLAGS) -c -o $@ $<

$(FFI_OUT)/%.o: $(FFI_DIR)/%.S
	@mkdir -p $(dir $@)
	$(CC) $(FFI_CFLAGS) -c -o $@ $<

$(FFI_LIB): $(FFI_OBJS) src/ffi/ffi.h src/ffi/fficonfig.h
	$(AR) rcs $@ $(FFI_OBJS)

$(BT_OUT)/%.o: $(BT_DIR)/%.c
	@mkdir -p $(BT_OUT)
	$(CC) $(BT_CFLAGS) -c -o $@ $<

$(BT_OUT)/libbacktrace.a: $(BT_OBJS)
	$(AR) rcs $@ $^
