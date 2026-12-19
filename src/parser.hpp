// Recursive-descent parser: tokens in, AST out.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "ast.hpp"
#include "lexer.hpp"

namespace quill {

struct ParseResult {
    std::vector<StmtPtr> program;
    std::vector<std::string> errors;  // Empty if parsing succeeded.
};

ParseResult parse(std::string_view source);

}  // namespace quill
