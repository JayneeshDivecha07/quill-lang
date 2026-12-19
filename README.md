# Quill

[![CI](https://github.com/JayneeshDivecha07/quill-lang/actions/workflows/ci.yml/badge.svg)](https://github.com/JayneeshDivecha07/quill-lang/actions/workflows/ci.yml)

Quill is a small dynamically typed programming language, implemented from scratch in C++20
with no dependencies. Source code goes through a hand-written **lexer**, a recursive-descent
**parser** that builds an AST, a **compiler** that turns the AST into **bytecode**, and a
stack-based **virtual machine** with a **mark-and-sweep garbage collector**.

```
fn makeCounter() {
  let count = 0;
  return fn () { count += 1; return count; };
}

let next = makeCounter();
next();
print next();                        // 2

let squares = [];
for i in 0..5 { push(squares, i * i); }
print squares;                       // [0, 1, 4, 9, 16]
```

## The language

| Feature | Example |
|---|---|
| Numbers, strings, booleans, `nil` | `3.5`, `"hi\n"`, `true`, `nil` |
| Variables with block scope | `let x = 1; { let x = 2; }` |
| Compound assignment | `x += 1; x *= 2;` |
| Arithmetic, comparison, logic | `+ - * / %`, `< <= == !=`, `and or !` (short-circuiting) |
| `if` / `else`, `while` | `while (n > 0) { n -= 1; }` |
| Range `for` loops | `for i in 0..10 { ... }` (a fresh `i` each iteration) |
| `break` and `continue` | in both loop kinds |
| First-class functions and lambdas | `fn add(a, b) { ... }`, `fn (x) { return x * 2; }` |
| Closures | functions capture variables from enclosing scopes |
| Lists | `[1, "two", [3]]`, `xs[0]`, `xs[-1]`, `xs[i] = v` |
| Built-in functions | `len push pop str type sqrt floor clock` |

`nil` and `false` are falsey; everything else, including `0` and `""`, is truthy.

## Building and running

Needs CMake 3.20+ and a C++20 compiler (GCC 11+, Clang 14+ or Apple Clang).

```
cmake -S . -B build
cmake --build build
./build/quill examples/showcase.ql   # run a script
./build/quill                        # interactive prompt
./build/quill --disassemble examples/fib.ql   # show the bytecode
```

Errors give a line number. Compile errors are all reported in one go; runtime errors print a
stack trace:

```
Runtime error: Operands must be numbers.
[line 2] in area()
[line 5] in script
```

## How it works

```
source ──► Lexer ──► tokens ──► Parser ──► AST ──► Compiler ──► bytecode ──► VM
```

- **Lexer** (`src/lexer.cpp`): scans characters into tokens on demand. Tokens point into the
  source string (`std::string_view`) rather than copying it.
- **Parser** (`src/parser.cpp`): recursive descent, one function per precedence level. On a
  syntax error it records the message, skips to the next statement and carries on, so a
  single run reports every error.
- **Compiler** (`src/compiler.cpp`): walks the AST and emits bytecode. It resolves each
  variable at compile time to a stack slot (locals), an upvalue (captured from an enclosing
  function) or a global, so the VM never looks local variables up by name. It also does
  **constant folding**: `60 * 60 * 24` compiles to the single constant `86400`.
- **VM** (`src/vm.cpp`): a loop over a `switch` that executes one instruction at a time on a
  value stack, with a call frame per active function. 33 opcodes in total.
- **Closures** use upvalues, as in Lua: while a captured variable is still on the stack the
  closure points at its stack slot; when the variable goes out of scope it is moved into a
  heap object that every closure capturing it shares.
- **Garbage collector**: mark-and-sweep with an explicit gray stack. Roots are the value
  stack, call frames, open upvalues and globals. Collection is triggered when allocated bytes
  pass a threshold, which then doubles relative to the live heap. Strings are interned, so
  string equality and global lookup are pointer comparisons; the intern table holds weak
  references that are cleared before each sweep.

Here is `quill --disassemble` on `fn f() { let x = 2; print 1 + x; }`:

```
== f ==
0000    1 CONSTANT          0 '2'
0003    | CONSTANT          1 '1'
0006    | GET_LOCAL         1
0008    | ADD
0009    | PRINT
0010    | NIL
0011    | RETURN
```

`x` lives in stack slot 1 (slot 0 holds the function itself), so reading it is one
`GET_LOCAL 1` with no name lookup. The final `NIL RETURN` is the implicit `return nil`.

See [WALKTHROUGH.md](WALKTHROUGH.md) for a guided tour of the code.

## Testing

```
ctest --test-dir build --output-on-failure
```

The test suite is 27 Quill programs in `tests/`, each annotated with what it should print or
which error it should raise (`// expect: 7`, `// expect runtime error: ...`). The runner,
`tests/run_tests.py`, runs each file and compares. They cover arithmetic, strings, scoping,
control flow, recursion, closures (shared, nested, captured per loop iteration), lists,
compile errors, runtime errors and garbage collection under load.

CI builds and tests with GCC and Clang on Linux and with Apple Clang on macOS, with warnings
as errors. A separate job builds with **AddressSanitizer and UndefinedBehaviorSanitizer** and
with `QUILL_STRESS_GC`, which runs a full garbage collection on **every allocation**. Any
object the collector fails to see as reachable gets freed immediately, and the sanitizer
reports the use-after-free, so GC bugs can't hide.

## Performance

`examples/fib.ql` computes `fib(30)` recursively (1.6 million function calls). On a 4-core
Linux container, a Clang release build takes about 0.1 s, roughly the same as CPython 3.13
running the equivalent Python on the same machine. Treat this as a ballpark figure, not a
rigorous benchmark.

## Limitations and next steps

- No classes or maps yet; lists are the only compound type.
- Numbers are all 64-bit floats.
- Values are a 16-byte tagged union; NaN-boxing would halve that and speed up the VM.
- The collector is stop-the-world and non-generational.

## Layout

```
src/lexer.*     tokens
src/ast.hpp     syntax tree node types
src/parser.*    recursive-descent parser
src/compiler.*  AST to bytecode, scope resolution, constant folding
src/value.*     values, heap objects, opcodes, disassembler
src/vm.*        bytecode interpreter, native functions, garbage collector
src/main.cpp    command-line entry point and REPL
tests/          language tests and their runner
examples/       sample programs
```
