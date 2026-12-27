#include "../TinyForth.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return false; \
} } while (false)

template<class Forth>
static bool top(Forth& f, uint32_t expected) {
    uint32_t v;
    return f.pop(v) && v == expected;
}

template<class Forth>
static bool drain(Forth& f, size_t budget) {
    using Status = typename Forth::Status;
    // The limit here is a test watchdog, not interpreter policy.
    for (size_t i = 0; i < 10000; ++i) {
        const auto s = f.step(budget);
        if (s != Status::Running) return s == Status::Done;
    }
    return false;
}

static bool stepping() {
    using Forth = TinyForth<>;
    using Status = Forth::Status;
    Forth f;
    CHECK(f.status() == Status::Idle && f.step() == Status::Idle);
    CHECK(f.start(": TWICE DUP + ; 3 TWICE 4 +"));
    CHECK(f.step(0) == Status::Running && f.wordCount() == 0);
    CHECK(f.step() == Status::Running && f.wordCount() == 1 && f.depth() == 0);
    CHECK(f.step() == Status::Running && f.depth() == 1); // 3
    CHECK(!f.start("999") && !f.eval("999")); // cannot overwrite suspended program
    CHECK(f.step() == Status::Running && f.depth() == 1); // TWICE (enters frame)
    CHECK(f.step() == Status::Running && f.depth() == 2); // DUP
    CHECK(f.step() == Status::Running && f.depth() == 1); // +
    CHECK(f.step(2) == Status::Done && top(f, 10)); // 4 +
    CHECK(f.step() == Status::Done && f.run() == Status::Done);
    CHECK(f.start("  ") && f.step() == Status::Done);
    CHECK(f.start("1 2 3") && f.step(2) == Status::Running);
    CHECK(f.cancel() && f.status() == Status::Idle && f.depth() == 2);
    CHECK(f.eval("+") && top(f, 3));
    CHECK(f.run("TWICE") == Status::Failed && f.lastError() == Forth::Error::StackUnderflow);
    CHECK(f.run("21 TWICE") == Status::Done && top(f, 42));
    // C++ natives must not recursively restart or advance the same instance.
    CHECK(f.add("REENTER", [](Forth& f, Forth::View&) {
        return !f.start("4") && !f.cancel() &&
               f.step() == Status::Failed && f.run() == Status::Failed;
    }));
    CHECK(f.eval("REENTER 7") && top(f, 7));
    return true;
}

static bool loopsAndScopes() {
    using Forth = TinyForth<>;
    using Status = Forth::Status;
    Forth f;
    std::ifstream in("TinyForth-core.fth");
    const std::string source{std::istreambuf_iterator<char>(in), {}};
    CHECK(!source.empty() && f.start(source) && drain(f, 1));
    struct { const char* text; bool less; } const order[] = {
        {"3 5", true}, {"5 3", false}, {"4 4", false}, {"2- 1", true}, {"1 2-", false}, {"5- 3-", true},
        {"0x80000000 0x7FFFFFFF", true}, {"0x7FFFFFFF 0x80000000", false},
        {"0x80000000 1", true}, {"1 0x80000000", false}, {"1- 0", true}, {"0 1-", false},
    };
    for (const auto& [text, less] : order) {
        CHECK(f.eval(text) && f.eval("<") && top(f, less ? UINT32_MAX : 0) && !f.depth());
        CHECK(f.eval(text) && f.eval("SWAP >") && top(f, less ? UINT32_MAX : 0) && !f.depth());
    }
    CHECK(f.eval("7 ?DUP") && top(f, 7) && top(f, 7) && !f.depth());
    CHECK(f.eval("0 ?DUP") && top(f, 0) && !f.depth());
    CHECK(f.wordCount() == 33 && f.nodeCount() == 120);
    // Both conditions and loop marks survive yields.
    CHECK(f.start(": BRANCH DUP 0= IF DROP 77 ELSE 2 * THEN ; 0 BRANCH 3 BRANCH"));
    CHECK(drain(f, 1) && top(f, 6) && top(f, 77));
    CHECK(f.start(": COUNT 3 BEGIN 2 BEGIN DEC DUP 0= UNTIL DROP DEC DUP 0= UNTIL ; COUNT"));
    CHECK(drain(f, 1) && top(f, 0));
    CHECK(f.start(": FOREVER BEGIN AGAIN ; FOREVER"));
    for (size_t i = 0; i < 64; ++i) CHECK(f.step(3) == Status::Running);
    CHECK(f.cancel());
    CHECK(f.eval("5 QUAD") && top(f, 625));
    return true;
}

