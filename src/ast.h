#pragma once
#include "lexer.h"
#include "value.h"
#include <memory>
#include <string>
#include <vector>

// two node hierarchies like jlox: expressions produce a Value, statements
// dont. passes over the tree (resolver, evaluator) implement the visitors
// instead of dynamic_cast chains, so a pass that forgets a node type wont compile

class LiteralExpr;
class Identifier;
class BinaryExpr;
class UnaryExpr;
class CallExpr;
class GetExpr;
class ThisExpr;
class SuperExpr;

class LetStatement;
class Assignment;
class SetStatement;
class IfStatement;
class WhileStatement;
class ForStatement;
class FunctionDecl;
class ClassDecl;
class ReturnStatement;
class PrintStatement;
class Block;
class ExpressionStatement;

// returns Value bc the evaluator needs one. the resolver just returns null
// (jlox does the same with Void)
class ExprVisitor {
public:
    virtual ~ExprVisitor() = default;
    virtual Value visitLiteral(LiteralExpr& expr) = 0;
    virtual Value visitIdentifier(Identifier& expr) = 0;
    virtual Value visitBinary(BinaryExpr& expr) = 0;
    virtual Value visitUnary(UnaryExpr& expr) = 0;
    virtual Value visitCall(CallExpr& expr) = 0;
    virtual Value visitGet(GetExpr& expr) = 0;
    virtual Value visitThis(ThisExpr& expr) = 0;
    virtual Value visitSuper(SuperExpr& expr) = 0;
};

class StmtVisitor {
public:
    virtual ~StmtVisitor() = default;
    virtual void visitLet(LetStatement& stmt) = 0;
    virtual void visitAssignment(Assignment& stmt) = 0;
    virtual void visitSet(SetStatement& stmt) = 0;
    virtual void visitIf(IfStatement& stmt) = 0;
    virtual void visitWhile(WhileStatement& stmt) = 0;
    virtual void visitFor(ForStatement& stmt) = 0;
    virtual void visitFunction(FunctionDecl& stmt) = 0;
    virtual void visitClass(ClassDecl& stmt) = 0;
    virtual void visitReturn(ReturnStatement& stmt) = 0;
    virtual void visitPrint(PrintStatement& stmt) = 0;
    virtual void visitBlock(Block& stmt) = 0;
    virtual void visitExpression(ExpressionStatement& stmt) = 0;
};

// every node tracks its line number so errors can say where they happened
class Expr {
public:
    int line;
    explicit Expr(int line) : line(line) {}
    virtual ~Expr() = default;
    virtual Value accept(ExprVisitor& visitor) = 0;
};

class Stmt {
public:
    int line;
    explicit Stmt(int line) : line(line) {}
    virtual ~Stmt() = default;
    virtual void accept(StmtVisitor& visitor) = 0;
};

// expressions

// numbers, strings, bools and null. the parser already built the value
class LiteralExpr : public Expr {
public:
    Value value;
    LiteralExpr(int line, Value value) : Expr(line), value(std::move(value)) {}
    Value accept(ExprVisitor& visitor) override { return visitor.visitLiteral(*this); }
};

class Identifier : public Expr {
public:
    std::string name;
    int depth; // scopes up from the current one, set by the resolver. -1 means global
    Identifier(int line, std::string name) : Expr(line), name(std::move(name)), depth(-1) {}
    Value accept(ExprVisitor& visitor) override { return visitor.visitIdentifier(*this); }
};

// and/or are binary too, the evaluator short circuits them
class BinaryExpr : public Expr {
public:
    std::unique_ptr<Expr> left;
    TokenType op;
    std::unique_ptr<Expr> right;
    BinaryExpr(int line, std::unique_ptr<Expr> left, TokenType op, std::unique_ptr<Expr> right)
        : Expr(line), left(std::move(left)), op(op), right(std::move(right)) {}
    Value accept(ExprVisitor& visitor) override { return visitor.visitBinary(*this); }
};

class UnaryExpr : public Expr {
public:
    TokenType op;
    std::unique_ptr<Expr> operand;
    UnaryExpr(int line, TokenType op, std::unique_ptr<Expr> operand)
        : Expr(line), op(op), operand(std::move(operand)) {}
    Value accept(ExprVisitor& visitor) override { return visitor.visitUnary(*this); }
};

// callee is an expression, not just a name. this lets chained calls
// like makeCounter()() work, bc the first call returns a function
// that the second call invokes
class CallExpr : public Expr {
public:
    std::unique_ptr<Expr> callee;
    std::vector<std::unique_ptr<Expr>> arguments;
    CallExpr(int line, std::unique_ptr<Expr> callee, std::vector<std::unique_ptr<Expr>> arguments)
        : Expr(line), callee(std::move(callee)), arguments(std::move(arguments)) {}
    Value accept(ExprVisitor& visitor) override { return visitor.visitCall(*this); }
};

// obj.name, reads a field or a method bound to obj
class GetExpr : public Expr {
public:
    std::unique_ptr<Expr> object;
    std::string name;
    GetExpr(int line, std::unique_ptr<Expr> object, std::string name)
        : Expr(line), object(std::move(object)), name(std::move(name)) {}
    Value accept(ExprVisitor& visitor) override { return visitor.visitGet(*this); }
};

class ThisExpr : public Expr {
public:
    int depth; // same as Identifier::depth
    explicit ThisExpr(int line) : Expr(line), depth(-1) {}
    Value accept(ExprVisitor& visitor) override { return visitor.visitThis(*this); }
};

