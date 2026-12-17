#include "instance.hpp"

Instance::Instance(const std::string& name, const std::string& className)
    : name(name), className(className) {}

bool Instance::isDescendantOf(const std::shared_ptr<Instance>& ancestor) const {
    if (!ancestor) return false;
    auto current = parent.lock();
    while (current) {
        if (current.get() == ancestor.get()) return true;
        current = current->parent.lock();
    }
    return false;
}

std::shared_ptr<Instance> Instance::getRoot() {
    auto current = shared_from_this();
    while (auto p = current->parent.lock()) {
        current = p;
    }
    return current;
}

void Instance::markHierarchyDirty() {
    hierarchyDirty = true;
    auto current = parent.lock();
    while (current && !current->hierarchyDirty) {
        current->hierarchyDirty = true;
        current = current->parent.lock();
    }
}

void Instance::clearHierarchyDirty(bool recursive) {
    hierarchyDirty = false;
    if (recursive) {
        for (auto& child : children) {
            if (child) child->clearHierarchyDirty(true);
        }
    }
}

bool Instance::addChild(const std::shared_ptr<Instance>& child) {
    if (!child || child.get() == this) return false;
    if (isDescendantOf(child)) return false; // prevent hierarchy cycles

    auto self = shared_from_this();
    auto oldParent = child->parent.lock();
    if (oldParent.get() == this) {
        if (std::find(children.begin(), children.end(), child) == children.end()) {
            children.push_back(child);
        }
        return true;
    }

    if (oldParent) {
        oldParent->removeChild(child, false);
    }

    child->parent = self;
    children.push_back(child);
    markHierarchyDirty();
    return true;
}

bool Instance::setParent(const std::shared_ptr<Instance>& newParent) {
    if (!newParent) {
        detachFromParent();
        return true;
    }
    return newParent->addChild(shared_from_this());
}

void Instance::detachFromParent() {
    if (auto p = parent.lock()) {
        p->removeChild(shared_from_this(), false);
    } else {
        parent.reset();
    }
}

bool Instance::removeChild(std::shared_ptr<Instance> child, bool recursive) {
    if (!child) return false;
    auto it = std::find(children.begin(), children.end(), child);
    if (it != children.end()) {
        (*it)->parent.reset();
        children.erase(it);
        markHierarchyDirty();
        return true;
    }
    if (recursive) {
        for (auto& c : children) {
            if (c && c->removeChild(child, true)) {
                return true;
            }
        }
    }
    return false;
}

void Instance::forEachDescendant(const std::function<void(const std::shared_ptr<Instance>&)>& fn, bool includeSelf) {
    if (!fn) return;
    if (includeSelf) {
        fn(shared_from_this());
    }
    auto childrenCopy = children;
    for (const auto& child : childrenCopy) {
        if (child) {
            fn(child);
            child->forEachDescendant(fn, false);
        }
    }
}

std::shared_ptr<Instance> Instance::findChild(const std::string& targetName, bool recursive) const {
    for (const auto& child : children) {
        if (!child) continue;
        if (child->name == targetName) return child;
        if (recursive) {
            if (auto found = child->findChild(targetName, true)) return found;
        }
    }
    return nullptr;
}

static void collectAllRecursive(const std::vector<std::shared_ptr<Instance>>& nodes,
    std::vector<std::shared_ptr<Instance>>& out, bool recursive) {
    for (const auto& child : nodes) {
        if (!child) continue;
        out.push_back(child);
        if (recursive) {
            collectAllRecursive(child->children, out, true);
        }
    }
}

std::vector<std::shared_ptr<Instance>> Instance::findAll(bool recursive) const {
    std::vector<std::shared_ptr<Instance>> result;
    collectAllRecursive(children, result, recursive);
    return result;
}

static void collectByNameRecursive(const std::vector<std::shared_ptr<Instance>>& nodes,
    const std::string& targetName, std::vector<std::shared_ptr<Instance>>& out, bool recursive) {
    for (const auto& child : nodes) {
        if (!child) continue;
        if (child->name == targetName) out.push_back(child);
        if (recursive) {
            collectByNameRecursive(child->children, targetName, out, true);
        }
    }
}

std::vector<std::shared_ptr<Instance>> Instance::findAll(const std::string& targetName, bool recursive) const {
    std::vector<std::shared_ptr<Instance>> result;
    collectByNameRecursive(children, targetName, result, recursive);
    return result;
}

static void collectByTagRecursive(const std::vector<std::shared_ptr<Instance>>& nodes,
    const std::string& tag, std::vector<std::shared_ptr<Instance>>& out, bool recursive) {
    for (const auto& child : nodes) {
        if (!child) continue;
        if (child->hasTag(tag)) out.push_back(child);
        if (recursive) {
            collectByTagRecursive(child->children, tag, out, true);
        }
    }
}

std::vector<std::shared_ptr<Instance>> Instance::findAllByTag(const std::string& tag, bool recursive) const {
    std::vector<std::shared_ptr<Instance>> result;
    collectByTagRecursive(children, tag, result, recursive);
    return result;
}

void Instance::removeAll() {
    if (children.empty()) return;
    for (auto& child : children) {
        if (child) child->parent.reset();
    }
    children.clear();
    markHierarchyDirty();
}

void Instance::addTag(const std::string& t) {
    if (!hasTag(t)) {
        tags.push_back(t);
    }
}

void Instance::removeTag(const std::string& t) {
    tags.erase(std::remove(tags.begin(), tags.end(), t), tags.end());
}

bool Instance::hasTag(const std::string& t) const {
    return std::find(tags.begin(), tags.end(), t) != tags.end();
}

const std::vector<std::string>& Instance::getTags() const {
    return tags;
}