// Lexer: turns source text into a stream of tokens on demand.
#pragma once

#include <string_view>

namespace quill {

enum class TokenType {
    // Single-character punctuation.
    LeftParen, RightParen, LeftBrace, RightBrace, LeftBracket, RightBracket,
    Comma, Semicolon, Minus, Plus, Slash, Star, Percent,
    // One or two characters.
    Bang, BangEqual, Equal, EqualEqual, Greater, GreaterEqual, Less, LessEqual,
    PlusEqual, MinusEqual, StarEqual, SlashEqual, DotDot,
    // Literals.
    Identifier, String, Number,
    // Keywords.
    And, Break, Continue, Else, False, Fn, For, If, In, Let, Nil, Or, Print,
    Return, True, While,
    // Special.
    Error, Eof,
};

struct Token {
    TokenType type;
    std::string_view lexeme;  // For Error tokens, the error message instead.
    int line;
};

class Lexer {
public:
    explicit Lexer(std::string_view source) : source_(source) {}
    Token next();

private:
    bool atEnd() const { return current_ >= source_.size(); }
    char advance() { return source_[current_++]; }
    char peek() const { return atEnd() ? '\0' : source_[current_]; }
    char peekNext() const { return current_ + 1 >= source_.size() ? '\0' : source_[current_ + 1]; }
    bool match(char expected);
    void skipWhitespaceAndComments();
    Token make(TokenType type) const;
    Token error(std::string_view message) const;
    Token string();
    Token number();
    Token identifier();

    std::string_view source_;
    size_t start_ = 0;
    size_t current_ = 0;
    int line_ = 1;
};

}  // namespace quill
