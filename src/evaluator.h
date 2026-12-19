#pragma once
#include "ast.h"
#include "heap.h"
#include <string>
#include <unordered_map>
#include <vector>

// tree-walk evaluator. runs statements and evaluates expressions by visiting
// the AST, allocating every scope, class and instance thru the gc heap
class Evaluator : public ExprVisitor, public StmtVisitor {
public:
    Heap heap; // declared first so its built before environment allocates from it
    Environment* environment;
    Environment* globals; // where unresolved (depth -1) variables live
    // gc roots besides environment. savedScopes are the scopes enclosing blocks
    // and calls will swap back to (still live, just not current), tempRoots are
    // objects held in c++ locals that nothing else points at yet
    std::vector<Environment*> savedScopes;
    std::vector<Obj*> tempRoots;

    Evaluator();

    void execute(Stmt& stmt);
    Value evaluate(Expr& expr);

    // pending is whatever an object about to be allocated will point at,
    // which might only be referenced from a c++ local
    void collectGarbage(Obj* pending = nullptr);

private:
    struct ScopeGuard;
    struct TempRoots;

    Environment* scopeAt(int depth);

    Environment* newEnvironment(Environment* parent);
    Instance* newInstance(ClassObj* klass);
    ClassObj* newClass(const std::string& name, const std::vector<ClassObj*>& ancestors,
                       std::unordered_map<std::string, Function> methods);

    Value callFunction(const Function& fn, const std::vector<Value>& args);
    Value instantiate(ClassObj* klass, const std::vector<Value>& args);
    Function bind(const Function& method, Instance* instance);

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
