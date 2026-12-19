#include "parser.hpp"

#include <charconv>
#include <cstdlib>

namespace quill {

namespace {

// Thrown to unwind out of a statement after a syntax error. The parser then
// skips to the next statement boundary and carries on, so one run reports
// several errors instead of stopping at the first.
struct ParseError {};

class Parser {
public:
    explicit Parser(std::string_view source) : lexer_(source) { advance(); }

    ParseResult run() {
        ParseResult result;
        while (!check(TokenType::Eof)) {
            try {
                result.program.push_back(declaration());
            } catch (const ParseError&) {
                synchronize();
            }
        }
        result.errors = std::move(errors_);
        return result;
    }

private:
    // ---- Token helpers --------------------------------------------------

    void advance() {
        previous_ = current_;
        for (;;) {
            current_ = lexer_.next();
            if (current_.type != TokenType::Error) break;
            report(current_, current_.lexeme);  // Lexer errors: report and skip.
        }
    }

    bool check(TokenType type) const { return current_.type == type; }

    bool match(TokenType type) {
        if (!check(type)) return false;
        advance();
        return true;
    }

    void consume(TokenType type, std::string_view message) {
        if (check(type)) {
            advance();
            return;
        }
        throw error(current_, message);
    }

    void report(const Token& token, std::string_view message) {
        std::string where;
        if (token.type == TokenType::Eof) {
            where = " at end";
        } else if (token.type != TokenType::Error) {
            where = " at '" + std::string(token.lexeme) + "'";
        }
        errors_.push_back("[line " + std::to_string(token.line) + "] Error" + where + ": " +
                          std::string(message));
    }

    ParseError error(const Token& token, std::string_view message) {
        report(token, message);
        return ParseError{};
    }

    void synchronize() {
        while (!check(TokenType::Eof)) {
            if (previous_.type == TokenType::Semicolon) return;
            switch (current_.type) {
                case TokenType::Fn: case TokenType::Let: case TokenType::For: case TokenType::If:
                case TokenType::While: case TokenType::Print: case TokenType::Return:
                    return;
                default:
                    advance();
            }
        }
    }

    // ---- Statements -----------------------------------------------------

    StmtPtr declaration() {
        // `fn name(...)` is a declaration; `fn (...)` starts a lambda expression.
        if (check(TokenType::Fn)) {
            Token fnToken = current_;
            advance();
            if (check(TokenType::Identifier)) {
                Token name = current_;
                advance();
                auto fn = function(fnToken.line, std::string(name.lexeme));
                return std::make_unique<LetStmt>(name.line, std::string(name.lexeme), std::move(fn));
            }
            auto expr = finishCallsAndIndexing(function(fnToken.line, ""));
            consume(TokenType::Semicolon, "Expect ';' after expression.");
            return std::make_unique<ExpressionStmt>(fnToken.line, std::move(expr));
        }
        if (match(TokenType::Let)) return letDeclaration();
        return statement();
    }

    StmtPtr letDeclaration() {
        int line = previous_.line;
        consume(TokenType::Identifier, "Expect variable name.");
        std::string name(previous_.lexeme);
        ExprPtr init;
        if (match(TokenType::Equal)) init = expression();
        consume(TokenType::Semicolon, "Expect ';' after variable declaration.");
        return std::make_unique<LetStmt>(line, std::move(name), std::move(init));
    }

    StmtPtr statement() {
        int line = current_.line;
        if (match(TokenType::Print)) {
            auto value = expression();
            consume(TokenType::Semicolon, "Expect ';' after value.");
            return std::make_unique<PrintStmt>(line, std::move(value));
        }
        if (match(TokenType::LeftBrace)) return std::make_unique<BlockStmt>(line, block());
        if (match(TokenType::If)) return ifStatement();
        if (match(TokenType::While)) {
            auto cond = condition("while");
            return std::make_unique<WhileStmt>(line, std::move(cond), statement());
        }
        if (match(TokenType::For)) return forStatement();
        if (match(TokenType::Return)) {
            ExprPtr value;
            if (!check(TokenType::Semicolon)) value = expression();
            consume(TokenType::Semicolon, "Expect ';' after return value.");
            return std::make_unique<ReturnStmt>(line, std::move(value));
        }
        if (match(TokenType::Break)) {
            consume(TokenType::Semicolon, "Expect ';' after 'break'.");
            return std::make_unique<BreakStmt>(line);
        }
        if (match(TokenType::Continue)) {
            consume(TokenType::Semicolon, "Expect ';' after 'continue'.");
            return std::make_unique<ContinueStmt>(line);
        }
        auto expr = expression();
        consume(TokenType::Semicolon, "Expect ';' after expression.");
        return std::make_unique<ExpressionStmt>(line, std::move(expr));
    }

