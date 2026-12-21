#include "TinyForth.hpp"

#include <array>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <deque>
#include <utility>

namespace {
    // Preserve the previous CLI capacity even for 256 unrelated 12-byte names.
    using Forth = TinyForth<256, 12, 16, 3073>;
    using Cell = Forth::Cell;

    // A small virtual data memory for Linux. Forth addresses are byte offsets,
    // not host process pointers. Cell accesses are little-endian.
    std::array<uint8_t, 64 * 1024> ram{};

    void emit(char ch) { std::cout.put(ch); }

    bool readMemory(Cell address, Cell& value, size_t bytes) {
        if ((bytes != 1 && bytes != 4) || address > ram.size() - bytes)
            return false;
        value = 0;
        for (size_t i = 0; i < bytes; ++i)
            value |= Cell{ram[address + i]} << (8 * i);
        return true;
    }

    bool writeMemory(Cell address, Cell value, size_t bytes) {
        if ((bytes != 1 && bytes != 4) || address > ram.size() - bytes)
            return false;
        for (size_t i = 0; i < bytes; ++i)
            ram[address + i] = static_cast<uint8_t>(value >> (8 * i));
        return true;
    }

    // Keep source storage stable even when new input lines are appended.
    using Sources = std::deque<std::string>;

    void reportError(const Forth& forth, const char* filename = nullptr) {
        const auto d = forth.error();
        std::cerr << "Forth error";
        if (filename) std::cerr << " in " << filename;
        std::cerr << ": " << Forth::errorMessage(d.code)
                  << " (depth " << d.depth << ", byte " << d.offset << ')';
        if (!d.token.empty()) std::cerr << " at '" << d.token << "'";
        std::cerr << '\n';
    }

    bool repl(Forth& forth, Sources& sources) {
        std::string line;
        while (true) {
            std::cout << "forth> " << std::flush;
            if (!std::cout) return false;
            if (!std::getline(std::cin, line)) break;

            // Definitions borrow their text, so never reuse or free this line.
            const auto& source = sources.emplace_back(std::move(line));
            if (forth.eval(source))
                std::cout << "ok\n";
            else
                reportError(forth);
        }
        std::cout << '\n';
        return std::cin.eof() && !std::cin.bad() && bool(std::cout);
    }

    bool readAll(std::istream& in, std::string& source) {
        char buffer[4096];
        do {
            in.read(buffer, sizeof buffer);
            source.append(buffer, static_cast<size_t>(in.gcount()));
        } while (in);
        return in.eof() && !in.bad();
    }
}

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "Usage: " << argv[0] << " [FILE ...] [-i]\n"
                  << "No files: interactive mode. -: read stdin to EOF.\n"
                  << "-i: enter interactive mode after loading files.\n";
        return 0;
    }

    Forth forth(emit, readMemory, writeMemory);

    // Every definition borrows its original source. A deque keeps each
    // string at a stable address, including short-string-optimized strings.
    Sources sources;

    const bool afterFiles = argc > 1 && std::string_view(argv[argc - 1]) == "-i";
    const bool interactive = argc == 1 || afterFiles;
    const int endArg = afterFiles ? argc - 1 : argc;

    for (int i = 1; i < endArg; ++i) {
        auto& source = sources.emplace_back();
        const std::string_view name = argv[i];

        if (name == "-") {
            if (!readAll(std::cin, source)) {
                std::cerr << "Cannot read stdin\n";
                return 1;
            }
        } else {
            std::ifstream file(argv[i], std::ios::binary);
            if (!file || !readAll(file, source)) {
                std::cerr << "Cannot read " << name << '\n';
                return 1;
            }
        }

        if (!forth.eval(source)) {
            reportError(forth, argv[i]);
            return 1;
        }
    }

    if (interactive && !repl(forth, sources)) return 1;

    std::cout.flush();
    return std::cout ? 0 : 1;
}
