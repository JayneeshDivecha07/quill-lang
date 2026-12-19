// quill [--disassemble] [script.ql]
// With no script, starts an interactive prompt.

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "vm.hpp"

namespace {

int runFile(quill::VM& vm, const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "Could not open file \"%s\".\n", path);
        return 74;
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    // Exit codes follow BSD sysexits: 65 for bad input, 70 for a runtime failure.
    switch (vm.interpret(buffer.str())) {
        case quill::InterpretResult::Ok: return 0;
        case quill::InterpretResult::CompileError: return 65;
        case quill::InterpretResult::RuntimeError: return 70;
    }
    return 0;
}

void repl(quill::VM& vm) {
    std::string line;
    for (;;) {
        std::printf("> ");
        std::fflush(stdout);
        if (!std::getline(std::cin, line)) {
            std::printf("\n");
            return;
        }
        vm.interpret(line);  // Globals persist from one line to the next.
    }
}

}  // namespace

int main(int argc, char** argv) {
    quill::VM vm;
    int arg = 1;
    if (arg < argc && std::strcmp(argv[arg], "--disassemble") == 0) {
        vm.disassembleOnly = true;
        arg++;
    }
    if (arg == argc) {
        repl(vm);
        return 0;
    }
    if (arg + 1 == argc) return runFile(vm, argv[arg]);
    std::fprintf(stderr, "Usage: quill [--disassemble] [script.ql]\n");
    return 64;
}
