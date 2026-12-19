# Glyph

[![CI](https://github.com/timurmamedov1/Glyph/actions/workflows/ci.yml/badge.svg)](https://github.com/timurmamedov1/Glyph/actions/workflows/ci.yml)

A dynamically-typed programming language and interpreter built from scratch in C++17 using no external libraries.

Built using [Crafting Interpreters](https://craftinginterpreters.com/) Part II (all of jlox), plus a mark-and-sweep garbage collector modeled on clox's (Part III, chapter 26).

## The Language

```
fn fib(n) {
    if (n <= 1) { 
        return n;
    }
    return fib(n - 1) + fib(n - 2);
}

for (let i = 0; i < 10; i = i + 1) {
    print(fib(i));
}
```

Glyph supports numbers, strings, booleans, null, variables, control flow, first-class functions, closures, recursion, classes, and multiple inheritance.

## Features

- **Four stages:** source => lexer => parser => resolver => tree-walk evaluator
- **First-class functions** with lexical closures
- **Classes:** fields, methods bound to their instance, `init` constructors, multiple inheritance with Python's method order (C3) and a cooperative `super`
- **Static resolver:** binds every variable use to its scope before anything runs, so a closure keeps the variable it captured even if a later `let` shadows it. `fn` and `class` names are visible thru their whole block (like Python), so local functions can call each other in any order. Also rejects `let a = a;`, duplicate locals, and misplaced `return`/`this`/`super`
- **Garbage collected:** a mark-and-sweep collector frees scopes, classes, and instances once nothing can reach them, including the cycles closures and self-referencing objects create
- **Recursive descent parser** with precedence climbing
- **Visitor pattern:** the resolver and evaluator are AST visitors, so a new node type doesn't compile until every pass handles it
- **REPL** with multi-line input (brace balancing)
- **Truthiness:** `false`, `null`, `0`, and `""` are falsy
- **Short-circuit evaluation:** `and`/`or` return the determining value

## Build & Run

```bash
make              # compile
make test         # run the test suite
make gctest       # garbage collector unit tests
make sanitize     # test suite under ASan + UBSan with the GC running on every allocation
make valgrind     # test suite + GC unit tests under Valgrind memcheck (Linux only)
make bench        # peak memory of a closure-heavy program (200k closures)
make bench closures=1000  # same with a custom count, in thousands (1000 = 1M)
./glyph           # REPL mode
./glyph file.gl   # file mode
```

Requires `g++` with C++17 support.

## Syntax Overview

```
// variables (initialization required)
let name = "Glyph";
let x = 42;
x = 100;

// control flow
if (x > 50) {
    print("big");
} else if (x > 25) {
    print("medium");
} else {
    print("small");
}

// loops
while (x > 0) {
    x = x - 10;
}

for (let i = 0; i < 5; i = i + 1) {
    print(i);
}

// functions and closures
fn makeCounter() {
    let count = 0;
    fn increment() {
        count = count + 1;
        return count;
    }
    return increment;
}
let c = makeCounter();
print(c());  // 1
print(c());  // 2

// classes and inheritance
class Animal {
    fn init(name) {
        this.name = name;
    }
    fn speak() {
        return this.name + " makes a sound";
    }
}

class Dog : Animal {
    fn speak() {
        return super.speak() + ", woof";
    }
}
print(Dog("Rex").speak());  // Rex makes a sound, woof
```

### Differences from Lox

- `let` instead of `var`, `fn` instead of `fun`, `null` instead of `nil`
- `%` modulo operator
- `0` and `""` are falsy
- `else if` supported directly
- Methods are declared with `fn`, like functions (Lox methods have no keyword)
- Multiple inheritance (Lox only has single), with superclasses after a `:` like C++ instead of Lox's `<`: `class Duck : Swimmer, Flyer`
- `fn` and `class` names are hoisted to the top of their block
- Assignment is a statement, not an expression

## Memory Management

Scopes, classes, and instances are owned by a `Heap` and freed by a mark-and-sweep garbage collector (`src/heap.cpp`). Reference counting can't free them: a function stored in the scope it closes over points back at that scope, and an instance can hold itself in a field, so the original `shared_ptr` version leaked every closure. Now memory stays flat no matter how many closures a program creates and throws away.

- **Roots:** the current scope, the scopes that enclosing blocks and calls will return to, and objects held only by C++ locals mid-evaluation (a callee and its arguments while the rest run, the left operand of a binary operator, an instance while its method gets bound)
- **Mark:** traces with an explicit gray stack, not recursion, so a 100k-long chain of closures or instances can't overflow the C++ stack
- **Sweep:** frees everything unmarked, then schedules the next collection for when the live count doubles (minimum 1024)
- **Testing:** `make sanitize` builds with `GC_STRESS`, which collects on every allocation, under ASan and UBSan, so a missing root shows up right away as a use-after-free. `make gctest` checks the heap directly: garbage gets freed while a program runs, and live closures and instances survive. `make valgrind` reruns both under memcheck to catch uninitialized reads, which ASan can't see.
- **Benchmark:** `make bench` runs `bench/closures.gl`, which creates and discards 200k closures. Peak memory goes from 85 MB on the last `shared_ptr` version (`6bd4e37`) to 2 MB with the GC (macOS, max RSS from `/usr/bin/time`). The old version grows by about 420 bytes per closure (420 MB at `closures=1000`), while the GC build stays flat (2.5 MB at 5M). To measure the old version, build that commit and run `GLYPH=path/to/old/glyph CLOSURES=1000 bench/peak_mem.sh`.

## Tech Stack

- **Language:** C++17
- **Build:** Make
- **Architecture:** a `.h`/`.cpp` pair per stage (lexer, parser, resolver, evaluator, heap), built to object files with header dependency tracking
- **Memory:** mark-and-sweep GC for scopes, classes, and instances, `unique_ptr` for the AST
- **External dependencies:** none
