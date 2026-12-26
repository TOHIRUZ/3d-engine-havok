#pragma once

#include "physics/PhysicsWorld.h"
#include "renderer/Renderer.h"

#include <memory>
#include <vector>

// Demo scene: crates, dominoes and a ramp on a large floor, all simulated by the physics world.
class SandboxScene {
public:
    explicit SandboxScene(engine::Renderer& renderer);

    // Restores the initial layout.
    void reset();
    void shootBall(const glm::vec3& origin, const glm::vec3& direction);
    void step(float deltaTime);
    // alpha blends between the last two physics steps, see FixedTimestep::alpha().
    void draw(float alpha);
    std::size_t objectCount() const { return objects_.size(); }

private:
    struct Object {
        engine::BodyId body;
        engine::MeshHandle mesh;
        glm::vec3 scale;
        engine::Material material;
        engine::BodyTransform previous;
        engine::BodyTransform current;
    };

    void add(const engine::BodyDesc& desc, const engine::Material& material);

    engine::Renderer& renderer_;
    engine::MeshHandle cube_;
    engine::MeshHandle sphere_;
    std::unique_ptr<engine::PhysicsWorld> physics_;
    std::vector<Object> objects_;
};
