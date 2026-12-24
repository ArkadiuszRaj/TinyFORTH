#include "../TinyForth.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <cstring>
#include <string>
#include <sys/mman.h>

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return false; \
} } while (false)

template<class Forth>
static bool top(Forth& f, uint32_t expected) {
    uint32_t value;
    return f.pop(value) && value == expected;
}

static std::string printed;
static void emit(char ch) { printed += ch; }

static bool singleTrie() {
    using Minimal = TinyForth<37, 7, 16, 111, 64, 8, false>;
    Minimal full(emit);
    CHECK(full.wordCount() == 37 && full.nodeCount() == 111);
    CHECK(!full.eval(": NEW 0 ;") && full.lastError() == Minimal::Error::DictionaryFull);
    CHECK(full.eval(": DUP 42 ; DUP") && top(full, 42));
    CHECK(full.wordCount() == 37 && full.nodeCount() == 111);

    TinyForth<80, 12, 16, 256, 64, 8, false> single(emit);
    TinyForth<> split(emit);
    std::ifstream in("TinyForth-core.fth");
    const std::string core{std::istreambuf_iterator<char>(in), {}};
    CHECK(!core.empty() && single.eval(core) && split.eval(core));
    CHECK(single.wordCount() == 67 && single.nodeCount() == 213);
    const char* program = "10 20 1 PICK . . . 3 COUNTDOWN : DU 1 ; : DUPE 2 ; : DUP 42 ; DUP . WORDS";
    printed.clear();
    CHECK(split.eval(program));
    const auto expected = printed;
    printed.clear();
    CHECK(single.eval(program) && printed == expected);
    printed.clear();
    return true;
}

static bool smallPools() {
    using Forth = TinyForth<2, 12, 16, 3>;
    static_assert(Forth::nodeSize() == 4);
    Forth f(emit);
    CHECK(f.wordCount() == 0 && f.nodeCount() == 1 && Forth::builtinCount() == 37);
    CHECK(!f.defineText("YZA", "3")); // Would need three nodes; only two remain.
    CHECK(f.wordCount() == 0 && f.nodeCount() == 1);
    CHECK(!f.eval("YZA"));
    CHECK(f.eval(": YZ 2 ;"));
    CHECK(f.nodeCount() == 3 && f.wordCount() == 1);
    CHECK(!f.eval("Y")); // The prefix isn't yet a word.
    CHECK(!f.defineText("YX", "3"));
    CHECK(f.eval(": Y 1 ; Y YZ") && top(f, 2) && top(f, 1));
    CHECK(f.nodeCount() == f.nodeCapacity() && f.wordCount() == f.wordCapacity());
    CHECK(f.eval(": Y 4 ; Y") && top(f, 4));
    CHECK(!f.defineText("Z", "1"));
    CHECK(f.eval("WORDS"));
    CHECK(printed == "! ( * + , - . / 0< 0= : ?BACK ?SKIP ?UNMARK @ ALLOT AND C! C@ CREATE DEPTH DOES> DROP DUP EMIT HERE INVERT LSHIFT MARK OR OVER PICK ROT RSHIFT SWAP WORDS XOR Y YZ\n");

    // Redefining a built-in takes a RAM word, which hides the FLASH one.
    TinyForth<1> fullWords(emit);
    CHECK(fullWords.eval("7 DUP") && top(fullWords, 7) && top(fullWords, 7));
    CHECK(fullWords.eval(": DUP 41 ; DUP") && top(fullWords, 41));
    CHECK(fullWords.nodeCount() == 4 && fullWords.wordCount() == 1);
    CHECK(!fullWords.defineText("ZZZ", "1") && !fullWords.defineText("DROP", "1"));
    CHECK(fullWords.nodeCount() == 4 && fullWords.wordCount() == 1);
    CHECK(fullWords.eval(": DUP 42 ; DUP") && top(fullWords, 42));
    CHECK(fullWords.eval("5 DROP") && fullWords.depth() == 0);
    CHECK(TinyForth<1>().eval("7 DUP")); // The FLASH dictionary is untouched.
    printed.clear();
    CHECK(fullWords.eval("WORDS") && printed.find(" DROP DUP EMIT ") != printed.npos);
    // RAM prefixes and extensions of FLASH names, in merged sorted order.
    TinyForth<4> mixed(emit);
    CHECK(mixed.eval(": DU 1 ; : DUPE 2 ; : ZZ 3 ; : ! 4 ; DU DUPE ZZ !"));
    CHECK(top(mixed, 4) && top(mixed, 3) && top(mixed, 2) && top(mixed, 1));
    printed.clear();
    CHECK(mixed.eval("WORDS") && printed.starts_with("! ( ") &&
          printed.find(" DROP DU DUP DUPE EMIT ") != printed.npos && printed.ends_with(" XOR ZZ\n"));
    // Both failed attempts must leave dictionary capacity unchanged.
    CHECK(!fullWords.defineText("", ""));
    CHECK(!fullWords.defineText("Bad Name", ""));
    CHECK(fullWords.nodeCount() == 4);
    return true;
}

