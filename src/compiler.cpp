#include "compiler.hpp"

#include <cmath>
#include <optional>

#include "vm.hpp"

namespace quill {

namespace {

struct CompileError {};  // Thrown to abandon the current statement.

struct Local {
    std::string name;
    int depth;       // -1 while the initializer is being compiled.
    bool captured;   // Captured by a closure: must be moved to the heap when it goes out of scope.
};

struct Upvalue {
    uint8_t index;   // Slot in the enclosing function (if isLocal) or its upvalue index.
    bool isLocal;
};

struct LoopInfo {
    int scopeDepth;                 // Locals deeper than this belong to the loop body.
    size_t start;                   // Where `continue` jumps back to, for while loops.
    bool continueJumpsBack;         // While loops: yes. For loops: forward to the increment.
    std::vector<size_t> breaks;     // Jumps to patch to the loop exit.
    std::vector<size_t> continues;  // Forward jumps to patch to the increment (for loops).
};

// Compile-time state for one function being compiled. They form a stack
// through `enclosing`, which is how variables in outer functions are found.
struct FunctionState {
    explicit FunctionState(ObjFunction* fn) : function(fn) {}
    FunctionState* enclosing = nullptr;
    ObjFunction* function;
    std::vector<Local> locals;
    std::vector<Upvalue> upvalues;
    std::vector<LoopInfo> loops;
    int scopeDepth = 0;
};

// Evaluates a tree of number literals at compile time, e.g. `60 * 60 * 24`.
std::optional<double> constantValue(const Expr& expr) {
    if (expr.kind == Expr::Kind::Number) return static_cast<const NumberExpr&>(expr).value;
    if (expr.kind == Expr::Kind::Unary) {
        auto& unary = static_cast<const UnaryExpr&>(expr);
        if (unary.op != TokenType::Minus) return std::nullopt;
        auto v = constantValue(*unary.operand);
        if (v) return -*v;
        return std::nullopt;
    }
    if (expr.kind == Expr::Kind::Binary) {
        auto& binary = static_cast<const BinaryExpr&>(expr);
        auto l = constantValue(*binary.left);
        if (!l) return std::nullopt;
        auto r = constantValue(*binary.right);
        if (!r) return std::nullopt;
        switch (binary.op) {
            case TokenType::Plus: return *l + *r;
            case TokenType::Minus: return *l - *r;
            case TokenType::Star: return *l * *r;
            case TokenType::Slash: return *l / *r;
            case TokenType::Percent: return std::fmod(*l, *r);
            default: return std::nullopt;
        }
    }
    return std::nullopt;
}

class Compiler {
public:
    Compiler(VM& vm, std::vector<std::string>& errors) : vm_(vm), errors_(errors) {}

    ObjFunction* compileScript(const std::vector<StmtPtr>& program) {
        FunctionState script(vm_.allocate<ObjFunction>(0));
        begin(script);
        for (const auto& stmt : program) {
            try {
                statement(*stmt);
            } catch (const CompileError&) {
                // Already reported. Unwind to the top level and keep going to
                // find more errors; no code will be run.
                state_ = &script;
                script.scopeDepth = 0;
                script.loops.clear();
                while (script.locals.size() > 1) script.locals.pop_back();
            }
        }
        ObjFunction* fn = end();
        return errors_.empty() ? fn : nullptr;
    }

private:
    // ---- Emitting bytecode ------------------------------------------------

    Chunk& chunk() { return state_->function->chunk; }
    void emit(uint8_t byte) { chunk().write(byte, line_); }
    void emit(Op op) { emit(static_cast<uint8_t>(op)); }
    void emit(Op op, uint8_t operand) { emit(op); emit(operand); }
    void emitU16(Op op, uint16_t operand) {
        emit(op);
        emit(static_cast<uint8_t>(operand >> 8));
        emit(static_cast<uint8_t>(operand & 0xff));
    }

