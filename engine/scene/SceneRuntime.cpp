#include "scene/SceneRuntime.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace engine {
namespace {

PhysicsShape physicsShape(const Entity& entity, ModelLibrary& models) {
    const auto scaled = [&entity](std::vector<glm::vec3> points) {
        for (glm::vec3& point : points) {
            point *= entity.size;
        }
        return points;
    };
    switch (entity.shape) {
    case Shape::Sphere: return SphereShape{entity.size.x * 0.5f};
    case Shape::Cylinder: return CylinderShape{entity.size.y * 0.5f, entity.size.x * 0.5f};
    case Shape::Model:
        if (const Model* model = models.find(entity.model)) {
            // Only things that never move can use their exact surface.
            if (entity.dynamic) {
                return ConvexHullShape{scaled(model->hullPoints)};
            }
            return TriangleMeshShape{scaled(model->collisionVertices), model->collisionIndices};
        }
        break;
    case Shape::Box: break;
    }
    return BoxShape{entity.size * 0.5f};
}

BodyId createBody(PhysicsWorld& physics, BodyDesc desc, const Entity& entity) {
    try {
        return physics.createBody(desc);
    } catch (const std::invalid_argument&) {
        if (entity.shape != Shape::Model) {
            throw;
        }
        // A flat or tiny model may not enclose any volume.
        desc.shape = BoxShape{glm::max(entity.size * 0.5f, glm::vec3(0.005f))};
        return physics.createBody(desc);
    }
}

} // namespace

SceneRuntime::SceneRuntime(const Scene& scene, ModelLibrary& models) {
    PhysicsConfig config;
    // Leaves room for objects that appear during the game.
    config.maxBodies = std::max(config.maxBodies, static_cast<std::uint32_t>(scene.entities.size()) + 4096);
    physics_ = createPhysicsWorld(config);
    for (const Entity& entity : scene.entities) {
        BodyDesc desc;
        desc.shape = physicsShape(entity, models);
        desc.motion = entity.dynamic ? BodyMotion::Dynamic : BodyMotion::Static;
        desc.position = entity.position;
        desc.rotation = entity.rotation;
        desc.density = entity.density;
        desc.friction = entity.friction;
        desc.restitution = entity.restitution;
        const BodyTransform start{entity.position, entity.rotation};
        objects_.push_back({createBody(*physics_, desc, entity), entity, start, start});
    }
}

void SceneRuntime::update(double frameTime) {
    const int steps = timestep_.advance(frameTime);
    for (int i = 0; i < steps; ++i) {
        physics_->step(timestep_.step());
        for (Object& object : objects_) {
            object.previous = object.current;
            object.current = physics_->transform(object.body);
        }
    }
}

void SceneRuntime::shootBall(const glm::vec3& origin, const glm::vec3& direction) {
    BodyDesc desc;
    desc.shape = SphereShape{0.4f};
    desc.position = origin + direction;
    desc.linearVelocity = direction * 35.0f;
    desc.density = 4000.0f;
    desc.restitution = 0.3f;
    desc.fastMoving = true;
    const BodyTransform start{desc.position, desc.rotation};
    Entity ball;
    ball.shape = Shape::Sphere;
    ball.size = glm::vec3(0.8f);
    ball.material = {{0.95f, 0.93f, 0.88f}, 0.12f, 1.0f};
    objects_.push_back({physics_->createBody(desc), std::move(ball), start, start});
}

void SceneRuntime::draw(SceneRenderer& renderer) const {
    const float alpha = timestep_.alpha();
    for (const Object& object : objects_) {
        const glm::vec3 position = glm::mix(object.previous.position, object.current.position, alpha);
        const glm::quat rotation = glm::slerp(object.previous.rotation, object.current.rotation, alpha);
        renderer.draw(object.entity, glm::scale(glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation),
                                                object.entity.size));
    }
}

} // namespace engine
