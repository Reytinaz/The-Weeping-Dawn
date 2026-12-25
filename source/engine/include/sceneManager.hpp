#ifndef SCENE_MANAGER_HPP
#define SCENE_MANAGER_HPP

#include "InstanceUI.hpp"
#include "Container.hpp"
#include "Button.hpp"
#include "Text.hpp"
#include "Frame.hpp"
#include "Object3D.hpp"
#include "SourceLight.hpp"
#include "Character.hpp"
#include "ParticleEmitter.hpp"
#include "Sound.hpp"
#include "Image.hpp"

class SceneManager {
public:
    std::shared_ptr<Container> root;
    std::shared_ptr<Container> interface;
    std::shared_ptr<Container> workspace;

    std::vector<std::shared_ptr<Object3D>> collect3DObjects() const;
    std::vector<std::shared_ptr<SourceLight>> collectLights() const;
    std::vector<std::shared_ptr<ParticleEmitter>> collectParticleEmitters() const;
    std::vector<std::shared_ptr<Sound>> collectSounds() const;
    std::vector<std::shared_ptr<InstanceUI>> collectVisibleUI() const;

    void renderInterface(sf::RenderWindow& window) const;
    bool handleInterfaceEvent(const sf::Event& event, sf::RenderWindow& window, Engine& engine);
    void updateInterfaceHover(const sf::Vector2f& mousePos, sf::RenderWindow& window);
    bool hasFocusedInput() const;
    void clearFocus();

    SceneManager() {
        root = std::make_shared<Container>("game", "Container");
        interface = root->addChild<Container>("interface", "Container");
        workspace = root->addChild<Container>("workspace", "Container");
        root->clearHierarchyDirty(true);
    }
};

#endif