    uint16_t makeConstant(Value value) {
        auto& constants = chunk().constants;
        // Reuse an identical string or number constant (e.g. a global's name used twice).
        for (size_t i = 0; i < constants.size(); i++) {
            if (constants[i] == value && !isObjType(value, ObjType::Function)) return static_cast<uint16_t>(i);
        }
        if (constants.size() >= 65536) fail("Too many constants in one function.");
        constants.push_back(value);
        return static_cast<uint16_t>(constants.size() - 1);
    }

    void emitConstant(Value value) { emitU16(Op::Constant, makeConstant(value)); }
    uint16_t nameConstant(const std::string& name) { return makeConstant(Value::object(vm_.intern(name))); }

    size_t emitJump(Op op) {
        emitU16(op, 0xffff);
        return chunk().code.size() - 2;
    }

    void patchJump(size_t at) {
        size_t distance = chunk().code.size() - at - 2;
        if (distance > 0xffff) fail("Too much code to jump over.");
        chunk().code[at] = static_cast<uint8_t>(distance >> 8);
        chunk().code[at + 1] = static_cast<uint8_t>(distance & 0xff);
    }

    void emitLoop(size_t start) {
        size_t distance = chunk().code.size() + 3 - start;
        if (distance > 0xffff) fail("Loop body too large.");
        emitU16(Op::Loop, static_cast<uint16_t>(distance));
    }

    [[noreturn]] void fail(const std::string& message) {
        errors_.push_back("[line " + std::to_string(line_) + "] Error: " + message);
        throw CompileError{};
    }

    // ---- Functions and scopes -------------------------------------------

    void begin(FunctionState& state) {
        state.enclosing = state_;
        state_ = &state;
        state.locals.push_back(Local{"", 0, false});  // Slot 0 holds the function being called.
    }

    ObjFunction* end() {
        emit(Op::Nil);
        emit(Op::Return);
        ObjFunction* fn = state_->function;
        fn->upvalueCount = static_cast<int>(state_->upvalues.size());
        state_ = state_->enclosing;
        return fn;
    }

    void beginScope() { state_->scopeDepth++; }

    void endScope() {
        state_->scopeDepth--;
        auto& locals = state_->locals;
        while (!locals.empty() && locals.back().depth > state_->scopeDepth) {
            emit(locals.back().captured ? Op::CloseUpvalue : Op::Pop);
            locals.pop_back();
        }
    }

    void declareLocal(const std::string& name) {
        auto& locals = state_->locals;
        for (auto it = locals.rbegin(); it != locals.rend() && it->depth >= state_->scopeDepth; ++it) {
            if (it->name == name) fail("Already a variable named '" + name + "' in this scope.");
        }
        if (locals.size() >= 256) fail("Too many local variables in function.");
        locals.push_back(Local{name, -1, false});
    }

    void markInitialized() { state_->locals.back().depth = state_->scopeDepth; }

    static int resolveLocal(FunctionState& state, const std::string& name, Compiler& c) {
        for (int i = static_cast<int>(state.locals.size()) - 1; i >= 0; i--) {
            if (state.locals[i].name == name) {
                if (state.locals[i].depth == -1) c.fail("Can't read local variable '" + name + "' in its own initializer.");
                return i;
            }
        }
        return -1;
    }

    int addUpvalue(FunctionState& state, uint8_t index, bool isLocal) {
        for (size_t i = 0; i < state.upvalues.size(); i++) {
            if (state.upvalues[i].index == index && state.upvalues[i].isLocal == isLocal) return static_cast<int>(i);
        }
        if (state.upvalues.size() >= 256) fail("Too many closure variables in function.");
        state.upvalues.push_back(Upvalue{index, isLocal});
        return static_cast<int>(state.upvalues.size() - 1);
    }

    // Finds `name` in an enclosing function, threading it through every
    // function in between so each one captures it from its parent.
    int resolveUpvalue(FunctionState& state, const std::string& name) {
        if (!state.enclosing) return -1;
        int local = resolveLocal(*state.enclosing, name, *this);
        if (local != -1) {
            state.enclosing->locals[local].captured = true;
            return addUpvalue(state, static_cast<uint8_t>(local), true);
        }
        int upvalue = resolveUpvalue(*state.enclosing, name);
        if (upvalue != -1) return addUpvalue(state, static_cast<uint8_t>(upvalue), false);
        return -1;
    }

