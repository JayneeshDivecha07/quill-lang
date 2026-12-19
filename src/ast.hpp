// Abstract syntax tree produced by the parser and consumed by the compiler.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "lexer.hpp"

namespace quill {

struct Expr;
struct Stmt;
using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Stmt>;

struct Expr {
    enum class Kind { Number, String, Literal, Variable, Assign, Unary, Binary, Logical,
                      Call, List, Index, IndexAssign, Function };
    Expr(Kind kind, int line) : kind(kind), line(line) {}
    virtual ~Expr() = default;
    Kind kind;
    int line;
};

struct NumberExpr : Expr {
    NumberExpr(int line, double v) : Expr(Kind::Number, line), value(v) {}
    double value;
};

struct StringExpr : Expr {
    StringExpr(int line, std::string v) : Expr(Kind::String, line), value(std::move(v)) {}
    std::string value;
};

// `true`, `false` or `nil`.
struct LiteralExpr : Expr {
    LiteralExpr(int line, TokenType w) : Expr(Kind::Literal, line), which(w) {}
    TokenType which;
};

struct VariableExpr : Expr {
    VariableExpr(int line, std::string n) : Expr(Kind::Variable, line), name(std::move(n)) {}
    std::string name;
};

struct AssignExpr : Expr {
    AssignExpr(int line, std::string n, ExprPtr v)
        : Expr(Kind::Assign, line), name(std::move(n)), value(std::move(v)) {}
    std::string name;
    ExprPtr value;
};

struct UnaryExpr : Expr {
    UnaryExpr(int line, TokenType o, ExprPtr e) : Expr(Kind::Unary, line), op(o), operand(std::move(e)) {}
    TokenType op;
    ExprPtr operand;
};

struct BinaryExpr : Expr {
    BinaryExpr(int line, TokenType o, ExprPtr l, ExprPtr r)
        : Expr(Kind::Binary, line), op(o), left(std::move(l)), right(std::move(r)) {}
    TokenType op;
    ExprPtr left, right;
};

// `and` / `or`, which short-circuit, so they compile to jumps, not an opcode.
struct LogicalExpr : Expr {
    LogicalExpr(int line, TokenType o, ExprPtr l, ExprPtr r)
        : Expr(Kind::Logical, line), op(o), left(std::move(l)), right(std::move(r)) {}
    TokenType op;
    ExprPtr left, right;
};

struct CallExpr : Expr {
    CallExpr(int line, ExprPtr c, std::vector<ExprPtr> a)
        : Expr(Kind::Call, line), callee(std::move(c)), args(std::move(a)) {}
    ExprPtr callee;
    std::vector<ExprPtr> args;
};

struct ListExpr : Expr {
    ListExpr(int line, std::vector<ExprPtr> i) : Expr(Kind::List, line), items(std::move(i)) {}
    std::vector<ExprPtr> items;
};

struct IndexExpr : Expr {
    IndexExpr(int line, ExprPtr o, ExprPtr i)
        : Expr(Kind::Index, line), object(std::move(o)), index(std::move(i)) {}
    ExprPtr object, index;
};

struct IndexAssignExpr : Expr {
    IndexAssignExpr(int line, ExprPtr o, ExprPtr i, ExprPtr v)
        : Expr(Kind::IndexAssign, line), object(std::move(o)), index(std::move(i)), value(std::move(v)) {}
    ExprPtr object, index, value;
};

// A function literal. Named for `fn name(...) {}` declarations, "" for lambdas.
struct FunctionExpr : Expr {
    FunctionExpr(int line, std::string n) : Expr(Kind::Function, line), name(std::move(n)) {}
    std::string name;
    std::vector<std::string> params;
    std::vector<StmtPtr> body;
};

struct Stmt {
    enum class Kind { Expression, Print, Let, Block, If, While, For, Return, Break, Continue };
    Stmt(Kind kind, int line) : kind(kind), line(line) {}
    virtual ~Stmt() = default;
    Kind kind;
    int line;
};

struct ExpressionStmt : Stmt {
    ExpressionStmt(int line, ExprPtr e) : Stmt(Kind::Expression, line), expr(std::move(e)) {}
    ExprPtr expr;
};

struct PrintStmt : Stmt {
    PrintStmt(int line, ExprPtr e) : Stmt(Kind::Print, line), expr(std::move(e)) {}
    ExprPtr expr;
};

// `let name = init;` and also `fn name() {}`, which is sugar for `let name = fn() {};`
// except that the name is in scope inside the body, so it can recurse.
struct LetStmt : Stmt {
    LetStmt(int line, std::string n, ExprPtr i) : Stmt(Kind::Let, line), name(std::move(n)), init(std::move(i)) {}
    std::string name;
    ExprPtr init;  // May be null: the variable starts as nil.
};

struct BlockStmt : Stmt {
    BlockStmt(int line, std::vector<StmtPtr> b) : Stmt(Kind::Block, line), body(std::move(b)) {}
    std::vector<StmtPtr> body;
};

struct IfStmt : Stmt {
    IfStmt(int line, ExprPtr c, StmtPtr t, StmtPtr e)
        : Stmt(Kind::If, line), cond(std::move(c)), then(std::move(t)), otherwise(std::move(e)) {}
    ExprPtr cond;
    StmtPtr then, otherwise;  // `otherwise` may be null.
};

struct WhileStmt : Stmt {
    WhileStmt(int line, ExprPtr c, StmtPtr b) : Stmt(Kind::While, line), cond(std::move(c)), body(std::move(b)) {}
    ExprPtr cond;
    StmtPtr body;
};

// `for name in start..end { body }`, counting up from start to end - 1.
struct ForStmt : Stmt {
    ForStmt(int line, std::string v, ExprPtr s, ExprPtr e, StmtPtr b)
        : Stmt(Kind::For, line), var(std::move(v)), start(std::move(s)), end(std::move(e)), body(std::move(b)) {}
    std::string var;
    ExprPtr start, end;
    StmtPtr body;
};

struct ReturnStmt : Stmt {
    ReturnStmt(int line, ExprPtr v) : Stmt(Kind::Return, line), value(std::move(v)) {}
    ExprPtr value;  // May be null: returns nil.
};

struct BreakStmt : Stmt {
    explicit BreakStmt(int line) : Stmt(Kind::Break, line) {}
};

struct ContinueStmt : Stmt {
    explicit ContinueStmt(int line) : Stmt(Kind::Continue, line) {}
};

}  // namespace quill