    std::vector<StmtPtr> block() {
        std::vector<StmtPtr> body;
        while (!check(TokenType::RightBrace) && !check(TokenType::Eof)) {
            body.push_back(declaration());
        }
        consume(TokenType::RightBrace, "Expect '}' after block.");
        return body;
    }

    ExprPtr condition(std::string_view keyword) {
        consume(TokenType::LeftParen, "Expect '(' after '" + std::string(keyword) + "'.");
        auto cond = expression();
        consume(TokenType::RightParen, "Expect ')' after condition.");
        return cond;
    }

    StmtPtr ifStatement() {
        int line = previous_.line;
        auto cond = condition("if");
        auto then = statement();
        StmtPtr otherwise;
        if (match(TokenType::Else)) otherwise = statement();
        return std::make_unique<IfStmt>(line, std::move(cond), std::move(then), std::move(otherwise));
    }

    StmtPtr forStatement() {
        int line = previous_.line;
        consume(TokenType::Identifier, "Expect loop variable name after 'for'.");
        std::string var(previous_.lexeme);
        consume(TokenType::In, "Expect 'in' after loop variable.");
        auto start = expression();
        consume(TokenType::DotDot, "Expect '..' in range.");
        auto end = expression();
        consume(TokenType::LeftBrace, "Expect '{' before loop body.");
        auto body = std::make_unique<BlockStmt>(previous_.line, block());
        return std::make_unique<ForStmt>(line, std::move(var), std::move(start), std::move(end), std::move(body));
    }

    // ---- Expressions, lowest precedence first ---------------------------

    ExprPtr expression() { return assignment(); }

    ExprPtr assignment() {
        auto target = logicOr();
        if (check(TokenType::Equal) || check(TokenType::PlusEqual) || check(TokenType::MinusEqual) ||
            check(TokenType::StarEqual) || check(TokenType::SlashEqual)) {
            Token op = current_;
            advance();
            auto value = assignment();  // Right-associative: a = b = c.
            int line = op.line;

            if (op.type != TokenType::Equal) {
                // `x += e` is sugar for `x = x + e`. Only on plain variables, so
                // nothing with side effects gets evaluated twice.
                if (target->kind != Expr::Kind::Variable) throw error(op, "Compound assignment needs a variable.");
                TokenType binary = op.type == TokenType::PlusEqual    ? TokenType::Plus
                                   : op.type == TokenType::MinusEqual ? TokenType::Minus
                                   : op.type == TokenType::StarEqual  ? TokenType::Star
                                                                      : TokenType::Slash;
                auto& name = static_cast<VariableExpr&>(*target).name;
                value = std::make_unique<BinaryExpr>(line, binary, std::make_unique<VariableExpr>(line, name),
                                                     std::move(value));
            }
            if (target->kind == Expr::Kind::Variable) {
                return std::make_unique<AssignExpr>(line, static_cast<VariableExpr&>(*target).name, std::move(value));
            }
            if (target->kind == Expr::Kind::Index) {
                auto& index = static_cast<IndexExpr&>(*target);
                return std::make_unique<IndexAssignExpr>(line, std::move(index.object), std::move(index.index),
                                                         std::move(value));
            }
            throw error(op, "Invalid assignment target.");
        }
        return target;
    }

    ExprPtr logicOr() {
        auto expr = logicAnd();
        while (match(TokenType::Or)) {
            int line = previous_.line;
            expr = std::make_unique<LogicalExpr>(line, TokenType::Or, std::move(expr), logicAnd());
        }
        return expr;
    }

    ExprPtr logicAnd() {
        auto expr = equality();
        while (match(TokenType::And)) {
            int line = previous_.line;
            expr = std::make_unique<LogicalExpr>(line, TokenType::And, std::move(expr), equality());
        }
        return expr;
    }

    // Left-associative binary operators: parse `next`, then loop while the
    // current token is one of `ops`.
    template <typename Next>
    ExprPtr binary(Next next, std::initializer_list<TokenType> ops) {
        auto expr = (this->*next)();
        for (;;) {
            bool found = false;
            for (TokenType op : ops) found = found || check(op);
            if (!found) return expr;
            Token op = current_;
            advance();
            expr = std::make_unique<BinaryExpr>(op.line, op.type, std::move(expr), (this->*next)());
        }
    }