    void function(const FunctionExpr& expr) {
        FunctionState state(vm_.allocate<ObjFunction>(0));
        if (!expr.name.empty()) state.function->name = vm_.intern(expr.name);
        state.function->arity = static_cast<int>(expr.params.size());
        begin(state);
        beginScope();
        for (const auto& param : expr.params) {
            declareLocal(param);
            markInitialized();
        }
        for (const auto& stmt : expr.body) statement(*stmt);
        ObjFunction* fn = end();
        line_ = expr.line;

        emitU16(Op::Closure, makeConstant(Value::object(fn)));
        for (const auto& upvalue : state.upvalues) {
            emit(static_cast<uint8_t>(upvalue.isLocal ? 1 : 0));
            emit(upvalue.index);
        }
    }

    // ---- Statements -------------------------------------------------------

    void statement(const Stmt& stmt) {
        line_ = stmt.line;
        switch (stmt.kind) {
            case Stmt::Kind::Expression:
                expression(*static_cast<const ExpressionStmt&>(stmt).expr);
                emit(Op::Pop);
                break;
            case Stmt::Kind::Print:
                expression(*static_cast<const PrintStmt&>(stmt).expr);
                emit(Op::Print);
                break;
            case Stmt::Kind::Let: letStatement(static_cast<const LetStmt&>(stmt)); break;
            case Stmt::Kind::Block:
                beginScope();
                for (const auto& s : static_cast<const BlockStmt&>(stmt).body) statement(*s);
                endScope();
                break;
            case Stmt::Kind::If: ifStatement(static_cast<const IfStmt&>(stmt)); break;
            case Stmt::Kind::While: whileStatement(static_cast<const WhileStmt&>(stmt)); break;
            case Stmt::Kind::For: forStatement(static_cast<const ForStmt&>(stmt)); break;
            case Stmt::Kind::Return: {
                if (!state_->enclosing) fail("Can't return from top-level code.");
                auto& ret = static_cast<const ReturnStmt&>(stmt);
                if (ret.value) {
                    expression(*ret.value);
                } else {
                    emit(Op::Nil);
                }
                emit(Op::Return);
                break;
            }
            case Stmt::Kind::Break: breakOrContinue(true); break;
            case Stmt::Kind::Continue: breakOrContinue(false); break;
        }
    }

    void letStatement(const LetStmt& stmt) {
        bool global = state_->scopeDepth == 0;
        bool namedFunction = stmt.init && stmt.init->kind == Expr::Kind::Function;
        if (!global) {
            declareLocal(stmt.name);
            if (namedFunction) markInitialized();  // So the function can call itself.
        }
        if (stmt.init) {
            expression(*stmt.init);
        } else {
            emit(Op::Nil);
        }
        line_ = stmt.line;
        if (global) {
            emitU16(Op::DefineGlobal, nameConstant(stmt.name));
        } else {
            markInitialized();  // The value just pushed *is* the local's stack slot.
        }
    }

    void ifStatement(const IfStmt& stmt) {
        expression(*stmt.cond);
        size_t thenJump = emitJump(Op::JumpIfFalse);
        emit(Op::Pop);
        statement(*stmt.then);
        size_t elseJump = emitJump(Op::Jump);
        patchJump(thenJump);
        emit(Op::Pop);
        if (stmt.otherwise) statement(*stmt.otherwise);
        patchJump(elseJump);
    }

    void whileStatement(const WhileStmt& stmt) {
        size_t start = chunk().code.size();
        expression(*stmt.cond);
        size_t exitJump = emitJump(Op::JumpIfFalse);
        emit(Op::Pop);

        state_->loops.push_back(LoopInfo{state_->scopeDepth, start, true, {}, {}});
        statement(*stmt.body);
        emitLoop(start);
        LoopInfo loop = std::move(state_->loops.back());
        state_->loops.pop_back();

        patchJump(exitJump);
        emit(Op::Pop);
        for (size_t jump : loop.breaks) patchJump(jump);
    }

