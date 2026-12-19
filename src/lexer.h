#pragma once
#include <string>
#include <vector>

enum class TokenType {
    // literals
    NUMBER, STRING, IDENTIFIER,

    // keywords
    LET, IF, ELSE, WHILE, FOR, FN, RETURN,
    TRUE, FALSE, NULL_LITERAL,
    AND, OR,
    PRINT,
    CLASS, THIS, SUPER,

    // operators
    PLUS, MINUS, STAR, SLASH, PERCENT,
    EQUAL, EQUAL_EQUAL, BANG, BANG_EQUAL,
    LESS, LESS_EQUAL, GREATER, GREATER_EQUAL,

    // delimiters
    LPAREN, RPAREN, LBRACE, RBRACE,
    COMMA, SEMICOLON, DOT, COLON,

    // EOF is a macro in cstdio so we cant just use that
    EOF_TOKEN
};

struct Token {
    TokenType type;
    std::string value; // the raw lexeme
    int line;          // 1-indexed
};

class Lexer {
public:
    // takes in raw source code, call tokenize() to get the token list
    explicit Lexer(const std::string& src);

    // walks through the source and returns all tokens, with an EOF_TOKEN at the end
    std::vector<Token> tokenize();

private:
    std::string source;
    int current;
    int line;
    std::vector<Token> tokens;

    // helpers for moving through the source
    bool isAtEnd() const;
    char peek() const;
    char peekNext() const;
    char advance();
    bool match(char expected);
    void addToken(TokenType type, const std::string& value);

    void scanToken();
    void scanNumber();
    void scanString();
    void scanIdentifier();
};
