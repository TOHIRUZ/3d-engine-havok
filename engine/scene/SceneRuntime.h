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
    explicit SceneRuntime(const Scene& scene);

    // Advances the game by the time a frame took.
    void update(double frameTime);
    void shootBall(const glm::vec3& origin, const glm::vec3& direction);
    void draw(SceneRenderer& renderer) const;

    std::size_t objectCount() const { return objects_.size(); }
    // Current state of the objects, in the order of Scene::entities.
    BodyTransform transform(std::size_t index) const { return objects_.at(index).current; }

private:
    struct Object {
        BodyId body;
        Shape shape;
        glm::vec3 size;
        Material material;
        BodyTransform previous;
        BodyTransform current;
    };

    std::unique_ptr<PhysicsWorld> physics_;
    std::vector<Object> objects_;
    FixedTimestep timestep_{1.0 / 60.0};
};

} // namespace engine
