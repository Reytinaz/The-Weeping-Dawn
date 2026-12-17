#define GLAD_GL_IMPLEMENTATION
#include "targetArch.hpp"
#include "engine.hpp"

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    Engine engine;

    // Spawn a static lamp cube with an attached point light at the camera position
    engine.bindKey(sf::Keyboard::Key::R, [](Engine& eng) {
        if (!eng.isInGame()) return;
        auto block = eng.scene.workspace->addChild<Object3D>("Lamp", ObjectType::CUBE);
        block->position = eng.getMainCamera()->position;
        block->scale = Vector3(0.25f, 0.25f, 0.25f);
        block->isStatic = true;
        block->color[0] = 2.0f;
        block->color[1] = 2.0f;
        block->color[2] = 2.0f;

        auto light = block->addChild<SourceLight>("PointLight");
        light->type = LightType::POINT_LIGHT;
        light->color = Vector3(1.0f, 1.0f, 1.0f);
        light->enabled = true;
        light->position = Vector3(0.0f, 0.0f, 0.0f);
        light->direction = Vector3(0.0f, -1.0f, 0.0f);
        light->intensity = 2.0f;
        light->constant = 1.0f;
        light->linear = 0.1f;
        light->quadratic = 0.1f;
        light->cutOff = 7.0f;
        light->outerCutOff = 10.0f;

        eng.pushObj3D(block);
    });

    // Default origin marker before a world is opened
    auto centre = engine.scene.workspace->addChild<Object3D>("Centre", ObjectType::CUBE);
    centre->position = Vector3(0.0f, 0.0f, 0.0f);
    centre->scale = Vector3(1.0f, 1.0f, 1.0f);
    centre->isStatic = true;
    engine.pushObj3D(centre, false);

    std::cout << "=== Engine Was Initialized ===" << std::endl;

    while (engine.isRunning()) {
        engine.update();
        engine.logic();
        engine.render();
    }

    return 0;
}