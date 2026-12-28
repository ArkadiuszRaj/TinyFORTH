#include "TinyForth.hpp"

// Linux front end. Only the C library is used, for the operating system's
// files and terminal; all storage is static.
#include <cstdio>

namespace {
    // Preserve the previous CLI capacity even for 256 unrelated 12-byte names.
    using Forth = TinyForth<256, 12, 16, 3073>;
    using Cell = Forth::Cell;
    using View = Forth::View;

    // A small virtual data memory for Linux. Forth addresses are byte offsets,
    // not host process pointers. Cell accesses are little-endian.
    SafeEmbeddedLibrary::Array<uint8_t, 64 * 1024> ram{};

    void emit(char ch) { std::fputc(ch, stdout); }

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

    // Definitions borrow their text, so it is appended here and never moved or
    // freed. When the arena is full, no more input can be accepted.
    SafeEmbeddedLibrary::Array<char, 1024 * 1024> text{};
    size_t used = 0;

    // Appends everything up to EOF, or up to '\n' (not stored) for one line.
    // False: read error or no room left.
    bool append(std::FILE* in, bool line) {
        for (;;) {
            const int c = std::fgetc(in);
            if (c == EOF) return !std::ferror(in);
            if (line && c == '\n') return true;
            if (used == text.size()) return false;
            text[used++] = static_cast<char>(c);
        }
    }
    View since(size_t start) { return View{text.data() + start, used - start}; }

    void reportError(const Forth& forth, const char* filename = nullptr) {
        const auto d = forth.error();
        std::fflush(stdout);
        std::fputs("Forth error", stderr);
        if (filename) std::fprintf(stderr, " in %s", filename);
        std::fprintf(stderr, ": %s (depth %zu, byte %zu)",
                     Forth::errorMessage(d.code), d.depth, d.offset);
        if (!d.token.empty()) {
            std::fputs(" at '", stderr);
            std::fwrite(d.token.data(), 1, d.token.size(), stderr);
            std::fputc('\'', stderr);
        }
        std::fputc('\n', stderr);
    }

    bool repl(Forth& forth) {
        for (;;) {
            std::fputs("forth> ", stdout);
            if (std::fflush(stdout)) return false;
            const size_t start = used;
            if (!append(stdin, true)) {
                std::fputs("\nCannot read stdin or out of text memory\n", stderr);
                return false;
            }
            if (std::feof(stdin) && used == start) break;

            if (forth.eval(since(start)))
                std::puts("ok");
            else
                reportError(forth);
            if (std::feof(stdin)) break;
        }
        std::fputc('\n', stdout);
        return !std::ferror(stdout);
    }
}

int main(int argc, char* argv[]) {
    if (argc == 2 && View(argv[1]) == "--help") {
        std::printf("Usage: %s [FILE ...] [-i]\n"
                    "No files: interactive mode. -: read stdin to EOF.\n"
                    "-i: enter interactive mode after loading files.\n", argv[0]);
        return 0;
    }

    Forth forth(emit, readMemory, writeMemory);

    const bool afterFiles = argc > 1 && View(argv[argc - 1]) == "-i";
    const bool interactive = argc == 1 || afterFiles;
    const int endArg = afterFiles ? argc - 1 : argc;

    for (int i = 1; i < endArg; ++i) {
        const size_t start = used;
        const bool standard = View(argv[i]) == "-";
        std::FILE* file = standard ? stdin : std::fopen(argv[i], "rb");
        const bool read = file && append(file, false);
        if (file && !standard) std::fclose(file);
        if (!read) {
            std::fprintf(stderr, "Cannot read %s\n", standard ? "stdin" : argv[i]);
            return 1;
        }

        if (!forth.eval(since(start))) {
            reportError(forth, argv[i]);
            return 1;
        }
    }

    if (interactive && !repl(forth)) return 1;

    return std::fflush(stdout) || std::ferror(stdout) ? 1 : 0;
}
