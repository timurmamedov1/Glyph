#include "evaluator.h"
#include "error.h"
#include <algorithm>
#include <cmath>
#include <iostream>

namespace {

// thrown by return statements, caught by calls. not an error, just a
// control flow mechanism to unwind the stack (same as jlox)
class ReturnValue : public std::exception {
public:
    Value value;
    explicit ReturnValue(Value v) : value(std::move(v)) {}
};

// python's C3 linearization: a class comes before its superclasses, and
// superclasses keep the order theyre listed in. returns the mro minus the
// class itself. some hierarchies cant satisfy both (class C : A, B where B
// already extends A), python rejects those too
std::vector<ClassObj*> linearize(const std::string& name, const std::vector<ClassObj*>& superclasses, int line) {
    std::vector<std::vector<ClassObj*>> lists;
    for (auto* superclass : superclasses) lists.push_back(superclass->mro);
    lists.push_back(superclasses);

    std::vector<ClassObj*> order;
    while (1) {
        lists.erase(std::remove_if(lists.begin(), lists.end(),
            [](const std::vector<ClassObj*>& list) { return list.empty(); }), lists.end());
        if (lists.empty()) return order;

        // the first head that doesnt have to come after something in another list
        ClassObj* next = nullptr;
        for (auto& list : lists) {
            bool blocked = std::any_of(lists.begin(), lists.end(), [&](const std::vector<ClassObj*>& other) {
                return std::find(other.begin() + 1, other.end(), list.front()) != other.end();
            });
            if (!blocked) {
                next = list.front();
                break;
            }
        }
        if (!next)
            throw GlyphError(line, "Cannot create a consistent method resolution order for class '" + name + "'.");

        order.push_back(next);
        for (auto& list : lists) {
            if (list.front() == next) list.erase(list.begin());
        }
    }
}

} // namespace

// swaps in a new current scope and swaps the old one back when it goes
// out of scope. RAII so a ReturnValue or GlyphError unwinding thru here
// still restores it, otherwise a runtime error left the repl stuck in
// whatever inner scope it was thrown from
struct Evaluator::ScopeGuard {
    Evaluator& ev;

    ScopeGuard(Evaluator& ev, Environment* env) : ev(ev) {
        ev.savedScopes.push_back(ev.environment);
        ev.environment = env;
    }
    ~ScopeGuard() {
        ev.environment = ev.savedScopes.back();
        ev.savedScopes.pop_back();
    }
};

// keeps objects that only live in c++ locals alive across evaluate() calls.
// everything added thru one gets popped when it goes out of scope
struct Evaluator::TempRoots {
    Evaluator& ev;
    size_t base;

    explicit TempRoots(Evaluator& ev) : ev(ev), base(ev.tempRoots.size()) {}
    ~TempRoots() { ev.tempRoots.resize(base); }

    void add(Obj* obj) { ev.tempRoots.push_back(obj); }
    void add(const Value& v) { add(objOf(v)); }
};

Evaluator::Evaluator() : environment(heap.allocate<Environment>(nullptr)), globals(environment) {}

void Evaluator::execute(Stmt& stmt) { stmt.accept(*this); }
Value Evaluator::evaluate(Expr& expr) { return expr.accept(*this); }

void Evaluator::collectGarbage(Obj* pending) {
    heap.mark(globals);
    heap.mark(environment);
    for (auto* env : savedScopes) heap.mark(env);
    for (auto* obj : tempRoots) heap.mark(obj);
    heap.mark(pending);
    heap.collect();
}

Environment* Evaluator::scopeAt(int depth) {
    return depth < 0 ? globals : environment->ancestor(depth);
}

// every gc object gets allocated thru one of these and its the only place
// the gc runs. so anything held in a c++ local across a call to evaluate()
// has to be reachable from a root, or it can get freed out from under us

Environment* Evaluator::newEnvironment(Environment* parent) {
    if (heap.shouldCollect()) collectGarbage(parent);
    return heap.allocate<Environment>(parent);
}

Instance* Evaluator::newInstance(ClassObj* klass) {
    if (heap.shouldCollect()) collectGarbage(klass);
    return heap.allocate<Instance>(klass);
}

