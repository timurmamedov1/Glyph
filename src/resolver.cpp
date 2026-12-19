#include "resolver.h"
#include "error.h"

Resolver::Resolver() : currentFunction(FunctionType::NONE), currentClass(ClassType::NONE) {}

void Resolver::resolve(const std::vector<std::unique_ptr<Stmt>>& statements) {
    for (auto& stmt : statements) resolve(stmt.get());
}

// null children (else branch, for clauses, bare return) are skipped here
void Resolver::resolve(Stmt* stmt) {
    if (stmt) stmt->accept(*this);
}

void Resolver::resolve(Expr* expr) {
    if (expr) expr->accept(*this);
}

void Resolver::beginScope() { scopes.emplace_back(); }
void Resolver::endScope() { scopes.pop_back(); }

void Resolver::declare(const std::string& name, int line) {
    if (scopes.empty()) return;
    auto& scope = scopes.back();
    if (scope.count(name))
        throw GlyphError(line, "Variable '" + name + "' is already declared in this scope.");
    scope[name] = false;
}

void Resolver::define(const std::string& name) {
    if (scopes.empty()) return;
    scopes.back()[name] = true;
}

// innermost scope first. not found means its a global, depth stays -1
int Resolver::resolveLocal(const std::string& name) {
    for (int i = (int)scopes.size() - 1; i >= 0; i--) {
        if (scopes[i].count(name)) return (int)scopes.size() - 1 - i;
    }
    return -1;
}

void Resolver::resolveFunction(FunctionDecl& fn, FunctionType type) {
    FunctionType enclosing = currentFunction;
    currentFunction = type;
    beginScope();
    for (auto& param : fn.params) {
        declare(param, fn.line);
        define(param);
    }
    // the body is a Block so it gets its own scope on top of the params,
    // same as the evaluator (call env, then the block env)
    resolve(fn.body.get());
    endScope();
    currentFunction = enclosing;
}

// expressions. nothing here produces a value, see ExprVisitor

Value Resolver::visitLiteral(LiteralExpr&) { return nullptr; }

Value Resolver::visitIdentifier(Identifier& expr) {
    if (!scopes.empty()) {
        auto it = scopes.back().find(expr.name);
        if (it != scopes.back().end() && !it->second)
            throw GlyphError(expr.line, "Cannot read local variable in its own initializer.");
    }
    expr.depth = resolveLocal(expr.name);
    return nullptr;
}

Value Resolver::visitBinary(BinaryExpr& expr) {
    resolve(expr.left.get());
    resolve(expr.right.get());
    return nullptr;
}

Value Resolver::visitUnary(UnaryExpr& expr) {
    resolve(expr.operand.get());
    return nullptr;
}

Value Resolver::visitCall(CallExpr& expr) {
    resolve(expr.callee.get());
    for (auto& arg : expr.arguments) resolve(arg.get());
    return nullptr;
}

// property names are looked up at runtime, only the object gets resolved
Value Resolver::visitGet(GetExpr& expr) {
    resolve(expr.object.get());
    return nullptr;
}

Value Resolver::visitThis(ThisExpr& expr) {
    if (currentClass == ClassType::NONE)
        throw GlyphError(expr.line, "Cannot use 'this' outside of a class.");
    expr.depth = resolveLocal("this");
    return nullptr;
}

Value Resolver::visitSuper(SuperExpr& expr) {
    if (currentClass == ClassType::NONE)
        throw GlyphError(expr.line, "Cannot use 'super' outside of a class.");
    if (currentClass != ClassType::SUBCLASS)
        throw GlyphError(expr.line, "Cannot use 'super' in a class with no superclass.");
    expr.depth = resolveLocal("super");
    return nullptr;
}

// statements

void Resolver::visitLet(LetStatement& stmt) {
    // declare and define are split so the initializer cant see the new variable
    declare(stmt.name, stmt.line);
    resolve(stmt.initializer.get());
    define(stmt.name);
}

void Resolver::visitAssignment(Assignment& stmt) {
    resolve(stmt.value.get());
    stmt.depth = resolveLocal(stmt.name);
}

void Resolver::visitSet(SetStatement& stmt) {
    resolve(stmt.object.get());
    resolve(stmt.value.get());
}

void Resolver::visitIf(IfStatement& stmt) {
    resolve(stmt.condition.get());
    resolve(stmt.thenBranch.get());
    resolve(stmt.elseBranch.get());
}

void Resolver::visitWhile(WhileStatement& stmt) {
    resolve(stmt.condition.get());
    resolve(stmt.body.get());
}

void Resolver::visitFor(ForStatement& stmt) {
    beginScope();
    resolve(stmt.initializer.get());
    resolve(stmt.condition.get());
    resolve(stmt.increment.get());
    resolve(stmt.body.get());
    endScope();
}

// the name was already declared by the block hoisting below (or its a
// global), so only the params and body need resolving here
void Resolver::visitFunction(FunctionDecl& stmt) {
    resolveFunction(stmt, FunctionType::FUNCTION);
}

// methods get a scope with this in it, and subclass methods another one
// outside that with super. the evaluator builds the same two envs: super
// when the class is declared, this when a method gets bound
void Resolver::visitClass(ClassDecl& stmt) {
    ClassType enclosing = currentClass;
    currentClass = ClassType::CLASS;

    for (auto& superclass : stmt.superclasses) {
        if (superclass->name == stmt.name)
            throw GlyphError(superclass->line, "A class cannot inherit from itself.");
        resolve(superclass.get());
    }
    if (!stmt.superclasses.empty()) {
        currentClass = ClassType::SUBCLASS;
        beginScope();
        scopes.back()["super"] = true;
    }

    beginScope();
    scopes.back()["this"] = true;
    for (auto& method : stmt.methods) {
        resolveFunction(*method, method->name == "init" ? FunctionType::INITIALIZER : FunctionType::METHOD);
    }
    endScope();

    if (!stmt.superclasses.empty()) endScope();
    currentClass = enclosing;
}

void Resolver::visitReturn(ReturnStatement& stmt) {
    if (currentFunction == FunctionType::NONE)
        throw GlyphError(stmt.line, "Cannot use 'return' outside of a function.");
    // init always returns this, a bare return; is fine but a value isnt
    if (stmt.value && currentFunction == FunctionType::INITIALIZER)
        throw GlyphError(stmt.line, "Cannot return a value from an initializer.");
    resolve(stmt.value.get());
}

void Resolver::visitPrint(PrintStatement& stmt) {
    resolve(stmt.expression.get());
}

void Resolver::visitBlock(Block& stmt) {
    beginScope();
    // fn and class names are visible thru the whole block (like python), so
    // local functions can call each other in any order. theres no forward
    // declaration syntax, so without this mutual recursion was impossible.
    // lets arent hoisted. using a name before its declaration has run is
    // still a runtime error, its just not defined in the env yet
    for (auto& inner : stmt.statements) {
        if (auto* fn = dynamic_cast<FunctionDecl*>(inner.get())) {
            declare(fn->name, fn->line);
            define(fn->name);
        } else if (auto* klass = dynamic_cast<ClassDecl*>(inner.get())) {
            declare(klass->name, klass->line);
            define(klass->name);
        }
    }
    for (auto& inner : stmt.statements) resolve(inner.get());
    endScope();
}

void Resolver::visitExpression(ExpressionStatement& stmt) {
    resolve(stmt.expression.get());
}
