#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view> // Header-only view; also part of SEL's own interface.
#include <type_traits>

#include "safe_array.hpp" // SafeEmbeddedLibrary/include

// Text interpreter. Buffers containing definitions must remain alive
// and unchanged for the lifetime of those definitions.
// Needs only SafeEmbeddedLibrary: fixed-size containers, no heap, and nothing
// from newlib or libstdc++ (memchr, memcmp, strlen and friends come from SEL).
template<size_t N = 80, size_t MaxName = 12, size_t MaxDepth = 16,
         size_t MaxNodes = 256, size_t StackSize = 64, size_t MaxMarks = 8,
         bool SplitTrie = true>
class TinyForth {
public:
    using Cell = uint32_t;
    using View = std::string_view;
    using Native = bool (*)(TinyForth&, View& input);
    using Emit = void (*)(char);
    using Read = bool (*)(Cell address, Cell& value, size_t bytes);
    using Write = bool (*)(Cell address, Cell value, size_t bytes);

    enum class Status : uint8_t { Idle, Running, Done, Failed };
    enum class Error : uint8_t {
        None, UnknownWord, NumberOverflow, StackUnderflow, StackOverflow,
        InvalidIndex, InvalidShift, DivisionByZero, ArithmeticOverflow,
        InvalidName, DictionaryFull, NodePoolFull, SyntaxError,
        InvalidControlFlow, InvalidInput, MarkOverflow, DepthLimit, InvalidAddress,
        MissingBackend, BackendFailure, NativeFailure
    };
    struct Diagnostic {
        Error code = Error::None;
        View token{};
        View source{}; // Original source/body containing the token.
        size_t offset = 0; // Byte offset in the currently executing source/body.
        size_t depth = 0;  // 0 = top-level source.
    };
    static constexpr const char* errorMessage(Error error) {
        switch (error) {
        case Error::None: return "no error";
        case Error::UnknownWord: return "unknown word";
        case Error::NumberOverflow: return "number overflow";
        case Error::StackUnderflow: return "stack underflow";
        case Error::StackOverflow: return "stack overflow";
        case Error::InvalidIndex: return "invalid stack index";
        case Error::InvalidShift: return "invalid shift count";
        case Error::DivisionByZero: return "division by zero";
        case Error::ArithmeticOverflow: return "arithmetic overflow";
        case Error::InvalidName: return "invalid name";
        case Error::DictionaryFull: return "word pool full";
        case Error::NodePoolFull: return "node pool full";
        case Error::SyntaxError: return "syntax error";
        case Error::InvalidControlFlow: return "invalid control flow";
        case Error::InvalidInput: return "native word replaced its input buffer";
        case Error::MarkOverflow: return "too many loop marks";
        case Error::DepthLimit: return "call depth limit";
        case Error::InvalidAddress: return "invalid address or data range";
        case Error::MissingBackend: return "missing backend";
        case Error::BackendFailure: return "backend rejected access";
        case Error::NativeFailure: return "native word failed";
        }
        return "unknown error";
    }

    explicit TinyForth(Emit out = nullptr, Read rd = nullptr, Write wr = nullptr)
        : TinyForth(out, rd, wr, 0, (rd == directRead || wr == directWrite) ? 0 : 65536) {}

    // [dataBegin, dataEnd) is writable RAM in the backend address space.
    TinyForth(Emit out, Read rd, Write wr, Cell dataBegin, Cell dataEnd)
        : output(out), read(rd), write(wr),
          base(dataBegin), here(dataBegin), limit(dataEnd) {
        static_assert(!builtins()[BuiltinWords - 1].name.empty() &&
                          rom.nodes[BuiltinNodes - 1].ch != 0,
                      "BuiltinWords/BuiltinNodes do not match builtins()");
        if constexpr (!SplitTrie) {
            static constexpr auto primitives = builtins();
            for (const auto& entry : primitives) {
                const auto node = insert(nodes, nextNode, locate(nodes, entry.name), entry.name);
                nodes[node].word = static_cast<WordIndex>(++usedWords);
                words[usedWords] = Word{entry.code};
            }
        }
    }

    bool add(View name, Native fn) { return fn && define(name, Word{fn}); }
    bool defineText(View name, View body) { return define(name, Word{body}); }