// callers root the superclasses (which keep every ancestor alive) and the methods closures
ClassObj* Evaluator::newClass(const std::string& name, const std::vector<ClassObj*>& ancestors,
                              std::unordered_map<std::string, Function> methods) {
    if (heap.shouldCollect()) collectGarbage();
    return heap.allocate<ClassObj>(name, ancestors, std::move(methods));
}

// binds args to params in a new scope that chains off the closure (not the
// current scope), then runs the body. the caller has already checked arity
Value Evaluator::callFunction(const Function& fn, const std::vector<Value>& args) {
    Environment* callEnv = newEnvironment(fn.closure);
    for (size_t i = 0; i < args.size(); i++) {
        callEnv->define(fn.decl->params[i], args[i]);
    }

    Value result = nullptr;
    {
        ScopeGuard scope(*this, callEnv);
        try {
            execute(*fn.decl->body);
        } catch (ReturnValue& ret) {
            result = std::move(ret.value);
        }
    }
    // init hands back this no matter how it returned. its closure is the
    // env bind() made, so this is right there
    if (fn.isInitializer) return fn.closure->get("this", fn.decl->line);
    return result;
}

// calling a class makes an instance and runs init on it, if theres one anywhere up the chain
Value Evaluator::instantiate(ClassObj* klass, const std::vector<Value>& args) {
    Instance* instance = newInstance(klass);
    if (const Function* init = klass->findMethod("init")) {
        TempRoots roots(*this);
        roots.add(instance);
        callFunction(bind(*init, instance), args);
    }
    return instance;
}

// a method pulled off an instance remembers it. same trick as jlox: a new
// env holding this, between the method and the scope it closed over
Function Evaluator::bind(const Function& method, Instance* instance) {
    Environment* env = newEnvironment(method.closure);
    env->define("this", instance);
    return Function{method.decl, env, method.isInitializer};
}

// expressions

Value Evaluator::visitLiteral(LiteralExpr& expr) {
    return expr.value;
}

// variable lookup, in the scope the resolver picked
Value Evaluator::visitIdentifier(Identifier& expr) {
    return scopeAt(expr.depth)->get(expr.name, expr.line);
}

Value Evaluator::visitBinary(BinaryExpr& expr) {
    // and/or short circuit, so we evaluate the right side only if needed.
    // they return the determining value, not a bool (python/js semantics)
    if (expr.op == TokenType::AND) {
        Value left = evaluate(*expr.left);
        if (!isTruthy(left)) return left;
        return evaluate(*expr.right);
    }
    if (expr.op == TokenType::OR) {
        Value left = evaluate(*expr.left);
        if (isTruthy(left)) return left;
        return evaluate(*expr.right);
    }

    Value left = evaluate(*expr.left);
    // the right side can trigger a gc, and left might not be referenced
    // anywhere else. asan cant catch this one bc == only compares pointers,
    // but a freed left can get its address reused by the right side, and
    // then P() == P() was true
    TempRoots roots(*this);
    roots.add(left);
    Value right = evaluate(*expr.right);

    switch (expr.op) {
        // arithmetic (both must be numbers)
        case TokenType::MINUS:
        case TokenType::STAR:
        case TokenType::SLASH:
        case TokenType::PERCENT: {
            auto* l = std::get_if<double>(&left);
            auto* r = std::get_if<double>(&right);
            if (!l || !r)
                throw GlyphError(expr.line, "Operands must be numbers.");
            if (expr.op == TokenType::MINUS) return *l - *r;
            if (expr.op == TokenType::STAR) return *l * *r;
            if (expr.op == TokenType::SLASH) {
                if (*r == 0) throw GlyphError(expr.line, "Division by zero.");
                return *l / *r;
            }
            // percent
            if (*r == 0) throw GlyphError(expr.line, "Modulo by zero.");
            return std::fmod(*l, *r);
        }

        // plus is overloaded: numbers add, strings concatenate
        case TokenType::PLUS: {
            auto* ln = std::get_if<double>(&left);
            auto* rn = std::get_if<double>(&right);
            if (ln && rn) return *ln + *rn;
            auto* ls = std::get_if<std::string>(&left);
            auto* rs = std::get_if<std::string>(&right);
            if (ls && rs) return *ls + *rs;
            throw GlyphError(expr.line, "Operands must be two numbers or two strings.");
        }

        // comparison (both must be numbers)
        case TokenType::LESS:
        case TokenType::LESS_EQUAL:
        case TokenType::GREATER:
        case TokenType::GREATER_EQUAL: {
            auto* l = std::get_if<double>(&left);
            auto* r = std::get_if<double>(&right);
            if (!l || !r)
                throw GlyphError(expr.line, "Operands must be numbers.");
            if (expr.op == TokenType::LESS) return *l < *r;
            if (expr.op == TokenType::LESS_EQUAL) return *l <= *r;
            if (expr.op == TokenType::GREATER) return *l > *r;
            return *l >= *r;
        }

        case TokenType::EQUAL_EQUAL: return valuesEqual(left, right);
        case TokenType::BANG_EQUAL: return !valuesEqual(left, right);

        default:
            throw GlyphError(expr.line, "Unknown binary operator.");
    }
}

