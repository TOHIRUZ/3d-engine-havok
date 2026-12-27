#include "scene/DemoScene.h"

#include <string>
#include <utility>

namespace engine {
namespace {

Entity makeEntity(std::string name, Shape shape, const glm::vec3& size, const glm::vec3& position,
                  const Material& material) {
    Entity entity;
    entity.name = std::move(name);
    entity.shape = shape;
    entity.size = size;
    entity.position = position;
    entity.material = material;
    return entity;
}

Material textured(const char* maps, const glm::vec3& tint = glm::vec3(1.0f), float mapScale = 1.0f) {
    Material material;
    material.baseColor = tint;
    material.maps = maps;
    material.mapScale = mapScale;
    return material;
}

} // namespace

Scene makeEmptyScene() {
    Scene scene;
    scene.add(makeEntity("Пол", Shape::Box, {500, 1, 500}, {0, -0.5f, 0}, {{0.20f, 0.21f, 0.22f}, 0.9f, 0.0f, true}));
    return scene;
}

namespace {

// Where the land begins when coming from the sea in the south.
glm::vec3 findBeach(const Landscape& landscape) {
    const Terrain& terrain = *landscape.terrain;
    float z = terrain.halfSize();
    while (z > 0.0f && terrain.height(0.0f, z) < landscape.seaLevel + 1.0f) {
        z -= 1.0f;
    }
    return {0.0f, terrain.height(0.0f, z), z};
}

} // namespace

Camera makeStartCamera(const Scene& scene) {
    Camera camera;
    camera.position = {3.0f, 6.0f, 20.0f};
    camera.yaw = glm::radians(6.0f);
    camera.pitch = glm::radians(-11.0f);
    if (scene.landscape.terrain && scene.landscape.sea) {
        camera.position = findBeach(scene.landscape) + glm::vec3(6.0f, 6.5f, 14.0f);
        camera.pitch = glm::radians(-3.0f);
    } else if (scene.landscape.terrain) {
        camera.position.y += scene.landscape.terrain->height(camera.position.x, camera.position.z);
    }
    return camera;
}

Scene makeIslandScene(std::uint32_t seed) {
    Scene scene;
    scene.landscape.sea = true;
    setTerrain(scene, makeIsland(seed));
    scene.visibility = 3500.0f;
    scene.sun.time = 9.5f;
    scene.sun.heading = 25.0f;

    // Cargo washed ashore, to have something to shoot at.
    const glm::vec3 beach = findBeach(scene.landscape);
    const Material materials[] = {textured("materials/planks"), textured("materials/painted_metal"),
                                  textured("materials/rusty_metal")};
    for (int i = 0; i < 18; ++i) {
        const auto column = static_cast<float>(i % 6);
        const auto level = static_cast<float>(i / 6);
        const float x = beach.x - 7.0f + column * 1.25f;
        const float z = beach.z - 9.0f - 0.3f * level;
        Entity crate = makeEntity("Ящик " + std::to_string(i + 1), Shape::Box, glm::vec3(1.1f),
                                  {x, scene.landscape.terrain->height(x, z) + 0.8f + level * 1.15f, z},
                                  materials[(i * 7 + i / 6) % 3]);
        crate.dynamic = true;
        crate.density = 350;
        scene.add(crate);
    }
    return scene;
}

Scene makeDemoScene() {
    Scene scene = makeEmptyScene();

    // Pyramid of crates.
    constexpr int kRows = 9;
    const glm::vec3 woods[] = {{0.85f, 0.75f, 0.68f}, {0.7f, 0.58f, 0.5f}, {1.0f, 0.92f, 0.85f}};
    int crates = 0;
    for (int row = 0; row < kRows; ++row) {
        for (int i = 0; i < kRows - row; ++i) {
            const float x = (static_cast<float>(i) - static_cast<float>(kRows - row - 1) * 0.5f) * 1.05f;
            Entity crate = makeEntity("Ящик " + std::to_string(++crates), Shape::Box, glm::vec3(1.0f),
                                      {x, 0.5f + static_cast<float>(row), -6}, textured("materials/planks", woods[(row + i) % 3]));
            crate.dynamic = true;
            crate.density = 400;
            scene.add(crate);
        }
    }

    // Ramp with balls that roll down into the pyramid.
    Entity ramp = makeEntity("Рампа", Shape::Box, {5, 0.4f, 12}, {-13, 2.6f, -6}, textured("materials/rusty_metal"));
    ramp.rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0)) *
                    glm::angleAxis(glm::radians(22.0f), glm::vec3(1, 0, 0));
    scene.add(ramp);
    for (int i = 0; i < 5; ++i) {
        const auto n = static_cast<float>(i);
        Entity ball = makeEntity("Шар " + std::to_string(i + 1), Shape::Sphere, glm::vec3(1.1f),
                                 {-17.5f, 6.5f + n * 1.6f, -7.6f + n * 0.8f}, {{0.90f, 0.62f, 0.22f}, 0.22f, 1.0f});
        ball.dynamic = true;
        ball.density = 1500;
        ball.restitution = 0.35f;
        scene.add(ball);
    }

    // Row of dominoes; the first one is tilted and starts the chain.
    for (int i = 0; i < 24; ++i) {
        const float t = static_cast<float>(i) / 23.0f;
        Entity domino = makeEntity("Домино " + std::to_string(i + 1), Shape::Box, {0.2f, 2.0f, 1.0f},
                                   {7.0f + static_cast<float>(i) * 0.75f, 1.0f, 3},
                                   {glm::mix(glm::vec3(0.75f, 0.10f, 0.08f), glm::vec3(0.08f, 0.22f, 0.70f), t), 0.4f});
        if (i == 0) {
            domino.position += glm::vec3(-0.12f, 0.03f, 0);
            domino.rotation = glm::angleAxis(glm::radians(-16.0f), glm::vec3(0, 0, 1));
        }
        domino.dynamic = true;
        domino.density = 600;
        scene.add(domino);
    }

    // Loose blocks falling from above.
    const Material materials[] = {textured("materials/bricks"), textured("materials/concrete"),
                                  textured("materials/stone_wall", glm::vec3(1.0f), 0.5f)};
    for (int i = 0; i < 40; ++i) {
        const auto n = static_cast<float>(i);
        const auto column = static_cast<float>(i % 4);
        const auto row = static_cast<float>(i % 3);
        Entity block = makeEntity("Блок " + std::to_string(i + 1), i % 5 == 4 ? Shape::Cylinder : Shape::Box,
                                  {0.7f + 0.1f * column, 0.7f, 0.7f + 0.16f * row},
                                  {-5.0f + column * 1.1f, 5.0f + n * 0.55f, 3.0f + row * 1.1f}, materials[i % 3]);
        resize(block, block.size);
        block.rotation = glm::angleAxis(n * 0.7f, glm::normalize(glm::vec3(1, n * 0.3f, 0.5f)));
        block.dynamic = true;
        scene.add(block);
    }

    // Models. The sizes are multiples of those in the files, to be seen from afar.
    const auto addModel = [&scene](std::string name, const char* file, const glm::vec3& size, const glm::vec3& position,
                                   float turn, bool dynamic) {
        Entity entity = makeEntity(std::move(name), Shape::Model, size, position, {glm::vec3(1.0f)});
        entity.model = file;
        entity.rotation = glm::angleAxis(glm::radians(turn), glm::vec3(0, 1, 0));
        entity.dynamic = dynamic;
        scene.add(std::move(entity));
    };
    constexpr float kLanternHeight = 2.5664f * 1.5f;
    for (int i = 0; i < 3; ++i) {
        addModel("Фонарь " + std::to_string(i + 1), "models/Lantern.glb", glm::vec3(1.5491f, 2.5664f, 0.4631f) * 1.5f,
                 {8.0f + static_cast<float>(i) * 7.0f, kLanternHeight * 0.5f, 0.0f}, 180.0f, false);
    }
    const glm::vec3 table(3.6f, 1.0f, 1.3f);
    scene.add(makeEntity("Подставка", Shape::Box, table, {5.5f, table.y * 0.5f, 11.5f}, textured("materials/bricks")));
    const auto onTable = [&](std::string name, const char* file, const glm::vec3& size, float x, float turn) {
        addModel(std::move(name), file, size, {5.5f + x, table.y + size.y * 0.5f, 11.5f}, turn, true);
    };
    onTable("Манекен", "models/Corset.glb", glm::vec3(0.4674f, 0.6941f, 0.4674f) * 2.0f, -1.2f, 20.0f);
    onTable("Бутылка", "models/WaterBottle.glb", glm::vec3(0.1089f, 0.2604f, 0.1089f) * 5.0f, 0.0f, -30.0f);
    onTable("Магнитофон", "models/BoomBox.glb", glm::vec3(0.3968f, 0.3909f, 0.4030f) * 2.5f, 1.15f, 200.0f);
    return scene;
}

} // namespace engine
