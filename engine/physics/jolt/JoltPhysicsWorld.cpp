#include "physics/PhysicsWorld.h"

#include "core/Log.h"

// Jolt.h must come before every other Jolt header.
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>

namespace engine {
namespace {

namespace Layers {
constexpr JPH::ObjectLayer Static = 0;
constexpr JPH::ObjectLayer Moving = 1;
} // namespace Layers

class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer));
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return layer == JPH::BroadPhaseLayer(0) ? "static" : "moving";
    }
#endif
};

class ObjectVsBroadPhaseFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer object, JPH::BroadPhaseLayer layer) const override {
        return object == Layers::Moving || layer == JPH::BroadPhaseLayer(1);
    }
};

class ObjectPairFilter final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        return a == Layers::Moving || b == Layers::Moving;
    }
};

// Jolt keeps a process-wide type registry; it lives as long as any world does.
class JoltRuntime {
public:
    JoltRuntime() {
        std::scoped_lock lock(mutex_);
        if (users_++ == 0) {
            JPH::RegisterDefaultAllocator();
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
        }
    }
    ~JoltRuntime() {
        std::scoped_lock lock(mutex_);
        if (--users_ == 0) {
            JPH::UnregisterTypes();
            delete JPH::Factory::sInstance;
            JPH::Factory::sInstance = nullptr;
        }
    }
    JoltRuntime(const JoltRuntime&) = delete;
    JoltRuntime& operator=(const JoltRuntime&) = delete;

private:
    inline static std::mutex mutex_;
    inline static int users_ = 0;
};

JPH::Vec3 toJolt(const glm::vec3& v) { return {v.x, v.y, v.z}; }
JPH::Quat toJolt(const glm::quat& q) { return {q.x, q.y, q.z, q.w}; }
glm::vec3 fromJolt(JPH::Vec3Arg v) { return {v.GetX(), v.GetY(), v.GetZ()}; }
glm::quat fromJolt(JPH::QuatArg q) { return {q.GetW(), q.GetX(), q.GetY(), q.GetZ()}; }

JPH::Ref<JPH::Shape> unwrap(const JPH::ShapeSettings::ShapeResult& result) {
    if (result.HasError()) {
        throw std::invalid_argument(result.GetError().c_str());
    }
    return result.Get();
}

JPH::Ref<JPH::Shape> createShape(const PhysicsShape& shape, float density) {
    if (const auto* box = std::get_if<BoxShape>(&shape)) {
        // The convex radius rounds the box edges and has to fit inside the box.
        const float smallest = std::min({box->halfExtents.x, box->halfExtents.y, box->halfExtents.z});
        const float convexRadius = std::min(JPH::cDefaultConvexRadius, smallest * 0.5f);
        JPH::Ref<JPH::BoxShape> result = new JPH::BoxShape(toJolt(box->halfExtents), convexRadius);
        result->SetDensity(density);
        return result.GetPtr();
    }
    if (const auto* hull = std::get_if<ConvexHullShape>(&shape)) {
        JPH::Array<JPH::Vec3> points;
        for (const glm::vec3& point : hull->points) {
            points.push_back(toJolt(point));
        }
        JPH::ConvexHullShapeSettings settings(points);
        settings.SetEmbedded();
        settings.SetDensity(density);
        return unwrap(settings.Create());
    }
    if (const auto* mesh = std::get_if<TriangleMeshShape>(&shape)) {
        JPH::VertexList vertices;
        for (const glm::vec3& vertex : mesh->vertices) {
            vertices.push_back(JPH::Float3(vertex.x, vertex.y, vertex.z));
        }
        JPH::IndexedTriangleList triangles;
        for (std::size_t i = 0; i + 2 < mesh->indices.size(); i += 3) {
            triangles.push_back(JPH::IndexedTriangle(mesh->indices[i], mesh->indices[i + 1], mesh->indices[i + 2], 0));
        }
        JPH::MeshShapeSettings settings(std::move(vertices), std::move(triangles));
        settings.SetEmbedded();
        return unwrap(settings.Create());
    }
    if (const auto* field = std::get_if<HeightFieldShape>(&shape)) {
        if (field->heights.size() != std::size_t{field->samplesPerSide} * field->samplesPerSide) {
            throw std::invalid_argument("A height field needs a square number of heights");
        }
        const float offset = -static_cast<float>(field->samplesPerSide - 1) * 0.5f * field->spacing;
        JPH::HeightFieldShapeSettings settings(field->heights.data(), JPH::Vec3(offset, 0.0f, offset),
                                               JPH::Vec3(field->spacing, 1.0f, field->spacing), field->samplesPerSide);
        settings.SetEmbedded();
        return unwrap(settings.Create());
    }
    if (const auto* cylinder = std::get_if<CylinderShape>(&shape)) {
        const float convexRadius =
            std::min(JPH::cDefaultConvexRadius, std::min(cylinder->halfHeight, cylinder->radius) * 0.5f);
        JPH::Ref<JPH::CylinderShape> result =
            new JPH::CylinderShape(cylinder->halfHeight, cylinder->radius, convexRadius);
        result->SetDensity(density);
        return result.GetPtr();
    }
    JPH::Ref<JPH::SphereShape> result = new JPH::SphereShape(std::get<SphereShape>(shape).radius);
    result->SetDensity(density);
    return result.GetPtr();
}