    // `for i in a..b { body }` compiles as if it were:
    //
    //   { let (iter) = a; let (end) = b;
    //     while ((iter) < (end)) { let i = (iter); body; (iter) = (iter) + 1; } }
    //
    // with a fresh `i` each time round, so closures created in different
    // iterations capture different variables.
    void forStatement(const ForStmt& stmt) {
        beginScope();
        expression(*stmt.start);
        declareLocal("(iter)");
        markInitialized();
        auto iter = static_cast<uint8_t>(state_->locals.size() - 1);
        expression(*stmt.end);
        declareLocal("(end)");
        markInitialized();
        auto endSlot = static_cast<uint8_t>(state_->locals.size() - 1);
        line_ = stmt.line;

        size_t start = chunk().code.size();
        emit(Op::GetLocal, iter);
        emit(Op::GetLocal, endSlot);
        emit(Op::Less);
        size_t exitJump = emitJump(Op::JumpIfFalse);
        emit(Op::Pop);

        state_->loops.push_back(LoopInfo{state_->scopeDepth, start, false, {}, {}});
        beginScope();
        emit(Op::GetLocal, iter);
        declareLocal(stmt.var);
        markInitialized();
        statement(*stmt.body);
        endScope();
        LoopInfo loop = std::move(state_->loops.back());
        state_->loops.pop_back();

        line_ = stmt.line;
        for (size_t jump : loop.continues) patchJump(jump);
        emit(Op::GetLocal, iter);
        emitConstant(Value::number(1));
        emit(Op::Add);
        emit(Op::SetLocal, iter);
        emit(Op::Pop);
        emitLoop(start);

        patchJump(exitJump);
        emit(Op::Pop);
        for (size_t jump : loop.breaks) patchJump(jump);
        endScope();
    }

    void breakOrContinue(bool isBreak) {
        if (state_->loops.empty()) fail(isBreak ? "Can't use 'break' outside a loop." : "Can't use 'continue' outside a loop.");
        LoopInfo& loop = state_->loops.back();
        // Discard the body's locals. CloseUpvalue rather than Pop because a
        // closure later in the body may capture one; it's a plain pop otherwise.
        for (auto it = state_->locals.rbegin(); it != state_->locals.rend() && it->depth > loop.scopeDepth; ++it) {
            emit(Op::CloseUpvalue);
        }
        if (isBreak) {
            loop.breaks.push_back(emitJump(Op::Jump));
        } else if (loop.continueJumpsBack) {
            emitLoop(loop.start);
        } else {
            loop.continues.push_back(emitJump(Op::Jump));
        }
    }

    // ---- Expressions ------------------------------------------------------

    void expression(const Expr& expr) {
        line_ = expr.line;
        if (expr.kind == Expr::Kind::Binary || expr.kind == Expr::Kind::Unary) {
            if (auto folded = constantValue(expr)) {
                emitConstant(Value::number(*folded));
                return;
            }
        }
        switch (expr.kind) {
            case Expr::Kind::Number: emitConstant(Value::number(static_cast<const NumberExpr&>(expr).value)); break;
            case Expr::Kind::String:
                emitConstant(Value::object(vm_.intern(static_cast<const StringExpr&>(expr).value)));
                break;
            case Expr::Kind::Literal: {
                TokenType which = static_cast<const LiteralExpr&>(expr).which;
                emit(which == TokenType::True ? Op::True : which == TokenType::False ? Op::False : Op::Nil);
                break;
            }
            case Expr::Kind::Variable: variable(static_cast<const VariableExpr&>(expr).name, nullptr); break;
            case Expr::Kind::Assign: {
                auto& assign = static_cast<const AssignExpr&>(expr);
                variable(assign.name, assign.value.get());
                break;
            }
            case Expr::Kind::Unary: {
                auto& unary = static_cast<const UnaryExpr&>(expr);
                expression(*unary.operand);
                line_ = expr.line;
                emit(unary.op == TokenType::Minus ? Op::Negate : Op::Not);
                break;
            }
            case Expr::Kind::Binary: binary(static_cast<const BinaryExpr&>(expr)); break;
            case Expr::Kind::Logical: logical(static_cast<const LogicalExpr&>(expr)); break;
            case Expr::Kind::Call: {
                auto& callExpr = static_cast<const CallExpr&>(expr);
                expression(*callExpr.callee);
                for (const auto& arg : callExpr.args) expression(*arg);
                line_ = expr.line;
                emit(Op::Call, static_cast<uint8_t>(callExpr.args.size()));
                break;
            }
            case Expr::Kind::List: {
                auto& list = static_cast<const ListExpr&>(expr);
                if (list.items.size() > 255) fail("Can't have more than 255 items in a list literal.");
                for (const auto& item : list.items) expression(*item);
                line_ = expr.line;
                emit(Op::BuildList, static_cast<uint8_t>(list.items.size()));
                break;
            }
            case Expr::Kind::Index: {
                auto& index = static_cast<const IndexExpr&>(expr);
                expression(*index.object);
                expression(*index.index);
                line_ = expr.line;
                emit(Op::IndexGet);
                break;
            }
            case Expr::Kind::IndexAssign: {
                auto& assign = static_cast<const IndexAssignExpr&>(expr);
                expression(*assign.object);
                expression(*assign.index);
                expression(*assign.value);
                line_ = expr.line;
                emit(Op::IndexSet);
                break;
            }
            case Expr::Kind::Function: function(static_cast<const FunctionExpr&>(expr)); break;
        }
    }

