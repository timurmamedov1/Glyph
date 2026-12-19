#pragma once
#include "ast.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// static pass between the parser and the evaluator (crafting interpreters ch. 11).
// works out which scope every variable use points at and stores how many scopes
// up that is on the node. without it lookups were dynamic, so a closure would
// start seeing a variable declared after it in the same block instead of the
// one it closed over. globals arent tracked, anything not found in a local
// scope gets looked up in globals at runtime (so the repl can redefine them).
// also catches misuse of return, this and super before anything runs
class Resolver : public ExprVisitor, public StmtVisitor {
public:
    Resolver();
    void resolve(const std::vector<std::unique_ptr<Stmt>>& statements);

private:
    enum class FunctionType { NONE, FUNCTION, METHOD, INITIALIZER };
    enum class ClassType { NONE, CLASS, SUBCLASS };

    // one map per local scope, name -> whether its initializer has finished.
    // false means declared but not defined yet, so let a = a; can be caught.
    // these have to line up 1:1 with the environments the evaluator creates:
    // blocks, for loops (initializer scope), calls (param scope), and for
    // methods the this scope plus a super scope in subclasses
    std::vector<std::unordered_map<std::string, bool>> scopes;
    FunctionType currentFunction;
    ClassType currentClass;

    void resolve(Stmt* stmt);
    void resolve(Expr* expr);
    void beginScope();
    void endScope();
    void declare(const std::string& name, int line);
    void define(const std::string& name);
    int resolveLocal(const std::string& name);
    void resolveFunction(FunctionDecl& fn, FunctionType type);

    Value visitLiteral(LiteralExpr& expr) override;
    Value visitIdentifier(Identifier& expr) override;
    Value visitBinary(BinaryExpr& expr) override;
    Value visitUnary(UnaryExpr& expr) override;
    Value visitCall(CallExpr& expr) override;
    Value visitGet(GetExpr& expr) override;
    Value visitThis(ThisExpr& expr) override;
    Value visitSuper(SuperExpr& expr) override;

    void visitLet(LetStatement& stmt) override;
    void visitAssignment(Assignment& stmt) override;
    void visitSet(SetStatement& stmt) override;
    void visitIf(IfStatement& stmt) override;
    void visitWhile(WhileStatement& stmt) override;
    void visitFor(ForStatement& stmt) override;
    void visitFunction(FunctionDecl& stmt) override;
    void visitClass(ClassDecl& stmt) override;
    void visitReturn(ReturnStatement& stmt) override;
    void visitPrint(PrintStatement& stmt) override;
    void visitBlock(Block& stmt) override;
    void visitExpression(ExpressionStatement& stmt) override;
};
