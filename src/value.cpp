#include "value.hpp"

#include <cmath>
#include <cstdio>

namespace quill {

bool operator==(const Value& a, const Value& b) {
    if (a.type != b.type) return false;
    switch (a.type) {
        case Value::Type::Nil: return true;
        case Value::Type::Bool: return a.as.boolean == b.as.boolean;
        case Value::Type::Number: return a.as.number == b.as.number;
        case Value::Type::Obj: return a.as.obj == b.as.obj;  // Strings are interned.
    }
    return false;
}

namespace {

std::string numberToString(double n) {
    if (std::isnan(n)) return "nan";
    if (std::isinf(n)) return n > 0 ? "inf" : "-inf";
    char buf[32];
    // Whole numbers print without a decimal point: 3, not 3.0.
    std::snprintf(buf, sizeof buf, "%.14g", n);
    return buf;
}

void appendValue(std::string& out, const Value& value, int depth);

void appendList(std::string& out, const ObjList* list, int depth) {
    if (depth > 8) {  // Lists can contain themselves; don't recurse forever.
        out += "[...]";
        return;
    }
    out += '[';
    for (size_t i = 0; i < list->items.size(); i++) {
        if (i) out += ", ";
        const Value& item = list->items[i];
        if (isObjType(item, ObjType::String)) {
            out += '"' + as<ObjString>(item)->chars + '"';
        } else {
            appendValue(out, item, depth + 1);
        }
    }
    out += ']';
}

void appendValue(std::string& out, const Value& value, int depth) {
    switch (value.type) {
        case Value::Type::Nil: out += "nil"; return;
        case Value::Type::Bool: out += value.as.boolean ? "true" : "false"; return;
        case Value::Type::Number: out += numberToString(value.as.number); return;
        case Value::Type::Obj: break;
    }
    switch (value.as.obj->type) {
        case ObjType::String: out += as<ObjString>(value)->chars; return;
        case ObjType::Function: {
            auto* fn = as<ObjFunction>(value);
            out += fn->name ? "<fn " + fn->name->chars + ">" : "<fn>";
            return;
        }
        case ObjType::Closure: {
            auto* fn = as<ObjClosure>(value)->function;
            out += fn->name ? "<fn " + fn->name->chars + ">" : "<fn>";
            return;
        }
        case ObjType::Native: out += "<native " + as<ObjNative>(value)->name->chars + ">"; return;
        case ObjType::Upvalue: out += "<upvalue>"; return;
        case ObjType::List: appendList(out, as<ObjList>(value), depth); return;
    }
}

}  // namespace

std::string toString(const Value& value) {
    std::string out;
    appendValue(out, value, 0);
    return out;
}

const char* typeName(const Value& value) {
    switch (value.type) {
        case Value::Type::Nil: return "nil";
        case Value::Type::Bool: return "bool";
        case Value::Type::Number: return "number";
        case Value::Type::Obj: break;
    }
    switch (value.as.obj->type) {
        case ObjType::String: return "string";
        case ObjType::List: return "list";
        default: return "function";
    }
}

// ---- Disassembler ------------------------------------------------------------

namespace {

const char* opName(Op op) {
    static const char* names[] = {
        "CONSTANT", "NIL", "TRUE", "FALSE", "POP", "GET_LOCAL", "SET_LOCAL", "GET_GLOBAL",
        "DEFINE_GLOBAL", "SET_GLOBAL", "GET_UPVALUE", "SET_UPVALUE", "EQUAL", "GREATER", "LESS",
        "ADD", "SUBTRACT", "MULTIPLY", "DIVIDE", "MODULO", "NOT", "NEGATE", "PRINT", "JUMP",
        "JUMP_IF_FALSE", "LOOP", "CALL", "CLOSURE", "CLOSE_UPVALUE", "RETURN", "BUILD_LIST",
        "INDEX_GET", "INDEX_SET",
    };
    return names[static_cast<int>(op)];
}

size_t instruction(const Chunk& chunk, size_t offset) {
    std::printf("%04zu ", offset);
    if (offset > 0 && chunk.lines[offset] == chunk.lines[offset - 1]) {
        std::printf("   | ");
    } else {
        std::printf("%4d ", chunk.lines[offset]);
    }
    auto op = static_cast<Op>(chunk.code[offset]);
    auto u16 = [&](size_t at) { return static_cast<int>(chunk.code[at] << 8 | chunk.code[at + 1]); };
    std::printf("%-14s", opName(op));
    switch (op) {
        case Op::Constant: case Op::GetGlobal: case Op::DefineGlobal: case Op::SetGlobal: {
            int index = u16(offset + 1);
            std::printf(" %4d '%s'\n", index, toString(chunk.constants[index]).c_str());
            return offset + 3;
        }
        case Op::GetLocal: case Op::SetLocal: case Op::GetUpvalue: case Op::SetUpvalue:
        case Op::Call: case Op::BuildList:
            std::printf(" %4d\n", chunk.code[offset + 1]);
            return offset + 2;
        case Op::Jump: case Op::JumpIfFalse:
            std::printf(" %4zu -> %zu\n", offset, offset + 3 + u16(offset + 1));
            return offset + 3;
        case Op::Loop:
            std::printf(" %4zu -> %zu\n", offset, offset + 3 - u16(offset + 1));
            return offset + 3;
        case Op::Closure: {
            int index = u16(offset + 1);
            auto* fn = as<ObjFunction>(chunk.constants[index]);
            std::printf(" %4d %s\n", index, toString(chunk.constants[index]).c_str());
            offset += 3;
            for (int i = 0; i < fn->upvalueCount; i++) {
                bool isLocal = chunk.code[offset];
                std::printf("%04zu    |                   %s %d\n", offset, isLocal ? "local" : "upvalue",
                            chunk.code[offset + 1]);
                offset += 2;
            }
            return offset;
        }
        default:
            std::printf("\n");
            return offset + 1;
    }
}

}  // namespace

void disassemble(const Chunk& chunk, const std::string& name) {
    std::printf("== %s ==\n", name.c_str());
    for (size_t offset = 0; offset < chunk.code.size();) offset = instruction(chunk, offset);
    for (const Value& constant : chunk.constants) {
        if (isObjType(constant, ObjType::Function)) {
            auto* fn = as<ObjFunction>(constant);
            disassemble(fn->chunk, fn->name ? fn->name->chars : "<fn>");
        }
    }
}

}  // namespace quill
