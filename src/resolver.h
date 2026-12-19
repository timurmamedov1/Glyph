#pragma once
#include "parser.h"
#include "error.h"
#include <unordered_map>
#include <vector>
#include <string>

// static pass between the parser and the evaluator (crafting interpreters ch. 11).
// works out which scope every variable use points at and stores how many scopes
// up that is on the node. without it lookups were dynamic, so a closure would
// start seeing a variable declared after it in the same block instead of the
// one it closed over. globals arent tracked, anything not found in a local
// scope gets looked up in globals at runtime (so the repl can redefine them)
class Resolver {
public:
    void resolve(const std::vector<std::unique_ptr<ASTNode>>& statements) {
        for (auto& stmt : statements) resolve(stmt.get());
    }

private:
    // one map per local scope, name -> whether its initializer has finished.
    // false means declared but not defined yet, so let a = a; can be caught.
    // these have to line up 1:1 with the environments the evaluator creates:
    // blocks, for loops (initializer scope), and calls (param scope)
    std::vector<std::unordered_map<std::string, bool>> scopes;

    void beginScope() { scopes.emplace_back(); }
    void endScope() { scopes.pop_back(); }

    void declare(const std::string& name, int line) {
        if (scopes.empty()) return;
        auto& scope = scopes.back();
        if (scope.count(name))
            throw GlyphError(line, "Variable '" + name + "' is already declared in this scope.");
        scope[name] = false;
    }

    void define(const std::string& name) {
        if (scopes.empty()) return;
        scopes.back()[name] = true;
    }

    // innermost scope first. not found means its a global, depth stays -1
    int resolveLocal(const std::string& name) {
        for (int i = (int)scopes.size() - 1; i >= 0; i--) {
            if (scopes[i].count(name)) return (int)scopes.size() - 1 - i;
        }
        return -1;
    }

    void resolve(ASTNode* node) {
        if (!node) return;

        if (auto* id = dynamic_cast<Identifier*>(node)) {
            if (!scopes.empty()) {
                auto it = scopes.back().find(id->name);
                if (it != scopes.back().end() && !it->second)
                    throw GlyphError(id->line, "Cannot read local variable in its own initializer.");
            }
            id->depth = resolveLocal(id->name);
            return;
        }
        if (auto* assign = dynamic_cast<Assignment*>(node)) {
            resolve(assign->value.get());
            assign->depth = resolveLocal(assign->name);
            return;
        }
        if (auto* let = dynamic_cast<LetStatement*>(node)) {
            // declare and define are split so the initializer cant see the new variable
            declare(let->name, let->line);
            resolve(let->initializer.get());
            define(let->name);
            return;
        }
        if (auto* fnDecl = dynamic_cast<FunctionDecl*>(node)) {
            // the name was already declared by the block hoisting below (or its
            // a global), so only the params and body need resolving here
            beginScope();
            for (auto& param : fnDecl->params) {
                declare(param, fnDecl->line);
                define(param);
            }
            // the body is a Block so it gets its own scope on top of the params,
            // same as the evaluator (call env, then the block env)
            resolve(fnDecl->body.get());
            endScope();
            return;
        }
        if (auto* block = dynamic_cast<Block*>(node)) {
            beginScope();
            // fn names are visible thru the whole block (like python), so local
            // functions can call each other in any order. theres no forward
            // declaration syntax, so without this mutual recursion was impossible.
            // lets arent hoisted. calling a fn before its declaration has run is
            // still a runtime error, its name just isnt defined in the env yet
            for (auto& stmt : block->statements) {
                if (auto* fnDecl = dynamic_cast<FunctionDecl*>(stmt.get())) {
                    declare(fnDecl->name, fnDecl->line);
                    define(fnDecl->name);
                }
            }
            for (auto& stmt : block->statements) resolve(stmt.get());
            endScope();
            return;
        }
        if (auto* forStmt = dynamic_cast<ForStatement*>(node)) {
            beginScope();
            resolve(forStmt->initializer.get());
            resolve(forStmt->condition.get());
            resolve(forStmt->increment.get());
            resolve(forStmt->body.get());
            endScope();
            return;
        }
        if (auto* bin = dynamic_cast<BinaryExpr*>(node)) {
            resolve(bin->left.get());
            resolve(bin->right.get());
            return;
        }
        if (auto* unary = dynamic_cast<UnaryExpr*>(node)) {
            resolve(unary->operand.get());
            return;
        }
        if (auto* call = dynamic_cast<CallExpr*>(node)) {
            resolve(call->callee.get());
            for (auto& arg : call->arguments) resolve(arg.get());
            return;
        }
        if (auto* ifStmt = dynamic_cast<IfStatement*>(node)) {
            resolve(ifStmt->condition.get());
            resolve(ifStmt->thenBranch.get());
            resolve(ifStmt->elseBranch.get());
            return;
        }
        if (auto* whileStmt = dynamic_cast<WhileStatement*>(node)) {
            resolve(whileStmt->condition.get());
            resolve(whileStmt->body.get());
            return;
        }
        if (auto* ret = dynamic_cast<ReturnStatement*>(node)) {
            resolve(ret->value.get());
            return;
        }
        if (auto* p = dynamic_cast<PrintStatement*>(node)) {
            resolve(p->expression.get());
            return;
        }
        if (auto* expr = dynamic_cast<ExpressionStatement*>(node)) {
            resolve(expr->expression.get());
            return;
        }
        // literals have nothing to resolve
    }
};
