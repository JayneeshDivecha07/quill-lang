# Walkthrough

A tour of the interpreter in the order a program flows through it, with the reasons behind
the main decisions. Read this before talking about the project in an interview.

## 1. The big picture

```
source ──► Lexer ──► Parser ──► AST ──► Compiler ──► bytecode ──► VM (+ GC)
```

Why compile to bytecode instead of walking the AST directly? A tree-walking interpreter
chases pointers between scattered heap nodes and does a virtual dispatch per node. Bytecode
is a flat array of bytes, so execution is a tight loop that stays in the CPU cache, and
variable resolution is done once at compile time rather than on every access. The AST stage
in between keeps the parser and the code generator separate and easy to read, and gives a
natural place for optimisations such as constant folding.

## 2. Lexer (`src/lexer.cpp`)

Produces one token at a time when the parser asks (`Lexer::next`), so the whole token list
is never stored. Each token's text is a `std::string_view` into the source: no copying.

Details worth knowing:
- `0..10` must lex as `0`, `..`, `10`, not as the number `0.` followed by `.10`. `number()`
  only consumes a `.` if a digit follows it.
- Keywords are found with a hash map lookup after scanning an identifier.
- Errors (an unterminated string, a stray character) come back as `Error` tokens. The parser
  reports them and keeps going.

## 3. Parser (`src/parser.cpp`, `src/ast.hpp`)

Recursive descent: one method per precedence level, lowest first:
`assignment → or → and → equality → comparison → term → factor → unary → call/index → primary`.
Each level calls the next one up for its operands, so `1 + 2 * 3` groups as `1 + (2 * 3)`.
The four binary levels share one template, `binary()`, which loops to make operators
left-associative. Assignment recurses into itself instead, making it right-associative
(`a = b = c`).

Assignment is parsed as an ordinary expression first, then checked: if the left side turned
out to be a variable or an index expression it becomes an assignment, otherwise it's an
"Invalid assignment target" error. That's how `xs[i] = v` works without lookahead.

`x += e` is desugared to `x = x + e` right here, so the compiler never sees it. It's limited
to plain variables so nothing with side effects gets evaluated twice.

**Error recovery**: on a syntax error the parser throws, catches the throw at the statement
level, skips tokens until it reaches a likely statement boundary (`synchronize`), and
carries on. That's why one run lists every syntax error.

AST nodes are structs that inherit from `Expr` or `Stmt` and carry a `kind` tag. The compiler
switches on the tag and `static_cast`s, which keeps each node a plain struct.

## 4. Compiler (`src/compiler.cpp`)

Walks the AST and writes bytecode into the current function's `Chunk`.

### Variables

The core job is deciding, at compile time, where each variable lives:

- **Locals** sit in VM stack slots. The compiler keeps a list mirroring what will be on the
  stack at runtime, so a variable's position in the list *is* its slot number. Leaving a
  block pops its locals.
- **Upvalues** are variables from an enclosing function. `resolveUpvalue` searches outwards
  recursively, and each function in between records that it captures the variable from its
  parent, so deep nesting works.
- **Globals** are anything not found in either; they're looked up by name at runtime, which
  allows functions to refer to globals defined later (e.g. mutual recursion).

### Control flow

`if`, `while`, `and` and `or` become jumps. A forward jump is emitted with a placeholder
offset and patched once the target is known (`emitJump` / `patchJump`).

`for i in a..b` is compiled as a `while` loop over two hidden locals, `(iter)` and `(end)`.
The parentheses make the names impossible to write in Quill, so they can't clash. The loop
variable is **re-declared in each iteration** from `(iter)`, so closures created in different
iterations capture different variables, which is what people expect (JavaScript's `let` does
the same).

`break` and `continue` must first discard the loop body's locals. They emit `CLOSE_UPVALUE`
rather than `POP` because a closure *later* in the body might capture one of those locals,
which the compiler doesn't know yet when it reaches the `break`. `CLOSE_UPVALUE` on a slot
nobody captured is just a pop.

### Constant folding

`constantValue` evaluates any subtree made only of number literals, so `60 * 60 * 24` becomes
one `CONSTANT 86400` instruction instead of five.

## 5. Values and objects (`src/value.hpp`)

A `Value` is a tagged union: nil, bool, number (double) or a pointer to a heap `Obj`. Small
values are copied around freely and never touch the heap.

Heap objects (`ObjString`, `ObjFunction`, `ObjClosure`, `ObjUpvalue`, `ObjNative`, `ObjList`)
all start with a header holding a type tag, a GC mark bit and a `next` pointer linking every
object ever allocated, which is what the sweep phase walks.

Strings are **interned**: `VM::intern` returns the existing object if an equal string exists.
So `==` on strings and global variable lookup are pointer comparisons.

## 6. The VM (`src/vm.cpp`)

`run()` is a loop around a `switch` on the next opcode. The instruction pointer is kept in a
local variable (`ip`), so the compiler can hold it in a register, and is only written back to
the frame when a call or error needs it.

Each function call pushes a `CallFrame` holding the closure, its own `ip`, and `slots`: a
pointer to where its locals start on the shared value stack. Arguments are already on the
stack in the right place when `CALL` runs, so calling costs no copying.

### Closures and upvalues

When a closure is created, each captured variable becomes an `ObjUpvalue`. While the
variable is still alive on the stack, the upvalue is **open** and points at the stack slot,
so the closure and the function see the same variable. When the slot is about to disappear
(`CLOSE_UPVALUE`, or a `RETURN`), the value is copied into the upvalue itself and the pointer
is redirected there (**closed**). The VM keeps open upvalues in a list sorted by stack
position, so two closures capturing the same variable share one upvalue.

## 7. Garbage collector

Mark and sweep:

1. **Mark roots**: everything on the value stack, each frame's closure, open upvalues, and
   globals.
2. **Trace**: pop objects off a gray stack and mark everything they reference (a closure's
   function and upvalues, a function's constants, a list's items). Using an explicit stack
   instead of recursion means a long linked structure can't overflow the C++ stack.
3. **Clear weak references**: remove unmarked strings from the intern table, or it would hold
   dangling pointers.
4. **Sweep**: walk the list of all objects, freeing the unmarked ones and clearing marks on
   the rest.

The next collection happens when the heap reaches twice its live size after this one.

The hard part of any GC is making sure every live object is reachable from a root at the
moment a collection might run. Some examples in the code:
- String concatenation leaves both operands on the stack until the new string exists.
- `CLOSURE` pushes the new closure before capturing upvalues, since capturing allocates.
- Compilation pauses the collector, because functions being compiled aren't reachable from
  any root yet.

**How this is tested**: building with `-DQUILL_STRESS_GC=ON` runs a full collection on
*every* allocation, and CI combines that with AddressSanitizer. If any object is missed, it's
freed straight away and the next access is reported as a use-after-free.

## 8. Testing (`tests/`)

Each test is a Quill program with its expected output in comments (`// expect: 3`), expected
compile errors (`// error: ...`) or an expected runtime error. `run_tests.py` runs each one and
compares stdout, stderr and the exit code. Writing tests in the language itself makes them
quick to add and readable.

## 9. Interview questions to be ready for

- *Why bytecode rather than walking the AST?* See section 1.
- *How do closures outlive the function that created them?* Open and closed upvalues,
  section 6.
- *How do you know the GC is correct?* Stress mode plus sanitizers, section 7.
- *What would you do next?* NaN-boxing to fit every value in 8 bytes; hash maps and classes;
  a generational or incremental collector to shorten pauses; computed-goto dispatch.
