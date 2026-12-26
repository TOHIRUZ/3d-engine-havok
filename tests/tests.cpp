#include "core/FixedTimestep.h"
#include "physics/PhysicsWorld.h"
#include "renderer/Mesh.h"
#include "scene/Camera.h"

#include <cmath>
#include <iostream>

using namespace engine;

namespace {

int failures = 0;

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition)) {                                                                 \
            ++failures;                                                                     \
            std::cerr << __FILE__ << ":" << __LINE__ << ": failed: " << #condition << "\n"; \
        }                                                                                   \
    } while (false)

bool near(float a, float b, float tolerance) { return std::abs(a - b) <= tolerance; }

constexpr float kStep = 1.0f / 60.0f;

void addFloor(PhysicsWorld& world) {
    BodyDesc floor;
    floor.shape = BoxShape{{50, 0.5f, 50}};
    floor.position = {0, -0.5f, 0};
    floor.motion = BodyMotion::Static;
    world.createBody(floor);
}

void boxFallsAndComesToRest() {
    const auto world = createPhysicsWorld();
    addFloor(*world);
    BodyDesc desc;
    desc.position = {1, 5, 2};
    const BodyId box = world->createBody(desc);
    for (int i = 0; i < 30; ++i) {
        world->step(kStep);
    }
    // Half a second of free fall: 5 - g t^2 / 2.
    CHECK(near(world->transform(box).position.y, 3.77f, 0.1f));
    CHECK(near(world->linearVelocity(box).y, -4.9f, 0.1f));
    for (int i = 0; i < 300; ++i) {
        world->step(kStep);
    }
    const glm::vec3 position = world->transform(box).position;
    CHECK(near(position.x, 1.0f, 0.02f));
    CHECK(near(position.y, 0.5f, 0.03f));
    CHECK(near(position.z, 2.0f, 0.02f));
    CHECK(!world->isActive(box));
}

void stackStaysStanding() {
    const auto world = createPhysicsWorld();
    addFloor(*world);
    BodyId top;
    for (int i = 0; i < 8; ++i) {
        BodyDesc desc;
        desc.position = {0, 0.5f + static_cast<float>(i), 0};
        top = world->createBody(desc);
    }
    for (int i = 0; i < 300; ++i) {
        world->step(kStep);
    }
    CHECK(near(world->transform(top).position.y, 7.5f, 0.2f));
}

void fastBodyDoesNotPassThroughThinWall() {
    const auto world = createPhysicsWorld({.gravity = glm::vec3(0.0f)});
    BodyDesc wall;
    wall.shape = BoxShape{{0.05f, 5, 5}};
    wall.motion = BodyMotion::Static;
    world->createBody(wall);
    BodyDesc bullet;
    bullet.shape = SphereShape{0.1f};
    bullet.position = {-3.3f, 0, 0};
    bullet.linearVelocity = {200, 0, 0};
    bullet.fastMoving = true;
    const BodyId id = world->createBody(bullet);
    for (int i = 0; i < 30; ++i) {
        world->step(kStep);
    }
    CHECK(world->transform(id).position.x < 0.0f);
}

void worldsAndBodiesAreIndependent() {
    const auto first = createPhysicsWorld();
    {
        const auto second = createPhysicsWorld();
        second->createBody({});
        second->step(kStep);
    }
    // Destroying one world must not tear down what the other still uses.
    const BodyId removed = first->createBody({});
    const BodyId kept = first->createBody({.position = glm::vec3(5, 0, 0)});
    first->destroyBody(removed);
    first->step(kStep);
    CHECK(near(first->transform(kept).position.x, 5.0f, 1e-4f));
}

void fullWorldIsReported() {
    const auto world = createPhysicsWorld({.maxBodies = 2});
    world->createBody({});
    world->createBody({});
    bool thrown = false;
    try {
        world->createBody({});
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    CHECK(thrown);
}

void timestepSplitsFramesIntoSteps() {
    FixedTimestep timestep(0.01, 4);
    CHECK(timestep.advance(0.005) == 0);
    CHECK(near(timestep.alpha(), 0.5f, 1e-4f));
    CHECK(timestep.advance(0.02) == 2);
    CHECK(near(timestep.alpha(), 0.5f, 1e-4f));
    CHECK(timestep.advance(10.0) == 4); // A stall is capped and its remainder dropped.
    CHECK(timestep.advance(0.0) == 0);

    FixedTimestep steady(1.0 / 60.0);
    int steps = 0;
    for (int i = 0; i < 600; ++i) {
        steps += steady.advance(1.0 / 60.0);
    }
    CHECK(steps == 600);
}

void cameraProjectsWithReversedDepth() {
    Camera camera;
    camera.position = {1, 2, 3};
    camera.yaw = 0.7f;
    camera.pitch = 0.3f;
    const glm::mat4 viewProjection = camera.projection(16.0f / 9.0f) * camera.view();
    const auto project = [&](const glm::vec3& point) {
        const glm::vec4 clip = viewProjection * glm::vec4(point, 1.0f);
        return glm::vec3(clip) / clip.w;
    };
    const glm::vec3 atNear = project(camera.position + camera.forward() * camera.nearPlane);
    CHECK(near(atNear.x, 0.0f, 1e-3f) && near(atNear.y, 0.0f, 1e-3f) && near(atNear.z, 1.0f, 1e-3f));
    CHECK(project(camera.position + camera.forward() * 10000.0f).z < 1e-4f);
    const glm::vec3 ahead = camera.position + camera.forward() * 10.0f;
    CHECK(project(ahead + camera.right()).x > 0.0f);
    CHECK(project(ahead + camera.up()).y < 0.0f); // Up on screen is negative Y in Vulkan.
}

void meshesFaceOutwards() {
    for (const MeshData& mesh : {makeCube(), makeSphere()}) {
        CHECK(!mesh.indices.empty() && mesh.indices.size() % 3 == 0);
        bool outwards = true;
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const glm::vec3 a = mesh.vertices.at(mesh.indices[i]).position;
            const glm::vec3 b = mesh.vertices.at(mesh.indices[i + 1]).position;
            const glm::vec3 c = mesh.vertices.at(mesh.indices[i + 2]).position;
            outwards = outwards && glm::dot(glm::cross(b - a, c - a), a + b + c) > 0.0f;
        }
        CHECK(outwards);
    }
}

} // namespace

int main() {
    boxFallsAndComesToRest();
    stackStaysStanding();
    fastBodyDoesNotPassThroughThinWall();
    worldsAndBodiesAreIndependent();
    fullWorldIsReported();
    timestepSplitsFramesIntoSteps();
    cameraProjectsWithReversedDepth();
    meshesFaceOutwards();
    if (failures == 0) {
        std::cout << "All tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
