CXX ?= g++
CXXFLAGS ?= -O2 -Wall -Wextra -Wpedantic
CPPFLAGS ?=
# SafeEmbeddedLibrary is required; by default it sits next to this repository.
SEL_DIR ?= ../SafeEmbeddedLibrary
SEL_INC := -I$(SEL_DIR)/include
LDFLAGS ?=
LDLIBS ?=

.PHONY: all test clean
all: tinyforth

tinyforth: TinyForth-main.cpp TinyForth.hpp
	$(CXX) $(CPPFLAGS) -std=c++23 $(SEL_INC) $(CXXFLAGS) -fno-exceptions -fno-rtti $(LDFLAGS) TinyForth-main.cpp -o $@ $(LDLIBS)

tests/create: tests/create.cpp TinyForth.hpp
	$(CXX) $(CPPFLAGS) -std=c++23 $(SEL_INC) $(CXXFLAGS) -fno-exceptions -fno-rtti $(LDFLAGS) $< -o $@ $(LDLIBS)

tests/trie: tests/trie.cpp TinyForth.hpp
	$(CXX) $(CPPFLAGS) -std=c++23 $(SEL_INC) $(CXXFLAGS) -fno-exceptions -fno-rtti $(LDFLAGS) $< -o $@ $(LDLIBS)

tests/execution: tests/execution.cpp TinyForth.hpp
	$(CXX) $(CPPFLAGS) -std=c++23 $(SEL_INC) $(CXXFLAGS) -fno-exceptions -fno-rtti $(LDFLAGS) $< -o $@ $(LDLIBS)

test: tinyforth tests/create tests/trie tests/execution
	@./tests/create
	@./tests/trie
	@./tests/execution
	@set -e; result=$$(echo "42 CONSTANT A 17 CONSTANT B VARIABLE X A B + X ! X @ . CREATE T 11 , 22 , T CELL+ @ ." | ./tinyforth TinyForth-core.fth -); test "$$result" = "59 22 "
	@set -e; result=$$(printf '5 QUAD . CR\n' | ./tinyforth TinyForth-core.fth -); test "$$result" = '625 '
	@set -e; result=$$(printf ': SQUARE DUP * ;\n5\nSQUARE .\n' | ./tinyforth); printf '%s\n' "$$result" | grep -Fq 'forth> 25 ok'
	@set -e; result=$$(printf '123 4 ! 4 @ .\n' | ./tinyforth -); test "$$result" = '123 '
	@set -e; result=$$(echo ": TEST2 2 ; : TEST 1 ; : TEST 3 ; 42 WORDS ." | ./tinyforth -); \
	  test "$$result" = "$$(printf "! ( * + , - . / 0< 0= : ?BACK ?SKIP ?UNMARK @ ALLOT AND C! C@ CREATE DEPTH DOES> DROP DUP EMIT HERE INVERT LSHIFT MARK OR OVER PICK ROT RSHIFT SWAP TEST TEST2 WORDS XOR\n42 ")"
	@echo "TinyForth tests passed."

clean:
	$(RM) tinyforth tests/create tests/trie tests/execution

# The user manual as a PDF, made by the View family's tool.
VIEW_SHELL ?= ../View-Shell
.PHONY: manual
manual:
	python3 $(VIEW_SHELL)/tools/manual_pdf.py . --lang pl --version "$$(git describe --tags --always --dirty)"

# The presentation as a PDF, laid out by SafeEmbeddedLibrary's slides tool.
.PHONY: slides
slides:
	SEL_DIR=$(SEL_DIR) python3 tools/slides_pdf.py
