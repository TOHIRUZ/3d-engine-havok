#include "scene/SceneRenderer.h"

namespace engine {

SceneRenderer::SceneRenderer(Renderer& renderer)
    : renderer_(renderer),
      box_(renderer.createMesh(makeCube())),
      sphere_(renderer.createMesh(makeSphere())),
      cylinder_(renderer.createMesh(makeCylinder())) {}

void SceneRenderer::draw(const Scene& scene) {
    for (const Entity& entity : scene.entities) {
        draw(entity.shape, transformMatrix(entity), entity.material);
    }
}

void SceneRenderer::draw(Shape shape, const glm::mat4& transform, const Material& material) {
    switch (shape) {
    case Shape::Box: renderer_.draw(box_, transform, material); break;
    case Shape::Sphere: renderer_.draw(sphere_, transform, material); break;
    case Shape::Cylinder: renderer_.draw(cylinder_, transform, material); break;
    }
}

} // namespace engine
