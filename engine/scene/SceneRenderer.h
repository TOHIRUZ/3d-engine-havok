#pragma once

#include "renderer/Renderer.h"
#include "scene/Scene.h"

namespace engine {

// Draws scene entities with the built-in shapes.
class SceneRenderer {
public:
    explicit SceneRenderer(Renderer& renderer);

    void draw(const Scene& scene);
    void draw(Shape shape, const glm::mat4& transform, const Material& material);

private:
    Renderer& renderer_;
    MeshHandle box_;
    MeshHandle sphere_;
    MeshHandle cylinder_;
};

} // namespace engine