// The first character is looked up in a table covering ASCII 32..127 only.
static bool firstCharacter() {
    using Error = TinyForth<>::Error;
    TinyForth<> f;
    for (int c = 33; c < 256; ++c) {
        const char name[] = {static_cast<char>(c), '~', '~'};
        const std::string_view word(name, sizeof name);
        CHECK(!f.eval(word) && f.lastError() == Error::UnknownWord);
    }
    CHECK(f.defineText("\x7f", "1") && f.defineText("\x80", "2") && f.defineText("\xff", "3"));
    CHECK(f.eval("\x7f \x80 \xff") && top(f, 3) && top(f, 2) && top(f, 1));
    CHECK(f.eval("5 6 XOR") && top(f, 3) && f.eval("5 6 !") == false);
    return true;
}

template<size_t Nodes>
static bool nodeBoundary() {
    using Forth = TinyForth<64, 12, 16, Nodes>;
    static_assert(Forth::nodeSize() == (Nodes <= 256 ? 4 : 6));
    Forth f;
    CHECK(f.defineText("z", "1"));
    std::string name;
    for (char c = 'a'; f.nodeCount() < Nodes; ++c) {
        const size_t remaining = Nodes - f.nodeCount();
        const size_t length = remaining < 11 ? remaining : 11;
        name = "z";
        name += c;
        name.append(length - 1, 'x');
        CHECK(f.defineText(name, "7"));
    }
    CHECK(f.nodeCount() == Nodes);
    CHECK(f.eval(name) && top(f, 7)); // Last valid index: 255 or 256.
    CHECK(!f.defineText("zz", "8"));
    CHECK(f.defineText(name, "9") && f.eval(name) && top(f, 9));
    CHECK(f.nodeCount() == Nodes);
    return true;
}

template<size_t Words>
static bool wordBoundary() {
    using Forth = TinyForth<Words, 12, 16, 1024>;
    static_assert(Forth::nodeSize() == (Words <= 255 ? 6 : 8));
    Forth f;
    char name[8];
    while (f.wordCount() < Words) {
        std::snprintf(name, sizeof name, "z%03u", static_cast<unsigned>(f.wordCount()));
        CHECK(f.defineText(name, "7"));
    }
    CHECK(f.wordCount() == Words);
    CHECK(f.eval(name) && top(f, 7)); // Last valid word ID: 255 or 256.
    size_t nodes = f.nodeCount();
    CHECK(!f.defineText("zx", "1"));
    CHECK(f.nodeCount() == nodes);
    CHECK(f.defineText(name, "9") && f.eval(name) && top(f, 9));
    return true;
}

static bool readonlySource() {
    // Emulate FLASH: even a single write to the source causes a fault.
    constexpr char program[] =
        ": ADDRESS CREATE DOES> 4 + ; ADDRESS A A "
        ": ADDRESS CREATE DOES> 8 + ; ADDRESS A A";
    void* page = mmap(nullptr, sizeof program, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(page != MAP_FAILED);
    std::memcpy(page, program, sizeof program);
    CHECK(mprotect(page, sizeof program, PROT_READ) == 0);
    {
        TinyForth<> f;
        CHECK(f.start({static_cast<const char*>(page), sizeof program - 1}));
        auto status = f.step(1);
        while (status == TinyForth<>::Status::Running) status = f.step(1);
        CHECK(status == TinyForth<>::Status::Done);
        CHECK(top(f, 8) && top(f, 4)); // Redefinition must associate this invocation.
        CHECK(f.eval("A") && top(f, 8)); // DOES> still references the source.
        CHECK(f.wordCount() == 2 && f.depth() == 0);
    }
    CHECK(munmap(page, sizeof program) == 0);
    return true;
}

int main() {
    return !(singleTrie() && smallPools() && firstCharacter() && nodeBoundary<256>() && nodeBoundary<257>() &&
             wordBoundary<255>() && wordBoundary<256>() && readonlySource());
}