// super.method. theres no bare super, it always names a method
class SuperExpr : public Expr {
public:
    std::string method;
    int depth; // how far up the scope holding super is
    SuperExpr(int line, std::string method) : Expr(line), method(std::move(method)), depth(-1) {}
    Value accept(ExprVisitor& visitor) override { return visitor.visitSuper(*this); }
};

// statements

class LetStatement : public Stmt {
public:
    std::string name;
    std::unique_ptr<Expr> initializer;
    LetStatement(int line, std::string name, std::unique_ptr<Expr> initializer)
        : Stmt(line), name(std::move(name)), initializer(std::move(initializer)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitLet(*this); }
};

// assignment is a statement, not an expression (simpler than lox)
class Assignment : public Stmt {
public:
    std::string name;
    std::unique_ptr<Expr> value;
    int depth; // same as Identifier::depth
    Assignment(int line, std::string name, std::unique_ptr<Expr> value)
        : Stmt(line), name(std::move(name)), value(std::move(value)), depth(-1) {}
    void accept(StmtVisitor& visitor) override { visitor.visitAssignment(*this); }
};

// obj.name = value;
class SetStatement : public Stmt {
public:
    std::unique_ptr<Expr> object;
    std::string name;
    std::unique_ptr<Expr> value;
    SetStatement(int line, std::unique_ptr<Expr> object, std::string name, std::unique_ptr<Expr> value)
        : Stmt(line), object(std::move(object)), name(std::move(name)), value(std::move(value)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitSet(*this); }
};

// defined before the statements that hold one so their unique_ptr<Block> sees a complete type
class Block : public Stmt {
public:
    std::vector<std::unique_ptr<Stmt>> statements;
    Block(int line, std::vector<std::unique_ptr<Stmt>> statements)
        : Stmt(line), statements(std::move(statements)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitBlock(*this); }
};

class IfStatement : public Stmt {
public:
    std::unique_ptr<Expr> condition;
    std::unique_ptr<Block> thenBranch;
    std::unique_ptr<Stmt> elseBranch; // a Block (else), another IfStatement (else if), or nullptr
    IfStatement(int line, std::unique_ptr<Expr> condition,
                std::unique_ptr<Block> thenBranch, std::unique_ptr<Stmt> elseBranch)
        : Stmt(line), condition(std::move(condition)),
          thenBranch(std::move(thenBranch)), elseBranch(std::move(elseBranch)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitIf(*this); }
};

class WhileStatement : public Stmt {
public:
    std::unique_ptr<Expr> condition;
    std::unique_ptr<Block> body;
    WhileStatement(int line, std::unique_ptr<Expr> condition, std::unique_ptr<Block> body)
        : Stmt(line), condition(std::move(condition)), body(std::move(body)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitWhile(*this); }
};

class ForStatement : public Stmt {
public:
    std::unique_ptr<Stmt> initializer; // let, assignment, set, expression statement, or nullptr
    std::unique_ptr<Expr> condition;   // nullptr loops forever
    std::unique_ptr<Stmt> increment;   // assignment, set, expression statement, or nullptr
    std::unique_ptr<Block> body;
    ForStatement(int line, std::unique_ptr<Stmt> initializer, std::unique_ptr<Expr> condition,
                 std::unique_ptr<Stmt> increment, std::unique_ptr<Block> body)
        : Stmt(line), initializer(std::move(initializer)), condition(std::move(condition)),
          increment(std::move(increment)), body(std::move(body)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitFor(*this); }
};

class FunctionDecl : public Stmt {
public:
    std::string name;
    std::vector<std::string> params;
    std::unique_ptr<Block> body;
    FunctionDecl(int line, std::string name, std::vector<std::string> params, std::unique_ptr<Block> body)
        : Stmt(line), name(std::move(name)), params(std::move(params)), body(std::move(body)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitFunction(*this); }
};

// methods are plain FunctionDecls. superclasses is empty without a : A, B
class ClassDecl : public Stmt {
public:
    std::string name;
    std::vector<std::unique_ptr<Identifier>> superclasses;
    std::vector<std::unique_ptr<FunctionDecl>> methods;
    ClassDecl(int line, std::string name, std::vector<std::unique_ptr<Identifier>> superclasses,
              std::vector<std::unique_ptr<FunctionDecl>> methods)
        : Stmt(line), name(std::move(name)), superclasses(std::move(superclasses)), methods(std::move(methods)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitClass(*this); }
};

class ReturnStatement : public Stmt {
public:
    std::unique_ptr<Expr> value; // nullptr for bare "return;"
    ReturnStatement(int line, std::unique_ptr<Expr> value) : Stmt(line), value(std::move(value)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitReturn(*this); }
};

// print is a keyword, not a function
class PrintStatement : public Stmt {
public:
    std::unique_ptr<Expr> expression;
    PrintStatement(int line, std::unique_ptr<Expr> expression)
        : Stmt(line), expression(std::move(expression)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitPrint(*this); }
};

class ExpressionStatement : public Stmt {
public:
    std::unique_ptr<Expr> expression;
    ExpressionStatement(int line, std::unique_ptr<Expr> expression)
        : Stmt(line), expression(std::move(expression)) {}
    void accept(StmtVisitor& visitor) override { visitor.visitExpression(*this); }
};