    ExprPtr equality() { return binary(&Parser::comparison, {TokenType::EqualEqual, TokenType::BangEqual}); }
    ExprPtr comparison() {
        return binary(&Parser::term, {TokenType::Less, TokenType::LessEqual, TokenType::Greater, TokenType::GreaterEqual});
    }
    ExprPtr term() { return binary(&Parser::factor, {TokenType::Plus, TokenType::Minus}); }
    ExprPtr factor() { return binary(&Parser::unary, {TokenType::Star, TokenType::Slash, TokenType::Percent}); }

    ExprPtr unary() {
        if (check(TokenType::Bang) || check(TokenType::Minus)) {
            Token op = current_;
            advance();
            return std::make_unique<UnaryExpr>(op.line, op.type, unary());
        }
        return finishCallsAndIndexing(primary());
    }

    ExprPtr finishCallsAndIndexing(ExprPtr expr) {
        for (;;) {
            if (match(TokenType::LeftParen)) {
                int line = previous_.line;
                std::vector<ExprPtr> args;
                if (!check(TokenType::RightParen)) {
                    do {
                        if (args.size() == 255) throw error(current_, "Can't have more than 255 arguments.");
                        args.push_back(expression());
                    } while (match(TokenType::Comma));
                }
                consume(TokenType::RightParen, "Expect ')' after arguments.");
                expr = std::make_unique<CallExpr>(line, std::move(expr), std::move(args));
            } else if (match(TokenType::LeftBracket)) {
                int line = previous_.line;
                auto index = expression();
                consume(TokenType::RightBracket, "Expect ']' after index.");
                expr = std::make_unique<IndexExpr>(line, std::move(expr), std::move(index));
            } else {
                return expr;
            }
        }
    }

    ExprPtr primary() {
        Token token = current_;
        int line = token.line;
        switch (token.type) {
            case TokenType::Number: {
                advance();
                return std::make_unique<NumberExpr>(line, std::strtod(std::string(token.lexeme).c_str(), nullptr));
            }
            case TokenType::String:
                advance();
                return std::make_unique<StringExpr>(line, unescape(token));
            case TokenType::True: case TokenType::False: case TokenType::Nil:
                advance();
                return std::make_unique<LiteralExpr>(line, token.type);
            case TokenType::Identifier:
                advance();
                return std::make_unique<VariableExpr>(line, std::string(token.lexeme));
            case TokenType::LeftParen: {
                advance();
                auto expr = expression();
                consume(TokenType::RightParen, "Expect ')' after expression.");
                return expr;
            }
            case TokenType::LeftBracket: {
                advance();
                std::vector<ExprPtr> items;
                if (!check(TokenType::RightBracket)) {
                    do {
                        if (check(TokenType::RightBracket)) break;  // Allow a trailing comma.
                        items.push_back(expression());
                    } while (match(TokenType::Comma));
                }
                consume(TokenType::RightBracket, "Expect ']' after list items.");
                return std::make_unique<ListExpr>(line, std::move(items));
            }
            case TokenType::Fn:
                advance();
                return function(line, "");
            default:
                throw error(token, "Expect expression.");
        }
    }

    // Parses `(params) { body }` after `fn` (and the name, if any).
    ExprPtr function(int line, std::string name) {
        auto fn = std::make_unique<FunctionExpr>(line, std::move(name));
        consume(TokenType::LeftParen, "Expect '(' after 'fn'.");
        if (!check(TokenType::RightParen)) {
            do {
                if (fn->params.size() == 255) throw error(current_, "Can't have more than 255 parameters.");
                consume(TokenType::Identifier, "Expect parameter name.");
                fn->params.emplace_back(previous_.lexeme);
            } while (match(TokenType::Comma));
        }
        consume(TokenType::RightParen, "Expect ')' after parameters.");
        consume(TokenType::LeftBrace, "Expect '{' before function body.");
        fn->body = block();
        return fn;
    }

    std::string unescape(const Token& token) {
        std::string_view raw = token.lexeme.substr(1, token.lexeme.size() - 2);
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); i++) {
            if (raw[i] != '\\') {
                out += raw[i];
                continue;
            }
            switch (raw[++i]) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                default: report(token, "Unknown escape sequence.");
            }
        }
        return out;
    }

    Lexer lexer_;
    Token current_{TokenType::Eof, "", 1};
    Token previous_{TokenType::Eof, "", 1};
    std::vector<std::string> errors_;
};

}  // namespace

ParseResult parse(std::string_view source) { return Parser(source).run(); }

}  // namespace quill
