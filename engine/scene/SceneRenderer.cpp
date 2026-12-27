#include "scene/SceneRenderer.h"

#include <optional>

namespace engine {

SceneRenderer::SceneRenderer(Renderer& renderer, ModelLibrary& models)
    : renderer_(renderer),
      models_(models),
      materials_(renderer),
      landscape_(renderer, materials_),
      box_(renderer.createMesh(makeCube())),
      sphere_(renderer.createMesh(makeSphere())),
      cylinder_(renderer.createMesh(makeCylinder())) {}

void SceneRenderer::draw(const Scene& scene) {
    for (const Entity& entity : scene.entities) {
        draw(entity, transformMatrix(entity));
    }
}

void SceneRenderer::draw(const Landscape& landscape, const glm::vec3& cameraPosition, float time) {
    landscape_.draw(landscape, cameraPosition, time);
}

void SceneRenderer::draw(const Entity& entity, const glm::mat4& transform) {
    Surface surface;
    surface.baseColor = glm::vec4(entity.material.baseColor, 1.0f);
    surface.roughness = entity.material.roughness;
    surface.metallic = entity.material.metallic;
    surface.grid = entity.material.grid;
    const MaterialMaps* const maps = entity.material.maps.empty() ? nullptr : materials_.find(entity.material.maps);
    const auto cover = [&](Surface& covered) {
        if (maps) {
            applyMaps(covered, *maps, entity.material.mapScale, entity.material.relief);
        }
    };
    cover(surface);
    switch (entity.shape) {
    case Shape::Box: renderer_.draw(box_, transform, surface); break;
    case Shape::Sphere: renderer_.draw(sphere_, transform, surface); break;
    case Shape::Cylinder: renderer_.draw(cylinder_, transform, surface); break;
    case Shape::Model:
        if (const Model* model = models_.find(entity.model)) {
            for (const Part& part : parts(*model)) {
                Surface tinted = part.surface;
                if (tinted.alphaMode == AlphaMode::Opaque) { // Glass and leaves keep their own look.
                    cover(tinted);
                }
                tinted.baseColor *= glm::vec4(entity.material.baseColor, 1.0f);
                renderer_.draw(part.mesh, transform, tinted);
            }
        } else {
            surface = {};
            surface.baseColor = {1.0f, 0.0f, 0.6f, 1.0f}; // Stands out, so a missing file is noticed.
            renderer_.draw(box_, transform, surface);
        }
        break;
    }
}

const std::vector<SceneRenderer::Part>& SceneRenderer::parts(const Model& model) {
    const auto [found, isNew] = parts_.try_emplace(&model);
    if (!isNew) {
        return found->second;
    }
    std::vector<TextureHandle> textures;
    for (const TextureData& texture : model.textures) {
        textures.push_back(renderer_.createTexture(texture));
    }
    const auto handle = [&textures](const std::optional<std::uint32_t>& index) {
        return index ? textures.at(*index) : TextureHandle{};
    };
    for (const ModelPart& part : model.parts) {
        const ModelMaterial& material = part.material;
        Surface surface;
        surface.baseColor = material.baseColor;
        surface.roughness = material.roughness;
        surface.metallic = material.metallic;
        surface.emissive = material.emissive;
        surface.normalScale = material.normalScale;
        surface.occlusionStrength = material.occlusionStrength;
        surface.alphaMode = material.alphaMode;
        surface.alphaCutoff = material.alphaCutoff;
        surface.doubleSided = material.doubleSided;
        surface.baseColorTexture = handle(material.baseColorTexture);
        surface.normalTexture = handle(material.normalTexture);
        surface.metallicRoughnessTexture = handle(material.metallicRoughnessTexture);
        surface.emissiveTexture = handle(material.emissiveTexture);
        surface.occlusionTexture = handle(material.occlusionTexture);
        found->second.push_back({renderer_.createMesh(part.mesh), surface});
    }
    return found->second;
}

} // namespace engine
