#include "sceneManager.hpp"
#include <algorithm>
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

std::vector<std::shared_ptr<ParticleEmitter>> SceneManager::collectParticleEmitters() const {
    std::vector<std::shared_ptr<ParticleEmitter>> result;
    if (!workspace) return result;

    std::function<void(const std::shared_ptr<Instance>&)> traverse = [&](const std::shared_ptr<Instance>& node) {
        if (!node) return;
        if (auto emitter = std::dynamic_pointer_cast<ParticleEmitter>(node)) {
            result.push_back(emitter);
        }
        for (const auto& child : node->children) {
            traverse(child);
        }
    };

    traverse(workspace);
    return result;
}

std::vector<std::shared_ptr<Sound>> SceneManager::collectSounds() const {
    std::vector<std::shared_ptr<Sound>> result;

    std::function<void(const std::shared_ptr<Instance>&)> traverse = [&](const std::shared_ptr<Instance>& node) {
        if (!node) return;
        if (auto sound = std::dynamic_pointer_cast<Sound>(node)) {
            result.push_back(sound);
        }
        for (const auto& child : node->children) {
            traverse(child);
        }
    };

    if (workspace) traverse(workspace);
    if (interface) traverse(interface);
    return result;
}

std::vector<std::shared_ptr<InstanceUI>> SceneManager::collectVisibleUI() const {
    std::vector<std::shared_ptr<InstanceUI>> visibleElements;
    if (!interface) return visibleElements;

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
    return visibleElements;
}

void SceneManager::renderInterface(sf::RenderWindow& window) const {
    auto visibleElements = collectVisibleUI();
    for (const auto& node : visibleElements) {
        if (node) {
            node->render(window);
        }
    }
}

bool SceneManager::handleInterfaceEvent(const sf::Event& event, sf::RenderWindow& window, Engine& engine) {
    if (!interface) return false;
    auto visibleElements = collectVisibleUI();
    if (visibleElements.empty()) return false;

    sf::Vector2f mousePos = window.mapPixelToCoords(sf::Mouse::getPosition(window));
    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        mousePos = window.mapPixelToCoords(mb->position);
    }
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonReleased>()) {
        mousePos = window.mapPixelToCoords(mb->position);
    }
    else if (const auto* mm = event.getIf<sf::Event::MouseMoved>()) {
        mousePos = window.mapPixelToCoords(mm->position);
    }
    else if (const auto* mw = event.getIf<sf::Event::MouseWheelScrolled>()) {
        mousePos = window.mapPixelToCoords(mw->position);
    }

    // 1. Deliver mouse motion/release to any widget actively capturing pointer drag first.
    if (event.is<sf::Event::MouseMoved>() || event.is<sf::Event::MouseButtonReleased>()) {
        for (auto it = visibleElements.rbegin(); it != visibleElements.rend(); ++it) {
            auto& node = *it;
            if (node && node->interactive && node->isCapturingMouse()) {
                if (node->handleEvent(event, mousePos, window, engine)) {
                    return true;
                }
            }
        }
    }

    // 2. Deliver keyboard/text events directly to the currently focused widget.
    if (event.is<sf::Event::TextEntered>() || event.is<sf::Event::KeyPressed>() || event.is<sf::Event::KeyReleased>()) {
        for (auto it = visibleElements.rbegin(); it != visibleElements.rend(); ++it) {
            auto& node = *it;
            if (node && node->interactive && node->focused) {
                return node->handleEvent(event, mousePos, window, engine);
            }
        }
        return false;
    }

    // 3. Deliver mouse press/wheel back-to-front (highest zIndex first).
    const bool isLeftPress = event.is<sf::Event::MouseButtonPressed>() &&
        event.getIf<sf::Event::MouseButtonPressed>()->button == sf::Mouse::Button::Left;

    std::shared_ptr<InstanceUI> consumedBy;
    for (auto it = visibleElements.rbegin(); it != visibleElements.rend(); ++it) {
        auto& node = *it;
        if (!node || !node->interactive || !node->enabled) continue;
        if (node->handleEvent(event, mousePos, window, engine)) {
            consumedBy = node;
            break;
        }
    }

    if (isLeftPress) {
        for (auto& node : visibleElements) {
            if (node && node != consumedBy && node->focused) {
                node->focused = false;
            }
        }
    }

    return consumedBy != nullptr;
}

void SceneManager::updateInterfaceHover(const sf::Vector2f& mousePos, sf::RenderWindow& window) {
    if (!interface) return;
    auto visibleElements = collectVisibleUI();

    std::shared_ptr<InstanceUI> topHovered;
    for (auto it = visibleElements.rbegin(); it != visibleElements.rend(); ++it) {
        auto& node = *it;
        if (!node || !node->interactive || !node->enabled) continue;
        if (node->isCapturingMouse() || node->contains(mousePos, window)) {
            topHovered = node;
            break;
        }
    }

    for (auto& node : visibleElements) {
        if (node && node->interactive) {
            node->updateHover(mousePos, node == topHovered, window);
        }
    }
}

bool SceneManager::hasFocusedInput() const {
    if (!interface) return false;
    bool found = false;
    std::function<void(const std::shared_ptr<Instance>&)> traverse = [&](const std::shared_ptr<Instance>& node) {
        if (!node || !node->visible || found) return;
        if (auto ui = std::dynamic_pointer_cast<InstanceUI>(node)) {
            if (ui->focused) {
                found = true;
                return;
            }
        }
        for (const auto& child : node->children) {
            traverse(child);
        }
    };
    traverse(interface);
    return found;
}

void SceneManager::clearFocus() {
    if (!interface) return;
    interface->forEachDescendant([](const std::shared_ptr<Instance>& node) {
        if (auto ui = std::dynamic_pointer_cast<InstanceUI>(node)) {
            ui->focused = false;
        }
    }, false);
}