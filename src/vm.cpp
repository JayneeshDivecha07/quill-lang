#include "vm.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>

#include "compiler.hpp"
#include "parser.hpp"

namespace quill {

// ---- Native functions ---------------------------------------------------------

namespace {

bool nativeClock(VM&, int, Value*, Value* result) {
    using namespace std::chrono;
    *result = Value::number(duration<double>(steady_clock::now().time_since_epoch()).count());
    return true;
}

bool nativeLen(VM& vm, int, Value* args, Value* result) {
    if (isObjType(args[0], ObjType::String)) {
        *result = Value::number(static_cast<double>(as<ObjString>(args[0])->chars.size()));
    } else if (isObjType(args[0], ObjType::List)) {
        *result = Value::number(static_cast<double>(as<ObjList>(args[0])->items.size()));
    } else {
        vm.nativeError = std::string("len() expects a string or list, got ") + typeName(args[0]) + ".";
        return false;
    }
    return true;
}

bool nativePush(VM& vm, int, Value* args, Value* result) {
    if (!isObjType(args[0], ObjType::List)) {
        vm.nativeError = "push() expects a list as its first argument.";
        return false;
    }
    as<ObjList>(args[0])->items.push_back(args[1]);
    vm.noteGrowth(sizeof(Value));
    *result = Value::nil();
    return true;
}

bool nativePop(VM& vm, int, Value* args, Value* result) {
    if (!isObjType(args[0], ObjType::List)) {
        vm.nativeError = "pop() expects a list.";
        return false;
    }
    auto& items = as<ObjList>(args[0])->items;
    if (items.empty()) {
        vm.nativeError = "pop() from an empty list.";
        return false;
    }
    *result = items.back();
    items.pop_back();
    return true;
}

bool nativeStr(VM& vm, int, Value* args, Value* result) {
    *result = Value::object(vm.intern(toString(args[0])));
    return true;
}

bool nativeType(VM& vm, int, Value* args, Value* result) {
    *result = Value::object(vm.intern(typeName(args[0])));
    return true;
}

bool numberArg(VM& vm, const char* name, Value arg) {
    if (arg.isNumber()) return true;
    vm.nativeError = std::string(name) + "() expects a number.";
    return false;
}

bool nativeSqrt(VM& vm, int, Value* args, Value* result) {
    if (!numberArg(vm, "sqrt", args[0])) return false;
    *result = Value::number(std::sqrt(args[0].as.number));
    return true;
}

bool nativeFloor(VM& vm, int, Value* args, Value* result) {
    if (!numberArg(vm, "floor", args[0])) return false;
    *result = Value::number(std::floor(args[0].as.number));
    return true;
}

}  // namespace

// ---- Setup ----------------------------------------------------------------------

VM::VM() : stack_(kStackMax) {
    resetStack();
    defineNative("clock", nativeClock, 0);
    defineNative("len", nativeLen, 1);
    defineNative("push", nativePush, 2);
    defineNative("pop", nativePop, 1);
    defineNative("str", nativeStr, 1);
    defineNative("type", nativeType, 1);
    defineNative("sqrt", nativeSqrt, 1);
    defineNative("floor", nativeFloor, 1);
}

VM::~VM() {
    Obj* object = objects_;
    while (object) {
        Obj* next = object->next;
        delete object;
        object = next;
    }
}

void VM::resetStack() {
    stackTop_ = stack_.data();
    frameCount_ = 0;
    openUpvalues_ = nullptr;
}

void VM::defineNative(const char* name, NativeFn fn, int arity) {
    // Keep both objects on the stack while allocating, so a GC can't free them.
    push(Value::object(intern(name)));
    push(Value::object(allocate<ObjNative>(0, fn, arity, as<ObjString>(peek(0)))));
    globals_[as<ObjString>(peek(1))] = peek(0);
    pop();
    pop();
}

ObjString* VM::intern(std::string_view chars) {
    auto it = strings_.find(chars);
    if (it != strings_.end()) return it->second;
    auto* string = allocate<ObjString>(chars.size(), std::string(chars));
    strings_.emplace(std::string_view(string->chars), string);
    return string;
}

// ---- Running --------------------------------------------------------------------

InterpretResult VM::interpret(std::string_view source) {
    ParseResult parsed = parse(source);
    for (const auto& error : parsed.errors) std::fprintf(stderr, "%s\n", error.c_str());
    if (!parsed.errors.empty()) return InterpretResult::CompileError;

    // Functions being compiled aren't reachable from any GC root yet, so
    // collection is paused until the script is on the stack.
    std::vector<std::string> errors;
    gcPaused_++;
    ObjFunction* script = compile(*this, parsed.program, errors);
    gcPaused_--;
    for (const auto& error : errors) std::fprintf(stderr, "%s\n", error.c_str());
    if (!script) return InterpretResult::CompileError;

    if (disassembleOnly) {
        disassemble(script->chunk, "<script>");
        return InterpretResult::Ok;
    }

    push(Value::object(script));
    ObjClosure* closure = allocate<ObjClosure>(0, script);
    pop();
    push(Value::object(closure));
    call(closure, 0);
    return run();
}

bool VM::runtimeError(const std::string& message) {
    std::fprintf(stderr, "Runtime error: %s\n", message.c_str());
    for (int i = frameCount_ - 1; i >= 0; i--) {
        const CallFrame& frame = frames_[i];
        ObjFunction* fn = frame.closure->function;
        size_t instruction = frame.ip - fn->chunk.code.data() - 1;
        std::fprintf(stderr, "[line %d] in %s\n", fn->chunk.lines[instruction],
                     fn->name ? (fn->name->chars + "()").c_str() : "script");
    }
    resetStack();
    return false;
}

bool VM::call(ObjClosure* closure, int argc) {
    if (argc != closure->function->arity) {
        return runtimeError("Expected " + std::to_string(closure->function->arity) + " arguments but got " +
                            std::to_string(argc) + ".");
    }
    // Each frame can use up to 256 local slots plus temporaries.
    if (frameCount_ == kFramesMax || stackTop_ - stack_.data() > kStackMax - 512) {
        return runtimeError("Stack overflow.");
    }
    CallFrame& frame = frames_[frameCount_++];
    frame.closure = closure;
    frame.ip = closure->function->chunk.code.data();
    frame.slots = stackTop_ - argc - 1;
    return true;
}

bool VM::callValue(Value callee, int argc) {
    if (isObjType(callee, ObjType::Closure)) return call(as<ObjClosure>(callee), argc);
    if (isObjType(callee, ObjType::Native)) {
        auto* native = as<ObjNative>(callee);
        if (native->arity >= 0 && argc != native->arity) {
            return runtimeError(native->name->chars + "() expects " + std::to_string(native->arity) +
                                " arguments but got " + std::to_string(argc) + ".");
        }
        Value result;
        if (!native->fn(*this, argc, stackTop_ - argc, &result)) return runtimeError(nativeError);
        stackTop_ -= argc + 1;
        push(result);
        return true;
    }
    return runtimeError(std::string("Can only call functions, not ") + typeName(callee) + ".");
}

ObjUpvalue* VM::captureUpvalue(Value* local) {
    // Reuse an existing upvalue for this slot so that all closures capturing
    // the same variable share it.
    ObjUpvalue* previous = nullptr;
    ObjUpvalue* upvalue = openUpvalues_;
    while (upvalue && upvalue->location > local) {
        previous = upvalue;
        upvalue = upvalue->nextOpen;
    }
    if (upvalue && upvalue->location == local) return upvalue;

    auto* created = allocate<ObjUpvalue>(0, local);
    created->nextOpen = upvalue;
    if (previous) {
        previous->nextOpen = created;
    } else {
        openUpvalues_ = created;
    }
    return created;
}

void VM::closeUpvalues(Value* last) {
    while (openUpvalues_ && openUpvalues_->location >= last) {
        ObjUpvalue* upvalue = openUpvalues_;
        upvalue->closed = *upvalue->location;
        upvalue->location = &upvalue->closed;
        openUpvalues_ = upvalue->nextOpen;
    }
}

InterpretResult VM::run() {
    CallFrame* frame = &frames_[frameCount_ - 1];
    uint8_t* ip = frame->ip;

#define READ_BYTE() (*ip++)
#define READ_U16() (ip += 2, static_cast<uint16_t>(ip[-2] << 8 | ip[-1]))
#define READ_CONSTANT() (frame->closure->function->chunk.constants[READ_U16()])
#define READ_STRING() as<ObjString>(READ_CONSTANT())
#define FAIL(message)                       \
    do {                                    \
        frame->ip = ip;                     \
        runtimeError(message);              \
        return InterpretResult::RuntimeError; \
    } while (0)
#define NUMERIC_BINARY(expr)                                                \
    do {                                                                    \
        if (!peek(0).isNumber() || !peek(1).isNumber()) FAIL("Operands must be numbers."); \
        double b = pop().as.number;                                         \
        double a = pop().as.number;                                         \
        push(expr);                                                         \
    } while (0)

    for (;;) {
        switch (static_cast<Op>(READ_BYTE())) {
            case Op::Constant: push(READ_CONSTANT()); break;
            case Op::Nil: push(Value::nil()); break;
            case Op::True: push(Value::boolean(true)); break;
            case Op::False: push(Value::boolean(false)); break;
            case Op::Pop: pop(); break;
            case Op::GetLocal: push(frame->slots[READ_BYTE()]); break;
            case Op::SetLocal: frame->slots[READ_BYTE()] = peek(0); break;
            case Op::GetGlobal: {
                ObjString* name = READ_STRING();
                auto it = globals_.find(name);
                if (it == globals_.end()) FAIL("Undefined variable '" + name->chars + "'.");
                push(it->second);
                break;
            }
            case Op::DefineGlobal: {
                globals_[READ_STRING()] = peek(0);
                pop();
                break;
            }
            case Op::SetGlobal: {
                ObjString* name = READ_STRING();
                auto it = globals_.find(name);
                if (it == globals_.end()) FAIL("Undefined variable '" + name->chars + "'.");
                it->second = peek(0);
                break;
            }
            case Op::GetUpvalue: push(*frame->closure->upvalues[READ_BYTE()]->location); break;
            case Op::SetUpvalue: *frame->closure->upvalues[READ_BYTE()]->location = peek(0); break;
            case Op::Equal: {
                Value b = pop();
                Value a = pop();
                push(Value::boolean(a == b));
                break;
            }
            case Op::Greater: NUMERIC_BINARY(Value::boolean(a > b)); break;
            case Op::Less: NUMERIC_BINARY(Value::boolean(a < b)); break;
            case Op::Add: {
                if (isObjType(peek(0), ObjType::String) && isObjType(peek(1), ObjType::String)) {
                    // Operands stay on the stack until the result exists, so the
                    // GC (which may run inside intern) can't free them.
                    ObjString* result = intern(as<ObjString>(peek(1))->chars + as<ObjString>(peek(0))->chars);
                    pop();
                    pop();
                    push(Value::object(result));
                } else if (peek(0).isNumber() && peek(1).isNumber()) {
                    double b = pop().as.number;
                    double a = pop().as.number;
                    push(Value::number(a + b));
                } else {
                    FAIL("Operands must be two numbers or two strings.");
                }
                break;
            }
            case Op::Subtract: NUMERIC_BINARY(Value::number(a - b)); break;
            case Op::Multiply: NUMERIC_BINARY(Value::number(a * b)); break;
            case Op::Divide: NUMERIC_BINARY(Value::number(a / b)); break;
            case Op::Modulo: NUMERIC_BINARY(Value::number(std::fmod(a, b))); break;
            case Op::Not: push(Value::boolean(!pop().truthy())); break;
            case Op::Negate:
                if (!peek(0).isNumber()) FAIL("Operand must be a number.");
                push(Value::number(-pop().as.number));
                break;
            case Op::Print: {
                std::string text = toString(pop());
                text += '\n';
                std::fwrite(text.data(), 1, text.size(), stdout);
                break;
            }
            case Op::Jump: {
                uint16_t offset = READ_U16();
                ip += offset;
                break;
            }
            case Op::JumpIfFalse: {
                uint16_t offset = READ_U16();
                if (!peek(0).truthy()) ip += offset;
                break;
            }
            case Op::Loop: {
                uint16_t offset = READ_U16();
                ip -= offset;
                break;
            }
            case Op::Call: {
                int argc = READ_BYTE();
                frame->ip = ip;
                if (!callValue(peek(argc), argc)) return InterpretResult::RuntimeError;
                frame = &frames_[frameCount_ - 1];
                ip = frame->ip;
                break;
            }
            case Op::Closure: {
                auto* function = as<ObjFunction>(READ_CONSTANT());
                auto* closure = allocate<ObjClosure>(sizeof(ObjUpvalue*) * function->upvalueCount, function);
                push(Value::object(closure));
                for (int i = 0; i < function->upvalueCount; i++) {
                    uint8_t isLocal = READ_BYTE();
                    uint8_t index = READ_BYTE();
                    closure->upvalues[i] =
                        isLocal ? captureUpvalue(frame->slots + index) : frame->closure->upvalues[index];
                }
                break;
            }
            case Op::CloseUpvalue:
                closeUpvalues(stackTop_ - 1);
                pop();
                break;
            case Op::Return: {
                Value result = pop();
                closeUpvalues(frame->slots);
                frameCount_--;
                if (frameCount_ == 0) {
                    pop();  // The script closure.
                    return InterpretResult::Ok;
                }
                stackTop_ = frame->slots;
                push(result);
                frame = &frames_[frameCount_ - 1];
                ip = frame->ip;
                break;
            }
            case Op::BuildList: {
                int count = READ_BYTE();
                auto* list = allocate<ObjList>(sizeof(Value) * count);  // Items are still on the stack.
                list->items.assign(stackTop_ - count, stackTop_);
                stackTop_ -= count;
                push(Value::object(list));
                break;
            }
            case Op::IndexGet: {
                Value index = peek(0);
                Value target = peek(1);
                if (!index.isNumber() || index.as.number != std::floor(index.as.number)) {
                    FAIL("Index must be an integer.");
                }
                auto i = static_cast<long long>(index.as.number);
                if (isObjType(target, ObjType::List)) {
                    auto& items = as<ObjList>(target)->items;
                    if (i < 0) i += static_cast<long long>(items.size());  // xs[-1] is the last item.
                    if (i < 0 || i >= static_cast<long long>(items.size())) FAIL("List index out of range.");
                    Value item = items[static_cast<size_t>(i)];
                    pop();
                    pop();
                    push(item);
                } else if (isObjType(target, ObjType::String)) {
                    const std::string& chars = as<ObjString>(target)->chars;
                    if (i < 0) i += static_cast<long long>(chars.size());
                    if (i < 0 || i >= static_cast<long long>(chars.size())) FAIL("String index out of range.");
                    ObjString* ch = intern(std::string_view(chars).substr(static_cast<size_t>(i), 1));
                    pop();
                    pop();
                    push(Value::object(ch));
                } else {
                    FAIL(std::string("Can only index lists and strings, not ") + typeName(target) + ".");
                }
                break;
            }
            case Op::IndexSet: {
                Value value = peek(0);
                Value index = peek(1);
                Value target = peek(2);
                if (!isObjType(target, ObjType::List)) FAIL("Only lists support index assignment.");
                if (!index.isNumber() || index.as.number != std::floor(index.as.number)) {
                    FAIL("Index must be an integer.");
                }
                auto& items = as<ObjList>(target)->items;
                auto i = static_cast<long long>(index.as.number);
                if (i < 0) i += static_cast<long long>(items.size());
                if (i < 0 || i >= static_cast<long long>(items.size())) FAIL("List index out of range.");
                items[static_cast<size_t>(i)] = value;
                stackTop_ -= 3;
                push(value);
                break;
            }
        }
    }

#undef READ_BYTE
#undef READ_U16
#undef READ_CONSTANT
#undef READ_STRING
#undef FAIL
#undef NUMERIC_BINARY
}

// ---- Garbage collector -----------------------------------------------------------
//
// Mark and sweep. Mark everything reachable from the roots (the stack, call
// frames, open upvalues and globals), tracing through objects with an explicit
// gray stack rather than recursion, then free every object left unmarked.

void VM::collectGarbage() {
    collections_++;
    for (Value* slot = stack_.data(); slot < stackTop_; slot++) markValue(*slot);
    for (int i = 0; i < frameCount_; i++) markObject(frames_[i].closure);
    for (ObjUpvalue* upvalue = openUpvalues_; upvalue; upvalue = upvalue->nextOpen) markObject(upvalue);
    for (auto& [name, value] : globals_) {
        markObject(name);
        markValue(value);
    }

    while (!grayStack_.empty()) {
        Obj* object = grayStack_.back();
        grayStack_.pop_back();
        blacken(object);
    }

    // The intern table holds weak references: drop strings nothing else uses
    // before they are freed, or the table would point at freed memory.
    for (auto it = strings_.begin(); it != strings_.end();) {
        it = it->second->marked ? std::next(it) : strings_.erase(it);
    }

    sweep();
    nextGC_ = std::max<size_t>(bytesAllocated_ * 2, 1024 * 1024);
}

void VM::markValue(const Value& value) {
    if (value.isObj()) markObject(value.as.obj);
}

void VM::markObject(Obj* object) {
    if (!object || object->marked) return;
    object->marked = true;
    grayStack_.push_back(object);
}

void VM::blacken(Obj* object) {
    switch (object->type) {
        case ObjType::String: break;
        case ObjType::Native: markObject(static_cast<ObjNative*>(object)->name); break;
        case ObjType::Upvalue: markValue(static_cast<ObjUpvalue*>(object)->closed); break;
        case ObjType::Function: {
            auto* fn = static_cast<ObjFunction*>(object);
            markObject(fn->name);
            for (const Value& constant : fn->chunk.constants) markValue(constant);
            break;
        }
        case ObjType::Closure: {
            auto* closure = static_cast<ObjClosure*>(object);
            markObject(closure->function);
            for (ObjUpvalue* upvalue : closure->upvalues) markObject(upvalue);
            break;
        }
        case ObjType::List:
            for (const Value& item : static_cast<ObjList*>(object)->items) markValue(item);
            break;
    }
}

size_t VM::sizeOf(const Obj* object) {
    switch (object->type) {
        case ObjType::String: return sizeof(ObjString) + static_cast<const ObjString*>(object)->chars.size();
        case ObjType::List: return sizeof(ObjList) + sizeof(Value) * static_cast<const ObjList*>(object)->items.size();
        case ObjType::Closure:
            return sizeof(ObjClosure) + sizeof(ObjUpvalue*) * static_cast<const ObjClosure*>(object)->upvalues.size();
        case ObjType::Function: return sizeof(ObjFunction);
        case ObjType::Native: return sizeof(ObjNative);
        case ObjType::Upvalue: return sizeof(ObjUpvalue);
    }
    return 0;
}

void VM::sweep() {
    Obj** link = &objects_;
    size_t live = 0;
    while (Obj* object = *link) {
        if (object->marked) {
            object->marked = false;
            live += sizeOf(object);
            link = &object->next;
        } else {
            *link = object->next;
            delete object;
        }
    }
    bytesAllocated_ = live;  // Recount, which also corrects for lists that grew.
}

}  // namespace quill
