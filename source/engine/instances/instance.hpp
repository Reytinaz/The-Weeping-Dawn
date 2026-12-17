#ifndef INSTANCE_HPP
#define INSTANCE_HPP

#include "vector3.hpp"
#include "SFML/Window.hpp"
#include "SFML/Graphics.hpp"
#include <memory>
#include <functional>
#include <algorithm>
#include <type_traits>
#include <utility>

class Renderer;
class Engine;

class Instance : public std::enable_shared_from_this<Instance> {
private:
    std::vector<std::string> tags;
public:
    std::string name;
    std::string className;
    std::weak_ptr<Instance> parent;
    std::vector<std::shared_ptr<Instance>> children;
    bool visible = true;
    bool hierarchyDirty = false;

    Instance(const std::string& name = "Instance", const std::string& className = "Instance");
    virtual ~Instance() = default;

    template<typename T, typename... Args>
    std::shared_ptr<T> addChild(Args&&... args) {
        static_assert(std::is_base_of<Instance, T>::value, "T must be derived from Instance");
        auto child = std::make_shared<T>(std::forward<Args>(args)...);
        addChild(std::static_pointer_cast<Instance>(child));
        return child;
    }

    bool addChild(const std::shared_ptr<Instance>& child);
    bool setParent(const std::shared_ptr<Instance>& newParent);
    void detachFromParent();

    std::shared_ptr<Instance> getParent() const { return parent.lock(); }
    std::shared_ptr<Instance> getRoot();
    bool isDescendantOf(const std::shared_ptr<Instance>& ancestor) const;

    bool isVisible() const {
        if (!visible) return false;
        auto p = parent.lock();
        if (p) return p->isVisible();
        return true;
    }

    void markHierarchyDirty();
    void clearHierarchyDirty(bool recursive = true);

    void forEachDescendant(const std::function<void(const std::shared_ptr<Instance>&)>& fn, bool includeSelf = false);
    std::shared_ptr<Instance> findChild(const std::string& name, bool recursive = true) const;
    std::vector<std::shared_ptr<Instance>> findAll(bool recursive = false) const;
    std::vector<std::shared_ptr<Instance>> findAll(const std::string& name, bool recursive = false) const;
    std::vector<std::shared_ptr<Instance>> findAllByTag(const std::string& tag, bool recursive = false) const;
    std::vector<std::shared_ptr<Instance>> getDescendants() const { return findAll(true); }
    void removeAll();
    bool removeChild(std::shared_ptr<Instance> child, bool recursive = false);

    void addTag(const std::string& t);
    void removeTag(const std::string& t);
    bool hasTag(const std::string& t) const;
    const std::vector<std::string>& getTags() const;
};

#endif