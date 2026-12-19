#pragma once
#include "ast.h"
#include "lexer.h"
#include <memory>
#include <string>
#include <vector>

// recursive descent parser. each precedence level is its own method,
// calling down to the next tighter level. statements dispatch by
// looking at the current token type
class Parser {
public:
    explicit Parser(std::vector<Token> tokens);

    // entry point. parses tokens into a list of statements
    std::vector<std::unique_ptr<Stmt>> parse();

private:
    std::vector<Token> tokens;
    int current;

    bool isAtEnd() const;
    const Token& peek() const;
    Token advance();
    bool match(TokenType type);
    Token expect(TokenType type, const std::string& msg);

    std::unique_ptr<Stmt> parseStatement();
    std::unique_ptr<Stmt> parseLetStatement();
    std::unique_ptr<Stmt> parseIfStatement();
    std::unique_ptr<Stmt> parseWhileStatement();
    std::unique_ptr<Stmt> parseForStatement();
    std::unique_ptr<FunctionDecl> parseFunctionDecl();
    std::unique_ptr<Stmt> parseClassDecl();
    std::unique_ptr<Stmt> parseReturnStatement();
    std::unique_ptr<Stmt> parsePrintStatement();
    std::unique_ptr<Block> parseBlock();
    std::unique_ptr<Stmt> parseAssignmentOrExprStmt();
    std::unique_ptr<Stmt> parseSimpleStatement();

    std::unique_ptr<Expr> parseExpression();
    std::unique_ptr<Expr> parseOr();
    std::unique_ptr<Expr> parseAnd();
    std::unique_ptr<Expr> parseEquality();
    std::unique_ptr<Expr> parseComparison();
    std::unique_ptr<Expr> parseAddition();
    std::unique_ptr<Expr> parseMultiplication();
    std::unique_ptr<Expr> parseUnary();
    std::unique_ptr<Expr> parseCall();
    std::unique_ptr<Expr> parsePrimary();
};
