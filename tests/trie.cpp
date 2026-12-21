#include "../TinyForth.hpp"
#include <cstdio>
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

static bool smallPools() {
    using Forth = TinyForth<34, 12, 16, 91>;
    static_assert(Forth::nodeSize() == 4);
    Forth f(emit);
    CHECK(f.wordCount() == 32 && f.nodeCount() == 89);
    CHECK(!f.defineText("YZA", "3")); // Would need three nodes; only two remain.
    CHECK(f.wordCount() == 32 && f.nodeCount() == 89);
    CHECK(!f.eval("YZA"));
    CHECK(f.eval(": YZ 2 ;"));
    CHECK(f.nodeCount() == 91 && f.wordCount() == 33);
    CHECK(!f.eval("Y")); // The prefix isn't yet a word.
    CHECK(!f.defineText("YX", "3"));
    CHECK(f.eval(": Y 1 ; Y YZ") && top(f, 2) && top(f, 1));
    CHECK(f.nodeCount() == f.nodeCapacity() && f.wordCount() == f.wordCapacity());
    CHECK(f.eval(": Y 4 ; Y") && top(f, 4));
    CHECK(!f.defineText("Z", "1"));
    CHECK(f.eval("WORDS"));
    CHECK(printed == "! ( * + , - . / 0< 0= : ?BACK ?SKIP ?UNMARK @ ALLOT AND C! C@ CREATE DOES> DROP DUP EMIT HERE INVERT MARK OR OVER SWAP WORDS XOR Y YZ\n");

    TinyForth<32> fullWords;
    CHECK(!fullWords.defineText("ZZZ", "1"));
    CHECK(fullWords.nodeCount() == 89 && fullWords.wordCount() == 32);
    CHECK(fullWords.eval(": DUP 42 ; DUP") && top(fullWords, 42));
    // Both failed attempts must leave dictionary capacity unchanged.
    CHECK(!fullWords.defineText("", ""));
    CHECK(!fullWords.defineText("Bad Name", ""));
    CHECK(fullWords.nodeCount() == 89);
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
        CHECK(f.eval({static_cast<const char*>(page), sizeof program - 1}));
        CHECK(top(f, 8) && top(f, 4)); // Redefinition must also update latest.
        CHECK(f.eval("A") && top(f, 8)); // DOES> still references the source.
        CHECK(f.wordCount() == 34 && f.depth() == 0);
    }
    CHECK(munmap(page, sizeof program) == 0);
    return true;
}

int main() {
    return !(smallPools() && nodeBoundary<256>() && nodeBoundary<257>() &&
             wordBoundary<255>() && wordBoundary<256>() && readonlySource());
}
