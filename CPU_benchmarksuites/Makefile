# Supports both make at the repository root and make -C CPU_benchmarksuites.
SUITE := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
ROOT := $(SUITE)/..
BIN ?= $(SUITE)/bin
CXX ?= g++
CXXFLAGS ?= -O2 -std=c++17 -Wall -Wextra
CPPFLAGS += -I$(ROOT)/include
HDR := $(wildcard $(ROOT)/include/*.hpp)
ifeq ($(OS),Windows_NT)
EXE := .exe
LDLIBS += -lpsapi
endif

.PHONY: all tests bench tests_fast tests_asan check clean
all: tests bench
tests: $(BIN)/tests$(EXE)
bench: $(BIN)/bench$(EXE)
tests_fast: $(BIN)/tests_fast$(EXE)
tests_asan: $(BIN)/tests_asan$(EXE)

$(BIN):
	mkdir -p "$@"

$(BIN)/tests$(EXE): $(SUITE)/tests/tests.cpp $(HDR) | $(BIN)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o "$@" "$<" $(LDLIBS)

$(BIN)/tests_fast$(EXE): $(SUITE)/tests/tests_fast.cpp $(HDR) | $(BIN)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -o "$@" "$<" $(LDLIBS)

$(BIN)/bench$(EXE): $(ROOT)/src/bench.cpp $(HDR) | $(BIN)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -march=native -o "$@" "$<" $(LDLIBS)

$(BIN)/tests_asan$(EXE): $(SUITE)/tests/tests.cpp $(HDR) | $(BIN)
	$(CXX) $(CPPFLAGS) -O1 -g -std=c++17 -fsanitize=address,undefined -o "$@" "$<" $(LDLIBS)

check: tests
	"$(BIN)/tests$(EXE)" 3

clean:
	rm -f "$(BIN)/tests$(EXE)" "$(BIN)/bench$(EXE)" "$(BIN)/tests_fast$(EXE)" "$(BIN)/tests_asan$(EXE)"
