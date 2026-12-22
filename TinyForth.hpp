#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

// Text interpreter. Buffers containing definitions must remain alive
// and unchanged for the lifetime of those definitions.
template<size_t N = 80, size_t MaxName = 12, size_t MaxDepth = 16,
         size_t MaxNodes = 256, size_t StackSize = 64, size_t MaxMarks = 8>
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
        // Words that read the input on their own.
        add(":", [](TinyForth& f, View& in) { return f.colon(in); });
        add("(", [](TinyForth& f, View& in) { return skipParen(in) || f.fail(Error::SyntaxError); });

        add("CREATE", [](TinyForth& f, View&) { return f.create(); });
        add("DOES>", [](TinyForth& f, View& in) { return f.does(in); });
        add("HERE", [](TinyForth& f, View&) { return f.push(f.here); });
        add("ALLOT", [](TinyForth& f, View&) { return f.allot(); });
        add(",", [](TinyForth& f, View&) { return f.comma(); });

        // Stack primitives.
        add("DUP", [](TinyForth& f, View&) {
            return f.sp ? f.push(f.stack[f.sp - 1]) : f.fail(Error::StackUnderflow);
        });
        add("DROP", [](TinyForth& f, View&) {
            Cell x; return f.pop(x);
        });
        add("SWAP", [](TinyForth& f, View&) {
            if (f.sp < 2) return f.fail(Error::StackUnderflow);
            const auto x = f.stack[f.sp - 1];
            f.stack[f.sp - 1] = f.stack[f.sp - 2];
            f.stack[f.sp - 2] = x;
            return true;
        });
        add("OVER", [](TinyForth& f, View&) {
            return f.sp >= 2 ? f.push(f.stack[f.sp - 2]) : f.fail(Error::StackUnderflow);
        });

        add("ROT", [](TinyForth& f, View&) {
            if (f.sp < 3) return f.fail(Error::StackUnderflow);
            const auto x = f.stack[f.sp - 3];
            f.stack[f.sp - 3] = f.stack[f.sp - 2];
            f.stack[f.sp - 2] = f.stack[f.sp - 1];
            f.stack[f.sp - 1] = x;
            return true;
        });
        add("DEPTH", [](TinyForth& f, View&) { return f.push(static_cast<Cell>(f.sp)); });
        add("PICK", [](TinyForth& f, View&) {
            if (!f.sp) return f.fail(Error::StackUnderflow);
            const Cell index = f.stack[f.sp - 1];
            if (index >= f.sp - 1) return f.fail(Error::InvalidIndex);
            f.stack[f.sp - 1] = f.stack[f.sp - 2 - index];
            return true;
        });

        // Arithmetic and logical primitives.
        add("+", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a + b; }); });
        add("-", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a - b; }); });
        add("*", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a * b; }); });
        add("/", [](TinyForth& f, View&) { return f.divide(); });
        add("AND", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a & b; }); });
        add("OR", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a | b; }); });
        add("XOR", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a ^ b; }); });
        add("LSHIFT", [](TinyForth& f, View&) { return f.shift(false); });
        add("RSHIFT", [](TinyForth& f, View&) { return f.shift(true); });
        add("INVERT", [](TinyForth& f, View&) {
            if (!f.sp) return f.fail(Error::StackUnderflow);
            f.stack[f.sp - 1] = ~f.stack[f.sp - 1]; return true;
        });
        add("0=", [](TinyForth& f, View&) {
            if (!f.sp) return f.fail(Error::StackUnderflow);
            auto& x = f.stack[f.sp - 1]; x = x == 0 ? ~Cell{0} : 0; return true;
        });
        add("0<", [](TinyForth& f, View&) {
            if (!f.sp) return f.fail(Error::StackUnderflow);
            auto& x = f.stack[f.sp - 1]; x = x & 0x80000000u ? ~Cell{0} : 0; return true;
        });

        // Memory words use the chosen platform backend.
        add("@",  [](TinyForth& f, View&) { return f.memory(false, 4); });
        add("!",  [](TinyForth& f, View&) { return f.memory(true, 4); });
        add("C@", [](TinyForth& f, View&) { return f.memory(false, 1); });
        add("C!", [](TinyForth& f, View&) { return f.memory(true, 1); });

        // Generic source-flow primitives for words in the Forth library.
        add("MARK",    [](TinyForth& f, View&) { return f.mark(); });
        add("?BACK",   [](TinyForth& f, View&) { return f.back(); });
        add("?UNMARK", [](TinyForth& f, View&) { return f.unmark(); });
        add("?SKIP",   [](TinyForth& f, View& in) { return f.skip(in); });

        // Optional character output.
        add("EMIT", [](TinyForth& f, View&) {
            Cell x;
            if (!f.output) return f.fail(Error::MissingBackend);
            if (!f.pop(x)) return false;
            f.output(static_cast<char>(x));
            return true;
        });
        add("WORDS", [](TinyForth& f, View&) { return f.printWords(); });
        add(".", [](TinyForth& f, View&) { return f.printNumber(); });
    }

    bool add(View name, Native fn) { return fn && define(name, {fn, {}}); }
    bool defineText(View name, View body) { return define(name, {nullptr, body}); }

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
            else if (t.word) {
                const Word w = words[t.word];
                if (w.native) {
                    ok = w.native(*this, frame.input);
                    // A parsing native may consume a suffix, not substitute a
                    // different source. Normalize an empty view to its end.
                    if (ok && frame.input.empty())
                        frame.input = frame.source.substr(frame.source.size());
                    else if (ok && (frame.input.size() > frame.source.size() ||
                             frame.input.data() != frame.source.data() +
                                                   (frame.source.size() - frame.input.size())))
                        ok = fail(Error::InvalidInput);
                }
                else if (!w.body.empty() && frameCount == frames.size())
                    ok = fail(Error::DepthLimit);
                else {
                    ok = w.data == UINT32_MAX || push(w.data);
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

    // Public input access for custom parsing words.
    View nextToken(View& input) const { return scan(input).text; }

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
    size_t wordCount() const { return usedWords; }
    size_t nodeCount() const { return nextNode; } // Includes the root.
    static constexpr size_t wordCapacity() { return N; }
    static constexpr size_t nodeCapacity() { return MaxNodes; }
    static constexpr size_t nodeSize() { return sizeof(Node); }
    static constexpr size_t stackCapacity() { return StackSize; }
    static constexpr size_t markCapacity() { return MaxMarks; }
    static constexpr size_t frameSize() { return sizeof(Frame); }

private:
    // The built-ins occupy 37 words; 111 nodes (including the root).
    static_assert(N >= 37 && N <= 65535);
    static_assert(MaxName >= 7);
    static_assert(MaxNodes >= 111 && MaxNodes <= 65536);
    static_assert(StackSize > 0 && StackSize <= UINT32_MAX);
    static_assert(MaxDepth < SIZE_MAX);
    // Node index 0 is the root / null link; word index 0 means no word.
    using NodeIndex = std::conditional_t<(MaxNodes <= 256), uint8_t, uint16_t>;
    using WordIndex = std::conditional_t<(N <= 255), uint8_t, uint16_t>;
    struct Word {
        Native native = nullptr;
        View body{};
        Cell data = UINT32_MAX; // CREATE addresses are always aligned.
    };
    struct Node {
        NodeIndex child = 0, sibling = 0;
        WordIndex word = 0;
        char ch = 0;
    };
    struct Token { View text; WordIndex word; bool numeric, overflow; Cell value; };
    struct Frame {
        View input;
        View source; // Original bounds, also used to restore marks and diagnose.
        std::array<size_t, MaxMarks> marks{}; // Remaining bytes; end is invariant.
        size_t used = 0;
        WordIndex created = 0; // Unconsumed CREATE in this invocation/subcalls.
    };

    std::array<Cell, StackSize> stack{};
    size_t sp = 0;
    std::array<Node, MaxNodes> nodes{};
    std::array<Word, N + 1> words{};
    size_t nextNode = 1, usedWords = 0; // Counters can reach capacity, not just the last index.
    Emit output;
    Read read;
    Write write;
    Cell base, here, limit; // Backend addresses, limit is exclusive.
    std::array<Frame, MaxDepth + 1> frames{};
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
    NodeIndex child(NodeIndex node, char ch) const {
        for (auto i = nodes[node].child; i; i = nodes[i].sibling) {
            if (nodes[i].ch == ch) return i;
            if (std::char_traits<char>::lt(ch, nodes[i].ch)) break;
        }
        return 0;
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

        // Find the existing prefix and the insertion point in its sorted
        // sibling list. Do not modify the trie until both pools have room.
        NodeIndex node = 0, prev = 0, next = 0;
        size_t matched = 0;
        for (; matched < name.size(); ++matched) {
            const char ch = name[matched];
            prev = 0;
            next = nodes[node].child;
            while (next && std::char_traits<char>::lt(nodes[next].ch, ch)) {
                prev = next;
                next = nodes[next].sibling;
            }
            if (!next || nodes[next].ch != ch) break;
            node = next;
        }
        if (matched == name.size() && nodes[node].word) {
            const auto id = nodes[node].word;
            // Redefinition invalidates any pending CREATE referring to this slot.
            for (size_t i = 0; i < frameCount; ++i)
                if (frames[i].created == id) frames[i].created = 0;
            words[id] = word;
            return id;
        }

        if (usedWords == N) return fail(Error::DictionaryFull);
        if (name.size() - matched > MaxNodes - nextNode) return fail(Error::NodePoolFull);

        // Only the first new node has siblings. The rest form a new chain.
        for (; matched < name.size(); ++matched) {
            const auto i = static_cast<NodeIndex>(nextNode++);
            nodes[i] = {0, next, 0, name[matched]};
            if (prev) nodes[prev].sibling = i;
            else nodes[node].child = i;
            node = i;
            prev = next = 0;
        }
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

    // Follow the trie and recognize literals in one pass.
    Token scan(View& src) const {
        skipWhite(src);
        NodeIndex node = 0;
        bool match = true;
        Literal literal;
        size_t len = 0;

        for (; len < src.size() && !white(src[len]); ++len) {
            const char ch = src[len];
            if (match) {
                node = child(node, ch);
                match = node != 0;
            }
            literal.consume(ch, len);
        }
        const bool numeric = literal.complete();
        const bool overflow = literal.overflow || (literal.negative && literal.value > 0x80000000u);
        Token t{src.substr(0, len), match ? nodes[node].word : WordIndex{0},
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
        if (p->used == p->marks.size()) return fail(Error::MarkOverflow);
        p->marks[p->used++] = p->input.size();
        return true;
    }
    bool back() {
        auto* p = caller();
        if (!p || !p->used) return fail(Error::InvalidControlFlow);
        if (!sp) return fail(Error::StackUnderflow);
        if (stack[--sp]) {
            const size_t remaining = p->marks[p->used - 1];
            // Avoid string_view::substr's out-of-range C++ runtime path.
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
        std::array<View, 4> closers{};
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
        const auto id = define(name, {nullptr, {}, here + padding});
        if (!id) return false;
        here += padding;
        frames[frameCount - 1].created = id;
        return true;
    }

    bool does(View& input) {
        auto& frame = frames[frameCount - 1];
        const auto id = frame.created;
        if (!caller() || frame.used || !id || words[id].data == UINT32_MAX)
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
                return defineText(name, body.substr(0, n));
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
        std::array<NodeIndex, MaxName> path;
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