static bool definingWords() {
    using Forth = TinyForth<>;
    using Error = Forth::Error;
    Forth f;
    CHECK(f.start(": HEADER CREATE ; : MAKE HEADER DOES> 4 + ; MAKE A A"));
    CHECK(drain(f, 1) && top(f, 4));
    CHECK(f.eval(": BAD DOES> 99 + ;"));
    CHECK(!f.eval("BAD") && f.lastError() == Error::InvalidControlFlow);
    CHECK(f.eval("A") && top(f, 4));
    CHECK(f.eval("CREATE B"));
    CHECK(!f.eval("BAD") && f.eval("B") && top(f, 0));
    CHECK(f.eval(": INNER CREATE DOES> 8 + ; : OUTER INNER DOES> 16 + ;"));
    CHECK(!f.eval("OUTER C") && f.lastError() == Error::InvalidControlFlow);
    CHECK(f.eval("C") && top(f, 8));
    CHECK(f.eval(": MAKER CREATE DOES> 12 + ; MAKER A A") && top(f, 12));
    CHECK(f.eval(": PLAIN CREATE ; : TWO CREATE PLAIN DOES> 20 + ; TWO D E D E")
          && top(f, 20) && top(f, 0));
    CHECK(f.add("REDEF", [](Forth& f, Forth::View&) { return f.defineText("Z", "42"); }));
    CHECK(f.eval(": REPLACE CREATE REDEF DOES> 3 + ;"));
    CHECK(!f.eval("REPLACE Z") && f.lastError() == Error::InvalidControlFlow);
    CHECK(f.eval("Z") && top(f, 42));
    CHECK(f.start("MAKE X") && f.step(3) == Forth::Status::Running);
    CHECK(f.cancel() && !f.eval("BAD") && f.eval("X") && top(f, 0));
    return true;
}

static bool primitives() {
    using Forth = TinyForth<80, 12, 3, 256, 4, 2>;
    using Error = Forth::Error;
    static_assert(Forth::stackCapacity() == 4 && Forth::markCapacity() == 2);
    Forth f;
    CHECK(f.eval("1 2 3 ROT DEPTH") && top(f, 3) && top(f, 1) && top(f, 3) && top(f, 2));
    CHECK(f.eval("10 20 30 2 PICK") && top(f, 10) && top(f, 30) && top(f, 20) && top(f, 10));
    CHECK(f.eval("5 6 0 PICK") && top(f, 6) && top(f, 6) && top(f, 5));
    CHECK(f.eval("1 31 LSHIFT") && top(f, 0x80000000u));
    CHECK(f.eval("4294967295 31 RSHIFT") && top(f, 1));
    CHECK(f.eval("4294967295 0 LSHIFT") && top(f, UINT32_MAX));
    CHECK(!f.eval("1 32 LSHIFT") && f.lastError() == Error::InvalidShift && top(f, 32) && top(f, 1));
    CHECK(!f.eval("1 4294967295 RSHIFT") && f.lastError() == Error::InvalidShift && top(f, UINT32_MAX) && top(f, 1));
    CHECK(!f.eval("7 1 PICK") && f.lastError() == Error::InvalidIndex && top(f, 1) && top(f, 7));
    CHECK(!f.eval("ROT") && f.lastError() == Error::StackUnderflow);
    CHECK(!f.eval("1 2 3 4 DEPTH") && f.lastError() == Error::StackOverflow && f.depth() == 4);
    CHECK(top(f, 4) && top(f, 3) && top(f, 2) && top(f, 1));
    CHECK(f.eval(": M MARK ; : B 0 ?BACK ; : TOO M M M ;"));
    CHECK(!f.eval("TOO") && f.lastError() == Error::MarkOverflow);
    CHECK(f.eval(": R R ;"));
    CHECK(!f.eval("R") && f.lastError() == Error::DepthLimit && f.error().depth == 3);
    CHECK(f.eval(": F M ;") && !f.eval("F") && f.lastError() == Error::InvalidControlFlow);
    CHECK(f.eval(": OK M B ; OK"));
    TinyForth<1, 12, 0, 4, 1, 0> tiny;
    CHECK(tiny.eval("9") && top(tiny, 9));
    CHECK(!tiny.eval(": DUP 1 ; DUP") && tiny.lastError() == decltype(tiny)::Error::DepthLimit);
    return true;
}

