// Compiler: walks the AST and emits bytecode for the VM.
#pragma once

#include <string>
#include <vector>

#include "ast.hpp"
#include "value.hpp"

namespace quill {

class VM;

// Returns the top-level script function, or nullptr if there were errors
// (which are appended to `errors`).
ObjFunction* compile(VM& vm, const std::vector<StmtPtr>& program, std::vector<std::string>& errors);

}  // namespace quill
