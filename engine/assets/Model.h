#pragma once

#include "renderer/Mesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace engine {

enum class AlphaMode { Opaque, Mask, Blend };

struct TextureData {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool srgb = false; // Colors are stored in sRGB; everything else is linear.
    std::vector<std::uint8_t> pixels; // RGBA, top row first.
};

// The metallic-roughness material of glTF. Texture members index Model::textures.
struct ModelMaterial {
    glm::vec4 baseColor{1.0f};
    float metallic = 1.0f;
    float roughness = 1.0f;
    glm::vec3 emissive{0.0f};
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    std::optional<std::uint32_t> baseColorTexture;
    std::optional<std::uint32_t> metallicRoughnessTexture;
    std::optional<std::uint32_t> normalTexture;
    std::optional<std::uint32_t> occlusionTexture;
    std::optional<std::uint32_t> emissiveTexture;
};

struct ModelPart {
    MeshData mesh;
    ModelMaterial material;
};

// A static model. Its geometry is scaled into a cube with edge length 1 around the origin, like
// the built-in shapes, so that Entity::size means the same for all of them.
struct Model {
    std::vector<ModelPart> parts;
    std::vector<TextureData> textures;
    glm::vec3 size{1.0f}; // Original extents in metres.

    // All triangles in one list, for picking and physics.
    std::vector<glm::vec3> collisionVertices;
    std::vector<std::uint32_t> collisionIndices;
    // A small set of outermost points that is enough to build a convex hull.
    std::vector<glm::vec3> hullPoints;
};

// Reads .gltf, .glb, .fbx and .obj files. Throws std::runtime_error with a message for the user.
Model loadModel(const std::filesystem::path& path);

// Copies a model together with the files it refers to into the folder and returns its new path.
std::filesystem::path importModel(const std::filesystem::path& source, const std::filesystem::path& folder);

bool isModelFile(const std::filesystem::path& path);

} // namespace engine
