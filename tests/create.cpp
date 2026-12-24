#include "../TinyForth.hpp"
#include <cstdio>

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; \
} } while (false)

using Cell = TinyForth<>::Cell;
constexpr Cell base = 0x20001000;
static Cell ram[4]{};

static bool valid(Cell addr, size_t bytes) {
    return bytes == 4 && addr >= base && addr - base < sizeof ram && !(addr & 3);
}
static bool store(Cell addr, Cell value, size_t bytes) {
    if (!valid(addr, bytes)) return false;
    ram[(addr - base) / 4] = value;
    return true;
}
static bool fetch(Cell addr, Cell& value, size_t bytes) {
    if (!valid(addr, bytes)) return false;
    value = ram[(addr - base) / 4];
    return true;
}

template<bool SplitTrie>
static int changeWordKind() {
    using Forth = TinyForth<80, 12, 16, 256, 64, 8, SplitTrie>;
    Forth f;
    Cell value;
    auto native = [](Forth& vm, typename Forth::View&) { return vm.push(17); };
    CHECK(f.eval(": MAKER CREATE DOES> 1 + ;"));
    CHECK(f.add("X", native) && f.eval("X") && f.pop(value) && value == 17);
    const auto count = f.wordCount();
    CHECK(f.defineText("X", "") && f.eval("X") && f.depth() == 0);
    CHECK(f.eval("MAKER X X") && f.pop(value) && value == 1);
    CHECK(f.add("X", native) && f.eval("X") && f.pop(value) && value == 17);
    CHECK(f.eval(": X 42 ; X") && f.pop(value) && value == 42);
    CHECK(f.wordCount() == count && f.depth() == 0);

    // Highest aligned address must remain distinct from both tags.
    Forth edge(nullptr, nullptr, nullptr, UINT32_MAX - 3, UINT32_MAX);
    CHECK(edge.eval("CREATE X X") && edge.pop(value) && value == UINT32_MAX - 3);
    return 0;
}

int main() {
    CHECK(changeWordKind<true>() == 0);
    CHECK(changeWordKind<false>() == 0);
    static constexpr char source[] =
        ": HEADER CREATE , ; "
        ": ADVANCE DUP @ 1 + SWAP ! ; "
        ": COUNTER HEADER DOES> ( shared code ) DUP ADVANCE @ ;";
    TinyForth<> f(nullptr, fetch, store, base, base + sizeof ram);
    auto top = [&](Cell expected) {
        Cell value;
        return f.pop(value) && value == expected;
    };
    CHECK(f.eval(source));
    CHECK(!f.eval("DOES>"));
    CHECK(!f.eval(": INVALID DOES> @ ; INVALID"));
    CHECK(!f.eval("CREATE"));
    CHECK(f.eval("2 COUNTER A 40 COUNTER B"));
    CHECK(f.depth() == 0 && ram[0] == 2 && ram[1] == 40);
    CHECK(f.eval("A B A") && top(4) && top(41) && top(3));
    CHECK(f.eval(": COUNTER DROP ; A") && top(5));
    CHECK(f.eval("1 ALLOT CREATE X X HERE") && top(base + 12) && top(base + 12));
    CHECK(!f.eval("DOES> @"));
    CHECK(f.eval("12 , X @") && top(12));
    CHECK(!f.eval("99 ,") && top(99));
    CHECK(!f.eval("1 ALLOT") && top(1));
    CHECK(f.eval("HERE") && top(base + sizeof ram));
    CHECK(f.eval("0 16 - ALLOT HERE") && top(base));
    CHECK(!f.eval("0 1 - ALLOT") && top(UINT32_MAX));
    CHECK(f.eval("CREATE A A") && top(base));
    CHECK(f.eval(": A 42 ; A") && top(42) && f.depth() == 0);

    // A data-bearing defining word can be paused between CREATE, comma,
    // DOES> and the new word's execution without repeating side effects.
    TinyForth<> stepped(nullptr, fetch, store, base, base + sizeof ram);
    using Status = TinyForth<>::Status;
    CHECK(stepped.start(": VALUE CREATE , DOES> @ ; 55 VALUE X X"));
    CHECK(stepped.step(3) == Status::Running); // definition, 55, VALUE
    CHECK(stepped.step() == Status::Running && stepped.wordCount() == 2);
    CHECK(stepped.step() == Status::Running && ram[0] == 55 && stepped.depth() == 0);
    CHECK(stepped.step() == Status::Running); // DOES>
    CHECK(stepped.step() == Status::Running && stepped.depth() == 1); // X enters @
    CHECK(stepped.step() == Status::Done);
    Cell result;
    CHECK(stepped.pop(result) && result == 55 && stepped.depth() == 0);

    TinyForth<1> full;
    CHECK(full.eval(": OLD 1 ;"));
    CHECK(!full.eval("CREATE NO"));
    TinyForth<> noWrite;
    CHECK(!noWrite.eval("7 ,") && noWrite.depth() == 1);
    TinyForth<> direct(nullptr, TinyForth<>::directRead, TinyForth<>::directWrite);
    CHECK(!direct.eval("CREATE UNSAFE"));
    CHECK(!direct.eval("4 ALLOT"));
    TinyForth<> edge(nullptr, fetch, store, UINT32_MAX - 2, UINT32_MAX);
    CHECK(!edge.eval("CREATE X"));
    CHECK(!edge.eval("4 ALLOT"));
}