    // Starting a new program preserves the dictionary, data stack and RAM.
    // An unfinished program must be completed or explicitly cancelled first.
    bool start(View source) {
        if (state == Status::Running || executing) return false;
        diagnostic = {};
        pendingError = Error::None;
        frameCount = 0;
        enter(source);
        state = Status::Running;
        return true;
    }
    Status status() const { return state; }
    Diagnostic error() const { return diagnostic; }
    Error lastError() const { return diagnostic.code; }

    bool cancel() {
        if (executing) return false;
        frameCount = 0;
        state = Status::Idle;
        diagnostic = {};
        pendingError = Error::None;
        return true;
    }

    // Count dispatched tokens, not raw tokens consumed by a parsing primitive.
    // End-of-frame unwinding is free. step(0) does not advance the program.
    Status step(size_t budget = 1) {
        if (executing) return Status::Failed; // No re-entrant execution.
        if (state != Status::Running || !budget) return state;
        executing = true;
        while (budget && finishFrames()) {
            auto& frame = frames[frameCount - 1];
            const size_t level = frameCount - 1;
            const Token t = scan(frame.input);
            const size_t offset = frame.source.size() - frame.input.size() - t.text.size();
            pendingError = Error::None;
            bool ok;
            if (t.numeric) ok = push(t.value);
            else if (t.overflow) ok = fail(Error::NumberOverflow);
            else if (t.word || (SplitTrie && t.builtin)) {
                // RAM words take precedence over the built-ins.
                const Word w = resolve(t);
                if (w.isNative()) {
                    ok = w.native(*this, frame.input);
                    // A parsing native may consume a suffix, not substitute a
                    // different source. Normalize an empty view to its end.
                    if (ok && frame.input.empty())
                        frame.input = part(frame.source, frame.source.size(), 0);
                    else if (ok && (frame.input.size() > frame.source.size() ||
                             frame.input.data() != frame.source.data() +
                                                   (frame.source.size() - frame.input.size())))
                        ok = fail(Error::InvalidInput);
                }
                else if (!w.body.empty() && frameCount == frames.size())
                    ok = fail(Error::DepthLimit);
                else {
                    ok = !w.hasData() || push(w.data);
                    if (ok && !w.body.empty()) enter(w.body);
                }
            } else ok = fail(Error::UnknownWord);
            if (!ok) {
                stopWithError(pendingError == Error::None ? Error::NativeFailure : pendingError,
                              t.text, frame.source, offset, level);
                break;
            }
            --budget;
        }
        if (state == Status::Running) finishFrames();
        executing = false;
        return state;
    }
    Status run() {
        if (executing) return Status::Failed;
        while (state == Status::Running) step(SIZE_MAX);
        return state;
    }
    Status run(View source) { return start(source) ? run() : Status::Failed; }
    bool eval(View source) { return run(source) == Status::Done; }

    // Explicit, unrestricted 32-bit address backend for a trusted MCU console.
    // Invalid/unmapped or prohibited peripheral accesses may trigger a fault.
    static bool directRead(Cell address, Cell& value, size_t bytes) {
        if (!address) return false;
        const auto p = static_cast<uintptr_t>(address);
        if (bytes == 1) value = *reinterpret_cast<volatile const uint8_t*>(p);
        else if (bytes == 4 && !(address & 3u))
            value = *reinterpret_cast<volatile const Cell*>(p);
        else return false;
        return true;
    }
    static bool directWrite(Cell address, Cell value, size_t bytes) {
        if (!address) return false;
        const auto p = static_cast<uintptr_t>(address);
        if (bytes == 1) *reinterpret_cast<volatile uint8_t*>(p) = static_cast<uint8_t>(value);
        else if (bytes == 4 && !(address & 3u))
            *reinterpret_cast<volatile Cell*>(p) = value;
        else return false;
        return true;
    }

    // Public input access for custom parsing words. Text only, no lookup,
    // so skipping a branch does not search the dictionaries.
    View nextToken(View& input) const {
        skipWhite(input);
        size_t len = 0;
        while (len < input.size() && !white(input[len])) ++len;
        const View text = part(input, 0, len);
        input.remove_prefix(len);
        return text;
    }

