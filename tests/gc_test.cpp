// gc unit tests. the .gl programs check that output stays right, these check
// the heap itself: garbage really gets freed while a program runs, live
// closures and instances survive, and errors dont leave dead scopes rooted.
// missing roots get caught by make sanitize instead (GC_STRESS + asan)
#include "../src/evaluator.h"
#include "../src/lexer.h"
#include "../src/parser.h"
#include "../src/resolver.h"
#include "../src/error.h"
#include <iostream>

int failures = 0;

// like assert but keeps going so one run reports every failure
#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cout << "FAIL " << __func__ << " line " << __LINE__ << ": " #cond << std::endl; \
        failures++; \
    } \
} while (0)

// asts have to outlive the evaluators bc functions hold raw pointers into them
std::vector<std::vector<std::unique_ptr<Stmt>>> asts;

void run(Evaluator& ev, const std::string& source) {
    Lexer lexer(source);
    Parser parser(lexer.tokenize());
    asts.push_back(parser.parse());
    Resolver resolver;
    resolver.resolve(asts.back());
    for (auto& stmt : asts.back()) {
        ev.execute(*stmt);
    }
}

size_t liveObjects(Evaluator& ev) {
    return ev.heap.objects.size();
}

// true if the heap still owns obj, ie it hasnt been freed
bool alive(Evaluator& ev, Obj* obj) {
    for (auto& owned : ev.heap.objects) {
        if (owned.get() == obj) return true;
    }
    return false;
}

const std::string makeCounter = R"(
fn makeCounter() {
    let count = 0;
    fn increment() {
        count = count + 1;
        return count;
    }
    return increment;
}
)";

// every makeCounter() call leaves a cycle behind (scope -> increment -> scope).
// the heap has to stay bounded while the loop runs, not just get freed at exit
void testGarbageIsFreed() {
    Evaluator ev;
    run(ev, makeCounter + "for (let i = 0; i < 10000; i = i + 1) { makeCounter(); }");
    CHECK(liveObjects(ev) < 2 * Heap::MIN_THRESHOLD);
    ev.collectGarbage();
    CHECK(liveObjects(ev) == 1); // just globals
}

// a closure thats still referenced keeps its captured scope, and its state
void testLiveClosuresSurvive() {
    Evaluator ev;
    run(ev, makeCounter + "let c = makeCounter(); c(); c();");
    Obj* captured = objOf(ev.environment->get("c", 0));
    ev.collectGarbage();
    CHECK(alive(ev, captured));
    run(ev, "let n = c();");
    CHECK(std::get<double>(ev.environment->get("n", 0)) == 3);
}

// marks have to get cleared after every collection, otherwise something that
// survived one gc could never be freed by a later one
void testMarksReset() {
    Evaluator ev;
    run(ev, makeCounter + "let c = makeCounter();");
    Obj* captured = objOf(ev.environment->get("c", 0));
    ev.collectGarbage();
    CHECK(alive(ev, captured));
    run(ev, "c = null;");
    ev.collectGarbage();
    CHECK(liveObjects(ev) == 1);
}

// 100k closures, each capturing the one before it. marking recursively would
// need c++ stack frames for every link, the gray stack doesnt
void testLongChain() {
    Evaluator ev;
    run(ev, R"(
fn link(prev) {
    fn node() {
        return prev;
    }
    return node;
}
let head = null;
for (let i = 0; i < 100000; i = i + 1) {
    head = link(head);
}
)");
    ev.collectGarbage();
    CHECK(liveObjects(ev) > 100000);
    run(ev, "head = null;");
    ev.collectGarbage();
    CHECK(liveObjects(ev) == 1);
}

// every Node() is an instance whose field points back at itself. same as
// the closure cycle above, only tracing can free it
void testInstanceCyclesFreed() {
    Evaluator ev;
    run(ev, R"(
class Node {
    fn init() {
        this.self = this;
    }
}
for (let i = 0; i < 10000; i = i + 1) {
    Node();
}
)");
    CHECK(liveObjects(ev) < 2 * Heap::MIN_THRESHOLD);
    ev.collectGarbage();
    CHECK(liveObjects(ev) == 2); // globals and the Node class
}

// 100k instances linked thru fields. traced with the gray stack like the
// closure chain, recursion would overflow
void testLongInstanceChain() {
    Evaluator ev;
    run(ev, R"(
class Link {
    fn init(next) {
        this.next = next;
    }
}
let head = null;
for (let i = 0; i < 100000; i = i + 1) {
    head = Link(head);
}
)");
    ev.collectGarbage();
    CHECK(liveObjects(ev) > 100000);
    run(ev, "head = null;");
    ev.collectGarbage();
    CHECK(liveObjects(ev) == 2); // globals and the Link class
}

// a bound method is the only thing holding its instance, thru the env
// with this in it
void testBoundMethodKeepsInstance() {
    Evaluator ev;
    run(ev, R"(
class Counter {
    fn init() {
        this.count = 0;
    }
    fn inc() {
        this.count = this.count + 1;
        return this.count;
    }
}
let inc = Counter().inc;
inc();
)");
    Environment* bound = std::get<Function>(ev.environment->get("inc", 0)).closure;
    Obj* instance = objOf(bound->get("this", 0));
    ev.collectGarbage();
    CHECK(alive(ev, instance));
    run(ev, "let n = inc();");
    CHECK(std::get<double>(ev.environment->get("n", 0)) == 2);
}

// once nothing names a superclass, the subclasses mro is the only thing
// keeping it (and its methods) alive
void testMroKeepsSuperclasses() {
    Evaluator ev;
    run(ev, R"(
class A {
    fn a() {
        return 1;
    }
}
class B {
    fn b() {
        return 2;
    }
}
class C : A, B {}
)");
    Obj* a = objOf(ev.environment->get("A", 0));
    Obj* b = objOf(ev.environment->get("B", 0));
    run(ev, "A = null; B = null;");
    ev.collectGarbage();
    CHECK(alive(ev, a));
    CHECK(alive(ev, b));
    run(ev, "let n = C().a() + C().b();");
    CHECK(std::get<double>(ev.environment->get("n", 0)) == 3);
}

// a runtime error deep in nested scopes has to unwind the scope stack, or the
// repl gets stuck in the inner scope and the dead scopes stay rooted forever
void testErrorUnwindsScopes() {
    Evaluator ev;
    Environment* globals = ev.environment;
    try {
        run(ev, "fn f() { for (let i = 0; i < 1; i = i + 1) { { print(nope); } } } f();");
    } catch (const GlyphError&) {}
    CHECK(ev.environment == globals);
    CHECK(ev.savedScopes.empty());
    CHECK(ev.tempRoots.empty());
    ev.collectGarbage();
    CHECK(liveObjects(ev) == 1);

    // same from inside a method call with rooted args and a rooted binary operand
    try {
        run(ev, "class A { fn f(x) { return x + nope; } } A().f(A());");
    } catch (const GlyphError&) {}
    CHECK(ev.environment == globals);
    CHECK(ev.savedScopes.empty());
    CHECK(ev.tempRoots.empty());
}

int main() {
    testGarbageIsFreed();
    testLiveClosuresSurvive();
    testMarksReset();
    testLongChain();
    testInstanceCyclesFreed();
    testLongInstanceChain();
    testBoundMethodKeepsInstance();
    testMroKeepsSuperclasses();
    testErrorUnwindsScopes();

    if (failures > 0) {
        std::cout << failures << " gc checks failed" << std::endl;
        return 1;
    }
    std::cout << "all gc checks passed" << std::endl;
    return 0;
}