static bool diagnostics() {
    using Forth = TinyForth<>;
    using Error = Forth::Error;
    Forth f;
    CHECK(!f.eval("  12 MISSING ") && f.lastError() == Error::UnknownWord);
    auto d = f.error();
    CHECK(d.token == "MISSING" && d.offset == 5 && d.depth == 0 && top(f, 12));
    CHECK(!f.eval("4294967296") && f.lastError() == Error::NumberOverflow);
    CHECK(!f.eval("4294967296X") && f.lastError() == Error::UnknownWord);
    CHECK(!f.eval("7 0 /") && f.lastError() == Error::DivisionByZero && top(f, 0) && top(f, 7));
    CHECK(!f.eval("2147483648 4294967295 /") && f.lastError() == Error::ArithmeticOverflow
          && top(f, UINT32_MAX) && top(f, 0x80000000));
    CHECK(f.eval(": ERR  1 UNKNOWN ;"));
    CHECK(!f.eval("ERR"));
    d = f.error();
    CHECK(d.token == "UNKNOWN" && d.source.substr(d.offset, d.token.size()) == d.token && d.offset == 4 && d.depth == 1 && top(f, 1));
    CHECK(!f.eval(": BROKEN 1") && f.lastError() == Error::SyntaxError);
    CHECK(!f.eval("( unclosed") && f.lastError() == Error::SyntaxError);
    CHECK(!f.eval("0 @") && f.lastError() == Error::MissingBackend && top(f, 0));
    CHECK(f.add("FAIL", [](Forth&, Forth::View&) { return false; }));
    CHECK(!f.eval("FAIL") && f.lastError() == Error::NativeFailure);
    CHECK(f.add("CHANGE", [](Forth&, Forth::View& in) { in = "OTHER"; return true; }));
    CHECK(!f.eval("CHANGE") && f.lastError() == Error::InvalidInput);
    CHECK(f.add("END", [](Forth&, Forth::View& in) { in = {}; return true; }));
    CHECK(f.eval("END UNKNOWN"));
    CHECK(f.eval("9") && f.lastError() == Error::None && top(f, 9));
    TinyForth<1> full;
    CHECK(full.eval(": OLD 1 ;"));
    CHECK(!full.eval(": NEW 1 ;") && full.lastError() == decltype(full)::Error::DictionaryFull);
    TinyForth<2,12,16,3> nodes;
    CHECK(!nodes.eval(": NEW 1 ;") && nodes.lastError() == decltype(nodes)::Error::NodePoolFull);
    return true;
}

static bool literals() {
    using Forth = TinyForth<>;
    using Error = Forth::Error;
    Forth f;
    struct { const char* text; uint32_t value; } const good[] = {
        {"0", 0}, {"0-", 0}, {"00", 0}, {"123", 123}, {"123-", 0u - 123u}, {"1-", UINT32_MAX},
        {"017", 15}, {"017-", 0u - 15u}, {"0b1010", 10}, {"0b1-", UINT32_MAX},
        {"0x40020000", 0x40020000u}, {"0h40020000", 0x40020000u},
        {"0xdeadBEEF", 0xdeadbeefu}, {"0xFF-", 0u - 255u}, {"0x0b1", 0xb1},
        {"4294967295", UINT32_MAX}, {"037777777777", UINT32_MAX}, {"0xFFFFFFFF", UINT32_MAX},
        {"0b11111111111111111111111111111111", UINT32_MAX}, {"0x00000000001", 1},
        {"2147483648-", 0x80000000u}, {"0x80000000-", 0x80000000u},
    };
    for (const auto& [text, value] : good) {
        if (!f.eval(text) || !top(f, value) || f.depth()) {
            std::fprintf(stderr, "literal %s\n", text);
            return false;
        }
        CHECK(!f.defineText(text, "1")); // A literal cannot be a word name.
    }
    for (const char* text : {"4294967296", "4294967300", "99999999999", "040000000000", "0x100000000",
                             "0b100000000000000000000000000000000",
                             "2147483649-", "0xFFFFFFFF-", "4294967296-"}) {
        CHECK(!f.eval(text) && f.lastError() == Error::NumberOverflow && !f.depth());
        CHECK(!f.defineText(text, "1"));
    }
    for (const char* text : {"08", "0x", "0h", "0b", "0b2", "0x-", "0xG", "0X1", "1--", "1-2",
                             "-1", "12A", "FF", "0b1x", "x1"})
        CHECK(!f.eval(text) && f.lastError() == Error::UnknownWord && !f.depth());
    // Digit-leading names that are not literals still come from the trie.
    CHECK(f.eval("0 0= 1- 0<") && top(f, UINT32_MAX) && top(f, UINT32_MAX));
    CHECK(f.eval(": 2DUP OVER OVER ; : 08 80 ; 08") && top(f, 80));
    CHECK(f.eval("5 1- -") && top(f, 6)); // The bare minus remains a word.
    const auto words = f.wordCount(), nodes = f.nodeCount();
    CHECK(!f.eval(": 1- 1 - ;") && f.lastError() == Error::InvalidName);
    CHECK(!f.eval("CREATE 0x10") && f.lastError() == Error::InvalidName);
    CHECK(f.wordCount() == words && f.nodeCount() == nodes);
    CHECK(f.eval(": M 0x10 3- + ; M") && top(f, 13));
    return true;
}