Value Evaluator::visitUnary(UnaryExpr& expr) {
    Value operand = evaluate(*expr.operand);
    if (expr.op == TokenType::MINUS) {
        auto* n = std::get_if<double>(&operand);
        if (!n) throw GlyphError(expr.line, "Operand must be a number.");
        return -(*n);
    }
    if (expr.op == TokenType::BANG) {
        return !isTruthy(operand);
    }
    throw GlyphError(expr.line, "Unknown unary operator.");
}

// the callee can be any expression. its checked before the args run, so a
// bad call fails without running them
Value Evaluator::visitCall(CallExpr& expr) {
    Value callee = evaluate(*expr.callee);

    size_t arity;
    if (auto* fn = std::get_if<Function>(&callee)) {
        arity = fn->decl->params.size();
    } else if (auto* klass = std::get_if<ClassObj*>(&callee)) {
        const Function* init = (*klass)->findMethod("init");
        arity = init ? init->decl->params.size() : 0;
    } else {
        throw GlyphError(expr.line, "Can only call functions and classes.");
    }
    if (expr.arguments.size() != arity)
        throw GlyphError(expr.line, "Expected " + std::to_string(arity)
            + " arguments but got " + std::to_string(expr.arguments.size()) + ".");

    // the callee and the args evaluated so far only live in c++ locals while
    // the next arg runs, and that can allocate
    TempRoots roots(*this);
    roots.add(callee);
    std::vector<Value> args;
    for (auto& arg : expr.arguments) {
        args.push_back(evaluate(*arg));
        roots.add(args.back());
    }

    if (auto* fn = std::get_if<Function>(&callee)) return callFunction(*fn, args);
    return instantiate(std::get<ClassObj*>(callee), args);
}

// fields shadow methods. a method comes back bound to the instance
Value Evaluator::visitGet(GetExpr& expr) {
    Value object = evaluate(*expr.object);
    auto* instance = std::get_if<Instance*>(&object);
    if (!instance) throw GlyphError(expr.line, "Only instances have properties.");

    auto it = (*instance)->fields.find(expr.name);
    if (it != (*instance)->fields.end()) return it->second;

    if (const Function* method = (*instance)->klass->findMethod(expr.name)) {
        // bind allocates, and Point(1, 2).sum has nothing else holding the instance
        TempRoots roots(*this);
        roots.add(*instance);
        return bind(*method, *instance);
    }
    throw GlyphError(expr.line, "Undefined property '" + expr.name + "'.");
}

Value Evaluator::visitThis(ThisExpr& expr) {
    return scopeAt(expr.depth)->get("this", expr.line);
}

// python style: searches the instances mro starting right after the class
// the method was declared in. with single inheritance thats just the
// superclass chain, in a diamond it makes each init run exactly once
Value Evaluator::visitSuper(SuperExpr& expr) {
    auto* declaring = std::get<ClassObj*>(scopeAt(expr.depth)->get("super", expr.line));
    // the this scope is always right inside the super scope
    auto* instance = std::get<Instance*>(environment->ancestor(expr.depth - 1)->get("this", expr.line));

    const auto& mro = instance->klass->mro;
    auto it = std::find(mro.begin(), mro.end(), declaring);
    if (it != mro.end()) ++it;
    for (; it != mro.end(); ++it) {
        auto method = (*it)->methods.find(expr.method);
        if (method != (*it)->methods.end()) return bind(method->second, instance);
    }
    throw GlyphError(expr.line, "Undefined property '" + expr.method + "'.");
}

