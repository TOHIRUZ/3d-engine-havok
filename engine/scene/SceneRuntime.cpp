#include "scene/SceneRuntime.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace engine {
namespace {

constexpr float kEyeHeight = 1.68f;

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
    const std::size_t plants = scene.landscape.plants ? scene.landscape.plants->size() : 0;
    config.maxBodies =
        std::max(config.maxBodies, static_cast<std::uint32_t>(scene.entities.size() + plants) + 4096);
    physics_ = createPhysicsWorld(config);
    if (scene.landscape.sea) {
        waterLevel_ = scene.landscape.seaLevel;
        physics_->setWaterLevel(waterLevel_);
    }
    terrain_ = scene.landscape.terrain;
    if (const auto& terrain = scene.landscape.terrain) {
        BodyDesc ground;
        ground.shape = HeightFieldShape{terrain->heights, Terrain::kSamples, terrain->spacing};
        ground.motion = BodyMotion::Static;
        ground.friction = 0.8f;
        physics_->createBody(ground);
    }
    for (std::size_t i = 0; i < plants; ++i) {
        const Plant& plant = (*scene.landscape.plants)[i];
        BodyDesc obstacle;
        obstacle.motion = BodyMotion::Static;
        obstacle.position = plant.position;
        if (plant.kind == PlantKind::Rock) {
            obstacle.shape = SphereShape{plant.scale * 0.75f};
        } else if (plant.kind != PlantKind::Bush) {
            constexpr float kHalfHeight = 3.0f; // Only the trunk stops things.
            obstacle.shape = CylinderShape{kHalfHeight * plant.scale, 0.24f * plant.scale};
            obstacle.position.y += kHalfHeight * plant.scale;
        } else {
            continue;
        }
        physics_->createBody(obstacle);
    }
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
        if (walker_) {
            previousFeet_ = walker_->position();
            walker_->step(timestep_.step(), walkVelocity_, std::exchange(jump_, false), waterLevel_);
        }
        for (Object& object : objects_) {
            object.previous = object.current;
            object.current = physics_->transform(object.body);
        }
    }
}

void SceneRuntime::startWalking(const glm::vec3& eyes) {
    glm::vec3 feet = eyes - glm::vec3(0, kEyeHeight, 0);
    if (terrain_) {
        feet.y = std::max(feet.y, terrain_->height(feet.x, feet.z) + 0.1f);
    }
    walker_ = physics_->createWalker(feet);
    previousFeet_ = feet;
}

void SceneRuntime::walk(const glm::vec2& velocity, bool jump) {
    walkVelocity_ = velocity;
    jump_ |= jump;
}

glm::vec3 SceneRuntime::eyePosition() const {
    const glm::vec3 feet = walker_ ? glm::mix(previousFeet_, walker_->position(), timestep_.alpha()) : previousFeet_;
    return feet + glm::vec3(0, kEyeHeight, 0);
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
