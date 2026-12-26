#include "scene/SceneRuntime.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>

namespace engine {
namespace {

PhysicsShape physicsShape(const Entity& entity) {
    switch (entity.shape) {
    case Shape::Sphere: return SphereShape{entity.size.x * 0.5f};
    case Shape::Cylinder: return CylinderShape{entity.size.y * 0.5f, entity.size.x * 0.5f};
    case Shape::Box: break;
    }
    return BoxShape{entity.size * 0.5f};
}

} // namespace

SceneRuntime::SceneRuntime(const Scene& scene) {
    PhysicsConfig config;
    // Leaves room for objects that appear during the game.
    config.maxBodies = std::max(config.maxBodies, static_cast<std::uint32_t>(scene.entities.size()) + 4096);
    physics_ = createPhysicsWorld(config);
    for (const Entity& entity : scene.entities) {
        BodyDesc desc;
        desc.shape = physicsShape(entity);
        desc.motion = entity.dynamic ? BodyMotion::Dynamic : BodyMotion::Static;
        desc.position = entity.position;
        desc.rotation = entity.rotation;
        desc.density = entity.density;
        desc.friction = entity.friction;
        desc.restitution = entity.restitution;
        const BodyTransform start{entity.position, entity.rotation};
        objects_.push_back({physics_->createBody(desc), entity.shape, entity.size, entity.material, start, start});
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
    objects_.push_back({physics_->createBody(desc), Shape::Sphere, glm::vec3(0.8f),
                        Material{{0.95f, 0.93f, 0.88f}, 0.12f, 1.0f}, start, start});
}

void SceneRuntime::draw(SceneRenderer& renderer) const {
    const float alpha = timestep_.alpha();
    for (const Object& object : objects_) {
        const glm::vec3 position = glm::mix(object.previous.position, object.current.position, alpha);
        const glm::quat rotation = glm::slerp(object.previous.rotation, object.current.rotation, alpha);
        renderer.draw(object.shape,
                      glm::scale(glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation), object.size),
                      object.material);
    }
}

} // namespace engine
