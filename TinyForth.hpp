#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

// Text interpreter. Buffers containing definitions must remain alive
// and unchanged for the lifetime of those definitions.
template<size_t N = 64, size_t MaxName = 12, size_t MaxDepth = 16,
         size_t MaxNodes = 256>
class TinyForth {
public:
    using Cell = uint32_t;
    using View = std::string_view;
    using Native = bool (*)(TinyForth&, View& input);
    using Emit = void (*)(char);
    using Read = bool (*)(Cell address, Cell& value, size_t bytes);
    using Write = bool (*)(Cell address, Cell value, size_t bytes);

    explicit TinyForth(Emit out = nullptr, Read rd = nullptr, Write wr = nullptr)
        : TinyForth(out, rd, wr, 0, (rd == directRead || wr == directWrite) ? 0 : 65536) {}

    // [dataBegin, dataEnd) is writable RAM in the backend address space.
    TinyForth(Emit out, Read rd, Write wr, Cell dataBegin, Cell dataEnd)
        : output(out), read(rd), write(wr),
          base(dataBegin), here(dataBegin), limit(dataEnd) {
        // Words that read the input on their own.
        add(":", [](TinyForth& f, View& in) { return f.colon(in); });
        add("(", [](TinyForth&, View& in) { return skipParen(in); });

        add("CREATE", [](TinyForth& f, View&) { return f.create(); });
        add("DOES>", [](TinyForth& f, View& in) { return f.does(in); });
        add("HERE", [](TinyForth& f, View&) { return f.push(f.here); });
        add("ALLOT", [](TinyForth& f, View&) { return f.allot(); });
        add(",", [](TinyForth& f, View&) { return f.comma(); });

        // Stack primitives.
        add("DUP", [](TinyForth& f, View&) {
            return f.sp && f.push(f.stack[f.sp - 1]);
        });
        add("DROP", [](TinyForth& f, View&) {
            Cell x; return f.pop(x);
        });
        add("SWAP", [](TinyForth& f, View&) {
            if (f.sp < 2) return false;
            const auto x = f.stack[f.sp - 1];
            f.stack[f.sp - 1] = f.stack[f.sp - 2];
            f.stack[f.sp - 2] = x;
            return true;
        });
        add("OVER", [](TinyForth& f, View&) {
            return f.sp >= 2 && f.push(f.stack[f.sp - 2]);
        });

        // Arithmetic and logical primitives.
        add("+", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a + b; }); });
        add("-", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a - b; }); });
        add("*", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a * b; }); });
        add("/", [](TinyForth& f, View&) { return f.divide(); });
        add("AND", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a & b; }); });
        add("OR", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a | b; }); });
        add("XOR", [](TinyForth& f, View&) { return f.binary([](Cell a, Cell b) { return a ^ b; }); });
        add("INVERT", [](TinyForth& f, View&) {
            if (!f.sp) return false;
            f.stack[f.sp - 1] = ~f.stack[f.sp - 1]; return true;
        });
        add("0=", [](TinyForth& f, View&) {
            if (!f.sp) return false;
            auto& x = f.stack[f.sp - 1]; x = x == 0 ? ~Cell{0} : 0; return true;
        });
        add("0<", [](TinyForth& f, View&) {
            if (!f.sp) return false;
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
            if (!f.output || !f.pop(x)) return false;
            f.output(static_cast<char>(x));
            return true;
        });
        add("WORDS", [](TinyForth& f, View&) { return f.printWords(); });
        add(".", [](TinyForth& f, View&) { return f.printNumber(); });
    }

    bool add(View name, Native fn) { return fn && define(name, {fn, {}}); }
    bool defineText(View name, View body) { return define(name, {nullptr, body}); }
    bool eval(View source) { return interpret(source, 0); }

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
        if (sp == stack.size()) return false;
        stack[sp++] = v;
        return true;
    }
    bool pop(Cell& v) {
        if (!sp) return false;
        v = stack[--sp];
        return true;
    }
    size_t depth() const { return sp; }
    size_t wordCount() const { return usedWords; }
    size_t nodeCount() const { return nextNode; } // Includes the root.
    static constexpr size_t wordCapacity() { return N; }
    static constexpr size_t nodeCapacity() { return MaxNodes; }
    static constexpr size_t nodeSize() { return sizeof(Node); }

