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
HEADERS := $(wildcard include/*.h include/*/*.h)
SHIMS := $(wildcard src/shims/*/*.c src/stdlib/wide_bitint/*.c src/stdlib/c23_math/*.c src/stdlib/c23_mem/*.c src/stdlib/c23_strtol/*.c src/stdlib/c23_wcstol/*.c)
SRC_DIRS := src src/stdlib src/core src/cccc vendor
SRCS := $(filter-out src/core/ops.c, $(wildcard $(addsuffix /*.c,$(SRC_DIRS))))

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

CFLAGS += -Isrc -Isrc/core -Isrc/cccc -Ivendor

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
FFI_CFLAGS := -O2 -g -w -Isrc/ffi -I$(FFI_DIR)/include -I$(FFI_DIR)/src/$(FFI_ARCH)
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
BT_CFLAGS := -O2 -g -std=c11 -Wno-unused-parameter -Wno-unused-variable \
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

.PHONY: default
default: cccc$(EXE)

cccc$(EXE): $(SRCS) src/core/ops.c $(wildcard $(addsuffix /*.h,$(SRC_DIRS))) $(HEADERS) $(SHIMS) $(FFI_LIB) $(BT_LIB)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(FFI_LIB) $(BT_LIB) $(LDFLAGS)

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
