#include "heap.h"
#include "error.h"
#include <algorithm>

Obj* objOf(const Value& v) {
    if (auto* fn = std::get_if<Function>(&v)) return fn->closure;
    if (auto* klass = std::get_if<ClassObj*>(&v)) return *klass;
    if (auto* instance = std::get_if<Instance*>(&v)) return *instance;
    return nullptr;
}

Environment::Environment(Environment* parent) : parent(parent) {}

void Environment::define(const std::string& name, const Value& value) {
    variables[name] = value;
}

Value Environment::get(const std::string& name, int line) {
    auto it = variables.find(name);
    if (it != variables.end()) return it->second;
    throw GlyphError(line, "Undefined variable '" + name + "'.");
}

void Environment::set(const std::string& name, const Value& value, int line) {
    auto it = variables.find(name);
    if (it != variables.end()) { it->second = value; return; }
    throw GlyphError(line, "Undefined variable '" + name + "'.");
}

Environment* Environment::ancestor(int depth) {
    Environment* env = this;
    for (int i = 0; i < depth; i++) env = env->parent;
    return env;
}

void Environment::trace(Heap& heap) {
    heap.mark(parent);
    for (auto& var : variables) heap.markValue(var.second);
}

ClassObj::ClassObj(std::string name, const std::vector<ClassObj*>& ancestors,
                   std::unordered_map<std::string, Function> methods)
    : name(std::move(name)), mro(1, this), methods(std::move(methods)) {
    mro.insert(mro.end(), ancestors.begin(), ancestors.end());
}

const Function* ClassObj::findMethod(const std::string& name) const {
    for (const ClassObj* klass : mro) {
        auto it = klass->methods.find(name);
        if (it != klass->methods.end()) return &it->second;
    }
    return nullptr;
}

void ClassObj::trace(Heap& heap) {
    for (auto* klass : mro) heap.mark(klass);
    // methods close over the scope the class was declared in (plus the super scope for subclasses)
    for (auto& method : methods) heap.mark(method.second.closure);
}

Instance::Instance(ClassObj* klass) : klass(klass) {}

void Instance::trace(Heap& heap) {
    heap.mark(klass);
    for (auto& field : fields) heap.markValue(field.second);
}

Heap::Heap() : nextGC(MIN_THRESHOLD) {}

bool Heap::shouldCollect() const {
#ifdef GC_STRESS
    return true; // collect on every allocation so a missing root shows up right away
#else
    return objects.size() >= nextGC;
#endif
}

void Heap::mark(Obj* obj) {
    if (!obj || obj->marked) return;
    obj->marked = true;
    gray.push_back(obj);
}

void Heap::markValue(const Value& v) {
    mark(objOf(v));
}

void Heap::collect() {
    // explicit gray stack instead of recursion so a long chain of closures
    // or instances cant blow the c++ stack
    while (!gray.empty()) {
        Obj* obj = gray.back();
        gray.pop_back();
        obj->trace(*this);
    }

    // erasing the unique_ptr is what deletes the object
    objects.erase(std::remove_if(objects.begin(), objects.end(),
        [](const std::unique_ptr<Obj>& obj) { return !obj->marked; }), objects.end());
    for (auto& obj : objects) obj->marked = false;

    // threshold grows with the live set so collection cost stays
    // proportional to allocation (same idea as clox's heap grow factor)
    nextGC = std::max(objects.size() * 2, MIN_THRESHOLD);
}
