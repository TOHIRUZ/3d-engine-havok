#pragma once

#include "core/FixedTimestep.h"
#include "physics/PhysicsWorld.h"
#include "scene/Scene.h"
#include "scene/SceneRenderer.h"

#include <memory>
#include <vector>

namespace engine {

// A running copy of a scene. The scene it was started from is never changed, so stopping the
// game means destroying this object.
class SceneRuntime {
public:
    SceneRuntime(const Scene& scene, ModelLibrary& models);

    // Advances the game by the time a frame took.
    void update(double frameTime);
    // Puts a person below the given eyes, or on the ground if that is higher.
    void startWalking(const glm::vec3& eyes);
    void stopWalking() { walker_.reset(); }
    bool walking() const { return walker_ != nullptr; }
    // What the person does until the next call: a horizontal velocity along X and Z, and a jump.
    void walk(const glm::vec2& velocity, bool jump);
    glm::vec3 eyePosition() const;
    void shootBall(const glm::vec3& origin, const glm::vec3& direction);
    void draw(SceneRenderer& renderer) const;

    std::size_t objectCount() const { return objects_.size(); }
    // Current state of the objects, in the order of Scene::entities.
    BodyTransform transform(std::size_t index) const { return objects_.at(index).current; }

private:
    struct Object {
        BodyId body;
        Entity entity; // As it was at the start.
        BodyTransform previous;
        BodyTransform current;
    };

    std::unique_ptr<PhysicsWorld> physics_;
    std::unique_ptr<Walker> walker_; // After the world it walks in.
    glm::vec3 previousFeet_{0.0f};
    glm::vec2 walkVelocity_{0.0f};
    bool jump_ = false;
    float waterLevel_ = -1.0e6f;
    std::shared_ptr<const Terrain> terrain_;
    std::vector<Object> objects_;
    FixedTimestep timestep_{1.0 / 60.0};
};

} // namespace engine