// statements

void Evaluator::visitLet(LetStatement& stmt) {
    environment->define(stmt.name, evaluate(*stmt.initializer));
}

// same scope picking as lookup
void Evaluator::visitAssignment(Assignment& stmt) {
    Value value = evaluate(*stmt.value);
    scopeAt(stmt.depth)->set(stmt.name, value, stmt.line);
}

void Evaluator::visitSet(SetStatement& stmt) {
    Value object = evaluate(*stmt.object);
    auto* instance = std::get_if<Instance*>(&object);
    if (!instance) throw GlyphError(stmt.line, "Only instances have fields.");

    TempRoots roots(*this);
    roots.add(*instance);
    Value value = evaluate(*stmt.value);
    (*instance)->fields[stmt.name] = value;
}

void Evaluator::visitIf(IfStatement& stmt) {
    if (isTruthy(evaluate(*stmt.condition))) {
        execute(*stmt.thenBranch);
    } else if (stmt.elseBranch) {
        execute(*stmt.elseBranch);
    }
}

void Evaluator::visitWhile(WhileStatement& stmt) {
    while (isTruthy(evaluate(*stmt.condition))) {
        execute(*stmt.body);
    }
}

// gets its own scope so the initializer variable is local to the loop
void Evaluator::visitFor(ForStatement& stmt) {
    ScopeGuard scope(*this, newEnvironment(environment));

    if (stmt.initializer) execute(*stmt.initializer);
    while (1) {
        if (stmt.condition && !isTruthy(evaluate(*stmt.condition))) break;
        execute(*stmt.body);
        if (stmt.increment) execute(*stmt.increment);
    }
}

// captures the current environment for closures
void Evaluator::visitFunction(FunctionDecl& stmt) {
    environment->define(stmt.name, Function{&stmt, environment, false});
}

void Evaluator::visitClass(ClassDecl& stmt) {
    TempRoots roots(*this);
    std::vector<ClassObj*> superclasses;
    for (auto& name : stmt.superclasses) {
        Value value = evaluate(*name);
        auto* klass = std::get_if<ClassObj*>(&value);
        if (!klass) throw GlyphError(name->line, "Superclass must be a class.");
        if (std::find(superclasses.begin(), superclasses.end(), *klass) != superclasses.end())
            throw GlyphError(name->line, "Duplicate superclass '" + name->name + "'.");
        superclasses.push_back(*klass);
        roots.add(*klass);
    }
    std::vector<ClassObj*> ancestors = linearize(stmt.name, superclasses, stmt.line);

    // subclass methods close over an extra scope holding super, matching the
    // one the resolver adds. super needs the class the method was declared
    // in, so it gets filled in once the class exists
    Environment* methodScope = environment;
    if (!superclasses.empty()) {
        methodScope = newEnvironment(environment);
        roots.add(methodScope);
    }

    std::unordered_map<std::string, Function> methods;
    for (auto& method : stmt.methods) {
        methods[method->name] = Function{method.get(), methodScope, method->name == "init"};
    }
    ClassObj* klass = newClass(stmt.name, ancestors, std::move(methods));
    if (methodScope != environment) methodScope->define("super", klass);
    environment->define(stmt.name, klass);
}

void Evaluator::visitReturn(ReturnStatement& stmt) {
    Value value = nullptr;
    if (stmt.value) value = evaluate(*stmt.value);
    throw ReturnValue(std::move(value));
}

void Evaluator::visitPrint(PrintStatement& stmt) {
    std::cout << valueToString(evaluate(*stmt.expression)) << std::endl;
}

void Evaluator::visitBlock(Block& stmt) {
    ScopeGuard scope(*this, newEnvironment(environment));
    for (auto& inner : stmt.statements) {
        execute(*inner);
    }
}

void Evaluator::visitExpression(ExpressionStatement& stmt) {
    evaluate(*stmt.expression);
}
