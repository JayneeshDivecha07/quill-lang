#include "lexer.hpp"

#include <cctype>
#include <unordered_map>

namespace quill {

namespace {
bool isIdentStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }
}  // namespace

bool Lexer::match(char expected) {
    if (atEnd() || source_[current_] != expected) return false;
    current_++;
    return true;
}

Token Lexer::make(TokenType type) const {
    return Token{type, source_.substr(start_, current_ - start_), line_};
}

Token Lexer::error(std::string_view message) const { return Token{TokenType::Error, message, line_}; }

void Lexer::skipWhitespaceAndComments() {
    for (;;) {
        char c = peek();
        if (c == ' ' || c == '\r' || c == '\t') {
            advance();
        } else if (c == '\n') {
            line_++;
            advance();
        } else if (c == '/' && peekNext() == '/') {
            while (peek() != '\n' && !atEnd()) advance();
        } else {
            return;
        }
    }
}

Token Lexer::next() {
    skipWhitespaceAndComments();
    start_ = current_;
    if (atEnd()) return make(TokenType::Eof);

    char c = advance();
    if (isIdentStart(c)) return identifier();
    if (isDigit(c)) return number();

    switch (c) {
        case '(': return make(TokenType::LeftParen);
        case ')': return make(TokenType::RightParen);
        case '{': return make(TokenType::LeftBrace);
        case '}': return make(TokenType::RightBrace);
        case '[': return make(TokenType::LeftBracket);
        case ']': return make(TokenType::RightBracket);
        case ',': return make(TokenType::Comma);
        case ';': return make(TokenType::Semicolon);
        case '%': return make(TokenType::Percent);
        case '-': return make(match('=') ? TokenType::MinusEqual : TokenType::Minus);
        case '+': return make(match('=') ? TokenType::PlusEqual : TokenType::Plus);
        case '*': return make(match('=') ? TokenType::StarEqual : TokenType::Star);
        case '/': return make(match('=') ? TokenType::SlashEqual : TokenType::Slash);
        case '!': return make(match('=') ? TokenType::BangEqual : TokenType::Bang);
        case '=': return make(match('=') ? TokenType::EqualEqual : TokenType::Equal);
        case '<': return make(match('=') ? TokenType::LessEqual : TokenType::Less);
        case '>': return make(match('=') ? TokenType::GreaterEqual : TokenType::Greater);
        case '.':
            if (match('.')) return make(TokenType::DotDot);
            break;
        case '"': return string();
    }
    return error("Unexpected character.");
}

Token Lexer::string() {
    int startLine = line_;
    while (peek() != '"' && !atEnd()) {
        if (peek() == '\n') line_++;
        if (peek() == '\\' && peekNext() != '\0') advance();  // Skip the escaped char.
        advance();
    }
    if (atEnd()) return Token{TokenType::Error, "Unterminated string.", startLine};
    advance();  // Closing quote. Escapes are decoded by the parser.
    return make(TokenType::String);
}

Token Lexer::number() {
    while (isDigit(peek())) advance();
    // A fractional part needs a digit after the dot, so `0..10` lexes as a range.
    if (peek() == '.' && isDigit(peekNext())) {
        advance();
        while (isDigit(peek())) advance();
    }
    return make(TokenType::Number);
}

Token Lexer::identifier() {
    static const std::unordered_map<std::string_view, TokenType> keywords = {
        {"and", TokenType::And},     {"break", TokenType::Break},   {"continue", TokenType::Continue},
        {"else", TokenType::Else},   {"false", TokenType::False},   {"fn", TokenType::Fn},
        {"for", TokenType::For},     {"if", TokenType::If},         {"in", TokenType::In},
        {"let", TokenType::Let},     {"nil", TokenType::Nil},       {"or", TokenType::Or},
        {"print", TokenType::Print}, {"return", TokenType::Return}, {"true", TokenType::True},
        {"while", TokenType::While},
    };
    while (isIdentStart(peek()) || isDigit(peek())) advance();
    auto it = keywords.find(source_.substr(start_, current_ - start_));
    return make(it == keywords.end() ? TokenType::Identifier : it->second);
}

}  // namespace quill
