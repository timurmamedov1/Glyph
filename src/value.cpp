#include "value.h"
#include "ast.h"
#include "heap.h"
#include <cmath>
#include <sstream>

std::string valueToString(const Value& v) {
    // integers display without decimal points (10 not 10.000000)
    if (auto* n = std::get_if<double>(&v)) {
        if (*n == std::floor(*n) && std::isfinite(*n)) {
            return std::to_string((long long)*n);
        }
        // ostringstream avoids the trailing zeros that std::to_string adds
        std::ostringstream oss;
        oss << *n;
        return oss.str();
    }
    if (auto* b = std::get_if<bool>(&v)) return *b ? "true" : "false";
    if (auto* s = std::get_if<std::string>(&v)) return *s;
    if (std::holds_alternative<std::nullptr_t>(v)) return "null";
    if (auto* f = std::get_if<Function>(&v)) return "<fn " + f->decl->name + ">";
    if (auto* c = std::get_if<ClassObj*>(&v)) return "<class " + (*c)->name + ">";
    if (auto* i = std::get_if<Instance*>(&v)) return "<" + (*i)->klass->name + " instance>";
    return "unknown";
}

bool isTruthy(const Value& v) {
    if (auto* b = std::get_if<bool>(&v)) return *b;
    if (std::holds_alternative<std::nullptr_t>(v)) return false;
    if (auto* n = std::get_if<double>(&v)) return *n != 0.0;
    if (auto* s = std::get_if<std::string>(&v)) return !s->empty();
    return true;
}

std::string valueTypeName(const Value& v) {
    if (std::holds_alternative<double>(v)) return "number";
    if (std::holds_alternative<bool>(v)) return "bool";
    if (std::holds_alternative<std::string>(v)) return "string";
    if (std::holds_alternative<std::nullptr_t>(v)) return "null";
    if (std::holds_alternative<Function>(v)) return "function";
    if (std::holds_alternative<ClassObj*>(v)) return "class";
    if (std::holds_alternative<Instance*>(v)) return "instance";
    return "unknown";
}

// manual equality bc variant == needs every alternative to have one, and
// Function doesnt
bool valuesEqual(const Value& a, const Value& b) {
    if (a.index() != b.index()) return false;
    if (auto* l = std::get_if<double>(&a)) return *l == std::get<double>(b);
    if (auto* l = std::get_if<bool>(&a)) return *l == std::get<bool>(b);
    if (auto* l = std::get_if<std::string>(&a)) return *l == std::get<std::string>(b);
    if (std::holds_alternative<std::nullptr_t>(a)) return true; // null == null
    if (auto* l = std::get_if<ClassObj*>(&a)) return *l == std::get<ClassObj*>(b);
    if (auto* l = std::get_if<Instance*>(&a)) return *l == std::get<Instance*>(b);
    return false; // functions are never equal
}
