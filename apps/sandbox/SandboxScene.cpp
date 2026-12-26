#include "SandboxScene.h"

#include <glm/gtc/matrix_transform.hpp>

using namespace engine;

namespace {

BodyDesc box(const glm::vec3& halfExtents, const glm::vec3& position, BodyMotion motion, float density) {
    BodyDesc desc;
    desc.shape = BoxShape{halfExtents};
    desc.position = position;
    desc.motion = motion;
    desc.density = density;
    return desc;
}

} // namespace

SandboxScene::SandboxScene(Renderer& renderer)
    : renderer_(renderer), cube_(renderer.createMesh(makeCube())), sphere_(renderer.createMesh(makeSphere())) {
    reset();
}

void SandboxScene::reset() {
    objects_.clear();
    physics_ = createPhysicsWorld();

    add(box({250, 0.5f, 250}, {0, -0.5f, 0}, BodyMotion::Static, 1000), {{0.20f, 0.21f, 0.22f}, 0.9f, 0.0f, true});

    // Pyramid of crates.
    constexpr int kRows = 9;
    const glm::vec3 woods[] = {{0.55f, 0.33f, 0.15f}, {0.48f, 0.27f, 0.12f}, {0.62f, 0.40f, 0.20f}};
    for (int row = 0; row < kRows; ++row) {
        for (int i = 0; i < kRows - row; ++i) {
            const float x = (static_cast<float>(i) - static_cast<float>(kRows - row - 1) * 0.5f) * 1.05f;
            add(box(glm::vec3(0.5f), {x, 0.5f + static_cast<float>(row), -6}, BodyMotion::Dynamic, 400),
                {woods[(row + i) % 3], 0.75f});
        }
    }

    // Ramp with balls that roll down into the pyramid.
    BodyDesc ramp = box({2.5f, 0.2f, 6}, {-13, 2.6f, -6}, BodyMotion::Static, 1000);
    ramp.rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0)) *
                    glm::angleAxis(glm::radians(22.0f), glm::vec3(1, 0, 0));
    add(ramp, {{0.55f, 0.57f, 0.60f}, 0.35f, 0.9f});
    for (int i = 0; i < 5; ++i) {
        BodyDesc ball;
        ball.shape = SphereShape{0.55f};
        ball.position = {-17.5f, 6.5f + static_cast<float>(i) * 1.6f, -7.6f + static_cast<float>(i) * 0.8f};
        ball.restitution = 0.35f;
        ball.density = 1500;
        add(ball, {{0.90f, 0.62f, 0.22f}, 0.22f, 1.0f});
    }

    // Row of dominoes; the first one is tilted and starts the chain.
    for (int i = 0; i < 24; ++i) {
        BodyDesc domino = box({0.1f, 1.0f, 0.5f}, {7.0f + static_cast<float>(i) * 0.75f, 1.0f, 3}, BodyMotion::Dynamic, 600);
        if (i == 0) {
            domino.position += glm::vec3(-0.12f, 0.03f, 0);
            domino.rotation = glm::angleAxis(glm::radians(-16.0f), glm::vec3(0, 0, 1));
        }
        const float t = static_cast<float>(i) / 23.0f;
        add(domino, {glm::mix(glm::vec3(0.75f, 0.10f, 0.08f), glm::vec3(0.08f, 0.22f, 0.70f), t), 0.4f});
    }

    // Loose blocks falling from above.
    for (int i = 0; i < 40; ++i) {
        const auto n = static_cast<float>(i);
        BodyDesc block = box({0.35f + 0.05f * static_cast<float>(i % 4), 0.35f, 0.35f + 0.08f * static_cast<float>(i % 3)},
                             {-5.0f + static_cast<float>(i % 4) * 1.1f, 5.0f + n * 0.55f, 3.0f + static_cast<float>(i % 3) * 1.1f},
                             BodyMotion::Dynamic, 500);
        block.rotation = glm::angleAxis(n * 0.7f, glm::normalize(glm::vec3(1, n * 0.3f, 0.5f)));
        const glm::vec3 colors[] = {{0.12f, 0.45f, 0.30f}, {0.80f, 0.70f, 0.55f}, {0.15f, 0.35f, 0.55f}};
        add(block, {colors[i % 3], 0.5f});
    }
}

void SandboxScene::shootBall(const glm::vec3& origin, const glm::vec3& direction) {
    BodyDesc ball;
    ball.shape = SphereShape{0.4f};
    ball.position = origin + direction * 1.0f;
    ball.linearVelocity = direction * 35.0f;
    ball.density = 4000;
    ball.restitution = 0.3f;
    ball.fastMoving = true;
    add(ball, {{0.95f, 0.93f, 0.88f}, 0.12f, 1.0f});
}

void SandboxScene::add(const BodyDesc& desc, const Material& material) {
    const BodyTransform start{desc.position, desc.rotation};
    Object object{physics_->createBody(desc), cube_, glm::vec3(1.0f), material, start, start};
    if (const auto* boxShape = std::get_if<BoxShape>(&desc.shape)) {
        object.scale = boxShape->halfExtents * 2.0f;
    } else {
        object.mesh = sphere_;
        object.scale = glm::vec3(std::get<SphereShape>(desc.shape).radius * 2.0f);
    }
    objects_.push_back(object);
}

void SandboxScene::step(float deltaTime) {
    physics_->step(deltaTime);
    for (Object& object : objects_) {
        object.previous = object.current;
        object.current = physics_->transform(object.body);
    }
}

void SandboxScene::draw(float alpha) {
    for (const Object& object : objects_) {
        const glm::vec3 position = glm::mix(object.previous.position, object.current.position, alpha);
        const glm::quat rotation = glm::slerp(object.previous.rotation, object.current.rotation, alpha);
        const glm::mat4 transform =
            glm::scale(glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation), object.scale);
        renderer_.draw(object.mesh, transform, object.material);
    }
}