    // Reads `name`, or assigns `value` to it if `value` is not null.
    void variable(const std::string& name, const Expr* value) {
        int line = line_;
        Op get, set;
        int arg = resolveLocal(*state_, name, *this);
        if (arg != -1) {
            get = Op::GetLocal;
            set = Op::SetLocal;
        } else if ((arg = resolveUpvalue(*state_, name)) != -1) {
            get = Op::GetUpvalue;
            set = Op::SetUpvalue;
        } else {
            uint16_t constant = nameConstant(name);
            if (value) expression(*value);
            line_ = line;
            emitU16(value ? Op::SetGlobal : Op::GetGlobal, constant);
            return;
        }
        if (value) expression(*value);
        line_ = line;
        emit(value ? set : get, static_cast<uint8_t>(arg));
    }

    void binary(const BinaryExpr& expr) {
        expression(*expr.left);
        expression(*expr.right);
        line_ = expr.line;
        switch (expr.op) {
            case TokenType::Plus: emit(Op::Add); break;
            case TokenType::Minus: emit(Op::Subtract); break;
            case TokenType::Star: emit(Op::Multiply); break;
            case TokenType::Slash: emit(Op::Divide); break;
            case TokenType::Percent: emit(Op::Modulo); break;
            case TokenType::EqualEqual: emit(Op::Equal); break;
            case TokenType::BangEqual: emit(Op::Equal); emit(Op::Not); break;
            case TokenType::Greater: emit(Op::Greater); break;
            case TokenType::GreaterEqual: emit(Op::Less); emit(Op::Not); break;
            case TokenType::Less: emit(Op::Less); break;
            case TokenType::LessEqual: emit(Op::Greater); emit(Op::Not); break;
            default: fail("Unknown binary operator.");
        }
    }

    void logical(const LogicalExpr& expr) {
        expression(*expr.left);
        if (expr.op == TokenType::And) {
            size_t endJump = emitJump(Op::JumpIfFalse);  // Left is falsey: it's the result.
            emit(Op::Pop);
            expression(*expr.right);
            patchJump(endJump);
        } else {
            size_t elseJump = emitJump(Op::JumpIfFalse);
            size_t endJump = emitJump(Op::Jump);         // Left is truthy: it's the result.
            patchJump(elseJump);
            emit(Op::Pop);
            expression(*expr.right);
            patchJump(endJump);
        }
    }

    VM& vm_;
    std::vector<std::string>& errors_;
    FunctionState* state_ = nullptr;
    int line_ = 1;
};

}  // namespace

ObjFunction* compile(VM& vm, const std::vector<StmtPtr>& program, std::vector<std::string>& errors) {
    return Compiler(vm, errors).compileScript(program);
}

}  // namespace quill
