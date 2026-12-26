#include "assets/Model.h"

#include "assets/ModelFormats.h"
#include "core/Path.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>

namespace engine {
namespace {

// Textures are not compressed on the graphics card, so larger ones would fill its memory quickly.
constexpr std::uint32_t kMaxTextureSize = 2048;

glm::vec3 safeNormalize(const glm::vec3& v, const glm::vec3& fallback) {
    const float length = glm::length(v);
    return length > 0.0f && std::isfinite(length) ? v / length : fallback;
}

void normalizeSize(Model& model) {
    glm::vec3 low(std::numeric_limits<float>::max());
    glm::vec3 high(std::numeric_limits<float>::lowest());
    for (const ModelPart& part : model.parts) {
        for (const std::uint32_t index : part.mesh.indices) {
            const glm::vec3& position = part.mesh.vertices[index].position;
            low = glm::min(low, position);
            high = glm::max(high, position);
        }
    }
    const glm::vec3 extent = high - low;
    const float largest = std::max({extent.x, extent.y, extent.z});
    if (!(largest > 0.0f) || !std::isfinite(largest)) {
        throw std::runtime_error("модель пустая или с неверными координатами");
    }
    // Flat models still need some thickness to be scaled.
    model.size = glm::max(extent, glm::vec3(largest * 1e-3f));
    const glm::vec3 center = (low + high) * 0.5f;
    for (ModelPart& part : model.parts) {
        for (Vertex& vertex : part.mesh.vertices) {
            vertex.position = (vertex.position - center) / model.size;
            // Undone by the entity's scale; normals transform with its inverse.
            vertex.normal = safeNormalize(safeNormalize(vertex.normal, {0, 1, 0}) * model.size, {0, 1, 0});
            const glm::vec3 tangent = safeNormalize(glm::vec3(vertex.tangent), {0, 0, 0}) / model.size;
            vertex.tangent = glm::vec4(safeNormalize(tangent, {0, 0, 0}), vertex.tangent.w);
        }
    }
}

void collectCollision(Model& model) {
    for (const ModelPart& part : model.parts) {
        const auto base = static_cast<std::uint32_t>(model.collisionVertices.size());
        for (const Vertex& vertex : part.mesh.vertices) {
            model.collisionVertices.push_back(vertex.position);
        }
        for (const std::uint32_t index : part.mesh.indices) {
            model.collisionIndices.push_back(base + index);
        }
    }
    // The outermost point in each of many evenly spread directions (a Fibonacci sphere).
    constexpr int kDirections = 128;
    std::vector<std::uint32_t> outermost;
    for (int i = 0; i < kDirections; ++i) {
        const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / kDirections;
        const float angle = 2.39996323f * static_cast<float>(i);
        const float radius = std::sqrt(1.0f - y * y);
        const glm::vec3 direction(radius * std::cos(angle), y, radius * std::sin(angle));
        std::uint32_t best = model.collisionIndices.front();
        float bestDistance = std::numeric_limits<float>::lowest();
        for (const std::uint32_t index : model.collisionIndices) {
            const float distance = glm::dot(model.collisionVertices[index], direction);
            if (distance > bestDistance) {
                bestDistance = distance;
                best = index;
            }
        }
        outermost.push_back(best);
    }
    std::sort(outermost.begin(), outermost.end());
    outermost.erase(std::unique(outermost.begin(), outermost.end()), outermost.end());
    for (const std::uint32_t index : outermost) {
        model.hullPoints.push_back(model.collisionVertices[index]);
    }
}

// Averages blocks of 2x2 pixels.
void halve(TextureData& texture) {
    const std::uint32_t width = std::max(texture.width / 2, 1u);
    const std::uint32_t height = std::max(texture.height / 2, 1u);
    std::vector<std::uint8_t> pixels(std::size_t{width} * height * 4);
    for (std::uint32_t y = 0; y < height; ++y) {
        const std::size_t top = std::size_t{std::min(y * 2, texture.height - 1)} * texture.width;
        const std::size_t bottom = std::size_t{std::min(y * 2 + 1, texture.height - 1)} * texture.width;
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t left = std::min(x * 2, texture.width - 1);
            const std::size_t right = std::min(x * 2 + 1, texture.width - 1);
            for (std::size_t channel = 0; channel < 4; ++channel) {
                const auto at = [&](std::size_t pixel) { return unsigned{texture.pixels[pixel * 4 + channel]}; };
                pixels[(std::size_t{y} * width + x) * 4 + channel] = static_cast<std::uint8_t>(
                    (at(top + left) + at(top + right) + at(bottom + left) + at(bottom + right) + 2) / 4);
            }
        }
    }
    texture.width = width;
    texture.height = height;
    texture.pixels = std::move(pixels);
}

std::runtime_error modelFailure(const std::filesystem::path& path, const std::exception& reason) {
    return std::runtime_error("Не удалось открыть модель " + pathToUtf8(path.filename()) + ": " + reason.what());
}

bool isGltf(const std::string& extension) { return extension == ".glb" || extension == ".gltf"; }
bool isFbx(const std::string& extension) { return extension == ".fbx" || extension == ".obj"; }

} // namespace

std::string lowerCaseExtension(const std::filesystem::path& path) { return lowerCase(pathToUtf8(path.extension())); }

std::string lowerCase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return text;
}

void finishModel(Model& model) {
    std::erase_if(model.parts, [](const ModelPart& part) { return part.mesh.indices.empty(); });
    if (model.parts.empty()) {
        throw std::runtime_error("в модели нет треугольников");
    }
    normalizeSize(model);
    collectCollision(model);
}

std::optional<TextureData> decodeImage(std::span<const std::uint8_t> encoded) {
    int width = 0, height = 0, channels = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(encoded.data(), static_cast<int>(encoded.size()), &width, &height, &channels, 4),
        stbi_image_free);
    if (!pixels) {
        return std::nullopt;
    }
    TextureData texture;
    texture.width = static_cast<std::uint32_t>(width);
    texture.height = static_cast<std::uint32_t>(height);
    texture.pixels.assign(pixels.get(), pixels.get() + static_cast<std::size_t>(width) * height * 4);
    while (std::max(texture.width, texture.height) > kMaxTextureSize) {
        halve(texture);
    }
    return texture;
}

Model loadModel(const std::filesystem::path& path) {
    try {
        return isFbx(lowerCaseExtension(path)) ? loadFbx(path) : loadGltf(path);
    } catch (const std::exception& error) {
        throw modelFailure(path, error);
    }
}

std::filesystem::path importModel(const std::filesystem::path& source, const std::filesystem::path& folder) {
    try {
        std::vector<ModelFile> files = isFbx(lowerCaseExtension(source)) ? fbxFiles(source) : gltfFiles(source);
        // Models of several files get their own folder, so that they cannot mix with others.
        const std::filesystem::path target = files.empty() ? folder : folder / source.stem();
        const std::filesystem::path result = target / source.filename();
        files.push_back({source, source.filename()});
        for (const ModelFile& file : files) {
            const std::filesystem::path to = target / file.name;
            std::error_code ignored;
            if (std::filesystem::equivalent(file.source, to, ignored)) {
                continue;
            }
            std::filesystem::create_directories(to.parent_path());
            std::filesystem::copy_file(file.source, to, std::filesystem::copy_options::overwrite_existing);
        }
        return result;
    } catch (const std::exception& error) {
        throw modelFailure(source, error);
    }
}

bool isModelFile(const std::filesystem::path& path) {
    const std::string extension = lowerCaseExtension(path);
    return isGltf(extension) || isFbx(extension);
}

} // namespace engine