    bool push(Cell v) {
        if (sp == stack.size()) return fail(Error::StackOverflow);
        stack[sp++] = v;
        return true;
    }
    bool pop(Cell& v) {
        if (!sp) return fail(Error::StackUnderflow);
        v = stack[--sp];
        return true;
    }
    size_t depth() const { return sp; }
    // RAM usage only. Includes built-ins in single-trie mode.
    size_t wordCount() const { return usedWords; }
    size_t nodeCount() const { return nextNode; } // Includes the root.
    static constexpr size_t builtinCount() { return BuiltinWords; }
    static constexpr size_t wordCapacity() { return N; }
    static constexpr size_t nodeCapacity() { return MaxNodes; }
    static constexpr size_t nodeSize() { return sizeof(Node); }
    static constexpr size_t stackCapacity() { return StackSize; }
    static constexpr size_t markCapacity() { return MaxMarks; }
    static constexpr size_t frameSize() { return sizeof(Frame); }

private:
    template<class T, size_t Size> using Array = SafeEmbeddedLibrary::Array<T, Size>;
    // A part of a view. Unlike substr(), it has no out-of-range runtime path.
    static constexpr View part(View text, size_t from, size_t length) {
        return View{text.data() + from, length};
    }

    // N and MaxNodes describe RAM only.
    static_assert(N > 0 && N <= 65535);
    static_assert(MaxName >= 7);
    static_assert(MaxNodes >= 2 && MaxNodes <= 65536);
    static_assert(StackSize > 0 && StackSize <= UINT32_MAX);
    static_assert(MaxDepth < SIZE_MAX);
    // Node index 0 is the root / null link; word index 0 means no word.
    using NodeIndex = std::conditional_t<(MaxNodes <= 256), uint8_t, uint16_t>;
    using WordIndex = std::conditional_t<(N <= 255), uint8_t, uint16_t>;
    struct Word {
        // CREATE addresses are 4-byte aligned, so neither tag can be an address.
        static constexpr Cell TextTag = UINT32_MAX, NativeTag = UINT32_MAX - 1;
        union {
            Native native;
            View body;
        };
        Cell data;

        constexpr Word() : body{}, data(TextTag) {}
        constexpr explicit Word(Native fn) : native(fn), data(NativeTag) {}
        constexpr explicit Word(View text, Cell address = TextTag) : body(text), data(address) {}
        constexpr bool isNative() const { return data == NativeTag; }
        constexpr bool hasData() const { return data != TextTag && !isNative(); }
    };
    template<class Index, class Id> struct TrieNode {
        Index child = 0, sibling = 0;
        Id word = 0;
        char ch = 0;
    };
    using Node = TrieNode<NodeIndex, WordIndex>;
    struct Token { View text; WordIndex word; uint8_t builtin; bool numeric, overflow; Cell value; };
    struct Frame {
        View input;
        View source; // Original bounds, also used to restore marks and diagnose.
        // SEL::Array has no empty form, so MaxMarks == 0 keeps one unused slot.
        Array<size_t, MaxMarks ? MaxMarks : 1> marks{}; // Remaining bytes; end is invariant.
        size_t used = 0;
        WordIndex created = 0; // Unconsumed CREATE in this invocation/subcalls.
    };

