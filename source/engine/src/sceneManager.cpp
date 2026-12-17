#include "sceneManager.hpp"
#include <climits>

std::vector<std::shared_ptr<Object3D>> SceneManager::collect3DObjects() const {
    std::vector<std::shared_ptr<Object3D>> result;
    if (!workspace) return result;

    std::function<void(const std::shared_ptr<Instance>&)> traverse = [&](const std::shared_ptr<Instance>& node) {
        if (!node || !node->visible) return;
        if (auto objInst = std::dynamic_pointer_cast<Object3D>(node)) {
            if (objInst->initialized) {
                result.push_back(objInst);
            }
        }
        for (const auto& child : node->children) {
            traverse(child);
        }
    };

    traverse(workspace);
    return result;
}

std::vector<std::shared_ptr<SourceLight>> SceneManager::collectLights() const {
    std::vector<std::shared_ptr<SourceLight>> result;
    if (!workspace) return result;

    std::function<void(const std::shared_ptr<Instance>&)> traverse = [&](const std::shared_ptr<Instance>& node) {
        if (!node) return;
        if (auto lightInst = std::dynamic_pointer_cast<SourceLight>(node)) {
            if (lightInst->enabled) {
                result.push_back(lightInst);
            }
        }
        for (const auto& child : node->children) {
            traverse(child);
        }
    };

    traverse(workspace);
    return result;
}

void SceneManager::renderInterface(sf::RenderWindow& window) const {
    if (!interface) return;
    std::vector<std::shared_ptr<InstanceUI>> visibleElements;

    std::function<void(const std::shared_ptr<Instance>&)> traverse = [&](const std::shared_ptr<Instance>& node) {
        if (!node || !node->visible) return;
        if (auto ui = std::dynamic_pointer_cast<InstanceUI>(node)) {
            visibleElements.push_back(ui);
        }
        for (const auto& child : node->children) {
            traverse(child);
        }
    };
    traverse(interface);

    std::stable_sort(visibleElements.begin(), visibleElements.end(),
        [](const std::shared_ptr<InstanceUI>& a, const std::shared_ptr<InstanceUI>& b) {
            return a->zIndex < b->zIndex;
        });

    for (const auto& node : visibleElements) {
        if (auto obj = std::dynamic_pointer_cast<Text>(node)) {
            obj->render(window);
        }
        else if (auto obj = std::dynamic_pointer_cast<Button>(node)) {
            obj->render(window);
        }
        else if (auto obj = std::dynamic_pointer_cast<Frame>(node)) {
            obj->render(window);
        }
        else if (auto obj = std::dynamic_pointer_cast<Image>(node)) {
            obj->render(window);
        }
    }
}