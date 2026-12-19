#include "parser.h"
#include "error.h"

Parser::Parser(std::vector<Token> tokens) : tokens(std::move(tokens)), current(0) {}

std::vector<std::unique_ptr<Stmt>> Parser::parse() {
    std::vector<std::unique_ptr<Stmt>> statements;
    while (!isAtEnd()) {
        statements.push_back(parseStatement());
    }
    return statements;
}

bool Parser::isAtEnd() const { return peek().type == TokenType::EOF_TOKEN; }
const Token& Parser::peek() const { return tokens[current]; }
Token Parser::advance() { return tokens[current++]; }

bool Parser::match(TokenType type) {
    if (peek().type != type) return false;
    advance();
    return true;
}

Token Parser::expect(TokenType type, const std::string& msg) {
    if (peek().type == type) return advance();
    throw GlyphError(peek().line, msg);
}

// statement parsing functions based on the first token. if its not a statement,
// we fall back to parsing an expression statement

std::unique_ptr<Stmt> Parser::parseStatement() {
    switch (peek().type) {
        case TokenType::LET:    return parseLetStatement();
        case TokenType::IF:     return parseIfStatement();
        case TokenType::WHILE:  return parseWhileStatement();
        case TokenType::FOR:    return parseForStatement();
        case TokenType::FN:     return parseFunctionDecl();
        case TokenType::CLASS:  return parseClassDecl();
        case TokenType::RETURN: return parseReturnStatement();
        case TokenType::PRINT:  return parsePrintStatement();
        case TokenType::LBRACE: return parseBlock();
        default:                return parseAssignmentOrExprStmt();
    }
}

std::unique_ptr<Stmt> Parser::parseLetStatement() {
    int line = advance().line;
    Token name = expect(TokenType::IDENTIFIER, "Expected variable name after 'let'.");
    expect(TokenType::EQUAL, "Expected '=' after variable name.");
    auto initializer = parseExpression();
    expect(TokenType::SEMICOLON, "Expected ';' after variable declaration.");
    return std::make_unique<LetStatement>(line, name.value, std::move(initializer));
}

// else if is handled by recursing into parseIfStatement for the else branch
std::unique_ptr<Stmt> Parser::parseIfStatement() {
    int line = advance().line;
    expect(TokenType::LPAREN, "Expected '(' after 'if'.");
    auto condition = parseExpression();
    expect(TokenType::RPAREN, "Expected ')' after if condition.");
    auto thenBranch = parseBlock();

    std::unique_ptr<Stmt> elseBranch = nullptr;
    if (match(TokenType::ELSE)) {
        if (peek().type == TokenType::IF) {
            elseBranch = parseIfStatement();
        } else {
            elseBranch = parseBlock();
        }
    }
    return std::make_unique<IfStatement>(line, std::move(condition),
               std::move(thenBranch), std::move(elseBranch));
}

std::unique_ptr<Stmt> Parser::parseWhileStatement() {
    int line = advance().line;
    expect(TokenType::LPAREN, "Expected '(' after 'while'.");
    auto condition = parseExpression();
    expect(TokenType::RPAREN, "Expected ')' after while condition.");
    auto body = parseBlock();
    return std::make_unique<WhileStatement>(line, std::move(condition), std::move(body));
}

std::unique_ptr<Stmt> Parser::parseForStatement() {
    int line = advance().line;
    expect(TokenType::LPAREN, "Expected '(' after 'for'.");

    // initializer: let declaration, assignment/expression, or empty
    std::unique_ptr<Stmt> initializer = nullptr;
    if (match(TokenType::SEMICOLON)) {
        // empty
    } else if (peek().type == TokenType::LET) {
        initializer = parseLetStatement();
    } else {
        initializer = parseAssignmentOrExprStmt();
    }

    std::unique_ptr<Expr> condition = nullptr;
    if (peek().type != TokenType::SEMICOLON) {
        condition = parseExpression();
    }
    expect(TokenType::SEMICOLON, "Expected ';' after loop condition.");

    // increment has no trailing semicolon
    std::unique_ptr<Stmt> increment = nullptr;
    if (peek().type != TokenType::RPAREN) {
        increment = parseSimpleStatement();
    }
    expect(TokenType::RPAREN, "Expected ')' after for clauses.");

    auto body = parseBlock();
    return std::make_unique<ForStatement>(line, std::move(initializer), std::move(condition),
               std::move(increment), std::move(body));
}