    // Immutable dictionary of the native words, built by the compiler and
    // placed in FLASH. Only the code pointer is needed for each word.
    static constexpr size_t BuiltinWords = 37, BuiltinNodes = 111; // Includes the root.
    static_assert(SplitTrie || (N >= BuiltinWords && MaxNodes >= BuiltinNodes),
                  "The single RAM trie must fit all built-ins");
    struct Builtin { View name; Native code; };
    struct Rom {
        Array<TrieNode<uint8_t, uint8_t>, BuiltinNodes> nodes{};
        Array<Native, BuiltinWords> code{};
        Array<uint8_t, 96> first{}; // Root child for ASCII 32..127.
    };
    static consteval Array<Builtin, BuiltinWords> builtins() {
        return {{
            // Words that read the input on their own.
            {":", [](TinyForth& f, View& in) { return f.colon(in); }},
            {"(", [](TinyForth& f, View& in) { return skipParen(in) || f.fail(Error::SyntaxError); }},

            {"CREATE", [](TinyForth& f, View&) { return f.create(); }},
            {"DOES>", [](TinyForth& f, View& in) { return f.does(in); }},
            {"HERE", [](TinyForth& f, View&) { return f.push(f.here); }},
            {"ALLOT", [](TinyForth& f, View&) { return f.allot(); }},
            {",", [](TinyForth& f, View&) { return f.comma(); }},

            // Stack primitives.
            {"DUP", [](TinyForth& f, View&) {
                return f.sp ? f.push(f.stack[f.sp - 1]) : f.fail(Error::StackUnderflow);
            }},
            {"DROP", [](TinyForth& f, View&) {
                Cell x; return f.pop(x);
            }},
            {"SWAP", [](TinyForth& f, View&) {
                if (f.sp < 2) return f.fail(Error::StackUnderflow);
                const auto x = f.stack[f.sp - 1];
                f.stack[f.sp - 1] = f.stack[f.sp - 2];
                f.stack[f.sp - 2] = x;
                return true;
            }},
            {"OVER", [](TinyForth& f, View&) {
                return f.sp >= 2 ? f.push(f.stack[f.sp - 2]) : f.fail(Error::StackUnderflow);
            }},

            {"ROT", [](TinyForth& f, View&) {
                if (f.sp < 3) return f.fail(Error::StackUnderflow);
                const auto x = f.stack[f.sp - 3];
                f.stack[f.sp - 3] = f.stack[f.sp - 2];
                f.stack[f.sp - 2] = f.stack[f.sp - 1];
                f.stack[f.sp - 1] = x;
                return true;
            }},
            {"DEPTH", [](TinyForth& f, View&) { return f.push(static_cast<Cell>(f.sp)); }},
            {"PICK", [](TinyForth& f, View&) {
                if (!f.sp) return f.fail(Error::StackUnderflow);
                const Cell index = f.stack[f.sp - 1];
                if (index >= f.sp - 1) return f.fail(Error::InvalidIndex);
                f.stack[f.sp - 1] = f.stack[f.sp - 2 - index];
                return true;
            }},

            // Arithmetic and logical primitives.
            {"+", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a + b; }); }},
            {"-", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a - b; }); }},
            {"*", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a * b; }); }},
            {"/", [](TinyForth& f, View&) { return f.divide(); }},
            {"AND", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a & b; }); }},
            {"OR", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a | b; }); }},
            {"XOR", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a ^ b; }); }},
            {"LSHIFT", [](TinyForth& f, View&) { return f.shift(false); }},
            {"RSHIFT", [](TinyForth& f, View&) { return f.shift(true); }},
            {"INVERT", [](TinyForth& f, View&) {
                if (!f.sp) return f.fail(Error::StackUnderflow);
                f.stack[f.sp - 1] = ~f.stack[f.sp - 1]; return true;
            }},
            {"0=", [](TinyForth& f, View&) {
                if (!f.sp) return f.fail(Error::StackUnderflow);
                auto& x = f.stack[f.sp - 1]; x = x == 0 ? ~Cell{0} : 0; return true;
            }},
            {"0<", [](TinyForth& f, View&) {
                if (!f.sp) return f.fail(Error::StackUnderflow);
                auto& x = f.stack[f.sp - 1]; x = x & 0x80000000u ? ~Cell{0} : 0; return true;
            }},

            // Memory words use the chosen platform backend.
            {"@",  [](TinyForth& f, View&) { return f.memory(false, 4); }},
            {"!",  [](TinyForth& f, View&) { return f.memory(true, 4); }},
            {"C@", [](TinyForth& f, View&) { return f.memory(false, 1); }},
            {"C!", [](TinyForth& f, View&) { return f.memory(true, 1); }},

            // Generic source-flow primitives for words in the Forth library.
            {"MARK",    [](TinyForth& f, View&) { return f.mark(); }},
            {"?BACK",   [](TinyForth& f, View&) { return f.back(); }},
            {"?UNMARK", [](TinyForth& f, View&) { return f.unmark(); }},
            {"?SKIP",   [](TinyForth& f, View& in) { return f.skip(in); }},

            // Optional character output.
            {"EMIT", [](TinyForth& f, View&) {
                Cell x;
                if (!f.output) return f.fail(Error::MissingBackend);
                if (!f.pop(x)) return false;
                f.output(static_cast<char>(x));
                return true;
            }},
            {"WORDS", [](TinyForth& f, View&) { return f.printWords(); }},
            {".", [](TinyForth& f, View&) { return f.printNumber(); }},
        }};
    }
    static consteval Rom makeRom() {
        Rom result;
        size_t next = 1, id = 0;
        for (const auto& word : builtins()) {
            result.code[id++] = word.code;
            const auto node = insert(result.nodes, next, locate(result.nodes, word.name), word.name);
            result.nodes[node].word = static_cast<uint8_t>(id);
        }
        for (size_t i = result.nodes[0].child; i; i = result.nodes[i].sibling)
            result.first[static_cast<unsigned char>(result.nodes[i].ch) - 32u] = static_cast<uint8_t>(i);
        return result;
    }
    static constexpr Rom rom = makeRom();

    Array<Cell, StackSize> stack{};
    size_t sp = 0;
    Array<Node, MaxNodes> nodes{};
    Array<Word, N + 1> words{};
    size_t nextNode = 1, usedWords = 0; // Counters can reach capacity, not just the last index.
    Emit output;
    Read read;
    Write write;
    Cell base, here, limit; // Backend addresses, limit is exclusive.
    Array<Frame, MaxDepth + 1> frames{};
    size_t frameCount = 0;
    Status state = Status::Idle;
    bool executing = false;
    Error pendingError = Error::None;
    Diagnostic diagnostic{};

    bool fail(Error error) {
        pendingError = error;
        return false;
    }
    void stopWithError(Error code, View token, View source, size_t offset, size_t depth) {
        diagnostic = {code, token, source, offset, depth};
        frameCount = 0;
        state = Status::Failed;
    }
    void enter(View source) {
        auto& frame = frames[frameCount++];
        frame.input = source;
        frame.source = source;
        frame.used = 0;
        frame.created = 0;
    }
    static void skipWhite(View& source) {
        while (!source.empty() && white(source.front())) source.remove_prefix(1);
    }
    bool finishFrames() {
        while (frameCount) {
            auto& frame = frames[frameCount - 1];
            skipWhite(frame.input);
            if (!frame.input.empty()) return true;
            if (frame.used) {
                stopWithError(Error::InvalidControlFlow, frame.input, frame.source,
                              frame.source.size(), frameCount - 1);
                return false;
            }
            const auto created = frame.created;
            --frameCount;
            // A helper may CREATE for its caller; a completed DOES> consumes
            // that association, so unrelated later calls cannot steal it.
            if (frameCount && created) frames[frameCount - 1].created = created;
        }
        state = Status::Done;
        return false;
    }

    static bool white(char c) { return static_cast<unsigned char>(c) <= ' '; }
    // Trie operations shared by the FLASH and RAM dictionaries.
    static constexpr bool before(char a, char b) { return std::char_traits<char>::lt(a, b); }
    template<class Nodes>
    static size_t child(const Nodes& nodes, size_t node, char ch) {
        for (size_t i = nodes[node].child; i; i = nodes[i].sibling) {
            if (nodes[i].ch == ch) return i;
            if (before(ch, nodes[i].ch)) break;
        }
        return 0;
    }
    // Longest existing prefix and the insertion point in its sorted siblings.
    struct Place { size_t node = 0, prev = 0, next = 0, matched = 0; };
    template<class Nodes>
    static constexpr Place locate(const Nodes& nodes, View name) {
        Place p;
        for (; p.matched < name.size(); ++p.matched) {
            const char ch = name[p.matched];
            p.prev = 0;
            p.next = nodes[p.node].child;
            while (p.next && before(nodes[p.next].ch, ch)) {
                p.prev = p.next;
                p.next = nodes[p.next].sibling;
            }
            if (!p.next || nodes[p.next].ch != ch) break;
            p.node = p.next;
        }
        return p;
    }
    // Append the missing suffix; the caller has checked the capacity.
    // Only the first new node has siblings. The rest form a new chain.
    template<class Nodes>
    static constexpr size_t insert(Nodes& nodes, size_t& nextNode, Place p, View name) {
        using Index = decltype(nodes[0].child);
        for (; p.matched < name.size(); ++p.matched) {
            const auto i = static_cast<Index>(nextNode++);
            nodes[i] = {0, static_cast<Index>(p.next), 0, name[p.matched]};
            if (p.prev) nodes[p.prev].sibling = i;
            else nodes[p.node].child = i;
            p.node = i;
            p.prev = p.next = 0;
        }
        return p.node;
    }

    WordIndex define(View name, Word word) {
        if (name.empty() || name.size() > MaxName) return fail(Error::InvalidName);
        Literal literal;
        for (size_t i = 0; i < name.size(); ++i) {
            if (white(name[i])) return fail(Error::InvalidName);
            literal.consume(name[i], i);
        }
        // Even an overflowing literal is reserved and cannot name a word.
        if (literal.complete()) return fail(Error::InvalidName);

        // Do not modify the trie until both pools have room. A built-in is
        // redefined by a RAM word of the same name, which is found first.
        const Place place = locate(nodes, name);
        if (place.matched == name.size() && nodes[place.node].word) {
            const auto id = nodes[place.node].word;
            // Redefinition invalidates any pending CREATE referring to this slot.
            for (size_t i = 0; i < frameCount; ++i)
                if (frames[i].created == id) frames[i].created = 0;
            words[id] = word;
            return id;
        }

        if (usedWords == N) return fail(Error::DictionaryFull);
        if (name.size() - place.matched > MaxNodes - nextNode) return fail(Error::NodePoolFull);

        const auto node = insert(nodes, nextNode, place, name);
        const auto id = nodes[node].word = static_cast<WordIndex>(++usedWords);
        words[id] = word;
        return id;
    }

    static constexpr Cell digitValue(char ch) {
        if (ch >= '0' && ch <= '9') return static_cast<Cell>(ch - '0');
        if (ch >= 'a' && ch <= 'f') return static_cast<Cell>(ch - 'a') + 10u;
        if (ch >= 'A' && ch <= 'F') return static_cast<Cell>(ch - 'A') + 10u;
        return UINT32_MAX;
    }

    // Shared by token scanning and name validation. Syntax remains independent
    // of overflow because a later non-digit can still turn a number into a word.
    struct Literal {
        bool numeric = true, digits = false, negative = false, overflow = false;
        Cell value = 0, radix = 10, maxValue = UINT32_MAX / 10u;

        bool complete() const { return numeric && digits; }

        void consume(char ch, size_t pos) {
            if (!numeric) return;
            if (negative) numeric = false; // The sign must be the last character.
            else if (ch == '-') {
                negative = true;
                numeric = digits;
            } else if (pos == 0 && ch == '0') {
                radix = 8; maxValue = UINT32_MAX / 8u;
                digits = true;
            } else if (pos == 1 && radix == 8 && ch == 'b') {
                radix = 2; maxValue = UINT32_MAX / 2u;
                digits = false;
            } else if (pos == 1 && radix == 8 && (ch == 'x' || ch == 'h')) {
                radix = 16; maxValue = UINT32_MAX / 16u;
                digits = false;
            } else {
                const Cell d = digitValue(ch);
                if (d >= radix) { numeric = false; return; }
                digits = true;
                const Cell next = value * radix + d;
                if (value > maxValue || next < d) overflow = true;
                else if (!overflow) value = next;
            }
        }
    };

    Word resolve(const Token& t) const {
        if constexpr (SplitTrie) {
            if (!t.word) return Word{rom.code[t.builtin - 1]};
        }
        return words[t.word];
    }

    // Follow the configured trie(s) and recognize literals in one pass.
    Token scan(View& src) const {
        skipWhite(src);
        size_t node = 0, romNode = 0;
        bool match = true, romMatch = true;
        Literal literal;
        // Only a leading digit starts the literal scanner.
        literal.numeric = !src.empty() && src.front() >= '0' && src.front() <= '9';
        size_t len = 0;

        for (; len < src.size() && !white(src[len]); ++len) {
            const char ch = src[len];
            if (match) {
                node = child(nodes, node, ch);
                match = node != 0;
            }
            if constexpr (SplitTrie) {
                if (romMatch) {
                    // The root has many children, so its level uses a direct table.
                    if (len) romNode = child(rom.nodes, romNode, ch);
                    else {
                        const size_t i = static_cast<unsigned char>(ch) - size_t{32};
                        romNode = i < rom.first.size() ? rom.first[i] : 0;
                    }
                    romMatch = romNode != 0;
                }
            }
            if (literal.numeric) literal.consume(ch, len);
        }
        const bool numeric = literal.complete();
        const bool overflow = literal.overflow || (literal.negative && literal.value > 0x80000000u);
        uint8_t builtin = 0;
        if constexpr (SplitTrie) {
            if (romMatch) builtin = rom.nodes[romNode].word;
        }
        Token t{part(src, 0, len), match ? nodes[node].word : WordIndex{0},
                builtin,
                numeric && !overflow, numeric && overflow,
                literal.negative ? Cell{0} - literal.value : literal.value};
        src.remove_prefix(len);
        return t;
    }

    // MARK and ?BACK operate on the calling word's input, not their wrapper.
    Frame* caller() { return frameCount > 1 ? &frames[frameCount - 2] : nullptr; }
    bool mark() {
        auto* p = caller();
        if (!p) return fail(Error::InvalidControlFlow);
        if (p->used == MaxMarks) return fail(Error::MarkOverflow);
        p->marks[p->used++] = p->input.size();
        return true;
    }
    bool back() {
        auto* p = caller();
        if (!p || !p->used) return fail(Error::InvalidControlFlow);
        if (!sp) return fail(Error::StackUnderflow);
        if (stack[--sp]) {
            const size_t remaining = p->marks[p->used - 1];
            if (remaining > p->source.size())
                return fail(Error::InvalidControlFlow);
            p->input = p->source;
            p->input.remove_prefix(p->source.size() - remaining);
        } else --p->used;
        return true;
    }
    bool unmark() {
        auto* p = caller();
        if (!p || !p->used) return fail(Error::InvalidControlFlow);
        if (!sp) return fail(Error::StackUnderflow);
        if (stack[--sp]) --p->used;
        return true;
    }

    // ( flag -- ) ?SKIP opener middle closer... |
    // The delimiter specification is read from the wrapper's input.
    // The actual skip is performed on that wrapper's caller.
    // "-" means no middle delimiter. Nested opener/closers are balanced.
    bool skip(View& spec) {
        const auto opener = nextToken(spec);
        const auto middle = nextToken(spec);
        Array<View, 4> closers{};
        size_t count = 0;
        if (opener.empty() || middle.empty()) return fail(Error::SyntaxError);
        for (;;) {
            auto t = nextToken(spec);
            if (t == "|") break;
            if (t.empty() || count == closers.size()) return fail(Error::SyntaxError);
            closers[count++] = t;
        }
        auto* p = caller();
        if (!p || !count) return fail(Error::InvalidControlFlow);
        if (!sp) return fail(Error::StackUnderflow);
        if (!stack[--sp]) return true;

        size_t nesting = 0;
        for (;;) {
            const auto t = nextToken(p->input);
            if (t.empty()) return fail(Error::SyntaxError);
            if (t == "(") {
                if (!skipParen(p->input)) return fail(Error::SyntaxError);
                continue;
            }
            if (t == opener) { ++nesting; continue; }

            bool close = false;
            for (size_t i = 0; i < count; ++i)
                if (t == closers[i]) { close = true; break; }
            if (close) {
                if (!nesting) return true;
                --nesting;
            }
            else if (!nesting && middle != "-" && t == middle) return true;
        }
    }

    bool create() {
        // Even nested helpers parse the name from the original input.
        const Cell padding = (0u - here) & 3u;
        if (base >= limit || here > limit || padding > limit - here)
            return fail(Error::InvalidAddress);
        const auto name = nextToken(frames[0].input);
        const auto id = define(name, Word{View{}, here + padding});
        if (!id) return false;
        here += padding;
        frames[frameCount - 1].created = id;
        return true;
    }

    bool does(View& input) {
        auto& frame = frames[frameCount - 1];
        const auto id = frame.created;
        if (!caller() || frame.used || !id || !words[id].hasData())
            return fail(Error::InvalidControlFlow);
        // Share the remaining text (possibly in FLASH) with this invocation's word.
        words[id].body = input;
        frame.created = 0;
        input.remove_prefix(input.size());
        return true;
    }

    bool allot() {
        if (!sp) return fail(Error::StackUnderflow);
        const int64_t next = int64_t(here) + static_cast<int32_t>(stack[sp - 1]);
        if (next < base || next > limit) return fail(Error::InvalidAddress);
        here = static_cast<Cell>(next);
        --sp;
        return true;
    }

    bool comma() {
        if (!sp) return fail(Error::StackUnderflow);
        if (!write) return fail(Error::MissingBackend);
        if ((here & 3u) || here > limit || limit - here < 4) return fail(Error::InvalidAddress);
        if (!write(here, stack[sp - 1], 4)) return fail(Error::BackendFailure);
        here += 4;
        --sp;
        return true;
    }

    // Implementation of ":" -- the same status as any other native word.
    bool colon(View& input) {
        const auto name = nextToken(input);
        if (name.empty()) return fail(Error::InvalidName);
        const auto body = input;
        while (true) {
            const auto t = nextToken(input);
            if (t.empty() || t == ":") return fail(Error::SyntaxError); // no nested definitions
            if (t == ";") {
                const auto n = static_cast<size_t>(t.data() - body.data());
                return defineText(name, part(body, 0, n));
            }
            // Ignore terminators in comments; comments remain in the body.
            if (t == "(" && !skipParen(input)) return fail(Error::SyntaxError);
        }
    }

    static bool skipParen(View& in) {
        const auto p = in.find(')');
        if (p == View::npos) return false;
        in.remove_prefix(p + 1);
        return true;
    }
    // Signed cell division, truncated toward zero. Reject division faults.
    bool divide() {
        if (sp < 2) return fail(Error::StackUnderflow);
        const auto a = static_cast<int32_t>(stack[sp - 2]);
        const auto b = static_cast<int32_t>(stack[sp - 1]);
        if (b == 0) return fail(Error::DivisionByZero);
        if (a == INT32_MIN && b == -1) return fail(Error::ArithmeticOverflow);
        stack[sp - 2] = static_cast<Cell>(a / b);
        --sp;
        return true;
    }
    bool shift(bool right) {
        if (sp < 2) return fail(Error::StackUnderflow);
        const Cell count = stack[sp - 1];
        if (count >= 32) return fail(Error::InvalidShift);
        auto& value = stack[sp - 2];
        value = right ? value >> count : value << count;
        --sp;
        return true;
    }
    bool memory(bool store, size_t bytes) {
        if (store) {
            if (sp < 2) return fail(Error::StackUnderflow);
            if (!write) return fail(Error::MissingBackend);
            const auto address = stack[sp - 1];
            auto value = stack[sp - 2];
            if (bytes == 4 && (address & 3u)) return fail(Error::InvalidAddress);
            if (bytes == 1) value &= 0xffu;
            if (!write(address, value, bytes)) return fail(Error::BackendFailure);
            sp -= 2;
        } else {
            if (!sp) return fail(Error::StackUnderflow);
            if (!read) return fail(Error::MissingBackend);
            const auto address = stack[sp - 1];
            if (bytes == 4 && (address & 3u)) return fail(Error::InvalidAddress);
            Cell value;
            if (!read(address, value, bytes)) return fail(Error::BackendFailure);
            stack[sp - 1] = bytes == 1 ? value & 0xffu : value;
        }
        return true;
    }

    template<class Op> bool binary(Op op) {
        if (sp < 2) return fail(Error::StackUnderflow);
        stack[sp - 2] = op(stack[sp - 2], stack[sp - 1]);
        --sp;
        return true;
    }
    bool printWords() {
        if (!output) return fail(Error::MissingBackend);
        if constexpr (SplitTrie) return printMergedWords();

        Array<NodeIndex, MaxName> path;
        size_t depth = 0;
        bool first = true;
        NodeIndex node = nodes[0].child;
        while (node) {
            path[depth++] = node;
            if (nodes[node].word) {
                if (!first) output(' ');
                first = false;
                for (size_t i = 0; i < depth; ++i) output(nodes[path[i]].ch);
            }
            node = nodes[node].child;
            while (!node && depth) node = nodes[path[--depth]].sibling;
        }
        output('\n');
        return true;
    }

    // Walk both sorted tries together; a redefined name is printed once.
    bool printMergedWords() {
        struct Level { size_t flash, ram; };
        Array<Level, MaxName + 1> path;
        Array<char, MaxName> name;
        size_t depth = 0;
        bool first = true;
        path[0] = {rom.nodes[0].child, nodes[0].child};
        for (;;) {
            auto& at = path[depth];
            if (!at.flash && !at.ram) {
                if (!depth) break;
                --depth;
                continue;
            }
            const auto& a = rom.nodes[at.flash];
            const auto& b = nodes[at.ram];
            const bool useFlash = at.flash && (!at.ram || !before(b.ch, a.ch));
            const bool useRam = at.ram && (!at.flash || !before(a.ch, b.ch));
            name[depth++] = useFlash ? a.ch : b.ch;
            if ((useFlash && a.word) || (useRam && b.word)) {
                if (!first) output(' ');
                first = false;
                for (size_t i = 0; i < depth; ++i) output(name[i]);
            }
            path[depth] = {useFlash ? a.child : size_t{0}, useRam ? b.child : size_t{0}};
            if (useFlash) at.flash = a.sibling;
            if (useRam) at.ram = b.sibling;
        }
        output('\n');
        return true;
    }

    bool printNumber() {
        Cell value;
        if (!output) return fail(Error::MissingBackend);
        if (!pop(value)) return false;
        if (value & 0x80000000u) {
            output('-');
            value = Cell{0} - value;
        }
        char digits[10];
        size_t n = 0;
        do {
            digits[n++] = static_cast<char>('0' + value % 10u);
            value /= 10u;
        } while (value);
        while (n) output(digits[--n]);
        output(' ');
        return true;
    }
};
