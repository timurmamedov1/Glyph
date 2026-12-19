#pragma once
#include "value.h"
#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class Heap;

// base for everything the gc owns. values point at these instead of copying
// them, so they can form cycles (a closure stored in the scope it captured,
// an instance with a field pointing back at itself) that refcounting leaks
class Obj {
public:
    bool marked; // set by the mark phase, cleared after each sweep
    Obj() : marked(false) {}
    virtual ~Obj() = default;
    // marks everything this object points at
    virtual void trace(Heap& heap) = 0;
};

// the object a value keeps alive, nullptr for numbers, strings, bools and null
Obj* objOf(const Value& v);

// linked scope chain. raw pointers bc the Heap owns every environment
class Environment : public Obj {
public:
    Environment* parent;
    std::unordered_map<std::string, Value> variables;

    explicit Environment(Environment* parent);

    void define(const std::string& name, const Value& value);
    // the resolver already picked which env a variable lives in, so these
    // only look here and dont walk the chain
    Value get(const std::string& name, int line);
    void set(const std::string& name, const Value& value, int line);
    // the env depth scopes up the chain
    Environment* ancestor(int depth);

    void trace(Heap& heap) override;
};

class ClassObj : public Obj {
public:
    std::string name;
    // this class first, then every superclass in the order methods get
    // looked up in (python's C3 linearization, see linearize in evaluator.cpp)
    std::vector<ClassObj*> mro;
    std::unordered_map<std::string, Function> methods;

    // ancestors is the mro minus this class
    ClassObj(std::string name, const std::vector<ClassObj*>& ancestors,
             std::unordered_map<std::string, Function> methods);

    // the first class in the mro that has the method, nullptr if none do
    const Function* findMethod(const std::string& name) const;

    void trace(Heap& heap) override;
};

class Instance : public Obj {
public:
    ClassObj* klass;
    std::unordered_map<std::string, Value> fields;

    explicit Instance(ClassObj* klass);

    void trace(Heap& heap) override;
};

// mark and sweep, modeled on clox's (ch. 26). owns every Obj and frees the
// ones the evaluator's roots cant reach
class Heap {
public:
    static constexpr size_t MIN_THRESHOLD = 1024;

    std::vector<std::unique_ptr<Obj>> objects;
    std::vector<Obj*> gray; // marked but not traced yet
    size_t nextGC;          // collect once this many objects are alive

    Heap();

    template <typename T, typename... Args>
    T* allocate(Args&&... args) {
        auto obj = std::make_unique<T>(std::forward<Args>(args)...);
        T* raw = obj.get();
        objects.push_back(std::move(obj));
        return raw;
    }

    bool shouldCollect() const;
    void mark(Obj* obj);
    void markValue(const Value& v);
    // call after marking the roots. traces, then frees everything unmarked
    void collect();
};