static std::string printed;
static uint8_t ram[256];
static void emit(char c) { printed += c; }
static bool fetch(uint32_t a, uint32_t& v, size_t n) {
    if (a > sizeof ram - n) return false;
    v = 0;
    std::memcpy(&v, ram + a, n);
    return true;
}
static bool store(uint32_t a, uint32_t v, size_t n) {
    if (a > sizeof ram - n) return false;
    std::memcpy(ram + a, &v, n);
    return true;
}
static std::string load(const char* path) {
    std::ifstream in(path);
    return std::string{std::istreambuf_iterator<char>(in), {}};
}

template<class Forth>
static bool countedLoops() {
    using Error = typename Forth::Error;
    std::memset(ram, 0xA5, sizeof ram);
    const std::string core = load("TinyForth-core.fth"), loops = load("TinyForth-loop.fth");
    Forth f(emit, fetch, store, 0, sizeof ram);
    CHECK(f.eval(core) && !loops.empty() && f.eval(loops) && !f.depth());
    const auto prints = [&](const char* source, const char* output) {
        printed.clear();
        if (f.start(source) && drain(f, 1) && printed == output && !f.depth()
            && f.eval("LOOPS @") && top(f, 0)) return true;
        std::fprintf(stderr, "%s: '%s', %s\n", source, printed.c_str(), Forth::errorMessage(f.lastError()));
        return false;
    };
    CHECK(prints("4 0 DO I . LOOP", "0 1 2 3 "));
    CHECK(prints(": A 3 1 DO I . LOOP ; A A", "1 2 1 2 "));
    CHECK(prints("2 2- DO I . LOOP", "-2 -1 0 1 "));
    CHECK(prints(": B 2 0 DO I . 12 10 DO I . LOOP I . LOOP ; B", "0 10 11 0 1 10 11 1 "));
    CHECK(prints(": SHOW I . ; : C 2 0 DO SHOW LOOP ; C", "0 1 "));
    CHECK(prints(": D 4 0 DO I 2 < IF I . ELSE 0 . THEN LOOP ; D", "0 1 0 0 "));
    CHECK(prints(": E 0 IF 3 0 DO I . LOOP ELSE 7 . THEN ; E", "7 "));
    CHECK(prints(": G 2 0 DO I BEGIN DUP WHILE DUP . DEC REPEAT DROP LOOP ; G", "1 "));
    // Eight loops fit; the ninth is reported instead of overwriting data.
    CHECK(f.eval("CREATE GUARD 77 ,"));
    CHECK(f.eval(": P 1 0 DO 1 0 DO 1 0 DO 1 0 DO LOOP LOOP LOOP LOOP ; "
                 ": Q 1 0 DO 1 0 DO 1 0 DO 1 0 DO P LOOP LOOP LOOP LOOP ; Q"));
    CHECK(!f.eval(": R 1 0 DO Q LOOP ; R") && f.lastError() == Error::InvalidAddress);
    CHECK(f.eval("GUARD @") && top(f, 77));
    while (f.depth()) CHECK(f.eval("DROP"));
    CHECK(f.eval("0 LOOPS !") && prints("2 0 DO I . LOOP", "0 1 "));
    return true;
}

// Every example must fit the default pools and a small data area.
static bool examples() {
    using Forth = TinyForth<>;
    const std::string core = load("TinyForth-core.fth");
    const std::string loops = load("TinyForth-loop.fth");
    struct { const char* path; const char* output; } const all[] = {
        {"examples/struct.fth", "12 \n101 23 C\n102 55 %\n103 -12 V\n"},
        {"examples/gpio.fth", "1 \n32 \n0 \n"},
        {"examples/alarm.fth", "25 0 -\n85 1 !\n60 1 !\n75 2 -\n65 0 -\n-5 0 -\n"},
        {"examples/lights.fth", "1 1 1 3 4 4 4 2 1 1 \n"},
        {"examples/loop.fth", "93 47 \n*\n**\n***\n"},
    };
    for (const auto& [path, output] : all) {
        std::memset(ram, 0xA5, sizeof ram); // RAM is not cleared on a board.
        printed.clear();
        Forth f(emit, fetch, store, 0, sizeof ram);
        const std::string source = load(path);
        const bool ok = !source.empty() && f.eval(core) && f.eval(loops) && f.eval(source);
        if (!ok || printed != output || f.depth()) {
            std::fprintf(stderr, "%s: %s at '%.*s', depth %zu, output:\n%s\n", path,
                         Forth::errorMessage(f.lastError()), static_cast<int>(f.error().token.size()),
                         f.error().token.data(), f.depth(), printed.c_str());
            return false;
        }
    }
    return true;
}

int main() {
    return !(examples() && countedLoops<TinyForth<>>() &&
             countedLoops<TinyForth<96, 12, 16, 256, 64, 8, false>>() && literals() && stepping() && loopsAndScopes() && definingWords() && primitives() && diagnostics());
}