class JoltWalker final : public Walker {
public:
    JoltWalker(JPH::PhysicsSystem& system, JPH::TempAllocator& allocator, const glm::vec3& feet)
        : system_(system), allocator_(allocator) {
        // The origin of the shape is at the feet.
        JPH::Ref<JPH::Shape> capsule = new JPH::CapsuleShape(kHeight * 0.5f - kRadius, kRadius);
        JPH::Ref<JPH::CharacterVirtualSettings> settings = new JPH::CharacterVirtualSettings();
        settings->mShape =
            new JPH::RotatedTranslatedShape(JPH::Vec3(0, kHeight * 0.5f, 0), JPH::Quat::sIdentity(), capsule);
        settings->mMaxSlopeAngle = JPH::DegreesToRadians(48.0f);
        settings->mMass = 80.0f;
        settings->mMaxStrength = 400.0f;
        settings->mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -kRadius);
        character_ = new JPH::CharacterVirtual(settings, toJolt(feet), JPH::Quat::sIdentity(), &system);
    }

    void step(float deltaTime, const glm::vec2& velocity, bool jump, float waterLevel) override {
        character_->UpdateGroundVelocity();
        const JPH::Vec3 wanted(velocity.x, 0, velocity.y);
        const float before = character_->GetLinearVelocity().GetY();
        const float depth = waterLevel - kFloatingDepth - position().y;
        JPH::Vec3 next = wanted;
        if (depth > 0.0f) {
            next.SetY(std::min(depth * 4.0f, 2.0f) + (jump ? 2.0f : 0.0f));
        } else if (onGround() && before < 0.1f + character_->GetGroundVelocity().GetY()) {
            next += character_->GetGroundVelocity();
            if (jump) {
                next.SetY(next.GetY() + 5.0f);
            }
        } else {
            next.SetY(before);
        }
        next += system_.GetGravity() * deltaTime;
        character_->SetLinearVelocity(character_->CancelVelocityTowardsSteepSlopes(next));

        JPH::CharacterVirtual::ExtendedUpdateSettings settings;
        settings.mWalkStairsStepUp = JPH::Vec3(0, 0.45f, 0);
        character_->ExtendedUpdate(deltaTime, system_.GetGravity(), settings,
                                   system_.GetDefaultBroadPhaseLayerFilter(Layers::Moving),
                                   system_.GetDefaultLayerFilter(Layers::Moving), {}, {}, allocator_);
    }

    glm::vec3 position() const override { return fromJolt(JPH::Vec3(character_->GetPosition())); }
    bool onGround() const override {
        return character_->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
    }

private:
    static constexpr float kFloatingDepth = 1.3f; // Up to the shoulders.

    JPH::PhysicsSystem& system_;
    JPH::TempAllocator& allocator_;
    JPH::Ref<JPH::CharacterVirtual> character_;
};

