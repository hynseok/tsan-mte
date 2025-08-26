# Toolchain
LLVM_INSTALL_DIR := /home/ubuntu/llvm-project/install
LLVM_CONFIG      := $(LLVM_INSTALL_DIR)/bin/llvm-config
LLVM_OPT         := $(LLVM_INSTALL_DIR)/bin/opt
CLANG            := $(LLVM_INSTALL_DIR)/bin/clang
CLANGXX          := $(LLVM_INSTALL_DIR)/bin/clang++
CC               := $(CLANG)
CXX              := $(CLANGXX)
AR               := ar
RM               := rm -rf
TSAN_CC          ?= /usr/bin/clang

# Project directory
SRC_DIR  := src
TEST_DIR := test
BIN_DIR  := bin

# Flags
LLVM_CXXFLAGS := $(shell $(LLVM_CONFIG) --cxxflags)
CFLAGS        ?= -O3
CXXFLAGS      ?= -O3 -std=c++17
MTE_FLAGS     := -march=armv8.5-a+memtag
LDFLAGS_COMMON := -lpthread -ldl
PASS_PIPELINE ?= race-instrumentation

# LLVM pass
PASS_SRC := $(SRC_DIR)/llvm-passes/RaceInstrumentationPass.cpp
PASS_SO  := $(BIN_DIR)/RaceInstrumentationPass.so

# Runtime
RUNTIME_SRC := $(SRC_DIR)/tsan_mte_rt.c
RUNTIME_SO  := $(BIN_DIR)/libtsan_mte_rt.so
RUNTIME_OBJ := $(BIN_DIR)/tsan_mte_rt.o
RUNTIME_A   := $(BIN_DIR)/libtsan_mte_rt.a

# Test app
TEST_APP_SRC              := $(TEST_DIR)/test.c
TEST_APP_LL               := $(BIN_DIR)/test.ll
TEST_APP_INSTRUMENTED_LL  := $(BIN_DIR)/test.instrumented.ll
TEST_APP_BIN              := $(BIN_DIR)/test

# Phony
.PHONY: all clean test run run-preload

# all(default): Pass + Runtime(shared/static) + Test
all: $(PASS_SO) $(RUNTIME_SO) $(RUNTIME_A) $(TEST_APP_BIN)

# Build rules
$(BIN_DIR):
	@mkdir -p $(BIN_DIR)

# Pass plugin
$(PASS_SO): $(PASS_SRC) | $(BIN_DIR)
	@echo "Compiling LLVM Pass (plugin)"
	$(CXX) -fPIC -shared $(LLVM_CXXFLAGS) $(CXXFLAGS) $(PASS_SRC) -o $(PASS_SO)

# Runtime: shared
$(RUNTIME_SO): $(RUNTIME_SRC) | $(BIN_DIR)
	@echo "Compiling runtime (shared)"
	$(CC) $(CFLAGS) -fPIC -shared $(MTE_FLAGS) $(RUNTIME_SRC) -o $(RUNTIME_SO) $(LDFLAGS_COMMON)

# Runtime: static
$(RUNTIME_OBJ): $(RUNTIME_SRC) | $(BIN_DIR)
	@echo "Compiling runtime (static obj)"
	$(CC) $(CFLAGS) $(MTE_FLAGS) -c $(RUNTIME_SRC) -o $(RUNTIME_OBJ)

$(RUNTIME_A): $(RUNTIME_OBJ) | $(BIN_DIR)
	@echo "Archiving $(notdir $(RUNTIME_A))"
	$(AR) rcs $(RUNTIME_A) $(RUNTIME_OBJ)

# Test: IR emit -> instrument -> link
$(TEST_APP_LL): $(TEST_APP_SRC) | $(BIN_DIR)
	@echo "Emitting LLVM IR -> $(notdir $@)"
	$(CC) -S -emit-llvm $(CFLAGS) $(TEST_APP_SRC) -o $@

$(TEST_APP_INSTRUMENTED_LL): $(TEST_APP_LL) $(PASS_SO) | $(BIN_DIR)
	@echo "Instrumenting with pass '$(PASS_PIPELINE)' -> $(notdir $@)"
	$(LLVM_OPT) -load-pass-plugin=$(PASS_SO) -passes=$(PASS_PIPELINE) -S $< -o $@

$(TEST_APP_BIN): $(TEST_APP_INSTRUMENTED_LL) $(RUNTIME_A) | $(BIN_DIR)
	@echo "Linking test (static runtime)"
	$(CC) $(CFLAGS) $(TEST_APP_INSTRUMENTED_LL) -o $@ $(RUNTIME_A) $(LDFLAGS_COMMON)

# Test: Convenience targets
test: all
	@echo "\n--- Running test (linked runtime) ---"
	$(TEST_APP_BIN)

# Run
run-preload: $(TEST_APP_BIN) $(RUNTIME_SO)
	@echo "\n--- Running test with LD_PRELOAD ---"
	LD_LIBRARY_PATH=$(PWD)/$(BIN_DIR) LD_PRELOAD=$(PWD)/$(RUNTIME_SO) $(TEST_APP_BIN)

run: test

# Clean
clean:
	@echo "Cleaning..."
	$(RM) $(BIN_DIR)