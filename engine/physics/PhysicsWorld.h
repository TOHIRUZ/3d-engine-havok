#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <memory>
#include <variant>
#include <vector>

namespace engine {

// Physics interface used by the rest of the engine. No backend type (Jolt today, possibly
// Havok later) may appear here. Units are metres, kilograms and seconds; +Y is up.

struct BoxShape {
    glm::vec3 halfExtents{0.5f};
};
struct SphereShape {
    float radius = 0.5f;
};
// Its axis is the local Y axis.
struct CylinderShape {
    float halfHeight = 0.5f;
    float radius = 0.5f;
};
// Smallest convex shape around the points.
struct ConvexHullShape {
    std::vector<glm::vec3> points;
};
// Exact surface; only for static bodies.
struct TriangleMeshShape {
    std::vector<glm::vec3> vertices;
    std::vector<std::uint32_t> indices;
};
using PhysicsShape = std::variant<BoxShape, SphereShape, CylinderShape, ConvexHullShape, TriangleMeshShape>;

enum class BodyMotion { Static, Dynamic };

struct BodyDesc {
    PhysicsShape shape = BoxShape{};
    BodyMotion motion = BodyMotion::Dynamic;
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 linearVelocity{0.0f};
    float density = 1000.0f;
    float friction = 0.5f;
    float restitution = 0.0f;
    // Sweeps the body along its path so that it cannot pass through thin objects.
    bool fastMoving = false;
};

struct BodyId {
    static constexpr std::uint32_t kInvalid = 0xffffffffu;
    std::uint32_t value = kInvalid;
    bool valid() const { return value != kInvalid; }
};

struct BodyTransform {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
};

struct PhysicsConfig {
    glm::vec3 gravity{0.0f, -9.81f, 0.0f};
    std::uint32_t maxBodies = 16384;
};

class PhysicsWorld {
public:
    virtual ~PhysicsWorld() = default;

    // Throws std::runtime_error when the world already holds maxBodies, and std::invalid_argument
    // when the shape is unusable, such as a convex hull of points in one plane.
    virtual BodyId createBody(const BodyDesc& desc) = 0;
    virtual void destroyBody(BodyId body) = 0;

    virtual void step(float deltaTime) = 0;

    virtual BodyTransform transform(BodyId body) const = 0;
    virtual glm::vec3 linearVelocity(BodyId body) const = 0;
    // False for a body at rest that the solver has put to sleep.
    virtual bool isActive(BodyId body) const = 0;
};

std::unique_ptr<PhysicsWorld> createPhysicsWorld(const PhysicsConfig& config = {});

} // namespace engine