// also parses methods, theyre declared with fn inside a class body
std::unique_ptr<FunctionDecl> Parser::parseFunctionDecl() {
    int line = expect(TokenType::FN, "Expected 'fn' before method name.").line;
    Token name = expect(TokenType::IDENTIFIER, "Expected function name after 'fn'.");
    expect(TokenType::LPAREN, "Expected '(' after function name.");

    std::vector<std::string> params;
    if (peek().type != TokenType::RPAREN) {
        do {
            Token param = expect(TokenType::IDENTIFIER, "Expected parameter name.");
            params.push_back(param.value);
        } while (match(TokenType::COMMA));
    }
    expect(TokenType::RPAREN, "Expected ')' after parameters.");

    auto body = parseBlock();
    return std::make_unique<FunctionDecl>(line, name.value, std::move(params), std::move(body));
}

// class Name : A, B { fn method() { ... } ... }
std::unique_ptr<Stmt> Parser::parseClassDecl() {
    int line = advance().line;
    Token name = expect(TokenType::IDENTIFIER, "Expected class name after 'class'.");

    std::vector<std::unique_ptr<Identifier>> superclasses;
    if (match(TokenType::COLON)) {
        do {
            Token super = expect(TokenType::IDENTIFIER, "Expected superclass name.");
            superclasses.push_back(std::make_unique<Identifier>(super.line, super.value));
        } while (match(TokenType::COMMA));
    }

    expect(TokenType::LBRACE, "Expected '{' before class body.");
    std::vector<std::unique_ptr<FunctionDecl>> methods;
    while (peek().type != TokenType::RBRACE && !isAtEnd()) {
        methods.push_back(parseFunctionDecl());
    }
    expect(TokenType::RBRACE, "Expected '}' after class body.");
    return std::make_unique<ClassDecl>(line, name.value, std::move(superclasses), std::move(methods));
}

// return outside a function is caught by the resolver, it knows which
// function its in (and whether thats an init)
std::unique_ptr<Stmt> Parser::parseReturnStatement() {
    int line = advance().line;
    std::unique_ptr<Expr> value = nullptr;
    if (peek().type != TokenType::SEMICOLON) {
        value = parseExpression();
    }
    expect(TokenType::SEMICOLON, "Expected ';' after return value.");
    return std::make_unique<ReturnStatement>(line, std::move(value));
}

std::unique_ptr<Stmt> Parser::parsePrintStatement() {
    int line = advance().line;
    expect(TokenType::LPAREN, "Expected '(' after 'print'.");
    auto expr = parseExpression();
    expect(TokenType::RPAREN, "Expected ')' after print expression.");
    expect(TokenType::SEMICOLON, "Expected ';' after print statement.");
    return std::make_unique<PrintStatement>(line, std::move(expr));
}

std::unique_ptr<Block> Parser::parseBlock() {
    int line = expect(TokenType::LBRACE, "Expected '{'.").line;
    std::vector<std::unique_ptr<Stmt>> statements;
    // isAtEnd check prevents infinite loop if closing brace is missing
    while (peek().type != TokenType::RBRACE && !isAtEnd()) {
        statements.push_back(parseStatement());
    }
    expect(TokenType::RBRACE, "Expected '}'.");
    return std::make_unique<Block>(line, std::move(statements));
}

std::unique_ptr<Stmt> Parser::parseAssignmentOrExprStmt() {
    auto stmt = parseSimpleStatement();
    bool isExpr = dynamic_cast<ExpressionStatement*>(stmt.get()) != nullptr;
    expect(TokenType::SEMICOLON, isExpr ? "Expected ';' after expression." : "Expected ';' after assignment.");
    return stmt;
}

// assignment or expression without the semicolon (for loop increments have
// none). parses the left side as an expression first, then if theres an =
// it has to have been a name (assignment) or obj.name (set), same trick as jlox
std::unique_ptr<Stmt> Parser::parseSimpleStatement() {
    int line = peek().line;
    auto expr = parseExpression();

    if (peek().type == TokenType::EQUAL) {
        int equalsLine = advance().line;
        auto value = parseExpression();
        if (auto* id = dynamic_cast<Identifier*>(expr.get())) {
            return std::make_unique<Assignment>(line, id->name, std::move(value));
        }
        if (auto* get = dynamic_cast<GetExpr*>(expr.get())) {
            return std::make_unique<SetStatement>(line, std::move(get->object), get->name, std::move(value));
        }
        throw GlyphError(equalsLine, "Invalid assignment target.");
    }

    return std::make_unique<ExpressionStatement>(line, std::move(expr));
}

// expression parsing (precedence climbing). each method handles one
// level: or > and > equality > comparison > addition > multiplication
// > unary > call > primary

std::unique_ptr<Expr> Parser::parseExpression() { return parseOr(); }