class JoltPhysicsWorld final : public PhysicsWorld {
public:
    explicit JoltPhysicsWorld(const PhysicsConfig& config)
        : tempAllocator_(32 * 1024 * 1024),
          jobs_(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers,
                std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 1, 1, 8)) {
        system_.Init(config.maxBodies, 0, config.maxBodies * 4, config.maxBodies * 2, broadPhaseLayers_,
                     objectVsBroadPhase_, objectPairs_);
        system_.SetGravity(toJolt(config.gravity));
    }

    ~JoltPhysicsWorld() override {
        JPH::BodyIDVector bodies;
        system_.GetBodies(bodies);
        for (const JPH::BodyID& body : bodies) {
            removeBody(body);
        }
    }

    BodyId createBody(const BodyDesc& desc) override {
        const bool isStatic = desc.motion == BodyMotion::Static;
        if (!isStatic && (std::holds_alternative<TriangleMeshShape>(desc.shape) ||
                          std::holds_alternative<HeightFieldShape>(desc.shape))) {
            throw std::invalid_argument("Triangle meshes and height fields can only be static");
        }
        JPH::BodyCreationSettings settings(createShape(desc.shape, desc.density), toJolt(desc.position),
                                           toJolt(glm::normalize(desc.rotation)),
                                           isStatic ? JPH::EMotionType::Static : JPH::EMotionType::Dynamic,
                                           isStatic ? Layers::Static : Layers::Moving);
        settings.mFriction = desc.friction;
        settings.mRestitution = desc.restitution;
        if (!isStatic) {
            settings.mLinearVelocity = toJolt(desc.linearVelocity);
            settings.mMotionQuality = desc.fastMoving ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
        }
        const JPH::BodyID id = system_.GetBodyInterface().CreateAndAddBody(
            settings, isStatic ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
        if (id.IsInvalid()) {
            throw std::runtime_error("Physics world is full: raise PhysicsConfig::maxBodies");
        }
        return BodyId{id.GetIndexAndSequenceNumber()};
    }

    void destroyBody(BodyId body) override { removeBody(JPH::BodyID(body.value)); }

    void setWaterLevel(float height) override { waterLevel_ = height; }

    std::unique_ptr<Walker> createWalker(const glm::vec3& feet) override {
        return std::make_unique<JoltWalker>(system_, tempAllocator_, feet);
    }

    void step(float deltaTime) override {
        if (waterLevel_) {
            applyBuoyancy(deltaTime);
        }
        const JPH::EPhysicsUpdateError error = system_.Update(deltaTime, 1, &tempAllocator_, &jobs_);
        if (error != JPH::EPhysicsUpdateError::None && !overflowReported_) {
            overflowReported_ = true;
            logWarning("Physics ran out of contact space; some collisions were skipped");
        }
    }

    BodyTransform transform(BodyId body) const override {
        JPH::RVec3 position;
        JPH::Quat rotation;
        system_.GetBodyInterface().GetPositionAndRotation(JPH::BodyID(body.value), position, rotation);
        return {fromJolt(JPH::Vec3(position)), fromJolt(rotation)};
    }

    glm::vec3 linearVelocity(BodyId body) const override {
        return fromJolt(system_.GetBodyInterface().GetLinearVelocity(JPH::BodyID(body.value)));
    }

    bool isActive(BodyId body) const override {
        return system_.GetBodyInterface().IsActive(JPH::BodyID(body.value));
    }

private:
    void applyBuoyancy(float deltaTime) {
        constexpr float kWaterDensity = 1000.0f;
        system_.GetActiveBodies(JPH::EBodyType::RigidBody, activeBodies_);
        const JPH::BodyLockInterface& locks = system_.GetBodyLockInterface();
        for (const JPH::BodyID& id : activeBodies_) {
            JPH::BodyLockWrite lock(locks, id);
            if (!lock.Succeeded() || lock.GetBody().GetWorldSpaceBounds().mMin.GetY() > *waterLevel_) {
                continue;
            }
            JPH::Body& body = lock.GetBody();
            const float volume = body.GetShape()->GetVolume();
            if (volume > 0.0f) {
                body.ApplyBuoyancyImpulse(JPH::RVec3(0, *waterLevel_, 0), JPH::Vec3::sAxisY(),
                                          kWaterDensity * volume * body.GetMotionProperties()->GetInverseMass(), 0.6f, 0.05f,
                                          JPH::Vec3::sZero(), system_.GetGravity(), deltaTime);
            }
        }
    }

    void removeBody(const JPH::BodyID& body) {
        JPH::BodyInterface& bodies = system_.GetBodyInterface();
        bodies.RemoveBody(body);
        bodies.DestroyBody(body);
    }

    JoltRuntime runtime_; // First, so that it outlives everything below.
    JPH::TempAllocatorImplWithMallocFallback tempAllocator_;
    JPH::JobSystemThreadPool jobs_;
    BroadPhaseLayers broadPhaseLayers_;
    ObjectVsBroadPhaseFilter objectVsBroadPhase_;
    ObjectPairFilter objectPairs_;
    JPH::PhysicsSystem system_;
    bool overflowReported_ = false;
    std::optional<float> waterLevel_;
    JPH::BodyIDVector activeBodies_;
};

} // namespace

std::unique_ptr<PhysicsWorld> createPhysicsWorld(const PhysicsConfig& config) {
    return std::make_unique<JoltPhysicsWorld>(config);
}

} // namespace engine
