// The virtual machine: runs bytecode, owns the heap and the garbage collector.
#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "value.hpp"

namespace quill {

enum class InterpretResult { Ok, CompileError, RuntimeError };

class VM {
public:
    VM();
    ~VM();
    VM(const VM&) = delete;
    VM& operator=(const VM&) = delete;

    InterpretResult interpret(std::string_view source);

    // Print the bytecode instead of running it.
    bool disassembleOnly = false;

    // ---- Heap -------------------------------------------------------------

    // Every heap object is created here, so the GC knows about it. May run a
    // collection first, so any object the caller still needs must already be
    // reachable (e.g. on the VM stack) before calling this.
    template <typename T, typename... Args>
    T* allocate(size_t extraBytes, Args&&... args) {
        bytesAllocated_ += sizeof(T) + extraBytes;
#ifdef QUILL_STRESS_GC
        if (gcPaused_ == 0) collectGarbage();  // Collect on every allocation to flush out GC bugs.
#else
        if (gcPaused_ == 0 && bytesAllocated_ > nextGC_) collectGarbage();
#endif
        T* object = new T(std::forward<Args>(args)...);
        object->next = objects_;
        objects_ = object;
        return object;
    }

    ObjString* intern(std::string_view chars);
    void noteGrowth(size_t bytes) { bytesAllocated_ += bytes; }

    // Natives report errors by setting this and returning false.
    std::string nativeError;

    size_t collections() const { return collections_; }

private:
    struct CallFrame {
        ObjClosure* closure;
        uint8_t* ip;
        Value* slots;  // First stack slot this call can use (slot 0 is the callee).
    };

    static constexpr int kFramesMax = 256;
    static constexpr int kStackMax = kFramesMax * 256;

    InterpretResult run();
    bool callValue(Value callee, int argc);
    bool call(ObjClosure* closure, int argc);
    ObjUpvalue* captureUpvalue(Value* local);
    void closeUpvalues(Value* last);
    bool runtimeError(const std::string& message);
    void defineNative(const char* name, NativeFn fn, int arity);
    void resetStack();

    void push(Value v) { *stackTop_++ = v; }
    Value pop() { return *--stackTop_; }
    Value peek(int distance) const { return stackTop_[-1 - distance]; }

    void collectGarbage();
    void markValue(const Value& value);
    void markObject(Obj* object);
    void blacken(Obj* object);
    void sweep();
    static size_t sizeOf(const Obj* object);

    std::vector<Value> stack_;
    Value* stackTop_;
    CallFrame frames_[kFramesMax];
    int frameCount_ = 0;
    ObjUpvalue* openUpvalues_ = nullptr;

    std::unordered_map<ObjString*, Value> globals_;
    std::unordered_map<std::string_view, ObjString*> strings_;  // Intern table (weak references).

    Obj* objects_ = nullptr;
    std::vector<Obj*> grayStack_;
    size_t bytesAllocated_ = 0;
    size_t nextGC_ = 1024 * 1024;
    size_t collections_ = 0;
    int gcPaused_ = 0;
};

}  // namespace quill
