// Runtime values and heap objects.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace quill {

struct Obj;
struct ObjString;
class VM;

// A Value is a small tagged union, copied by value. Numbers, booleans and nil
// live inline; everything else is a pointer to a garbage-collected Obj.
struct Value {
    enum class Type : uint8_t { Nil, Bool, Number, Obj };
    Type type = Type::Nil;
    union {
        bool boolean;
        double number;
        Obj* obj;
    } as{};

    static Value nil() { return Value{}; }
    static Value boolean(bool b) { Value v; v.type = Type::Bool; v.as.boolean = b; return v; }
    static Value number(double n) { Value v; v.type = Type::Number; v.as.number = n; return v; }
    static Value object(Obj* o) { Value v; v.type = Type::Obj; v.as.obj = o; return v; }

    bool isNil() const { return type == Type::Nil; }
    bool isBool() const { return type == Type::Bool; }
    bool isNumber() const { return type == Type::Number; }
    bool isObj() const { return type == Type::Obj; }

    // `nil` and `false` are falsey; everything else (including 0 and "") is truthy.
    bool truthy() const { return !(isNil() || (isBool() && !as.boolean)); }
};

bool operator==(const Value& a, const Value& b);
inline bool operator!=(const Value& a, const Value& b) { return !(a == b); }

std::string toString(const Value& value);
const char* typeName(const Value& value);

// ---- Bytecode ------------------------------------------------------------

enum class Op : uint8_t {
    Constant,      // u16 index: push constants[index]
    Nil, True, False,
    Pop,
    GetLocal,      // u8 slot
    SetLocal,      // u8 slot
    GetGlobal,     // u16 name constant
    DefineGlobal,  // u16 name constant
    SetGlobal,     // u16 name constant
    GetUpvalue,    // u8 index
    SetUpvalue,    // u8 index
    Equal, Greater, Less,
    Add, Subtract, Multiply, Divide, Modulo,
    Not, Negate,
    Print,
    Jump,          // u16 forward offset
    JumpIfFalse,   // u16 forward offset (does not pop the condition)
    Loop,          // u16 backward offset
    Call,          // u8 argument count
    Closure,       // u16 function constant, then (isLocal u8, index u8) per upvalue
    CloseUpvalue,  // pop the top slot, first moving it to the heap if captured
    Return,
    BuildList,     // u8 item count
    IndexGet,
    IndexSet,
};

struct Chunk {
    std::vector<uint8_t> code;
    std::vector<int> lines;  // Source line of each byte in `code`.
    std::vector<Value> constants;

    void write(uint8_t byte, int line) {
        code.push_back(byte);
        lines.push_back(line);
    }
};

// Prints a human-readable listing of a chunk (for `quill --disassemble`).
void disassemble(const Chunk& chunk, const std::string& name);

// ---- Heap objects ----------------------------------------------------------

enum class ObjType : uint8_t { String, Function, Native, Closure, Upvalue, List };

struct Obj {
    explicit Obj(ObjType t) : type(t) {}
    virtual ~Obj() = default;
    ObjType type;
    bool marked = false;   // Set during the GC mark phase.
    Obj* next = nullptr;   // Intrusive list of every allocated object, for sweeping.
};

// Strings are immutable and interned: equal strings are the same object, so
// comparing two strings (and looking up globals) is a pointer comparison.
struct ObjString : Obj {
    explicit ObjString(std::string s) : Obj(ObjType::String), chars(std::move(s)) {}
    std::string chars;
};

struct ObjFunction : Obj {
    ObjFunction() : Obj(ObjType::Function) {}
    int arity = 0;
    int upvalueCount = 0;
    Chunk chunk;
    ObjString* name = nullptr;  // nullptr for the top-level script.
};

using NativeFn = bool (*)(VM& vm, int argc, Value* args, Value* result);

struct ObjNative : Obj {
    ObjNative(NativeFn f, int a, ObjString* n) : Obj(ObjType::Native), fn(f), arity(a), name(n) {}
    NativeFn fn;
    int arity;  // -1 means any number of arguments.
    ObjString* name;
};

// A captured variable. While the variable is still on the stack, `location`
// points at its stack slot ("open"). When the slot goes away the value is
// copied into `closed` and `location` is pointed at it ("closed").
struct ObjUpvalue : Obj {
    explicit ObjUpvalue(Value* slot) : Obj(ObjType::Upvalue), location(slot) {}
    Value* location;
    Value closed;
    ObjUpvalue* nextOpen = nullptr;  // Open upvalues, sorted by stack slot.
};

struct ObjClosure : Obj {
    explicit ObjClosure(ObjFunction* f) : Obj(ObjType::Closure), function(f), upvalues(f->upvalueCount, nullptr) {}
    ObjFunction* function;
    std::vector<ObjUpvalue*> upvalues;
};

struct ObjList : Obj {
    ObjList() : Obj(ObjType::List) {}
    std::vector<Value> items;
};

template <typename T>
T* as(const Value& v) { return static_cast<T*>(v.as.obj); }

inline bool isObjType(const Value& v, ObjType t) { return v.isObj() && v.as.obj->type == t; }

}  // namespace quill
