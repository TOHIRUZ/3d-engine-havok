#pragma once

#include "assets/ModelLibrary.h"
#include "renderer/Renderer.h"
#include "scene/LandscapeRenderer.h"
#include "scene/MaterialTextures.h"
#include "scene/Scene.h"

#include <unordered_map>
#include <vector>

namespace engine {

// Draws scene entities: the built-in shapes and models, which are sent to the graphics card the
// first time they are needed.
class SceneRenderer {
public:
    SceneRenderer(Renderer& renderer, ModelLibrary& models);

    void draw(const Scene& scene);
    // Time in seconds moves the wind and the waves.
    void draw(const Landscape& landscape, const glm::vec3& cameraPosition, float time);
    // Draws the entity somewhere else than where it stands in its scene.
    void draw(const Entity& entity, const glm::mat4& transform);

private:
    struct Part {
        MeshHandle mesh;
        Surface surface;
    };
    const std::vector<Part>& parts(const Model& model);

    Renderer& renderer_;
    ModelLibrary& models_;
    MaterialTextures materials_;
    LandscapeRenderer landscape_;
    MeshHandle box_;
    MeshHandle sphere_;
    MeshHandle cylinder_;
    std::unordered_map<const Model*, std::vector<Part>> parts_;
};

} // namespace engine