std::unique_ptr<Expr> Parser::parseOr() {
    auto left = parseAnd();
    while (peek().type == TokenType::OR) {
        int line = advance().line;
        auto right = parseAnd();
        left = std::make_unique<BinaryExpr>(line, std::move(left), TokenType::OR, std::move(right));
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseAnd() {
    auto left = parseEquality();
    while (peek().type == TokenType::AND) {
        int line = advance().line;
        auto right = parseEquality();
        left = std::make_unique<BinaryExpr>(line, std::move(left), TokenType::AND, std::move(right));
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseEquality() {
    auto left = parseComparison();
    while (peek().type == TokenType::EQUAL_EQUAL || peek().type == TokenType::BANG_EQUAL) {
        Token op = advance();
        auto right = parseComparison();
        left = std::make_unique<BinaryExpr>(op.line, std::move(left), op.type, std::move(right));
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseComparison() {
    auto left = parseAddition();
    while (peek().type == TokenType::LESS || peek().type == TokenType::LESS_EQUAL ||
           peek().type == TokenType::GREATER || peek().type == TokenType::GREATER_EQUAL) {
        Token op = advance();
        auto right = parseAddition();
        left = std::make_unique<BinaryExpr>(op.line, std::move(left), op.type, std::move(right));
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseAddition() {
    auto left = parseMultiplication();
    while (peek().type == TokenType::PLUS || peek().type == TokenType::MINUS) {
        Token op = advance();
        auto right = parseMultiplication();
        left = std::make_unique<BinaryExpr>(op.line, std::move(left), op.type, std::move(right));
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseMultiplication() {
    auto left = parseUnary();
    while (peek().type == TokenType::STAR || peek().type == TokenType::SLASH ||
           peek().type == TokenType::PERCENT) {
        Token op = advance();
        auto right = parseUnary();
        left = std::make_unique<BinaryExpr>(op.line, std::move(left), op.type, std::move(right));
    }
    return left;
}

std::unique_ptr<Expr> Parser::parseUnary() {
    if (peek().type == TokenType::MINUS || peek().type == TokenType::BANG) {
        Token op = advance();
        auto operand = parseUnary();
        return std::make_unique<UnaryExpr>(op.line, op.type, std::move(operand));
    }
    return parseCall();
}

// calls and property access chain left to right: makeCounter()(), a.b.c(), etc
std::unique_ptr<Expr> Parser::parseCall() {
    auto expr = parsePrimary();
    while (1) {
        if (peek().type == TokenType::LPAREN) {
            int line = advance().line;
            std::vector<std::unique_ptr<Expr>> args;
            if (peek().type != TokenType::RPAREN) {
                do {
                    args.push_back(parseExpression());
                } while (match(TokenType::COMMA));
            }
            expect(TokenType::RPAREN, "Expected ')' after arguments.");
            expr = std::make_unique<CallExpr>(line, std::move(expr), std::move(args));
        } else if (peek().type == TokenType::DOT) {
            int line = advance().line;
            Token name = expect(TokenType::IDENTIFIER, "Expected property name after '.'.");
            expr = std::make_unique<GetExpr>(line, std::move(expr), name.value);
        } else {
            break;
        }
    }
    return expr;
}

std::unique_ptr<Expr> Parser::parsePrimary() {
    Token token = peek();

    switch (token.type) {
        case TokenType::NUMBER:
            advance();
            return std::make_unique<LiteralExpr>(token.line, std::stod(token.value));
        case TokenType::STRING:
            advance();
            return std::make_unique<LiteralExpr>(token.line, token.value);
        case TokenType::TRUE:
            advance();
            return std::make_unique<LiteralExpr>(token.line, true);
        case TokenType::FALSE:
            advance();
            return std::make_unique<LiteralExpr>(token.line, false);
        case TokenType::NULL_LITERAL:
            advance();
            return std::make_unique<LiteralExpr>(token.line, nullptr);
        case TokenType::IDENTIFIER:
            advance();
            return std::make_unique<Identifier>(token.line, token.value);
        case TokenType::THIS:
            advance();
            return std::make_unique<ThisExpr>(token.line);
        case TokenType::SUPER: {
            advance();
            expect(TokenType::DOT, "Expected '.' after 'super'.");
            Token method = expect(TokenType::IDENTIFIER, "Expected superclass method name.");
            return std::make_unique<SuperExpr>(token.line, method.value);
        }
        case TokenType::LPAREN: {
            advance();
            auto expr = parseExpression();
            expect(TokenType::RPAREN, "Expected ')' after expression.");
            return expr;
        }
        default:
            throw GlyphError(token.line, "Unexpected token '" + token.value + "'.");
    }
}
