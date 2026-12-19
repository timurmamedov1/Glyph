#pragma once
#include <cstddef>
#include <string>
#include <variant>

// values only hold pointers to these, so forward declarations are enough
class FunctionDecl;
class Environment;
class ClassObj;
class Instance;

// a function value: its declaration plus the scope it closed over. copied
// around by value, the Heap owns the closure
struct Function {
    FunctionDecl* decl;   // non-owning, the AST must outlive execution
    Environment* closure; // non-owning, the Heap owns every environment
    bool isInitializer;   // init() always hands back this
};

// the runtime value type. classes and instances are gc objects with shared
// identity, so values just point at them
using Value = std::variant<double, bool, std::string, std::nullptr_t, Function, ClassObj*, Instance*>;

// converts a value to its string representation for print and error messages
std::string valueToString(const Value& v);

// glyph truthiness: false, null, 0, and "" are falsy. everything else is truthy
bool isTruthy(const Value& v);

std::string valueTypeName(const Value& v);

// different types are never equal, functions are never equal, classes and
// instances are equal only to themselves
bool valuesEqual(const Value& a, const Value& b);