private:
    // The built-ins occupy 32 words and 89 nodes (including the root).
    static_assert(N >= 32 && N <= 65535);
    static_assert(MaxName >= 7);
    static_assert(MaxNodes >= 89 && MaxNodes <= 65536);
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
    struct Token { View text; WordIndex word; bool numeric; Cell value; };
    struct Frame {
        View input;
        Frame* parent;
        std::array<View, 8> marks{};
        size_t used = 0;
    };
    struct FrameGuard {
        Frame*& active;
        Frame* previous;
        ~FrameGuard() { active = previous; }
    };

    std::array<Cell, 64> stack{};
    size_t sp = 0;
    std::array<Node, MaxNodes> nodes{};
    std::array<Word, N + 1> words{};
    size_t nextNode = 1, usedWords = 0; // Counters can reach capacity, not just the last index.
    Emit output;
    Read read;
    Write write;
    Frame* active = nullptr;
    Cell base, here, limit; // Backend addresses, limit is exclusive.
    WordIndex latest = 0;

    static bool white(char c) { return static_cast<unsigned char>(c) <= ' '; }
    NodeIndex child(NodeIndex node, char ch) const {
        for (auto i = nodes[node].child; i; i = nodes[i].sibling) {
            if (nodes[i].ch == ch) return i;
            if (std::char_traits<char>::lt(ch, nodes[i].ch)) break;
        }
        return 0;
    }

    bool define(View name, Word word) {
        if (name.empty() || name.size() > MaxName) return false;
        for (char ch : name) if (white(ch)) return false;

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
            latest = nodes[node].word;
            words[latest] = word;
            return true;
        }

        if (usedWords == N || name.size() - matched > MaxNodes - nextNode)
            return false;

        // Only the first new node has siblings. The rest form a new chain.
        for (; matched < name.size(); ++matched) {
            const auto i = static_cast<NodeIndex>(nextNode++);
            nodes[i] = {0, next, 0, name[matched]};
            if (prev) nodes[prev].sibling = i;
            else nodes[node].child = i;
            node = i;
            prev = next = 0;
        }
        latest = nodes[node].word = static_cast<WordIndex>(++usedWords);
        words[latest] = word;
        return true;
    }

    // One pass over characters: follow the trie and recognize unsigned decimal.
    Token scan(View& src) const {
        while (!src.empty() && white(src.front())) src.remove_prefix(1);
        NodeIndex node = 0;
        bool match = true, numeric = true;
        Cell value = 0;
        size_t len = 0;

        for (; len < src.size() && !white(src[len]); ++len) {
            const char ch = src[len];
            if (match) {
                node = child(node, ch);
                match = node != 0;
            }
            if (ch >= '0' && ch <= '9') {
                const Cell d = static_cast<Cell>(ch - '0');
                if (value > (UINT32_MAX - d) / 10u) numeric = false;
                else value = value * 10u + d;
            } else numeric = false;
        }

        Token t{src.substr(0, len), match ? nodes[node].word : WordIndex{0},
                numeric && len != 0, value};
        src.remove_prefix(len);
        return t;
    }

    // The entire interpreter: it has no knowledge of any particular word.
    bool interpret(View src, size_t level) {
        if (level > MaxDepth) return false;
        Frame frame{src, active};
        FrameGuard guard{active, active};
        active = &frame;
        while (true) {
            const Token t = scan(frame.input);
            if (t.text.empty()) return frame.used == 0;
            if (t.word) {
                const Word w = words[t.word];
                if (w.native) {
                    if (!w.native(*this, frame.input)) return false;
                } else {
                    if (w.data != UINT32_MAX && !push(w.data)) return false;
                    if (!w.body.empty() && !interpret(w.body, level + 1)) return false;
                }
            }
            else if (t.numeric) {
                if (!push(t.value)) return false;
            }
            else return false;
        }
    }

    // MARK and ?BACK operate on the calling word's input, not their wrapper.
    Frame* caller() const { return active ? active->parent : nullptr; }
    bool mark() {
        auto* p = caller();
        if (!p || p->used == p->marks.size()) return false;
        p->marks[p->used++] = p->input;
        return true;
    }
    bool back() {
        auto* p = caller();
        if (!p || !p->used || !sp) return false;
        if (stack[--sp]) p->input = p->marks[p->used - 1];
        else --p->used;
        return true;
    }
    bool unmark() {
        auto* p = caller();
        if (!p || !p->used || !sp) return false;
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
        if (opener.empty() || middle.empty()) return false;
        for (;;) {
            auto t = nextToken(spec);
            if (t == "|") break;
            if (t.empty() || count == closers.size()) return false;
            closers[count++] = t;
        }
        auto* p = caller();
        if (!p || !count || !sp) return false;
        if (!stack[--sp]) return true;

        size_t nesting = 0;
        for (;;) {
            const auto t = nextToken(p->input);
            if (t.empty()) return false;
            if (t == "(") {
                if (!skipParen(p->input)) return false;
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
        auto* source = active;
        while (source->parent) source = source->parent;
        const Cell padding = (0u - here) & 3u;
        if (base >= limit || here > limit || padding > limit - here) return false;
        const auto name = nextToken(source->input);
        if (!define(name, {nullptr, {}, here + padding})) return false;
        here += padding;
        return true;
    }

    bool does(View& input) {
        if (!caller() || active->used || !latest || words[latest].data == UINT32_MAX)
            return false;
        // Share the remaining text (possibly in FLASH) with the new word.
        words[latest].body = input;
        input = {};
        return true;
    }

    bool allot() {
        if (!sp) return false;
        const int64_t next = int64_t(here) + static_cast<int32_t>(stack[sp - 1]);
        if (next < base || next > limit) return false;
        here = static_cast<Cell>(next);
        --sp;
        return true;
    }

    bool comma() {
        if (!sp || !write || (here & 3u) || here > limit || limit - here < 4)
            return false;
        if (!write(here, stack[sp - 1], 4)) return false;
        here += 4;
        --sp;
        return true;
    }

    // Implementation of ":" -- the same status as any other native word.
    bool colon(View& input) {
        const auto name = nextToken(input);
        if (name.empty()) return false;
        const auto body = input;
        while (true) {
            const auto t = nextToken(input);
            if (t.empty() || t == ":") return false; // no nested definitions
            if (t == ";") {
                const auto n = static_cast<size_t>(t.data() - body.data());
                return defineText(name, body.substr(0, n));
            }
            // Ignore terminators in comments; comments remain in the body.
            if (t == "(" && !skipParen(input)) return false;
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
        if (sp < 2) return false;
        const auto a = static_cast<int32_t>(stack[sp - 2]);
        const auto b = static_cast<int32_t>(stack[sp - 1]);
        if (b == 0 || (a == INT32_MIN && b == -1)) return false;
        stack[sp - 2] = static_cast<Cell>(a / b);
        --sp;
        return true;
    }
    bool memory(bool store, size_t bytes) {
        if (store) {
            if (!write || sp < 2) return false;
            const auto address = stack[sp - 1];
            auto value = stack[sp - 2];
            if (bytes == 4 && (address & 3u)) return false;
            if (bytes == 1) value &= 0xffu;
            if (!write(address, value, bytes)) return false;
            sp -= 2;
        } else {
            if (!read || !sp) return false;
            const auto address = stack[sp - 1];
            if (bytes == 4 && (address & 3u)) return false;
            Cell value;
            if (!read(address, value, bytes)) return false;
            stack[sp - 1] = bytes == 1 ? value & 0xffu : value;
        }
        return true;
    }

    template<class Op> bool binary(Op op) {
        if (sp < 2) return false;
        stack[sp - 2] = op(stack[sp - 2], stack[sp - 1]);
        --sp;
        return true;
    }
    bool printWords() const {
        if (!output) return false;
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
        if (!output || !pop(value)) return false;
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
